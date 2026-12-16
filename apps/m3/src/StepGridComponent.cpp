#include "StepGridComponent.h"

#include "M3Theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace phree::m3
{

namespace
{
    constexpr int kHeaderHeight = 20;
    constexpr int kMaxLabelWidth = 28;

    constexpr std::array<const char*, 4> kRowNames { "C4", "D4", "E4", "F4" };
    constexpr std::array<const char*, 4> kDrumRowNames { "Kick", "Snare", "Clap", "Hat" };

    static_assert (std::size (kRowNames) == std::size (stepGridPitches),
                   "satır etiketi sayısı kadar pitch olmalı");
} // namespace

StepGridComponent::StepGridComponent()
{
    // Izgara kısayolları çalmasın: CTRL+Z / SPACE piano roll'da kalır.
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);

    barLabel_.setFont (theme::font (10.0f, true));
    barLabel_.setColour (juce::Label::textColourId, theme::text);
    barLabel_.setJustificationType (juce::Justification::centred);
    barLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (barLabel_);

    for (auto* button : { &prevBar_, &nextBar_ })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
        button->setColour (juce::TextButton::textColourOffId, theme::text);
        button->setColour (juce::TextButton::textColourOnId, theme::text);
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    prevBar_.setTooltip (TRANS ("Previous bar"));
    nextBar_.setTooltip (TRANS ("Next bar"));
    prevBar_.onClick = [this] { changeBar (-1); };
    nextBar_.onClick = [this] { changeBar (1); };

    refreshBarLabel();
}

StepGridComponent::~StepGridComponent() = default;

void StepGridComponent::setDrumRows (bool drums)
{
    if (drums_ != drums)
    {
        drums_ = drums;
        repaint();
    }
}

