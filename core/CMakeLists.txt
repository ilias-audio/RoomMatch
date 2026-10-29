# The engine, estimator, analysis and conditioning code: plain C++20, no JUCE, so the code tested on Linux is
# the code the plugin runs.
add_library(roommatch_core STATIC
    src/version.cpp)

target_include_directories(roommatch_core PUBLIC include)
target_compile_definitions(roommatch_core PRIVATE RM_VERSION_STRING="${PROJECT_VERSION}")
set_target_properties(roommatch_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(roommatch_core PRIVATE /W4)
else()
    target_compile_options(roommatch_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
