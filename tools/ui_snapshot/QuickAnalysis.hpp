#pragma once

#include <vector>

#include "ViewModel.hpp"

namespace roommatch::snapshot
{
/** Fills the view model's graphs and numbers from a reference IR and the matched reverb's IR (both 48 kHz).
    Light stand-ins for core/analysis (the ISO port), good enough to review the layout. */
void analyse (const std::vector<double>& reference, const std::vector<double>& match, ui::ViewModel& model);
} // namespace roommatch::snapshot
