#include "MainView.hpp"

#include <cmath>
#include <cstring>

namespace roommatch::ui
{
namespace
{
constexpr int headerHeight = 56;
constexpr int statusHeight = 28;
constexpr int knobHeight = 138;
constexpr int cardWidth = 272;
constexpr int learnWidth = 380;
constexpr int numbersRowHeight = 44;

// Exact comparisons: bit for bit, so NaN (not measured) equals NaN and an unchanged vector never reads as new data.
bool same (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0);
}

template <std::size_t N>
bool same (const std::array<float, N>& a, const std::array<float, N>& b)
{
    return std::memcmp (a.data(), b.data(), N * sizeof (float)) == 0;
}

bool same (float a, float b)
{
    return std::memcmp (&a, &b, sizeof a) == 0;
}

bool same (const ViewModel::Param* a, const ViewModel::Param* b)
{
    if (a == nullptr || b == nullptr)
        return a == b;
    return same (a->value, b->value) && same (a->lo, b->lo) && same (a->hi, b->hi) && same (a->neutral, b->neutral)
           && a->text == b->text && a->logScale == b->logScale && a->fromMatch == b->fromMatch;
}

bool sameNumbers (const std::vector<ViewModel::Number>& a, const std::vector<ViewModel::Number>& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].label != b[i].label || a[i].match != b[i].match || a[i].reference != b[i].reference || a[i].tooltip != b[i].tooltip)
            return false;
    return true;
}
} // namespace

// ------------------------------------------------------------------------------------------- LearnFrame

MainView::LearnFrame::LearnFrame()
{
    setInterceptsMouseClicks (false, true);
}

void MainView::LearnFrame::resized()
{
    for (auto* c : getChildren())
        c->setBounds (getLocalBounds().reduced (margin));
    shadow = {};
}

void MainView::LearnFrame::paint (juce::Graphics& g)
{
    if (! shadow.isValid() && getWidth() > 2 * margin && getHeight() > 2 * margin)
    {
        // Rendered once per size: a blur is too slow to redo whenever the panel repaints.
        shadow = juce::Image (juce::Image::ARGB, getWidth(), getHeight(), true);
        juce::Graphics sg (shadow);
        juce::Path p;
        p.addRoundedRectangle (getLocalBounds().reduced (margin).toFloat(), 10.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 22, { -4, 6 }).drawForPath (sg, p);
    }
    if (shadow.isValid())
        g.drawImageAt (shadow, 0, 0);
}

// ------------------------------------------------------------------------------------------- MainView

MainView::MainView()
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    addAndMakeVisible (stage);

    for (auto* c : std::initializer_list<juce::Component*> { &header, &card, &decay, &energy, &numbers, &knobStrip })
        stage.addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &tone, &spectrum, &bands, &relief, &enginePage, &learnFrame })
        stage.addChildComponent (c);
    learnFrame.addChildComponent (learnPanel);

    const auto forward = [this] (const juce::String& id, float v, Gesture g) { edit (id, v, g); };
    header.onEdit = forward;
    knobStrip.onEdit = forward;
    decay.onEdit = forward;
    tone.onEdit = forward;
    enginePage.onEdit = forward;
    learnPanel.onEdit = forward;

    header.onPage = [this] (Page p) { setPage (p); };
    header.onLearn = [this] { setLearnOpen (! isLearnOpen()); };
    header.onListen = [this] {
        if (onListen != nullptr)
            onListen();
    };
    card.onMatchButton = [this] {
        if (onMatchButton != nullptr)
            onMatchButton();
    };
    header.onResetToMatch = [this] {
        if (onResetToMatch != nullptr)
            onResetToMatch();
    };
    card.onExample = [this] (int index) {
        if (onExample != nullptr)
            onExample (index);
    };
    card.onMatchAsChange = [this] (bool impulseResponse) {
        if (onMatchAsChange != nullptr)
            onMatchAsChange (impulseResponse);
    };
    card.onFineTuneChange = [this] (bool on) {
        if (onFineTuneChange != nullptr)
            onFineTuneChange (on);
    };
    decay.onResetParameter = [this] (const juce::String& id) {
        if (onResetParameter != nullptr)
            onResetParameter (id);
    };
    // Pressing a decay point on the Tune page shows that octave's decay curves, unless the relief is up.
    decay.onBandPicked = [this] (int band) {
        if (page != Page::tune || band >= 8)
            return;
        bands.selectBand (band);
        if (tuneView == TuneView::spectrum)
            setTuneView (TuneView::bands);
    };
    for (auto* chart : std::initializer_list<ChartPanel*> { &spectrum, &bands, &relief })
        chart->onTabChange = [this] (int index) { setTuneView (static_cast<TuneView> (index)); };
    learnPanel.onClose = [this] { setLearnOpen (false); };
    learnPanel.onShowPage = [this] (Page p) { setPage (p); };
    learnPanel.onListen = [this] {
        if (onListen != nullptr)
            onListen();
    };

    for (auto* chart : std::initializer_list<ChartPanel*> { &decay, &energy, &tone, &spectrum, &bands, &relief })
        chart->setModel (&model);
    numbers.setModel (&model);
    card.setModel (&model);
    enginePage.setModel (&model);
    learnPanel.setModel (&model);

    // Tooltips live inside the scaled stage, so they scale with the rest of the interface.
    tooltips = std::make_unique<juce::TooltipWindow> (&stage, 600);

    header.setPage (page);
    setSize (defaultWidth, defaultHeight);
}

