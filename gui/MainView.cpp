#include "MainView.hpp"

#include <cmath>

namespace roommatch::ui
{
namespace
{
constexpr int gap = 8;

juce::Colour accentFor (const ViewModel& m)
{
    return m.source == ViewModel::Source::impulseResponse ? colours::fromIr : colours::fromRecording;
}

void drawChip (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Colour c, bool filled)
{
    g.setColour (filled ? c.withAlpha (0.22f) : colours::background);
    g.fillRoundedRectangle (r, r.getHeight() / 2.0f);
    g.setColour (filled ? c : colours::gridStrong);
    g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() / 2.0f, 1.0f);
    g.setColour (filled ? colours::ink : colours::muted);
    g.setFont (font (13.0f, filled ? Weight::semibold : Weight::regular));
    g.drawText (text, r, juce::Justification::centred);
}

void drawButton (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Colour c, bool primary)
{
    g.setColour (primary ? c : colours::background);
    g.fillRoundedRectangle (r, 5.0f);
    if (! primary)
    {
        g.setColour (colours::gridStrong);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
    }
    g.setColour (primary ? colours::background : colours::ink);
    g.setFont (font (14.0f, Weight::semibold));
    g.drawText (text, r, juce::Justification::centred);
}
} // namespace

MainView::MainView()
{
    setLookAndFeel (&lookAndFeel);
    for (auto* c : std::initializer_list<juce::Component*> { &decay, &energy, &relief, &spectrum, &numbers, &knobStrip })
        addAndMakeVisible (c);
    setSize (defaultWidth, defaultHeight);
}

MainView::~MainView()
{
    setLookAndFeel (nullptr);
}

void MainView::setModel (const ViewModel& m)
{
    model = m;
    for (auto* chart : std::initializer_list<ChartPanel*> { &decay, &energy, &relief, &spectrum })
        chart->setModel (&model);
    numbers.setModel (&model);
    knobStrip.setAccent (accentFor (model));
    repaint();
}

void MainView::resized()
{
    auto area = getLocalBounds().reduced (gap);
    headerArea = area.removeFromTop (44);
    statusArea = area.removeFromBottom (26);
    area.removeFromBottom (gap);
    knobStrip.setBounds (area.removeFromBottom (138));
    area.removeFromBottom (gap);
    area.removeFromTop (gap);

    cardArea = area.removeFromLeft (264);
    area.removeFromLeft (gap);
    numbers.setBounds (area.removeFromBottom (38));
    area.removeFromBottom (gap);

    auto top = area.removeFromTop ((area.getHeight() - gap) / 2);
    area.removeFromTop (gap);
    const auto half = (top.getWidth() - gap) / 2;
    decay.setBounds (top.removeFromLeft (half));
    energy.setBounds (top.withTrimmedLeft (gap));
    relief.setBounds (area.removeFromLeft (half));
    spectrum.setBounds (area.withTrimmedLeft (gap));
}

void MainView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    paintHeader (g, headerArea.toFloat());
    paintCard (g, cardArea.toFloat());
    paintStatus (g, statusArea.toFloat());
}

