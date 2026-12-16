#include "PianoRoll.h"

#include "M3Theme.h"
#include "GenerateEdit.h"
#include "PatternEdit.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

namespace
{
    constexpr int kEdgeGrabPixels = 5;
    constexpr int kMaxBars = 64;

    bool isBlackKey (int pitch) noexcept
    {
        switch (pitch % 12)
        {
            case 1: case 3: case 6: case 8: case 10: return true;
            default: return false;
        }
    }

    juce::String pitchName (int pitch)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F",
                                       "F#", "G", "G#", "A", "A#", "B" };
        // MIDI 60 is C3 (Ableton naming).
        return juce::String (names[pitch % 12]) + juce::String (pitch / 12 - 2);
    }

    struct GridChoice
    {
        const char* label;
        double beats;
    };

    constexpr GridChoice gridChoices[] = {
        { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }
    };
} // namespace

PianoRoll::PianoRoll()
{
    setWantsKeyboardFocus (true);

    header_.setFont (theme::font (11.5f, true));
    header_.setColour (juce::Label::textColourId, theme::text);
    header_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (header_);

    for (int i = 0; i < (int) std::size (gridChoices); ++i)
        gridBox_.addItem (gridChoices[i].label, i + 1);

    gridBox_.setSelectedId (3, juce::dontSendNotification);
    gridBox_.setTooltip (TRANS ("Note grid"));
    gridBox_.setColour (juce::ComboBox::backgroundColourId, theme::controlFill);
    gridBox_.setColour (juce::ComboBox::textColourId, theme::text);
    gridBox_.setColour (juce::ComboBox::outlineColourId, theme::panelBorder);
    gridBox_.onChange = [this]
    {
        const int index = gridBox_.getSelectedId() - 1;

        if (index >= 0 && index < (int) std::size (gridChoices))
        {
            grid_ = gridChoices[index].beats;
            lastLength_ = grid_;
            repaint();
        }
    };
    addAndMakeVisible (gridBox_);

    for (auto* button : { &lengthDown_, &lengthUp_, &closeButton_ })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
        button->setColour (juce::TextButton::textColourOffId, theme::text);
        addAndMakeVisible (*button);
    }

    quantizeButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    quantizeButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    quantizeButton_.setTooltip (TRANS ("Quantize the selected notes (all if none) to the grid; choose the strength (CTRL+U repeats it)"));
    quantizeButton_.setWantsKeyboardFocus (false);
    quantizeButton_.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addSectionHeader (TRANS ("QUANTIZE TO GRID"));

        for (const int percent : { 100, 75, 50, 25 })
            menu.addItem (percent, juce::String (percent) + " %", true,
                          std::abs (quantizeStrength_ * 100.0 - percent) < 0.5);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantizeButton_),
                            [this] (int result)
                            {
                                if (result <= 0)
                                    return;

                                quantizeStrength_ = result / 100.0;
                                quantize();
                            });
    };
    addAndMakeVisible (quantizeButton_);

    buildTools();

    loopButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    loopButton_.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    loopButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    loopButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    loopButton_.setTooltip (TRANS ("On: the notes repeat across the clip. Off: they play once"));
    loopButton_.setWantsKeyboardFocus (false);
    loopButton_.setClickingTogglesState (false);
    loopButton_.setToggleState (true, juce::dontSendNotification);
    loopButton_.onClick = [this] { if (onLoopToggled) onLoopToggled(); };
    addAndMakeVisible (loopButton_);

    stepsButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    stepsButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    stepsButton_.setTooltip (TRANS ("Show or hide the 4x16 step sequencer"));
    stepsButton_.setWantsKeyboardFocus (false);
    stepsButton_.onClick = [this] { setStepGridVisible (! stepGridVisible_); };
    addAndMakeVisible (stepsButton_);

    // Adım ızgarası varsayılan gizli; tıklamayı kendi işler ve düzenlenmiş
    // pattern'i mevcut commit() yolundan tek SetPattern olarak verir.
    stepGrid_.onEdited = [this] (model::Pattern edited)
    {
        if (! hasPattern_)
            return;

        pattern_ = std::move (edited);
        commit();
    };
    addChildComponent (stepGrid_);

    lengthDown_.setTooltip (TRANS ("Pattern one bar shorter (notes past the end are removed)"));
    lengthUp_.setTooltip (TRANS ("Pattern one bar longer"));
    lengthDown_.onClick = [this] { changeLength (-1); };
    lengthUp_.onClick = [this] { changeLength (1); };
    closeButton_.onClick = [this]
    {
        if (onClose)
            onClose();
    };

    refreshHeader();
}

PianoRoll::~PianoRoll() = default;

void PianoRoll::setPattern (const model::Pattern& pattern, const juce::String& title,
                            juce::Colour colour, int sharedBy, double beatsPerBar)
{
    const bool samePattern = hasPattern_ && pattern_.id == pattern.id;

    pattern_ = pattern;
    hasPattern_ = true;

    // Another clip opens showing all of it; the same clip keeps its zoom,
    // pulled back inside the pattern if it got shorter.
    if (! samePattern || viewBeats_ >= pattern_.lengthBeats)
        viewBeats_ = 0.0;

    viewStart_ = viewBeats_ > 0.0 ? std::clamp (viewStart_, 0.0, pattern_.lengthBeats - viewBeats_) : 0.0;
    title_ = title;
    colour_ = colour;
    sharedBy_ = std::max (1, sharedBy);
    beatsPerBar_ = beatsPerBar > 0.0 ? beatsPerBar : 4.0;

    if (! samePattern)
    {
        selection_.clear();

        // Centring needs the real row count; before the first layout it is
        // deferred to resized().
        needsCentre_ = gridArea().getHeight() <= 0;

        if (! needsCentre_)
            centreOnNotes();
    }
    else
    {
        selection_.erase (std::remove_if (selection_.begin(), selection_.end(),
                                          [this] (std::size_t i) { return i >= pattern_.notes.size(); }),
                          selection_.end());
    }

    drag_ = DragMode::none;
    stepGrid_.setPattern (pattern_, beatsPerBar_);
    refreshHeader();
    repaint();
}

void PianoRoll::clearPattern()
{
    hasPattern_ = false;
    pattern_ = {};
    selection_.clear();
    drag_ = DragMode::none;
    playhead_.reset();
    setStepGridVisible (false);
    refreshHeader();
    repaint();
}

