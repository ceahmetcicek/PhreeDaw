#include "ArrangementView.h"
#include "AutomationDraw.h"
#include "AutomationNode.h"
#include "ClipNotes.h"
#include "M3Theme.h"
#include "RoutingUi.h"
#include "SessionContent.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace phree::m3
{

namespace
{
    // Ruler rows (ADR 0045): bar numbers (seek), markers, loop brace.
    constexpr int rulerHeight = 48;
    constexpr int markerRowTop = 18;
    constexpr int loopRowTop = 32;
    constexpr int labelWidth = 200;
    constexpr int rangeHandlePixels = 4;     // the range edge is this easy to grab
    constexpr int laneGap = 1;               // the seam between two rows
    constexpr int scrollBarHeight = 12;
    constexpr int masterMinHeight = 44;   // a channel row, never a thin strip

    // Track header (ADR 0067): colour strip, indent per group level, and the
    // activator / solo / arm keys at the right of the title row.
    constexpr int headerIndent = 10;
    constexpr int indentStep = 12;
    constexpr int maxIndentDepth = 6;
    constexpr int activatorWidth = 22;
    constexpr int chipWidth = 19;
    constexpr int chipGap = 2;
    constexpr int meterWidth = 10;
    constexpr int faderTextWidth = 46;   // "-12.5 dB" beside a header fader
    constexpr int meterGap = 3;
    constexpr int hiddenRow = std::numeric_limits<int>::min();

    // The canvas always offers this much empty room after the last clip, and
    // never less than minCanvasBars in total.
    constexpr int spareBars = 16;
    constexpr int minCanvasBars = 32;
    constexpr int fitMinBars = 8;          // initial zoom shows at least this
    constexpr double minSamplesPerPixel = 16.0;

    std::uint64_t hashPeaks (const std::vector<float>* p1, const std::vector<float>* p2) noexcept
    {
        std::uint64_t h = 1469598103934665603ULL;
        const auto mix = [&] (const std::vector<float>* p)
        {
            if (p == nullptr || p->empty())
                return;
            h ^= (std::uint64_t) p->size();
            h *= 1099511628211ULL;
            const auto step = std::max<std::size_t> (1, p->size() / 64);
            for (std::size_t i = 0; i < p->size(); i += step)
            {
                std::uint32_t bits = 0;
                std::memcpy (&bits, &(*p)[i], sizeof (bits));
                h ^= (std::uint64_t) bits;
                h *= 1099511628211ULL;
            }
        };
        mix (p1);
        mix (p2);
        return h;
    }

    juce::Colour laneColour (int index)
    {
        return index % 2 == 0 ? theme::controlFill.withAlpha (0.46f)
                              : theme::controlFill.withAlpha (0.28f);
    }

    // Lanes keep a Live-like fixed-ish height instead of stretching to fill
    // the window. Extra room below the last track stays empty on purpose.

    // Header key (ADR 0067): a flat key like Live's, lit in `onColour`.
    void paintChip (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text,
                    bool on, juce::Colour onColour)
    {
        if (area.isEmpty())
            return;

        const auto box = area.toFloat().reduced (0.0f, 0.5f);
        g.setColour (on ? onColour : theme::controlFill.brighter (0.55f));
        g.fillRoundedRectangle (box, 2.5f);
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.drawRoundedRectangle (box.reduced (0.5f), 2.5f, 1.0f);

        if (text.isEmpty())
            return;

        g.setColour (on ? juce::Colours::black.withAlpha (0.85f) : theme::text.withAlpha (0.85f));
        g.setFont (theme::font (10.0f, true));
        g.drawText (text, area, juce::Justification::centred, false);
    }
} // namespace

ArrangementView::ArrangementView()
{
    setOpaque (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);

    for (auto* bar : { &scrollBar_, &rowScrollBar_ })
    {
        bar->setColour (juce::ScrollBar::thumbColourId, theme::textMuted.withAlpha (0.35f));
        bar->setColour (juce::ScrollBar::trackColourId, theme::controlFill.withAlpha (0.4f));
        bar->addListener (this);
        addAndMakeVisible (*bar);
    }

    // The rows scroll once they outgrow the window (ADR 0067); that bar
    // hides itself while everything fits.
    scrollBar_.setAutoHide (false);
    rowScrollBar_.setAutoHide (true);

    // Activator / solo / arm are painted, not components (ADR 0067): a
    // hundred tracks would otherwise mean three hundred buttons. mouseDown
    // hit-tests them through headerRouting, like OUT and the sends.

    // No "+" button: the empty space under the last track is the way to add
    // one (drop an instrument or a file there), and right-clicking it opens
    // the same menu. A drop zone takes no room from the timeline and reads
    // like Ableton's.
    layoutRows();
}

ArrangementView::~ArrangementView() = default;

void ArrangementView::setProject (const model::Project* project,
                                  double sampleRate,
                                  std::int64_t lengthSamples)
{
    project_ = project;
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    lengthSamples_ = std::max<std::int64_t> (0, lengthSamples);
    playhead_ = std::clamp<std::int64_t> (playhead_, 0, canvasLength());

    if (project_ == nullptr || project_->findClip (selectedClip_) == nullptr)
    {
        selectedClip_ = 0;

        if (onSelectionChanged)
            onSelectionChanged();
    }

    // A rebuild means the model changed underneath us: never keep a preview
    // that was calculated against the previous placement.
    drag_ = {};
    scrubbing_ = false;
    activeClips_.assign (project_ != nullptr ? project_->tracks().size() : 0, 0);

    // Keep the user's zoom across edits; only re-clamp to the new canvas.
    setView (viewStart_, samplesPerPixel_);
    rebuildRows();
    layoutRows();
    repaint();
}

void ArrangementView::setPlayhead (std::int64_t sample)
{
    const auto next = std::clamp<std::int64_t> (sample, 0, canvasLength());

    if (next == playhead_)
        return;

    const int previousX = xForSample (playhead_);
    const auto previousView = viewStart_;
    playhead_ = next;

    // Page like a tape: when the playhead leaves the window, the next window
    // starts just before it. Never while the user is dragging something.
    if (following_ && drag_.clip == 0 && ! scrubbing_ && samplesPerPixel_ > 0.0)
    {
        const auto visible = (std::int64_t) visibleSamples();
        const auto viewEnd = viewStart_ + visible;

        if (playhead_ < viewStart_ || playhead_ >= viewEnd - visible / 20)
            setView (playhead_ - visible / 20, samplesPerPixel_);
    }

    if (viewStart_ != previousView)
        return;   // the page repainted everything

    // This runs 30 times a second while playing, and a whole paint of a busy
    // arrangement costs most of that time. Only two columns change, and zoomed
    // out the playhead often stays in its column for several ticks.
    const int x = xForSample (playhead_);

    if (x != previousX)
    {
        repaintPlayheadAt (previousX);
        repaintPlayheadAt (x);
    }
}

void ArrangementView::repaintPlayheadAt (int x)
{
    const auto grid = gridArea();

    if (x < grid.getX() - 6 || x > grid.getRight() + 6)
        return;

    // What the playhead block at the end of the lanes in paint() draws: the
    // line down to the master row and the triangle on the ruler.
    repaint (x - 1, grid.getY(), 4, masterArea().getBottom() - grid.getY());
    repaint (x - 6, markerRowTop - 9, 13, 10);
}

juce::Rectangle<int> ArrangementView::trackMeterBounds (int track) const
{
    const auto inner = headerBounds (track).withTrimmedRight (6).reduced (0, 3);

    if (inner.getHeight() < 12)
        return {};

    return inner.withTrimmedLeft (inner.getWidth() - meterWidth);
}

juce::Rectangle<int> ArrangementView::masterMeterBounds() const
{
    const auto header = masterHeaderBounds();

    return { header.getRight() - meterWidth, header.getY() + 3, meterWidth,
             std::max (8, header.getHeight() - 6) };
}

void ArrangementView::repaintTrackMeters (const std::vector<int>& tracks)
{
    // One rectangle down the meter column: paint() skips the rest of each header,
    // so this paints the same as one rectangle per meter with one repaint call.
    juce::Rectangle<int> column;

    for (const auto track : tracks)
        column = column.getUnion (trackMeterBounds (track));

    // A row scrolled under the ruler or the master row has nothing to show.
    repaint (column.getIntersection (gridArea().withX (0).withWidth (labelWidth)));
}

void ArrangementView::repaintMasterMeter()
{
    repaint (masterMeterBounds());
}

void ArrangementView::setLoopRegion (bool enabled, std::int64_t start,
                                     std::int64_t end)
{
    // The loop may reach past the last clip; it keeps its span while off.
    const auto clampedStart = std::max<std::int64_t> (0, start);
    const auto clampedEnd = std::max (clampedStart, end);
    const bool valid = enabled && clampedEnd > clampedStart;

    if (loopEnabled_ == valid && loopStart_ == clampedStart
        && loopEnd_ == clampedEnd)
        return;

    loopEnabled_ = valid;
    loopStart_ = clampedStart;
    loopEnd_ = clampedEnd;
    repaint();
}

void ArrangementView::setActiveClip (int track, model::ClipId clip)
{
    if (track < 0 || track >= (int) activeClips_.size()
        || activeClips_[(std::size_t) track] == clip)
        return;

    activeClips_[(std::size_t) track] = clip;

    // The highlight is only on that track's clips, which stay in its lane.
    if (const auto lane = laneRect (track); ! lane.isEmpty())
        repaint (lane.expanded (0, 2));
}

void ArrangementView::refreshThemeColours()
{
    for (auto* bar : { &scrollBar_, &rowScrollBar_ })
    {
        bar->setColour (juce::ScrollBar::thumbColourId, theme::textMuted.withAlpha (0.35f));
        bar->setColour (juce::ScrollBar::trackColourId, theme::controlFill.withAlpha (0.4f));
    }

    repaint();
}

void ArrangementView::setSelectedTrack (int track)
{
    // A selection made elsewhere (the mixer, a new track) replaces a header
    // multi-selection that does not contain it.
    const bool valid = project_ != nullptr && track >= 0 && track < (int) project_->tracks().size();
    const auto id = valid ? project_->tracks()[(std::size_t) track].id : model::TrackId {};

    if (! valid)
        selection_.clear();
    else if (std::find (selection_.begin(), selection_.end(), id) == selection_.end())
    {
        selection_ = { id };
        selectionAnchor_ = id;
    }

    if (selectedTrack_ != track)
    {
        selectedTrack_ = track;
        revealTrack (track);
    }

    repaint();
}

void ArrangementView::setMasterSelected (bool selected)
{
    if (masterSelected_ == selected)
        return;

    masterSelected_ = selected;
    repaint (masterArea());
}

std::vector<int> ArrangementView::selectedTracks() const
{
    std::vector<int> out;

    if (project_ == nullptr)
        return out;

    for (int i = 0; i < (int) project_->tracks().size(); ++i)
        if (trackIsSelected (i))
            out.push_back (i);

    // Top row first; a track folded away sorts after every visible one.
    const auto key = [this] (int track)
    {
        const int row = track < (int) rowOfTrack_.size() ? rowOfTrack_[(std::size_t) track] : -1;
        return row >= 0 ? row : 100000 + track;
    };

    std::stable_sort (out.begin(), out.end(), [&] (int a, int b) { return key (a) < key (b); });
    return out;
}

bool ArrangementView::trackIsSelected (int track) const
{
    if (project_ == nullptr || track < 0 || track >= (int) project_->tracks().size())
        return false;

    return track == selectedTrack_
        || std::find (selection_.begin(), selection_.end(),
                      project_->tracks()[(std::size_t) track].id) != selection_.end();
}

juce::Rectangle<int> ArrangementView::headerBounds (int track) const
{
    // Flush with its lane, Live-style: the header and the lane are one row.
    const int top = rowTop (track);

    if (top == hiddenRow)
        return {};

    return { 0, top, labelWidth - 2, std::max (1, rowHeight() - laneGap) };
}

ArrangementView::HeaderRouting ArrangementView::headerRouting (int track) const
{
    HeaderRouting out;

    const auto header = headerBounds (track);

    if (header.isEmpty() || project_ == nullptr)
        return out;

    const auto& tracks = project_->tracks();

    if (track < 0 || track >= (int) tracks.size())
        return out;

    const auto& headerTrack = tracks[(std::size_t) track];
    const int row = rowOfTrack_[(std::size_t) track];
    const int depth = row >= 0 ? rows_[(std::size_t) row].depth : 0;

    // A group's tracks indent under it (ADR 0067); the colour strip at the
    // left edge stays put so the column still reads as one list.
    auto inner = header.withTrimmedLeft (headerIndent + std::min (depth, maxIndentDepth) * indentStep)
                       .withTrimmedRight (6)
                       .reduced (0, 3);
    const int height = inner.getHeight();

    if (height < 12)
        return out;

    // The stereo meter runs the full header height at the far right, like
    // Live's channel meters; the name and chips share the rest.
    out.meter = trackMeterBounds (track);
    inner.removeFromRight (meterWidth + meterGap);

    // Title row, like Live: [fold] name bar, then activator, solo, arm.
    auto titleRow = inner.removeFromTop (std::min (18, height));

    if (headerTrack.kind == model::TrackKind::group)
        out.fold = titleRow.removeFromLeft (14);

    if (titleRow.getHeight() >= 13 && titleRow.getWidth() >= 100)
    {
        auto chips = titleRow.removeFromRight (activatorWidth + 2 * (chipGap + chipWidth));
        out.activator = chips.removeFromLeft (activatorWidth);
        chips.removeFromLeft (chipGap);
        out.solo = chips.removeFromLeft (chipWidth);
        chips.removeFromLeft (chipGap);

        // Only a track that records can be armed; groups and returns keep
        // the slot empty so the columns line up.
        if (headerTrack.kind == model::TrackKind::normal)
            out.arm = chips.removeFromLeft (chipWidth);

        titleRow.removeFromRight (5);
    }

    out.title = titleRow;
    inner.removeFromTop (3);

    if (inner.getHeight() < 12)
        return out;

    // A return is a summing point: it always exits to master and cannot send
    // anywhere (the model rejects both), so its header shows neither control
    // rather than a cell that would silently do nothing.
    const bool isReturn = headerTrack.kind == model::TrackKind::returnTrack;

    // The level is on every row, like Live's track volume. A short lane puts it
    // beside OUT on one line.
    if (inner.getHeight() < 24)
    {
        auto line = inner.removeFromTop (12);

        if (! isReturn)
        {
            out.output = line.removeFromLeft (std::min (54, line.getWidth() / 3));
            line.removeFromLeft (4);
        }

        out.fader = line;
        return out;
    }

    out.fader = inner.removeFromTop (12);
    inner.removeFromTop (2);

    std::vector<model::TrackId> returns;

    if (! isReturn)
        for (const auto& other : tracks)
            if (other.kind == model::TrackKind::returnTrack)
                returns.push_back (other.id);

    const int belowTitle = inner.getHeight();

    // A lane tall enough for OUT and a send row under it gets the roomy
    // layout: OUT on its own line, two send cells per row (at most four
    // returns, so two rows are enough). When only one line is left, OUT and
    // the sends share it rather than losing the sends altogether - routing is
    // the reason the header exists, and the arrangement must stay usable at
    // the smallest window.
    const bool roomForBoth = belowTitle >= 24 || returns.empty();

    auto addSendCells = [&] (juce::Rectangle<int> line, int maxCells)
    {
        const int cells = std::min (maxCells, (int) returns.size());

        if (cells <= 0)
            return;

        const int cellWidth = (line.getWidth() - 4 * (cells - 1)) / cells;

        for (int index = 0; index < cells; ++index)
        {
            out.targets[(std::size_t) out.sendCount] = returns[(std::size_t) index];
            out.sends[(std::size_t) out.sendCount] = line.removeFromLeft (cellWidth);
            ++out.sendCount;
            line.removeFromLeft (4);
        }
    };

    if (! roomForBoth)
    {
        auto line = inner.removeFromTop (12);

        if (! isReturn)
        {
            out.output = line.removeFromLeft (std::min (54, line.getWidth() / 3));
            line.removeFromLeft (4);
        }

        addSendCells (line, 2);
        return out;
    }

    const int rowsWanted = ((int) returns.size() + 1) / 2;
    const int rowsFit = std::max (0, (belowTitle - 12) / 12);
    const int rows = std::min ({ rowsWanted, 2, rowsFit });

    // Routing wins over the instrument line when both cannot fit: the header
    // exists to route the track, and the instrument is in the track menu.
    const bool showInstrument = belowTitle - 12 - rows * 12 >= 11;

    if (showInstrument)
        out.instrument = inner.removeFromTop (11);

    // A routing field, not a full-width empty bar: the selector is as wide as
    // the name it shows, the rest of the line stays quiet.
    if (! isReturn)
        out.output = inner.removeFromTop (14).removeFromLeft (juce::jmin (116, inner.getWidth()));

    for (int sendRow = 0; sendRow < rows; ++sendRow)
        addSendCells (inner.removeFromTop (11), 2);

    return out;
}

void ArrangementView::beginTrackRename (int track)
{
    if (project_ == nullptr || track < 0 || track >= (int) project_->tracks().size())
        return;

    finishRename (false);

    const auto title = headerRouting (track).title;

    if (title.isEmpty())
        return;

    renameTrack_ = track;
    renameMarker_ = 0;
    renameEditor_ = std::make_unique<juce::TextEditor>();
    auto& editor = *renameEditor_;
    editor.setFont (theme::font (13.0f, true));
    editor.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
    editor.setColour (juce::TextEditor::textColourId, theme::text);
    editor.setColour (juce::TextEditor::outlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::highlightColourId, theme::accent.withAlpha (0.35f));
    editor.setInputRestrictions ((int) model::maxTrackNameBytes);
    editor.setText (juce::String::fromUTF8 (project_->tracks()[(std::size_t) track].name.c_str()),
                    juce::dontSendNotification);
    editor.onReturnKey = [this] { finishRename (true); };
    editor.onEscapeKey = [this] { finishRename (false); };
    editor.onFocusLost = [this] { finishRename (true); };
    addAndMakeVisible (editor);
    editor.setBounds (title.expanded (0, 2));
    editor.selectAll();
    editor.grabKeyboardFocus();
}

void ArrangementView::finishRename (bool commit)
{
    if (renameEditor_ == nullptr)
        return;

    // Take the editor out first: a callback below may rebuild this view.
    auto editor = std::move (renameEditor_);
    const auto track = renameTrack_;
    const auto marker = renameMarker_;
    renameTrack_ = -1;
    renameMarker_ = 0;
    const auto text = editor->getText().trim();
    removeChildComponent (editor.get());

    // Deleting the editor inside its own focus/key callback is unsafe; let
    // the message loop do it after the callback returns.
    juce::MessageManager::callAsync ([doomed = std::shared_ptr<juce::TextEditor> (editor.release())] {});

    if (! commit || text.isEmpty())
        return;

    if (marker != 0)
    {
        if (onMarkerRenamed)
            onMarkerRenamed (marker, text);
    }
    else if (onTrackRenamed)
    {
        onTrackRenamed (track, text);
    }
}

void ArrangementView::beginMarkerRename (model::MarkerId id)
{
    if (project_ == nullptr)
        return;

    const model::Marker* found = nullptr;

    for (const auto& marker : project_->markers())
        if (marker.id == id)
            found = &marker;

    if (found == nullptr)
        return;

    finishRename (false);

    const int x = std::clamp (xForSample (found->sample), gridArea().getX(), gridArea().getRight() - 140);
    renameTrack_ = -1;
    renameMarker_ = id;
    renameEditor_ = std::make_unique<juce::TextEditor>();
    auto& editor = *renameEditor_;
    editor.setFont (theme::font (11.0f, true));
    editor.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
    editor.setColour (juce::TextEditor::textColourId, theme::text);
    editor.setColour (juce::TextEditor::outlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::highlightColourId, theme::accent.withAlpha (0.35f));
    editor.setInputRestrictions (120);
    editor.setText (juce::String::fromUTF8 (found->name.c_str()), juce::dontSendNotification);
    editor.onReturnKey = [this] { finishRename (true); };
    editor.onEscapeKey = [this] { finishRename (false); };
    editor.onFocusLost = [this] { finishRename (true); };
    addAndMakeVisible (editor);
    editor.setBounds (x + 4, markerRowTop - 2, 140, loopRowTop - markerRowTop + 4);
    editor.selectAll();
    editor.grabKeyboardFocus();
}

std::int64_t ArrangementView::rulerSampleAt (int x) const
{
    const auto grid = gridArea();

    if (! (samplesPerPixel_ > 0.0) || grid.getWidth() <= 0)
        return 0;

    const auto raw = viewStart_ + (std::int64_t) std::llround (
        (double) (std::clamp (x, grid.getX(), grid.getRight()) - grid.getX()) * samplesPerPixel_);
    return std::max<std::int64_t> (0, snapToBeat (raw));
}

bool ArrangementView::rulerMouseDown (const juce::MouseEvent& event)
{
    ruler_ = {};
    ruler_.startX = event.x;
    ruler_.anchor = rulerSampleAt (event.x);

    // ---------------------------------------------------------- marker row
    if (event.y >= markerRowTop && event.y < loopRowTop)
    {
        const auto marker = markerAt (event.getPosition());

        if (event.mods.isPopupMenu())
        {
            showMarkerMenu (marker.value_or (0), ruler_.anchor);
            return true;
        }

        if (marker.has_value())
        {
            for (const auto& m : project_->markers())
                if (m.id == *marker)
                    ruler_.markerSample = m.sample;

            ruler_.mode = RulerDrag::marker;
            ruler_.marker = *marker;
        }

        return true;   // empty marker row: nothing on a single click
    }

    // ------------------------------------------------------------ loop row
    if (event.y >= loopRowTop)
    {
        const auto loop = currentLoop();

        if (event.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem (1, loop.enabled ? TRANS ("Loop off") : TRANS ("Loop on"), loop.end > loop.start);
            menu.addItem (2, TRANS ("Clear loop"), loop.end > loop.start);
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, loop] (int result)
            {
                if (result == 1 && onLoopEdited)
                    onLoopEdited ({ ! loop.enabled, loop.start, loop.end }, true);
                else if (result == 2 && onLoopEdited)
                    onLoopEdited ({}, true);
            });
            return true;
        }

        ruler_.origin = loop;
        const bool hasLoop = loop.end > loop.start;
        const int x1 = xForSample (loop.start), x2 = xForSample (loop.end);
        constexpr int edge = 6;

        if (hasLoop && std::abs (event.x - x1) <= edge)
            ruler_.mode = RulerDrag::loopStart;
        else if (hasLoop && std::abs (event.x - x2) <= edge)
            ruler_.mode = RulerDrag::loopEnd;
        else if (hasLoop && event.x > x1 && event.x < x2)
            ruler_.mode = RulerDrag::loopMove;
        else
            ruler_.mode = RulerDrag::loopNew;

        return true;
    }

    return false;   // bar-number row: seek
}

