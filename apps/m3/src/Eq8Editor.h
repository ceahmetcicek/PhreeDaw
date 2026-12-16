#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace phree::m3
{

/**
    The EQ8 editor (ADR 0066): one large response graph with a numbered handle
    per band, and a band strip under it, like a channel EQ.

    It is a view only: dragging a handle reports the parameter change and the
    owner applies it as a command (AGENTS.md rule 6); setValues() pushes the
    model back in.

    The curve is the same coefficient maths the audio path runs (PhlyEqDsp),
    so what is drawn is the filter, not a sketch of it.
*/
class Eq8Editor final : public juce::Component
{
public:
    Eq8Editor();

    /// Model values in the device's parameter order, plain units. Ignored
    /// while a handle is being dragged (the drag is ahead of the model).
    void setValues (const std::vector<float>& values);

    std::function<void (int param, float value, bool gestureEnd)> onParam;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    [[nodiscard]] juce::Rectangle<int> graphArea() const;
    [[nodiscard]] juce::Rectangle<int> stripArea() const;
    [[nodiscard]] juce::Rectangle<int> cellArea (int band) const;
    [[nodiscard]] juce::Point<float> pointFor (int band) const;
    [[nodiscard]] int bandAt (juce::Point<float>) const;
    [[nodiscard]] int cellAt (juce::Point<float>) const;

    void dragBandTo (int band, juce::Point<float>);
    void setQ (int band, float q);
    void setType (int band, int type);
    void showTypeMenu (int band, juce::Point<int> screenPosition);
    void toggleBand (int band);
    void report (int param, float value, bool gestureEnd);
    [[nodiscard]] bool bandIsOn (int band) const;

    std::vector<float> values_;
    int selected_ = -1;
    int drag_ = -1;
    int hover_ = -1;
    bool moved_ = false;
};

} // namespace phree::m3
