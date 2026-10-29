#include "Charts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr float titleHeight = 28.0f;

juce::Colour accentFor (const ViewModel& m)
{
    return m.source == ViewModel::Source::impulseResponse ? colours::fromIr : colours::fromRecording;
}

/** Maps a frequency to x on a log axis between lo and hi. */
float logX (float hz, float lo, float hi, juce::Rectangle<float> a)
{
    return a.getX() + a.getWidth() * std::log (hz / lo) / std::log (hi / lo);
}

float linY (float v, float lo, float hi, juce::Rectangle<float> a)
{
    return a.getBottom() - a.getHeight() * (v - lo) / (hi - lo);
}

juce::String hzLabel (float hz)
{
    return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f || juce::exactlyEqual (std::fmod (hz, 1000.0f), 0.0f) ? 0 : 1) + "k"
                         : juce::String (juce::roundToInt (hz));
}

void drawFrequencyGrid (juce::Graphics& g, juce::Rectangle<float> a, float lo, float hi,
                        std::initializer_list<float> marks)
{
    g.setFont (font (11.0f));
    for (const auto hz : marks)
    {
        const auto x = logX (hz, lo, hi, a);
        g.setColour (colours::grid);
        g.drawVerticalLine (juce::roundToInt (x), a.getY(), a.getBottom());
        g.setColour (colours::muted);
        g.drawText (hzLabel (hz), juce::Rectangle<float> (x - 20.0f, a.getBottom() + 2.0f, 40.0f, 14.0f),
                    juce::Justification::centred);
    }
}

void drawValueGrid (juce::Graphics& g, juce::Rectangle<float> a, float lo, float hi, float step,
                    const juce::String& unit)
{
    g.setFont (font (11.0f));
    for (auto v = lo; v <= hi + 1e-6f; v += step)
    {
        const auto y = linY (v, lo, hi, a);
        g.setColour (colours::grid);
        g.drawHorizontalLine (juce::roundToInt (y), a.getX(), a.getRight());
        g.setColour (colours::muted);
        g.drawText (juce::String (v, step < 1.0f ? 1 : 0) + unit, juce::Rectangle<float> (a.getX() - 46.0f, y - 7.0f, 42.0f, 14.0f),
                    juce::Justification::centredRight);
    }
}

void strokeCurve (juce::Graphics& g, const std::vector<float>& xs, const std::vector<float>& ys,
                  const std::function<juce::Point<float> (float, float)>& map, juce::Colour c, float width, bool dashed = false)
{
    juce::Path p;
    bool started = false;
    for (size_t i = 0; i < xs.size() && i < ys.size(); ++i)
    {
        if (! std::isfinite (ys[i]))
        {
            started = false;
            continue;
        }
        const auto pt = map (xs[i], ys[i]);
        if (! started)
            p.startNewSubPath (pt);
        else
            p.lineTo (pt);
        started = true;
    }
    g.setColour (c);
    juce::PathStrokeType stroke (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    if (dashed)
    {
        const float dashes[] { 4.0f, 3.0f };
        juce::Path d;
        stroke.createDashedStroke (d, p, dashes, 2);
        g.fillPath (d);
    }
    else
    {
        g.strokePath (p, stroke);
    }
}
} // namespace

ChartPanel::ChartPanel (juce::String t, juce::StringArray tb, int active)
    : activeTab (active), title (std::move (t)), tabs (std::move (tb))
{
}

void ChartPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (bounds, 6.0f);

    auto header = bounds.removeFromTop (titleHeight).reduced (12.0f, 0.0f);
    g.setColour (colours::ink);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText (title, header, juce::Justification::centredLeft);

    // Tab labels, right-aligned; the active one is underlined.
    g.setFont (font (12.5f));
    auto tabArea = header;
    for (int i = tabs.size(); --i >= 0;)
    {
        const auto w = juce::GlyphArrangement::getStringWidth (font (12.5f), tabs[i]) + 14.0f;
        const auto r = tabArea.removeFromRight (w);
        g.setColour (i == activeTab ? colours::ink : colours::muted);
        g.drawText (tabs[i], r, juce::Justification::centred);
        if (i == activeTab)
            g.fillRect (r.reduced (7.0f, 0.0f).removeFromBottom (2.0f));
    }

    if (model != nullptr)
        paintPlot (g, bounds.reduced (12.0f, 6.0f).withTrimmedLeft (40.0f).withTrimmedBottom (18.0f));
}