void PianoRoll::setPlayheadBeat (std::optional<double> beat)
{
    if (playhead_ == beat)
        return;

    // This runs 30 times a second while a clip is open: only the line's old and
    // new columns change, and often the line stays in its column.
    const auto columnOf = [this] (const std::optional<double>& at)
    {
        return at.has_value() ? std::optional<int> ((int) std::round (xForBeat (*at))) : std::nullopt;
    };

    const auto before = columnOf (playhead_);
    playhead_ = beat;
    const auto after = columnOf (playhead_);

    if (before == after)
        return;

    const auto grid = gridArea();

    for (const auto& column : { before, after })
        if (column.has_value())
            repaint (*column - 1, grid.getY(), 3, grid.getHeight());
}

void PianoRoll::refreshHeader()
{
    if (! hasPattern_)
    {
        header_.setText (TRANS ("Piano roll  ·  double-click a clip to edit its notes"_u),
                         juce::dontSendNotification);
        lengthDown_.setEnabled (false);
        lengthUp_.setEnabled (false);
        stepsButton_.setEnabled (false);
        return;
    }

    const double bars = pattern_.lengthBeats / beatsPerBar_;
    const auto barsStr = juce::String (bars, bars == std::floor (bars) ? 0 : 2);
    const auto notesStr = juce::String ((int) pattern_.notes.size());
    juce::String text = (bars == 1.0
                            ? TRANS ("PIANO ROLL  ·  {title}  ·  {bars} BAR  ·  {notes} NOTES"_u)
                            : TRANS ("PIANO ROLL  ·  {title}  ·  {bars} BARS  ·  {notes} NOTES"_u))
                            .replace ("{title}", title_)
                            .replace ("{bars}", barsStr)
                            .replace ("{notes}", notesStr);

    if (sharedBy_ > 1)
        text += "  ·  "_u + TRANS ("SHARED BY {count} CLIPS").replace ("{count}", juce::String (sharedBy_));

    header_.setText (text, juce::dontSendNotification);
    lengthDown_.setEnabled (pattern_.lengthBeats > beatsPerBar_ + 1.0e-9);
    lengthUp_.setEnabled (pattern_.lengthBeats < beatsPerBar_ * kMaxBars - 1.0e-9);
    stepsButton_.setEnabled (true);
}

void PianoRoll::setStepGridVisible (bool visible)
{
    const bool show = visible && hasPattern_;

    if (stepGridVisible_ == show)
        return;

    stepGridVisible_ = show;
    stepGrid_.setVisible (show);

    if (show)
        stepGrid_.setPattern (pattern_, beatsPerBar_);

    resized();
    repaint();
}

// ------------------------------------------------------------- geometry

juce::Rectangle<int> PianoRoll::rulerArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (headerHeight);
    area.removeFromLeft (keyboardWidth);
    return area.removeFromTop (rulerHeight);
}

double PianoRoll::shownBeats() const noexcept
{
    const auto length = pattern_.lengthBeats;
    return viewBeats_ > 0.0 && viewBeats_ < length ? viewBeats_ : length;
}

void PianoRoll::zoomBeats (double factor, int anchorX)
{
    if (! hasPattern_ || ! (pattern_.lengthBeats > 0.0))
        return;

    const auto grid = gridArea();
    const auto length = pattern_.lengthBeats;
    const double anchor = beatAtX (anchorX);
    const double t = grid.getWidth() > 0 ? (double) (anchorX - grid.getX()) / (double) grid.getWidth() : 0.5;
    const double shown = std::clamp (shownBeats() * factor, std::min (1.0, length), length);

    viewBeats_ = shown >= length - 1.0e-9 ? 0.0 : shown;
    viewStart_ = viewBeats_ > 0.0 ? std::clamp (anchor - std::clamp (t, 0.0, 1.0) * shown, 0.0, length - shown) : 0.0;
    repaint();
}

void PianoRoll::scrollBeats (double beats)
{
    if (! (viewBeats_ > 0.0))
        return;

    viewStart_ = std::clamp (viewStart_ + beats, 0.0, std::max (0.0, pattern_.lengthBeats - shownBeats()));
    repaint();
}

void PianoRoll::setRowHeight (int height)
{
    // The pitch under the centre stays where it is.
    const auto grid = gridArea();
    const int centre = pitchAtY (grid.getCentreY());
    rowHeight = std::clamp (height, minRowHeight, maxRowHeight);
    scrollTo (centre + visibleRows() / 2);
}

juce::Rectangle<int> PianoRoll::gridArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (headerHeight + rulerHeight);
    area.removeFromBottom (velocityHeight);

    // Adım ızgarası nota ızgarası ile velocity şeridinin arasındadır.
    if (stepGridVisible_)
        area.removeFromBottom (stepGridHeight);

    area.removeFromLeft (keyboardWidth);
    return area;
}

juce::Rectangle<int> PianoRoll::keyboardArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (headerHeight + rulerHeight);
    area.removeFromBottom (velocityHeight);

    if (stepGridVisible_)
        area.removeFromBottom (stepGridHeight);

    return area.removeFromLeft (keyboardWidth);
}

juce::Rectangle<int> PianoRoll::velocityArea() const
{
    // Velocity şeridi en altta kalır; adım ızgarası onun üstüne girer.
    auto area = getLocalBounds();
    area.removeFromLeft (keyboardWidth);
    return area.removeFromBottom (velocityHeight);
}

float PianoRoll::velocityAtY (int y) const
{
    const auto lane = velocityArea().reduced (0, 4);
    const float v = 1.0f - (float) (y - lane.getY()) / (float) std::max (1, lane.getHeight());
    return std::clamp (v, 0.01f, 1.0f);
}

int PianoRoll::visibleRows() const
{
    return std::max (1, gridArea().getHeight() / rowHeight + 1);
}

double PianoRoll::beatAtX (int x) const
{
    const auto grid = gridArea();

    if (grid.getWidth() <= 0 || ! hasPattern_)
        return 0.0;

    return viewStart_ + (double) (x - grid.getX()) / (double) grid.getWidth() * shownBeats();
}

float PianoRoll::xForBeat (double beat) const
{
    const auto grid = gridArea();

    if (! hasPattern_ || ! (pattern_.lengthBeats > 0.0))
        return (float) grid.getX();

    return (float) grid.getX()
         + (float) ((beat - viewStart_) / shownBeats() * (double) grid.getWidth());
}

int PianoRoll::pitchAtY (int y) const
{
    return topPitch_ - (y - gridArea().getY()) / rowHeight;
}