void ArrangementView::rulerMouseDrag (const juce::MouseEvent& event)
{
    if (std::abs (event.x - ruler_.startX) < 3 && ! ruler_.moved)
        return;   // a click, not a drag (yet)

    ruler_.moved = true;
    const auto at = rulerSampleAt (event.x);
    const auto step = std::max<std::int64_t> (1, minimumClipLength());   // one grid step
    auto loop = ruler_.origin;

    switch (ruler_.mode)
    {
        case RulerDrag::marker:
            ruler_.markerSample = at;
            repaint();
            return;

        case RulerDrag::loopNew:
            loop = { true, std::min (ruler_.anchor, at), std::max (ruler_.anchor, at) };
            if (loop.end - loop.start < step)
                loop.end = loop.start + step;
            break;

        case RulerDrag::loopMove:
        {
            const auto delta = at - ruler_.anchor;
            const auto length = loop.end - loop.start;
            loop.start = std::max<std::int64_t> (0, loop.start + delta);
            loop.end = loop.start + length;
            break;
        }

        case RulerDrag::loopStart:
            loop.start = std::clamp<std::int64_t> (at, 0, loop.end - step);
            break;

        case RulerDrag::loopEnd:
            loop.end = std::max (at, loop.start + step);
            break;

        case RulerDrag::none:
            return;
    }

    // Preview locally; the owner may follow it live.
    loopEnabled_ = loop.enabled || ruler_.mode == RulerDrag::loopNew;
    loopStart_ = loop.start;
    loopEnd_ = loop.end;
    repaint();

    if (onLoopEdited)
        onLoopEdited (currentLoop(), false);
}

void ArrangementView::rulerMouseUp()
{
    const auto gesture = ruler_;
    ruler_ = {};
    repaint();

    if (gesture.mode == RulerDrag::marker)
    {
        if (gesture.moved && onMarkerMoved)
            onMarkerMoved (gesture.marker, gesture.markerSample);
        else if (! gesture.moved && onMarkerClicked)
            onMarkerClicked (gesture.marker);   // click = jump there

        return;
    }

    if (! gesture.moved)
    {
        // A click on the brace switches the loop on/off (Live's loop switch).
        if (gesture.mode == RulerDrag::loopMove && onLoopEdited)
            onLoopEdited ({ ! gesture.origin.enabled, gesture.origin.start, gesture.origin.end }, true);

        return;
    }

    if (onLoopEdited)
        onLoopEdited (currentLoop(), true);
}

void ArrangementView::showMarkerMenu (model::MarkerId id, std::int64_t at)
{
    juce::PopupMenu menu;

    if (id != 0)
    {
        menu.addItem (1, TRANS ("Rename marker  (double-click)"));
        menu.addItem (2, TRANS ("Delete marker"));
    }
    else
    {
        menu.addItem (3, TRANS ("Add marker here  (double-click)"));
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, id, at] (int result)
    {
        if (result == 1)
            beginMarkerRename (id);
        else if (result == 2 && onMarkerDeleted)
            onMarkerDeleted (id);
        else if (result == 3 && onMarkerAdded)
            onMarkerAdded (at);
    });
}

void ArrangementView::setArmedTracks (const std::vector<model::TrackId>& ids)
{
    if (armedTracks_ == ids)
        return;

    armedTracks_ = ids;
    repaint();
}

void ArrangementView::selectClip (model::ClipId clip)
{
    // One selection at a time: picking a clip gives up the time range, so the
    // detail strip and the highlighted lanes always describe the same thing.
    // The drop is reported after the clip is in place, so the owner sees a
    // clip that replaced the range rather than an empty range nobody picked.
    const bool hadRange = resetTimeSelection();

    if (selectedClip_ != clip)
    {
        selectedClip_ = clip;
        repaint();

        if (onSelectionChanged)
            onSelectionChanged();
    }

    if (hadRange && onTimeSelectionChanged)
        onTimeSelectionChanged();
}

bool ArrangementView::resetTimeSelection() noexcept
{
    const bool had = timeSelectionStart_ != timeSelectionEnd_;

    timeSelectionStart_ = 0;
    timeSelectionEnd_ = 0;
    selectingTime_ = false;

    return had;
}

bool ArrangementView::onClipTitleBar (const ClipHit& hit, juce::Point<int> point) const
{
    if (project_ == nullptr)
        return false;

    const auto* clip = project_->findClip (hit.clip);

    if (clip == nullptr)
        return false;

    const auto box = clipBounds (clip->placement, hit.track);

    // The same band the paint pass draws: a fixed 14 px title, never more than
    // 42% of a short clip.
    const auto headerHeight = std::min (14.0, (double) box.getHeight() * 0.42);

    return (double) (point.y - box.getY()) < headerHeight;
}

std::vector<model::TrackId> ArrangementView::timeSelectionTracks() const
{
    std::vector<model::TrackId> ids;

    if (project_ == nullptr || selectionTrackAnchor_ < 0)
        return ids;

    const auto& tracks = project_->tracks();
    const int first = std::min (selectionTrackAnchor_, selectionTrackCurrent_);
    const int last = std::max (selectionTrackAnchor_, selectionTrackCurrent_);

    for (int i = first; i <= last && i < (int) tracks.size(); ++i)
        ids.push_back (tracks[(std::size_t) i].id);

    return ids;
}

void ArrangementView::beginTimeSelection (int x, int y)
{
    // A new gesture replaces the range and drops the clip selection: the body
    // of a lane (including a clip's body) belongs to the timeline, not to the
    // clip (Ableton's click behaviour, 28 Oct).
    const auto sample = sampleAtX (x);

    selectingTime_ = true;
    pressX_ = x;
    timeSelectionStart_ = sample;
    timeSelectionEnd_ = sample;
    selectionTrackAnchor_ = trackAtY (y);
    selectionTrackCurrent_ = selectionTrackAnchor_;

    if (selectedClip_ != 0)
    {
        selectedClip_ = 0;

        if (onSelectionChanged)
            onSelectionChanged();
    }

    repaint();
}

void ArrangementView::updateTimeSelection (int x, int y)
{
    const auto sample = sampleAtX (x);
    const int track = trackAtY (y);
    const bool newTrack = track >= 0 && track != selectionTrackCurrent_;

    if (sample == timeSelectionEnd_ && ! newTrack)
        return;

    const int previousX = xForSample (timeSelectionEnd_);
    timeSelectionEnd_ = sample;

    if (newTrack)
    {
        selectionTrackCurrent_ = track;
        repaint();
        return;
    }

    // Only the moving edge: the columns between where it was and where it is,
    // with room for its grab tabs.
    const auto grid = gridArea();
    const int edgeX = xForSample (sample);
    const int left = std::min (edgeX, previousX) - 3;
    repaint (left, grid.getY(), std::max (edgeX, previousX) + 4 - left, grid.getHeight());
}

ArrangementView::RangeDrag ArrangementView::rangeKindAt (juce::Point<int> point) const
{
    if (! hasTimeSelection() || ! gridArea().contains (point))
        return RangeDrag::none;

    // A clip's title band is the clip's handle; the range must not steal it.
    if (const auto hit = clipAt (point); hit.has_value() && hit->mode == DragMode::move
        && onClipTitleBar (*hit, point))
        return RangeDrag::none;

    const int startX = xForSample (timeSelectionStart());
    const int endX = xForSample (timeSelectionEnd());

    // Lanes outside the selection start a selection of their own.
    const int pointTrack = trackAtY (point.y);

    if (pointTrack < std::min (selectionTrackAnchor_, selectionTrackCurrent_)
        || pointTrack > std::max (selectionTrackAnchor_, selectionTrackCurrent_))
        return RangeDrag::none;

    if (std::abs (point.x - startX) <= rangeHandlePixels)
        return RangeDrag::start;

    if (std::abs (point.x - endX) <= rangeHandlePixels)
        return RangeDrag::end;

    if (point.x > startX && point.x < endX)
        return RangeDrag::body;

    return RangeDrag::none;
}

bool ArrangementView::beginRangeGesture (const juce::MouseEvent& event)
{
    const auto kind = rangeKindAt (event.getPosition());

    if (kind == RangeDrag::none)
        return false;

    rangeDrag_ = kind;
    rangeDragOrigin_ = { timeSelectionStart(), timeSelectionEnd() };
    rangeDragGrab_ = sampleAtX (event.x);
    rangeDragMoved_ = false;

    setMouseCursor (kind == RangeDrag::body ? juce::MouseCursor::DraggingHandCursor
                                            : juce::MouseCursor::LeftRightResizeCursor);
    return true;
}

void ArrangementView::updateRangeGesture (int x)
{
    const auto at = sampleAtX (x);
    const auto moved = rangeDrag_ == RangeDrag::body
                           ? movedRange (rangeDragOrigin_, rangeDragGrab_, at)
                           : resizedRange (rangeDragOrigin_, rangeDrag_ == RangeDrag::start, at);

    if (moved.start == timeSelectionStart_ && moved.end == timeSelectionEnd_)
        return;

    rangeDragMoved_ = true;
    timeSelectionStart_ = moved.start;
    timeSelectionEnd_ = moved.end;
    repaint();
}

void ArrangementView::finishRangeGesture()
{
    const auto kind = rangeDrag_;
    const bool moved = rangeDragMoved_;

    rangeDrag_ = RangeDrag::none;
    rangeDragMoved_ = false;
    setMouseCursor (juce::MouseCursor::NormalCursor);

    if (kind == RangeDrag::none)
        return;

    if (! moved)
    {
        // A press without a drag is still a click on the timeline: it selects
        // nothing, exactly like a click in an empty lane.
        (void) resetTimeSelection();
        repaint();

        if (onTimeSelectionChanged)
            onTimeSelectionChanged();

        return;
    }

    if (onTimeSelectionChanged)
        onTimeSelectionChanged();
}

juce::Rectangle<int> ArrangementView::tracksArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (rulerHeight);
    area.removeFromBottom (scrollBarHeight + 2);
    area.removeFromRight (scrollBarHeight + 2);   // the row scroll bar (ADR 0067)
    return area;
}

juce::Rectangle<int> ArrangementView::gridArea() const
{
    auto area = tracksArea();
    area.removeFromLeft (labelWidth);
    area.removeFromBottom (masterRowHeight());
    return area;
}

juce::Rectangle<int> ArrangementView::masterArea() const
{
    auto area = tracksArea();
    return area.removeFromBottom (masterRowHeight());
}

int ArrangementView::masterRowHeight() const
{
    // The master takes one track's share of the rows region, so the lanes
    // refit to the same height and the master reads as the last row, not as a
    // toolbar. A dragged lane height applies to it too.
    const int fitted = laneHeightFor (tracksArea().getHeight(), (int) rows_.size() + 1);
    return juce::jlimit (masterMinHeight, 200, fitted);
}

juce::Rectangle<int> ArrangementView::masterHeaderBounds() const
{
    return masterArea().withWidth (labelWidth - 2);
}

juce::Rectangle<int> ArrangementView::masterLaneBounds() const
{
    return masterArea().withTrimmedLeft (labelWidth);
}

juce::Rectangle<int> ArrangementView::masterFaderBounds() const
{
    const auto header = masterHeaderBounds();
    const int meterLeft = header.getRight() - meterWidth;
    const int right = meterLeft - meterGap - 8 - 48;   // leave room for "0.0 dB"
    const int left = header.getX() + 12;
    const int y = header.getY() + 25 + std::max (0, (header.getHeight() - 44) / 2);
    return { left, y, std::max (48, right - left), 6 };
}

double ArrangementView::masterDbForX (int x) const
{
    const auto fader = masterFaderBounds();
    const double t = std::clamp ((double) (x - fader.getX()) / (double) std::max (1, fader.getWidth()),
                                 0.0, 1.0);
    return -60.0 + t * 66.0;   // -60 .. +6 dB, the mixer's master range
}

std::int64_t ArrangementView::canvasLength() const
{
    const double bar = samplesPerBar();
    const double unit = bar > 0.0 ? bar : sampleRate_ * 2.0;
    // The playhead counts: it runs on past the last clip until Stop, and a take
    // being recorded out there has to stay in view.
    const auto withRoom = (double) std::max ({ lengthSamples_, loopEnd_, playhead_ }) + spareBars * unit;
    return (std::int64_t) std::llround (std::max (withRoom, minCanvasBars * unit));
}

double ArrangementView::visibleSamples() const
{
    return samplesPerPixel_ * (double) std::max (1, gridArea().getWidth());
}

void ArrangementView::ensureZoom()
{
    if (samplesPerPixel_ > 0.0 || gridArea().getWidth() <= 0)
        return;

    // First layout: show the whole arrangement plus a little room after it.
    const double bar = samplesPerBar();
    const double unit = bar > 0.0 ? bar : sampleRate_ * 2.0;
    const double span = std::max ((double) lengthSamples_ + 2.0 * unit, fitMinBars * unit);
    setView (0, span / (double) gridArea().getWidth());
}

void ArrangementView::setView (std::int64_t start, double samplesPerPixel)
{
    const int width = std::max (1, gridArea().getWidth());
    const auto canvas = (double) canvasLength();

    if (samplesPerPixel > 0.0)
        samplesPerPixel_ = std::clamp (samplesPerPixel, minSamplesPerPixel,
                                       std::max (minSamplesPerPixel, canvas / width));

    const auto maxStart = std::max<std::int64_t> (
        0, (std::int64_t) std::llround (canvas - samplesPerPixel_ * width));
    viewStart_ = std::clamp<std::int64_t> (start, 0, maxStart);
    updateScrollBar();
    repaint();
}

void ArrangementView::updateScrollBar()
{
    if (samplesPerPixel_ <= 0.0)
        return;

    scrollBar_.setRangeLimits (0.0, (double) canvasLength(), juce::dontSendNotification);
    scrollBar_.setCurrentRange ((double) viewStart_, visibleSamples(),
                                juce::dontSendNotification);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &rowScrollBar_)
        setScrollY ((int) std::lround (newRangeStart));
    else
        setView ((std::int64_t) std::llround (newRangeStart), samplesPerPixel_);
}

int ArrangementView::laneHeightFor (int gridHeight, int rowCount) const
{
    // A height the user dragged in (vertical zoom) overrides the fit. Rows
    // that do not fit scroll (ADR 0067), so neither has to squeeze every
    // track into the window any more.
    if (laneHeightOverride_ > 0)
        return juce::jlimit (24, 200, laneHeightOverride_);

    return juce::jlimit (44, 86, gridHeight / std::max (1, rowCount));
}

void ArrangementView::setLaneHeight (int pixels)
{
    const int clamped = pixels <= 0 ? 0 : juce::jlimit (24, 200, pixels);

    if (clamped == laneHeightOverride_)
        return;

    laneHeightOverride_ = clamped;

    // Settings restore this before a project exists; laying out then would
    // zoom a timeline that has no content yet.
    if (project_ != nullptr)
        resized();   // the header chips and the scroll bar follow the lanes

    repaint();
}

int ArrangementView::laneSeamAtY (juce::Point<int> point) const
{
    const auto grid = gridArea();

    // Header column only: inside a lane a drag belongs to a clip.
    if (project_ == nullptr || point.x < 0 || point.x >= grid.getX()
        || point.y < grid.getY() || point.y >= grid.getBottom())
        return -1;

    const int height = rowHeight();

    // Two pixels either side of a row boundary, the last row's bottom
    // included: the header's own keys start three pixels in.
    for (int row = 1; row <= (int) rows_.size(); ++row)
        if (std::abs (point.y - (grid.getY() + row * height - scrollY_)) <= 2)
            return rows_[(std::size_t) row - 1].track;

    return -1;
}

void ArrangementView::resized()
{
    const auto grid = gridArea();
    scrollBar_.setBounds (grid.getX(), masterArea().getBottom() + 2, grid.getWidth(), scrollBarHeight);

    if (samplesPerPixel_ <= 0.0)
        ensureZoom();
    else
        setView (viewStart_, samplesPerPixel_);

    layoutRows();
}

void ArrangementView::rebuildRows()
{
    rows_.clear();
    rowOfTrack_.clear();
    numberOfTrack_.clear();

    if (project_ == nullptr)
        return;

    // Folds of groups that no longer exist are forgotten.
    for (auto it = folded_.begin(); it != folded_.end();)
        it = project_->findTrack (*it) == nullptr ? folded_.erase (it) : std::next (it);

    rows_ = trackRows (*project_, folded_);
    rowOfTrack_.assign (project_->tracks().size(), -1);
    numberOfTrack_.assign (project_->tracks().size(), 0);

    for (int row = 0; row < (int) rows_.size(); ++row)
        rowOfTrack_[(std::size_t) rows_[(std::size_t) row].track] = row;

    // The activator shows the track's place in the whole list, folded or
    // not, the way Live numbers tracks.
    const auto all = trackRows (*project_, {});

    for (int row = 0; row < (int) all.size(); ++row)
        numberOfTrack_[(std::size_t) all[(std::size_t) row].track] = row + 1;
}

