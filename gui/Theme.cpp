#include "Theme.hpp"

#include <RoomMatchAssets.h>

namespace roommatch::ui
{
namespace
{
struct Typefaces
{
    juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (RoomMatchAssets::SourceSans3Regular_ttf,
                                                                           RoomMatchAssets::SourceSans3Regular_ttfSize);
    juce::Typeface::Ptr semibold = juce::Typeface::createSystemTypefaceFor (RoomMatchAssets::SourceSans3Semibold_ttf,
                                                                            RoomMatchAssets::SourceSans3Semibold_ttfSize);
    juce::Typeface::Ptr bold = juce::Typeface::createSystemTypefaceFor (RoomMatchAssets::SourceSans3Bold_ttf,
                                                                        RoomMatchAssets::SourceSans3Bold_ttfSize);
};

const Typefaces& typefaces()
{
    static const Typefaces t;
    return t;
}

constexpr float tooltipWidth = 340.0f, tooltipPad = 10.0f, tooltipFont = 13.5f;

juce::TextLayout tooltipLayout (const juce::String& text)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::topLeft);
    // A control's tip starts with its name ("Late: the level of ..."): set the name in bold.
    const auto colon = text.indexOf (": ");
    if (colon > 0 && colon < 40)
    {
        s.append (text.substring (0, colon + 1), font (tooltipFont, Weight::semibold), colours::ink);
        s.append (text.substring (colon + 1), font (tooltipFont), colours::ink);
    }
    else
        s.append (text, font (tooltipFont), colours::ink);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, tooltipWidth);
    return layout;
}
} // namespace

juce::Font font (float height, Weight weight)
{
    const auto& t = typefaces();
    const auto& face = weight == Weight::bold ? t.bold : weight == Weight::semibold ? t.semibold : t.regular;
    return juce::Font (juce::FontOptions (face).withHeight (height));
}

float textWidth (const juce::Font& f, const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidth (f, text);
}

juce::Colour accentFor (const ViewModel& m)
{
    return m.source == ViewModel::Source::impulseResponse ? colours::fromIr : colours::fromRecording;
}

juce::Colour reliefColour (float t)
{
    static const juce::Colour stops[] { juce::Colour (0xff0a1120), juce::Colour (0xff21376a), juce::Colour (0xff1f7791),
                                        juce::Colour (0xff4fb4d0), juce::Colour (0xffe3c03b), juce::Colour (0xfffff4c2) };
    constexpr int n = static_cast<int> (std::size (stops)) - 1;
    const auto x = juce::jlimit (0.0f, 1.0f, t) * static_cast<float> (n);
    const auto i = juce::jmin (static_cast<int> (x), n - 1);
    return stops[i].interpolatedWith (stops[i + 1], x - static_cast<float> (i));
}

juce::Colour differenceColour (float t)
{
    static const juce::Colour stops[] { juce::Colour (0xff7fb2f0), colours::shorter, juce::Colour (0xff1c2a42),
                                        colours::longer, juce::Colour (0xfff29b8f) };
    constexpr int n = static_cast<int> (std::size (stops)) - 1;
    const auto x = (juce::jlimit (-1.0f, 1.0f, t) + 1.0f) * 0.5f * static_cast<float> (n);
    const auto i = juce::jmin (static_cast<int> (x), n - 1);
    return stops[i].interpolatedWith (stops[i + 1], x - static_cast<float> (i));
}

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::Label::textColourId, colours::ink);
    setColour (juce::Slider::textBoxTextColourId, colours::ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, colours::raised);
    setColour (juce::TooltipWindow::textColourId, colours::ink);
    setColour (juce::TooltipWindow::outlineColourId, colours::gridStrong);
    setColour (juce::PopupMenu::backgroundColourId, colours::raised);
    setColour (juce::PopupMenu::textColourId, colours::ink);
    setColour (juce::PopupMenu::headerTextColourId, colours::muted);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::hover);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::ink);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    const auto& t = typefaces();
    if (f.isBold())
        return t.bold;
    return t.regular;
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                    float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto centre = bounds.getCentre();
    const auto arcRadius = radius - 2.0f;
    const auto accent = juce::Colour::fromString (slider.getProperties().getWithDefault ("accent", colours::fromIr.toString()).toString());
    const auto angleAt = [&] (float pos) { return startAngle + pos * (endAngle - startAngle); };
    const auto stroke = juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::gridStrong);
    g.strokePath (track, stroke);

    // The arc runs from the match position to the value, so an edited control stands out.
    const auto& props = slider.getProperties();
    const bool hasMatch = props.contains ("match");
    const auto origin = static_cast<float> (static_cast<double> (props.getWithDefault ("origin", 0.0)));
    const auto matchPos = hasMatch ? static_cast<float> (static_cast<double> (props["match"])) : origin;
    const auto from = angleAt (matchPos), to = angleAt (sliderPos);
    if (std::abs (to - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (accent);
        g.strokePath (arc, stroke);
    }

    if (hasMatch)   // the match tick, outside the track
    {
        const auto a = angleAt (matchPos) - juce::MathConstants<float>::halfPi;
        const juce::Point<float> p1 (centre.x + (arcRadius + 1.5f) * std::cos (a), centre.y + (arcRadius + 1.5f) * std::sin (a));
        const juce::Point<float> p2 (centre.x + (arcRadius + 4.5f) * std::cos (a), centre.y + (arcRadius + 4.5f) * std::sin (a));
        g.setColour (colours::ink.withAlpha (0.8f));
        g.drawLine ({ p1, p2 }, 1.6f);
    }

    const auto knobRadius = arcRadius - 6.0f;
    const auto hovered = slider.isMouseOverOrDragging();
    const auto body = juce::Rectangle<float> (2.0f * knobRadius, 2.0f * knobRadius).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (colours::hover.brighter (hovered ? 0.25f : 0.12f), body.getTopLeft(),
                                             colours::raised, body.getBottomRight(), false));
    g.fillEllipse (body);
    g.setColour (colours::gridStrong.brighter (0.1f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);
    const auto a = angleAt (sliderPos) - juce::MathConstants<float>::halfPi;
    g.setColour (colours::ink);
    g.drawLine (centre.x + 0.3f * knobRadius * std::cos (a), centre.y + 0.3f * knobRadius * std::sin (a),
                centre.x + 0.85f * knobRadius * std::cos (a), centre.y + 0.85f * knobRadius * std::sin (a), 2.2f);
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                    juce::Rectangle<int> parentArea)
{
    const auto layout = tooltipLayout (tipText);
    const auto w = juce::roundToInt (layout.getWidth() + 2.0f * tooltipPad);
    const auto h = juce::roundToInt (layout.getHeight() + 2.0f * tooltipPad);
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 16,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 8) : screenPos.y + 18, w, h)
        .constrainedWithin (parentArea);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<int> (width, height).toFloat();
    g.setColour (colours::raised);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colours::gridStrong);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    tooltipLayout (text).draw (g, r.reduced (tooltipPad));
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (14.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (colours::raised);
    g.setColour (colours::gridStrong);
    g.drawRect (0, 0, width, height, 1);
}
} // namespace roommatch::ui
