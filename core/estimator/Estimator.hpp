#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engines/fdn_b/Params.hpp"
#include "estimator/Bundle.hpp"

namespace roommatch::estimator
{
enum class Mode
{
    impulseResponse,
    recording
};

struct Estimate
{
    fdnb::Params params;        // the knobs; the band edge stays "none" for the caller to set
    Outputs outputs;            // every graph output by name: the knobs, "embedding" (K x 256), "raw"
    double milliseconds = 0.0;  // the network pass alone
    bool coreMl = false;        // which device ran it
};

struct Options
{
    bool coreMl = false;   // macOS: Core ML (Neural Engine / GPU) if it agrees with the CPU on the golden case
};

/** The network of one bundle, on ONNX Runtime (OrtRuntime must be loaded). Worker threads only: it
    allocates, locks, and takes 10-250 ms. */
class Estimator
{
public:
    explicit Estimator (Bundle, Options = {});
    ~Estimator();
    Estimator (const Estimator&) = delete;
    Estimator& operator= (const Estimator&) = delete;

    /** The knobs for `windows`: K x 192000 samples at 48 kHz, row-major, any level (the graph normalises
        each window), K = 1 .. k_max. The first call creates the session. Throws std::runtime_error when
        ONNX Runtime is unavailable or fails, std::invalid_argument on a wrong window count. */
    Estimate run (const std::vector<float>& windows, Mode);

    /** Why Core ML is not running the network although it was asked for (empty otherwise, and before the
        first run). */
    std::string coreMlNote() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

/** `got` against `want` under a golden set's tolerances (its output list, and the embeddings' cosine per
    window): the A3 test and the Core ML self-test. */
struct Comparison
{
    std::map<std::string, double> worst;   // the largest error per output, in its tolerance's terms
    double embeddingCosine = 1.0;          // the lowest per window
    std::vector<std::string> failures;

    bool passed() const { return failures.empty(); }
};
Comparison compare (const Outputs& got, const Outputs& want, const Golden&, int embeddingSize);
} // namespace roommatch::estimator
