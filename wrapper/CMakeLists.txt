# The thin JUCE layer: AudioProcessor + editor around the core library.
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

target_sources(RoomMatchPlugin PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp)

target_compile_definitions(RoomMatchPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(RoomMatchPlugin
    PRIVATE
        roommatch_core
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
