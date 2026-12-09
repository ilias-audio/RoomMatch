#include "LearnSketches.hpp"

#include <cmath>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Justification j,
            juce::Colour c = colours::muted)
{
    g.setColour (c);
    g.setFont (font (11.5f));
    g.drawText (text, r, j, false);
}

void arrowHead (juce::Graphics& g, juce::Point<float> tip, float angle, juce::Colour c)
{
    juce::Path p;
    p.addTriangle (0.0f, 0.0f, -7.0f, -4.0f, -7.0f, 4.0f);
    g.setColour (c);
    g.fillPath (p, juce::AffineTransform::rotation (angle).translated (tip));
}

/** A decaying burst of thin lines, like the tail of an impulse response (the same every time). */
void tail (juce::Graphics& g, juce::Rectangle<float> r, float baseline, float height, float decay, juce::Colour c, int seed)
{
    juce::Random rng (seed);
    g.setColour (c);
    for (auto x = r.getX(); x < r.getRight(); x += 2.0f)
    {
        const auto t = (x - r.getX()) / r.getWidth();
        const auto h = height * std::exp (-decay * t) * (0.3f + 0.7f * rng.nextFloat());
        g.fillRect (juce::Rectangle<float> (x, baseline - h, 1.1f, h));
    }
}

void impulseResponse (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto plot = r.reduced (14.0f, 10.0f);
    const auto labels = plot.removeFromBottom (14.0f);
    plot.removeFromBottom (4.0f);
    const auto base = plot.getBottom();
    const auto xAt = [&] (float f) { return plot.getX() + plot.getWidth() * f; };
    const auto spike = [&] (float f, float h, float w, juce::Colour c) {
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (xAt (f) - w / 2.0f, base - plot.getHeight() * h, w, plot.getHeight() * h));
    };
    g.setColour (colours::gridStrong);
    g.fillRect (juce::Rectangle<float> (plot.getX(), base, plot.getWidth(), 1.0f));
    spike (0.03f, 1.0f, 2.5f, colours::ink);
    const float early[][2] { { 0.10f, 0.56f }, { 0.135f, 0.38f }, { 0.16f, 0.47f }, { 0.195f, 0.3f }, { 0.225f, 0.37f }, { 0.255f, 0.26f } };
    for (const auto& e : early)
        spike (e[0], e[1], 2.0f, accent);
    tail (g, plot.withTrimmedLeft (0.29f * plot.getWidth()), base, 0.3f * plot.getHeight(), 4.0f, accent.withAlpha (0.75f), 7);

    label (g, "direct", labels.withWidth (60.0f), juce::Justification::centredLeft, colours::ink);
    label (g, "early reflections", juce::Rectangle<float> (xAt (0.18f) - 60.0f, labels.getY(), 120.0f, labels.getHeight()),
           juce::Justification::centred);
    label (g, "a dense tail dying away", juce::Rectangle<float> (xAt (0.62f) - 80.0f, labels.getY(), 160.0f, labels.getHeight()),
           juce::Justification::centred);
}

void decayPerOctave (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto plot = r.reduced (14.0f, 12.0f);
    const auto top = plot.getY() + 4.0f, floor = plot.getBottom() - 6.0f;
    const float dashes[] { 3.0f, 3.0f };
    juce::Path line, dashed;
    line.startNewSubPath (plot.getX(), floor);
    line.lineTo (plot.getRight(), floor);
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dashes, 2);
    g.setColour (colours::muted);
    g.fillPath (dashed);
    label (g, juce::String::fromUTF8 ("60 dB down"), juce::Rectangle<float> (plot.getRight() - 90.0f, floor + 1.0f, 90.0f, 14.0f),
           juce::Justification::centredRight);

    struct Band
    {
        const char* name;
        float end, alpha;
    };
    const Band bands[] { { "low", 0.88f, 1.0f }, { "middle", 0.6f, 0.75f }, { "high", 0.34f, 0.5f } };
    for (const auto& b : bands)
    {
        const auto end = juce::Point<float> (plot.getX() + b.end * plot.getWidth(), floor);
        g.setColour (accent.withAlpha (b.alpha));
        g.drawLine ({ { plot.getX(), top }, end }, 2.0f);
        g.fillEllipse (end.x - 3.0f, end.y - 3.0f, 6.0f, 6.0f);
        label (g, b.name, juce::Rectangle<float> (end.x - 40.0f, floor - 20.0f, 36.0f, 14.0f), juce::Justification::centredRight,
               accent.withAlpha (juce::jmax (0.7f, b.alpha)));
    }
}

