#include "RoomDetails.hpp"

#include <array>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr float rowHeight = 20.0f, titleHeight = 24.0f, noteHeight = 34.0f, tableGap = 18.0f;

float heightOf (const ViewModel::Table& t)
{
    return titleHeight + (t.columns.isEmpty() ? 0.0f : rowHeight + 4.0f) + rowHeight * static_cast<float> (t.rows.size())
           + (t.note.isEmpty() ? 0.0f : noteHeight);
}

void paintTable (juce::Graphics& g, const ViewModel::Table& t, juce::Rectangle<float> area)
{
    g.setColour (colours::ink);
    g.setFont (font (15.0f, Weight::semibold));
    g.drawText (t.title, area.removeFromTop (titleHeight), juce::Justification::centredLeft);

    // A list: label and value. A table: the first column names the row (half the width beside one or two values,
    // enough for a band name beside more), the others share the rest.
    const auto list = t.columns.isEmpty();
    const auto first = area.getWidth() * (list ? 0.36f : t.columns.size() <= 3 ? 0.5f : 0.16f);
    const auto cells = list ? 1 : juce::jmax (1, t.columns.size() - 1);
    const auto cellWidth = (area.getWidth() - first) / static_cast<float> (cells);
    const auto drawRow = [&] (const juce::StringArray& row, juce::Rectangle<float> r, bool header) {
        for (int c = 0; c < row.size(); ++c)
        {
            const auto cell = c == 0 ? r.removeFromLeft (first) : r.removeFromLeft (cellWidth);
            g.setColour (header || c == 0 ? colours::muted : colours::ink);
            g.setFont (font (header ? 12.0f : 13.0f, ! header && c > 0 && ! list ? Weight::semibold : Weight::regular));
            g.drawText (row[c], cell.reduced (2.0f, 0.0f),
                        c == 0 || list ? juce::Justification::centredLeft : juce::Justification::centredRight, true);
        }
    };
    if (! list)
    {
        drawRow (t.columns, area.removeFromTop (rowHeight), true);
        g.setColour (colours::gridStrong);
        g.fillRect (area.removeFromTop (4.0f).withHeight (1.0f));
    }
    for (std::size_t i = 0; i < t.rows.size(); ++i)
    {
        const auto r = area.removeFromTop (rowHeight);
        if (i % 2 == 1)
        {
            g.setColour (colours::background.withAlpha (0.35f));
            g.fillRect (r);
        }
        drawRow (t.rows[i], r, false);
    }
    if (t.note.isNotEmpty())
    {
        g.setColour (colours::muted);
        g.setFont (font (12.0f));
        g.drawFittedText (t.note, area.removeFromTop (noteHeight).reduced (2.0f, 2.0f).toNearestInt(),
                          juce::Justification::topLeft, 2);
    }
}
} // namespace

void RoomDetails::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (colours::gridStrong);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    auto inner = bounds.reduced (18.0f, 12.0f);
    auto head = inner.removeFromTop (30.0f);
    closeHit = head.removeFromRight (30.0f);
    g.setColour (colours::muted);
    const auto x = closeHit.withSizeKeepingCentre (11.0f, 11.0f);
    g.drawLine ({ x.getTopLeft(), x.getBottomRight() }, 1.6f);
    g.drawLine ({ x.getBottomLeft(), x.getTopRight() }, 1.6f);
    g.setColour (colours::ink);
    g.setFont (font (17.0f, Weight::bold));
    g.drawText ("Room details", head, juce::Justification::centredLeft);
    inner.removeFromTop (8.0f);
    if (model == nullptr)
        return;

    // Each table goes to the shorter of the two columns.
    constexpr float columnGap = 28.0f;
    const auto width = (inner.getWidth() - columnGap) / 2.0f;
    std::array<juce::Rectangle<float>, 2> columns { inner.withWidth (width), inner.withTrimmedLeft (width + columnGap) };
    for (const auto& t : model->details)
    {
        auto& column = columns[0].getHeight() >= columns[1].getHeight() ? columns[0] : columns[1];
        paintTable (g, t, column.removeFromTop (heightOf (t)));
        column.removeFromTop (tableGap);
    }
}

void RoomDetails::mouseDown (const juce::MouseEvent& e)
{
    if (closeHit.contains (e.position) && onClose != nullptr)
        onClose();
}

void RoomDetails::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (closeHit.contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}
} // namespace roommatch::ui
