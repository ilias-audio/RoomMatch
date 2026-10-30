# The engine, estimator, analysis, conditioning and audition code: plain C++20, no JUCE, so the code tested on
# Linux is the code the plugin runs. Each module is a folder; its sources are picked up automatically.
file(GLOB_RECURSE RM_CORE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dsp/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/engines/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/analysis/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/conditioning/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audition/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/estimator/*.cpp)

add_library(roommatch_core STATIC ${RM_CORE_SOURCES})

# pffft (external/pffft, FFTPACK-derived BSD-style licence), the real-time FFT behind dsp::Convolver, is C and
# builds as C, as it is written (its SIMD paths include SSE on x86 and NEON on Apple silicon); no warnings from it.
set(RM_PFFFT ${PROJECT_SOURCE_DIR}/external/pffft/pffft.c)
target_sources(roommatch_core PRIVATE ${RM_PFFFT})
set_source_files_properties(${RM_PFFFT} PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")

target_include_directories(roommatch_core PUBLIC include ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(roommatch_core SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/external/pocketfft
    ${PROJECT_SOURCE_DIR}/external   # nlohmann/json.hpp, for the model manifests
    ${RM_ORT_INCLUDE_DIR})           # headers only: the estimator loads ONNX Runtime at run time

# A model bundle names the engine tables it was exported against; the estimator refuses any other set.
set(_rm_fdnb_tables ${CMAKE_CURRENT_SOURCE_DIR}/engines/fdn_b/tables/tables.json)
file(READ ${_rm_fdnb_tables} _rm_fdnb_tables_json)
string(JSON RM_FDNB_TABLES_SHA256 GET "${_rm_fdnb_tables_json}" sha256)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_rm_fdnb_tables})

target_compile_definitions(roommatch_core PRIVATE
    RM_VERSION_STRING="${PROJECT_VERSION}"
    RM_FDNB_TABLES_SHA256="${RM_FDNB_TABLES_SHA256}"
    ORT_API_MANUAL_INIT              # the API table comes from the library loaded at run time
    POCKETFFT_NO_MULTITHREADING)   # one FFT per call, on worker threads; no pool of its own
set_target_properties(roommatch_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

find_package(Threads REQUIRED)
target_link_libraries(roommatch_core PUBLIC Threads::Threads PRIVATE ${CMAKE_DL_LIBS})   # dlopen; never ONNX Runtime

if(MSVC)
    target_compile_options(roommatch_core PRIVATE /W4)
else()
    # No fused multiply-adds: the analysis port matches numpy to the last bit (its noise-floor test reads the rounding
    # of cumulative sums on noise-free renders), and an FMA changes those bits. GCC and clang both contract C++ by
    # default wherever the target has FMA (Apple silicon, aarch64, x86-64-v3); baseline x86-64 has none, which is why
    # the Linux build matched without this.
    target_compile_options(roommatch_core PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
