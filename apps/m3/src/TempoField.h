#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace phree::m3
{

/// Pixels of vertical drag for the whole 60..200 BPM range: about a third
/// of a BPM per pixel, so a slow drag lands on any whole number.
inline constexpr int tempoDragPixels = 420;

/**
    The transport's BPM box, like Ableton's: drag up or down on the number to
    change the tempo (relative to where the drag started, never a jump to the
    mouse), click without dragging to type one. Set up here so the window and
    its test configure the same control.
*/
inline void configureTempoField (juce::Slider& slider)
{
    slider.setSliderStyle (juce::Slider::LinearBarVertical);
    slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 66, 22);
    slider.setNumDecimalPlacesToDisplay (1);
    slider.setRange (60.0, 200.0, 0.1);
    slider.setSliderSnapsToMousePosition (false);
    slider.setVelocityBasedMode (false);
    slider.setMouseDragSensitivity (tempoDragPixels);
    slider.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

} // namespace phree::m3
