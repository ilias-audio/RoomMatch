#include "estimator/OrtRuntime.hpp"

#include <stdexcept>

#include <onnxruntime_cxx_api.h>

#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif

namespace roommatch::estimator
{
namespace
{
using GetApiBase = const OrtApiBase* (ORT_API_CALL*) ();

/** The library's OrtGetApiBase, or nullptr with `error` set (and the library closed again). A library that
    works stays open for the life of the process: ONNX Runtime keeps threads and statics until exit. */
GetApiBase open (const std::filesystem::path& path, std::string& error)
{
#if defined(_WIN32)
    // Its dependencies (onnxruntime_providers_shared.dll) come from its own folder, not the search path.
    // LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR refuses a path with forward slashes.
    const auto handle = LoadLibraryExW (std::filesystem::path (path).make_preferred().c_str(), nullptr,
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (handle == nullptr)
    {
        error = "cannot load " + path.string() + " (Windows error " + std::to_string (GetLastError()) + ")";
        return nullptr;
    }
    const auto symbol = reinterpret_cast<GetApiBase> (GetProcAddress (handle, "OrtGetApiBase"));
    if (symbol == nullptr)
        FreeLibrary (handle);
#else
    const auto handle = dlopen (path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr)
    {
        const char* reason = dlerror();
        error = reason != nullptr ? reason : "cannot load " + path.string();
        return nullptr;
    }
    const auto symbol = reinterpret_cast<GetApiBase> (dlsym (handle, "OrtGetApiBase"));
    if (symbol == nullptr)
        dlclose (handle);
#endif
    if (symbol == nullptr)
        error = path.string() + " is not ONNX Runtime (no OrtGetApiBase)";
    return symbol;
}
} // namespace

OrtRuntime& OrtRuntime::instance()
{
    static OrtRuntime runtime;
    return runtime;
}

bool OrtRuntime::load (const std::filesystem::path& path)
{
    const std::scoped_lock lock (mutex);
    if (environment != nullptr)
        return true;
    if (! path.is_absolute())
    {
        // A bare name would let the system's search path pick some other copy.
        lastError = "ONNX Runtime must be loaded by absolute path, not " + path.string();
        return false;
    }

    const auto getApiBase = open (path, lastError);
    if (getApiBase == nullptr)
        return false;

    const auto* base = getApiBase();
    const auto* api = base->GetApi (ORT_API_VERSION);
    if (api == nullptr)
    {
        lastError = "ONNX Runtime " + std::string (base->GetVersionString()) + " is older than API version "
                    + std::to_string (ORT_API_VERSION);
        return false;
    }

    Ort::InitApi (api);
    try
    {
        environment = new Ort::Env (ORT_LOGGING_LEVEL_WARNING, "roommatch");
    }
    catch (const Ort::Exception& e)
    {
        lastError = std::string ("ONNX Runtime environment: ") + e.what();
        return false;
    }
    versionString = base->GetVersionString();
    lastError.clear();
    return true;
}

bool OrtRuntime::available() const
{
    const std::scoped_lock lock (mutex);
    return environment != nullptr;
}

std::string OrtRuntime::error() const
{
    const std::scoped_lock lock (mutex);
    return lastError;
}

std::string OrtRuntime::version() const
{
    const std::scoped_lock lock (mutex);
    return versionString;
}

Ort::Env& OrtRuntime::env()
{
    const std::scoped_lock lock (mutex);
    if (environment == nullptr)
        throw std::logic_error ("ONNX Runtime is not loaded");
    return *environment;
}
} // namespace roommatch::estimator