void StepGridComponent::setPattern (const model::Pattern& pattern, double beatsPerBar)
{
    pattern_ = pattern;
    beatsPerBar_ = (std::isfinite (beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;

    const int bars = std::max (1, barsInPattern (pattern_, beatsPerBar_));
    bar_ = std::clamp (bar_, 0, bars - 1);

    refreshBarLabel();
    repaint();
}

// ------------------------------------------------------------- geometri

juce::Rectangle<int> StepGridComponent::headerArea() const
{
    return getLocalBounds().removeFromTop (kHeaderHeight);
}

juce::Rectangle<int> StepGridComponent::bodyArea() const
{
    return getLocalBounds().withTrimmedTop (kHeaderHeight).reduced (2);
}

juce::Rectangle<int> StepGridComponent::cellBounds (int row, int col) const
{
    const auto body = bodyArea();
    const int cols = std::max (1, stepsInBar (beatsPerBar_));
    const int labelWidth = std::min (kMaxLabelWidth, body.getWidth() / 3);
    const int cellWidth = std::max (0, body.getWidth() - labelWidth) / cols;
    const int rowHeight = body.getHeight() / (int) stepGridPitches.size();

    return { body.getX() + labelWidth + col * cellWidth,
             body.getY() + row * rowHeight,
             cellWidth, rowHeight };
}

std::optional<std::pair<int, int>> StepGridComponent::cellAt (juce::Point<int> point) const
{
    const auto body = bodyArea();

    if (! body.contains (point))
        return std::nullopt;

    const int rows = (int) stepGridPitches.size();
    const int cols = std::max (1, stepsInBar (beatsPerBar_));
    const int labelWidth = std::min (kMaxLabelWidth, body.getWidth() / 3);
    const int cellWidth = std::max (0, body.getWidth() - labelWidth) / cols;
    const int rowHeight = body.getHeight() / rows;

    if (cellWidth <= 0 || rowHeight <= 0)
        return std::nullopt;

    if (point.x < body.getX() + labelWidth)
        return std::nullopt;

    const int col = std::clamp ((point.x - body.getX() - labelWidth) / cellWidth, 0, cols - 1);
    const int row = std::clamp ((point.y - body.getY()) / rowHeight, 0, rows - 1);
    return std::make_pair (row, col);
}

void StepGridComponent::resized()
{
    auto header = headerArea().reduced (3, 2);

    prevBar_.setBounds (header.removeFromLeft (22));
    header.removeFromLeft (3);
    nextBar_.setBounds (header.removeFromLeft (22));
    header.removeFromLeft (4);
    barLabel_.setBounds (header);
}

// ---------------------------------------------------------------- çizim

void StepGridComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::backgroundBottom.darker (0.15f));

    const auto header = headerArea();
    g.setColour (theme::panel);
    g.fillRect (header);
    g.setColour (theme::panelBorder);
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());

    const auto body = bodyArea();
    const int rows = (int) stepGridPitches.size();
    const int cols = std::max (1, stepsInBar (beatsPerBar_));
    const int labelWidth = std::min (kMaxLabelWidth, body.getWidth() / 3);
    const int rowHeight = body.getHeight() / rows;

    g.setFont (theme::font (9.0f, true));

    for (int row = 0; row < rows; ++row)
    {
        g.setColour (theme::textMuted);
        g.drawText ((drums_ ? kDrumRowNames : kRowNames)[(std::size_t) row],
                    juce::Rectangle<int> (body.getX(), body.getY() + row * rowHeight,
                                          labelWidth, rowHeight).reduced (3, 0),
                    juce::Justification::centredLeft);

        for (int col = 0; col < cols; ++col)
        {
            const auto cell = cellBounds (row, col);
            const float velocity = stepVelocity (pattern_, row, bar_, col, beatsPerBar_,
                                                 drums_ ? stepGridDrumPitches : stepGridPitches);
            const bool on = velocity > 0.0f;

            g.setColour (on ? theme::accent.withAlpha (0.35f + 0.55f * velocity)
                            : (col % 4 == 0 ? theme::panel.brighter (0.05f)
                                            : theme::panel));
            g.fillRect (cell.reduced (1));

            if (on)
            {
                g.setColour (theme::accentBright);
                g.drawRect (cell.reduced (1), 1);
            }
        }
    }

    g.setColour (theme::panelBorder);
    g.drawRect (getLocalBounds());
}

// ---------------------------------------------------------------- fare

void StepGridComponent::mouseDown (const juce::MouseEvent& event)
{
    const auto cell = cellAt (event.getPosition());

    if (! cell.has_value())
        return;

    const auto row = cell->first;
    const auto col = cell->second;

    // Sol tık adımı açar/kapatır; sağ tık açık adımın hızını döndürür.
    auto edited = event.mods.isPopupMenu()
        ? cycleStepVelocity (pattern_, row, bar_, col, beatsPerBar_, drums_ ? stepGridDrumPitches : stepGridPitches)
        : toggleStep (pattern_, row, bar_, col, beatsPerBar_, drums_ ? stepGridDrumPitches : stepGridPitches);

    if (edited == pattern_)
        return;

    pattern_ = std::move (edited);
    repaint();

    if (onEdited)
        onEdited (pattern_);
}

void StepGridComponent::changeBar (int delta)
{
    const int bars = std::max (1, barsInPattern (pattern_, beatsPerBar_));
    const int target = std::clamp (bar_ + delta, 0, bars - 1);

    if (target == bar_)
        return;

    bar_ = target;
    refreshBarLabel();
    repaint();
}

void StepGridComponent::refreshBarLabel()
{
    const int bars = std::max (1, barsInPattern (pattern_, beatsPerBar_));

    barLabel_.setText (TRANS ("BAR {current}/{total}").replace ("{current}", juce::String (bar_ + 1)).replace ("{total}", juce::String (bars)),

                       juce::dontSendNotification);
    prevBar_.setEnabled (bar_ > 0);
    nextBar_.setEnabled (bar_ + 1 < bars);
}

} // namespace phree::m3