void ArrangementView::layoutRows()
{
    const auto grid = gridArea();
    rowScrollBar_.setBounds (grid.getRight() + 2, grid.getY(), scrollBarHeight, grid.getHeight());
    setScrollY (scrollY_);   // re-clamp: the rows or their height changed
}

int ArrangementView::rowHeight() const
{
    return laneHeightFor (gridArea().getHeight(), (int) rows_.size());
}

int ArrangementView::rowTop (int track) const
{
    if (track < 0 || track >= (int) rowOfTrack_.size() || rowOfTrack_[(std::size_t) track] < 0)
        return hiddenRow;

    return gridArea().getY() + rowOfTrack_[(std::size_t) track] * rowHeight() - scrollY_;
}

int ArrangementView::rowsBottom() const
{
    return gridArea().getY() + (int) rows_.size() * rowHeight() - scrollY_;
}

int ArrangementView::maxScrollY() const
{
    // The rows plus one free lane under them: that strip adds tracks, so it
    // stays reachable however many rows there are.
    const int height = rowHeight();
    const int content = (int) rows_.size() * height + std::max (height, 64);
    return std::max (0, content - gridArea().getHeight());
}

void ArrangementView::setScrollY (int pixels)
{
    const auto grid = gridArea();
    const int limit = maxScrollY();
    const int next = std::clamp (pixels, 0, limit);

    rowScrollBar_.setRangeLimits (0.0, (double) (grid.getHeight() + limit), juce::dontSendNotification);
    rowScrollBar_.setCurrentRange ((double) next, (double) grid.getHeight(), juce::dontSendNotification);

    if (next == scrollY_)
        return;

    scrollY_ = next;

    // An open name editor rides along with its header.
    if (renameEditor_ != nullptr && renameTrack_ >= 0)
        renameEditor_->setBounds (headerRouting (renameTrack_).title.expanded (0, 2));

    repaint();
}

void ArrangementView::revealTrack (int track)
{
    const int top = rowTop (track);

    if (top == hiddenRow)
        return;

    const auto grid = gridArea();
    const int bottom = top + rowHeight();

    if (top < grid.getY())
        setScrollY (scrollY_ - (grid.getY() - top));
    else if (bottom > grid.getBottom())
        setScrollY (scrollY_ + (bottom - grid.getBottom()));
}

void ArrangementView::toggleFold (int track)
{
    if (project_ == nullptr || track < 0 || track >= (int) project_->tracks().size())
        return;

    const auto id = project_->tracks()[(std::size_t) track].id;

    if (folded_.erase (id) == 0)
        folded_.insert (id);

    rebuildRows();
    layoutRows();
    repaint();
}

void ArrangementView::clickHeader (int track, const juce::ModifierKeys& mods)
{
    const auto& tracks = project_->tracks();
    const auto id = tracks[(std::size_t) track].id;
    int focus = track;

    const auto indexOf = [&] (model::TrackId wanted)
    {
        for (int i = 0; i < (int) tracks.size(); ++i)
            if (tracks[(std::size_t) i].id == wanted)
                return i;

        return -1;
    };

    if (mods.isCommandDown())
    {
        // CTRL+click adds or removes one track (ADR 0067).
        if (selection_.empty() && selectedTrack_ >= 0 && selectedTrack_ < (int) tracks.size())
            selection_.push_back (tracks[(std::size_t) selectedTrack_].id);

        const auto it = std::find (selection_.begin(), selection_.end(), id);

        if (it == selection_.end())
        {
            selection_.push_back (id);
        }
        else if (selection_.size() > 1)
        {
            // The focus moves to a track that is still selected.
            selection_.erase (it);
            focus = indexOf (selection_.back());

            if (focus >= 0 && focus != selectedTrack_)
                selectedTrack_ = -1;   // let setSelectedTrack move it
        }

        selectionAnchor_ = id;
    }
    else if (const int anchor = indexOf (selectionAnchor_);
             mods.isShiftDown() && anchor >= 0 && rowOfTrack_[(std::size_t) anchor] >= 0
             && rowOfTrack_[(std::size_t) track] >= 0)
    {
        // SHIFT+click: every visible row from the anchor to the click.
        const int from = std::min (rowOfTrack_[(std::size_t) anchor], rowOfTrack_[(std::size_t) track]);
        const int to = std::max (rowOfTrack_[(std::size_t) anchor], rowOfTrack_[(std::size_t) track]);
        selection_.clear();

        for (int row = from; row <= to; ++row)
            selection_.push_back (tracks[(std::size_t) rows_[(std::size_t) row].track].id);
    }
    else
    {
        selection_ = { id };
        selectionAnchor_ = id;
    }

    repaint();

    if (focus >= 0 && onTrackSelected)
        onTrackSelected (focus);
}

const juce::Image* ArrangementView::findWaveBand (const WaveBand& wanted) noexcept
{
    for (const auto& band : waveBands_)
    {
        if (band.clip == wanted.clip
            && band.area == wanted.area
            && band.project == wanted.project
            && band.leftPeaks == wanted.leftPeaks
            && band.leftPeakCount == wanted.leftPeakCount
            && band.rightPeaks == wanted.rightPeaks
            && band.rightPeakCount == wanted.rightPeakCount
            && band.peaksHash == wanted.peaksHash
            && band.samplesPerPixel == wanted.samplesPerPixel
            && band.viewStart == wanted.viewStart
            && band.gridX == wanted.gridX
            && band.samplesPerPeak == wanted.samplesPerPeak
            && band.ink == wanted.ink
            && band.body == wanted.body
            && band.placementStart == wanted.placementStart
            && band.placementLength == wanted.placementLength
            && band.placementOffset == wanted.placementOffset)
        {
            return &band.image;
        }
    }

    return nullptr;
}

void ArrangementView::storeWaveBand (WaveBand band)
{
    for (auto& existing : waveBands_)
    {
        if (existing.clip == band.clip)
        {
            existing = std::move (band);
            return;
        }
    }

    constexpr std::size_t maxBands = 64;

    if (waveBands_.size() >= maxBands)
        waveBands_.erase (waveBands_.begin());

    waveBands_.push_back (std::move (band));
}

void ArrangementView::paintGroupSummary (juce::Graphics& g, int group) const
{
    // A group lane shows what its tracks play, like Live: one thin band per
    // track inside the group, its clips in its colour. Nothing to grab here.
    const auto& tracks = project_->tracks();
    const auto groupId = tracks[(std::size_t) group].id;
    const auto damage = g.getClipBounds().expanded (2);
    std::vector<int> inside;

    for (int child = 0; child < (int) tracks.size(); ++child)
    {
        if (tracks[(std::size_t) child].kind != model::TrackKind::normal)
            continue;

        auto out = tracks[(std::size_t) child].output;

        for (int guard = 0; out != 0 && guard <= (int) tracks.size(); ++guard)
        {
            if (out == groupId)
            {
                inside.push_back (child);
                break;
            }

            const auto* parent = project_->findTrack (out);
            out = parent != nullptr ? parent->output : 0;
        }
    }

    for (int band = 0; band < (int) inside.size(); ++band)
    {
        const int child = inside[(std::size_t) band];

        for (const auto clipId : tracks[(std::size_t) child].clipOrder)
        {
            const auto* clip = project_->findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto box = clipBounds (clip->placement, group);

            if (! box.intersects (damage))
                continue;

            const int y1 = box.getY() + 3 + band * (box.getHeight() - 6) / (int) inside.size();
            const int y2 = box.getY() + 3 + (band + 1) * (box.getHeight() - 6) / (int) inside.size();
            g.setColour (theme::trackColour (child).withAlpha (0.8f));
            g.fillRect (box.getX(), y1, box.getWidth(), std::max (2, y2 - y1 - 1));
        }
    }
}

juce::String ArrangementView::getTooltip()
{
    const auto at = getMouseXYRelative();

    if (at.x >= gridArea().getX())
        return {};

    const int track = trackAtY (at.y);

    if (track < 0)
        return {};

    const auto routing = headerRouting (track);

    if (routing.activator.contains (at))
        return "Track activator: lit while the track plays, click to mute";

    if (routing.solo.contains (at))
        return "Solo";

    if (routing.arm.contains (at))
        return "Arm for recording  ·  right-click: input";

    if (routing.fold.contains (at))
        return "Fold or unfold the group";

    return {};
}

void ArrangementView::zoomAround (int x, bool in)
{
    const auto grid = gridArea();
    const double anchor = (double) viewStart_ + (double) (x - grid.getX()) * samplesPerPixel_;
    const double next = samplesPerPixel_ * (in ? 0.8 : 1.25);
    const double clamped = std::clamp (next, minSamplesPerPixel,
                                       std::max (minSamplesPerPixel,
                                                 (double) canvasLength() / std::max (1, grid.getWidth())));
    setView ((std::int64_t) std::llround (anchor - (double) (x - grid.getX()) * clamped), clamped);
}

void ArrangementView::zoomAtPlayhead (bool in)
{
    ensureZoom();

    if (samplesPerPixel_ <= 0.0)
        return;

    // The playhead stays put; off screen there is nothing to keep, so the middle.
    const auto grid = gridArea();
    const int x = xForSample (playhead_);
    zoomAround (x >= grid.getX() && x < grid.getRight() ? x : grid.getCentreX(), in);
}

void ArrangementView::selectNeighbourTrack (int direction)
{
    if (project_ == nullptr || rows_.empty())
        return;

    const int current = selectedTrack_ >= 0 && selectedTrack_ < (int) rowOfTrack_.size()
                            ? rowOfTrack_[(std::size_t) selectedTrack_] : -1;
    const int next = current < 0 ? 0 : std::clamp (current + direction, 0, (int) rows_.size() - 1);

    if (next != current)
        clickHeader (rows_[(std::size_t) next].track, {});
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& event,
                                      const juce::MouseWheelDetails& wheel)
{
    ensureZoom();

    if (samplesPerPixel_ <= 0.0)
        return;

    const auto grid = gridArea();

    if (event.mods.isCommandDown())
    {
        // Zoom around the sample under the mouse so it stays put.
        zoomAround (std::clamp (event.x, grid.getX(), grid.getRight()), wheel.deltaY > 0.0f);
        return;
    }

    // A plain vertical wheel (two fingers up / down) scrolls the rows (ADR
    // 0067). Two-finger left/right (horizontal wheel) or SHIFT+wheel scrolls
    // time, in proportion to the gesture so a trackpad glides, like Live.
    if (! event.mods.isShiftDown() && std::abs (wheel.deltaY) > std::abs (wheel.deltaX))
    {
        const int step = (int) std::lround (wheel.deltaY * 224.0f);
        setScrollY (scrollY_ - (step != 0 ? step : (wheel.deltaY > 0.0f ? 1 : -1)));
        return;
    }

    float delta = wheel.deltaX;

    if (event.mods.isShiftDown() && std::abs (wheel.deltaY) > std::abs (delta))
        delta = wheel.deltaY;

    if (std::abs (delta) < 1.0e-4f)
        return;

    const double shift = (double) delta * visibleSamples() * 0.5;
    setView (viewStart_ - (std::int64_t) std::llround (shift), samplesPerPixel_);
}

int ArrangementView::trackAtY (int y) const
{
    if (project_ == nullptr || rows_.empty())
        return -1;

    const auto grid = gridArea();

    if (y < grid.getY() || y >= grid.getBottom())
        return -1;

    const int row = (y - grid.getY() + scrollY_) / std::max (1, rowHeight());

    return row >= 0 && row < (int) rows_.size() ? rows_[(std::size_t) row].track : -1;
}

int ArrangementView::xForSample (std::int64_t sample) const
{
    const auto grid = gridArea();

    if (! (samplesPerPixel_ > 0.0))
        return grid.getX();

    // Not clamped: off-screen clips get off-screen coordinates and paint()
    // clips them to the grid.
    const double x = (double) (sample - viewStart_) / samplesPerPixel_;
    return grid.getX() + (int) std::llround (std::clamp (x, -1.0e6, 1.0e6));
}

double ArrangementView::samplesPerBeat() const
{
    if (project_ == nullptr)
        return 0.0;

    const double tempo = project_->tempo();

    if (! (tempo > 0.0))
        return 0.0;

    return sampleRate_ * 60.0 / tempo;
}

double ArrangementView::samplesPerBar() const
{
    if (project_ == nullptr)
        return 0.0;

    const auto meter = project_->timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0
                             / (double) meter.denominator;
    const double beat = samplesPerBeat();

    if (! (beat > 0.0) || ! (beatsPerBar > 0.0))
        return 0.0;

    return beat * beatsPerBar;
}

namespace
{
    // Arrangement snap steps in beats, fine to coarse (CTRL+1 / CTRL+2).
    constexpr double kGridSteps[] = { 0.0625, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
    constexpr const char* kGridNames[] = { "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1 BAR" };
}

juce::String ArrangementView::stepGrid (int direction)
{
    gridIndex_ = std::clamp (gridIndex_ + (direction > 0 ? 1 : -1), 0,
                             (int) std::size (kGridSteps) - 1);
    repaint();
    return gridName();
}

juce::String ArrangementView::gridName() const
{
    return kGridNames[gridIndex_];
}

std::int64_t ArrangementView::snapToBeat (std::int64_t sample) const
{
    const double beat = samplesPerBeat() * kGridSteps[gridIndex_];

    if (! (beat > 0.0))
        return std::max<std::int64_t> (0, sample);

    const double snapped = std::round ((double) sample / beat) * beat;
    return std::max<std::int64_t> (0, (std::int64_t) std::llround (snapped));
}

double ArrangementView::gridStepSamples() const
{
    return samplesPerBeat() * kGridSteps[gridIndex_];
}

std::int64_t ArrangementView::minimumClipLength() const
{
    const double beat = samplesPerBeat() * kGridSteps[gridIndex_];
    return beat > 0.0 ? std::max<std::int64_t> (1, (std::int64_t) std::llround (beat))
                      : 1;
}

std::int64_t ArrangementView::freeSampleAtX (int x) const
{
    const auto grid = gridArea();

    if (! (samplesPerPixel_ > 0.0) || grid.getWidth() <= 0)
        return 0;

    const auto clampedX = std::clamp (x, grid.getX(), grid.getRight());
    const auto sample = viewStart_ + (std::int64_t) std::llround (
        (double) (clampedX - grid.getX()) * samplesPerPixel_);
    return std::clamp<std::int64_t> (sample, 0, std::max<std::int64_t> (0, canvasLength()));
}

std::int64_t ArrangementView::sampleAtX (int x) const
{
    const auto grid = gridArea();

    if (! (samplesPerPixel_ > 0.0) || grid.getWidth() <= 0)
        return 0;

    const auto clampedX = std::clamp (x, grid.getX(), grid.getRight());
    auto sample = viewStart_ + (std::int64_t) std::llround (
        (double) (clampedX - grid.getX()) * samplesPerPixel_);

    // Clicks land on the grid chosen with CTRL+1 / CTRL+2, not only on bars.
    sample = snapToBeat (sample);
    return std::clamp<std::int64_t> (sample, 0, canvasLength());
}

juce::Rectangle<int> ArrangementView::clipBounds (const model::Placement& placement,
                                                  int track) const
{
    const auto grid = gridArea();
    const int top = rowTop (track);

    if (project_ == nullptr || top == hiddenRow || grid.getWidth() <= 0)
        return {};

    // Clips fill their lane, Live-style, with a pixel of air at each edge.
    const int clipTop = top + 1;
    const int clipHeight = std::max (12, rowHeight() - laneGap - 2);
    const int x1 = xForSample (placement.start);
    const int x2 = xForSample (placement.start + placement.length);
    const int width = std::max (2, x2 - x1 - 2);

    return { x1 + 1, clipTop, width, clipHeight };
}

std::optional<ArrangementView::ClipHit> ArrangementView::clipAt (juce::Point<int> point) const
{
    if (project_ == nullptr || ! gridArea().contains (point))
        return std::nullopt;

    const auto& tracks = project_->tracks();

    // Visible rows only: a folded group's tracks have no lane to hit.
    for (const auto& row : rows_)
    {
        const int track = row.track;

        if (track >= (int) tracks.size())
            continue;

        for (const auto clipId : tracks[(std::size_t) track].clipOrder)
        {
            const auto* clip = project_->findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto box = clipBounds (clip->placement, track);

            if (! box.expanded (2, 1).contains (point))
                continue;

            // Audio clips: the fade handles sit on the top edge, at the end of
            // each fade (ADR 0033).
            if (clip->content.kind == model::ContentKind::Audio && point.y < box.getY() + 10
                && samplesPerPixel_ > 0.0)
            {
                const int inX = box.getX() + (int) std::llround ((double) clip->mix.fadeIn / samplesPerPixel_);
                const int outX = box.getRight() - (int) std::llround ((double) clip->mix.fadeOut / samplesPerPixel_);

                if (std::abs (point.x - inX) <= 6)
                    return ClipHit { clipId, track, DragMode::fadeIn };

                if (std::abs (point.x - outX) <= 6)
                    return ClipHit { clipId, track, DragMode::fadeOut };
            }

            // Keep a usable grab area for the body even on short clips.
            const int edge = std::clamp (box.getWidth() / 5, 2, 8);
            bool left = point.x < box.getX() + edge;
            bool right = point.x > box.getRight() - edge;

            if (left && right)
            {
                if (point.x - box.getX() < box.getRight() - point.x)
                    right = false;
                else
                    left = false;
            }

            return ClipHit {
                clipId,
                track,
                left ? DragMode::trimLeft
                     : right ? DragMode::trimRight : DragMode::move
            };
        }
    }

    return std::nullopt;
}

std::optional<model::MarkerId> ArrangementView::markerAt (juce::Point<int> point) const
{
    if (project_ == nullptr || point.y < markerRowTop || point.y >= loopRowTop)
        return std::nullopt;

    const auto grid = gridArea();
    constexpr int hitRadius = 6;

    std::optional<model::MarkerId> hit;

    for (const auto& marker : project_->markers())
    {
        const int x = xForSample (marker.sample);

        if (x < grid.getX() - hitRadius || x > grid.getRight() + hitRadius)
            continue;

        if (std::abs (point.x - x) <= hitRadius)
            hit = marker.id; // later markers win on overlap; they are drawn on top
    }

    return hit;
}

bool ArrangementView::placementIsFree (const model::Placement& placement, int track) const
{
    if (project_ == nullptr || track < 0)
        return false;

    const auto& tracks = project_->tracks();

    if (track >= (int) tracks.size())
        return false;

    // `ignore` only matters on the clip's own track; elsewhere it is absent.
    return project_->canPlace (tracks[(std::size_t) track].id,
                               placement.start,
                               placement.length,
                               drag_.clip);
}

std::int64_t ArrangementView::barAtXFloor (int x) const
{
    const double bar = samplesPerBar();

    if (! (bar > 0.0) || ! (samplesPerPixel_ > 0.0))
        return sampleAtX (x);

    const int clampedX = std::max (x, gridArea().getX());
    const double at = (double) viewStart_
                    + (double) (clampedX - gridArea().getX()) * samplesPerPixel_;
    return std::max<std::int64_t> (0, (std::int64_t) std::llround (
        std::floor (at / bar + 1.0e-9) * bar));
}

namespace
{
    bool isDroppable (const juce::String& path)
    {
        const auto ext = juce::File (path).getFileExtension().toLowerCase();
        return ext == ".mid" || ext == ".midi" || ext == ".vst3"
            || ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac"
            || ext == ".ogg" || ext == ".mp3";
    }
} // namespace

bool ArrangementView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& file : files)
        if (isDroppable (file))
            return true;

    return false;
}

