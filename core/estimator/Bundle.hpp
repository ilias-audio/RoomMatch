#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::estimator
{
/** Graph outputs by name, flattened (row-major). */
using Outputs = std::map<std::string, std::vector<double>>;

/** How close a runtime or device must come to the exporting PyTorch on one output: |got - want|, or
    |got - want| / |want| when relative. */
struct Tolerance
{
    bool relative = false;
    double limit = 0.0;
};

struct GoldenCase
{
    std::string name;
    float mode = 0.0f;
    std::vector<float> audio;   // K x 192000 windows
    Outputs expected;           // every graph output
};

/** A bundle's test vectors (golden/cases.json), shipped with it so a device can be checked on site. */
struct Golden
{
    std::map<std::string, Tolerance> tolerances;
    double embeddingCosineMin = 1.0;
    std::vector<GoldenCase> cases;
};

/** A model bundle, models/<id>/: estimator.onnx holds everything learned, and manifest.json binds its
    outputs to the parameters of one engine (by id) and names the conditioning rules its input needs. */
struct Bundle
{
    std::filesystem::path dir, graph, golden;
    std::string id, name, licence;
    int kMax = 8;                    // windows per run
    int embeddingSize = 256;         // per window
    float modeImpulseResponse = 0.0f, modeRecording = 1.0f;
    double calibrationGain = 1.0;    // already inside the graph: outputs put a matched IR at about unit energy
    double isoScale = 1.0;           // times a unit-energy IR gives the level the ISO analysis thresholds expect

    /** Reads and checks models/<id>/manifest.json. Throws std::runtime_error naming the problem: an
        unreadable manifest or missing graph; a graph for another engine, engine version or engine tables
        than the ones built in (fdn-b 1, tables_sha256); an engine parameter the graph does not output
        with its shape; or an input this plugin's conditioning does not make (48 kHz, 4 s windows,
        ir_onset_v1 / cliff_edge_v1, speech_windows_v1). */
    static Bundle load (const std::filesystem::path& dir);

    /** The golden cases and their audio. Throws std::runtime_error on a missing or malformed file. */
    Golden loadGolden() const;
};

/** The engine's parameters from the graph's outputs (output name = engine parameter id). The band edge is
    not the network's: it stays at "none" for the caller to set (measured for an IR). */
fdnb::Params knobsFromOutputs (const Outputs&);
} // namespace roommatch::estimator
