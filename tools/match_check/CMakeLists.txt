# Matches audio files headlessly, as the plugin would, and prints what it made of each: the detector's guess, the
# network's and the Fine-tune's decay, the notices. With --examples it also writes each impulse response's match in
# the built-in examples' layout (assets/examples).
juce_add_console_app(match_check PRODUCT_NAME "match_check")

target_sources(match_check PRIVATE main.cpp)
target_compile_definitions(match_check PRIVATE
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_ALSA=0
    JUCE_JACK=0
    JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(match_check PRIVATE
    roommatch_plugin_code
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