// ------------------------------------------------------------------------------------------- decay

DecayChart::DecayChart() : ChartPanel ("Decay time per octave") {}

void DecayChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    const auto accent = accentFor (m);
    auto strip = a.removeFromBottom (26.0f);
    a.removeFromBottom (16.0f);

    float top = 0.5f;
    for (const auto v : m.decayKnob)
        top = juce::jmax (top, v);
    for (const auto v : m.decayReference)
        if (std::isfinite (v))
            top = juce::jmax (top, v);
    top = std::ceil (top * 2.0f) / 2.0f + 0.25f;
    const auto step = top > 3.0f ? 1.0f : 0.5f;

    constexpr float lo = 50.0f, hi = 20000.0f;
    drawFrequencyGrid (g, a, lo, hi, { 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f });
    drawValueGrid (g, a, 0.0f, top, step, " s");

    const auto map = [&] (float hz, float s) { return juce::Point<float> (logX (hz, lo, hi, a), linY (s, 0.0f, top, a)); };
    std::vector<float> knobHz, octaveHz;
    for (int k = 0; k < 9; ++k)
        knobHz.push_back (62.5f * std::pow (2.0f, static_cast<float> (k)));
    for (int k = 0; k < 8; ++k)
        octaveHz.push_back (k == 0 ? 63.0f : 125.0f * std::pow (2.0f, static_cast<float> (k - 1)));

    const std::vector<float> ghost (m.decayKnobAtMatch.begin(), m.decayKnobAtMatch.end());
    const std::vector<float> knob (m.decayKnob.begin(), m.decayKnob.end());
    if (ghost != knob)
        strokeCurve (g, knobHz, ghost, map, accent.withAlpha (0.45f), 1.5f, true);
    strokeCurve (g, knobHz, knob, map, accent, 2.0f);

    for (size_t k = 0; k < 8; ++k)
    {
        if (std::isfinite (m.decayReference[k]))
        {
            const auto p = map (octaveHz[k], m.decayReference[k]);
            g.setColour (colours::ink);
            g.drawEllipse (p.x - 4.5f, p.y - 4.5f, 9.0f, 9.0f, 1.6f);
        }
        if (std::isfinite (m.decayMeasured[k]))
        {
            const auto p = map (octaveHz[k], m.decayMeasured[k]);
            g.setColour (accent);
            g.fillEllipse (p.x - 3.5f, p.y - 3.5f, 7.0f, 7.0f);
        }
    }

    // How much longer (red) or shorter (blue) than the reference each band rings.
    g.setFont (font (11.0f));
    for (size_t k = 0; k < 8; ++k)
    {
        const auto x = logX (octaveHz[k], lo, hi, a);
        const auto cell = juce::Rectangle<float> (x - 22.0f, strip.getY(), 44.0f, strip.getHeight());
        if (! std::isfinite (m.decayReference[k]) || ! std::isfinite (m.decayMeasured[k]))
        {
            g.setColour (colours::muted);
            g.drawText ("n/a", cell, juce::Justification::centred);
            continue;
        }
        const auto pct = 100.0f * (m.decayMeasured[k] / m.decayReference[k] - 1.0f);
        const auto c = pct >= 0.0f ? colours::longer : colours::shorter;
        g.setColour (c.withAlpha (juce::jlimit (0.15f, 0.85f, std::abs (pct) / 40.0f)));
        g.fillRoundedRectangle (cell.reduced (3.0f, 4.0f), 3.0f);
        g.setColour (colours::ink);
        g.drawText ((pct >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (pct)) + "%", cell, juce::Justification::centred);
    }
}