float PianoRoll::yForPitch (int pitch) const
{
    return (float) (gridArea().getY() + (topPitch_ - pitch) * rowHeight);
}

juce::Rectangle<float> PianoRoll::noteBounds (const model::Note& note) const
{
    const float left = xForBeat (note.beat);
    const float right = xForBeat (note.beat + note.length);
    return { left, yForPitch (note.pitch), std::max (3.0f, right - left), (float) rowHeight };
}

bool PianoRoll::nearRightEdge (const model::Note& note, int x) const
{
    const auto bounds = noteBounds (note);
    return (float) x >= bounds.getRight() - (float) kEdgeGrabPixels
        && bounds.getWidth() > (float) kEdgeGrabPixels * 2.0f;
}

void PianoRoll::scrollTo (int topPitch)
{
    topPitch_ = std::clamp (topPitch, std::min (127, visibleRows() - 1), 127);
    repaint();
}

void PianoRoll::setDrumMode (bool drums)
{
    drumMode_ = drums;
    stepGrid_.setDrumRows (drums);
}

void PianoRoll::centreOnNotes()
{
    int centre = drumMode_ ? 44 : 60;

    if (! pattern_.notes.empty())
    {
        int low = 127;
        int high = 0;

        for (const auto& note : pattern_.notes)
        {
            low = std::min (low, note.pitch);
            high = std::max (high, note.pitch);
        }

        centre = (low + high) / 2;
    }

    scrollTo (centre + visibleRows() / 2);
}

// ---------------------------------------------------------------- edits

bool PianoRoll::isSelected (std::size_t index) const noexcept
{
    return std::find (selection_.begin(), selection_.end(), index) != selection_.end();
}

void PianoRoll::commit()
{
    if (! hasPattern_)
        return;

    // Sorting reorders the notes: carry the selection over by value.
    std::vector<model::Note> chosen;

    for (const auto index : selection_)
        if (index < pattern_.notes.size())
            chosen.push_back (pattern_.notes[index]);

    model::sortNotes (pattern_.notes);
    selection_.clear();
    std::vector<bool> taken (pattern_.notes.size(), false);

    for (const auto& note : chosen)
        for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
            if (! taken[i] && pattern_.notes[i] == note)
            {
                taken[i] = true;
                selection_.push_back (i);
                break;
            }

    stepGrid_.setPattern (pattern_, beatsPerBar_);

    refreshHeader();
    repaint();

    if (onPatternEdited)
        onPatternEdited (pattern_);
}

void PianoRoll::changeLength (int barDelta)
{
    if (! hasPattern_)
        return;

    const double bars = std::round (pattern_.lengthBeats / beatsPerBar_);
    const double target = std::clamp (bars + barDelta, 1.0, (double) kMaxBars) * beatsPerBar_;

    if (std::abs (target - pattern_.lengthBeats) < 1.0e-9)
        return;

    pattern_ = withLength (pattern_, target);
    selection_.clear();
    commit();
}

void PianoRoll::deleteSelection()
{
    if (selection_.empty())
        return;

    std::vector<model::Note> kept;

    for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
        if (! isSelected (i))
            kept.push_back (pattern_.notes[i]);

    pattern_.notes = std::move (kept);
    selection_.clear();
    commit();
}

std::vector<model::Note>& PianoRoll::clipboard()
{
    // One note clipboard for every piano roll: copy in one clip, paste in another.
    static std::vector<model::Note> notes;
    return notes;
}

void PianoRoll::copySelection (bool cut)
{
    const auto block = noteBlock (pattern_, selection_, grid_);

    if (block.notes.empty())
        return;

    clipboard() = block.notes;
    clipboardSpan_ = block.span;
    pasteBeat_ = block.startBeat + block.span;

    if (cut)
    {
        pasteBeat_ = block.startBeat;
        deleteSelection();
    }
}

void PianoRoll::pasteNotes (std::optional<double> at)
{
    if (clipboard().empty())
        return;

    // At the playhead when it is inside this pattern, else after the block
    // that was copied (so repeated pastes lay copies end to end).
    const double beat = at.has_value() ? *at
                      : playhead_.has_value() ? snapBeatDown (*playhead_, grid_)
                                              : pasteBeat_;
    auto inserted = insertNotes (pattern_, clipboard(), beat, beatsPerBar_, kMaxBars);

    if (inserted.inserted.empty())
        return;

    pattern_ = std::move (inserted.pattern);
    selection_ = std::move (inserted.inserted);
    pasteBeat_ = beat + std::max (clipboardSpan_, grid_);
    commit();
}

void PianoRoll::quantize()
{
    if (! hasPattern_ || pattern_.notes.empty())
        return;

    // Same note order, so commit() carries the selection over the re-sort.
    auto quantized = quantizeNotes (pattern_, selection_, grid_, quantizeStrength_);

    if (quantized == pattern_)
        return;

    pattern_ = std::move (quantized);
    commit();
}

void PianoRoll::duplicateSelection()
{
    const auto block = noteBlock (pattern_, selection_, grid_);

    if (block.notes.empty())
        return;

    // Selected with a box: the copy lands one box width later, so a box drawn
    // from three beats before a note repeats it every three beats. Otherwise
    // the notes' own span (rounded up to the grid) is the step.
    auto sorted = selection_, boxed = boxSelection_;
    std::sort (sorted.begin(), sorted.end());
    std::sort (boxed.begin(), boxed.end());
    const bool byBox = boxEnd_ > boxStart_ && sorted == boxed;
    const double step = byBox ? boxEnd_ - boxStart_ : block.span;

    auto inserted = insertNotes (pattern_, block.notes, block.startBeat + step,
                                 beatsPerBar_, kMaxBars);

    if (inserted.inserted.empty())
        return;

    pattern_ = std::move (inserted.pattern);
    selection_ = std::move (inserted.inserted);

    if (byBox)
    {
        // The box moves on with the copy: the next CTRL+D continues the row.
        boxStart_ += step;
        boxEnd_ += step;
        boxSelection_ = selection_;
    }

    commit();
}

// ---------------------------------------------------------------- mouse