MainView::~MainView()
{
    tooltips.reset();
    setLookAndFeel (nullptr);
}

void MainView::edit (const juce::String& id, float value, Gesture g)
{
    if (onEdit != nullptr)
        onEdit (id, value, g);
}

void MainView::setModel (const ViewModel& m)
{
    // What changed, by the parts of the interface that draw it.
    const auto all = ! hasModel || m.source != model.source;
    bool decayBands = true;
    for (int k = 0; k < 9 && decayBands; ++k)
    {
        const auto id = "decayBand" + juce::String (k);
        decayBands = same (m.param (id), model.param (id));
    }
    const auto decayChanged = all || ! decayBands || ! same (m.decayKnob, model.decayKnob) || ! same (m.decayKnobAtMatch, model.decayKnobAtMatch)
                              || ! same (m.decayMeasured, model.decayMeasured) || ! same (m.decayReference, model.decayReference);
    const auto timeChanged = ! same (m.displaySeconds, model.displaySeconds);
    const auto energyChanged = all || timeChanged || ! same (m.edcTimeSec, model.edcTimeSec) || ! same (m.edcReferenceDb, model.edcReferenceDb)
                               || ! same (m.edcMatchDb, model.edcMatchDb) || ! same (m.noiseFloorSec, model.noiseFloorSec);
    bool toneBands = true;
    for (int k = 0; k < 9 && toneBands; ++k)
    {
        const auto id = "toneBand" + juce::String (k);
        toneBands = same (m.param (id), model.param (id));
    }
    const auto toneChanged = all || ! toneBands || ! same (m.engine.toneDb, model.engine.toneDb)
                             || ! same (m.engine.toneDbAtMatch, model.engine.toneDbAtMatch)
                             || ! same (m.toneVsReferenceDb, model.toneVsReferenceDb) || ! same (m.toneForReferenceDb, model.toneForReferenceDb);
    bool bandCurves = true;
    for (size_t k = 0; k < m.bandDecay.size() && bandCurves; ++k)
    {
        const auto &a = m.bandDecay[k], &b = model.bandDecay[k];
        bandCurves = same (a.referenceDb, b.referenceDb) && same (a.matchDb, b.matchDb) && same (a.referenceIntercept, b.referenceIntercept)
                     && same (a.referenceSlope, b.referenceSlope) && same (a.matchIntercept, b.matchIntercept)
                     && same (a.matchSlope, b.matchSlope) && a.referenceIsT30 == b.referenceIsT30 && a.matchIsT30 == b.matchIsT30
                     && same (a.referenceFloorSec, b.referenceFloorSec);
    }
    const auto bandsChanged = all || ! bandCurves || ! same (m.decayMeasured, model.decayMeasured) || ! same (m.decayReference, model.decayReference);
    const auto reliefData = all || m.reliefFrames != model.reliefFrames || m.reliefBins != model.reliefBins
                            || ! same (m.reliefSeconds, model.reliefSeconds) || ! same (m.reliefFrequencyHz, model.reliefFrequencyHz)
                            || ! same (m.reliefMatchDb, model.reliefMatchDb) || ! same (m.reliefReferenceDb, model.reliefReferenceDb);
    const auto spectrumChanged = all || ! same (m.spectrumFrequencyHz, model.spectrumFrequencyHz)
                                 || ! same (m.spectrumReferenceDb, model.spectrumReferenceDb) || ! same (m.spectrumMatchDb, model.spectrumMatchDb);
    const auto numbersChanged = all || ! sameNumbers (m.numbers, model.numbers);
    const auto cardChanged = all || m.fileName != model.fileName || ! same (m.cardEnvelopeDb, model.cardEnvelopeDb)
                             || ! same (m.cardSeconds, model.cardSeconds) || ! same (m.cardWindowsSec, model.cardWindowsSec)
                             || m.cardNote != model.cardNote || m.cardInfo != model.cardInfo || m.fineTuneOn != model.fineTuneOn
                             || m.fineTuneAvailable != model.fineTuneAvailable || m.notices != model.notices
                             || m.examples != model.examples || m.exampleIndex != model.exampleIndex;
    const auto statusChanged = all || m.statusLeft != model.statusLeft || m.statusRight != model.statusRight;
    const auto relayout = m.numbers.size() != model.numbers.size();

    model = m;
    hasModel = true;
    if (relayout)
        layout();

    header.setModel (model);
    knobStrip.setModel (model);
    if (cardChanged)
        card.setModel (&model);
    if (decayChanged)
        decay.repaint();
    if (energyChanged)
        energy.repaint();
    if (toneChanged)
        tone.repaint();
    if (spectrumChanged)
        spectrum.repaint();
    if (bandsChanged)
        bands.repaint();
    if (reliefData)
        relief.dataChanged();
    else if (timeChanged)
        relief.repaint();
    if (numbersChanged)
        numbers.repaint();
    if (statusChanged)
        stage.repaint (statusArea);
    enginePage.setModel (&model);
    learnPanel.setModel (&model);
}