void MainView::paintHeader (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto accent = accentFor (model);
    g.setColour (colours::ink);
    g.setFont (font (22.0f, Weight::bold));
    g.drawText ("AutoRoomMatch", r.removeFromLeft (190.0f), juce::Justification::centredLeft);

    // File and what it was detected as (the user can change the guess).
    auto file = r.removeFromLeft (360.0f).reduced (0.0f, 8.0f);
    g.setFont (font (14.0f));
    g.setColour (colours::ink);
    g.drawText (model.fileName, file.removeFromLeft (200.0f), juce::Justification::centredLeft, true);
    drawChip (g, file.removeFromLeft (150.0f),
              model.source == ViewModel::Source::impulseResponse ? "Impulse response" : "Recording", accent, true);

    // Output and voice on the right; the Monitor switch in the middle.
    auto right = r.removeFromRight (300.0f).reduced (0.0f, 8.0f);
    drawChip (g, right.removeFromRight (90.0f), "Out  " + model.outputText, colours::muted, false);
    right.removeFromRight (8.0f);
    drawChip (g, right.removeFromRight (150.0f), juce::String::fromUTF8 ("\xe2\x96\xb6  ") + model.voiceName, colours::muted, false);

    auto monitor = r.withSizeKeepingCentre (330.0f, 28.0f);
    g.setColour (colours::muted);
    g.setFont (font (13.0f));
    g.drawText ("Monitor", monitor.removeFromLeft (64.0f), juce::Justification::centredLeft);
    const juce::StringArray names { "Reference", "Match", "Dry" };
    const auto active = static_cast<int> (model.monitor);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (monitor, 6.0f);
    const auto w = monitor.getWidth() / 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        const auto cell = monitor.withX (monitor.getX() + w * static_cast<float> (i)).withWidth (w);
        if (i == active)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (cell.reduced (2.0f), 5.0f);
        }
        g.setColour (i == active ? colours::ink : colours::muted);
        g.setFont (font (13.5f, i == active ? Weight::semibold : Weight::regular));
        g.drawText (names[i], cell, juce::Justification::centred);
    }
}

