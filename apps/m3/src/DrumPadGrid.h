#pragma once

#include "M3Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>
#include <vector>

namespace phree::m3
{

/**
    The drum rack's 4x4 pad view (ADR 0105), bottom row first like hardware;
    the multisample uses it for its zones. Left click selects and auditions a
    pad, or asks for a file when the pad is empty; right click offers to choose
    or clear it; the owner uses padAt() to place a dropped file.
*/
class DrumPadGrid final : public juce::Component
{
public:
    static constexpr int columns = 4;

    std::function<void (int pad)> onPadClicked;
    std::function<void (int pad)> onPadCleared;
    std::function<void (int pad)> onPadChoose;   // pick a file for this pad
    std::function<void()> onKitMenu;   // set only while the grid is a drum rack

    void setPads (std::vector<juce::String> names, int selected)
    {
        names_ = std::move (names);
        selected_ = selected;
        repaint();
    }

    /// -1 outside the grid.
    [[nodiscard]] int padAt (juce::Point<int> position) const
    {
        if (! getLocalBounds().contains (position) || names_.empty())
            return -1;

        const int rows = ((int) names_.size() + columns - 1) / columns;
        const int column = position.x * columns / juce::jmax (1, getWidth());
        const int row = position.y * rows / juce::jmax (1, getHeight());
        const int pad = (rows - 1 - row) * columns + column;
        return pad < (int) names_.size() ? pad : -1;
    }

    void paint (juce::Graphics& g) override
    {
        const int rows = juce::jmax (1, ((int) names_.size() + columns - 1) / columns);
        const float width = (float) getWidth() / (float) columns;
        const float height = (float) getHeight() / (float) rows;

        g.setFont (11.0f);

        for (int pad = 0; pad < (int) names_.size(); ++pad)
        {
            const int row = rows - 1 - pad / columns;
            const auto cell = juce::Rectangle<float> ((float) (pad % columns) * width,
                                                      (float) row * height, width, height)
                                  .reduced (2.0f);
            const bool empty = names_[(std::size_t) pad].isEmpty();

            g.setColour (empty ? theme::accent.withAlpha (0.08f) : theme::accent.withAlpha (0.28f));
            g.fillRoundedRectangle (cell, 3.0f);

            if (pad == selected_)
            {
                g.setColour (theme::accent);
                g.drawRoundedRectangle (cell, 3.0f, 1.5f);
            }

            g.setColour (juce::Colours::white.withAlpha (empty ? 0.35f : 0.9f));
            g.drawFittedText (empty ? juce::String (pad + 1) : names_[(std::size_t) pad],
                              cell.reduced (3.0f).toNearestInt(), juce::Justification::centred, 2);
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const int pad = padAt (event.getPosition());

        if (pad < 0)
            return;

        if (event.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem (3, TRANS ("Choose sample..."));
            menu.addItem (1, TRANS ("Clear"), names_[(std::size_t) pad].isNotEmpty());

            if (kitMenuEnabled)
                menu.addItem (2, TRANS ("Load factory kit..."));

            menu.showMenuAsync (juce::PopupMenu::Options(), [this, pad] (int result)
            {
                if (result == 1 && onPadCleared)
                    onPadCleared (pad);
                else if (result == 2 && onKitMenu)
                    onKitMenu();
                else if (result == 3 && onPadChoose)
                    onPadChoose (pad);
            });
            return;
        }

        // A brand new rack: the first click offers something to play.
        const bool allEmpty = std::all_of (names_.begin(), names_.end(),
                                           [] (const juce::String& n) { return n.isEmpty(); });

        if (allEmpty && kitMenuEnabled && onKitMenu)
        {
            onKitMenu();
            return;
        }

        // An empty pad has nothing to play: the click picks its file instead
        // (before this a multisample zone could only be filled by a drag).
        if (names_[(std::size_t) pad].isEmpty() && onPadChoose)
        {
            selected_ = pad;
            repaint();
            onPadChoose (pad);
            return;
        }

        if (onPadClicked)
            onPadClicked (pad);
    }

    bool kitMenuEnabled = false;

private:
    std::vector<juce::String> names_;
    int selected_ = 0;
};

} // namespace phree::m3
