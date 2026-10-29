# The JUCE layer: parameters, state, the editor around the interface, and the graph worker. An INTERFACE library,
# so the plugin and the headless snapshot tool (tools/plugin_snapshot) compile the same code.
juce_add_binary_data(roommatch_examples
    HEADER_NAME RoomMatchExamples.h
    NAMESPACE RoomMatchExamples
    SOURCES
        ${PROJECT_SOURCE_DIR}/assets/examples/meeting-room.json
        ${PROJECT_SOURCE_DIR}/assets/examples/meeting-room.f32)
set_target_properties(roommatch_examples PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(roommatch_plugin_code INTERFACE)
target_sources(roommatch_plugin_code INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Parameters.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Match.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GraphWorker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PluginEditor.cpp)
target_include_directories(roommatch_plugin_code INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(roommatch_plugin_code SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/external)   # nlohmann/json.hpp
target_compile_definitions(roommatch_plugin_code INTERFACE RM_PRODUCT_NAME="${PRODUCT_NAME}")
target_link_libraries(roommatch_plugin_code INTERFACE roommatch_gui roommatch_examples)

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
    MICROPHONE_PERMISSION_TEXT "Records a short voice clip to match the room it was recorded in."
    COPY_PLUGIN_AFTER_BUILD TRUE)      # becomes FALSE + juce_enable_copy_plugin_step once ONNX Runtime is bundled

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
