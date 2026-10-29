#pragma once

#include <array>
#include <vector>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The bounds the fine-tune keeps the knobs in, in the plugin's units: the model bundle's finetune_bounds, the output
    level's shifted by the log of its calibration gain. */
struct FineTuneBounds
{
    double rt60Min = 0.10092, rt60Max = 3.964;   // s
    double outLogMin = -3.0, outLogMax = 3.0;    // log |out_gains|
    double eqDb = 11.5;                          // output EQ and direct EQ
    double toneDb = 11.988;
    double ratioMin = 0.25, ratioMax = 4.0;      // what one decay pass may scale a decay knob by
    double colourGain = 0.8;                     // the share of the late part's colour a tone pass corrects
};

/** The octaves the fine-tune measures decay in. */
inline constexpr std::array<double, 7> kFineTuneBandsHz { 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };

/** What the fine-tune reads from its target: the ISO T30 per octave (NaN where the analysis finds it invalid) and
    the time the broadband decay meets the noise floor (the target's length if it never does). */
struct FineTuneMeasurement
{
    std::array<double, 7> t30 {};
    double tEndS = 4.0;
};

/** The ISO analysis of the 4 s target (unit energy) at the training energy, `isoScale` times it. */
FineTuneMeasurement measureTarget (const std::vector<double>& target, double isoScale);

/** One render-measure-correct pass, as it measured and left the knobs. */
struct FineTunePass
{
    bool decay = true;                       // a decay pass, else a tone (level and colour) pass
    std::array<double, 7> renderedT30 {};    // decay: the render's Schroeder T30
    std::array<double, 7> ratio {};          // decay: measured / rendered, bounded; 1 where either is missing
    double levelDb = 0.0;                    // tone: the late part's level, target over render
    std::array<double, kThird> colourDb {};  // tone: its colour per output-EQ knot, the level removed
    Params after;
    double outLogAfter = 0.0;                // the raw log output level the next pass continues from
};

struct FineTuneResult
{
    Params start;                            // the network's knobs with the measured decay start and the bounds
    Params knobs;                            // after the last pass
    std::vector<FineTunePass> passes;
};

/** Rule finetune_v1, as FDN2FDN scripts/plugin/finetune_ref.py states it and the plugin's validation adopted it
    (docs/decisions/plugin-design-2026-10-29/finetune-validation-2026-10-29.md in FDN2FDN): the measured decay
    start, one decay pass, then two tone passes, each on a circular 4 s render with `options`. `network` holds the
    network's knobs; `target` is the prepared 4 s impulse response at unit energy. Renders and analyses: on a
    worker thread. */
FineTuneResult fineTune (const Params& network, const std::vector<double>& target, const FineTuneMeasurement&,
                         const FineTuneBounds&, const Options&);
} // namespace roommatch::fdnb
