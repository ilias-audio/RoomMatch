#pragma once

#include <filesystem>
#include <mutex>
#include <string>

namespace Ort
{
struct Env;
}

namespace roommatch::estimator
{
/** ONNX Runtime, loaded at run time from an absolute path inside the plugin's bundle. It is never linked,
    so a missing or broken library leaves the plugin working without the network, and no other copy on
    the system (System32, Homebrew, another plugin's) can stand in for ours. One per process. */
class OrtRuntime
{
public:
    static OrtRuntime& instance();

    /** Loads the library at `path` and creates the process-wide Ort::Env. False, with error() set, when
        the file is missing, is not ONNX Runtime, or is older than the API this code was built against.
        Once a library is loaded, later calls return true and ignore `path`. */
    bool load (const std::filesystem::path& path);

    bool available() const;
    std::string error() const;
    std::string version() const;

    /** The process-wide environment; only while available(). */
    Ort::Env& env();

private:
    OrtRuntime() = default;

    mutable std::mutex mutex;
    Ort::Env* environment = nullptr;   // never released: sessions may outlive any static destructor
    std::string lastError, versionString;
};
} // namespace roommatch::estimator
