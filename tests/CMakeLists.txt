# Every tests/test_*.cpp joins the one test executable.
file(GLOB RM_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test_*.cpp)
add_executable(roommatch_tests ${RM_TEST_SOURCES})

target_include_directories(roommatch_tests SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/external/doctest
    ${PROJECT_SOURCE_DIR}/external)          # nlohmann/json.hpp
target_link_libraries(roommatch_tests PRIVATE roommatch_core)
target_compile_definitions(roommatch_tests PRIVATE
    RM_EXPECTED_VERSION="${PROJECT_VERSION}"
    RM_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden")

add_test(NAME roommatch_tests COMMAND roommatch_tests)
