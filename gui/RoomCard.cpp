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
    matchButton.setTooltip ("Choose an impulse response or a voice recording to match its room, as the kind chosen above. "
                            "You can also drop a file anywhere on the window.");
    matchButton.onClick = [this] {
        if (onMatchButton != nullptr)
            onMatchButton();
    };
    examplesButton.setChevron (true);
    examplesButton.setTooltip ("Built-in rooms to start from.");
    examplesButton.onClick = [this] { showExamples(); };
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
    matchAs.setTooltips ({ "Impulse response: the file is the room's answer to a click, a clap or a sweep. The network "
                           "hears its first 4 s, then Fine-tune corrects the decay and colour against it. Choosing this "
                           "matches the last file again this way.",
                           "Reverberant speech: the file is someone talking in the room. The network hears up to eight "
                           "4 s windows of speech; there is no Fine-tune, as there is no response to compare with. "
                           "Choosing this matches the last file again this way. Listen always matches this way." });
    matchAs.onChange = [this] (int index) {
        if (onMatchAsChange != nullptr)
            onMatchAsChange (index == 0);
    };
    questionButton.onClick = [this] {
        if (model != nullptr && onMatchAsChange != nullptr)
            onMatchAsChange (model->kindOfferIsImpulseResponse);
    };
    for (auto* c : std::initializer_list<juce::Component*> { &matchButton, &examplesButton, &matchAs })
        addAndMakeVisible (c);
    addChildComponent (fineTune);
    addChildComponent (fineTuneInfo);
    addChildComponent (questionButton);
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
        matchAs.setAccent (accent);
        matchAs.setSelected (model->matchAsImpulseResponse ? 0 : 1);
        matchAs.setItemEnabled (0, model->impulseResponseChoosable);
        questionButton.setAccent (accent);
        questionButton.setButtonText (model->kindOfferIsImpulseResponse ? "Match as impulse response" : "Match as speech");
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

    // Match as: side by side when both fit, else one above the other.
    matchAsLabelArea = r.removeFromTop (16);
    r.removeFromTop (4);
    const auto sideBySide = matchAs.getIdealWidth() <= static_cast<float> (r.getWidth());
    matchAs.setVertical (! sideBySide);
    matchAs.setBounds (r.removeFromTop (sideBySide ? 30 : 56));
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

    // The question when the last file looked like the other kind: its words, and a button that answers yes.
    const auto asking = model != nullptr && model->kindQuestion.isNotEmpty();
    questionButton.setVisible (asking);
    questionArea = {};
    if (asking)
    {
        const auto textWidth = static_cast<float> (r.getWidth() - 24);
        questionText = noticeLayout (model->kindQuestion, textWidth);
        const auto h = juce::roundToInt (questionText.getHeight()) + 16 + 30 + 10;
        questionArea = r.removeFromTop (h);
        auto inside = questionArea.reduced (10, 8).withTrimmedLeft (3);
        const auto buttonRow = inside.removeFromBottom (30);
        questionButton.setBounds (buttonRow.withWidth (juce::jmin (buttonRow.getWidth(),
                                                                   juce::roundToInt (questionButton.getIdealWidth()))));
        r.removeFromTop (spacing);
    }
    noteArea = r.removeFromTop (36);
    r.removeFromTop (spacing);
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

    // Title (what the file is matched as is the switch below).
    g.setColour (colours::ink);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText ("Reference", titleArea.toFloat(), juce::Justification::centredLeft);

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
    g.drawText ("Match the file as", matchAsLabelArea, juce::Justification::centredLeft, true);

    if (! questionArea.isEmpty())
    {
        auto box = questionArea.toFloat();
        g.setColour (colours::background.withAlpha (0.7f));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (box.removeFromLeft (3.0f), 1.5f);
        questionText.draw (g, box.reduced (10.0f, 8.0f).withTrimmedLeft (1.0f).withHeight (questionText.getHeight()));
    }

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
