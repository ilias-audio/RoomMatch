#pragma once

#include <memory>
#include <vector>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A reference response analysed once (core/analysis, the port of the research code's ISO analysis), for the graphs
    of every reverb compared with it. */
struct ReferenceAnalysis;

/** `reference`: 48 kHz at unit energy. The ISO analysis's thresholds are absolute, so it reads responses scaled by
    `isoScale` to the training energy (the model bundle's calibration.iso_scale). */
std::shared_ptr<const ReferenceAnalysis> analyseReference (const std::vector<double>& reference, double isoScale);

/** Fills the view model's graphs and numbers from a matched reverb's response (48 kHz, unit energy, the reference's
    length) and the reference's analysis, if there is one (a voice recording has no reference: its curves are then
    NaN or empty). The reference's relief stops at its noise floor. */
void fillGraphs (ViewModel&, const ReferenceAnalysis*, const std::vector<double>& match, double isoScale);
} // namespace roommatch::ui
