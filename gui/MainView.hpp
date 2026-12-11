#pragma once

#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Charts.hpp"
#include "Controls.hpp"
#include "EnginePage.hpp"
#include "HeaderBar.hpp"
#include "Interaction.hpp"
#include "LearnPanel.hpp"
#include "RoomCard.hpp"
#include "Theme.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The whole interface. Give it the editor's whole window, any size and aspect ratio: it picks a scale,
    uiScale = clamp (min (width / 1280, height / 800), 0.75, 2), and lays everything out in logical pixels
    (width / uiScale by height / uiScale, at least 1280 x 800 within the size limits below), extra width and height
    going to the graphs. Pages: Match (the card, the big decay chart with draggable bands, energy decay, the room
    numbers), Tune (for correcting the match by hand: the decay chart and the tone EQ side by side, both draggable,
    over a choice of the spectrum, the decay per band or the relief, and the numbers) and Engine (EnginePage); the
    header, the status bar and, except on the Engine page, the knob strip stay. The Learn panel opens over the
    right-hand side.

    setModel may be called often (30 times a second while a control moves): it compares the new model with the last
    one and repaints only the parts whose data changed. Message thread only. */
class MainView final : public juce::Component
{
public:
    static constexpr int defaultWidth = 1280, defaultHeight = 800;            // logical size at uiScale 1
    static constexpr int minimumWidth = 960, minimumHeight = 620;             // window limits for the editor
    static constexpr int maximumWidth = 2560, maximumHeight = 1600;

    MainView();
    ~MainView() override;

    void setModel (const ViewModel&);
    const ViewModel& getModel() const noexcept { return model; }
    KnobStrip& knobs() noexcept { return knobStrip; }

    void setPage (Page);
    Page getPage() const noexcept { return page; }
    /** The Tune page's lower view, and the octave (0..7) its decay per band view draws wide. */
    void setTuneView (TuneView);
    TuneView getTuneView() const noexcept { return tuneView; }
    void selectDecayBand (int band);
    void setLearnOpen (bool);
    bool isLearnOpen() const noexcept { return learnPanel.isVisible(); }
    LearnPanel& learn() noexcept { return learnPanel; }

    /** The scale from logical to window pixels (see the class comment). */
    float getUiScale() const noexcept { return uiScale; }

    /** Every juce::Slider in the interface whose component ID is a host parameter id: the editor attaches each and
        sets its property "attached" = true (sliders without it take their range and value from the model). */
    std::vector<juce::Slider*> parameterSliders();

    /** Edits of host parameters drawn as custom controls: the decay bands ("decayBand0".."decayBand8", a factor;
        begin/drag/end), the tone bands ("toneBand0".."toneBand8", dB), Monitor ("monitor", 0 Reference, 1 Match, 2 Dry), Audition ("audition", 0 Input, 1 Voice,
        2 Drums, 3 Clicks), Direct mode ("directMode", 0 Matched, 1 From input), and whatever EnginePage and
        LearnPanel report. Switches and menus send Gesture::single. */
    EditFn onEdit;
    /** A double-click on a custom control (a decay band): the parameter returns to the match (its neutral value). */
    std::function<void (const juce::String& id)> onResetParameter;
    /** The card's Fine-tune switch (impulse responses only) and the header's Reset to match button. */
    std::function<void (bool on)> onFineTuneChange;
    std::function<void()> onResetToMatch;
    std::function<void()> onMatchButton;          // the card's button: choose a file to match
    std::function<void (int index)> onExample;    // a built-in example room chosen from the card's menu
    std::function<void (bool impulseResponse)> onMatchAsChange;   // the card's Match as switch, or its question's button
    std::function<void()> onListen;               // the Listen button: start or stop matching the live input

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** All content, laid out in logical pixels and scaled as a whole. */
    class Stage final : public juce::Component
    {
    public:
        explicit Stage (MainView& v) : view (v) { setOpaque (true); }
        void paint (juce::Graphics& g) override { view.paintStage (g); }

    private:
        MainView& view;
    };

    /** Holds the Learn panel and draws its soft shadow around it (cached per size). Clicks on the shadow pass
        through to what is under it. */
    class LearnFrame final : public juce::Component
    {
    public:
        static constexpr int margin = 24;
        LearnFrame();
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        juce::Image shadow;
    };

    void layout();
    void paintStage (juce::Graphics&);
    void edit (const juce::String& id, float value, Gesture);

    LookAndFeel lookAndFeel;
    ViewModel model;
    bool hasModel = false;
    Page page = Page::match;
    TuneView tuneView = TuneView::spectrum;
    float uiScale = 1.0f;

    Stage stage { *this };
    HeaderBar header;
    RoomCard card;
    DecayChart decay;
    EnergyChart energy;
    ToneChart tone;
    SpectrumChart spectrum;
    BandDecayChart bands;
    ReliefChart relief;
    NumbersRow numbers;
    KnobStrip knobStrip;
    EnginePage enginePage;
    LearnFrame learnFrame;
    LearnPanel learnPanel;
    std::unique_ptr<juce::TooltipWindow> tooltips;
    juce::Rectangle<int> statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainView)
};
} // namespace roommatch::ui
