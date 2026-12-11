#include "Theme.hpp"

#include <array>
#include <cmath>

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

constexpr float tooltipWidth = 340.0f, tooltipPad = 11.0f, tooltipFont = 13.5f;
const juce::Colour tooltipFill { 0xf7191a1d };

juce::TextLayout tooltipLayout (const juce::String& text)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::topLeft);
    // A control's tip starts with its name ("Late: the level of ..."): set the name in bold.
    const auto colon = text.indexOf (": ");
    if (colon > 0 && colon < 40)
    {
        s.append (text.substring (0, colon + 1), font (tooltipFont, Weight::semibold), colours::ink);
        s.append (text.substring (colon + 1), font (tooltipFont), colours::ink.withAlpha (0.88f));
    }
    else
        s.append (text, font (tooltipFont), colours::ink.withAlpha (0.92f));
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, tooltipWidth);
    return layout;
}

juce::ColourGradient vertical (juce::Colour top, juce::Colour bottom, juce::Rectangle<float> r)
{
    return juce::ColourGradient (top, 0.0f, r.getY(), bottom, 0.0f, r.getBottom(), false);
}
} // namespace

juce::Font font (float height, Weight weight)
{
    const auto& t = typefaces();
    const auto& face = weight == Weight::bold ? t.bold : weight == Weight::semibold ? t.semibold : t.regular;
    return juce::Font (juce::FontOptions (face).withHeight (height));
}

juce::Font labelFont (float height)
{
    return font (height, Weight::semibold).withExtraKerningFactor (0.1f);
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
    static const juce::Colour stops[] { colours::screen, juce::Colour (0xff1a2c58), juce::Colour (0xff1c7a8f),
                                        colours::fromIr, colours::fromRecording, juce::Colour (0xfffff2cc) };
    constexpr int n = static_cast<int> (std::size (stops)) - 1;
    const auto x = juce::jlimit (0.0f, 1.0f, t) * static_cast<float> (n);
    const auto i = juce::jmin (static_cast<int> (x), n - 1);
    return stops[i].interpolatedWith (stops[i + 1], x - static_cast<float> (i));
}

juce::Colour differenceColour (float t)
{
    static const juce::Colour stops[] { colours::shorter.brighter (0.6f), colours::shorter, lift (colours::screen, 0.06f),
                                        colours::longer, colours::longer.brighter (0.6f) };
    constexpr int n = static_cast<int> (std::size (stops)) - 1;
    const auto x = (juce::jlimit (-1.0f, 1.0f, t) + 1.0f) * 0.5f * static_cast<float> (n);
    const auto i = juce::jmin (static_cast<int> (x), n - 1);
    return stops[i].interpolatedWith (stops[i + 1], x - static_cast<float> (i));
}

// ------------------------------------------------------------------------------------------- hardware parts

juce::Colour lift (juce::Colour c, float amount)
{
    return c.interpolatedWith (juce::Colours::white, amount);
}

void paintModule (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.5f), radius);
    g.setGradientFill (vertical (lift (colours::panel, 0.035f), colours::panel.interpolatedWith (juce::Colours::black, 0.18f), r));
    g.fillRoundedRectangle (r, radius);
    // The machined edge: lit along the top, in shadow along the bottom.
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.10f), 0.0f, r.getY(),
                                             juce::Colours::black.withAlpha (0.35f), 0.0f, r.getBottom(), false));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void paintScreen (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    // The lip around the recess: dark above, catching the light below.
    g.setGradientFill (vertical (juce::Colours::black.withAlpha (0.6f), juce::Colours::white.withAlpha (0.07f), r.expanded (1.0f)));
    g.fillRoundedRectangle (r.expanded (1.0f), radius + 1.0f);
    g.setGradientFill (vertical (juce::Colour (0xff0d0f12), colours::screen, r));
    g.fillRoundedRectangle (r, radius);
    // A faint sheen in the middle of the glass, so a large display has some depth.
    if (r.getWidth() > 120.0f && r.getHeight() > 60.0f)
    {
        const auto c = r.getCentre().translated (0.0f, -0.15f * r.getHeight());
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.022f), c.x, c.y, juce::Colours::transparentWhite,
                                                 c.x + 0.6f * juce::jmax (r.getWidth(), r.getHeight()), c.y, true));
        g.fillRoundedRectangle (r, radius);
    }
    // The shadow the faceplate casts inside the top of the recess.
    const auto shade = r.withHeight (juce::jmin (10.0f, r.getHeight()));
    g.setGradientFill (vertical (juce::Colours::black.withAlpha (0.55f), juce::Colours::transparentBlack, shade));
    g.fillRoundedRectangle (shade, radius);
}

void paintTray (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setGradientFill (vertical (juce::Colours::black.withAlpha (0.5f), juce::Colours::white.withAlpha (0.06f), r));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff0b0c0e));
    g.fillRoundedRectangle (r.reduced (1.0f), radius - 0.5f);
}