// ------------------------------------------------------------------------------------------- energy

EnergyChart::EnergyChart() : ChartPanel ("Energy decay", { "Curve", "First 100 ms" }) {}

void EnergyChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    if (m.edcTimeSec.empty())
        return;
    const auto accent = accentFor (m);
    const auto tEnd = juce::jmin (m.displaySeconds, m.edcTimeSec.back());
    constexpr float lo = -70.0f, hi = 0.0f;

    drawValueGrid (g, a, lo, hi, 10.0f, "");
    g.setFont (font (11.0f));
    const auto tStep = tEnd > 2.5f ? 1.0f : 0.5f;
    for (auto t = 0.0f; t <= tEnd + 1e-6f; t += tStep)
    {
        const auto x = a.getX() + a.getWidth() * t / tEnd;
        g.setColour (colours::grid);
        g.drawVerticalLine (juce::roundToInt (x), a.getY(), a.getBottom());
        g.setColour (colours::muted);
        g.drawText (juce::String (t, 1) + " s", juce::Rectangle<float> (x - 20.0f, a.getBottom() + 2.0f, 40.0f, 14.0f),
                    juce::Justification::centred);
    }

    const auto map = [&] (float t, float db) { return juce::Point<float> (a.getX() + a.getWidth() * t / tEnd,
                                                                          linY (juce::jlimit (lo, hi, db), lo, hi, a)); };
    const auto shown = static_cast<size_t> (std::upper_bound (m.edcTimeSec.begin(), m.edcTimeSec.end(), tEnd) - m.edcTimeSec.begin());
    const std::vector<float> t (m.edcTimeSec.begin(), m.edcTimeSec.begin() + static_cast<long> (shown));
    strokeCurve (g, t, m.edcReferenceDb, map, colours::ink, 1.8f);
    strokeCurve (g, t, m.edcMatchDb, map, accent, 2.0f);

    if (m.noiseFloorSec > 0.0f)
    {
        const auto x = a.getX() + a.getWidth() * m.noiseFloorSec / tEnd;
        juce::Path line;
        line.startNewSubPath (x, a.getY());
        line.lineTo (x, a.getBottom());
        const float dashes[] { 3.0f, 3.0f };
        juce::Path d;
        juce::PathStrokeType (1.0f).createDashedStroke (d, line, dashes, 2);
        g.setColour (colours::muted);
        g.fillPath (d);
        g.drawText ("noise floor", juce::Rectangle<float> (x + 4.0f, a.getY() + 2.0f, 80.0f, 14.0f), juce::Justification::centredLeft);
    }
}

// ------------------------------------------------------------------------------------------- relief

ReliefChart::ReliefChart() : ChartPanel ("Energy decay relief", { "Reference", "Match", "Difference" }, 1) {}

void ReliefChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    const auto& db = activeTab == 0 ? m.reliefReferenceDb : m.reliefMatchDb;
    if (m.reliefFrames <= 0 || m.reliefBins <= 1 || db.size() < static_cast<size_t> (m.reliefFrames * m.reliefBins))
        return;

    const auto w = juce::jmax (1, juce::roundToInt (a.getWidth())), h = juce::jmax (1, juce::roundToInt (a.getHeight()));
    const auto seconds = juce::jmin (m.displaySeconds, m.reliefSeconds);
    const auto framesShown = juce::jmax (1, juce::roundToInt (static_cast<float> (m.reliefFrames) * seconds / m.reliefSeconds));
    image = juce::Image (juce::Image::RGB, w, h, false);
    const auto fLo = m.reliefFrequencyHz.front(), fHi = m.reliefFrequencyHz.back();
    for (int py = 0; py < h; ++py)
    {
        // pixel row -> frequency (log) -> nearest bin
        const auto hz = fLo * std::pow (fHi / fLo, 1.0f - (static_cast<float> (py) + 0.5f) / static_cast<float> (h));
        const auto it = std::lower_bound (m.reliefFrequencyHz.begin(), m.reliefFrequencyHz.end(), hz);
        const auto bin = static_cast<int> (juce::jlimit<long> (0, m.reliefBins - 1, static_cast<long> (it - m.reliefFrequencyHz.begin())));
        for (int px = 0; px < w; ++px)
        {
            const auto frame = juce::jmin (m.reliefFrames - 1, px * framesShown / w);
            const auto v = db[static_cast<size_t> (frame * m.reliefBins + bin)];
            image.setPixelAt (px, py, std::isfinite (v) ? reliefColour ((v + 90.0f) / 90.0f) : colours::background);
        }
    }
    g.drawImageAt (image, juce::roundToInt (a.getX()), juce::roundToInt (a.getY()));

    g.setFont (font (11.0f));
    g.setColour (colours::muted);
    for (const auto hz : { 100.0f, 1000.0f, 10000.0f })
    {
        const auto y = a.getBottom() - a.getHeight() * std::log (hz / fLo) / std::log (fHi / fLo);
        g.drawText (hzLabel (hz), juce::Rectangle<float> (a.getX() - 46.0f, y - 7.0f, 42.0f, 14.0f), juce::Justification::centredRight);
    }
    const auto step = seconds > 2.5f ? 1.0f : 0.5f;
    for (auto t = 0.0f; t <= seconds + 1e-6f; t += step)
        g.drawText (juce::String (t, step < 1.0f ? 1 : 0) + " s",
                    juce::Rectangle<float> (a.getX() + a.getWidth() * t / seconds - 20.0f, a.getBottom() + 2.0f, 40.0f, 14.0f),
                    juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------- spectrum

SpectrumChart::SpectrumChart() : ChartPanel ("Spectrum", { "Whole", "Direct", "Early", "Late" }) {}

void SpectrumChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    constexpr float lo = 20.0f, hi = 20000.0f, dbLo = -30.0f, dbHi = 15.0f;
    drawFrequencyGrid (g, a, lo, hi, { 50.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f, 10000.0f });
    drawValueGrid (g, a, dbLo, dbHi, 10.0f, "");
    const auto map = [&] (float hz, float db) { return juce::Point<float> (logX (hz, lo, hi, a), linY (juce::jlimit (dbLo, dbHi, db), dbLo, dbHi, a)); };
    // Drawn at about 1/6 octave (a 5-point mean of the 1/24-octave data): finer ripple is unreadable here.
    const auto smooth = [] (const std::vector<float>& v) {
        std::vector<float> out (v.size(), std::numeric_limits<float>::quiet_NaN());
        for (size_t i = 2; i + 2 < v.size(); ++i)
            out[i] = (v[i - 2] + v[i - 1] + v[i] + v[i + 1] + v[i + 2]) / 5.0f;
        return out;
    };
    strokeCurve (g, m.spectrumFrequencyHz, smooth (m.spectrumReferenceDb), map, colours::ink, 1.6f);
    strokeCurve (g, m.spectrumFrequencyHz, smooth (m.spectrumMatchDb), map, accentFor (m), 1.8f);
}

// ------------------------------------------------------------------------------------------- numbers

void NumbersRow::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    if (model == nullptr || model->numbers.empty())
        return;

    auto area = bounds.reduced (12.0f, 0.0f);
    const auto cell = area.getWidth() / static_cast<float> (model->numbers.size());
    for (const auto& n : model->numbers)
    {
        auto r = area.removeFromLeft (cell);
        juce::AttributedString s;
        s.append (n.label + "  ", font (13.0f), colours::muted);
        s.append (n.match, font (14.5f, Weight::semibold), colours::ink);
        if (n.reference.isNotEmpty())
            s.append ("  (" + n.reference + ")", font (13.0f), colours::muted);
        s.setJustification (juce::Justification::centredLeft);
        s.draw (g, r);
    }
}
} // namespace roommatch::ui
