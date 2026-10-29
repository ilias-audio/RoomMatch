#include "estimator/Estimator.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <thread>

#include <onnxruntime_cxx_api.h>
#include <onnxruntime_session_options_config_keys.h>
#if defined(__APPLE__)
    #include <coreml_provider_factory.h>
#endif

#include "conditioning/Input.hpp"
#include "estimator/OrtRuntime.hpp"

namespace roommatch::estimator
{
namespace
{
constexpr std::size_t window = conditioning::kWindow;

Ort::SessionOptions sessionOptions()
{
    Ort::SessionOptions o;
    const auto cores = static_cast<int> (std::thread::hardware_concurrency());
    o.SetIntraOpNumThreads (std::clamp (cores / 2, 1, 4));   // the host and the audio thread need the rest
    o.SetInterOpNumThreads (1);
    o.SetExecutionMode (ExecutionMode::ORT_SEQUENTIAL);
    o.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);   // the level the export checked (A2)
    // Idle runtime threads must not spin on a core the audio thread may need.
    o.AddConfigEntry (kOrtSessionOptionsConfigAllowIntraOpSpinning, "0");
    return o;
}

Estimate evaluate (Ort::Session& session, std::vector<float> audio, float mode)
{
    const auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<std::int64_t, 2> audioShape { static_cast<std::int64_t> (audio.size() / window),
                                                   static_cast<std::int64_t> (window) };
    const std::array<std::int64_t, 1> modeShape { 1 };
    std::array<Ort::Value, 2> inputs {
        Ort::Value::CreateTensor<float> (memory, audio.data(), audio.size(), audioShape.data(), audioShape.size()),
        Ort::Value::CreateTensor<float> (memory, &mode, 1, modeShape.data(), modeShape.size())
    };
    const std::array<const char*, 2> inputNames { "audio", "mode" };

    Ort::AllocatorWithDefaultOptions allocator;
    std::vector<Ort::AllocatedStringPtr> names;
    std::vector<const char*> outputNames;
    for (std::size_t i = 0; i < session.GetOutputCount(); ++i)
    {
        names.push_back (session.GetOutputNameAllocated (i, allocator));
        outputNames.push_back (names.back().get());
    }

    const auto start = std::chrono::steady_clock::now();
    auto values = session.Run (Ort::RunOptions { nullptr }, inputNames.data(), inputs.data(), inputs.size(),
                               outputNames.data(), outputNames.size());
    const auto stop = std::chrono::steady_clock::now();

    Estimate e;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        const auto* data = values[i].GetTensorData<float>();
        e.outputs[outputNames[i]].assign (data, data + values[i].GetTensorTypeAndShapeInfo().GetElementCount());
    }
    e.params = knobsFromOutputs (e.outputs);
    e.milliseconds = std::chrono::duration<double, std::milli> (stop - start).count();
    return e;
}
} // namespace

struct Estimator::Impl
{
    Bundle bundle;
    Options options;
    std::mutex mutex;
    std::unique_ptr<Ort::Session> session;   // created at the first run, on the worker that runs it
    bool coreMl = false;
    std::string coreMlNote;

    Impl (Bundle b, Options o) : bundle (std::move (b)), options (o) {}

    void open()
    {
        auto& runtime = OrtRuntime::instance();
        if (! runtime.available())
            throw std::runtime_error ("the network is unavailable: " + runtime.error());
        session = std::make_unique<Ort::Session> (runtime.env(), bundle.graph.c_str(), sessionOptions());
        if (options.coreMl)
            tryCoreMl (runtime.env());
    }