void PianoRoll::mouseDown (const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    changed_ = false;
    drag_ = DragMode::none;

    if (hasPattern_ && rulerArea().contains (event.getPosition()))
    {
        drag_ = DragMode::zoom;
        zoomFrom_ = event.getPosition();
        zoomFromBeats_ = shownBeats();
        zoomFromStart_ = viewStart_;
        setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
        return;
    }

    if (hasPattern_ && velocityArea().contains (event.getPosition()))
    {
        // The stem nearest the mouse (selected notes first, then any).
        std::optional<std::size_t> best;
        float bestDistance = 6.0f;

        for (int pass = 0; pass < 2 && ! best.has_value(); ++pass)
            for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
            {
                if (pass == 0 && ! isSelected (i))
                    continue;

                const float distance = std::abs (xForBeat (pattern_.notes[i].beat) + 2.0f - (float) event.x);

                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = i;
                }
            }

        if (! best.has_value())
            return;

        if (! isSelected (*best))
            selection_ = { *best };

        anchor_ = *best;
        velocityStart_ = pattern_.notes[*best].velocity;
        velocityOrigin_.clear();

        for (const auto index : selection_)
            velocityOrigin_.emplace_back (index, pattern_.notes[index].velocity);

        drag_ = DragMode::velocity;
        mouseDrag (event);
        return;
    }

    if (! hasPattern_ || ! gridArea().contains (event.getPosition()))
        return;

    const double beat = beatAtX (event.x);
    const int pitch = pitchAtY (event.y);

    if (pitch < 0 || pitch > 127 || beat < 0.0 || beat >= pattern_.lengthBeats)
        return;

    const auto hit = noteAt (pattern_, beat, pitch);

    if (event.mods.isPopupMenu())
    {
        if (hit.has_value())
        {
            pattern_.notes.erase (pattern_.notes.begin() + (std::ptrdiff_t) *hit);
            selection_.clear();
            commit();
        }

        return;
    }

    if (hit.has_value())
    {
        if (event.mods.isShiftDown())
        {
            // Shift+click toggles a note in the selection.
            if (isSelected (*hit))
                selection_.erase (std::find (selection_.begin(), selection_.end(), *hit));
            else
                selection_.push_back (*hit);

            repaint();
            return;
        }

        if (! isSelected (*hit))
            selection_ = { *hit };

        anchor_ = *hit;
        dragOrigin_ = pattern_.notes[*hit];
        drag_ = nearRightEdge (dragOrigin_, event.x) ? DragMode::resize : DragMode::move;
    }
    else if (event.getNumberOfClicks() < 2)
    {
        // Dragging on the empty grid draws a selection box; SHIFT adds to what
        // is already selected. A double click writes a note (below).
        drag_ = DragMode::marquee;
        marquee_ = { event.getPosition(), event.getPosition() };
        marqueeBase_.clear();

        if (event.mods.isShiftDown())
            marqueeBase_ = selection_;

        selection_ = marqueeBase_;
        repaint();
        return;
    }
    else
    {
        model::Note note;
        note.beat = snapBeatDown (beat, grid_);
        note.pitch = pitch;
        note.length = lastLength_;
        note.velocity = 0.8f;
        note = clampNote (note, pattern_.lengthBeats, grid_);

        pattern_.notes.push_back (note);
        selection_ = { pattern_.notes.size() - 1 };
        anchor_ = pattern_.notes.size() - 1;
        dragOrigin_ = note;
        drag_ = DragMode::move;
        changed_ = true;
    }

    // Every selected note moves / resizes with the one under the mouse.
    groupOrigin_.clear();

    for (const auto index : selection_)
        groupOrigin_.emplace_back (index, pattern_.notes[index]);

    dragStartBeat_ = beat;
    dragStartPitch_ = pitch;
    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& event)
{
    if (drag_ == DragMode::zoom)
    {
        // Ableton's ruler: down zooms in around where the drag started,
        // sideways moves the view the other way, like grabbing the page.
        const auto grid = gridArea();
        const auto length = pattern_.lengthBeats;
        const double shown = std::clamp (zoomFromBeats_ * std::exp ((double) (zoomFrom_.y - event.y) * 0.01),
                                         std::min (1.0, length), length);
        const double t = grid.getWidth() > 0 ? (double) (zoomFrom_.x - grid.getX()) / (double) grid.getWidth() : 0.5;
        const double anchor = zoomFromStart_ + t * zoomFromBeats_;
        const double pan = (double) (zoomFrom_.x - event.x) / (double) std::max (1, grid.getWidth()) * shown;

        viewBeats_ = shown >= length - 1.0e-9 ? 0.0 : shown;
        viewStart_ = viewBeats_ > 0.0 ? std::clamp (anchor - t * shown + pan, 0.0, length - shown) : 0.0;
        repaint();
        return;
    }

    if (drag_ == DragMode::velocity)
    {
        const float delta = velocityAtY (event.y) - velocityStart_;

        for (const auto& [index, origin] : velocityOrigin_)
        {
            if (index >= pattern_.notes.size())
                continue;

            const float v = std::clamp (origin + delta, 0.01f, 1.0f);

            if (pattern_.notes[index].velocity != v)
            {
                pattern_.notes[index].velocity = v;
                changed_ = true;
            }
        }

        repaint();
        return;
    }

    if (drag_ == DragMode::marquee)
    {
        marquee_ = { marquee_.getStart(), event.getPosition() };
        const auto area = juce::Rectangle<float> (marquee_.getStart().toFloat(),
                                                  marquee_.getEnd().toFloat());
        selection_ = marqueeBase_;

        for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
            if (noteBounds (pattern_.notes[i]).intersects (area) && ! isSelected (i))
                selection_.push_back (i);

        repaint();
        return;
    }

    if (drag_ == DragMode::none || anchor_ >= pattern_.notes.size())
        return;

    double beatDelta = 0.0;
    int pitchDelta = 0;
    double lengthDelta = 0.0;

    if (drag_ == DragMode::move)
    {
        beatDelta = snapBeatNearest (dragOrigin_.beat + beatAtX (event.x) - dragStartBeat_, grid_)
                  - dragOrigin_.beat;
        pitchDelta = pitchAtY (event.y) - dragStartPitch_;
    }
    else
    {
        lengthDelta = snapBeatNearest (beatAtX (event.x), grid_) - dragOrigin_.beat
                    - dragOrigin_.length;
    }

    for (const auto& [index, origin] : groupOrigin_)
    {
        if (index >= pattern_.notes.size())
            continue;

        auto note = origin;
        note.beat += beatDelta;
        note.pitch += pitchDelta;
        note.length += lengthDelta;
        note = clampNote (note, pattern_.lengthBeats, grid_);

        if (pattern_.notes[index] != note)
        {
            pattern_.notes[index] = note;
            changed_ = true;
        }
    }

    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    const auto mode = drag_;
    drag_ = DragMode::none;

    if (mode == DragMode::zoom)
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        return;
    }

    if (mode == DragMode::marquee)
    {
        const auto a = beatAtX (marquee_.getStartX());
        const auto b = beatAtX (marquee_.getEndX());
        const auto snap = [this] (double beat) { return grid_ > 0.0 ? std::round (beat / grid_) * grid_ : beat; };
        boxStart_ = std::max (0.0, snap (std::min (a, b)));
        boxEnd_ = std::max (0.0, snap (std::max (a, b)));
        boxSelection_ = selection_;
        repaint();
        return;
    }

    if (mode == DragMode::none || ! changed_)
        return;

    if (anchor_ < pattern_.notes.size() && mode != DragMode::velocity)
        lastLength_ = pattern_.notes[anchor_].length;

    changed_ = false;
    commit();
}