void ArrangementView::newTrackDropZone (int x, int y, bool& inZone) const
{
    const auto grid = gridArea();
    const int top = std::max (grid.getY(), rowsBottom());

    // Everything under the last lane, header column included: that is where
    // the next track would appear.
    inZone = x >= 0 && x < grid.getRight()
          && y >= top && y < grid.getBottom();
}

void ArrangementView::updateDropTarget (int x, int y)
{
    const int track = trackAtY (y);
    const auto start = barAtXFloor (x);
    bool newTrack = false;
    newTrackDropZone (x, y, newTrack);

    if (track == dropTrack_ && start == dropStart_ && newTrack == dropNewTrack_)
        return;

    dropTrack_ = track;
    dropStart_ = start;
    dropNewTrack_ = newTrack;
    repaint();
}

void ArrangementView::fileDragEnter (const juce::StringArray&, int x, int y)
{
    updateDropTarget (x, y);
}

void ArrangementView::fileDragMove (const juce::StringArray&, int x, int y)
{
    updateDropTarget (x, y);
}

void ArrangementView::fileDragExit (const juce::StringArray&)
{
    dropTrack_ = -1;
    dropNewTrack_ = false;
    repaint();
}

void ArrangementView::filesDropped (const juce::StringArray& files, int x, int y)
{
    const int track = trackAtY (y);
    const bool onLabel = x < gridArea().getX();
    const auto start = barAtXFloor (x);
    bool newTrack = false;
    newTrackDropZone (x, y, newTrack);

    dropTrack_ = -1;
    dropNewTrack_ = false;
    repaint();

    juce::StringArray wanted;

    for (const auto& file : files)
        if (isDroppable (file))
            wanted.add (file);

    if (wanted.isEmpty())
        return;

    if (newTrack)
    {
        if (onNewTrackDrop)
        {
            juce::StringArray items;

            for (const auto& file : wanted)
                items.add ("file:" + file);

            onNewTrackDrop (items, start);
        }

        return;
    }

    if (track >= 0 && onFilesDropped)
        onFilesDropped (wanted, track, start, onLabel);
}

bool ArrangementView::isInterestedInDragSource (const SourceDetails& details)
{
    const auto text = details.description.toString();
    return text.startsWith ("instrument:") || text.startsWith ("effect:")
        || text.startsWith ("file:");
}

void ArrangementView::itemDragEnter (const SourceDetails& details)
{
    updateDropTarget (details.localPosition.x, details.localPosition.y);
}

void ArrangementView::itemDragMove (const SourceDetails& details)
{
    updateDropTarget (details.localPosition.x, details.localPosition.y);
}

void ArrangementView::itemDragExit (const SourceDetails&)
{
    dropTrack_ = -1;
    dropNewTrack_ = false;
    repaint();
}

void ArrangementView::itemDropped (const SourceDetails& details)
{
    const auto x = details.localPosition.x;
    const auto y = details.localPosition.y;
    const int track = trackAtY (y);
    bool newTrack = false;
    newTrackDropZone (x, y, newTrack);

    dropTrack_ = -1;
    dropNewTrack_ = false;
    repaint();

    if (newTrack)
    {
        if (onNewTrackDrop)
            onNewTrackDrop ({ details.description.toString() }, barAtXFloor (x));

        return;
    }

    if (track >= 0 && onBrowserDrop)
        onBrowserDrop (details.description.toString(), track, barAtXFloor (x),
                       x < gridArea().getX());
}

void ArrangementView::seekFromX (int x)
{
    if (x < gridArea().getX())
        return;

    const auto target = sampleAtX (x);
    playhead_ = target;
    repaint();

    if (onSeek)
        onSeek (target);
}

void ArrangementView::setTimeSelection (std::int64_t start, std::int64_t end)
{
    timeSelectionStart_ = start;
    timeSelectionEnd_ = end;
    repaint();
}

void ArrangementView::beginDrag (const ClipHit& hit, int x, bool copy)
{
    const auto* clip = project_ != nullptr ? project_->findClip (hit.clip) : nullptr;

    if (clip == nullptr)
        return;

    drag_ = {};
    drag_.clip = hit.clip;
    drag_.track = hit.track;
    drag_.mode = hit.mode;
    drag_.original = clip->placement;
    drag_.preview = clip->placement;
    drag_.originalMix = clip->mix;
    drag_.previewMix = clip->mix;
    drag_.targetTrack = hit.track;
    drag_.startX = x;
    drag_.valid = true;
    drag_.copy = copy;

    // A clip selected from its title bar gives up the time range, even when
    // it was already the selected clip; the drop is reported once the clip is
    // in place, like selectClip does.
    const bool hadRange = resetTimeSelection();

    if (selectedClip_ != hit.clip)
    {
        selectedClip_ = hit.clip;

        if (onSelectionChanged)
            onSelectionChanged();
    }

    if (hadRange && onTimeSelectionChanged)
        onTimeSelectionChanged();

    setMouseCursor (hit.mode == DragMode::move
                        ? juce::MouseCursor::DraggingHandCursor
                        : juce::MouseCursor::LeftRightResizeCursor);
}

void ArrangementView::updateDrag (int x, int y)
{
    if (drag_.clip == 0 || project_ == nullptr)
        return;

    const auto grid = gridArea();
    const double beat = samplesPerBeat();
    const auto canvas = canvasLength();

    if (grid.getWidth() <= 0 || ! (samplesPerPixel_ > 0.0) || ! (beat > 0.0))
        return;

    const double delta = (double) (x - drag_.startX) * samplesPerPixel_;
    const auto previousPreview = drag_.preview;
    const int previousTarget = drag_.targetTrack;
    auto preview = drag_.original;

    // Fades: free (unsnapped) lengths inside the clip; placement unchanged.
    if (drag_.mode == DragMode::fadeIn || drag_.mode == DragMode::fadeOut)
    {
        auto mix = drag_.originalMix;
        const auto length = drag_.original.length;

        if (drag_.mode == DragMode::fadeIn)
            mix.fadeIn = std::clamp<std::int64_t> (drag_.originalMix.fadeIn + (std::int64_t) std::llround (delta),
                                                   0, length - mix.fadeOut);
        else
            mix.fadeOut = std::clamp<std::int64_t> (drag_.originalMix.fadeOut - (std::int64_t) std::llround (delta),
                                                    0, length - mix.fadeIn);

        drag_.previewMix = mix;
        repaintLane (drag_.track);
        return;
    }

    // A body drag follows the mouse across lanes; trims stay on their track.
    // Group and return lanes hold no clips (ADR 0067), so they are skipped.
    if (drag_.mode == DragMode::move)
        if (const int lane = trackAtY (y);
            lane >= 0 && project_->tracks()[(std::size_t) lane].kind == model::TrackKind::normal)
            drag_.targetTrack = lane;

    switch (drag_.mode)
    {
        case DragMode::move:
        {
            // Snap the absolute target, not a rounded beat length multiplied
            // by a count: at 124 BPM one beat is 23225.8 samples, so repeated
            // multiplication drifts away from the bar boundaries.
            const auto maxStart = std::max<std::int64_t> (0,
                canvas - drag_.original.length);
            const auto newStart = snapToBeat (drag_.original.start
                                              + (std::int64_t) std::llround (delta));
            preview.start = std::clamp<std::int64_t> (newStart, 0, maxStart);
            break;
        }

        case DragMode::trimLeft:
        {
            // Dragging the left edge changes the start and keeps the end
            // fixed. The content stays in place by moving the offset with the
            // edge, so a clip can grow back out to where its content begins.
            const auto end = drag_.original.start + drag_.original.length;
            const auto minLength = std::min (minimumClipLength(), drag_.original.length);
            const auto lower = std::max<std::int64_t> (0, drag_.original.start
                                                          - drag_.original.offset);
            const auto upper = std::max (lower, end - minLength);
            const auto newStart = std::clamp (snapToBeat (drag_.original.start
                                                          + (std::int64_t) std::llround (delta)),
                                              lower, upper);
            preview.start = newStart;
            preview.length = end - newStart;
            preview.offset = drag_.original.offset + (newStart - drag_.original.start);

            break;
        }

        case DragMode::trimRight:
        {
            // Right-edge trim keeps the start fixed and moves the end; it may
            // grow into free space, including the empty bars past the end.
            const auto minLength = std::min (minimumClipLength(), drag_.original.length);
            const auto lower = drag_.original.start + minLength;
            const auto upper = std::max (lower, canvas);
            const auto newEnd = std::clamp (snapToBeat (drag_.original.start
                                                        + drag_.original.length
                                                        + (std::int64_t) std::llround (delta)),
                                            lower, upper);
            preview.length = newEnd - drag_.original.start;
            break;
        }
    }

    // A musical boundary is not always an integer sample. Two bars' worth of
    // beat grid can land one sample past a clip that starts on the rounded bar
    // boundary; nudge the moved span by at most 2 samples so a visually
    // abutting drop is accepted without weakening the model's no-overlap rule.
    if (drag_.mode == DragMode::move && ! placementIsFree (preview, drag_.targetTrack))
    {
        for (int offset = 1; offset <= 2; ++offset)
        {
            auto left = preview;
            left.start -= offset;

            if (left.start >= 0 && placementIsFree (left, drag_.targetTrack))
            {
                preview = left;
                break;
            }

            auto right = preview;
            right.start += offset;

            if (right.start + right.length <= canvas
                && placementIsFree (right, drag_.targetTrack))
            {
                preview = right;
                break;
            }
        }
    }

    drag_.preview = preview;
    // A move or trim onto other clips is allowed: the owner applies it with
    // makePlacementReplacing, which trims/splits/removes what it covers
    // (ADR 0051). Only a lane that does not exist blocks the drop.
    drag_.valid = project_ != nullptr && drag_.targetTrack >= 0
               && drag_.targetTrack < (int) project_->tracks().size();

    // The mouse moves far more often than a snapped clip does, and a whole paint
    // of a busy arrangement takes longer than a mouse event. The preview and what
    // it cuts are all in the target lane.
    if (preview == previousPreview && drag_.targetTrack == previousTarget)
        return;

    repaintLane (previousTarget);

    if (drag_.targetTrack != previousTarget)
        repaintLane (drag_.targetTrack);
}

void ArrangementView::repaintLane (int track)
{
    if (const auto lane = laneRect (track); ! lane.isEmpty())
        repaint (lane.expanded (0, 2));
}

void ArrangementView::repaintClip (model::ClipId id)
{
    if (project_ == nullptr)
        return;

    const auto* clip = project_->findClip (id);
    const auto owner = project_->trackOf (id);

    if (clip == nullptr || ! owner.has_value())
        return;

    const auto& tracks = project_->tracks();

    for (int track = 0; track < (int) tracks.size(); ++track)
        if (tracks[(std::size_t) track].id == *owner)
            repaint (clipBounds (clip->placement, track).expanded (2));
}

void ArrangementView::finishDrag()
{
    if (drag_.clip == 0)
        return;

    const auto clip = drag_.clip;
    const auto placement = drag_.preview;
    const int track = drag_.targetTrack;

    if (drag_.mode == DragMode::fadeIn || drag_.mode == DragMode::fadeOut)
    {
        const auto mix = drag_.previewMix;
        const bool changed = mix != drag_.originalMix;
        drag_ = {};
        repaint();

        if (changed && onClipMixEdited)
            onClipMixEdited (clip, mix);

        return;
    }

    const bool commit = drag_.valid
                     && (placement != drag_.original || track != drag_.track);
    const bool copy = drag_.copy && drag_.mode == DragMode::move;

    // Clear first: the callback rebuilds the player and may call setProject,
    // which also clears any stale preview.
    drag_ = {};
    repaint();

    if (commit && copy && onClipCopied)
        onClipCopied (clip, track, placement);
    else if (commit && onClipEdited)
        onClipEdited (clip, track, placement);
}

void ArrangementView::setAutomationShown (model::TrackId track, const std::string& parameter)
{
    if (parameter.empty())
        automationShown_.erase (track);
    else
        automationShown_[track] = parameter;

    autoDrag_ = {};
    repaint();
}

std::string ArrangementView::automationShown (model::TrackId track) const
{
    const auto it = automationShown_.find (track);
    return it == automationShown_.end() ? std::string() : it->second;
}

model::TrackId ArrangementView::rowTrackId (int track) const
{
    if (track == masterRow)
        return model::masterTrackId;

    if (project_ == nullptr || track < 0 || track >= (int) project_->tracks().size())
        return 0;

    return project_->tracks()[(std::size_t) track].id;
}

juce::Rectangle<int> ArrangementView::laneRect (int track) const
{
    if (track == masterRow)
        return masterLaneBounds().withTrimmedTop (laneGap);

    const auto grid = gridArea();
    const int top = rowTop (track);

    if (top == hiddenRow)
        return {};

    return { grid.getX(), top, grid.getWidth(), std::max (1, rowHeight() - laneGap) };
}

const model::AutomationLane* ArrangementView::laneFor (int track, const std::string& parameter) const
{
    if (project_ == nullptr)
        return nullptr;

    const auto* owner = project_->findTrack (rowTrackId (track));

    if (owner == nullptr)
        return nullptr;

    for (const auto& lane : owner->automationLanes)
        if (lane.parameter == parameter)
            return &lane;

    return nullptr;
}

namespace
{
    std::pair<double, double> automationRange (const std::string& parameter)
    {
        if (parameter == "pan")
            return { -1.0, 1.0 };

        if (parameter == "volume")
            return { model::minTrackGainDb, model::maxTrackGainDb };

        return { 0.0, 1.0 };   // device parameters are normalised (ADR 0057)
    }
}

float ArrangementView::yForValue (const juce::Rectangle<int>& lane, const std::string& parameter,
                                  double value) const
{
    const auto [lo, hi] = automationRange (parameter);
    const auto inner = lane.reduced (0, 6);
    return (float) inner.getBottom() - (float) ((value - lo) / (hi - lo)) * (float) inner.getHeight();
}

double ArrangementView::valueForY (const juce::Rectangle<int>& lane, const std::string& parameter,
                                   int y) const
{
    const auto [lo, hi] = automationRange (parameter);
    const auto inner = lane.reduced (0, 6);
    const double t = (double) (inner.getBottom() - y) / (double) std::max (1, inner.getHeight());
    return std::clamp (lo + t * (hi - lo), lo, hi);
}

int ArrangementView::pointAt (const std::vector<model::AutomationPoint>& points,
                              const juce::Rectangle<int>& lane, const std::string& parameter,
                              juce::Point<int> at) const
{
    for (int i = 0; i < (int) points.size(); ++i)
    {
        const auto& p = points[(std::size_t) i];

        if (std::abs (xForSample (p.sample) - at.x) <= 6
            && std::abs (yForValue (lane, parameter, p.value) - (float) at.y) <= 6.0f)
            return i;
    }

    return -1;
}

void ArrangementView::paintAutomationLane (juce::Graphics& g, const juce::Rectangle<int>& lane,
                                           int track, const juce::Rectangle<int>& laneDamage) const
{
    const auto trackId = rowTrackId (track);
    const auto* owner = project_ != nullptr ? project_->findTrack (trackId) : nullptr;

    if (owner == nullptr)
        return;

    const auto parameter = automationShown (trackId);

    if (parameter.empty())
        return;

    static const std::vector<model::AutomationPoint> noPoints;
    const auto* stored = laneFor (track, parameter);
    const auto& points = autoDrag_.active && autoDrag_.track == track
        ? autoDrag_.points
        : (stored != nullptr ? stored->points : noPoints);

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (lane);

    g.setColour (theme::textMuted);
    g.setFont (theme::font (9.5f, true));
    g.drawText (parameter == "pan" ? TRANS ("Pan")
                : parameter == "volume" ? TRANS ("Volume")
                : (automationLabel ? automationLabel (trackId, parameter)
                                   : juce::String (parameter)),
                lane.reduced (8, 4), juce::Justification::topLeft, false);

    // The master's level is the project's master fader (ADR 0124).
    const double volume = track == masterRow ? project_->masterGainDb() : owner->gainDb;
    const auto colour = theme::accentBright;
    const double fallback = parameter == "pan" ? 0.0 : 0.0;
    const double staticValue = parameter == "pan" ? owner->pan
                             : parameter == "volume" ? volume
                             : (automationStatic ? automationStatic (trackId, parameter)
                                                 : 0.5);
    juce::Path line;

    // The curve is sampled every second pixel from the lane's left edge.
    // The damaged part starts on that same grid, so it is the same line.
    const int firstX = lane.getX() + std::max (0, (laneDamage.getX() - 4 - lane.getX()) / 2) * 2;
    const int lastX = std::min (lane.getRight(), laneDamage.getRight() + 4);

    for (int x = firstX; x <= lastX; x += 2)
    {
        const auto sample = viewStart_ + (std::int64_t) std::llround ((double) (x - lane.getX()) * samplesPerPixel_);
        const double value = points.empty() ? staticValue
                                            : AutomationNode::valueAt (points, sample, fallback);
        const float y = yForValue (lane, parameter, value);

        if (x == firstX)
            line.startNewSubPath ((float) x, y);
        else
            line.lineTo ((float) x, y);
    }

    g.setColour (points.empty() ? colour.withAlpha (0.35f) : colour);
    g.strokePath (line, juce::PathStrokeType (1.6f));

    // A freehand stroke holds one point per pixel: drawing a handle for
    // each would merge into a band, so a live or dense envelope keeps
    // only the curve. An edited envelope (few points) still shows them.
    const bool brushing = autoDrag_.active && autoDrag_.brushing
                       && autoDrag_.track == track;

    if (! brushing && points.size() <= 256)
    {
        for (const auto& p : points)
        {
            const float x = (float) xForSample (p.sample);

            if (x + 4.0f < (float) laneDamage.getX() || x - 4.0f > (float) laneDamage.getRight())
                continue;

            const float y = yForValue (lane, parameter, p.value);
            g.setColour (colour);
            g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
        }
    }
}

bool ArrangementView::automationMouseDown (const juce::MouseEvent& event)
{
    // The master's lane (ADR 0124) sits in the pinned row under the grid.
    const bool onMaster = masterLaneBounds().contains (event.getPosition());
    const int track = onMaster ? masterRow : trackAtY (event.y);

    if (project_ == nullptr || (! onMaster && (track < 0 || ! gridArea().contains (event.getPosition()))))
        return false;

    const auto parameter = automationShown (rowTrackId (track));

    if (parameter.empty())
        return false;

    const auto lane = laneRect (track);
    const auto* existing = laneFor (track, parameter);

    // SHIFT+drag draws the envelope by hand (ADR 0092). It comes before the
    // point hit test so a stroke can be started on top of an existing point.
    if (event.mods.isShiftDown() && ! event.mods.isPopupMenu())
    {
        beginAutomationBrush (event, track, lane);
        return true;
    }

    autoDrag_ = {};
    autoDrag_.track = track;
    autoDrag_.parameter = parameter;
    autoDrag_.points = existing != nullptr ? existing->points : std::vector<model::AutomationPoint> {};

    const int hit = pointAt (autoDrag_.points, lane, parameter, event.getPosition());

    // Right-click or double-click on a point deletes it.
    if (hit >= 0 && (event.mods.isPopupMenu() || event.getNumberOfClicks() >= 2))
    {
        autoDrag_.points.erase (autoDrag_.points.begin() + hit);
        autoDrag_.changed = true;
        commitAutomation();
        return true;
    }

    if (event.mods.isPopupMenu())
        return true;   // right-click on empty envelope space: nothing

    if (hit >= 0)
    {
        autoDrag_.index = hit;
    }
    else
    {
        // New point under the mouse, then drag it.
        model::AutomationPoint point;
        point.sample = std::max<std::int64_t> (0, viewStart_ + (std::int64_t) std::llround (
                           (double) (event.x - gridArea().getX()) * samplesPerPixel_));
        point.value = valueForY (lane, parameter, event.y);

        const auto pos = std::lower_bound (autoDrag_.points.begin(), autoDrag_.points.end(), point.sample,
                                           [] (const model::AutomationPoint& p, std::int64_t s) { return p.sample < s; });

        if (pos != autoDrag_.points.end() && pos->sample == point.sample)
            autoDrag_.index = (int) (pos - autoDrag_.points.begin());
        else
            autoDrag_.index = (int) (autoDrag_.points.insert (pos, point) - autoDrag_.points.begin());

        autoDrag_.changed = true;
    }

    autoDrag_.active = true;
    repaint();
    return true;
}

