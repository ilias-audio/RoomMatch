#pragma once

#include <vector>

#include "ViewModel.hpp"

namespace roommatch::ui::quick
{
/** Fills the view model's graphs and numbers from a reference IR and the matched reverb's IR (both 48 kHz, the
    same length). Light stand-ins for core/analysis (the ISO port), used until it is merged. */
void analyse (const std::vector<double>& reference, const std::vector<double>& match, ViewModel& model);
} // namespace roommatch::ui::quick