void PianoRoll::mouseMove (const juce::MouseEvent& event)
{
    auto nextCursor = juce::MouseCursor::NormalCursor;

    if (hasPattern_ && gridArea().contains (event.getPosition()))
    {
        const auto hit = noteAt (pattern_, beatAtX (event.x), pitchAtY (event.y));

        if (hit.has_value())
            nextCursor = nearRightEdge (pattern_.notes[*hit], event.x)
                ? juce::MouseCursor::LeftRightResizeCursor
                : juce::MouseCursor::DraggingHandCursor;
    }

    setMouseCursor (nextCursor);
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto mods = event.mods;

    // CTRL + wheel (and a touchpad pinch, which Windows sends as that) zooms
    // time around the mouse; SHIFT + wheel or a sideways swipe scrolls it;
    // ALT + wheel makes the rows taller or shorter.
    if (mods.isCommandDown())
    {
        zoomBeats (std::exp (-(double) wheel.deltaY * 1.5), event.x);
        return;
    }

    if (mods.isAltDown())
    {
        setRowHeight (rowHeight + (wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0)));
        return;
    }

    if (mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const float delta = mods.isShiftDown() ? wheel.deltaY : -wheel.deltaX;
        scrollBeats (-(double) delta * shownBeats() * 0.5);
        return;
    }

    // Rows follow the size of the movement: a mouse notch (about 0.12) is two
    // rows, a touchpad's stream of small steps glides instead of racing.
    wheelRows_ += wheel.deltaY * 16.0f;
    const int rows = (int) wheelRows_;
    wheelRows_ -= (float) rows;

    if (rows != 0)
        scrollTo (topPitch_ + rows);
}

void PianoRoll::mouseMagnify (const juce::MouseEvent& event, float scaleFactor)
{
    if (scaleFactor > 0.0f)
        zoomBeats (1.0 / (double) scaleFactor, event.x);
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& event)
{
    // A double-click in the ruler shows the whole pattern again.
    if (rulerArea().contains (event.getPosition()))
    {
        viewBeats_ = 0.0;
        viewStart_ = 0.0;
        repaint();
    }
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    if (! hasPattern_)
        return false;

    const auto mods = key.getModifiers();
    const auto code = key.getKeyCode();
    const auto character = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    // Windows can send Ctrl+letter as control code 1..26 (see MainComponent).
    const bool ctrl = (mods.isCommandDown() || (code >= 1 && code <= 26)) && ! mods.isAltDown();
    const auto isCtrl = [&] (char letter)
    {
        return ctrl && (code == letter - 'a' + 'A' || code == letter
                        || character == (juce::juce_wchar) letter
                        || code == letter - 'a' + 1);
    };

    if (isCtrl ('a'))
    {
        selection_.clear();

        for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
            selection_.push_back (i);

        repaint();
        return true;
    }

    if (isCtrl ('c') || isCtrl ('x'))
    {
        copySelection (isCtrl ('x'));
        return true;
    }

    if (isCtrl ('v'))
    {
        pasteNotes();
        return true;
    }

    if (isCtrl ('d'))
    {
        duplicateSelection();
        return true;
    }

    if (! ctrl && (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)))
    {
        const int step = (key.isKeyCode (juce::KeyPress::upKey) ? 1 : -1) * (mods.isShiftDown() ? 12 : 1);
        applyTool (transposeNotes (pattern_, selection_, step), true);
        return true;
    }

    // LEFT / RIGHT move the selected notes one grid step; with SHIFT they
    // get one step shorter / longer (Ableton keys).
    if (! ctrl && (key.isKeyCode (juce::KeyPress::leftKey) || key.isKeyCode (juce::KeyPress::rightKey)))
    {
        if (selection_.empty())
            return true;

        const double step = (key.isKeyCode (juce::KeyPress::rightKey) ? 1.0 : -1.0) * grid_;

        applyTool (mods.isShiftDown() ? resizeNotes (pattern_, selection_, step, grid_)
                                      : shiftNotes (pattern_, selection_, step),
                   true);
        return true;
    }

    // + / - zoom time around the middle of the view (0: the whole pattern).
    if (! ctrl && (character == '+' || character == '=' || character == '-'))
    {
        zoomBeats (character == '-' ? 1.25 : 0.8, gridArea().getCentreX());
        return true;
    }

    if (! ctrl && character == '0')
    {
        viewBeats_ = 0.0;
        viewStart_ = 0.0;
        repaint();
        return true;
    }

    if (isCtrl ('u'))
    {
        quantize();
        return true;
    }

    if (ctrl && (code == '1' || code == '2'))
    {
        // CTRL+1 finer, CTRL+2 coarser, like Ableton.
        const int index = std::clamp (gridBox_.getSelectedId() - 1 + (code == '1' ? 1 : -1),
                                      0, (int) std::size (gridChoices) - 1);
        gridBox_.setSelectedId (index + 1);   // onChange applies it
        return true;
    }

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (! selection_.empty())
        {
            deleteSelection();
            return true;
        }

        // No notes selected: offer DELETE to the window, which removes the
        // selected clip. Swallowing it here made the hint bar's "DELETE
        // remove" a silent no-op whenever the editor was open (opening a MIDI
        // clip focuses the editor).
        return false;
    }

    if (key == juce::KeyPress::escapeKey)
    {
        if (! selection_.empty())
        {
            selection_.clear();
            repaint();
        }
        else if (onClose)
        {
            onClose();
        }

        return true;
    }

    return false;   // SPACE, CTRL+Z, ... go to the window
}

// ---------------------------------------------------------------- paint