void ArrangementView::beginAutomationBrush (const juce::MouseEvent& event, int track,
                                            const juce::Rectangle<int>& lane)
{
    autoDrag_ = {};
    autoDrag_.track = track;
    autoDrag_.parameter = automationShown (rowTrackId (track));

    if (const auto* existing = laneFor (track, autoDrag_.parameter))
        autoDrag_.before = existing->points;

    autoDrag_.brushing = true;
    autoDrag_.active = true;
    autoDrag_.brushLastX = std::clamp (event.x, gridArea().getX(), gridArea().getRight());
    autoDrag_.brushLastY = event.y;
    autoDrag_.brushStart = freeSampleAtX (autoDrag_.brushLastX);
    autoDrag_.brushEnd = autoDrag_.brushStart;
    autoDrag_.stroke.push_back ({ autoDrag_.brushStart,
                                  valueForY (lane, autoDrag_.parameter, autoDrag_.brushLastY),
                                  model::AutomationInterpolation::Linear });
    autoDrag_.points = replaceAutomationSpan (autoDrag_.before, autoDrag_.brushStart,
                                              autoDrag_.brushEnd, autoDrag_.stroke);
    autoDrag_.changed = true;
    repaint();
}

void ArrangementView::extendAutomationBrush (const juce::MouseEvent& event,
                                             const juce::Rectangle<int>& lane)
{
    const auto grid = gridArea();
    const int x = std::clamp (event.x, grid.getX(), grid.getRight());
    const int y = event.y;
    const int from = autoDrag_.brushLastX;
    const int pixels = x > from ? x - from : from - x;

    // One point per pixel: the curve keeps screen resolution at any zoom, and
    // a stroke is bounded by the lane width rather than by its sample length.
    // y is interpolated so a fast drag still draws a connected line.
    for (int i = 1; i <= pixels; ++i)
    {
        const int px = x > from ? from + i : from - i;
        const double t = (double) i / (double) pixels;
        const int py = (int) std::lround ((double) autoDrag_.brushLastY
                                          + t * (double) (y - autoDrag_.brushLastY));
        const auto sample = freeSampleAtX (px);

        autoDrag_.stroke.push_back ({ sample,
                                      valueForY (lane, autoDrag_.parameter, py),
                                      model::AutomationInterpolation::Linear });
        autoDrag_.brushStart = std::min (autoDrag_.brushStart, sample);
        autoDrag_.brushEnd = std::max (autoDrag_.brushEnd, sample);
    }

    if (pixels == 0)
        return;

    autoDrag_.brushLastX = x;
    autoDrag_.brushLastY = y;
    autoDrag_.points = replaceAutomationSpan (autoDrag_.before, autoDrag_.brushStart,
                                              autoDrag_.brushEnd, autoDrag_.stroke);
    autoDrag_.changed = true;
    repaint();
}

void ArrangementView::commitAutomation()
{
    const auto drag = std::move (autoDrag_);
    autoDrag_ = {};
    repaint();

    if (const auto id = rowTrackId (drag.track); drag.changed && id != 0 && onAutomationEdited)
        onAutomationEdited (id, drag.parameter, drag.points);
}

void ArrangementView::mouseDown (const juce::MouseEvent& event)
{
    // The window owns the shortcuts (SPACE, CTRL+Z, DELETE...). Any click on
    // the timeline hands keyboard focus back to it, so focus left in a popup
    // menu, the browser's search box or a closed dialog cannot swallow them.
    if (auto* owner = getParentComponent())
        owner->grabKeyboardFocus();

    // DELETE removes tracks only after a click on a header; a click in the
    // timeline (an empty spot included) must never arm it for the track.
    headersFocused_ = false;

    const auto grid = gridArea();

    // Master channel first: it is the last row, below the scrolling lanes, so
    // nothing else can own it. Only the fader itself starts a drag; a click on
    // the MASTER label, the lane or the meter must not jump the gain to the
    // click position.
    if (masterArea().contains (event.getPosition()))
    {
        // A shown master lane (ADR 0124) edits like a track's lane.
        if (masterLaneBounds().contains (event.getPosition())
            && ! automationShown (model::masterTrackId).empty() && automationMouseDown (event))
            return;

        if (! masterFaderBounds().expanded (6, 10).contains (event.getPosition()))
        {
            // The rest of the row selects the master channel (ADR 0123); a
            // right-click on its header opens the master's menu (ADR 0124).
            if (event.mods.isPopupMenu())
            {
                if (masterHeaderBounds().contains (event.getPosition()) && onMasterMenu)
                    onMasterMenu();
            }
            else if (onMasterSelected)
            {
                onMasterSelected();
            }

            return;
        }

        masterDrag_ = true;
        masterDragDb_ = masterDbForX (event.x);

        if (onMasterGain)
            onMasterGain (masterDragDb_, false);

        repaint();
        return;
    }

    // The empty strip under the last lane is where a drop adds a track. It
    // also opens the new-track menu the "+" button used to: any click, not
    // just the right button, so the strip is clickable rather than only
    // draggable. Without this a user who never tries dragging has nothing to
    // click in the timeline.
    {
        bool newTrackZone = false;
        newTrackDropZone (event.x, event.y, newTrackZone);

        if (newTrackZone)
        {
            if (onAddTrack)
                onAddTrack();

            return;
        }
    }

    // The seam between two track headers sets every lane's height (vertical
    // zoom). Handled before the header's own click so it never selects.
    if (laneSeamAtY (event.getPosition()) >= 0)
    {
        laneHeightDrag_ = true;
        laneHeightDragStartY_ = event.getScreenY();
        laneHeightDragStartHeight_ = rowHeight();
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        return;
    }

    // The label column is the track header: left click selects the track
    // (Device view), right click opens its menu (Ableton habit). The OUT
    // selector and the send cells are live routing controls (ADR 0047).
    if (event.x < grid.getX() && event.y >= grid.getY() && event.y < grid.getBottom())
    {
        if (const int track = trackAtY (event.y); track >= 0)
        {
            headersFocused_ = true;

            if (event.mods.isPopupMenu())
            {
                if (onTrackMenu)
                    onTrackMenu (track);
            }
            else
            {
                const auto routing = headerRouting (track);
                const auto at = event.getPosition();
                const auto& clicked = project_->tracks()[(std::size_t) track];

                if (routing.fold.contains (at))
                {
                    toggleFold (track);
                    return;
                }

                // The activator is lit while the track plays (Live): a click
                // flips mute.
                // The owner applies the change to the model without a
                // rebuild, so the painted key is refreshed here.
                if (routing.activator.contains (at))
                {
                    if (onTrackMuteSolo)
                        onTrackMuteSolo (track, false, ! clicked.mute);

                    repaint();
                    return;
                }

                if (routing.solo.contains (at))
                {
                    if (onTrackMuteSolo)
                        onTrackMuteSolo (track, true, ! clicked.solo);

                    repaint();
                    return;
                }

                if (routing.arm.contains (at))
                {
                    // Right-click picks the input, left-click arms (ADR 0075).
                    if (event.mods.isPopupMenu())
                    {
                        if (onTrackInputMenu)
                            onTrackInputMenu (track);

                        return;
                    }

                    if (onTrackArm)
                        onTrackArm (track);

                    repaint();
                    return;
                }

                if (routing.output.contains (at))
                {
                    if (onTrackOutputMenu)
                        onTrackOutputMenu (track);

                    return;
                }

                if (routing.fader.contains (at))
                {
                    faderTrack_ = track;
                    faderDb_ = faderDbForX (routing.fader, event.x);

                    if (onTrackGain)
                        onTrackGain (project_->tracks()[(std::size_t) track].id, faderDb_, false);

                    repaint();
                    return;
                }

                for (int s = 0; s < routing.sendCount; ++s)
                {
                    if (! routing.sends[(std::size_t) s].contains (event.getPosition()))
                        continue;

                    sendDrag_.track = track;
                    sendDrag_.target = routing.targets[(std::size_t) s];
                    sendDrag_.gain = sendGainForX (routing.sends[(std::size_t) s], event.x);

                    if (onTrackSend)
                        onTrackSend (track, sendDrag_.target, sendDrag_.gain, false);

                    repaint();
                    return;
                }

                // Selecting happens on the press, like Live; a vertical drag
                // from here reorders the track (ADR 0069).
                headerDrag_.track = track;
                headerDrag_.startY = event.getScreenY();
                headerDrag_.active = false;

                clickHeader (track, event.mods);
            }
        }
        return;
    }

    if (event.y >= rulerHeight && automationMouseDown (event))
        return;

    if (event.mods.isPopupMenu())
    {
        if (const auto hit = clipAt (event.getPosition()); hit.has_value() && onClipMenu)
        {
            selectClip (hit->clip);
            onClipMenu (hit->clip);
        }

        return;
    }

    if (event.y < rulerHeight)
    {
        if (event.x >= grid.getX() && ! rulerMouseDown (event) && ! event.mods.isPopupMenu())
        {
            // Bar-number row: grid-snapped seek, drag to scrub.
            scrubbing_ = true;
            seekFromX (event.x);
        }

        return;
    }

    if (! grid.contains (event.getPosition()))
        return;

    if (const auto hit = clipAt (event.getPosition()))
    {
        // The title band is the clip's handle; the body below it belongs to
        // the timeline. A click on the body used to start a clip drag (and an
        // empty lane used to scrub), so selecting the timeline always moved
        // the playhead (found in the window, 28 Oct).
        if (hit->mode == DragMode::move && ! onClipTitleBar (*hit, event.getPosition()))
        {
            // A press inside the range grabs it (move or resize) instead of
            // starting a new selection (ADR 0081).
            if (beginRangeGesture (event))
                return;

            beginTimeSelection (event.x, event.y);
            pressedClip_ = hit->clip;
            pressX_ = event.x;
            pressCopies_ = event.mods.isCommandDown();
            return;
        }

        beginDrag (*hit, event.x, event.mods.isCommandDown());
        repaint();
        return;
    }

    // Empty lane: grab the range if there is one, otherwise select time. The
    // playhead stays where it is — only the ruler seeks — so a click to select
    // never moves the transport.
    if (beginRangeGesture (event))
        return;

    beginTimeSelection (event.x, event.y);
    pressedClip_ = 0;
}

void ArrangementView::mouseDoubleClick (const juce::MouseEvent& event)
{
    // Double-click on the master channel's header resets unity. The lane
    // still swallows the gesture: a master row is not an empty track lane.
    if (masterArea().contains (event.getPosition()))
    {
        if (masterHeaderBounds().contains (event.getPosition()))
        {
            masterDrag_ = false;
            masterDragDb_ = 0.0;

            if (onMasterGain)
                onMasterGain (0.0, true);

            repaint();
        }

        return;
    }

    // The lane seam is the vertical zoom handle: a double click puts every
    // lane back to the height that fits the grid (0 = fit).
    if (laneSeamAtY (event.getPosition()) >= 0)
    {
        if (laneHeightOverride_ != 0)
        {
            setLaneHeight (0);

            if (onLaneHeightChanged)
                onLaneHeightChanged (laneHeightOverride_);
        }

        return;
    }

    // Marker row: double-click a flag to rename it, empty space to add one.
    if (project_ != nullptr && ! event.mods.isPopupMenu() && event.y >= markerRowTop
        && event.y < loopRowTop && event.x >= gridArea().getX())
    {
        if (const auto marker = markerAt (event.getPosition()))
            beginMarkerRename (*marker);
        else if (onMarkerAdded)
            onMarkerAdded (rulerSampleAt (event.x));

        return;
    }

    if (project_ != nullptr && ! event.mods.isPopupMenu()
        && event.x < gridArea().getX() && event.y >= gridArea().getY())
    {
        if (const int track = trackAtY (event.y); track >= 0)
        {
            // OUT and the send cells belong to routing; a double click there
            // must not open the rename editor.
            const auto routing = headerRouting (track);
            const auto at = event.getPosition();
            bool onRouting = routing.output.contains (at) || routing.fold.contains (at)
                          || routing.activator.contains (at) || routing.solo.contains (at)
                          || routing.arm.contains (at);

            for (int s = 0; s < routing.sendCount && ! onRouting; ++s)
                onRouting = routing.sends[(std::size_t) s].contains (event.getPosition());

            // A double click on the level puts it back at unity.
            if (routing.fader.contains (at))
            {
                if (onTrackGain)
                    onTrackGain (project_->tracks()[(std::size_t) track].id, 0.0, true);

                repaint();
                return;
            }

            // Renaming lives in the track menu; a double click shows the devices.
            if (! onRouting && onTrackOpen)
                onTrackOpen (track);
        }

        return;
    }

    if (project_ == nullptr || event.mods.isPopupMenu()
        || ! gridArea().contains (event.getPosition()))
        return;

    // Automation lanes handle their own double-clicks (in mouseDown).
    if (const int lane = trackAtY (event.y);
        lane >= 0 && ! automationShown (project_->tracks()[(std::size_t) lane].id).empty())
        return;

    if (const auto hit = clipAt (event.getPosition()))
    {
        // Double-clicking a clip opens it; it must never stack another clip.
        selectClip (hit->clip);

        if (onClipOpen)
            onClipOpen (hit->clip);

        return;
    }

    const int track = trackAtY (event.getPosition().y);

    if (track < 0 || project_->tracks()[(std::size_t) track].kind != model::TrackKind::normal)
        return;

    // A new clip starts at the bar that was clicked, not the nearest bar line.
    if (onClipCreate)
        onClipCreate (track, barAtXFloor (event.getPosition().x));
}

double ArrangementView::faderDbForX (const juce::Rectangle<int>& fader, int x) const noexcept
{
    const auto bar = fader.withTrimmedRight (faderTextWidth);
    const double t = std::clamp ((double) (x - bar.getX()) / (double) std::max (1, bar.getWidth()), 0.0, 1.0);
    return -60.0 + t * 66.0;   // -60 .. +6 dB, the mixer's range
}

void ArrangementView::mouseDrag (const juce::MouseEvent& event)
{
    if (faderTrack_ >= 0)
    {
        const auto fader = headerRouting (faderTrack_).fader;

        if (project_ != nullptr && faderTrack_ < (int) project_->tracks().size() && ! fader.isEmpty())
        {
            faderDb_ = faderDbForX (fader, event.x);

            if (onTrackGain)
                onTrackGain (project_->tracks()[(std::size_t) faderTrack_].id, faderDb_, false);

            repaint();
        }

        return;
    }

    if (masterDrag_)
    {
        const auto db = masterDbForX (event.x);

        if (std::abs (db - masterDragDb_) > 1.0e-9)
        {
            masterDragDb_ = db;

            if (onMasterGain)
                onMasterGain (db, false);

            repaint();
        }

        return;
    }

    if (rangeDrag_ != RangeDrag::none)
    {
        updateRangeGesture (event.x);
        return;
    }

    if (headerDrag_.track >= 0)
    {
        // A click that wobbles must not turn into a move: the drag becomes a
        // reorder only once it is clearly vertical.
        if (! headerDrag_.active)
        {
            if (std::abs (event.getScreenY() - headerDrag_.startY) < 6)
                return;

            headerDrag_.active = true;
        }

        (void) updateHeaderDrag (event.y);
        repaint();
        return;
    }

    if (laneHeightDrag_)
    {
        setLaneHeight (laneHeightDragStartHeight_ + event.getScreenY() - laneHeightDragStartY_);
        return;
    }

    if (sendDrag_.track >= 0)
    {
        const auto routing = headerRouting (sendDrag_.track);

        for (int s = 0; s < routing.sendCount; ++s)
        {
            if (routing.targets[(std::size_t) s] != sendDrag_.target)
                continue;

            sendDrag_.gain = sendGainForX (routing.sends[(std::size_t) s], event.x);

            if (onTrackSend)
                onTrackSend (sendDrag_.track, sendDrag_.target, sendDrag_.gain, false);

            repaint();
            break;
        }

        return;
    }

    if (autoDrag_.active && autoDrag_.brushing)
    {
        extendAutomationBrush (event, laneRect (autoDrag_.track));
        return;
    }

    if (autoDrag_.active && autoDrag_.index >= 0
        && autoDrag_.index < (int) autoDrag_.points.size())
    {
        // Keep the point between its neighbours (strictly increasing samples).
        auto& points = autoDrag_.points;
        const auto i = (std::size_t) autoDrag_.index;
        const auto lo = i > 0 ? points[i - 1].sample + 1 : (std::int64_t) 0;
        const auto hi = i + 1 < points.size() ? points[i + 1].sample - 1
                                              : std::numeric_limits<std::int64_t>::max() / 4;
        const auto sample = viewStart_ + (std::int64_t) std::llround (
            (double) (event.x - gridArea().getX()) * samplesPerPixel_);

        points[i].sample = std::clamp (sample, lo, std::max (lo, hi));
        points[i].value = valueForY (laneRect (autoDrag_.track), autoDrag_.parameter, event.y);
        autoDrag_.changed = true;
        repaint();
        return;
    }

    if (ruler_.mode != RulerDrag::none)
        rulerMouseDrag (event);
    else if (drag_.clip != 0)
        updateDrag (event.x, event.y);
    else if (selectingTime_ && pressedClip_ != 0 && std::abs (event.x - pressX_) < 8
             && trackAtY (event.y) >= 0 && trackAtY (event.y) != selectionTrackAnchor_)
    {
        // A press on a clip body that goes straight to another lane carries
        // the clip there (a sideways drag still selects time): MIDI and audio
        // clips move between tracks from anywhere on the clip.
        selectingTime_ = false;
        const ClipHit hit { pressedClip_, selectionTrackAnchor_, DragMode::move };
        beginDrag (hit, pressX_, pressCopies_ || event.mods.isCommandDown());
        updateDrag (event.x, event.y);
    }
    else if (selectingTime_)
        updateTimeSelection (event.x, event.y);
    else if (scrubbing_)
        seekFromX (event.x);
}

void ArrangementView::mouseUp (const juce::MouseEvent& event)
{
    if (faderTrack_ >= 0)
    {
        const int track = faderTrack_;
        faderTrack_ = -1;

        if (project_ != nullptr && track < (int) project_->tracks().size() && onTrackGain)
            onTrackGain (project_->tracks()[(std::size_t) track].id, faderDb_, true);

        repaint();
        return;
    }

    if (masterDrag_)
    {
        masterDrag_ = false;

        if (onMasterGain)
            onMasterGain (masterDragDb_, true);

        repaint();
        return;
    }

    if (rangeDrag_ != RangeDrag::none)
    {
        finishRangeGesture();
        return;
    }

    if (headerDrag_.track >= 0)
    {
        const auto drag = headerDrag_;
        headerDrag_ = {};

        if (drag.active && project_ != nullptr && onMoveTrack)
        {
            const auto& tracks = project_->tracks();

            if (drag.track < (int) tracks.size())
            {
                const auto id = tracks[(std::size_t) drag.track].id;

                // The insertion index counts the dragged track itself, so a
                // slot after it is one less in the list it is lifted out of.
                const int target = drag.target > drag.track ? drag.target - 1
                                                            : drag.target;

                // A drag that lands where it started is not an undo step.
                if (target != drag.track)
                    onMoveTrack (id, target);
            }
        }

        repaint();
        return;
    }

    if (laneHeightDrag_)
    {
        laneHeightDrag_ = false;
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);

        if (onLaneHeightChanged)
            onLaneHeightChanged (laneHeightOverride_);

        return;
    }

    if (sendDrag_.track >= 0)
    {
        const auto drag = sendDrag_;
        sendDrag_ = {};
        repaint();

        if (onTrackSend)
            onTrackSend (drag.track, drag.target, drag.gain, true);

        return;
    }

    if (autoDrag_.active)
    {
        commitAutomation();
        return;
    }

    if (ruler_.mode != RulerDrag::none)
    {
        rulerMouseUp();
        return;
    }

    if (selectingTime_)
    {
        selectingTime_ = false;

        // A press without a drag is a click, not a range: on a clip it opens
        // that clip, on an empty lane it only drops the range. A hand never
        // clicks perfectly still, so a few pixels of travel are still a click.
        if (timeSelectionStart_ == timeSelectionEnd_ || std::abs (event.x - pressX_) < 4)
        {
            (void) resetTimeSelection();

            if (pressedClip_ != 0)
                selectClip (pressedClip_);
        }

        pressedClip_ = 0;

        repaint();

        if (onTimeSelectionChanged)
            onTimeSelectionChanged();

        return;
    }

    scrubbing_ = false;
    finishDrag();
}

