# ONNX Runtime, pinned: this platform's release archive, fetched by URL and checked by SHA-256 into a download
# cache shared by every build tree. Only its headers are used at build time. The plugin loads the library at
# run time from inside its own bundle (core/estimator/OrtRuntime.cpp), so nothing links to it, and a missing
# library leaves the plugin working without the network.
#
# Sets RM_ORT_INCLUDE_DIR (headers, for roommatch_core) and RM_ORT_LIBRARY (the shared library: bundled into
# the plugin, and loaded by the tests).

set(RM_ORT_VERSION 1.31.0)

if(WIN32)
    file(TO_CMAKE_PATH "$ENV{USERPROFILE}" _rm_home)   # forward slashes: the path ends up in a C++ string literal
else()
    file(TO_CMAKE_PATH "$ENV{HOME}" _rm_home)
endif()
set(RM_DEPS_DIR "${_rm_home}/.cache/autoroommatch" CACHE PATH "Download cache for pinned dependencies")

# SHA-256 of each archive as published with the GitHub release (asset digests), checked again after download.
if(APPLE)
    set(_rm_ort_platform osx-arm64)
    set(_rm_ort_archive_ext tgz)
    set(_rm_ort_sha256 1031b36dd3bdaa8d976a6130d9cf2a05e9be320b93ae804f8427b91dc3432afc)
    set(_rm_ort_library lib/libonnxruntime.${RM_ORT_VERSION}.dylib)
elseif(WIN32)
    set(_rm_ort_platform win-x64)
    set(_rm_ort_archive_ext zip)
    set(_rm_ort_sha256 3958d8a44984160692c1b4ffd0de3cb48f8c39f9d34bb31e433db06e30b82195)
    set(_rm_ort_library lib/onnxruntime.dll)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(_rm_ort_platform linux-x64)
    set(_rm_ort_archive_ext tgz)
    set(_rm_ort_sha256 cc5c72baf5ae5c8238a6841f0897227be2d02826b9cf98eaf02fdefaeeb03a57)
    set(_rm_ort_library lib/libonnxruntime.so.${RM_ORT_VERSION})
else()
    message(FATAL_ERROR "No pinned ONNX Runtime ${RM_ORT_VERSION} archive for ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(_rm_ort_name onnxruntime-${_rm_ort_platform}-${RM_ORT_VERSION})
set(_rm_ort_dir "${RM_DEPS_DIR}/${_rm_ort_name}")

if(NOT EXISTS "${_rm_ort_dir}/${_rm_ort_library}" OR NOT EXISTS "${_rm_ort_dir}/include/onnxruntime_cxx_api.h")
    set(_rm_ort_archive "${RM_DEPS_DIR}/${_rm_ort_name}.${_rm_ort_archive_ext}")
    set(_rm_ort_url "https://github.com/microsoft/onnxruntime/releases/download/v${RM_ORT_VERSION}/${_rm_ort_name}.${_rm_ort_archive_ext}")
    message(STATUS "Downloading ${_rm_ort_url}")
    file(DOWNLOAD "${_rm_ort_url}" "${_rm_ort_archive}" EXPECTED_HASH SHA256=${_rm_ort_sha256} TLS_VERIFY ON
         STATUS _rm_ort_status)
    list(GET _rm_ort_status 0 _rm_ort_code)
    if(NOT _rm_ort_code EQUAL 0)
        list(GET _rm_ort_status 1 _rm_ort_message)
        message(FATAL_ERROR "ONNX Runtime download failed (${_rm_ort_message}). Fetch ${_rm_ort_url} into ${RM_DEPS_DIR} "
                            "by hand, or set RM_DEPS_DIR to a folder that already holds it.")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_rm_ort_archive}" DESTINATION "${RM_DEPS_DIR}")
endif()

set(RM_ORT_INCLUDE_DIR "${_rm_ort_dir}/include")
set(RM_ORT_LIBRARY "${_rm_ort_dir}/${_rm_ort_library}")
message(STATUS "ONNX Runtime ${RM_ORT_VERSION}: ${RM_ORT_LIBRARY} (loaded at run time, not linked)")
