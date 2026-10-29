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
} // namespace

juce::Font font (float height, Weight weight)
{
    const auto& t = typefaces();
    const auto& face = weight == Weight::bold ? t.bold : weight == Weight::semibold ? t.semibold : t.regular;
    return juce::Font (juce::FontOptions (face).withHeight (height));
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

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::Label::textColourId, colours::ink);
    setColour (juce::Slider::textBoxTextColourId, colours::ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panel);
    setColour (juce::TooltipWindow::textColourId, colours::ink);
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
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto centre = bounds.getCentre();
    const auto arcRadius = radius - 3.0f;
    const auto accent = juce::Colour::fromString (slider.getProperties().getWithDefault ("accent", colours::fromIr.toString()).toString());
    const auto angleAt = [&] (float pos) { return startAngle + pos * (endAngle - startAngle); };

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::gridStrong);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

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
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (hasMatch)   // the match tick
    {
        const auto a = angleAt (matchPos) - juce::MathConstants<float>::halfPi;
        const juce::Point<float> p1 (centre.x + (arcRadius - 5.0f) * std::cos (a), centre.y + (arcRadius - 5.0f) * std::sin (a));
        const juce::Point<float> p2 (centre.x + (arcRadius + 4.0f) * std::cos (a), centre.y + (arcRadius + 4.0f) * std::sin (a));
        g.setColour (accent);
        g.drawLine ({ p1, p2 }, 2.0f);
    }

    const auto knobRadius = arcRadius - 7.0f;
    g.setColour (colours::panel.brighter (0.15f));
    g.fillEllipse (centre.x - knobRadius, centre.y - knobRadius, 2.0f * knobRadius, 2.0f * knobRadius);
    const auto a = angleAt (sliderPos) - juce::MathConstants<float>::halfPi;
    g.setColour (colours::ink);
    g.drawLine (centre.x + 0.35f * knobRadius * std::cos (a), centre.y + 0.35f * knobRadius * std::sin (a),
                centre.x + 0.9f * knobRadius * std::cos (a), centre.y + 0.9f * knobRadius * std::sin (a), 2.0f);
}
} // namespace roommatch::ui
