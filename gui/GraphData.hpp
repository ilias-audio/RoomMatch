#pragma once

#include <memory>
#include <vector>

#include "ViewModel.hpp"
#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::ui
{
/** A reference response analysed once (core/analysis, the port of the research code's ISO analysis), for the graphs
    of every reverb compared with it. */
struct ReferenceAnalysis;

/** `reference`: 48 kHz at unit energy. The ISO analysis's thresholds are absolute, so it reads responses scaled by
    `isoScale` to the training energy (the model bundle's calibration.iso_scale). */
std::shared_ptr<const ReferenceAnalysis> analyseReference (const std::vector<double>& reference, double isoScale);

/** Fills the view model's graphs and numbers from a matched reverb's response (48 kHz, unit energy, the reference's
    length), rendered from `rendered`, and the reference's analysis, if there is one (a voice recording has no
    reference: its curves are then NaN or empty). The reference's relief stops at its noise floor. */
void fillGraphs (ViewModel&, const ReferenceAnalysis*, const std::vector<double>& match, double isoScale,
                 const fdnb::Params& rendered);

/** The Engine page's data: the reverb the engine runs (`effective`, after every control) against the knob set the
    controls act on (`atMatch`). `extraPredelayMs`: the Pre-delay control, which acts outside the model. */
void fillEngine (ViewModel&, const fdnb::Params& effective, const fdnb::Params& atMatch, double extraPredelayMs);

/** A control's host value as text in its own units (what the host displays): "x1.25", "+2.0 dB", "120 ms", "Off". */
juce::String formatControl (const juce::String& id, double hostValue);

/** Every continuous control into `m.params`. Its text is the value the engine runs (`effective`), not the trim on
    the match: decays in seconds, levels in dB, Size as its factor, Diffusion as how evenly the matrix mixes, Low and
    High as the tone EQ's end bands, the lines' gains as the network's signed gains, angles in degrees. Pre-delay,
    width, the cuts, mix and output read as themselves. Its tooltip says what it does exactly, its matched value
    (`atMatch`) and the change on it. Direct, Early and Late read `m.partLevels`, from the last render (their trims
    until there is one).
    Also sets `m.editedFromMatch`. The plugin's switches (Direct mode, Monitor, Audition) are added by the caller. */
void fillParams (ViewModel& m, const fdnb::Controls&, const fdnb::Params& effective, const fdnb::Params& atMatch);
} // namespace roommatch::ui