void PianoRoll::resized()
{
    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (4, 3);

    closeButton_.setBounds (header.removeFromRight (64));
    header.removeFromRight (10);
    lengthUp_.setBounds (header.removeFromRight (28));
    header.removeFromRight (4);
    lengthDown_.setBounds (header.removeFromRight (28));
    header.removeFromRight (10);
    quantizeButton_.setBounds (header.removeFromRight (28));
    header.removeFromRight (4);
    loopButton_.setBounds (header.removeFromRight (52));
    header.removeFromRight (4);
    stepsButton_.setBounds (header.removeFromRight (52));
    header.removeFromRight (4);
    gridBox_.setBounds (header.removeFromRight (78));
    header.removeFromRight (10);
    header_.setBounds (header);

    auto body = getLocalBounds().withTrimmedTop (headerHeight);
    body.removeFromBottom (velocityHeight);

    if (stepGridVisible_)
        stepGrid_.setBounds (body.removeFromBottom (stepGridHeight));
    else
        stepGrid_.setBounds ({});

    if (needsCentre_ && gridArea().getHeight() > 0)
    {
        needsCentre_ = false;
        centreOnNotes();
    }
    else
    {
        scrollTo (topPitch_);
    }
}

void PianoRoll::paint (juce::Graphics& g)
{
    // A playing transport damages one column (setPlayheadBeat). The margin
    // covers rounding under the window's fractional scale.
    const auto damage = g.getClipBounds().expanded (2);

    g.setColour (theme::backgroundBottom);
    g.fillRect (getLocalBounds());

    const auto grid = gridArea();
    const auto keys = keyboardArea();
    const int rows = visibleRows();

    if (hasPattern_ && rulerArea().intersects (damage))
    {
        // The ruler: bar numbers over the grid, the handle for zooming.
        const auto ruler = rulerArea();
        g.setColour (theme::panel);
        g.fillRect (ruler);
        g.setColour (theme::panelBorder);
        g.drawHorizontalLine (ruler.getBottom() - 1, (float) ruler.getX(), (float) ruler.getRight());
        g.setFont (theme::font (9.0f));

        const int firstBar = (int) std::floor (viewStart_ / beatsPerBar_);
        const int lastBar = (int) std::ceil ((viewStart_ + shownBeats()) / beatsPerBar_);
        const double barWidth = beatsPerBar_ / std::max (1.0e-9, shownBeats()) * (double) grid.getWidth();
        const int every = barWidth < 24.0 ? (barWidth < 12.0 ? 4 : 2) : 1;

        for (int bar = firstBar; bar <= lastBar; ++bar)
        {
            const int x = (int) std::round (xForBeat (bar * beatsPerBar_));

            if (x < ruler.getX() || x > ruler.getRight())
                continue;

            g.setColour (theme::textMuted);
            g.drawVerticalLine (x, (float) ruler.getBottom() - 5.0f, (float) ruler.getBottom());

            if (bar % every == 0)
                g.drawText (juce::String (bar + 1), x + 3, ruler.getY(), 40, ruler.getHeight(),
                            juce::Justification::centredLeft, false);
        }
    }

    // Rows and keyboard.
    g.saveState();
    g.reduceClipRegion (getLocalBounds().withTrimmedTop (headerHeight));

    const bool keysDamaged = keys.intersects (damage);

    for (int row = 0; row < rows; ++row)
    {
        const int pitch = topPitch_ - row;

        if (pitch < 0)
            break;

        const int y = grid.getY() + row * rowHeight;
        const bool black = isBlackKey (pitch);

        if (damage.getY() < y + rowHeight && damage.getBottom() > y)
        {
            g.setColour (black ? theme::backgroundBottom.darker (0.25f)
                               : theme::panel.brighter (0.03f));
            g.fillRect (grid.getX(), y, grid.getWidth(), rowHeight);

            if (keysDamaged)
            {
                g.setColour (black ? juce::Colour (0xff15161a) : juce::Colour (0xffd9dbe1));
                g.fillRect (keys.getX(), y, keys.getWidth() - (black ? 14 : 0), rowHeight - 1);
            }
        }

        if (pitch % 12 == 0)
        {
            g.setColour (theme::panelBorder);
            g.drawHorizontalLine (y + rowHeight - 1, (float) grid.getX(), (float) grid.getRight());

            if (keysDamaged)
            {
                g.setColour (juce::Colours::black.withAlpha (0.7f));
                g.setFont (theme::font (9.0f, true));
                g.drawText (pitchName (pitch), keys.withY (y).withHeight (rowHeight).reduced (4, 0),
                            juce::Justification::centredRight);
            }
        }
    }

    if (hasPattern_)
    {
        // Zoomed in, notes and lines outside the view must not spill over
        // the keyboard: everything below draws inside the grid.
        const juce::Graphics::ScopedSaveState gridOnly (g);
        g.reduceClipRegion (grid);

        // Vertical grid: snap steps faint, beats medium, bars strong.
        const auto steps = (int) std::ceil (pattern_.lengthBeats / grid_ - 1.0e-9);

        for (int step = 0; step <= steps; ++step)
        {
            const double beat = step * grid_;
            const int x = (int) std::round (xForBeat (beat));

            if (x < damage.getX() || x >= damage.getRight())
                continue;

            const bool bar = std::abs (std::fmod (beat, beatsPerBar_)) < 1.0e-9;
            const bool wholeBeat = std::abs (beat - std::round (beat)) < 1.0e-9;

            g.setColour (bar ? theme::gridLine.brighter (0.35f)
                             : wholeBeat ? theme::gridLine
                                         : theme::gridLineMinor);
            g.drawVerticalLine (x, (float) grid.getY(), (float) grid.getBottom());
        }

        for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
        {
            const auto& note = pattern_.notes[i];
            const auto bounds = noteBounds (note).reduced (0.5f, 1.0f);

            if (! bounds.intersects (grid.toFloat()) || ! bounds.intersects (damage.toFloat()))
                continue;

            g.setColour (colour_.withAlpha (0.45f + 0.55f * note.velocity));
            g.fillRoundedRectangle (bounds, 2.5f);

            if (isSelected (i))
            {
                g.setColour (theme::text);
                g.drawRoundedRectangle (bounds, 2.5f, 1.4f);
            }
        }

        if (drag_ == DragMode::marquee)
        {
            const auto area = juce::Rectangle<float> (marquee_.getStart().toFloat(),
                                                      marquee_.getEnd().toFloat());
            g.setColour (theme::accent.withAlpha (0.15f));
            g.fillRect (area);
            g.setColour (theme::accent.withAlpha (0.7f));
            g.drawRect (area, 1.0f);
        }

        if (playhead_.has_value())
        {
            g.setColour (theme::accentBright);
            g.drawVerticalLine ((int) std::round (xForBeat (*playhead_)),
                                (float) grid.getY(), (float) grid.getBottom());
        }
    }
    else
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (12.0f));
        g.drawText (TRANS ("Double-click a clip in the arrangement to edit its notes"),
                    grid, juce::Justification::centred);
    }

    g.restoreState();

    if (getLocalBounds().removeFromBottom (velocityHeight).intersects (damage))
        paintVelocityLane (g);

    // The frame is four lines along the edges; damage away from them cannot
    // show a new one.
    const auto frame = getLocalBounds();

    if (damage.intersects (frame.withHeight (1)) || damage.intersects (frame.withTop (frame.getBottom() - 1))
        || damage.intersects (frame.withWidth (1)) || damage.intersects (frame.withLeft (frame.getRight() - 1))
        || damage.intersects (frame.withTop (headerHeight - 1).withHeight (1)))
    {
        g.setColour (theme::panelBorder);
        g.drawRect (frame);
        g.drawHorizontalLine (headerHeight - 1, 0.0f, (float) getWidth());
    }
}

