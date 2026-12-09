#include "RoomCard.hpp"

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int pad = 2 * spacing;
constexpr float noticeFont = 13.0f;

juce::TextLayout noticeLayout (const juce::String& text, float width)
{
    juce::AttributedString s;
    s.append (text, font (noticeFont), colours::ink);
    juce::TextLayout layout;
    layout.createLayout (s, width);
    return layout;
}
} // namespace

RoomCard::RoomCard()
{
    setOpaque (true);
    matchButton.setTooltip ("Choose an impulse response or a voice recording to match its room. You can also drop a file anywhere on the window.");
    matchButton.onClick = [this] {
        if (onMatchButton != nullptr)
            onMatchButton();
    };
    examplesButton.setChevron (true);
    examplesButton.setTooltip ("Built-in rooms to start from.");
    examplesButton.onClick = [this] { showExamples(); };
    resetButton.setTooltip ("Return every control that comes from the match to it. Pre-delay, width, the cuts, mix and output stay.");
    resetButton.onClick = [this] {
        if (onResetToMatch != nullptr)
            onResetToMatch();
    };
    fineTune.onClick = [this] {
        if (model == nullptr)
            return;
        // Shown at once; the model confirms it at its next update.
        fineTune.setToggleState (! model->fineTuneOn, juce::dontSendNotification);
        if (onFineTuneChange != nullptr)
            onFineTuneChange (! model->fineTuneOn);
    };
    fineTuneInfo.setTooltip ("Fine-tune corrects the network's decay and colour against the impulse response itself. "
                             "Off: the network's guess alone.");
    for (auto* c : std::initializer_list<juce::Component*> { &matchButton, &examplesButton, &resetButton })
        addAndMakeVisible (c);
    addChildComponent (fineTune);
    addChildComponent (fineTuneInfo);
}

void RoomCard::setModel (const ViewModel* m)
{
    model = m;
    if (model != nullptr)
    {
        const auto accent = accentFor (*model);
        matchButton.setAccent (accent);
        examplesButton.setEnabled (! model->examples.isEmpty());
        fineTune.setAccent (accent);
        fineTune.setToggleState (model->fineTuneOn, juce::dontSendNotification);
    }
    resized();
    repaint();
}

void RoomCard::showExamples()
{
    if (model == nullptr || model->examples.isEmpty())
        return;
    juce::PopupMenu menu;
    for (int i = 0; i < model->examples.size(); ++i)
        menu.addItem (i + 1, model->examples[i], true, i == model->exampleIndex);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&examplesButton).withMinimumWidth (examplesButton.getWidth()),
                        [safe = juce::Component::SafePointer<RoomCard> (this)] (int result) {
                            if (safe != nullptr && result > 0 && safe->onExample != nullptr)
                                safe->onExample (result - 1);
                        });
}

void RoomCard::resized()
{
    auto r = getLocalBounds().reduced (pad, 0);
    r.removeFromTop (14);
    titleArea = r.removeFromTop (24);
    r.removeFromTop (4);
    fileArea = r.removeFromTop (20);
    r.removeFromTop (spacing + 2);
    envelopeArea = r.removeFromTop (80);
    r.removeFromTop (6);
    infoArea = r.removeFromTop (18);
    r.removeFromTop (spacing + 4);

    auto buttons = r.removeFromTop (34);
    examplesButton.setBounds (buttons.removeFromRight (104));
    buttons.removeFromRight (spacing);
    matchButton.setBounds (buttons);
    r.removeFromTop (2 * spacing);

    const auto showFineTune = model != nullptr && model->fineTuneAvailable;
    fineTune.setVisible (showFineTune);
    fineTuneInfo.setVisible (showFineTune);
    if (showFineTune)
    {
        auto row = r.removeFromTop (26);
        fineTune.setBounds (row.removeFromLeft (124));
        fineTuneInfo.setBounds (row.removeFromLeft (22));
        r.removeFromTop (4);
    }
    noteArea = r.removeFromTop (36);
    r.removeFromTop (spacing);
    resetButton.setBounds (r.removeFromTop (32));
    r.removeFromTop (2 * spacing);
    legendArea = r.removeFromTop (18);
    r.removeFromTop (2 * spacing);
    noticesArea = r.withTrimmedBottom (pad);
}

