#include "MixerPanel.h"
#include "RoutingUi.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

namespace
{

constexpr int kPad = 6;
constexpr int kGap = 4;
constexpr int kHeader = 30;
constexpr int kMasterWidth = 112;
constexpr double kMinDb = -60.0;
constexpr double kMaxDb = 6.0;

juce::String dbText (double db)
{
    if (db <= kMinDb + 0.01)
        return "-inf"_u;

    return (db > 0.0 ? "+" : "") + juce::String (db, 1);
}

/// True when every part of the damage lies inside `area`.
///
/// A window tick damages one small rectangle per strip, so the clip is a list of
/// rectangles spread over the panel and its bounding box says nothing. The four
/// bands around `area` are the part of the damage that is not inside it: an
/// empty result means the clip was inside. The save state puts the clip back.
bool clipIsInside (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto bounds = g.getClipBounds();

    if (! bounds.intersects (area))
        return false;

    juce::RectangleList<int> outside;
    outside.addWithoutMerging ({ bounds.getX(), bounds.getY(),
                                 bounds.getWidth(), area.getY() - bounds.getY() });
    outside.addWithoutMerging ({ bounds.getX(), area.getBottom(),
                                 bounds.getWidth(), bounds.getBottom() - area.getBottom() });
    outside.addWithoutMerging ({ bounds.getX(), area.getY(),
                                 area.getX() - bounds.getX(), area.getHeight() });
    outside.addWithoutMerging ({ area.getRight(), area.getY(),
                                 bounds.getRight() - area.getRight(), area.getHeight() });

    const juce::Graphics::ScopedSaveState state (g);
    return ! g.reduceClipRegion (outside);
}

/// True when the damage reaches the outer `inset` pixels of `bounds`, where the
/// panel's rounded corners and border are.
bool clipTouchesEdge (juce::Graphics& g, juce::Rectangle<int> bounds, int inset)
{
    const auto inner = bounds.reduced (inset);
    juce::RectangleList<int> ring;
    ring.addWithoutMerging (bounds.withBottom (inner.getY()));
    ring.addWithoutMerging (bounds.withTop (inner.getBottom()));
    ring.addWithoutMerging ({ bounds.getX(), inner.getY(),
                              inner.getX() - bounds.getX(), inner.getHeight() });
    ring.addWithoutMerging ({ inner.getRight(), inner.getY(),
                              bounds.getRight() - inner.getRight(), inner.getHeight() });

    const juce::Graphics::ScopedSaveState state (g);
    return g.reduceClipRegion (ring);
}

} // namespace

MixerPanel::MixerPanel()
{
    for (auto* button : { &addTrack_, &addGroup_, &addReturn_ })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
        button->setColour (juce::TextButton::textColourOffId, theme::text);
        addAndMakeVisible (*button);
    }

    addTrack_.onClick = [this] { if (onAddTrack) onAddTrack(); };
    addGroup_.onClick = [this] { if (onAddGroup) onAddGroup(); };
    addReturn_.onClick = [this] { if (onAddReturn) onAddReturn(); };
}

void MixerPanel::setState (State state)
{
    state_ = std::move (state);
    stripMeters_.resize (state_.strips.size());
    scrollX_ = std::clamp (scrollX_, 0, maxScrollX());   // strips may have gone

    // A strip may have moved or gone away under the editor (undo, delete).
    if (renameEditor_ != nullptr)
    {
        const int index = indexOf (renameTarget_);

        if (index < 0)
            finishRename (false);
        else
            renameEditor_->setBounds (geometryFor (index).name.expanded (2, 3));
    }

    repaint();
}

void MixerPanel::setStripMeter (model::TrackId id, float left, float right, float holdLeft, float holdRight)
{
    const int index = indexOf (id);

    if (index < 0 || index >= (int) stripMeters_.size())
        return;

    auto& meter = stripMeters_[(std::size_t) index];

    // The window timer calls this 30 times a second for every strip.
    if (meter.left == left && meter.right == right
        && meter.holdLeft == holdLeft && meter.holdRight == holdRight)
        return;

    meter = { left, right, holdLeft, holdRight };
    repaint (geometryFor (index).meter);
}

void MixerPanel::setSelectedTrack (model::TrackId id)
{
    if (selected_ == id)
        return;

    selected_ = id;

    // The selected strip scrolls into view (a track picked in the
    // arrangement may sit past the right edge).
    if (const int index = indexOf (id); index >= 0)
    {
        const auto strip = geometryFor (index).strip;

        if (strip.getX() < kPad)
            setScrollX (scrollX_ - (kPad - strip.getX()));
        else if (strip.getRight() > stripsRight())
            setScrollX (scrollX_ + (strip.getRight() - stripsRight()));
    }

    repaint();
}

int MixerPanel::stripsRight() const
{
    return masterGeometry().master.getX() - kGap;
}

int MixerPanel::maxScrollX() const
{
    const int count = (int) state_.strips.size();
    const int content = kPad + count * (stripWidth() + kGap);
    return std::max (0, content - stripsRight());
}

void MixerPanel::setScrollX (int pixels)
{
    const int next = std::clamp (pixels, 0, maxScrollX());

    if (next == scrollX_)
        return;

    scrollX_ = next;
    finishRename (true);
    repaint();
}

void MixerPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    // Strips only scroll sideways, so either wheel axis moves them.
    const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const int step = (int) std::lround (delta * 224.0f);

    if (delta != 0.0f)
        setScrollX (scrollX_ - (step != 0 ? step : (delta > 0.0f ? 1 : -1)));
}

void MixerPanel::setMasterLevel (float level)
{
    // The window timer calls this 30 times a second, silence included.
    if (level == state_.masterLevel)
        return;

    state_.masterLevel = level;
    repaint (masterGeometry().masterMeter.expanded (2));
}

void MixerPanel::setAddEnabled (bool track, bool group, bool ret)
{
    addTrack_.setEnabled (track);
    addGroup_.setEnabled (group);
    addReturn_.setEnabled (ret);
}

void MixerPanel::beginTrackRename (model::TrackId id)
{
    const int index = indexOf (id);

    if (index < 0)
        return;

    finishRename (false);
    renameTarget_ = id;

    const auto geo = geometryFor (index);

    renameEditor_ = std::make_unique<juce::TextEditor>();
    auto& editor = *renameEditor_;
    editor.setFont (theme::font (10.5f, true));
    editor.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
    editor.setColour (juce::TextEditor::textColourId, theme::text);
    editor.setColour (juce::TextEditor::outlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    editor.setColour (juce::TextEditor::highlightColourId, theme::accent.withAlpha (0.35f));
    editor.setInputRestrictions ((int) model::maxTrackNameBytes);
    editor.setText (state_.strips[(std::size_t) index].name, juce::dontSendNotification);
    editor.onReturnKey = [this] { finishRename (true); };
    editor.onEscapeKey = [this] { finishRename (false); };
    editor.onFocusLost = [this] { finishRename (true); };
    addAndMakeVisible (editor);
    editor.setBounds (geo.name.expanded (2, 3));
    editor.selectAll();
    editor.grabKeyboardFocus();
}

void MixerPanel::finishRename (bool commit)
{
    if (renameEditor_ == nullptr)
        return;

    // Take the editor out first: a callback below rebuilds the strip state.
    auto editor = std::move (renameEditor_);
    const auto target = renameTarget_;
    renameTarget_ = 0;
    const auto text = editor->getText().trim();
    removeChildComponent (editor.get());

    // Deleting the editor inside its own focus/key callback is unsafe; let
    // the message loop do it after the callback returns.
    juce::MessageManager::callAsync (
        [doomed = std::shared_ptr<juce::TextEditor> (editor.release())] {});

    if (! commit || text.isEmpty())
    {
        repaint();
        return;
    }

    if (onRename)
        onRename (target, text);
}

int MixerPanel::stripWidth() const
{
    const int count = (int) state_.strips.size();

    if (count <= 0)
        return 88;

    const int available = getWidth() - 2 * kPad - kMasterWidth - kGap * (count + 1);
    const int fits = std::max (48, available / count);

    // A width the user dragged in wins; strips that no longer fit scroll
    // under the pinned master (ADR 0067).
    if (widthOverride_ > 0)
        return juce::jlimit (48, 160, widthOverride_);

    return juce::jlimit (48, 96, fits);
}

void MixerPanel::setStripWidth (int pixels)
{
    const int clamped = juce::jlimit (48, 160, pixels);

    if (clamped == widthOverride_)
        return;

    widthOverride_ = clamped;
    repaint();
}

MixerPanel::Geometry MixerPanel::geometryFor (int index) const
{
    Geometry g;

    const int width = stripWidth();
    const int left = kPad + index * (width + kGap) - scrollX_;
    const int top = kHeader;
    const int height = std::max (120, getHeight() - top - kPad);

    g.strip = { left, top, width, height };

    int y = top + 5;
    const int inner = width - 8;

    g.name = { left + 4, y, inner, 15 };
    y += 18;

    g.output = { left + 4, y, inner, 17 };
    y += 20;

    // Channel strip devices (ADR 0082): EQ then dynamics, side by side.
    const int half = (inner - 4) / 2;
    g.eq = { left + 4, y, half, 14 };
    g.dyn = { left + 4 + half + 4, y, half, 14 };
    y += 17;

    const auto& strip = state_.strips[(std::size_t) index];

    for (std::size_t s = 0; s < strip.sends.size(); ++s)
    {
        g.sends.push_back ({ left + 4, y, inner, 13 });
        y += 15;
    }

    g.pan = { left + 4, y, inner, 16 };
    y += 19;

    const int bottom = top + height;

    g.mute = { left + 4, bottom - 38, (inner - 4) / 2, 16 };
    g.solo = { left + 4 + (inner - 4) / 2 + 4, bottom - 38,
               (inner - 4) / 2, 16 };
    g.db = { left + 4, bottom - 20, inner, 13 };

    const int faderTop = y + 2;
    const int faderBottom = bottom - 42;

    g.fader = { left + width / 2 - 8, faderTop, 16,
                std::max (24, faderBottom - faderTop) };

    // Beside the slot, clear of the handle that overhangs it.
    g.meter = { left + width / 2 + 11, faderTop, 8, g.fader.getHeight() };

    return g;
}

MixerPanel::Geometry MixerPanel::masterGeometry() const
{
    Geometry g;

    const int count = (int) state_.strips.size();
    const int width = stripWidth();
    // Right after the last strip, or pinned to the right edge once the
    // strips overflow and scroll.
    const int left = std::min (kPad + count * (width + kGap) + kGap,
                               getWidth() - kPad - kMasterWidth);
    const int top = kHeader;
    const int height = std::max (120, getHeight() - top - kPad);

    g.master = { left, top, kMasterWidth, height };

    const int bottom = top + height;

    g.name = { left + 6, top + 5, kMasterWidth - 12, 15 };
    g.db = { left + 6, bottom - 20, kMasterWidth - 12, 13 };

    // Meter and fader side by side, like a strip: the master is a channel
    // (ADR 0069), so it gets both. The pair is centred in the strip.
    const int pairWidth = 30;   // meter 10 + gap 8 + fader 12
    const int pairLeft = left + (kMasterWidth - pairWidth) / 2;
    const int columnTop = top + 30;
    const int columnHeight = std::max (24, bottom - 52 - columnTop);

    g.masterMeter = { pairLeft, columnTop, 10, columnHeight };
    g.masterFader = { pairLeft + 18, columnTop, 12, columnHeight };

    return g;
}

int MixerPanel::indexOf (model::TrackId id) const
{
    for (std::size_t i = 0; i < state_.strips.size(); ++i)
        if (state_.strips[i].id == id)
            return (int) i;

    return -1;
}

bool MixerPanel::updateStripDrag (float x)
{
    const int count = (int) state_.strips.size();

    if (count <= 0)
        return false;

    // The nearest gap: the left half of a strip is the gap before it, the
    // right half the gap after it. Past the last strip is the end of the list.
    int insertion = count;

    for (int i = 0; i < count; ++i)
    {
        const auto strip = geometryFor (i).strip;

        if (x < (float) strip.getRight())
        {
            insertion = x < (float) strip.getCentreX() ? i : i + 1;
            break;
        }
    }

    stripDrag_.insertion = insertion;
    return true;
}

double MixerPanel::dbForY (juce::Rectangle<int> fader, int y)
{
    const double h = (double) std::max (1, fader.getHeight());
    const double pos = juce::jlimit (0.0, 1.0, (double) (fader.getBottom() - y) / h);
    double db = kMinDb + pos * (kMaxDb - kMinDb);

    if (std::abs (db) < 0.4)
        db = 0.0;

    return juce::jlimit (kMinDb, kMaxDb, db);
}

int MixerPanel::yForDb (juce::Rectangle<int> fader, double db)
{
    const double pos = juce::jlimit (0.0, 1.0, (db - kMinDb) / (kMaxDb - kMinDb));
    return fader.getBottom() - (int) std::lround (pos * (double) fader.getHeight());
}

double MixerPanel::panForX (const Geometry& g, int x)
{
    const double w = (double) std::max (1, g.pan.getWidth());
    double pan = juce::jlimit (-1.0, 1.0,
                               ((double) (x - g.pan.getX()) / w) * 2.0 - 1.0);

    if (std::abs (pan) < 0.06)
        pan = 0.0;

    return pan;
}

juce::String MixerPanel::gainLabel (double db)
{
    return dbText (db) + " dB"_u;
}

MixerPanel::Hit MixerPanel::hitTest (juce::Point<int> p) const
{
    Hit hit;

    const auto master = masterGeometry();

    if (master.masterFader.contains (p))
    {
        hit.part = Part::masterFader;
        return hit;
    }

    if (master.master.contains (p))
    {
        hit.part = Part::master;
        return hit;
    }

    // The gap after a strip resizes every strip, so it is a seam rather than
    // dead space (the master has no gap of its own).
    // Strips scrolled under the master cannot be hit.
    if (p.x >= stripsRight())
        return hit;

    for (std::size_t i = 0; i < state_.strips.size(); ++i)
    {
        const auto& strip = geometryFor ((int) i).strip;
        // Two pixels into the strip on each side: a 4 px gap alone is a
        // needle to hit with the mouse.
        const juce::Rectangle<int> seam (strip.getRight() - 2, strip.getY(),
                                         kGap + 4, strip.getHeight());

        if (seam.contains (p))
        {
            hit.part = Part::divider;
            hit.strip = (int) i;
            return hit;
        }
    }

    for (std::size_t i = 0; i < state_.strips.size(); ++i)
    {
        const auto g = geometryFor ((int) i);

        if (! g.strip.contains (p))
            continue;

        hit.strip = (int) i;

        if (g.name.contains (p))
            hit.part = Part::name;
        else if (g.output.contains (p))
            hit.part = Part::output;
        else if (g.eq.contains (p))
            hit.part = Part::eq;
        else if (g.dyn.contains (p))
            hit.part = Part::dyn;
        else if (g.mute.contains (p))
            hit.part = Part::mute;
        else if (g.solo.contains (p))
            hit.part = Part::solo;
        else if (g.pan.contains (p))
            hit.part = Part::pan;
        else if (g.fader.expanded (4, 0).contains (p))
            hit.part = Part::fader;
        else
        {
            hit.part = Part::body;

            for (std::size_t s = 0; s < g.sends.size(); ++s)
                if (g.sends[s].expanded (0, 1).contains (p))
                {
                    hit.part = Part::send;
                    hit.send = (int) s;
                }
        }

        return hit;
    }

    return hit;
}

void MixerPanel::drawStripMeter (juce::Graphics& g, int index, const Geometry& geo) const
{
    if (index >= (int) stripMeters_.size())
        return;

    // Post-fader level on the fader's own scale, so the top of the bar reads
    // against the same marks as the handle. Full scale is the 0 dB mark.
    const auto& meter = stripMeters_[(std::size_t) index];
    auto area = geo.meter;

    g.setColour (theme::controlFill.darker (0.45f));
    g.fillRect (area);

    const auto dbOf = [] (float gain) { return gain > 0.0f ? 20.0 * std::log10 ((double) gain) : -100.0; };

    const auto drawBar = [&g, &geo, &dbOf] (juce::Rectangle<int> bar, float level, float hold)
    {
        if (level > 0.0f)
        {
            g.setColour (level >= 1.0f ? theme::recRed : theme::accentBright);
            g.fillRect (bar.withTop (yForDb (geo.fader, dbOf (level))));
        }

        if (hold > level)
        {
            g.setColour (hold >= 1.0f ? theme::recRed : theme::text.withAlpha (0.9f));
            g.fillRect (bar.getX(), juce::jlimit (bar.getY(), bar.getBottom() - 1,
                                                  yForDb (geo.fader, dbOf (hold))),
                        bar.getWidth(), 1);
        }
    };

    drawBar (area.removeFromLeft (3), meter.left, meter.holdLeft);
    drawBar (area.removeFromRight (3), meter.right, meter.holdRight);
}

void MixerPanel::drawStrip (juce::Graphics& g, int index, const Geometry& geo) const
{
    const auto& strip = state_.strips[(std::size_t) index];
    const bool selected = strip.id == selected_;
    const bool isReturn = strip.returnTrack;

    auto body = geo.strip.toFloat();
    const auto bodyColour = isReturn ? theme::panel.brighter (0.04f) : theme::controlFill;

    // Playing, every strip's meter moves 30 times a second. Nothing but the plain
    // body is around a meter, so neither the rounded body nor the text and
    // controls need a second drawing for it.
    {
        const juce::Graphics::ScopedSaveState onlyThisStrip (g);
        g.reduceClipRegion (geo.strip);

        if (geo.meter.expanded (2).contains (g.getClipBounds()))
        {
            // The meter's own background is opaque and covers its rectangle, so
            // only the gutter around it needs the body colour.
            if (! geo.meter.contains (g.getClipBounds()))
            {
                g.setColour (bodyColour);
                g.fillRect (geo.meter.expanded (2));
            }

            drawStripMeter (g, index, geo);
            return;
        }
    }

    g.setColour (bodyColour);
    g.fillRoundedRectangle (body, 2.0f);

    // A thin colour cap names the track without a second label row.
    g.setColour (strip.colour);
    g.fillRoundedRectangle (body.withHeight (3.0f), 1.5f);

    if (selected)
    {
        g.setColour (theme::accent);
        g.drawRoundedRectangle (body.reduced (0.5f), 2.0f, 1.0f);
    }

    // Name and kind badge.
    g.setColour (strip.audible ? theme::text : theme::textMuted);
    g.setFont (theme::font (10.0f, true));
    g.drawText (strip.name, geo.name, juce::Justification::centredLeft, true);

    if (strip.group || isReturn)
    {
        const auto kindText = strip.group ? TRANS ("Group") : TRANS ("Return");

        // A default-named bus already says what it is; the badge is there for
        // renamed ones ("Drums", "Plate").
        if (! strip.name.equalsIgnoreCase (kindText))
        {
            g.setColour (theme::textMuted);
            g.setFont (theme::font (8.5f, true));
            g.drawText (kindText,
                        geo.output.withHeight (11).translated (0, -12),
                        juce::Justification::centredRight, false);
        }
    }

    // Output selector.
    g.setColour (theme::panelBorder);
    g.fillRoundedRectangle (geo.output.toFloat(), 2.0f);
    g.setColour (theme::text.withAlpha (0.8f));
    g.setFont (theme::font (8.5f));
    g.drawText (TRANS ("Out  {name}").replace ("{name}", strip.outputName), geo.output.reduced (3, 0),
                juce::Justification::centredLeft, true);

    // Channel strip (ADR 0082): EQ and DYN pills. Lit when the device is in
    // the path; left click toggles it, right click opens its editor.
    const auto drawStripDevice = [&g] (const juce::Rectangle<int>& area, const char* text,
                                       bool on)
    {
        g.setColour (on ? theme::accent : theme::panelBorder);
        g.fillRoundedRectangle (area.toFloat(), 2.0f);
        g.setColour (on ? theme::panel : theme::text.withAlpha (0.7f));
        g.setFont (theme::font (8.0f, true));
        g.drawText (text, area, juce::Justification::centred, false);
    };

    drawStripDevice (geo.eq, "EQ", strip.eqOn);
    drawStripDevice (geo.dyn, "DYN", strip.compOn);

    // Sends: name plus a fill bar under it; dragging the row sets the level.
    for (std::size_t s = 0; s < strip.sends.size(); ++s)
    {
        const auto& send = strip.sends[s];
        const bool sendDragged = drag_.part == Part::send && drag_.strip == index && drag_.send == (int) s;
        const double sendGain = sendDragged ? dragSend_ : send.gain;
        auto row = geo.sends[s];

        // Name and value share the row; on a narrow strip (7+ strips) they
        // would collide, so each gets a fixed half and elides inside it.
        const auto text = row.withTrimmedBottom (4);
        const auto valueArea = text.withTrimmedLeft (text.getWidth() / 2);

        g.setColour (theme::textMuted);
        g.setFont (theme::font (8.0f));
        g.drawText (send.name, text.withTrimmedRight (text.getWidth() / 2),
                    juce::Justification::centredLeft, true);

        auto bar = row.removeFromBottom (3);
        g.setColour (theme::panelBorder);
        g.fillRect (bar.toFloat());

        if (sendGain > 0.0)
        {
            const double t = sendBarFraction (sendGain);
            g.setColour (theme::accent.withAlpha (0.8f));
            g.fillRect (bar.toFloat().withWidth ((float) ((double) bar.getWidth() * t)));
        }

        g.setColour (theme::textMuted);
        g.setFont (theme::font (7.5f));
        g.drawText (sendGainLabel (sendGain), valueArea,
                    juce::Justification::centredRight, true);
    }

    // Pan: a centre line with a dot.
    {
        auto row = geo.pan;
        const int midY = row.getCentreY();

        g.setColour (theme::panelBorder);
        g.fillRect (row.getX(), midY - 1, row.getWidth(), 2);

        const double pan = drag_.part == Part::pan && drag_.strip == index ? dragPan_ : strip.pan;
        const int x = row.getX() + (int) std::lround ((pan + 1.0) * 0.5
                                                      * (double) (row.getWidth() - 1));

        g.setColour (strip.panAutomated ? theme::textMuted : theme::accentBright);
        g.fillEllipse ((float) x - 3.0f, (float) midY - 3.0f, 6.0f, 6.0f);
    }

    const double shownDb = drag_.part == Part::fader && drag_.strip == index ? dragDb_ : strip.gainDb;

    // Fader.
    {
        const int centre = geo.fader.getCentreX();
        const int top = geo.fader.getY();
        const int bottom = geo.fader.getBottom();

        g.setColour (theme::panelBorder);
        g.fillRoundedRectangle ((float) centre - 2.5f, (float) top, 5.0f,
                                (float) (bottom - top), 2.5f);

        // Scale ticks: six landmarks make the long slot readable without
        // turning it into a level meter.
        g.setColour (theme::textMuted.withAlpha (0.38f));

        for (const double markDb : { 6.0, 0.0, -6.0, -12.0, -24.0, -48.0 })
        {
            const int ty = yForDb (geo.fader, markDb);
            const float half = markDb == 0.0 ? 4.0f : 2.0f;
            g.drawHorizontalLine (ty, (float) centre - half, (float) centre + half);
        }

        // No numbers beside the slot: the read-out under the strip already
        // names the level, and a second scale on every strip is clutter.
        // While this fader is dragged it follows the mouse, not the model
        // (which only takes the value on release).
        const int y = yForDb (geo.fader, shownDb);

        // The slot stays neutral: a colour bar running the length of the fader
        // reads as a level meter, and the track already has its colour cap.
        g.setColour (strip.volumeAutomated ? theme::textMuted : theme::text);
        g.fillRoundedRectangle ((float) centre - 7.0f, (float) y - 7.0f,
                                14.0f, 14.0f, 3.0f);

        g.setColour (theme::panel);
        g.fillRect ((float) centre - 6.0f, (float) y - 1.0f, 12.0f, 2.0f);
    }

    drawStripMeter (g, index, geo);

    // dB read-out; a muted track says so instead of pretending a level.
    g.setColour (strip.audible ? theme::text : theme::textMuted);
    g.setFont (theme::font (8.5f));
    g.drawText (strip.audible ? gainLabel (shownDb) : "-inf dB"_u,
                geo.db, juce::Justification::centred, false);

    // Mute / solo chips.
    const auto drawChip = [&g] (const juce::Rectangle<int>& area, const char* text,
                                bool on, juce::Colour onColour)
    {
        g.setColour (on ? onColour : theme::panelBorder);
        g.fillRoundedRectangle (area.toFloat(), 2.0f);
        g.setColour (on ? theme::panel : theme::text.withAlpha (0.7f));
        g.setFont (theme::font (8.5f, true));
        g.drawText (text, area, juce::Justification::centred, false);
    };

    drawChip (geo.mute, "M", strip.mute, theme::recRed);
    drawChip (geo.solo, "S", strip.solo, theme::accentBright);
}

void MixerPanel::drawMaster (juce::Graphics& g, const Geometry& geo) const
{
    auto body = geo.master.toFloat();

    // The master's part of the damage first: a tick damages one rectangle per
    // strip as well, and until the rest is clipped away "inside the meter" can
    // never be true. Nothing the master draws leaves its rectangle.
    const juce::Graphics::ScopedSaveState onlyThisStrip (g);

    if (! g.reduceClipRegion (geo.master))
        return;

    // A window tick moves only the master meter, and the body around it is one
    // flat colour: that damage needs no rounded path and no text.
    if (clipIsInside (g, geo.masterMeter.expanded (2)))
    {
        g.setColour (theme::panel.brighter (0.07f));
        g.fillRect (g.getClipBounds().getIntersection (geo.master));
        drawMasterMeter (g, geo);
        return;
    }

    g.setColour (theme::panel.brighter (selected_ == model::masterTrackId ? 0.16f : 0.07f));
    g.fillRoundedRectangle (body, 3.0f);
    g.setColour (theme::accent.withAlpha (0.7f));
    g.fillRoundedRectangle (body.withHeight (3.0f), 1.5f);

    g.setColour (theme::text);
    g.setFont (theme::font (10.0f, true));
    g.drawText (state_.masterName, geo.name, juce::Justification::centred, false);

    drawMasterMeter (g, geo);

    // Fader (ADR 0069): the master is a channel, not only a meter.
    {
        const int centre = geo.masterFader.getCentreX();
        const int top = geo.masterFader.getY();
        const int bottom = geo.masterFader.getBottom();

        g.setColour (theme::panelBorder);
        g.fillRoundedRectangle ((float) centre - 2.5f, (float) top, 5.0f,
                                (float) (bottom - top), 2.5f);

        g.setColour (theme::textMuted.withAlpha (0.38f));

        for (const double markDb : { 6.0, 0.0, -6.0, -12.0, -24.0, -48.0 })
        {
            const int ty = yForDb (geo.masterFader, markDb);
            const float half = markDb == 0.0 ? 4.0f : 2.0f;
            g.drawHorizontalLine (ty, (float) centre - half, (float) centre + half);
        }

        // The master keeps the same tick-only scale; its read-out sits under
        // the fader like every other strip.
        const double gainDb = masterDragging_ ? masterDragDb_ : state_.masterGainDb;
        const int y = yForDb (geo.masterFader, gainDb);

        g.setColour (theme::text);
        g.fillRoundedRectangle ((float) centre - 7.0f, (float) y - 7.0f, 14.0f, 14.0f, 3.0f);
        g.setColour (theme::panel);
        g.fillRect ((float) centre - 6.0f, (float) y - 1.0f, 12.0f, 2.0f);

        g.setColour (theme::textMuted);
        g.setFont (theme::font (8.5f, true));
        g.drawText (TRANS ("Out  {gain}").replace ("{gain}", gainLabel (gainDb)), geo.db.withHeight (12),
                    juce::Justification::centred, false);
    }
}

void MixerPanel::drawMasterMeter (juce::Graphics& g, const Geometry& geo) const
{
    // Meter half of the master strip (ADR 0069): peak decay is the owner's,
    // the fader next to it carries the gain. Its background is static; only the
    // bar changes.
    g.setColour (theme::controlFill);
    g.fillRoundedRectangle (geo.masterMeter.toFloat(), 3.0f);
    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (geo.masterMeter.toFloat(), 3.0f, 1.0f);

    const float level = juce::jlimit (0.0f, 1.0f, state_.masterLevel);
    const int meterHeight = (int) std::lround ((double) level
                                               * (double) geo.masterMeter.getHeight());

    if (meterHeight > 0)
    {
        g.setColour (level > 0.88f ? theme::recRed : theme::playGreen);
        g.fillRoundedRectangle (geo.masterMeter.toFloat()
                                    .withTop ((float) (geo.masterMeter.getBottom() - meterHeight)),
                                3.0f);
    }

    // -inf / 0 dB marks at the ends of the meter give the bar a scale. They sit
    // on the meter's left edge and reach a pixel past the damage a tick makes,
    // so they are part of the meter rather than of the body around it.
    g.setColour (theme::textMuted.withAlpha (0.65f));
    g.setFont (theme::font (7.0f));

    for (const double mark : { 1.0, 0.5, 0.0 })
    {
        const int y = geo.masterMeter.getBottom()
                    - (int) std::lround (mark * (double) geo.masterMeter.getHeight());
        g.drawHorizontalLine (y, (float) geo.masterMeter.getX() - 3.0f,
                              (float) geo.masterMeter.getX());
    }
}

void MixerPanel::paint (juce::Graphics& g)
{
    // Behind the panel is the window: it only shows outside the panel's rounded
    // corners, so a tick well inside them does not need it.
    if (! clipIsInside (g, getLocalBounds().reduced (2)))
        g.fillAll (theme::backgroundTop);

    auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (theme::panel);

    // A rounded path under a clip of many small meter rectangles costs more than
    // everything else in a tick; well inside the corners it is just a fill.
    if (! clipTouchesEdge (g, getLocalBounds(), 6))
    {
        g.fillRect (g.getClipBounds());
    }
    else
    {
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (theme::panelBorder);
        g.drawRoundedRectangle (area, 4.0f, 1.0f);
    }

    // The body header above already names the view; this line explains the
    // strip order, which is the one thing the model guarantees.
    g.setColour (theme::textMuted);
    g.setFont (theme::font (8.5f));
    g.drawText (TRANS ("Tracks  →  Groups  →  Returns  →  Master"_u),
                juce::Rectangle<int> (kPad, 6, 300, 18),
                juce::Justification::centredLeft, false);

    {
        // Strips scroll under the master, so they are clipped at its edge.
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (kPad - 2, 0, stripsRight() - kPad + 2, getHeight());

        // Empty while only the master meter moves: no strip needs its text and
        // controls drawn again for that.
        const auto damage = g.getClipBounds().expanded (2);

        for (std::size_t i = 0; i < state_.strips.size(); ++i)
            if (const auto geo = geometryFor ((int) i);
                geo.strip.getRight() >= 0 && geo.strip.getX() < stripsRight()
                && geo.strip.expanded (1).intersects (damage))
                drawStrip (g, (int) i, geo);

        // Reorder feedback (ADR 0069): the dragged strip is lifted and an
        // accent line marks the gap it will drop into.
        if (stripDrag_.active && stripDrag_.index >= 0)
        {
            const auto geo = geometryFor (stripDrag_.index);

            if (geo.strip.getRight() >= 0)
            {
                g.setColour (theme::accentBright.withAlpha (0.14f));
                g.fillRoundedRectangle (geo.strip.toFloat(), 3.0f);
            }

            const int count = (int) state_.strips.size();
            const int insertion = juce::jlimit (0, count, stripDrag_.insertion);
            const int x = insertion < count
                              ? geometryFor (insertion).strip.getX() - kGap / 2
                              : (count > 0 ? geometryFor (count - 1).strip.getRight() + kGap / 2
                                           : kPad);

            g.setColour (theme::accentBright);
            g.fillRect (x - 1, kHeader, 2, getHeight() - kHeader - kPad);
        }
    }

    // A thin bar under the strips shows where the window is when they scroll.
    if (const int limit = maxScrollX(); limit > 0)
    {
        const int track = stripsRight() - kPad;
        const int content = track + limit;
        const int thumb = std::max (24, track * track / std::max (1, content));
        const int x = kPad + (track - thumb) * scrollX_ / limit;
        g.setColour (theme::textMuted.withAlpha (0.25f));
        g.fillRoundedRectangle ((float) kPad, (float) getHeight() - 4.0f, (float) track, 2.0f, 1.0f);
        g.setColour (theme::textMuted.withAlpha (0.7f));
        g.fillRoundedRectangle ((float) x, (float) getHeight() - 4.0f, (float) thumb, 2.0f, 1.0f);
    }

    drawMaster (g, masterGeometry());
}

void MixerPanel::resized()
{
    const int y = 5;
    int right = getWidth() - kPad;

    addReturn_.setBounds (right - 82, y, 82, 20);
    right -= 86;
    addGroup_.setBounds (right - 78, y, 78, 20);
    right -= 82;
    addTrack_.setBounds (right - 76, y, 76, 20);
    scrollX_ = std::clamp (scrollX_, 0, maxScrollX());
}

void MixerPanel::mouseDown (const juce::MouseEvent& event)
{
    const auto hit = hitTest (event.getPosition());

    if (hit.part == Part::none)
        return;

    if (hit.part == Part::masterFader)
    {
        drag_ = hit;
        dragDb_ = dbForY (masterGeometry().masterFader, event.y);
        masterDragDb_ = dragDb_;
        masterDragging_ = true;
        repaint();

        if (onMasterGain)
            onMasterGain (dragDb_, false);

        return;
    }

    if (hit.part == Part::master)
    {
        drag_ = hit;

        // The master strip selects the master channel (ADR 0123).
        if (! event.mods.isPopupMenu() && onSelect)
            onSelect (model::masterTrackId);

        return;
    }

    if (hit.part == Part::divider)
    {
        drag_ = hit;
        widthDragStart_ = stripWidth();
        widthDragStartX_ = event.x;
        return;
    }

    const auto& strip = state_.strips[(std::size_t) hit.strip];

    if (event.mods.isPopupMenu())
    {
        // Right-clicking a strip device opens it; the track menu is for the
        // rest of the strip (ADR 0082).
        if (hit.part == Part::eq || hit.part == Part::dyn)
        {
            if (onStripEdit)
                onStripEdit (strip.id, hit.part == Part::eq ? model::StripSlot::eq
                                                            : model::StripSlot::comp);

            return;
        }

        if (onMenu)
            onMenu (strip.id);

        return;
    }

    if (onSelect)
        onSelect (strip.id);

    // Double-clicking a name renames the track in place; the menu offers the
    // same editor for anyone who does not guess the gesture.
    if (hit.part == Part::name && event.getNumberOfClicks() >= 2)
    {
        drag_.part = Part::none;
        beginTrackRename (strip.id);
        return;
    }

    drag_ = hit;

    switch (hit.part)
    {
        case Part::name:
            // The press selects; a sideways drag from here reorders (ADR 0069).
            drag_.part = Part::name;
            stripDrag_.id = strip.id;
            stripDrag_.index = hit.strip;
            stripDrag_.startX = event.x;
            stripDrag_.active = false;
            stripDrag_.insertion = hit.strip;
            break;

        case Part::output:
            drag_.part = Part::none;

            if (onOutputMenu)
                onOutputMenu (strip.id);

            break;

        case Part::eq:
            drag_.part = Part::none;

            if (onStripToggle)
                onStripToggle (strip.id, model::StripSlot::eq, ! strip.eqOn);

            break;

        case Part::dyn:
            drag_.part = Part::none;

            if (onStripToggle)
                onStripToggle (strip.id, model::StripSlot::comp, ! strip.compOn);

            break;

        case Part::mute:
            drag_.part = Part::none;

            if (onMute)
                onMute (strip.id, ! strip.mute);

            break;

        case Part::solo:
            drag_.part = Part::none;

            if (onSolo)
                onSolo (strip.id, ! strip.solo);

            break;

        case Part::fader:
            dragDb_ = dbForY (geometryFor (hit.strip).fader, event.y);

            if (onGain)
                onGain (strip.id, dragDb_, false);

            break;

        case Part::pan:
            dragPan_ = panForX (geometryFor (hit.strip), event.x);

            if (onPan)
                onPan (strip.id, dragPan_, false);

            break;

        case Part::send:
            dragSend_ = sendGainForX (geometryFor (hit.strip).sends[(std::size_t) hit.send],
                                  event.x);

            if (onSend && hit.send < (int) strip.sends.size())
                onSend (strip.id, strip.sends[(std::size_t) hit.send].target,
                        dragSend_, false);

            break;

        default:
            break;
    }
}

void MixerPanel::mouseDrag (const juce::MouseEvent& event)
{
    if (drag_.part == Part::masterFader)
    {
        dragDb_ = dbForY (masterGeometry().masterFader, event.y);
        masterDragDb_ = dragDb_;
        repaint();

        if (onMasterGain)
            onMasterGain (dragDb_, false);

        return;
    }

    if (drag_.part == Part::name && stripDrag_.index >= 0)
    {
        // A click that wobbles must not turn into a move.
        if (! stripDrag_.active)
        {
            if (std::abs (event.x - stripDrag_.startX) < 6)
                return;

            stripDrag_.active = true;
        }

        (void) updateStripDrag ((float) event.x);
        repaint();
        return;
    }

    if (drag_.part == Part::none || drag_.strip < 0)
        return;

    if (drag_.part == Part::divider)
    {
        setStripWidth (widthDragStart_ + event.x - widthDragStartX_);
        return;
    }

    const auto& strip = state_.strips[(std::size_t) drag_.strip];
    const auto geo = geometryFor (drag_.strip);

    switch (drag_.part)
    {
        case Part::fader:
            dragDb_ = dbForY (geo.fader, event.y);

            if (onGain)
                onGain (strip.id, dragDb_, false);

            repaint (geo.strip);   // the cap follows every move, not the next meter tick
            break;

        case Part::pan:
            dragPan_ = panForX (geo, event.x);

            if (onPan)
                onPan (strip.id, dragPan_, false);

            repaint (geo.strip);

            break;

        case Part::send:
            if (drag_.send < 0 || drag_.send >= (int) strip.sends.size())
                return;

            dragSend_ = sendGainForX (geo.sends[(std::size_t) drag_.send], event.x);
            repaint (geo.strip);

            if (onSend)
                onSend (strip.id, strip.sends[(std::size_t) drag_.send].target,
                        dragSend_, false);

            break;

        default:
            break;
    }
}

void MixerPanel::mouseMove (const juce::MouseEvent& event)
{
    setMouseCursor (hitTest (event.getPosition()).part == Part::divider
                        ? juce::MouseCursor::LeftRightResizeCursor
                        : juce::MouseCursor::NormalCursor);
}

void MixerPanel::mouseDoubleClick (const juce::MouseEvent& event)
{
    // The gap between two strips resizes them all; a double click gives the
    // mixer back the width that fits the panel (0 = fit).
    if (hitTest (event.getPosition()).part == Part::divider && widthOverride_ != 0)
    {
        widthOverride_ = 0;
        repaint();

        if (onStripWidthChanged)
            onStripWidthChanged (widthOverride_);
    }
}

void MixerPanel::mouseUp (const juce::MouseEvent&)
{
    if (drag_.part == Part::masterFader)
    {
        drag_ = {};
        masterDragging_ = false;
        repaint();

        if (onMasterGain)
            onMasterGain (dragDb_, true);

        return;
    }

    if (drag_.part == Part::name && stripDrag_.index >= 0)
    {
        const auto drag = stripDrag_;
        stripDrag_ = {};
        drag_ = {};
        repaint();

        // The gap index counts the dragged strip itself, so a gap after it is
        // one less once it is lifted out.
        const int target = drag.insertion > drag.index ? drag.insertion - 1
                                                       : drag.insertion;

        if (drag.active && target != drag.index && onMoveTrack)
            onMoveTrack (drag.id, target);

        return;
    }

    if (drag_.part == Part::none || drag_.strip < 0)
        return;

    if (drag_.part == Part::divider)
    {
        drag_ = {};

        if (onStripWidthChanged)
            onStripWidthChanged (widthOverride_);

        return;
    }

    const auto& strip = state_.strips[(std::size_t) drag_.strip];
    const auto part = drag_.part;
    const int send = drag_.send;

    drag_ = {};

    if (part == Part::fader && onGain)
        onGain (strip.id, dragDb_, true);
    else if (part == Part::pan && onPan)
        onPan (strip.id, dragPan_, true);
    else if (part == Part::send && send >= 0 && send < (int) strip.sends.size() && onSend)
        onSend (strip.id, strip.sends[(std::size_t) send].target, dragSend_, true);
}

} // namespace phree::m3
