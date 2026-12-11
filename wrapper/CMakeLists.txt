# The JUCE layer: parameters, state, the editor around the interface, and the graph worker. An INTERFACE library,
# so the plugin and the headless snapshot tool (tools/plugin_snapshot) compile the same code.
juce_add_binary_data(roommatch_examples
    HEADER_NAME RoomMatchExamples.h
    NAMESPACE RoomMatchExamples
    SOURCES
        ${PROJECT_SOURCE_DIR}/assets/examples/meeting-room.json
        ${PROJECT_SOURCE_DIR}/assets/examples/meeting-room.f32
        ${PROJECT_SOURCE_DIR}/assets/examples/office.json
        ${PROJECT_SOURCE_DIR}/assets/examples/office.f32
        ${PROJECT_SOURCE_DIR}/assets/examples/theatre.json
        ${PROJECT_SOURCE_DIR}/assets/examples/theatre.f32
        ${PROJECT_SOURCE_DIR}/assets/examples/studio.json
        ${PROJECT_SOURCE_DIR}/assets/examples/studio.f32
        ${PROJECT_SOURCE_DIR}/assets/examples/concert-hall.json
        ${PROJECT_SOURCE_DIR}/assets/examples/concert-hall.f32
        ${PROJECT_SOURCE_DIR}/assets/examples/cathedral.json
        ${PROJECT_SOURCE_DIR}/assets/examples/cathedral.f32)
set_target_properties(roommatch_examples PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Dry sources to audition the reverb without an input (Audition: Voice, Drums); credits in assets/audition/CREDITS.md.
juce_add_binary_data(roommatch_audition
    HEADER_NAME RoomMatchAudition.h
    NAMESPACE RoomMatchAudition
    SOURCES
        ${PROJECT_SOURCE_DIR}/assets/audition/voice.wav
        ${PROJECT_SOURCE_DIR}/assets/audition/drums.wav)
set_target_properties(roommatch_audition PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(roommatch_plugin_code INTERFACE)
target_sources(roommatch_plugin_code INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Parameters.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Match.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GraphWorker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Matcher.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PluginEditor.cpp)
target_include_directories(roommatch_plugin_code INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(roommatch_plugin_code SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/external)   # nlohmann/json.hpp
# The network: ONNX Runtime and the model bundle travel inside each plug-in (below); the build machine's paths are
# the fallback for a development build.
set(RM_MODEL_ID roomnet-2026-10)
get_filename_component(RM_ORT_FILENAME "${RM_ORT_LIBRARY}" NAME)
target_compile_definitions(roommatch_plugin_code INTERFACE
    RM_PRODUCT_NAME="${PRODUCT_NAME}"
    RM_MODEL_ID="${RM_MODEL_ID}"
    RM_ORT_FILENAME="${RM_ORT_FILENAME}"
    RM_ORT_LIBRARY="${RM_ORT_LIBRARY}"
    RM_MODELS_DIR="${PROJECT_SOURCE_DIR}/models")
target_link_libraries(roommatch_plugin_code INTERFACE roommatch_gui roommatch_examples roommatch_audition)

if(NOT RM_BUILD_PLUGIN)
    return()
endif()

# The manufacturer and plugin codes identify the plugin in saved sessions: freeze them before the public release.
juce_add_plugin(RoomMatchPlugin
    PRODUCT_NAME "${PRODUCT_NAME}"
    VERSION "${PROJECT_VERSION}"
    COMPANY_NAME "ilias-audio"
    COMPANY_WEBSITE "https://github.com/ilias-audio"
    BUNDLE_ID "com.github.ilias-audio.${PRODUCT_ID}"
    PLUGIN_MANUFACTURER_CODE Iaud      # AU: at least one upper-case letter
    PLUGIN_CODE Arm1                   # AU: exactly one upper-case letter
    FORMATS VST3 AU Standalone         # AU is ignored off macOS
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Reverb
    AU_MAIN_TYPE kAudioUnitType_Effect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Listen hears your voice to match the room you are in."
    COPY_PLUGIN_AFTER_BUILD FALSE)     # copied after the payload below (juce_enable_copy_plugin_step)

target_compile_definitions(RoomMatchPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(RoomMatchPlugin
    PRIVATE
        roommatch_plugin_code
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Inside every bundle: ONNX Runtime in Contents/Frameworks and the model in Contents/Resources/models, then an ad-hoc
# signature over the whole bundle (the library first), then the copy into ~/Library/Audio/Plug-Ins.
if(APPLE)
    foreach(format VST3 AU Standalone)
        set(t RoomMatchPlugin_${format})
        if(TARGET ${t})
            set(c "$<TARGET_BUNDLE_CONTENT_DIR:${t}>")
            add_custom_command(TARGET ${t} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${c}/Frameworks" "${c}/Resources/models"
                COMMAND ${CMAKE_COMMAND} -E copy "${RM_ORT_LIBRARY}" "${c}/Frameworks/${RM_ORT_FILENAME}"
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/models/${RM_MODEL_ID}"
                        "${c}/Resources/models/${RM_MODEL_ID}"
                COMMAND codesign --force --sign - "${c}/Frameworks/${RM_ORT_FILENAME}"
                COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:${t}>"
                VERBATIM)
        endif()
    endforeach()
else()
    # Windows and Linux: ONNX Runtime (with the providers library it loads from its own folder, where the archive has
    # one) beside the plug-in's binary: the VST3's Contents/<arch>/ folder, or the Standalone's own folder. The model
    # goes in the VST3's Contents/Resources/models, and in models/ beside the Standalone (Matcher's modelBundle).
    get_filename_component(_rm_ort_libdir "${RM_ORT_LIBRARY}" DIRECTORY)
    file(GLOB _rm_ort_shared "${_rm_ort_libdir}/*onnxruntime_providers_shared${CMAKE_SHARED_LIBRARY_SUFFIX}")
    set(_rm_ort_files "${RM_ORT_LIBRARY}" ${_rm_ort_shared})
    if(TARGET RoomMatchPlugin_VST3)
        add_custom_command(TARGET RoomMatchPlugin_VST3 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy ${_rm_ort_files} "$<TARGET_FILE_DIR:RoomMatchPlugin_VST3>"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/models/${RM_MODEL_ID}"
                    "$<TARGET_FILE_DIR:RoomMatchPlugin_VST3>/../Resources/models/${RM_MODEL_ID}"
            VERBATIM)
    endif()
    if(TARGET RoomMatchPlugin_Standalone)
        add_custom_command(TARGET RoomMatchPlugin_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy ${_rm_ort_files} "$<TARGET_FILE_DIR:RoomMatchPlugin_Standalone>"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/models/${RM_MODEL_ID}"
                    "$<TARGET_FILE_DIR:RoomMatchPlugin_Standalone>/models/${RM_MODEL_ID}"
            VERBATIM)
    endif()
endif()
# Off for a side build that must not replace the installed plugin (same codes and bundle id): configure with
# -DRM_COPY_PLUGIN_AFTER_BUILD=OFF.
option(RM_COPY_PLUGIN_AFTER_BUILD "Copy the VST3 and AU into ~/Library/Audio/Plug-Ins after each build" ON)
if(RM_COPY_PLUGIN_AFTER_BUILD)
    juce_enable_copy_plugin_step(RoomMatchPlugin)
endif()