    /** Core ML replaces the CPU session only if it agrees with it on the bundle's first golden case, within
        the golden tolerances (plan test A4); any failure leaves the CPU in charge. */
    void tryCoreMl ([[maybe_unused]] Ort::Env& env)
    {
#if defined(__APPLE__)
        try
        {
            auto o = sessionOptions();
            o.AppendExecutionProvider ("CoreML", { { kCoremlProviderOption_ModelFormat, "MLProgram" },
                                                  { kCoremlProviderOption_MLComputeUnits, kCoremlProviderOption_MLComputeUnits_ALL } });
            auto apple = std::make_unique<Ort::Session> (env, bundle.graph.c_str(), o);
            const auto golden = bundle.loadGolden();
            const auto& c = golden.cases.at (0);
            const auto check = compare (evaluate (*apple, c.audio, c.mode).outputs,
                                        evaluate (*session, c.audio, c.mode).outputs, golden, bundle.embeddingSize);
            if (check.passed())
            {
                session = std::move (apple);
                coreMl = true;
            }
            else
                coreMlNote = "Core ML differs from the CPU on " + c.name + " (" + check.failures.front() + "); using the CPU";
        }
        catch (const std::exception& e)
        {
            coreMlNote = std::string ("Core ML is unavailable (") + e.what() + "); using the CPU";
        }
#else
        coreMlNote = "Core ML exists only on macOS; using the CPU";
#endif
    }
};

Estimator::Estimator (Bundle bundle, Options options)
    : impl (std::make_unique<Impl> (std::move (bundle), options))
{
}

Estimator::~Estimator() = default;

Estimate Estimator::run (const std::vector<float>& windows, Mode mode)
{
    const auto k = windows.size() / window;
    if (k == 0 || windows.size() % window != 0 || k > static_cast<std::size_t> (impl->bundle.kMax))
        throw std::invalid_argument ("Estimator::run: " + std::to_string (windows.size())
                                     + " samples are not 1 to " + std::to_string (impl->bundle.kMax)
                                     + " windows of 192000");

    const std::scoped_lock lock (impl->mutex);
    try
    {
        if (impl->session == nullptr)
            impl->open();
        auto e = evaluate (*impl->session, windows,
                           mode == Mode::recording ? impl->bundle.modeRecording : impl->bundle.modeImpulseResponse);
        e.coreMl = impl->coreMl;
        return e;
    }
    catch (const Ort::Exception& e)
    {
        throw std::runtime_error (std::string ("ONNX Runtime: ") + e.what());
    }
}

std::string Estimator::coreMlNote() const
{
    const std::scoped_lock lock (impl->mutex);
    return impl->coreMlNote;
}

Comparison compare (const Outputs& got, const Outputs& want, const Golden& golden, int embeddingSize)
{
    // NaN never passes: comparisons are written so that a NaN error fails.
    Comparison c;
    for (const auto& [name, tol] : golden.tolerances)
    {
        const auto g = got.find (name), w = want.find (name);
        if (g == got.end() || w == want.end() || g->second.size() != w->second.size())
        {
            c.failures.push_back (name + ": missing, or of another size");
            continue;
        }
        double worst = 0.0;
        for (std::size_t i = 0; i < w->second.size(); ++i)
        {
            auto err = std::abs (g->second[i] - w->second[i]);
            if (tol.relative)
                err /= std::max (std::abs (w->second[i]), 1e-12);
            worst = err > worst || std::isnan (err) ? err : worst;
        }
        c.worst[name] = worst;
        if (! (worst <= tol.limit))
            c.failures.push_back (name + ": error " + std::to_string (worst) + " > " + std::to_string (tol.limit));
    }

    const auto g = got.find ("embedding"), w = want.find ("embedding");
    const auto width = static_cast<std::size_t> (embeddingSize);
    if (g == got.end() || w == want.end() || g->second.size() != w->second.size() || w->second.size() % width != 0)
    {
        c.failures.push_back ("embedding: missing, or of another size");
        return c;
    }
    for (std::size_t r = 0; r < w->second.size(); r += width)
    {
        double dot = 0.0, gg = 0.0, ww = 0.0;
        for (std::size_t i = r; i < r + width; ++i)
        {
            dot += g->second[i] * w->second[i];
            gg += g->second[i] * g->second[i];
            ww += w->second[i] * w->second[i];
        }
        const auto cosine = dot / (std::sqrt (gg) * std::sqrt (ww) + 1e-30);
        c.embeddingCosine = cosine < c.embeddingCosine || std::isnan (cosine) ? cosine : c.embeddingCosine;
    }
    if (! (c.embeddingCosine >= golden.embeddingCosineMin))
        c.failures.push_back ("embedding: cosine " + std::to_string (c.embeddingCosine) + " < "
                              + std::to_string (golden.embeddingCosineMin));
    return c;
}
} // namespace roommatch::estimator