void PianoRoll::paintVelocityLane (juce::Graphics& g)
{
    // A playhead tick reaches a couple of rows into this lane, so that is often
    // all of it that is damaged. Each stem is a line and a dot and the label is
    // a text layout, so the ones this damage cannot show are skipped.
    const auto damage = g.getClipBounds().expanded (4);

    const auto lane = velocityArea();
    const auto label = getLocalBounds().removeFromBottom (velocityHeight).removeFromLeft (keyboardWidth);

    g.setColour (theme::backgroundBottom.darker (0.2f));
    g.fillRect (lane);
    g.setColour (theme::panel);
    g.fillRect (label);

    if (damage.getY() <= lane.getY() + 1)
    {
        g.setColour (theme::panelBorder);
        g.drawHorizontalLine (lane.getY(), 0.0f, (float) getWidth());
    }

    if (damage.intersects (label))
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (9.0f, true));
        g.drawText (TRANS ("VEL"), label, juce::Justification::centred);
    }

    if (! hasPattern_)
        return;

    const auto inner = lane.reduced (0, 4);

    // Stems of notes outside a zoomed view stay out of the label.
    const juce::Graphics::ScopedSaveState laneOnly (g);
    g.reduceClipRegion (lane.withLeft (gridArea().getX() - 4));

    for (int pass = 0; pass < 2; ++pass)   // selected stems drawn on top
        for (std::size_t i = 0; i < pattern_.notes.size(); ++i)
        {
            const bool selected = isSelected (i);

            if (selected != (pass == 1))
                continue;

            const auto& note = pattern_.notes[i];
            const float x = xForBeat (note.beat) + 2.0f;

            // A stem is vertical: only its column decides whether the damage
            // can show any of it.
            if (const int column = juce::roundToInt (x);
                column + 4 < damage.getX() || column - 4 >= damage.getRight())
                continue;

            const float y = (float) inner.getBottom() - note.velocity * (float) inner.getHeight();

            g.setColour (selected ? theme::text : colour_.withAlpha (0.85f));
            g.drawLine (x, (float) inner.getBottom(), x, y, 1.5f);
            g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f);
        }
}

void PianoRoll::applyTool (model::Pattern edited, bool keepSelection)
{
    if (! hasPattern_ || edited == pattern_)
        return;

    pattern_ = std::move (edited);

    if (! keepSelection)
        selection_.clear();

    commit();
    grabKeyboardFocus();   // the tool buttons sit outside the roll; DELETE stays on the notes
}

juce::TextButton& PianoRoll::addTool (const juce::String& text, const juce::String& tooltip,
                                      std::function<void()> onClick)
{
    auto button = std::make_unique<juce::TextButton> (text);
    button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
    button->setColour (juce::TextButton::textColourOffId, theme::text);
    button->setTooltip (tooltip);
    button->setWantsKeyboardFocus (false);
    button->onClick = std::move (onClick);
    tools_.addAndMakeVisible (*button);
    toolButtons_.push_back (std::move (button));
    return *toolButtons_.back();
}