void MainView::setPage (Page p)
{
    page = p;
    header.setPage (p);
    layout();
    stage.repaint();
}

void MainView::setTuneView (TuneView v)
{
    tuneView = v;
    // Each lower chart carries the same tabs; a click moved the clicked chart's tab, so each goes back to its own.
    spectrum.setActiveTab (static_cast<int> (TuneView::spectrum));
    bands.setActiveTab (static_cast<int> (TuneView::bands));
    relief.setActiveTab (static_cast<int> (TuneView::relief));
    layout();
}

void MainView::selectDecayBand (int band)
{
    bands.selectBand (band);
}

void MainView::setLearnOpen (bool open)
{
    learnPanel.setVisible (open);
    learnFrame.setVisible (open);
    header.setLearnOpen (open);
    if (open)
        learnFrame.toFront (false);
    tooltips->toFront (false);
}

std::vector<juce::Slider*> MainView::parameterSliders()
{
    std::vector<juce::Slider*> out;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (auto* s = dynamic_cast<juce::Slider*> (child); s != nullptr && s->getComponentID().isNotEmpty())
                out.push_back (s);
            walk (*child);
        }
    };
    walk (*this);
    return out;
}

void MainView::resized()
{
    const auto w = static_cast<float> (getWidth()), h = static_cast<float> (getHeight());
    uiScale = juce::jlimit (0.75f, 2.0f, juce::jmin (w / static_cast<float> (defaultWidth), h / static_cast<float> (defaultHeight)));
    stage.setTransform (juce::AffineTransform::scale (uiScale));
    stage.setBounds (0, 0, static_cast<int> (std::ceil (w / uiScale)), static_cast<int> (std::ceil (h / uiScale)));
    layout();
}

