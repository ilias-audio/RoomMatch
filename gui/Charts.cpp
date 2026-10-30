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

/** Why a comparison has nothing to show. */
juce::String noReferenceNote (const ViewModel& m)
{
    return m.source == ViewModel::Source::recording ? "A recording has no impulse response to compare with."
                                                    : "No reference loaded: drop the impulse response again to compare with it.";
}

/** A short caption in the plot's top corner, saying what the tab shows. */
void drawCaption (juce::Graphics& g, juce::Rectangle<float> a, const juce::String& text, juce::Justification where)
{
    g.setColour (colours::muted);
    g.setFont (font (11.5f));
    g.drawText (text, a.reduced (6.0f, 2.0f).removeFromTop (14.0f), where);
}

// The relief's Difference tab saturates at this many dB either way.
constexpr float differenceRangeDb = 12.0f;

/** Diverging colours for a level difference in [-1, 1] of the range: blue where the match is weaker (it decays
    sooner), red where it is stronger (it rings longer), a dark neutral near 0. */
juce::Colour differenceColour (float t)
{
    const auto neutral = colours::gridStrong;
    t = juce::jlimit (-1.0f, 1.0f, t);
    return neutral.interpolatedWith (t >= 0.0f ? colours::longer : colours::shorter, std::abs (t));
}
} // namespace

ChartPanel::ChartPanel (juce::String t, juce::StringArray tb, int active)
    : activeTab (active), title (std::move (t)), tabs (std::move (tb))
{
}

void ChartPanel::resized()
{
    // Tab labels, right-aligned in the title row.
    auto tabArea = getLocalBounds().toFloat().removeFromTop (titleHeight).reduced (12.0f, 0.0f);
    tabAreas.assign (static_cast<size_t> (tabs.size()), {});
    for (int i = tabs.size(); --i >= 0;)
        tabAreas[static_cast<size_t> (i)] = tabArea.removeFromRight (juce::GlyphArrangement::getStringWidth (font (12.5f), tabs[i]) + 14.0f);
}

juce::Rectangle<float> ChartPanel::tabBounds (int index) const
{
    return juce::isPositiveAndBelow (index, static_cast<int> (tabAreas.size())) ? tabAreas[static_cast<size_t> (index)]
                                                                               : juce::Rectangle<float>();
}

int ChartPanel::tabAt (juce::Point<float> p) const
{
    for (size_t i = 0; i < tabAreas.size(); ++i)
        if (tabAreas[i].contains (p))
            return static_cast<int> (i);
    return -1;
}

void ChartPanel::mouseDown (const juce::MouseEvent& e)
{
    if (const auto i = tabAt (e.position); i >= 0 && i != activeTab)
        setActiveTab (i);
}

void ChartPanel::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (tabAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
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

    // Tab labels; the active one is underlined.
    g.setFont (font (12.5f));
    for (size_t i = 0; i < tabAreas.size(); ++i)
    {
        const auto active = static_cast<int> (i) == activeTab;
        g.setColour (active ? colours::ink : colours::muted);
        g.drawText (tabs[static_cast<int> (i)], tabAreas[i], juce::Justification::centred);
        if (active)
            g.fillRect (tabAreas[i].reduced (7.0f, 0.0f).removeFromBottom (2.0f));
    }

    if (model != nullptr)
        paintPlot (g, bounds.reduced (12.0f, 6.0f).withTrimmedLeft (40.0f).withTrimmedBottom (18.0f));
}