void MainView::paintCard (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto accent = accentFor (model);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 6.0f);
    auto inner = r.reduced (12.0f);

    g.setColour (colours::ink);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText ("Reference", inner.removeFromTop (22.0f), juce::Justification::centredLeft);

    // Envelope of the loaded file (dB), the 4 s windows the network heard shaded.
    auto env = inner.removeFromTop (96.0f);
    g.setColour (colours::background);
    g.fillRoundedRectangle (env, 4.0f);
    if (! model.cardEnvelopeDb.empty())
    {
        for (size_t i = 0; i < model.cardWindowsSec.size(); ++i)
        {
            const auto x0 = env.getX() + env.getWidth() * model.cardWindowsSec[i] / model.cardSeconds;
            const auto x1 = env.getX() + env.getWidth() * juce::jmin (1.0f, (model.cardWindowsSec[i] + 4.0f) / model.cardSeconds);
            g.setColour (accent.withAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> (x0, env.getY(), x1 - x0, env.getHeight()).reduced (1.0f, 0.0f));
            g.setColour (accent);
            g.setFont (font (11.0f, Weight::semibold));
            g.drawText (juce::String (static_cast<int> (i) + 1), juce::Rectangle<float> (x0 + 3.0f, env.getY() + 2.0f, 16.0f, 12.0f),
                        juce::Justification::centredLeft);
        }
        juce::Path p;
        const auto n = model.cardEnvelopeDb.size();
        p.startNewSubPath (env.getX(), env.getBottom());
        for (size_t i = 0; i < n; ++i)
        {
            const auto db = juce::jlimit (-70.0f, 0.0f, model.cardEnvelopeDb[i]);
            p.lineTo (env.getX() + env.getWidth() * static_cast<float> (i) / static_cast<float> (n - 1),
                      env.getBottom() - env.getHeight() * (db + 70.0f) / 70.0f);
        }
        p.lineTo (env.getRight(), env.getBottom());
        p.closeSubPath();
        g.setColour (colours::ink.withAlpha (0.55f));
        g.fillPath (p);
    }
    inner.removeFromTop (10.0f);

    matchHit = inner.removeFromTop (34.0f);
    drawButton (g, matchHit, juce::String::fromUTF8 ("Match a file\xe2\x80\xa6"), accent, true);
    inner.removeFromTop (8.0f);

    // Fine-tune switch (impulse responses only) with its info icon.
    auto fine = inner.removeFromTop (26.0f);
    fineTuneHit = fine.withWidth (118.0f);
    const auto sw = fine.removeFromLeft (38.0f).withSizeKeepingCentre (34.0f, 18.0f);
    const bool fineTune = model.source == ViewModel::Source::impulseResponse && model.fineTuneOn;
    g.setColour (fineTune ? accent : colours::gridStrong);
    g.fillRoundedRectangle (sw, 9.0f);
    g.setColour (colours::ink);
    g.fillEllipse (fineTune ? sw.getRight() - 16.0f : sw.getX() + 2.0f, sw.getY() + 2.0f, 14.0f, 14.0f);
    g.setFont (font (14.0f));
    g.setColour (fineTune ? colours::ink : colours::muted);
    g.drawText ("Fine-tune", fine.removeFromLeft (80.0f), juce::Justification::centredLeft);
    g.setColour (colours::muted);
    g.drawEllipse (fine.getX(), fine.getCentreY() - 7.0f, 14.0f, 14.0f, 1.2f);
    g.setFont (font (11.0f, Weight::bold));
    g.drawText ("i", juce::Rectangle<float> (fine.getX(), fine.getCentreY() - 7.0f, 14.0f, 14.0f), juce::Justification::centred);

    inner.removeFromTop (4.0f);
    g.setFont (font (13.0f));
    g.setColour (colours::muted);
    g.drawText (model.cardNote, inner.removeFromTop (20.0f), juce::Justification::centredLeft);
    inner.removeFromTop (8.0f);
    resetHit = inner.removeFromTop (30.0f);
    drawButton (g, resetHit, "Reset all to match", accent, false);
    inner.removeFromTop (6.0f);
    drawButton (g, inner.removeFromTop (30.0f), "Room details", accent, false);

    // What the colours mean, and what was loaded.
    inner.removeFromTop (14.0f);
    auto legend = inner.removeFromTop (20.0f);
    const auto key = [&] (juce::Colour c, const juce::String& text) {
        g.setColour (c);
        g.fillEllipse (legend.getX(), legend.getCentreY() - 4.0f, 8.0f, 8.0f);
        legend.removeFromLeft (14.0f);
        g.setColour (colours::ink);
        g.setFont (font (13.0f));
        const auto w = juce::GlyphArrangement::getStringWidth (font (13.0f), text) + 16.0f;
        g.drawText (text, legend.removeFromLeft (w), juce::Justification::centredLeft);
    };
    key (colours::ink, "Reference");
    key (accent, "Matched reverb");
    g.setColour (colours::muted);
    g.setFont (font (12.5f));
    g.drawText (model.cardInfo, inner.removeFromTop (20.0f), juce::Justification::centredLeft);

    // Notices in plain words.
    inner.removeFromTop (12.0f);
    for (const auto& n : model.notices)
    {
        auto line = inner.removeFromTop (54.0f);
        g.setColour (colours::background);
        g.fillRoundedRectangle (line, 4.0f);
        g.setColour (colours::fromRecording);
        g.fillRect (line.removeFromLeft (3.0f));
        g.setColour (colours::ink);
        g.setFont (font (12.5f));
        g.drawFittedText (n, line.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 3);
        inner.removeFromTop (6.0f);
    }
}

void MainView::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.position;
    if (fineTuneHit.contains (p) && model.source == ViewModel::Source::impulseResponse && onFineTuneChange != nullptr)
        onFineTuneChange (! model.fineTuneOn);
    else if (resetHit.contains (p) && onResetToMatch != nullptr)
        onResetToMatch();
    else if (matchHit.contains (p) && onMatchButton != nullptr)
        onMatchButton();
}

void MainView::paintStatus (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setFont (font (12.5f));
    g.setColour (colours::muted);
    g.drawText (model.statusLeft, r.reduced (8.0f, 0.0f), juce::Justification::centredLeft);
    g.drawText (model.statusRight, r.reduced (8.0f, 0.0f), juce::Justification::centredRight);
}
} // namespace roommatch::ui