void MainView::layout()
{
    auto area = stage.getLocalBounds();
    header.setBounds (area.removeFromTop (headerHeight));
    statusArea = area.removeFromBottom (statusHeight);
    auto content = area.reduced (spacing);

    const auto match = page == Page::match, tune = page == Page::tune, engine = page == Page::engine;
    knobStrip.setVisible (! engine);
    card.setVisible (match);
    decay.setVisible (! engine);
    energy.setVisible (match);
    numbers.setVisible (! engine);
    tone.setVisible (tune);
    spectrum.setVisible (tune && tuneView == TuneView::spectrum);
    bands.setVisible (tune && tuneView == TuneView::bands);
    relief.setVisible (tune && tuneView == TuneView::relief);
    enginePage.setVisible (engine);

    if (! engine)
    {
        knobStrip.setBounds (content.removeFromBottom (knobHeight));
        content.removeFromBottom (spacing);
    }

    if (match)
    {
        // The card, then the decay chart (it takes any extra width) and a column of energy decay over the numbers.
        card.setBounds (content.removeFromLeft (cardWidth));
        content.removeFromLeft (spacing);
        auto column = content.removeFromRight (juce::jlimit (340, 480, juce::roundToInt (0.38f * static_cast<float> (content.getWidth()))));
        content.removeFromRight (spacing);
        decay.setBounds (content);
        numbers.setListLayout (true);
        numbers.setBounds (column.removeFromBottom (NumbersRow::listHeight (juce::jmax (7, static_cast<int> (model.numbers.size())))));
        column.removeFromBottom (spacing);
        energy.setBounds (column);
    }
    else if (tune)
    {
        // Decay and tone side by side (their octaves line up), the chosen view under them, the numbers at the bottom.
        numbers.setListLayout (false);
        numbers.setBounds (content.removeFromBottom (numbersRowHeight));
        content.removeFromBottom (spacing);
        auto top = content.removeFromTop (juce::roundToInt (0.57f * static_cast<float> (content.getHeight() - spacing)));
        content.removeFromTop (spacing);
        const auto half = (top.getWidth() - spacing) / 2;
        decay.setBounds (top.removeFromLeft (half));
        top.removeFromLeft (spacing);
        tone.setBounds (top);
        for (auto* c : std::initializer_list<juce::Component*> { &spectrum, &bands, &relief })
            c->setBounds (content);
    }
    else
    {
        enginePage.setBounds (content);
    }

    // The Learn panel: over the right-hand side, from under the header to the bottom.
    const auto panel = juce::Rectangle<int> (stage.getWidth() - spacing - learnWidth, headerHeight + spacing, learnWidth,
                                             stage.getHeight() - headerHeight - 2 * spacing);
    learnFrame.setBounds (panel.expanded (LearnFrame::margin));
}

void MainView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void MainView::paintStage (juce::Graphics& g)
{
    // The chassis: a little lighter towards the top, as if lit from above.
    const auto all = stage.getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (lift (colours::background, 0.025f), 0.0f, all.getY(), colours::background, 0.0f, all.getBottom(), false));
    g.fillAll();
    const auto status = statusArea.toFloat();
    if (! g.clipRegionIntersects (statusArea))
        return;
    g.setColour (colours::headerBar.darker (0.3f));
    g.fillRect (status);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.fillRect (status.withHeight (1.0f));
    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.fillRect (status.withHeight (1.0f).translated (0.0f, 1.0f));
    g.setFont (font (12.5f));
    g.setColour (colours::muted);
    const auto text = status.reduced (2.0f * spacing, 0.0f);
    const auto rightW = juce::jmin (text.getWidth() * 0.5f, textWidth (font (12.5f), model.statusRight) + 8.0f);
    g.drawText (model.statusRight, text.withTrimmedLeft (text.getWidth() - rightW), juce::Justification::centredRight, true);
    g.drawText (model.statusLeft, text.withTrimmedRight (rightW + 2.0f * spacing), juce::Justification::centredLeft, true);
}
} // namespace roommatch::ui