void matchingFlow (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    const auto area = r.reduced (10.0f, 0.0f);
    const juce::StringArray boxes { "4 s of sound", "small network", "about 130 parameters", "reverb" };
    constexpr float arrow = 16.0f;
    const auto w = (area.getWidth() - 3.0f * arrow) / 4.0f;
    const auto h = juce::jmin (48.0f, area.getHeight() - 16.0f);
    auto x = area.getX();
    for (int i = 0; i < boxes.size(); ++i)
    {
        const auto box = juce::Rectangle<float> (x, area.getCentreY() - h / 2.0f, w, h);
        g.setColour (i == 1 ? accent.withAlpha (0.2f) : colours::raised);
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (i == 1 ? accent : colours::gridStrong);
        g.drawRoundedRectangle (box.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (colours::ink);
        g.setFont (font (11.5f, i == 1 ? Weight::semibold : Weight::regular));
        g.drawFittedText (boxes[i], box.reduced (4.0f, 2.0f).toNearestInt(), juce::Justification::centred, 2, 1.0f);
        x += w;
        if (i < boxes.size() - 1)
        {
            g.setColour (colours::muted);
            g.drawLine (x + 3.0f, box.getCentreY(), x + arrow - 4.0f, box.getCentreY(), 1.2f);
            arrowHead (g, { x + arrow - 2.0f, box.getCentreY() }, 0.0f, colours::muted);
            x += arrow;
        }
    }
}

void insideTheReverb (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto area = r.reduced (14.0f, 10.0f);
    const auto caption = area.removeFromBottom (14.0f);
    area.removeFromBottom (6.0f);
    const auto side = area.getHeight();
    const auto matrix = juce::Rectangle<float> (area.getRight() - 64.0f - side, area.getY(), side, side);
    const auto lines = area.withRight (matrix.getX() - 30.0f).withTrimmedLeft (14.0f);

    // Eight delay lines of different lengths.
    const float lengths[] { 0.62f, 0.95f, 0.48f, 0.8f, 0.7f, 0.55f, 0.88f, 0.4f };
    const auto rowH = lines.getHeight() / 8.0f;
    for (int i = 0; i < 8; ++i)
    {
        const auto y = lines.getY() + rowH * (static_cast<float> (i) + 0.5f);
        g.setColour (accent.withAlpha (0.8f));
        g.fillRoundedRectangle (juce::Rectangle<float> (lines.getX(), y - 1.75f, lines.getWidth() * lengths[i], 3.5f), 1.5f);
    }

    // The mixing matrix: every line feeds every other, with signs.
    const auto cell = side / 8.0f;
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 8; ++j)
        {
            const auto positive = (juce::countNumberOfBits (static_cast<juce::uint32> (i & j)) % 2) == 0;
            g.setColour (positive ? juce::Colour (0xffe8875b).withAlpha (0.8f) : juce::Colour (0xff4f8fe6).withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float> (matrix.getX() + cell * static_cast<float> (j), matrix.getY() + cell * static_cast<float> (i), cell, cell)
                            .reduced (0.6f));
        }

    // Lines into the matrix, and the matrix back into the lines underneath.
    const auto mid = area.getCentreY();
    g.setColour (colours::muted);
    g.drawLine (lines.getRight() + 4.0f, mid, matrix.getX() - 6.0f, mid, 1.2f);
    arrowHead (g, { matrix.getX() - 3.0f, mid }, 0.0f, colours::muted);
    const auto loopY = caption.getCentreY();
    juce::Path back;
    back.startNewSubPath (matrix.getX() + 0.2f * side, matrix.getBottom() + 2.0f);
    back.lineTo (matrix.getX() + 0.2f * side, loopY);
    back.lineTo (area.getX() + 2.0f, loopY);
    back.lineTo (area.getX() + 2.0f, mid);
    back.lineTo (lines.getX() - 6.0f, mid);
    g.strokePath (back, juce::PathStrokeType (1.2f, juce::PathStrokeType::mitered));
    arrowHead (g, { lines.getX() - 2.0f, mid }, 0.0f, colours::muted);

    // Labels on the loop's bottom edge, on a patch of the background so the line does not cross them.
    const auto tag = [&] (const juce::String& text, float centreX) {
        const auto w = textWidth (font (11.5f), text) + 10.0f;
        const auto box = juce::Rectangle<float> (centreX - w / 2.0f, loopY - 7.0f, w, 14.0f);
        g.setColour (colours::panel);
        g.fillRect (box);
        label (g, text, box, juce::Justification::centred);
    };
    tag ("8 delay lines, fed back", lines.getCentreX());
    label (g, "mixing", juce::Rectangle<float> (matrix.getRight() + 8.0f, matrix.getCentreY() - 14.0f, 60.0f, 14.0f), juce::Justification::centredLeft);
    label (g, "matrix", juce::Rectangle<float> (matrix.getRight() + 8.0f, matrix.getCentreY(), 60.0f, 14.0f), juce::Justification::centredLeft);
}