void paintKey (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool highlighted, bool down, juce::Colour tint,
               float lit)
{
    if (! down)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
    }
    auto top = juce::Colour (0xff3a3c41), bottom = juce::Colour (0xff27292c);
    if (highlighted)
    {
        top = lift (top, 0.07f);
        bottom = lift (bottom, 0.05f);
    }
    if (down)
        std::swap (top, bottom);
    if (lit > 0.0f && ! tint.isTransparent())
    {
        top = top.interpolatedWith (lift (tint, 0.15f), lit);
        bottom = bottom.interpolatedWith (tint.darker (0.25f), lit);
    }
    g.setGradientFill (vertical (top, bottom, r));
    g.fillRoundedRectangle (r, radius);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (down ? 0.03f : 0.16f), 0.0f, r.getY(),
                                             juce::Colours::black.withAlpha (0.45f), 0.0f, r.getBottom(), false));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void paintLed (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour colour, float level)
{
    level = juce::jlimit (0.0f, 1.0f, level);
    if (level > 0.0f)
    {
        const auto halo = 3.2f * radius;
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.5f * level), c.x, c.y, colour.withAlpha (0.0f), c.x + halo, c.y, true));
        g.fillEllipse (juce::Rectangle<float> (2.0f * halo, 2.0f * halo).withCentre (c));
    }
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillEllipse (juce::Rectangle<float> (2.0f * radius + 2.0f, 2.0f * radius + 2.0f).withCentre (c));
    const auto lens = juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (c);
    const auto off = juce::Colour (0xff2c2d30);
    g.setGradientFill (juce::ColourGradient (off.interpolatedWith (colour.brighter (0.5f), level), c.x - 0.3f * radius, c.y - 0.4f * radius,
                                             off.darker (0.4f).interpolatedWith (colour, level), c.x + radius, c.y + radius, true));
    g.fillEllipse (lens);
    g.setColour (juce::Colours::white.withAlpha (0.12f + 0.3f * level));
    g.fillEllipse (lens.withSizeKeepingCentre (0.8f * radius, 0.5f * radius).translated (-0.15f * radius, -0.42f * radius));
}

float paintSectionTitle (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> row, juce::Colour colour, bool rule,
                         float size)
{
    const auto f = labelFont (size);
    const auto w = textWidth (f, text) + 2.0f;
    g.setFont (f);
    g.setColour (colour);
    g.drawText (text, row.withWidth (w), juce::Justification::centredLeft, false);
    if (rule && row.getWidth() > w + 20.0f)
    {
        const auto y = std::round (row.getCentreY()) + 0.5f;
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (juce::Rectangle<float> (row.getX() + w + 10.0f, y - 0.5f, row.getRight() - row.getX() - w - 10.0f, 1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (juce::Rectangle<float> (row.getX() + w + 10.0f, y + 0.5f, row.getRight() - row.getX() - w - 10.0f, 1.0f));
    }
    return row.getX() + w;
}

void strokeGlow (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float glow)
{
    const juce::PathStrokeType wide (width * 3.2f, juce::PathStrokeType::beveled, juce::PathStrokeType::rounded);
    g.setColour (c.withAlpha (0.13f * glow));
    g.strokePath (p, wide);
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::beveled, juce::PathStrokeType::rounded));
}

void paintLogo (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent)
{
    const auto c = r.getCentre();
    const auto radius = 0.5f * juce::jmin (r.getWidth(), r.getHeight()) - 2.5f;
    std::array<juce::Point<float>, 8> nodes;
    for (size_t i = 0; i < nodes.size(); ++i)
        nodes[i] = c.getPointOnCircumference (radius, juce::MathConstants<float>::twoPi * static_cast<float> (i) / 8.0f);
    juce::Path star;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        star.startNewSubPath (nodes[i]);
        star.lineTo (nodes[(i + 3) % nodes.size()]);
    }
    g.setColour (accent.withAlpha (0.55f));
    g.strokePath (star, juce::PathStrokeType (1.1f));
    g.setColour (accent.withAlpha (0.3f));
    g.drawEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (c), 1.0f);
    for (const auto& p : nodes)
    {
        g.setColour (accent.withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (p));
        g.setColour (accent);
        g.fillEllipse (juce::Rectangle<float> (4.2f, 4.2f).withCentre (p));
    }
}

