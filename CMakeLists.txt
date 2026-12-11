cmake_minimum_required(VERSION 3.25)

# Apple silicon only: ONNX Runtime >= 1.24 ships no x86_64 macOS build, and Xcode 27 runs on Apple silicon only.
# These must be set before project(); the presets set them too.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
endif()

project(AutoRoomMatch VERSION 0.2.0 LANGUAGES C CXX)

# The one rename point: hosts, bundles and the Standalone's settings file derive from it. The bundle id keeps the
# first name, as the AU/VST3 codes do, so that sessions saved before the rename still find the plugin.
set(PRODUCT_NAME "RoomMatch" CACHE STRING "Product name shown in hosts")
set(PRODUCT_ID "autoroommatch")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE OR WIN32)
    set(_rm_plugin_default ON)
else()
    set(_rm_plugin_default OFF)   # Linux builds the core and its tests only (no X11/ALSA headers needed)
endif()
option(RM_BUILD_PLUGIN "Build the JUCE plugin and standalone app" ${_rm_plugin_default})
option(RM_BUILD_UI_SNAPSHOT "Build the headless tools that render the interface to PNG (ui_snapshot, plugin_snapshot)" OFF)
option(RM_BUILD_TESTS "Build the unit tests" ON)

include(cmake/OnnxRuntime.cmake)
add_subdirectory(core)

if(RM_BUILD_PLUGIN OR RM_BUILD_UI_SNAPSHOT)
    add_subdirectory(external/JUCE)
    add_subdirectory(gui)
    add_subdirectory(wrapper)      # the plugin target itself only with RM_BUILD_PLUGIN
endif()
if(RM_BUILD_UI_SNAPSHOT)
    add_subdirectory(tools/ui_snapshot)
    add_subdirectory(tools/plugin_snapshot)
    add_subdirectory(tools/match_check)
endif()

if(RM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
    # The estimator's tests run this platform's ONNX Runtime from the download cache on the bundles in models/.
    target_compile_definitions(roommatch_tests PRIVATE
        RM_ORT_LIBRARY="${RM_ORT_LIBRARY}"
        RM_MODELS_DIR="${PROJECT_SOURCE_DIR}/models")
endif()