void PianoRoll::buildTools()
{
    tools_.onLayout = [this] { layoutTools(); };

    const auto showMenu = [] (juce::PopupMenu menu, juce::Component* target, std::function<void (int)> done)
    {
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), std::move (done));
    };

    for (const int semitones : { 1, -1, 12, -12 })
        addTool (semitones == 1 ? "+1 st" : semitones == -1 ? "-1 st" : semitones == 12 ? "+Oct" : "-Oct",
                 TRANS ("Transpose the selected notes (all if none)"),
                 [this, semitones]
                 {
                     applyTool (transposeNotes (pattern_, selection_, semitones), true);
                 });

    auto& chord = addTool (TRANS ("Chord"), TRANS ("Add a chord on the selected notes (all if none)"), {});
    chord.onClick = [this, showMenu, &chord]
    {
        juce::PopupMenu menu;
        menu.addItem (1, TRANS ("Major triad"));
        menu.addItem (2, TRANS ("Minor triad"));
        menu.addItem (3, TRANS ("Major 7th"));
        menu.addItem (4, TRANS ("Minor 7th"));
        menu.addItem (5, TRANS ("Power chord (5th + octave)"));
        menu.addItem (6, TRANS ("Octave"));
        showMenu (std::move (menu), &chord, [this] (int r)
        {
            const std::vector<int> shapes[] = { { 4, 7 }, { 3, 7 }, { 4, 7, 11 }, { 3, 7, 10 }, { 7, 12 }, { 12 } };

            if (r >= 1 && r <= 6)
                applyTool (addChordNotes (pattern_, selection_, shapes[r - 1]), true);
        });
    };

    auto& arp = addTool (TRANS ("Arp"), TRANS ("Write the selected notes as an arpeggio on the grid"), {});
    arp.onClick = [this, showMenu, &arp]
    {
        juce::PopupMenu menu;
        menu.addItem (1, TRANS ("Up"));
        menu.addItem (2, TRANS ("Down"));
        menu.addItem (3, TRANS ("Up-down"));
        showMenu (std::move (menu), &arp, [this] (int r)
        {
            if (r >= 1)
                applyTool (arpeggiateNotes (pattern_, selection_, grid_, r - 1), false);
        });
    };

    addTool (TRANS ("Legato"), TRANS ("Extend each note to the next one"), [this] { applyTool (legatoNotes (pattern_, selection_), true); });
    addTool (TRANS ("Join"), TRANS ("Join touching notes of the same pitch"), [this] { applyTool (joinNotes (pattern_, selection_), false); });
    addTool (TRANS ("Split"), TRANS ("Split the notes at the grid"), [this] { applyTool (splitNotesAtGrid (pattern_, selection_, grid_), false); });

    auto& key = addTool (TRANS ("Key"), TRANS ("Snap the notes to this key"), {});
    key.onClick = [this, showMenu, &key]
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        juce::PopupMenu menu;

        for (int i = 0; i < 12; ++i)
            menu.addItem (i + 1, names[i], true, scaleRoot_ == i);

        showMenu (std::move (menu), &key, [this] (int r)
        {
            if (r >= 1)
            {
                scaleRoot_ = r - 1;
                applyTool (snapNotesToScale (pattern_, selection_, scaleRoot_, scale_), true);
            }
        });
    };

    auto& scale = addTool (TRANS ("Scale"), TRANS ("Snap the notes to this scale"), {});
    scale.onClick = [this, showMenu, &scale]
    {
        juce::PopupMenu menu;
        menu.addItem (1, TRANS ("Major"), true, scale_ == MelodyScale::major);
        menu.addItem (2, TRANS ("Minor"), true, scale_ == MelodyScale::minor);
        menu.addItem (3, TRANS ("Pentatonic"), true, scale_ == MelodyScale::pentatonic);
        showMenu (std::move (menu), &scale, [this] (int r)
        {
            if (r >= 1)
            {
                scale_ = r == 1 ? MelodyScale::major : r == 2 ? MelodyScale::minor : MelodyScale::pentatonic;
                applyTool (snapNotesToScale (pattern_, selection_, scaleRoot_, scale_), true);
            }
        });
    };

    auto& repeat = addTool (TRANS ("Repeat"), TRANS ("Repeat the selected notes to the end of the clip"), {});
    repeat.onClick = [this, showMenu, &repeat]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "1/4");
        menu.addItem (2, "1/8");
        menu.addItem (3, "1/16");
        menu.addItem (4, "1/32");
        showMenu (std::move (menu), &repeat, [this] (int r)
        {
            const double steps[] = { 1.0, 0.5, 0.25, 0.125 };

            if (r >= 1)
                applyTool (repeatNotes (pattern_, selection_, steps[r - 1]), true);
        });
    };

    auto& delay = addTool (TRANS ("Delay"), TRANS ("Move the selected notes later"), {});
    delay.onClick = [this, showMenu, &delay]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "1/4");
        menu.addItem (2, "1/8");
        menu.addItem (3, "1/16");
        showMenu (std::move (menu), &delay, [this] (int r)
        {
            const double delays[] = { 1.0, 0.5, 0.25 };

            if (r >= 1)
                applyTool (delayNotes (pattern_, selection_, delays[r - 1]), true);
        });
    };

    addTool (TRANS ("Generate"), TRANS ("Write a melody, rhythm or chords"), [this] { if (onGenerate != nullptr) onGenerate(); });

    // Humanize: small on purpose, a few milliseconds is already audible. Each
    // press is one undo step, so it can be tried and taken back.
    for (auto* slider : { &humanizeTime_, &humanizeVelocity_ })
    {
        slider->setSliderStyle (juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 16);
        slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider->setWantsKeyboardFocus (false);
        tools_.addAndMakeVisible (*slider);
    }

    humanizeTime_.setRange (0.0, 30.0, 0.5);
    humanizeTime_.setValue (5.0, juce::dontSendNotification);
    humanizeTime_.setTextValueSuffix (" ms");
    humanizeTime_.setTooltip (TRANS ("How far a note may move, either way"));
    humanizeVelocity_.setRange (0.0, 30.0, 1.0);
    humanizeVelocity_.setValue (5.0, juce::dontSendNotification);
    humanizeVelocity_.setTextValueSuffix (" %");
    humanizeVelocity_.setTooltip (TRANS ("How much a note's velocity may change, either way"));

    humanizeTimeLabel_.setText (TRANS ("Time"), juce::dontSendNotification);
    humanizeVelocityLabel_.setText (TRANS ("Vel"), juce::dontSendNotification);

    for (auto* label : { &humanizeTimeLabel_, &humanizeVelocityLabel_ })
    {
        label->setFont (theme::font (10.0f));
        label->setColour (juce::Label::textColourId, theme::textMuted);
        tools_.addAndMakeVisible (*label);
    }

    humanizeApply_ = &addTool (TRANS ("Humanize"), TRANS ("Vary timing and velocity of the selected notes (all if none)"), [this]
    {
        const double beats = humanizeTime_.getValue() * 0.001 * bpm_ / 60.0;
        applyTool (humanizeNotes (pattern_, selection_, beats,
                                  (float) (humanizeVelocity_.getValue() * 0.01), humanizeSeed_++),
                   true);
    });
}

void PianoRoll::layoutTools()
{
    auto area = tools_.getLocalBounds();
    constexpr int toolRow = 20;
    constexpr int gap = 2;
    constexpr int perRow = 4;

    // Everything but the Humanize button, in rows of four.
    const int gridCount = (int) toolButtons_.size() - 1;
    const int cellWidth = (area.getWidth() - gap * (perRow - 1)) / perRow;

    for (int i = 0; i < gridCount; ++i)
    {
        if (i % perRow == 0 && i > 0)
            area.removeFromTop (toolRow + gap);

        toolButtons_[(std::size_t) i]->setBounds (area.getX() + (i % perRow) * (cellWidth + gap),
                                                  area.getY(), cellWidth, toolRow);
    }

    area.removeFromTop (toolRow + gap + 4);

    auto row = area.removeFromTop (toolRow);
    humanizeTimeLabel_.setBounds (row.removeFromLeft (30));
    humanizeTime_.setBounds (row);
    area.removeFromTop (gap);

    row = area.removeFromTop (toolRow);
    humanizeVelocityLabel_.setBounds (row.removeFromLeft (30));
    humanizeVelocity_.setBounds (row);
    area.removeFromTop (gap);

    if (humanizeApply_ != nullptr)
        humanizeApply_->setBounds (area.removeFromTop (toolRow));
}

void PianoRoll::setLoopOn (bool on)
{
    loopButton_.setToggleState (on, juce::dontSendNotification);
    loopButton_.setButtonText (on ? TRANS ("LOOP") : TRANS ("ONCE"));
}

} // namespace phree::m3
