add_executable(roommatch_tests
    test_main.cpp
    test_version.cpp)

target_include_directories(roommatch_tests PRIVATE ${PROJECT_SOURCE_DIR}/external/doctest)
target_link_libraries(roommatch_tests PRIVATE roommatch_core)
target_compile_definitions(roommatch_tests PRIVATE RM_EXPECTED_VERSION="${PROJECT_VERSION}")

add_test(NAME roommatch_tests COMMAND roommatch_tests)