void RoomCard::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    if (model == nullptr)
        return;
    const auto& m = *model;
    const auto accent = accentFor (m);

    // Title, and what the file was detected as.
    auto title = titleArea.toFloat();
    g.setColour (colours::ink);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText ("Reference", title, juce::Justification::centredLeft);
    const auto kind = m.source == ViewModel::Source::impulseResponse ? juce::String ("Impulse response") : juce::String ("Recording");
    const auto chipFont = font (12.0f, Weight::semibold);
    const auto chip = title.removeFromRight (textWidth (chipFont, kind) + 20.0f).withSizeKeepingCentre (textWidth (chipFont, kind) + 20.0f, 20.0f);
    g.setColour (accent.withAlpha (0.16f));
    g.fillRoundedRectangle (chip, 10.0f);
    g.setColour (accent.withAlpha (0.8f));
    g.drawRoundedRectangle (chip.reduced (0.5f), 10.0f, 1.0f);
    g.setColour (colours::ink);
    g.setFont (chipFont);
    g.drawText (kind, chip, juce::Justification::centred);

    g.setColour (colours::ink.withAlpha (0.9f));
    g.setFont (font (13.5f));
    g.drawText (m.fileName, fileArea, juce::Justification::centredLeft, true);

    // The loaded file's envelope (dB), the 4 s windows the network heard shaded.
    const auto env = envelopeArea.toFloat();
    g.setColour (colours::background);
    g.fillRoundedRectangle (env, 6.0f);
    if (! m.cardEnvelopeDb.empty() && m.cardSeconds > 0.0f)
    {
        g.saveState();
        g.reduceClipRegion (envelopeArea);
        for (size_t i = 0; i < m.cardWindowsSec.size(); ++i)
        {
            const auto x0 = env.getX() + env.getWidth() * m.cardWindowsSec[i] / m.cardSeconds;
            const auto x1 = env.getX() + env.getWidth() * juce::jmin (1.0f, (m.cardWindowsSec[i] + 4.0f) / m.cardSeconds);
            g.setColour (accent.withAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> (x0, env.getY(), x1 - x0, env.getHeight()).reduced (1.0f, 0.0f));
            g.setColour (accent);
            g.setFont (font (11.5f, Weight::semibold));
            g.drawText (juce::String (static_cast<int> (i) + 1), juce::Rectangle<float> (x0 + 4.0f, env.getY() + 2.0f, 16.0f, 13.0f),
                        juce::Justification::centredLeft);
        }
        juce::Path p;
        const auto n = m.cardEnvelopeDb.size();
        p.startNewSubPath (env.getX(), env.getBottom());
        for (size_t i = 0; i < n; ++i)
        {
            const auto db = juce::jlimit (-70.0f, 0.0f, std::isfinite (m.cardEnvelopeDb[i]) ? m.cardEnvelopeDb[i] : -70.0f);
            p.lineTo (env.getX() + env.getWidth() * static_cast<float> (i) / static_cast<float> (juce::jmax<size_t> (1, n - 1)),
                      env.getBottom() - (env.getHeight() - 4.0f) * (db + 70.0f) / 70.0f);
        }
        p.lineTo (env.getRight(), env.getBottom());
        p.closeSubPath();
        g.setColour (colours::ink.withAlpha (0.5f));
        g.fillPath (p);
        g.restoreState();
    }
    else
    {
        g.setColour (colours::faint);
        g.setFont (font (12.5f));
        g.drawText ("Drop a file to see it here", env, juce::Justification::centred);
    }

    g.setColour (colours::muted);
    g.setFont (font (12.5f));
    g.drawText (m.cardInfo, infoArea, juce::Justification::centredLeft, true);

    g.setFont (font (13.0f));
    g.setColour (colours::muted);
    g.drawFittedText (m.cardNote, noteArea, juce::Justification::centredLeft, 2, 1.0f);

    // What the colours mean.
    auto legend = legendArea.toFloat();
    const auto key = [&] (juce::Colour c, const juce::String& text, bool ring) {
        const auto dot = juce::Rectangle<float> (legend.getX(), legend.getCentreY() - 4.5f, 9.0f, 9.0f);
        g.setColour (c);
        if (ring)
            g.drawEllipse (dot.reduced (0.8f), 1.6f);
        else
            g.fillEllipse (dot);
        legend.removeFromLeft (16.0f);
        g.setColour (colours::ink);
        g.setFont (font (13.0f));
        const auto w = textWidth (font (13.0f), text) + 18.0f;
        g.drawText (text, legend.removeFromLeft (w), juce::Justification::centredLeft);
    };
    key (colours::ink, "Reference", true);
    key (accent, "Matched reverb", false);

    // Notices in plain words, as many as fit.
    auto area = noticesArea.toFloat();
    for (const auto& n : m.notices)
    {
        const auto layout = noticeLayout (n, area.getWidth() - 24.0f);
        const auto h = layout.getHeight() + 16.0f;
        if (h > area.getHeight())
            break;
        auto box = area.removeFromTop (h);
        g.setColour (colours::background.withAlpha (0.7f));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (colours::notice);
        g.fillRoundedRectangle (box.removeFromLeft (3.0f), 1.5f);
        layout.draw (g, box.reduced (10.0f, 8.0f).withTrimmedLeft (1.0f));
        area.removeFromTop (static_cast<float> (spacing));
    }
}
} // namespace roommatch::ui