// ------------------------------------------------------------------------------------------- look and feel

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::Label::textColourId, colours::ink);
    setColour (juce::Slider::textBoxTextColourId, colours::ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, tooltipFill);
    setColour (juce::TooltipWindow::textColourId, colours::ink);
    setColour (juce::TooltipWindow::outlineColourId, colours::gridStrong);
    setColour (juce::PopupMenu::backgroundColourId, tooltipFill);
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
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto outer = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f - 1.0f;
    const auto centre = bounds.getCentre();
    const auto ringR = outer - 4.5f;            // the value ring's centre line
    const auto capR = ringR - 5.0f;             // the knob itself
    const auto& props = slider.getProperties();
    const auto accent = juce::Colour::fromString (props.getWithDefault ("accent", colours::fromIr.toString()).toString());
    const auto hovered = slider.isMouseOverOrDragging();
    const auto dragging = slider.isMouseButtonDown();
    const auto angleAt = [&] (float pos) { return startAngle + pos * (endAngle - startAngle); };
    const auto polar = [&] (float angle, float r) { return centre.getPointOnCircumference (r, angle); };

    // The ring: a groove in the faceplate, lit from the match (or the control's off end) to the value.
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.045f));
    g.strokePath (track, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation (0.0f, 2.2f));

    const bool hasMatch = props.contains ("match");
    const auto origin = static_cast<float> (static_cast<double> (props.getWithDefault ("origin", 0.0)));
    const auto matchPos = hasMatch ? static_cast<float> (static_cast<double> (props["match"])) : origin;
    const auto from = angleAt (matchPos), to = angleAt (sliderPos);
    if (hasMatch && to - startAngle > 0.01f)   // the value, dimly, from the start of the travel
    {
        juce::Path level;
        level.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, to, true);
        g.setColour (accent.withAlpha (hovered ? 0.36f : 0.26f));
        g.strokePath (level, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (std::abs (to - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (accent.withAlpha (hovered ? 0.30f : 0.18f));
        g.strokePath (arc, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (arc, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The ends of the travel, printed on the faceplate.
    g.setColour (colours::faint);
    for (const auto a : { startAngle, endAngle })
        g.drawLine (juce::Line<float> (polar (a, ringR + 3.0f), polar (a, outer)), 1.2f);

    if (hasMatch)   // the match: a small marker pointing in at the ring
    {
        const auto a = angleAt (matchPos);
        juce::Path marker;
        const auto tip = polar (a, ringR + 2.4f);
        const auto side = juce::MathConstants<float>::halfPi;
        const auto baseC = polar (a, outer + 0.5f);
        marker.addTriangle (tip, baseC.getPointOnCircumference (2.6f, a + side), baseC.getPointOnCircumference (2.6f, a - side));
        g.setColour (colours::ink.withAlpha (0.85f));
        g.fillPath (marker);
    }

    // The knob: a shadow on the faceplate, a knurled skirt and a domed cap.
    const auto cap = juce::Rectangle<float> (2.0f * capR, 2.0f * capR).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.fillEllipse (cap.expanded (2.5f).translated (0.0f, 2.5f));
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (cap.expanded (1.0f).translated (0.0f, 1.2f));
    g.setGradientFill (vertical (juce::Colour (0xff35373b), juce::Colour (0xff131416), cap));
    g.fillEllipse (cap);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    for (int i = 0; i < 28; ++i)
    {
        const auto a = juce::MathConstants<float>::twoPi * static_cast<float> (i) / 28.0f;
        g.drawLine (juce::Line<float> (polar (a, capR * 0.82f), polar (a, capR - 0.6f)), 0.8f);
    }
    const auto face = cap.reduced (capR * 0.2f);
    g.setGradientFill (vertical (lift (juce::Colour (0xff4b4d52), hovered ? 0.08f : 0.0f), juce::Colour (0xff1f2023), face));
    g.fillEllipse (face);
    g.setGradientFill (vertical (juce::Colours::white.withAlpha (hovered ? 0.30f : 0.20f), juce::Colours::transparentWhite, face.withHeight (face.getHeight() * 0.6f)));
    g.drawEllipse (face.reduced (0.5f), 1.0f);

    // The pointer, lit while the knob is held.
    const auto a = angleAt (sliderPos);
    const juce::Line<float> pointer (polar (a, capR * 0.28f), polar (a, capR - 1.2f));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawLine (juce::Line<float> (pointer.getStart().translated (0.0f, 1.0f), pointer.getEnd().translated (0.0f, 1.0f)), 3.4f);
    if (dragging)
    {
        g.setColour (accent.withAlpha (0.35f));
        g.drawLine (pointer, 5.0f);
    }
    g.setColour (dragging ? lift (accent, 0.3f) : colours::ink);
    g.drawLine (pointer, 2.2f);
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
    g.setColour (tooltipFill);
    g.fillRoundedRectangle (r, 5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.16f), 0.0f, 0.0f,
                                             juce::Colours::white.withAlpha (0.05f), 0.0f, r.getBottom(), false));
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
    tooltipLayout (text).draw (g, r.reduced (tooltipPad));
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (14.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (tooltipFill);
    g.setColour (colours::hover);
    g.drawRect (0, 0, width, height, 1);
}
} // namespace roommatch::ui
