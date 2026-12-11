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
    r.removeFromTop (10);
    titleArea = r.removeFromTop (22);
    r.removeFromTop (8);

    // The display: the file's name, its envelope and what it is.
    screenArea = r.removeFromTop (6 + 20 + 4 + 76 + 4 + 18 + 6).expanded (6, 0);
    auto inside = screenArea.reduced (10, 6);
    fileArea = inside.removeFromTop (20);
    inside.removeFromTop (4);
    envelopeArea = inside.removeFromTop (76);
    inside.removeFromTop (4);
    infoArea = inside.removeFromTop (18);
    r.removeFromTop (16);

    // Match as: side by side when both fit, else one above the other.
    matchAsLabelArea = r.removeFromTop (16);
    r.removeFromTop (6);
    const auto sideBySide = matchAs.getIdealWidth() <= static_cast<float> (r.getWidth());
    matchAs.setVertical (! sideBySide);
    matchAs.setBounds (r.removeFromTop (sideBySide ? 32 : 60));
    r.removeFromTop (spacing + 6);

    auto buttons = r.removeFromTop (36);
    examplesButton.setBounds (buttons.removeFromRight (104));
    buttons.removeFromRight (spacing);
    matchButton.setBounds (buttons);
    r.removeFromTop (2 * spacing);

    const auto showFineTune = model != nullptr && model->fineTuneAvailable;
    fineTune.setVisible (showFineTune);
    fineTuneInfo.setVisible (showFineTune);
    if (showFineTune)
    {
        auto row = r.removeFromTop (30);
        fineTune.setBounds (row.removeFromLeft (juce::roundToInt (38.0f + textWidth (font (14.0f, Weight::semibold), fineTune.getButtonText()))));
        row.removeFromLeft (4);
        fineTuneInfo.setBounds (row.removeFromLeft (22));
        r.removeFromTop (6);
    }

    // The question when the last file looked like the other kind: its words, and a button that answers yes.
    const auto asking = model != nullptr && model->kindQuestion.isNotEmpty();
    questionButton.setVisible (asking);
    questionArea = {};
    if (asking)
    {
        const auto textWidth = static_cast<float> (r.getWidth() - 24);
        questionText = noticeLayout (model->kindQuestion, textWidth);
        const auto h = juce::roundToInt (questionText.getHeight()) + 16 + 32 + 10;
        questionArea = r.removeFromTop (h);
        auto box = questionArea.reduced (10, 8).withTrimmedLeft (3);
        const auto buttonRow = box.removeFromBottom (32);
        questionButton.setBounds (buttonRow.withWidth (juce::jmin (buttonRow.getWidth(),
                                                                   juce::roundToInt (questionButton.getIdealWidth()))));
        r.removeFromTop (spacing);
    }
    noteArea = r.removeFromTop (36);
    r.removeFromTop (spacing);
    noticesArea = r.withTrimmedBottom (pad);
}

void RoomCard::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    paintModule (g, getLocalBounds().toFloat().withTrimmedBottom (1.0f));
    if (model == nullptr)
        return;
    const auto& m = *model;
    const auto accent = accentFor (m);

    // Title (what the file is matched as is the switch below).
    paintSectionTitle (g, "REFERENCE", titleArea.toFloat(), colours::ink.withAlpha (0.86f), true, 12.5f);

    paintScreen (g, screenArea.toFloat());
    g.setColour (colours::ink);
    g.setFont (font (14.0f, Weight::semibold));
    g.drawText (m.fileName, fileArea, juce::Justification::centredLeft, true);

    // The loaded file's envelope (dB), the 4 s windows the network heard shaded.
    const auto env = envelopeArea.toFloat();
    g.setColour (colours::grid);
    for (int i = 1; i < 4; ++i)
        g.fillRect (env.getX(), env.getY() + env.getHeight() * static_cast<float> (i) / 4.0f, env.getWidth(), 1.0f);
    if (! m.cardEnvelopeDb.empty() && m.cardSeconds > 0.0f)
    {
        g.saveState();
        g.reduceClipRegion (envelopeArea);
        for (size_t i = 0; i < m.cardWindowsSec.size(); ++i)
        {
            const auto x0 = env.getX() + env.getWidth() * m.cardWindowsSec[i] / m.cardSeconds;
            const auto x1 = env.getX() + env.getWidth() * juce::jmin (1.0f, (m.cardWindowsSec[i] + 4.0f) / m.cardSeconds);
            g.setColour (accent.withAlpha (0.14f));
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
        g.setGradientFill (juce::ColourGradient (colours::ink.withAlpha (0.6f), 0.0f, env.getY(), colours::ink.withAlpha (0.25f), 0.0f, env.getBottom(), false));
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
    paintSectionTitle (g, "MATCH THE FILE AS", matchAsLabelArea.toFloat(), colours::muted, false, 10.5f);

    if (! questionArea.isEmpty())
    {
        auto box = questionArea.toFloat();
        paintTray (g, box, 5.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (box.removeFromLeft (3.0f).reduced (0.0f, 4.0f), 1.5f);
        questionText.draw (g, box.reduced (10.0f, 8.0f).withTrimmedLeft (1.0f).withHeight (questionText.getHeight()));
    }

    g.setFont (font (13.0f));
    g.setColour (colours::muted);
    g.drawFittedText (m.cardNote, noteArea, juce::Justification::centredLeft, 2, 1.0f);

    // Notices in plain words, as many as fit.
    auto area = noticesArea.toFloat();
    for (const auto& n : m.notices)
    {
        const auto layout = noticeLayout (n, area.getWidth() - 24.0f);
        const auto h = layout.getHeight() + 16.0f;
        if (h > area.getHeight())
            break;
        auto box = area.removeFromTop (h);
        paintTray (g, box, 5.0f);
        g.setColour (colours::notice);
        g.fillRoundedRectangle (box.removeFromLeft (3.0f).reduced (0.0f, 4.0f), 1.5f);
        layout.draw (g, box.reduced (10.0f, 8.0f).withTrimmedLeft (1.0f));
        area.removeFromTop (static_cast<float> (spacing));
    }
}
} // namespace roommatch::ui
