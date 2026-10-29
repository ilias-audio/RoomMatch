# Runs the plugin's processor and editor without a host or a display, checks a few behaviours, and writes PNGs of
# the editor: the plugin code compiled and exercised on a headless machine.
juce_add_console_app(plugin_snapshot PRODUCT_NAME "plugin_snapshot")

target_sources(plugin_snapshot PRIVATE main.cpp)
target_compile_definitions(plugin_snapshot PRIVATE
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_ALSA=0
    JUCE_JACK=0
    JUCE_USE_XINPUT=0
    JUCE_USE_XRANDR=0
    JUCE_USE_XINERAMA=0
    JUCE_USE_XSHM=0
    JUCE_USE_XRENDER=0
    JUCE_USE_XCURSOR=0
    JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(plugin_snapshot PRIVATE
    roommatch_plugin_code
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
