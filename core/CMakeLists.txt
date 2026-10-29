# The engine, estimator, analysis and conditioning code: plain C++20, no JUCE, so the code tested on Linux is
# the code the plugin runs. Each module is a folder; its sources are picked up automatically.
file(GLOB_RECURSE RM_CORE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dsp/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/engines/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/analysis/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/conditioning/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/estimator/*.cpp)

add_library(roommatch_core STATIC ${RM_CORE_SOURCES})

target_include_directories(roommatch_core PUBLIC include ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(roommatch_core SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/external/pocketfft)
target_compile_definitions(roommatch_core PRIVATE
    RM_VERSION_STRING="${PROJECT_VERSION}"
    POCKETFFT_NO_MULTITHREADING)   # one FFT per call, on worker threads; no pool of its own
set_target_properties(roommatch_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(roommatch_core PRIVATE /W4)
else()
    # No fused multiply-adds: the analysis port matches numpy to the last bit (its noise-floor test reads the rounding
    # of cumulative sums on noise-free renders), and an FMA changes those bits. GCC does not contract under
    # -std=c++20; clang, as on the Mac, does by default.
    target_compile_options(roommatch_core PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