bool ArrangementView::updateHeaderDrag (int y)
{
    if (project_ == nullptr || rows_.empty())
        return false;

    const int rows = (int) rows_.size();
    const int row = std::clamp ((y - gridArea().getY() + scrollY_)
                                    / std::max (1, rowHeight()),
                                0, rows - 1);
    const auto& anchor = rows_[(std::size_t) row];
    const int top = rowTop (anchor.track);
    const bool after = y > top + rowHeight() / 2;

    // The index an insertion would take: before the row, or after it. The
    // model clamps it into the track's own kind block.
    headerDrag_.target = anchor.track + (after ? 1 : 0);
    headerDrag_.lineY = after ? top + rowHeight() : top;
    return true;
}

void ArrangementView::mouseMove (const juce::MouseEvent& event)
{
    if (drag_.clip != 0)
        return;

    // Hover reveals the fade handles (they would otherwise shade the whole
    // waveform). Only repaint when the clip under the pointer changes.
    const auto hit = clipAt (event.getPosition());
    const auto hovered = hit.has_value() ? hit->clip : 0;

    if (hovered != hoverClip_)
    {
        repaintClip (hoverClip_);
        repaintClip (hovered);
        hoverClip_ = hovered;
    }

    if (masterArea().contains (event.getPosition()))
    {
        setMouseCursor (masterFaderBounds().expanded (6, 10).contains (event.getPosition())
                            ? juce::MouseCursor::LeftRightResizeCursor
                            : juce::MouseCursor::NormalCursor);
        return;
    }

    if (laneSeamAtY (event.getPosition()) >= 0)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        return;
    }

    // The time selection is a band you can grab: its edges resize it, the tint
    // between them moves it (ADR 0081).
    if (hasTimeSelection())
    {
        const auto rangeKind = rangeKindAt (event.getPosition());

        if (rangeKind == RangeDrag::body)
        {
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            return;
        }

        if (rangeKind != RangeDrag::none)
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
    }

    // Routing controls in the headers advertise their gesture.
    {
        const auto grid = gridArea();

        if (event.x < grid.getX() && event.y >= grid.getY() && event.y < grid.getBottom())
        {
            if (const int track = trackAtY (event.y); track >= 0)
            {
                const auto routing = headerRouting (track);

                if (routing.output.contains (event.getPosition()))
                {
                    setMouseCursor (juce::MouseCursor::PointingHandCursor);
                    return;
                }

                for (int s = 0; s < routing.sendCount; ++s)
                    if (routing.sends[(std::size_t) s].contains (event.getPosition()))
                    {
                        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
                        return;
                    }
            }
        }
    }

    if (! hit.has_value())
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (hit->mode == DragMode::move)
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void ArrangementView::mouseExit (const juce::MouseEvent&)
{
    if (drag_.clip == 0)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);

    if (hoverClip_ != 0)
    {
        hoverClip_ = 0;
        repaint();
    }
}