void ChartPanel::paintNote (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text) const
{
    g.setColour (colours::muted);
    g.setFont (font (13.0f));
    g.drawFittedText (text, area.reduced (20.0f).toNearestInt(), juce::Justification::centred, 3);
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
    if (activeTab == 1)
    {
        paintFirst100ms (g, a);
        return;
    }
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

void EnergyChart::paintFirst100ms (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    if (m.earlyMatchDb.empty())
        return;
    const auto accent = accentFor (m);
    constexpr float tEnd = 100.0f, lo = -60.0f;     // ms; the data's floor
    auto hi = 0.0f;                                 // the match may peak above the reference's loudest frame
    for (const auto v : m.earlyMatchDb)
        if (std::isfinite (v))
            hi = juce::jmax (hi, v);
    hi = std::ceil (hi / 10.0f) * 10.0f;

    drawValueGrid (g, a, lo, hi, 10.0f, "");
    g.setFont (font (11.0f));
    for (auto t = 0.0f; t <= tEnd + 1e-3f; t += 20.0f)
    {
        const auto x = a.getX() + a.getWidth() * t / tEnd;
        g.setColour (colours::grid);
        g.drawVerticalLine (juce::roundToInt (x), a.getY(), a.getBottom());
        g.setColour (colours::muted);
        g.drawText (juce::String (juce::roundToInt (t)) + " ms", juce::Rectangle<float> (x - 22.0f, a.getBottom() + 2.0f, 44.0f, 14.0f),
                    juce::Justification::centred);
    }

    // Each 1 ms frame drawn flat across its millisecond, so single reflections show as steps rather than spikes.
    const auto steps = [] (const std::vector<float>& db, std::vector<float>& t, std::vector<float>& v) {
        t.clear();
        v.clear();
        for (size_t j = 0; j < db.size(); ++j)
        {
            t.insert (t.end(), { static_cast<float> (j), static_cast<float> (j + 1) });
            v.insert (v.end(), { db[j], db[j] });
        }
    };
    const auto map = [&] (float t, float db) { return juce::Point<float> (a.getX() + a.getWidth() * t / tEnd,
                                                                          linY (juce::jlimit (lo, hi, db), lo, hi, a)); };
    std::vector<float> t, v;
    steps (m.earlyReferenceDb, t, v);
    strokeCurve (g, t, v, map, colours::ink, 1.4f);
    steps (m.earlyMatchDb, t, v);
    strokeCurve (g, t, v, map, accent, 1.6f);
    drawCaption (g, a, m.earlyReferenceDb.empty() ? "1 ms frames, dB re the loudest" : "1 ms frames, dB re the reference's loudest",
                 juce::Justification::centredRight);
}

// ------------------------------------------------------------------------------------------- relief

ReliefChart::ReliefChart() : ChartPanel ("Energy decay relief", { "Reference", "Match", "Difference" }, 1) {}

void ReliefChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    const auto difference = activeTab == 2;
    const auto& db = activeTab == 0 ? m.reliefReferenceDb : difference ? m.reliefDifferenceDb : m.reliefMatchDb;
    if (m.reliefFrames <= 0 || m.reliefBins <= 1)
        return;
    if (db.size() < static_cast<size_t> (m.reliefFrames * m.reliefBins))
    {
        if (activeTab != 1)
            paintNote (g, a, noReferenceNote (m));
        return;
    }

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
            image.setPixelAt (px, py, ! std::isfinite (v) ? colours::background
                                      : difference        ? differenceColour (v / differenceRangeDb)
                                                          : reliefColour ((v + 90.0f) / 90.0f));
        }
    }
    g.drawImageAt (image, juce::roundToInt (a.getX()), juce::roundToInt (a.getY()));

    if (difference)
    {
        // The key, in the top right corner, where the map is usually past the reference's noise floor.
        const auto box = juce::Rectangle<float> (a.getRight() - 186.0f, a.getY() + 6.0f, 180.0f, 46.0f);
        g.setColour (colours::panel.withAlpha (0.9f));
        g.fillRoundedRectangle (box, 4.0f);
        auto inner = box.reduced (8.0f, 4.0f);
        g.setFont (font (11.0f));
        g.setColour (colours::muted);
        g.drawText ("Match minus reference", inner.removeFromTop (13.0f), juce::Justification::centred);
        const auto bar = inner.removeFromTop (8.0f).reduced (4.0f, 0.0f);
        for (int px = 0; px < juce::roundToInt (bar.getWidth()); ++px)
        {
            g.setColour (differenceColour (2.0f * (static_cast<float> (px) + 0.5f) / bar.getWidth() - 1.0f));
            g.fillRect (bar.getX() + static_cast<float> (px), bar.getY(), 1.0f, bar.getHeight());
        }
        inner.removeFromTop (2.0f);
        const auto range = juce::String (juce::roundToInt (differenceRangeDb));
        g.drawText (juce::String::fromUTF8 ("\xe2\x88\x92") + range + " dB", inner, juce::Justification::centredLeft);
        g.drawText ("0", inner, juce::Justification::centred);
        g.drawText ("+" + range + " dB", inner, juce::Justification::centredRight);
    }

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
    // The windows' third octaves swing wider than the whole response, and their caption needs the top line.
    constexpr float lo = 20.0f, hi = 20000.0f, dbLo = -30.0f;
    const auto dbHi = activeTab > 0 ? 20.0f : 15.0f;
    drawFrequencyGrid (g, a, lo, hi, { 50.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f, 10000.0f });
    drawValueGrid (g, a, dbLo, dbHi, 10.0f, "");
    const auto map = [&] (float hz, float db) { return juce::Point<float> (logX (hz, lo, hi, a), linY (juce::jlimit (dbLo, dbHi, db), dbLo, dbHi, a)); };
    if (activeTab > 0)
    {
        // A window of each response, at third octaves: few enough points to mark each one, as the decay graph does.
        const auto& w = m.spectrumWindows[static_cast<size_t> (juce::jlimit (0, 2, activeTab - 1))];
        const auto accent = accentFor (m);
        strokeCurve (g, w.frequencyHz, w.referenceDb, map, colours::ink, 1.4f);
        strokeCurve (g, w.frequencyHz, w.matchDb, map, accent, 1.6f);
        for (size_t i = 0; i < w.frequencyHz.size(); ++i)
        {
            if (i < w.referenceDb.size() && std::isfinite (w.referenceDb[i]))
            {
                const auto p = map (w.frequencyHz[i], w.referenceDb[i]);
                g.setColour (colours::ink);
                g.drawEllipse (p.x - 3.5f, p.y - 3.5f, 7.0f, 7.0f, 1.3f);
            }
            if (i < w.matchDb.size() && std::isfinite (w.matchDb[i]))
            {
                const auto p = map (w.frequencyHz[i], w.matchDb[i]);
                g.setColour (accent);
                g.fillEllipse (p.x - 2.75f, p.y - 2.75f, 5.5f, 5.5f);
            }
        }
        static const char* const captions[] { "Direct sound: -0.5 to 2.5 ms around the peak, third octaves, dB re 1 kHz",
                                              "Early reflections: 2.5 to 50 ms after the peak, third octaves, dB re 1 kHz",
                                              "Late reverb: 50 ms after the peak to the noise floor, third octaves, dB re 1 kHz" };
        drawCaption (g, a, captions[juce::jlimit (0, 2, activeTab - 1)], juce::Justification::centredLeft);
        return;
    }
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

juce::String NumbersRow::getTooltip()
{
    if (model == nullptr || model->numbers.empty())
        return {};
    const auto cell = (static_cast<float> (getWidth()) - 24.0f) / static_cast<float> (model->numbers.size());
    const auto i = static_cast<int> ((static_cast<float> (getMouseXYRelative().x) - 12.0f) / cell);
    if (i < 0 || i >= static_cast<int> (model->numbers.size()))
        return {};
    const auto& n = model->numbers[static_cast<std::size_t> (i)];
    return n.tooltip + ": the reverb " + n.match
           + (n.reference.isNotEmpty() && n.reference != "n/a" ? ", the reference " + n.reference : juce::String());
}
} // namespace roommatch::ui
