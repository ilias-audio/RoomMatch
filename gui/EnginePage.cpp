#include "EnginePage.hpp"

#include <cmath>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int gap = 8;

juce::String minus (float v, int decimals)
{
    return (v < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") : juce::String()) + juce::String (std::abs (v), decimals);
}
/** A sketch of the early reflections' timing from the engine's values: the direct sound, the gap before the first
    reflection (onset), and reflections thickening and fading by 60 dB over their length. The positions of the
    reflections are a fixed pattern, not the engine's. */
void paintEarlyTimeline (juce::Graphics& g, juce::Rectangle<float> r, const ViewModel& m, juce::Colour accent)
{
    const auto onset = juce::jmax (0.0f, m.engine.earlyOnsetMs), length = juce::jmax (1.0f, m.engine.earlyLengthMs);
    const auto span = 1.12f * (onset + length);
    auto plot = r.reduced (2.0f, 0.0f);
    const auto labels = plot.removeFromBottom (14.0f);
    plot.removeFromTop (4.0f);
    const auto xAt = [&] (float ms) { return plot.getX() + plot.getWidth() * ms / span; };
    const auto base = plot.getBottom();

    g.setColour (colours::background.withAlpha (0.6f));
    g.fillRoundedRectangle (plot.withTrimmedBottom (-2.0f), 3.0f);
    g.setColour (colours::ink);
    g.fillRect (juce::Rectangle<float> (xAt (0.0f) + 1.0f, plot.getY() + 2.0f, 2.0f, plot.getHeight() - 2.0f));

    // Echoes grow denser with time (their number rises with the square of the time) and fade by 60 dB over the
    // length; heights are in dB re the direct sound, 60 dB of range.
    juce::Random rng (5);
    g.setColour (accent);
    for (int i = 0; i < 110; ++i)
    {
        const auto t = onset + length * std::cbrt (rng.nextFloat());
        const auto db = m.engine.earlyLevelDb - 60.0f * (t - onset) / length - 8.0f * rng.nextFloat();
        const auto h = (plot.getHeight() - 4.0f) * juce::jlimit (0.0f, 1.0f, 1.0f + db / 60.0f);
        g.fillRect (juce::Rectangle<float> (xAt (t), base - h, 1.2f, h));
    }

    // Marks under the sketch: the direct sound, the first reflection and where they have faded by 60 dB.
    g.setFont (font (11.0f));
    g.setColour (colours::muted);
    g.drawText ("direct", juce::Rectangle<float> (plot.getX(), labels.getY(), 50.0f, labels.getHeight()), juce::Justification::centredLeft);
    const auto end = xAt (onset + length);
    g.drawText ("onset", juce::Rectangle<float> (juce::jmax (xAt (onset) - 4.0f, plot.getX() + 44.0f), labels.getY(), 50.0f, labels.getHeight()),
                juce::Justification::centredLeft);
    g.drawText (juce::String::fromUTF8 ("60 dB down"), juce::Rectangle<float> (end - 80.0f, labels.getY(), 80.0f, labels.getHeight()),
                juce::Justification::centredRight);
    g.setColour (colours::gridStrong);
    g.fillRect (juce::Rectangle<float> (end, plot.getY() + 2.0f, 1.0f, plot.getHeight() - 2.0f));
}
} // namespace

EnginePage::EnginePage()
    : directBlock ("Direct sound",
                   "The sound that travels straight from the source. Louder against the room sounds closer; "
                   "pre-delay holds the room back after it.",
                   { { "direct", "Level" }, { "predelay", "Pre-delay" } }),
      earlyBlock ("Early reflections",
                  "The first echoes from nearby walls: when they start, how long they last, how quickly they "
                  "thicken (as in a room of that volume) and how loud they are.",
                  { { "earlyOnset", "Onset" }, { "earlyLength", "Length" }, { "earlyDensity", "Volume" }, { "early", "Level" } })
{
    directBlock.info = [] (const ViewModel& m) {
        const auto* extra = m.param ("predelay");
        const auto arrives = juce::jmax (0.0f, m.engine.predelayMs - (extra != nullptr ? extra->value : 0.0f));
        return "It arrives after " + juce::String (arrives, 1) + " ms, through a path gain of " + minus (m.engine.directDb, 1)
               + " dB.";
    };
    earlyBlock.info = [] (const ViewModel& m) {
        return "They start " + juce::String (m.engine.earlyOnsetMs, 1) + " ms after the direct sound, fade within "
               + juce::String (juce::roundToInt (m.engine.earlyLengthMs)) + " ms, and grow as dense as in a "
               + juce::String (juce::roundToInt (m.engine.roomVolumeM3)) + juce::String::fromUTF8 (" m\xc2\xb3 room.");
    };

    earlyBlock.extra = [] (juce::Graphics& g, juce::Rectangle<float> r, const ViewModel& m, juce::Colour accent) {
        paintEarlyTimeline (g, r, m, accent);
    };

    for (auto* c : std::initializer_list<juce::Component*> { &directBlock, &earlyBlock, &linesBlock, &matrixBlock,
                                                             &toneBlock, &impulseBlock })
        addAndMakeVisible (c);
    const auto forward = [this] (const juce::String& id, float v, Gesture g) {
        if (onEdit != nullptr)
            onEdit (id, v, g);
    };
    linesBlock.onEdit = forward;
    toneBlock.onEdit = forward;
}

EnginePage::~EnginePage() = default;

void EnginePage::setModel (const ViewModel* m)
{
    model = m;
    for (auto* b : std::initializer_list<engine::Block*> { &directBlock, &earlyBlock, &linesBlock, &matrixBlock,
                                                           &toneBlock, &impulseBlock })
        b->setModel (model);

    // The info lines under the knobs carry numbers: lay out again only if one now wraps onto more or fewer lines.
    if (directBlock.preferredHeight (directBlock.getWidth()) != laidOutDirectHeight
        || earlyBlock.preferredHeight (earlyBlock.getWidth()) != laidOutEarlyHeight)
        resized();
}

void EnginePage::resized()
{
    auto area = getLocalBounds();
    const auto w = area.getWidth(), h = area.getHeight();

    // The impulse response along the bottom, the signal flow above it: the direct sound and early reflections on the
    // left, the delay lines in the middle, the mixing matrix and the tone EQ on the right.
    impulseBlock.setBounds (area.removeFromBottom (juce::jlimit (150, 260, juce::roundToInt (0.3f * static_cast<float> (h)))));
    area.removeFromBottom (gap);
    const auto leftW = juce::jlimit (204, 300, juce::roundToInt (0.19f * static_cast<float> (w)));
    const auto rightW = juce::jlimit (250, 400, juce::roundToInt (0.245f * static_cast<float> (w)));
    auto left = area.removeFromLeft (leftW);
    area.removeFromLeft (gap);
    auto right = area.removeFromRight (rightW);
    area.removeFromRight (gap);
    linesBlock.setBounds (area);

    laidOutDirectHeight = directBlock.preferredHeight (leftW);
    laidOutEarlyHeight = earlyBlock.preferredHeight (leftW);
    directBlock.setBounds (left.removeFromTop (juce::jmin (laidOutDirectHeight, left.getHeight() / 2)));
    left.removeFromTop (gap);
    earlyBlock.setBounds (left);

    const auto matrixH = juce::jmin (matrixBlock.preferredHeight (rightW), right.getHeight() - gap - 120);
    matrixBlock.setBounds (right.removeFromTop (matrixH));
    right.removeFromTop (gap);
    toneBlock.setBounds (right);
}

void EnginePage::paint (juce::Graphics&) {}
} // namespace roommatch::ui