void ArrangementView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    const auto ruler = area.removeFromTop (rulerHeight);
    const auto grid = gridArea();
    const auto master = masterArea();
    const auto masterHeader = masterHeaderBounds();
    const auto masterLane = masterLaneBounds();

    g.setColour (theme::controlFill.withAlpha (0.58f));
    g.fillRect (ruler);

    // Ruler caption in the track-label column.
    g.setColour (theme::textMuted);
    g.setFont (theme::font (9.5f, true));
    g.drawText (TRANS ("Tracks"),
                ruler.withWidth (labelWidth).withTrimmedLeft (12),
                juce::Justification::centredLeft);

    if (project_ == nullptr || ! (samplesPerPixel_ > 0.0))
        return;

    const int trackCount = (int) project_->tracks().size();
    const double bar = samplesPerBar();
    const double beat = samplesPerBeat();

    // Only the bars inside the window are drawn.
    const int firstBar = bar > 0.0 ? std::max (0, (int) std::floor ((double) viewStart_ / bar)) : 0;
    const int lastBar = bar > 0.0
        ? (int) std::ceil (((double) viewStart_ + visibleSamples()) / bar)
        : 0;

    // Thin the labels and beat lines out when zoomed far out.
    const double barPixels = bar > 0.0 ? bar / samplesPerPixel_ : 0.0;
    int labelEvery = 1;

    while (barPixels * labelEvery < 34.0 && labelEvery < 4096)
        labelEvery *= 2;

    g.saveState();
    g.reduceClipRegion (grid.getX(), 0, grid.getWidth(), master.getBottom());

    // A running transport damages a few columns of this view 30 times a second
    // (setPlayhead). Nothing below builds a path for what it cannot touch, or
    // that small repaint would still cost a whole paint. The meters are left of
    // this clip, so here this is the timeline's damage alone; the margin covers
    // rounding under the window's fractional scale.
    const auto laneDamage = g.getClipBounds().expanded (2);

    waveBands_.erase (std::remove_if (waveBands_.begin(), waveBands_.end(),
                                      [&] (const WaveBand& band)
                                      {
                                          return band.project != project_
                                                 || band.samplesPerPixel != samplesPerPixel_
                                                 || band.viewStart != viewStart_
                                                 || band.gridX != grid.getX();
                                      }),
                      waveBands_.end());

    // ------------------------------------------------------------------ grid
    // Rows (ADR 0067): only those inside the window are drawn, and lane
    // content is clipped to the grid so a half-scrolled row never paints
    // over the ruler.
    const auto& tracks = project_->tracks();
    const int laneHeight = rowHeight();
    const int firstRow = std::max (0, scrollY_ / std::max (1, laneHeight));
    const int lastRow = std::min ((int) rows_.size(),
                                  (scrollY_ + grid.getHeight()) / std::max (1, laneHeight) + 1);
    const auto rowY = [&] (int row) { return grid.getY() + row * laneHeight - scrollY_; };

    g.saveState();
    g.reduceClipRegion (grid);

    for (int row = firstRow; row < lastRow; ++row)
    {
        const int track = rows_[(std::size_t) row].track;

        if (track >= trackCount)
            continue;

        const juce::Rectangle<int> lane (grid.getX(), rowY (row), grid.getWidth(),
                                         std::max (1, laneHeight - laneGap));

        if (! lane.withHeight (laneHeight).intersects (laneDamage))
            continue;

        const bool isGroup = tracks[(std::size_t) track].kind == model::TrackKind::group;
        auto fill = isGroup ? theme::controlFill.withAlpha (0.2f) : laneColour (row);

        // The selected tracks' lanes are lifted, like Live's.
        if (trackIsSelected (track))
            fill = theme::controlFill.brighter (0.3f).withAlpha (0.62f);

        g.setColour (fill);
        g.fillRect (lane);

        // A clear seam under every track: lanes read as rows, not as cells.
        g.setColour (theme::panelBorder.brighter (0.35f));
        g.fillRect (lane.getX(), lane.getBottom(), lane.getWidth(), laneGap);
    }

    g.restoreState();

    // The pinned master row is a lane like the tracks above it: same height,
    // same seam, same grid. Its header is painted after the track headers.
    if (! masterLane.isEmpty())
    {
        g.setColour (theme::controlFill.withAlpha (0.36f));
        g.fillRect (masterLane);
        g.setColour (theme::panelBorder.brighter (0.35f));
        g.fillRect (masterLane.getX(), masterLane.getY(), masterLane.getWidth(), laneGap);
    }

    // Grid lines live inside the lanes only, with a hierarchy (sub-step <
    // beat < bar < 4 bars), so the timeline does not read as graph paper.
    const auto laneLine = [&] (int x, juce::Colour colour)
    {
        if (x < laneDamage.getX() || x >= laneDamage.getRight())
            return;

        g.setColour (colour);

        for (int row = firstRow; row < lastRow; ++row)
        {
            const int top = std::max (grid.getY(), rowY (row));
            const int bottom = std::min (grid.getBottom(), rowY (row) + std::max (1, laneHeight - laneGap));

            if (bottom > top)
                g.drawVerticalLine (x, (float) top, (float) bottom);
        }

        if (! masterLane.isEmpty())
            g.drawVerticalLine (x, (float) masterLane.getY(), (float) masterLane.getBottom());
    };

    // Everything after the last clip is open canvas: shade it slightly so the
    // end of the arrangement stays visible.
    {
        const int endX = std::clamp (xForSample (lengthSamples_), grid.getX(), grid.getRight());

        if (endX < grid.getRight())
        {
            g.setColour (juce::Colours::black.withAlpha (0.12f));
            g.fillRect (endX, grid.getY(), grid.getRight() - endX,
                        master.getBottom() - grid.getY());
        }
    }

    // Snap grid: quiet guide for the step used by move/trim (CTRL+1 / 2).
    const double step = beat * kGridSteps[gridIndex_];

    if (bar > 0.0 && step > 0.0 && step < bar - 1.0 && step / samplesPerPixel_ >= 6.0)
    {
        const int stepsPerBar = std::max (1, (int) std::llround (bar / step));

        const double stepsPerBeat = beat / step;

        for (int barIndex = firstBar; barIndex <= lastBar; ++barIndex)
        {
            for (int stepIndex = 1; stepIndex < stepsPerBar; ++stepIndex)
            {
                const auto sample = (std::int64_t) std::llround (
                    (double) barIndex * bar + (double) stepIndex * step);

                const bool onBeat = stepsPerBeat <= 1.0
                    || std::abs (std::fmod ((double) stepIndex, stepsPerBeat)) < 1.0e-6;
                laneLine (xForSample (sample), theme::text.withAlpha (onBeat ? 0.07f : 0.035f));
            }
        }
    }

    for (int barIndex = firstBar; bar > 0.0 && barIndex <= lastBar; ++barIndex)
    {
        const auto sample = (std::int64_t) std::llround ((double) barIndex * bar);
        const int x = xForSample (sample);
        const bool labelled = barIndex % labelEvery == 0;
        const bool major = barIndex % std::max (4, labelEvery) == 0;

        if (! labelled && barPixels < 6.0)
            continue;

        laneLine (x, theme::text.withAlpha (major ? 0.22f : 0.13f));

        if (labelled && laneDamage.intersects (juce::Rectangle<int> (x + 4, ruler.getY() + 1, 34, markerRowTop - 2)))
        {
            g.setColour (major ? theme::text : theme::text.withAlpha (0.7f));
            g.setFont (theme::font (11.0f, major));
            g.drawText (juce::String (barIndex + 1),
                        x + 4, ruler.getY() + 1, 34, markerRowTop - 2,
                        juce::Justification::centredLeft, false);
        }

        // Bar ticks run down through all three ruler rows.
        g.setColour (theme::gridLine);
        g.drawVerticalLine (x, (float) (ruler.getY() + markerRowTop - 6),
                            (float) ruler.getBottom());
    }

    // --------------------------------------------------------------- markers
    // Markers live on the ruler only: they are navigation, not audio, so they
    // never tint the lanes. The name sits on the ruler's second text row so it
    // cannot collide with the bar numbers.
    // Row backgrounds: the loop strip is a slightly darker track of its own.
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRect (grid.getX(), ruler.getY() + loopRowTop, grid.getWidth(), rulerHeight - loopRowTop);
    g.setColour (theme::panelBorder);
    g.drawHorizontalLine (ruler.getY() + markerRowTop, (float) grid.getX(), (float) grid.getRight());
    g.drawHorizontalLine (ruler.getY() + loopRowTop, (float) grid.getX(), (float) grid.getRight());

    for (const auto& marker : project_->markers())
    {
        // A marker being dragged is drawn at its preview position.
        const auto sample = ruler_.mode == RulerDrag::marker && ruler_.marker == marker.id
                                ? ruler_.markerSample : marker.sample;
        const int x = xForSample (sample);

        if (x < grid.getX() || x > grid.getRight())
            continue;

        const int rowTop = ruler.getY() + markerRowTop;
        const int rowBottom = ruler.getY() + loopRowTop;

        // The flag and its name, then the line.
        if (! laneDamage.intersects (juce::Rectangle<int> (x, rowTop, 151, rowBottom - rowTop))
            && ! laneDamage.intersects (juce::Rectangle<int> (x, rowBottom, 1, grid.getBottom() - rowBottom)))
            continue;

        // A thin line down through the lanes keeps sections visible.
        g.setColour (theme::text.withAlpha (0.18f));
        g.drawVerticalLine (x, (float) rowBottom, (float) grid.getBottom());

        juce::Path flag;
        flag.addTriangle ((float) x, (float) rowTop + 2.0f,
                          (float) x + 8.0f, (float) rowTop + 6.5f,
                          (float) x, (float) rowBottom - 3.0f);
        g.setColour (theme::accentBright);
        g.fillPath (flag);
        g.drawVerticalLine (x, (float) rowTop + 1.0f, (float) rowBottom);

        g.setColour (theme::text);
        g.setFont (theme::font (10.0f, true));
        g.drawText (juce::String::fromUTF8 (marker.name.c_str()).substring (0, 24),
                    x + 10, rowTop, std::clamp (grid.getRight() - x - 10, 30, 140),
                    loopRowTop - markerRowTop, juce::Justification::centredLeft, true);
    }

    if (trackCount == 0)
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (13.0f));
        g.drawText (TRANS ("EMPTY ARRANGEMENT"), grid, juce::Justification::centred);
        g.restoreState();
        return;
    }

    // -------------------------------------------------------- transport loop
    // A brace in the loop strip: coloured when on, grey when off (still
    // there to switch on). The lanes get a light tint only while it is on.
    if (loopEnd_ > loopStart_)
    {
        const int loopX1 = xForSample (loopStart_);
        const int loopX2 = xForSample (loopEnd_);
        const int leftX = std::clamp (loopX1, grid.getX(), grid.getRight());
        const int rightX = std::clamp (loopX2, grid.getX(), grid.getRight());

        if (rightX > leftX)
        {
            const auto colour = loopEnabled_ ? theme::accent : theme::textMuted;

            if (loopEnabled_)
            {
                g.setColour (theme::accent.withAlpha (0.06f));
                g.fillRect (leftX, grid.getY(), rightX - leftX, grid.getHeight());
                g.setColour (theme::accent.withAlpha (0.45f));
                g.drawVerticalLine (leftX, (float) grid.getY(), (float) grid.getBottom());
                g.drawVerticalLine (rightX, (float) grid.getY(), (float) grid.getBottom());
            }

            const auto brace = juce::Rectangle<float> ((float) leftX, (float) (ruler.getY() + loopRowTop + 3),
                                                       (float) (rightX - leftX),
                                                       (float) (rulerHeight - loopRowTop - 6));
            g.setColour (colour.withAlpha (loopEnabled_ ? 0.85f : 0.35f));
            g.fillRoundedRectangle (brace, 2.0f);

            if (brace.getWidth() > 44.0f)
            {
                g.setColour (loopEnabled_ ? juce::Colours::black.withAlpha (0.8f) : theme::text);
                g.setFont (theme::font (9.0f, true));
                g.drawText (loopEnabled_ ? TRANS ("LOOP") : TRANS ("LOOP OFF"), brace.reduced (6.0f, 0.0f),
                            juce::Justification::centredLeft, false);
            }
        }
    }

    // ----------------------------------------------------------------- clips
    // Clips, previews and envelopes stay inside the grid (the rows scroll).
    g.saveState();
    g.reduceClipRegion (grid);

    for (int row = firstRow; row < lastRow; ++row)
    {
        const int track = rows_[(std::size_t) row].track;

        if (track >= trackCount)
            continue;

        const auto& projectTrack = tracks[(std::size_t) track];
        const auto colour = theme::trackColour (track);

        if (projectTrack.kind == model::TrackKind::group)
        {
            paintGroupSummary (g, track);
            continue;
        }

        // An empty lane says how to fill it, until the first clip arrives.
        if (projectTrack.clipOrder.empty() && projectTrack.kind == model::TrackKind::normal)
        {
            const auto hintArea = laneRect (track).reduced (12, 0);

            if (hintArea.intersects (laneDamage))
            {
                g.setColour (theme::textMuted);
                g.setFont (theme::font (10.5f));
                g.drawText (projectTrack.audioTrack
                                ? TRANS ("Drop audio files here, or arm the track and press Rec")
                                : projectTrack.instrument.empty()
                                      ? TRANS ("Drag an instrument here from the browser, then double-click to add a clip")
                                      : TRANS ("Double-click to add a clip, or arm the track and press Rec"),
                            hintArea, juce::Justification::centredLeft, true);
            }

            continue;
        }

        for (const auto clipId : projectTrack.clipOrder)
        {
            const auto* clip = project_->findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto box = clipBounds (clip->placement, track);

            if (box.getWidth() < 2 || ! box.intersects (laneDamage))
                continue;

            const bool active = track < (int) activeClips_.size()
                             && activeClips_[(std::size_t) track] == clip->id;
            const bool selected = selectedClip_ == clip->id;
            const bool dragging = drag_.clip == clip->id;

            // Ableton-style clip: one opaque block, a brighter header band and
            // a slightly darker body. The lane behind must never show through -
            // a half-transparent clip reads as a divider, not as an object.
            constexpr float corner = 2.5f;
            const auto clipRect = box.toFloat();
            const auto headerHeight = std::min (14.0f, clipRect.getHeight() * 0.42f);
            const auto header = clipRect.withHeight (headerHeight);

            // Ink contrast: track colours are mid-tone, so the text flips
            // between near-black and near-white instead of assuming a theme.
            const bool darkInk = colour.getPerceivedBrightness() > 0.55f;
            const auto ink = darkInk ? juce::Colours::black.withAlpha (0.78f)
                                     : juce::Colours::white.withAlpha (0.88f);

            const auto bodyFill = dragging ? colour.withAlpha (0.45f)
                                          : active ? colour.brighter (0.08f)
                                                   : colour.darker (0.12f);
            g.setColour (bodyFill);
            g.fillRoundedRectangle (clipRect, corner);

            if (! dragging)
            {
                juce::Path headerPath;
                headerPath.addRoundedRectangle (header.getX(), header.getY(),
                                                header.getWidth(), header.getHeight(),
                                                corner, corner, true, true, false, false);
                g.setColour (active ? colour.brighter (0.18f) : colour);
                g.fillPath (headerPath);
            }

            g.setColour (dragging ? colour.withAlpha (0.7f)
                                  : active ? theme::accentBright
                                           : colour.darker (0.45f));
            g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 2.5f,
                                    active ? 1.6f : 1.0f);

            if (selected)
            {
                g.setColour (theme::text.withAlpha (0.85f));
                g.drawRoundedRectangle (box.toFloat().reduced (2.0f), 2.0f, 1.0f);
            }

            // Audio clip: waveform from the pool's peak overview. The body
            // is a filled envelope below the header band, not one hard line
            // per pixel: a constant tone then reads as a solid, rounded band
            // instead of a row of seams, and the clip name stays clean.
            if (clip->content.kind == model::ContentKind::Audio && audioPeaks)
            {
                const auto* leftPeaks = audioPeaks (clip->content.id, false);
                const auto* rightPeaks = audioPeaks (clip->content.id, true);

                if (leftPeaks != nullptr && ! leftPeaks->empty() && audioSamplesPerPeak > 0)
                {
                    const auto body = box.withTrimmedTop ((int) headerHeight);

                    const int bandLeft = std::max (box.getX() + 2, grid.getX());
                    const int bandRight = std::min (box.getRight() - 2, grid.getRight());

                    if (body.getHeight() >= 8 && bandRight - bandLeft >= 2)
                    {
                        const bool stereo = rightPeaks != nullptr && ! rightPeaks->empty()
                                            && rightPeaks->size() == leftPeaks->size();
                        const int topHeight = (body.getHeight() - 1) / 2;

                        // Column -> timeline sample -> content sample -> peak.
                        const auto peakAt = [&] (const std::vector<float>& peaks, int x)
                        {
                            const double t = (double) viewStart_ + (double) (x - grid.getX()) * samplesPerPixel_;
                            const double content = (double) clip->placement.offset + (t - (double) clip->placement.start);
                            const auto first = (std::int64_t) std::floor (content / audioSamplesPerPeak);
                            const auto last = (std::int64_t) std::floor ((content + samplesPerPixel_) / audioSamplesPerPeak);
                            float peak = 0.0f;

                            for (auto i = std::max<std::int64_t> (0, first);
                                 i <= last && i < (std::int64_t) peaks.size(); ++i)
                                peak = std::max (peak, peaks[(std::size_t) i]);

                            return std::clamp (peak, 0.0f, 1.0f);
                        };

                        const auto drawEnvelope = [&] (juce::Graphics& target,
                                                       const std::vector<float>& peaks,
                                                       juce::Rectangle<int> band,
                                                       int xFrom, int xTo)
                        {
                            if (band.getHeight() < 4 || xTo - xFrom < 2)
                                return;


                            const float mid = (float) band.getCentreY();
                            const float half = (float) band.getHeight() * 0.46f;
                            juce::Path envelope;
                            envelope.startNewSubPath ((float) xFrom, mid - peakAt (peaks, xFrom) * half);

                            for (int x = xFrom + 1; x < xTo; ++x)
                                envelope.lineTo ((float) x, mid - peakAt (peaks, x) * half);

                            for (int x = xTo - 1; x >= xFrom; --x)
                                envelope.lineTo ((float) x, mid + peakAt (peaks, x) * half);

                            envelope.closeSubPath();

                            target.setColour (ink.withAlpha (0.58f));
                            target.fillPath (envelope);
                            target.setColour (ink.withAlpha (0.82f));
                            target.strokePath (envelope, juce::PathStrokeType (0.8f,
                                                                               juce::PathStrokeType::curved,
                                                                               juce::PathStrokeType::rounded));
                        };

                        const auto drawWaveforms = [&] (juce::Graphics& target, int xFrom, int xTo)
                        {
                            if (stereo && body.getHeight() >= 16)
                            {
                                drawEnvelope (target, *leftPeaks, body.withHeight (topHeight), xFrom, xTo);
                                drawEnvelope (target, *rightPeaks, body.withTrimmedTop (topHeight + 1), xFrom, xTo);

                                target.setColour (ink.withAlpha (0.26f));
                                target.drawHorizontalLine (body.getCentreY(), (float) xFrom, (float) xTo);
                            }
                            else
                            {
                                drawEnvelope (target, *leftPeaks, body, xFrom, xTo);

                                target.setColour (ink.withAlpha (0.22f));
                                target.drawHorizontalLine (body.getCentreY(), (float) xFrom, (float) xTo);
                            }
                        };

                        if (selected || dragging)
                        {
                            const int left = std::max (bandLeft, laneDamage.getX() - 3);
                            const int right = std::min (bandRight, laneDamage.getRight() + 3);

                            if (right - left >= 2)
                                drawWaveforms (g, left, right);
                        }
                        else
                        {
                            const int rasterLeft = std::max (box.getX() + 1, grid.getX());
                            const int rasterRight = std::min (box.getRight() - 1, grid.getRight());
                            const int rasterTop = body.getY() - 1;
                            const int rasterBottom = box.getBottom() - 1;

                            const juce::Rectangle<int> rasterArea (rasterLeft, rasterTop,
                                                                   rasterRight - rasterLeft,
                                                                   rasterBottom - rasterTop);

                            const auto peaksHash = hashPeaks (leftPeaks, rightPeaks);

                            WaveBand wanted;
                            wanted.clip = clip->id;
                            wanted.area = rasterArea;
                            wanted.project = project_;
                            wanted.leftPeaks = leftPeaks->data();
                            wanted.leftPeakCount = leftPeaks->size();
                            wanted.rightPeaks = rightPeaks ? rightPeaks->data() : nullptr;
                            wanted.rightPeakCount = rightPeaks ? rightPeaks->size() : 0;
                            wanted.peaksHash = peaksHash;
                            wanted.samplesPerPixel = samplesPerPixel_;
                            wanted.viewStart = viewStart_;
                            wanted.gridX = grid.getX();
                            wanted.samplesPerPeak = audioSamplesPerPeak;
                            wanted.ink = ink.getARGB();
                            wanted.body = bodyFill.getARGB();
                            wanted.placementStart = clip->placement.start;
                            wanted.placementLength = clip->placement.length;
                            wanted.placementOffset = clip->placement.offset;

                            const auto* cached = findWaveBand (wanted);

                            if (cached == nullptr)
                            {
                                wanted.image = juce::Image (juce::Image::RGB,
                                                            rasterArea.getWidth(),
                                                            rasterArea.getHeight(),
                                                            false, juce::SoftwareImageType());
                                {
                                    juce::Graphics raster (wanted.image);
                                    raster.setColour (bodyFill);
                                    raster.fillAll();
                                    raster.setColour (active ? colour.brighter (0.18f) : colour);
                                    raster.fillRect (0, 0, rasterArea.getWidth(), 1);









                                    raster.setOrigin (-rasterLeft, -rasterTop);
                                    raster.setColour (dragging ? colour.withAlpha (0.7f)
                                                               : active ? theme::accentBright
                                                                        : colour.darker (0.45f));
                                    raster.drawRoundedRectangle (box.toFloat().reduced (0.5f), 2.5f,
                                                                 active ? 1.6f : 1.0f);
                                    if (selected)
                                    {
                                        raster.setColour (theme::text.withAlpha (0.85f));
                                        raster.drawRoundedRectangle (box.toFloat().reduced (2.0f), 2.0f, 1.0f);
                                    }
                                    drawWaveforms (raster, bandLeft, bandRight);
                                }

                                storeWaveBand (std::move (wanted));
                                cached = findWaveBand (wanted);
                            }

                            if (cached != nullptr)
                            {

                                g.saveState();
                                g.reduceClipRegion (rasterArea.getIntersection (laneDamage));




                                g.drawImageAt (*cached, rasterLeft, rasterTop);
                                g.restoreState();
                            }
                        }
                    }
                }
            }

            // Pattern clip: its notes, as they play. Pitch runs bottom to top
            // over at least an octave, so one repeated note reads as a line in
            // the middle rather than a block, and an empty clip stays blank.
            if (const auto* pattern = clipPattern (*project_, *clip);
                pattern != nullptr && samplesPerPixel_ > 0.0)
            {
                const auto body = box.withTrimmedTop ((int) headerHeight).reduced (0, 2);
                const auto spb = samplesPerBeat();
                const auto range = clipPitchRange (*pattern, *clip, spb);

                if (range.valid && body.getHeight() >= 4 && spb > 0.0)
                {
                    // The damaged columns, plus a note's 1.5 px minimum width:
                    // a short note just outside can still reach into them.
                    const int firstColumn = std::max (grid.getX(), laneDamage.getX() - 4);
                    const int lastColumn = std::min (grid.getRight(), laneDamage.getRight() + 4);
                    const auto from = viewStart_ + (std::int64_t) std::floor ((double) (firstColumn - grid.getX()) * samplesPerPixel_);
                    const auto to = viewStart_ + (std::int64_t) std::ceil ((double) (lastColumn - grid.getX()) * samplesPerPixel_);

                    // Bounds a paint on a huge, tightly repeating pattern.
                    constexpr std::size_t maxDrawnNotes = 20000;
                    const int rows = std::max (12, range.high - range.low + 1);
                    const int below = range.low - (rows - (range.high - range.low + 1)) / 2;
                    const float pitchRow = (float) body.getHeight() / (float) rows;
                    const float noteHeight = std::clamp (pitchRow - 0.5f, 1.5f, 6.0f);
                    const float visibleLeft = (float) std::max (box.getX(), grid.getX());
                    const float visibleRight = (float) std::min (box.getRight(), grid.getRight());
                    const auto toX = [&] (std::int64_t sample)
                    {
                        return (float) grid.getX() + (float) ((double) (sample - viewStart_) / samplesPerPixel_);
                    };

                    juce::RectangleList<float> bars;

                    for (const auto& note : clipNoteSpans (*pattern, *clip, spb, from, to, maxDrawnNotes))
                    {
                        const float left = std::max (visibleLeft, toX (note.start));
                        const float right = std::min (visibleRight, std::max (left + 1.5f, toX (note.end)));

                        if (right <= left)
                            continue;

                        const float y = (float) body.getBottom()
                                      - (float) (note.pitch - below + 1) * pitchRow
                                      + (pitchRow - noteHeight) * 0.5f;
                        bars.addWithoutMerging ({ left, y, right - left, noteHeight });
                    }

                    g.setColour (ink.withAlpha (0.82f));
                    g.fillRectList (bars);
                }
            }

            if (clip->content.kind == model::ContentKind::Audio && samplesPerPixel_ > 0.0)
            {
                const auto mix = drag_.clip == clip->id ? drag_.previewMix : clip->mix;
                const bool fadeDrag = drag_.clip == clip->id
                                      && (drag_.mode == DragMode::fadeIn
                                          || drag_.mode == DragMode::fadeOut);
                const bool showFades = fadeDrag || (drag_.clip == 0 && hoverClip_ == clip->id);

                if (showFades)
                {
                    const float top = (float) box.getY();
                    const float bottom = (float) box.getBottom();
                    const float inX = (float) box.getX() + (float) ((double) mix.fadeIn / samplesPerPixel_);
                    const float outX = (float) box.getRight() - (float) ((double) mix.fadeOut / samplesPerPixel_);

                    // Shade what the fades remove; the slope is the fade line.
                    juce::Path shade;
                    shade.addTriangle ((float) box.getX(), top, inX, top, (float) box.getX(), bottom);
                    shade.addTriangle ((float) box.getRight(), top, outX, top, (float) box.getRight(), bottom);
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillPath (shade);

                    g.setColour (theme::text.withAlpha (0.8f));
                    g.drawLine ((float) box.getX(), bottom, inX, top, 1.0f);
                    g.drawLine (outX, top, (float) box.getRight(), bottom, 1.0f);
                    g.fillRect (inX - 3.0f, top, 6.0f, 6.0f);
                    g.fillRect (outX - 3.0f, top, 6.0f, 6.0f);
                }

                if (std::abs (mix.gainDb) > 1.0e-3 && box.getWidth() >= 70)
                {
                    g.setColour (ink);
                    g.setFont (theme::font (9.5f, true));
                    g.drawText (juce::String (mix.gainDb, 1) + " dB",
                                box.reduced (8, 3).removeFromBottom (12),
                                juce::Justification::bottomRight, false);
                }
            }

            if (box.getWidth() >= 34)
            {
                // A pattern clip has no name of its own; the track says what it
                // plays, where a row of "CLIP" says nothing.
                auto text = juce::String::fromUTF8 (projectTrack.name.c_str());

                if (clip->content.kind == model::ContentKind::Audio)
                    text = audioName ? audioName (clip->content.id) : TRANS ("AUDIO");


                g.setColour (ink);
                g.setFont (theme::font (10.5f, true));
                g.drawText (text, header.reduced (7.0f, 0.0f)
                                     .withTrimmedTop (1.0f),
                            juce::Justification::centredLeft, true);
            }
        }
    }

    // --------------------------------------------------------------- preview
    if (drag_.clip != 0
        && (drag_.preview != drag_.original || drag_.targetTrack != drag_.track))
    {
        const auto box = clipBounds (drag_.preview, drag_.targetTrack);
        const auto previewColour = drag_.valid
            ? theme::accentBright
            : juce::Colours::red.brighter (0.35f);

        g.setColour (previewColour.withAlpha (0.16f));
        g.fillRoundedRectangle (box.toFloat(), 4.0f);

        // What the drop takes from its neighbours (ADR 0051): clipsCutByPlacement
        // is the same function the commit runs, so this shading is the result,
        // not an approximation of it. A clip that goes entirely is darker than
        // one that only loses an edge; a dashed line marks each new cut.
        if (drag_.valid && drag_.targetTrack >= 0 && drag_.targetTrack < trackCount)
        {
            static constexpr float dashes[] = { 4.0f, 3.0f };

            for (const auto& cut : clipsCutByPlacement (*project_, drag_.clip,
                                                        drag_.targetTrack, drag_.preview))
            {
                const auto lost = clipBounds ({ cut.from, cut.to - cut.from },
                                             drag_.targetTrack);

                if (lost.isEmpty())
                    continue;

                g.setColour (juce::Colours::black.withAlpha (cut.removed ? 0.62f : 0.45f));
                g.fillRect (lost);

                g.setColour (theme::accentBright.withAlpha (0.9f));

                const auto cutLine = [&] (std::int64_t sample)
                {
                    const auto x = (float) xForSample (sample);
                    g.drawDashedLine ({ x, (float) lost.getY(), x, (float) lost.getBottom() },
                                      dashes, 2, 1.4f);
                };

                const auto* neighbour = project_->findClip (cut.clip);

                if (neighbour == nullptr)
                    continue;

                if (cut.from > neighbour->placement.start)
                    cutLine (cut.from);

                if (cut.to < neighbour->placement.start + neighbour->placement.length)
                    cutLine (cut.to);
            }
        }

        g.setColour (previewColour.withAlpha (0.95f));
        g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 4.0f, 2.0f);

        if (box.getWidth() >= 64)
        {
            juce::String label = drag_.mode == DragMode::move ? "MOVE" : "TRIM";

            if (! drag_.valid)
                label += "  ·  BLOCKED"_u;

            g.setColour (previewColour);
            g.setFont (theme::font (10.0f, true));
            g.drawText (label, box.reduced (8, 0),
                        juce::Justification::centredLeft, true);
        }
    }

    // ------------------------------------------------------------ file drop
    if (dropTrack_ >= 0 && dropTrack_ < trackCount && bar > 0.0)
    {
        const auto box = clipBounds ({ dropStart_, (std::int64_t) std::llround (bar) }, dropTrack_);
        g.setColour (theme::accentBright.withAlpha (0.18f));
        g.fillRoundedRectangle (box.toFloat(), 4.0f);
        g.setColour (theme::accentBright);
        g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 4.0f, 2.0f);
        g.setFont (theme::font (10.0f, true));
        g.drawText (TRANS ("DROP"), box.reduced (8, 0), juce::Justification::centredLeft, true);
    }



    // ------------------------------------------------------------ automation
    for (int row = firstRow; row < lastRow; ++row)
    {
        const int track = rows_[(std::size_t) row].track;

        if (track >= trackCount)
            continue;

        const auto lane = laneRect (track);

        if (! lane.intersects (laneDamage))
            continue;

        paintAutomationLane (g, lane, track, laneDamage);
    }

    g.restoreState();   // the grid clip of the lane content

    // The master's lane (ADR 0124), over the pinned master row.
    if (const auto lane = laneRect (masterRow); ! lane.isEmpty() && lane.intersects (laneDamage))
    {
        g.saveState();
        g.reduceClipRegion (lane);
        paintAutomationLane (g, lane, masterRow, laneDamage);
        g.restoreState();
    }

    // -------------------------------------------------------- time selection
    // A range picked by dragging a clip body or an empty lane. It tints the
    // lanes (clips included) so the selection reads as time, not as a clip.
    if (hasTimeSelection())
    {
        const int x1 = std::clamp (xForSample (timeSelectionStart()), grid.getX(), grid.getRight());
        const int x2 = std::clamp (xForSample (timeSelectionEnd()), grid.getX(), grid.getRight());

        if (x2 > x1)
        {
            // Only the lanes the drag crossed: the band shows what Delete cuts.
            const auto firstTrack = std::min (selectionTrackAnchor_, selectionTrackCurrent_);
            const auto lastTrack = std::max (selectionTrackAnchor_, selectionTrackCurrent_);
            int top = grid.getBottom();
            int bottom = grid.getY();

            for (int track = firstTrack; track >= 0 && track <= lastTrack; ++track)
                if (const int y = rowTop (track); y != hiddenRow)
                {
                    top = std::min (top, y);
                    bottom = std::max (bottom, y + rowHeight());
                }

            top = std::max (top, grid.getY());
            bottom = std::min (bottom, grid.getBottom());

            g.setColour (theme::accent.withAlpha (0.2f));
            g.fillRect (x1, top, x2 - x1, std::max (0, bottom - top));
            g.setColour (theme::accent.withAlpha (0.8f));
            g.drawVerticalLine (x1, (float) top, (float) bottom);
            g.drawVerticalLine (x2, (float) top, (float) bottom);

            // Grab tabs at the edges (ADR 0081): the range says where its
            // handles are instead of hiding them behind the cursor shape.
            constexpr int tabHeight = 9;
            constexpr int tabWidth = 3;

            g.setColour (theme::accent);
            g.fillRect (x1 - tabWidth / 2, top + 3, tabWidth, tabHeight);
            g.fillRect (x2 - tabWidth / 2, top + 3, tabWidth, tabHeight);
            g.fillRect (x1 - tabWidth / 2, bottom - tabHeight - 3, tabWidth, tabHeight);
            g.fillRect (x2 - tabWidth / 2, bottom - tabHeight - 3, tabWidth, tabHeight);
        }
    }

    // -------------------------------------------------------------- playhead
    {
        const int playheadX = xForSample (playhead_);
        g.setColour (theme::accent);
        g.fillRect ((float) playheadX, (float) grid.getY(), 1.6f,
                    (float) (master.getBottom() - grid.getY()));

        juce::Path marker;
        marker.addTriangle ((float) playheadX - 5.0f, (float) (ruler.getY() + markerRowTop) - 8.0f,
                            (float) playheadX + 5.0f, (float) (ruler.getY() + markerRowTop) - 8.0f,
                            (float) playheadX, (float) (ruler.getY() + markerRowTop));
        g.fillPath (marker);
    }

    g.restoreState();

    // --------------------------------------------------------------- headers
    // Live-style rows (ADR 0067): a flat header flush with its lane, the
    // colour strip on the left edge, the name on a bar in the track colour
    // and activator / solo / arm at the right of the title row.
    g.saveState();
    g.reduceClipRegion (0, grid.getY(), labelWidth, grid.getHeight());

    // While playing this is the column of track meters: everything else in a
    // header stays out of it, so a moving meter does not redraw names and knobs.
    const auto headerDamage = g.getClipBounds().expanded (2);

    for (int row = firstRow; row < lastRow; ++row)
    {
        const auto& rowInfo = rows_[(std::size_t) row];
        const int track = rowInfo.track;

        if (track >= trackCount)
            continue;

        const auto header = headerBounds (track);

        if (! header.withWidth (labelWidth).withHeight (laneHeight).intersects (headerDamage))
            continue;

        const auto& projectTrack = tracks[(std::size_t) track];
        const auto colour = theme::trackColour (track);
        const bool selected = trackIsSelected (track);
        const bool isGroup = projectTrack.kind == model::TrackKind::group;

        g.setColour (selected ? theme::controlFill.brighter (0.32f)
                              : theme::controlFill.brighter (isGroup ? 0.04f : 0.14f));
        g.fillRect (header);

        // Header rows share the lane seam, so a track reads as one row.
        g.setColour (theme::panelBorder.brighter (0.35f));
        g.fillRect (0, header.getBottom(), labelWidth, laneGap);

        g.setColour (colour);
        g.fillRect (header.getX(), header.getY(), 4, header.getHeight());

        // One faint guide per nesting level, under the parent's triangle.
        g.setColour (theme::text.withAlpha (0.12f));

        for (int level = 0; level < std::min (rowInfo.depth, maxIndentDepth); ++level)
            g.fillRect (headerIndent + level * indentStep + 6, header.getY(), 1, header.getHeight());

        const auto routing = headerRouting (track);

        if (routing.title.isEmpty())
            continue;

        if (routing.fold.intersects (headerDamage))
        {
            // Open: pointing down; folded: pointing right (Live's triangle).
            const auto c = routing.fold.toFloat().getCentre();
            juce::Path triangle;

            if (rowInfo.folded)
                triangle.addTriangle (c.x - 2.5f, c.y - 4.5f, c.x - 2.5f, c.y + 4.5f, c.x + 4.0f, c.y);
            else
                triangle.addTriangle (c.x - 4.5f, c.y - 2.5f, c.x + 4.5f, c.y - 2.5f, c.x, c.y + 4.0f);

            g.setColour (theme::text.withAlpha (0.9f));
            g.fillPath (triangle);
        }

        // Name bar in the track colour; names as typed, not upper-cased.
        if (routing.title.intersects (headerDamage))
        {
            const auto nameBar = selected ? colour.brighter (0.12f) : colour.darker (0.2f);
            g.setColour (nameBar);
            g.fillRoundedRectangle (routing.title.toFloat(), 2.0f);
            g.setColour (nameBar.getPerceivedBrightness() > 0.5f ? juce::Colours::black.withAlpha (0.86f)
                                                                 : juce::Colours::white.withAlpha (0.94f));
            g.setFont (theme::font (11.0f, true));
            auto nameArea = routing.title.reduced (6, 0);

            // Frozen (ADR 0125): a cold tag at the end of the name bar.
            if (projectTrack.freeze.has_value())
            {
                const auto tag = TRANS ("FROZEN");
                const auto tagFont = theme::font (8.5f, true);
                const int tagWidth = juce::jmin (nameArea.getWidth() / 2,
                                                 juce::GlyphArrangement::getStringWidthInt (tagFont, tag) + 8);
                const auto tagArea = nameArea.removeFromRight (tagWidth).reduced (0, 3);
                g.setColour (theme::soloBlue);
                g.fillRoundedRectangle (tagArea.toFloat(), 2.0f);
                g.setColour (juce::Colours::black.withAlpha (0.86f));
                g.setFont (tagFont);
                g.drawText (tag, tagArea, juce::Justification::centred, true);
                nameArea.removeFromRight (4);
                g.setColour (nameBar.getPerceivedBrightness() > 0.5f ? juce::Colours::black.withAlpha (0.86f)
                                                                     : juce::Colours::white.withAlpha (0.94f));
                g.setFont (theme::font (11.0f, true));
            }

            g.drawText (juce::String::fromUTF8 (projectTrack.name.c_str()),
                        nameArea, juce::Justification::centredLeft, true);
        }

        if (routing.activator.intersects (headerDamage))
            paintChip (g, routing.activator, juce::String (numberOfTrack_[(std::size_t) track]),
                       ! projectTrack.mute, theme::accent);

        if (routing.solo.intersects (headerDamage))
            paintChip (g, routing.solo, "S", projectTrack.solo, theme::soloBlue);

        if (routing.arm.intersects (headerDamage))
        {
            const bool armed = std::find (armedTracks_.begin(), armedTracks_.end(),
                                          projectTrack.id) != armedTracks_.end();
            paintChip (g, routing.arm, {}, armed, theme::recRed);

            const auto dot = routing.arm.toFloat().withSizeKeepingCentre (8.0f, 8.0f);
            g.setColour (armed ? juce::Colours::black.withAlpha (0.8f) : theme::text.withAlpha (0.75f));

            if (armed)
                g.fillEllipse (dot);
            else
                g.drawEllipse (dot.reduced (0.5f), 1.3f);
        }

        // Per-track stereo meter (ADR 0097), far right of the header: two thin
        // vertical bars plus a peak-hold line. The values are post-fader and
        // already decayed by the window timer.
        if (routing.meter.intersects (headerDamage))
        {
            const float levelL = trackLevel != nullptr
                                     ? std::clamp (trackLevel (track, false), 0.0f, 1.0f) : 0.0f;
            const float levelR = trackLevel != nullptr
                                     ? std::clamp (trackLevel (track, true), 0.0f, 1.0f) : 0.0f;
            const float holdL = trackHold != nullptr
                                    ? std::clamp (trackHold (track, false), 0.0f, 1.0f) : 0.0f;
            const float holdR = trackHold != nullptr
                                    ? std::clamp (trackHold (track, true), 0.0f, 1.0f) : 0.0f;

            g.setColour (theme::controlFill.darker (0.45f));
            g.fillRoundedRectangle (routing.meter.toFloat(), 1.5f);

            auto meterArea = routing.meter;
            auto leftBar = meterArea.removeFromLeft (4);
            auto rightBar = meterArea.removeFromRight (4);

            const auto drawBar = [&] (juce::Rectangle<int> bar, float level, float hold)
            {
                const int filled = (int) std::lround ((double) bar.getHeight() * level);

                if (filled > 0)
                {
                    g.setColour (level >= 0.99f ? theme::recRed : theme::accentBright);
                    g.fillRect (bar.withTop (bar.getBottom() - filled));
                }

                if (hold > level + 0.002f)
                {
                    const int y = bar.getBottom()
                                - (int) std::lround ((double) bar.getHeight() * hold);
                    g.setColour (hold >= 0.99f ? theme::recRed : theme::text.withAlpha (0.9f));
                    g.fillRect (bar.getX(), juce::jlimit (bar.getY(), bar.getBottom() - 1, y),
                                bar.getWidth(), 1);
                }
            };

            drawBar (leftBar, levelL, holdL);
            drawBar (rightBar, levelR, holdR);
        }

        if (routing.instrument.intersects (headerDamage))
        {
            // Groups and returns carry no instrument (ADR 0047); naming the
            // kind is more use than "NO INSTRUMENT" on a bus.
            const juce::String kindText = projectTrack.kind == model::TrackKind::group
                                              ? TRANS ("Group")
                                              : projectTrack.kind == model::TrackKind::returnTrack
                                                    ? TRANS ("Return")
                                                    : projectTrack.audioTrack
                                                          ? TRANS ("Audio track")
                                                    : projectTrack.instrument.empty()
                                                          ? TRANS ("No instrument")
                                                          : (instrumentName != nullptr
                                                                 ? instrumentName (projectTrack.instrument)
                                                                 : juce::String (projectTrack.instrument));

            // Insert effects are managed from the track menu; the badge makes
            // the chain visible without opening it (ADR 0041).
            juce::String lowerText;

            if (! projectTrack.inserts.empty())
                lowerText = juce::String ((int) projectTrack.inserts.size())
                            + (projectTrack.inserts.size() == 1 ? " effect" : " effects");

            // A track called after its instrument does not need the name twice.
            const auto trackName = juce::String::fromUTF8 (projectTrack.name.c_str());

            if (kindText.isNotEmpty() && ! kindText.equalsIgnoreCase (trackName))
                lowerText += (lowerText.isEmpty() ? juce::String() : "  ·  ") + kindText;

            if (lowerText.isNotEmpty())
            {
                g.setColour (theme::textMuted);
                g.setFont (theme::font (9.5f));
                g.drawText (lowerText, routing.instrument,
                            juce::Justification::centredLeft, true);
            }
        }

        if (routing.fader.intersects (headerDamage))
        {
            const auto faderBar = routing.fader.withTrimmedRight (faderTextWidth)
                                 .withSizeKeepingCentre (routing.fader.getWidth() - faderTextWidth, 6).toFloat();
            const double db = faderTrack_ == track ? faderDb_ : projectTrack.gainDb;
            const float knobX = faderBar.getX() + (float) (std::clamp ((db + 60.0) / 66.0, 0.0, 1.0) * faderBar.getWidth());

            g.setColour (theme::textMuted.withAlpha (0.28f));
            g.fillRoundedRectangle (faderBar, 3.0f);
            g.setColour (theme::accent.withAlpha (0.55f));
            g.fillRoundedRectangle (faderBar.withRight (knobX), 3.0f);
            g.setColour (theme::text);
            g.fillEllipse (knobX - 4.0f, faderBar.getCentreY() - 4.0f, 8.0f, 8.0f);
            g.setColour (theme::textMuted);
            g.setFont (theme::font (9.5f));
            g.drawText (juce::String (db, 1) + " dB",
                        routing.fader.withLeft (routing.fader.getRight() - faderTextWidth + 4),
                        juce::Justification::centredLeft, false);
        }

        // OUT selector: the same route the mixer strip shows, reachable without
        // leaving the arrangement.
        if (routing.output.intersects (headerDamage))
        {
            g.setColour (theme::panelBorder);
            g.fillRoundedRectangle (routing.output.toFloat(), 2.0f);

            juce::String outputName = "Master"_u;

            if (projectTrack.output != 0)
                if (const auto* group = project_->findTrack (projectTrack.output))
                    outputName = juce::String::fromUTF8 (group->name.c_str());

            // The compact header shares the line with the send cells, so the
            // "OUT" caption is dropped rather than squeezed into an ellipsis.
            g.setColour (theme::text.withAlpha (0.8f));
            g.setFont (theme::font (8.5f));
            g.drawText (routing.output.getWidth() >= 62 ? TRANS ("Out  {name}").replace ("{name}", outputName) : outputName,

                        routing.output.reduced (4, 0),
                        juce::Justification::centredLeft, true);
        }

        // Sends: one cell per return, A/B/C/D like Ableton. The cell is a
        // horizontal slider; the live value while dragging comes from the
        // preview, the model is the truth otherwise.
        for (int s = 0; s < routing.sendCount; ++s)
        {
            const auto target = routing.targets[(std::size_t) s];
            auto cell = routing.sends[(std::size_t) s];

            if (! cell.intersects (headerDamage))
                continue;

            double gain = 0.0;

            if (sendDrag_.track == track && sendDrag_.target == target)
                gain = sendDrag_.gain;
            else
                for (const auto& send : projectTrack.sends)
                    if (send.target == target)
                        gain = send.gain;

            g.setColour (gain > 0.0 ? theme::accent.withAlpha (0.16f)
                                    : theme::controlFill.withAlpha (0.45f));
            g.fillRoundedRectangle (cell.toFloat(), 2.0f);

            auto textRow = cell.withTrimmedBottom (4).reduced (3, 0);

            g.setColour (theme::textMuted);
            g.setFont (theme::font (7.5f, true));
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + s)),
                        textRow, juce::Justification::centredLeft, false);

            g.setFont (theme::font (7.0f));
            g.drawText (sendGainLabel (gain), textRow,
                        juce::Justification::centredRight, true);

            auto sendBar = cell.removeFromBottom (2);
            g.setColour (theme::panelBorder);
            g.fillRect (sendBar);

            if (gain > 0.0)
            {
                g.setColour (theme::accent.withAlpha (0.8f));
                g.fillRect (sendBar.withWidth ((int) std::lround ((double) sendBar.getWidth()
                                                                  * sendBarFraction (gain))));
            }
        }
    }

    g.restoreState();   // the header column clip

    // -------------------------------------------------------- master channel
    // The last row, pinned under the scrolling lanes (ADR 0097). It is a real
    // channel row: header on the left, time lane on the right, the same seam
    // and grid as the tracks above. The timeline always shows where the mix
    // lands, without opening the mixer.
    {
        const auto header = masterHeader;
        const auto fader = masterFaderBounds();
        const double db = masterDrag_ ? masterDragDb_ : project_->masterGainDb();
        const int meterLeft = header.getRight() - meterWidth;

        // What moved in this row alone: the track meters above it are close
        // enough to the title and the fader to keep those dirty otherwise.
        g.saveState();
        g.reduceClipRegion (master.withWidth (labelWidth));
        const auto masterDamage = g.getClipBounds().expanded (2);
        g.restoreState();

        g.setColour (theme::controlFill.brighter (masterSelected_ ? 0.32f : 0.16f));
        g.fillRect (header);
        g.setColour (theme::panelBorder.brighter (0.35f));
        g.fillRect (header.getX(), header.getY(), labelWidth, laneGap);

        g.setColour (theme::accent);
        g.fillRect (header.getX(), header.getY(), 4, header.getHeight());

        // Title bar in the master colour, like a track's name bar.
        const auto title = juce::Rectangle<int> (header.getX() + 12, header.getY() + 2,
                                                 meterLeft - meterGap - (header.getX() + 12), 16);
        if (title.intersects (masterDamage))
        {
            g.setColour (theme::accent.darker (0.32f));
            g.fillRoundedRectangle (title.toFloat(), 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.94f));
            g.setFont (theme::font (10.5f, true));
            g.drawText (TRANS ("MASTER"), title.reduced (6, 0), juce::Justification::centredLeft);
        }

        // The bar with its knob overhanging both ends, and the dB text after it.
        if (fader.expanded (5).getUnion (juce::Rectangle<int> (fader.getRight() + 8, fader.getY() - 5, 48, 16))
                .intersects (masterDamage))
        {
            const double t = std::clamp ((db + 60.0) / 66.0, 0.0, 1.0);
            const int knobX = fader.getX() + (int) std::lround (t * (double) fader.getWidth());

            g.setColour (theme::textMuted.withAlpha (0.28f));
            g.fillRoundedRectangle (fader.toFloat(), 3.0f);

            if (knobX > fader.getX())
            {
                g.setColour (theme::accent.withAlpha (0.55f));
                g.fillRoundedRectangle (fader.toFloat().withWidth ((float) (knobX - fader.getX())), 3.0f);
            }

            g.setColour (theme::text);
            g.fillEllipse ((float) knobX - 5.0f, (float) fader.getCentreY() - 5.0f, 10.0f, 10.0f);
            g.setFont (theme::font (9.5f, true));
            g.drawText (juce::String (db, 1) + " dB",
                        fader.getRight() + 8, fader.getY() - 5, 48, 16,
                        juce::Justification::centredLeft);
        }

        // Post-master stereo peaks in the header's full height, the same
        // vertical L/R pair the track headers use. Values are already decayed
        // and clamped by the window timer.
        const float levelLeft = masterLevelLeft != nullptr
                                    ? std::clamp (masterLevelLeft(), 0.0f, 1.0f) : 0.0f;
        const float levelRight = masterLevelRight != nullptr
                                    ? std::clamp (masterLevelRight(), 0.0f, 1.0f) : 0.0f;
        const float holdLeft = masterHoldLeft != nullptr
                                    ? std::clamp (masterHoldLeft(), 0.0f, 1.0f) : 0.0f;
        const float holdRight = masterHoldRight != nullptr
                                    ? std::clamp (masterHoldRight(), 0.0f, 1.0f) : 0.0f;
        const auto meter = masterMeterBounds();

        g.setColour (theme::controlFill.darker (0.45f));
        g.fillRoundedRectangle (meter.toFloat(), 1.5f);

        auto meterArea = meter;
        auto leftBar = meterArea.removeFromLeft (4);
        auto rightBar = meterArea.removeFromRight (4);

        const auto drawBar = [&] (juce::Rectangle<int> bar, float level, float hold)
        {
            const int filled = (int) std::lround ((double) bar.getHeight() * level);

            if (filled > 0)
            {
                g.setColour (level >= 0.99f ? theme::recRed : theme::accentBright);
                g.fillRect (bar.withTop (bar.getBottom() - filled));
            }

            if (hold > level + 0.002f)
            {
                const int y = bar.getBottom()
                            - (int) std::lround ((double) bar.getHeight() * hold);
                g.setColour (hold >= 0.99f ? theme::recRed : theme::text.withAlpha (0.9f));
                g.fillRect (bar.getX(), juce::jlimit (bar.getY(), bar.getBottom() - 1, y),
                            bar.getWidth(), 1);
            }
        };

        drawBar (leftBar, levelLeft, holdLeft);
        drawBar (rightBar, levelRight, holdRight);
    }

    // Reorder feedback (ADR 0069): the dragged header is lifted and an accent
    // line spans the window where the track will land.
    if (headerDrag_.active && headerDrag_.track >= 0)
    {
        g.setColour (theme::accentBright.withAlpha (0.14f));
        g.fillRect (headerBounds (headerDrag_.track));

        g.setColour (theme::accentBright);
        g.fillRect (0, headerDrag_.lineY - 1, getWidth(), 2);
    }

    // The empty space under the last lane adds a track when something is
    // dropped on it, so it says so all the time - there is no "+" button to
    // find. While a drag hovers it, it brightens and changes its wording.
    // Drawn last: the track headers paint over the label column above.
    {
        const auto dropGrid = gridArea();
        const int hintLaneHeight = laneHeight;
        const int top = rowsBottom();
        const int height = dropGrid.getBottom() - top;

        g.reduceClipRegion (0, dropGrid.getY(), dropGrid.getRight(), dropGrid.getHeight());

        if (height > 26)
        {
            // One lane tall, not the whole strip: a tall timeline would leave
            // the caption floating in a huge empty rectangle. The drop target
            // itself stays the full strip (newTrackDropZone).
            // The right edge also stops short of the corner: the detail toggle
            // lives there and a dashed border running into it looks broken.
            const auto box = juce::Rectangle<int> (2, top + 2,
                                                  dropGrid.getRight() - 46,
                                                  juce::jmin (height - 4, hintLaneHeight))
                                 .reduced (2, 1);

            juce::Path outline;
            outline.addRoundedRectangle (box.toFloat(), 5.0f);
            juce::Path dashed;
            const float dashes[] { 6.0f, 4.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);

            if (dropNewTrack_)
            {
                g.setColour (theme::accentBright.withAlpha (0.10f));
                g.fillRoundedRectangle (box.toFloat(), 5.0f);
            }

            // panelBorder is a solid dark colour and vanishes as a 1 px dash
            // on the lane background, so the idle outline is lifted from the
            // muted text colour instead.
            g.setColour (dropNewTrack_ ? theme::accentBright
                                       : theme::textMuted.withAlpha (0.45f));
            g.fillPath (dashed);

            const auto caption = dropNewTrack_ ? TRANS ("Drop to add a track")
                                               : TRANS ("Drag and drop files or an instrument here");
            auto captionArea = box.reduced (10, 0);

            // A tall enough strip also says the box itself is a button: the
            // click opens the same NEW TRACK menu as a right click.
            // Centred in the box: it is a slot spanning the timeline, so a
            // left-aligned caption read as a stray label rather than a target.
            if (captionArea.getHeight() >= 42)
            {
                auto captionRow = captionArea.removeFromTop (captionArea.getHeight() / 2 + 3);

                g.setColour (dropNewTrack_ ? theme::accentBright : theme::textMuted);
                g.setFont (theme::font (11.0f));
                g.drawText (caption, captionRow, juce::Justification::centredBottom, true);

                g.setColour (theme::textMuted.withAlpha (0.85f));
                g.setFont (theme::font (9.5f));
                g.drawText (TRANS ("or click here to open the new-track menu"),
                            captionArea, juce::Justification::centredTop, true);
            }
            else
            {
                g.setColour (dropNewTrack_ ? theme::accentBright : theme::textMuted);
                g.setFont (theme::font (11.0f));
                g.drawText (caption, captionArea, juce::Justification::centred, true);
            }
        }
    }
}

} // namespace phree::m3



