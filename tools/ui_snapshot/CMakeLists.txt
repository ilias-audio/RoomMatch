# Renders the interface to PNG with no display, for layout review on a headless machine.
juce_add_console_app(ui_snapshot PRODUCT_NAME "ui_snapshot")

target_sources(ui_snapshot PRIVATE main.cpp QuickAnalysis.cpp)
target_include_directories(ui_snapshot SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/external)
target_compile_definitions(ui_snapshot PRIVATE
    RM_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_XINPUT=0
    JUCE_USE_XRANDR=0
    JUCE_USE_XINERAMA=0
    JUCE_USE_XSHM=0
    JUCE_USE_XRENDER=0
    JUCE_USE_XCURSOR=0
    JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(ui_snapshot PRIVATE
    roommatch_gui
    juce::juce_gui_basics
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
