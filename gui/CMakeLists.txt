# The interface, shared by the plugin and the headless snapshot tool. An INTERFACE library compiles into each
# consumer, so JUCE's module sources (also compiled per consumer) are never duplicated. Fonts are embedded:
# Source Sans 3, SIL Open Font License (assets/fonts/OFL.txt).
juce_add_binary_data(roommatch_gui_assets
    HEADER_NAME RoomMatchAssets.h
    NAMESPACE RoomMatchAssets
    SOURCES
        ${PROJECT_SOURCE_DIR}/assets/fonts/SourceSans3-Regular.ttf
        ${PROJECT_SOURCE_DIR}/assets/fonts/SourceSans3-Semibold.ttf
        ${PROJECT_SOURCE_DIR}/assets/fonts/SourceSans3-Bold.ttf)
set_target_properties(roommatch_gui_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(roommatch_gui INTERFACE)
target_sources(roommatch_gui INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Theme.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Charts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Controls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/HeaderBar.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/RoomCard.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MainView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/EnginePage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/EngineBlocks.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LearnPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LearnSketches.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GraphData.cpp)
target_include_directories(roommatch_gui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(roommatch_gui INTERFACE roommatch_gui_assets roommatch_core)