void listenAndCompare (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto area = r.reduced (14.0f, 10.0f);
    const auto half = (area.getWidth() - 40.0f) / 2.0f;
    const auto left = area.removeFromLeft (half);
    const auto right = area.removeFromRight (half);
    const auto draw = [&] (juce::Rectangle<float> box, const juce::String& name, juce::Colour c, int seed) {
        auto plot = box;
        const auto title = plot.removeFromBottom (14.0f);
        plot.removeFromBottom (4.0f);
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), 2.0f, plot.getHeight()));
        tail (g, plot.withTrimmedLeft (6.0f), plot.getBottom(), 0.55f * plot.getHeight(), 3.0f, c.withAlpha (0.8f), seed);
        label (g, name, title, juce::Justification::centredLeft, c);
    };
    draw (left, "Reference: the room", colours::ink, 3);
    draw (right, "Match: the reverb", accent, 5);
    g.setColour (colours::muted);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText (juce::String::fromUTF8 ("\xe2\x87\x84"), area.withTrimmedBottom (18.0f), juce::Justification::centred);
}

void parametric (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto area = r.reduced (14.0f, 12.0f);
    const auto rowH = area.getHeight() / 2.0f;
    auto first = area.removeFromTop (rowH);
    label (g, juce::String::fromUTF8 ("Convolution: 192 000 numbers (4 s at 48 kHz)"), first.removeFromTop (16.0f),
           juce::Justification::centredLeft, colours::ink);
    g.setColour (colours::ink.withAlpha (0.45f));
    g.fillRoundedRectangle (first.withHeight (9.0f).withY (first.getY() + 3.0f), 2.0f);
    auto second = area;
    label (g, "The match: about 130 numbers you can change", second.removeFromTop (16.0f), juce::Justification::centredLeft, accent);
    g.setColour (accent);
    g.fillRoundedRectangle (second.withHeight (9.0f).withY (second.getY() + 3.0f).withWidth (3.0f), 1.5f);
}

void listenToTheRoom (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    auto area = r.reduced (14.0f, 10.0f);
    const auto caption = area.removeFromBottom (14.0f);
    area.removeFromBottom (4.0f);
    const auto mid = area.getCentreY();

    // Speech: syllables in bursts with pauses between phrases.
    juce::Random rng (11);
    g.setColour (colours::ink.withAlpha (0.6f));
    for (auto x = area.getX(); x < area.getRight(); x += 2.0f)
    {
        const auto t = x - area.getX();
        const auto phrase = std::sin (0.021f * t) > -0.45f ? 1.0f : 0.06f;
        const auto syllable = std::pow (std::abs (std::sin (0.09f * t)), 1.5f);
        const auto h = 0.48f * area.getHeight() * phrase * syllable * (0.35f + 0.65f * rng.nextFloat());
        g.fillRect (juce::Rectangle<float> (x, mid - h, 1.1f, 2.0f * h + 1.0f));
    }

    // The 4 s windows the network uses, each refining the match.
    const auto w = area.getWidth() / 3.0f - 6.0f;
    for (int i = 0; i < 3; ++i)
    {
        const auto box = juce::Rectangle<float> (area.getX() + static_cast<float> (i) * (w + 9.0f), area.getY(), w, area.getHeight());
        g.setColour (accent.withAlpha (0.13f));
        g.fillRect (box);
        g.setColour (accent);
        g.setFont (font (11.0f, Weight::semibold));
        g.drawText (juce::String (i + 1), box.reduced (4.0f, 2.0f), juce::Justification::topLeft);
    }
    label (g, "each 4 s of speech refines the match", caption, juce::Justification::centredLeft);
}
} // namespace

void drawLearnSketch (juce::Graphics& g, int step, juce::Rectangle<float> area, juce::Colour accent)
{
    if (area.getHeight() < 40.0f)
        return;
    g.setColour (colours::background.withAlpha (0.55f));
    g.fillRoundedRectangle (area, 6.0f);
    switch (step)
    {
        case 0: impulseResponse (g, area, accent); break;
        case 1: decayPerOctave (g, area, accent); break;
        case 2: matchingFlow (g, area, accent); break;
        case 3: insideTheReverb (g, area, accent); break;
        case 4: listenAndCompare (g, area, accent); break;
        case 5: parametric (g, area, accent); break;
        case 6: listenToTheRoom (g, area, accent); break;
        default: break;
    }
}
} // namespace roommatch::ui
