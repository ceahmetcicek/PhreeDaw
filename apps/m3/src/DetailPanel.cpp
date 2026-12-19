#include "DetailPanel.h"

#include "EffectPresets.h"
#include "MidiFx.h"
#include "PhlyDevices.h"
#include "SynthInstrument.h"

#include <PhlyModule.h>

namespace phree::m3
{

namespace
{
    void styleSmallLabel (juce::Label& label, juce::Colour colour, float height, bool bold = false)
    {
        label.setFont (theme::font (height, bold));
        label.setColour (juce::Label::textColourId, colour);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setInterceptsMouseClicks (false, false);
    }

    void styleChip (juce::TextButton& button, const juce::String& text,
                    juce::Colour off, juce::Colour on, juce::Colour textColour)
    {
        button.setButtonText (text);
        button.setClickingTogglesState (false);
        button.setWantsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonColourId, off);
        button.setColour (juce::TextButton::buttonOnColourId, on);
        button.setColour (juce::TextButton::textColourOffId, textColour);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    }
} // namespace

DetailPanel::DetailPanel()
{
    deviceTab_.setClickingTogglesState (false);
    clipTab_.setClickingTogglesState (false);
    deviceTab_.setWantsKeyboardFocus (false);
    clipTab_.setWantsKeyboardFocus (false);
    deviceTab_.getProperties().set ("phreeFlat", true);
    clipTab_.getProperties().set ("phreeFlat", true);
    deviceTab_.setColour (juce::TextButton::textColourOffId, theme::textMuted);
    deviceTab_.setColour (juce::TextButton::textColourOnId, theme::text);
    clipTab_.setColour (juce::TextButton::textColourOffId, theme::textMuted);
    clipTab_.setColour (juce::TextButton::textColourOnId, theme::text);
    deviceTab_.onClick = [this] { setTab (Tab::device); };
    clipTab_.onClick = [this] { setTab (Tab::clip); };
    addAndMakeVisible (deviceTab_);
    addAndMakeVisible (clipTab_);

    styleChip (hideButton_, TRANS ("Hide"), theme::controlFill, theme::accent, theme::text.withAlpha (0.85f));
    hideButton_.setTooltip (TRANS ("Hide the detail strip"));
    hideButton_.onClick = [this] { if (onHide) onHide(); };
    addAndMakeVisible (hideButton_);

    styleSmallLabel (trackLabel_, theme::textMuted, 10.0f);
    trackLabel_.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (trackLabel_);

    styleSmallLabel (instrumentTitle_, theme::textMuted, 9.5f);
    instrumentTitle_.setText (TRANS ("Instrument"), juce::dontSendNotification);
    styleSmallLabel (instrumentName_, theme::text, 11.5f, true);
    styleSmallLabel (insertsTitle_, theme::textMuted, 9.5f);
    addAndMakeVisible (instrumentTitle_);
    addAndMakeVisible (instrumentName_);
    addAndMakeVisible (insertsTitle_);

    styleChip (editInstrument_, TRANS ("Edit"), theme::controlFill, theme::accent, theme::text);
    styleChip (addEffect_, TRANS ("Add effect"), theme::controlFill, theme::accent, theme::text);
    editInstrument_.onClick = [this] { if (onOpenInstrument) onOpenInstrument(); };
    addEffect_.onClick = [this] { showAddEffectMenu (addEffect_); };
    addAndMakeVisible (editInstrument_);
    addAndMakeVisible (addEffect_);
    initRest();
}

void DetailPanel::showAddEffectMenu (juce::Component& target)
{
    {
        juce::PopupMenu menu, devices, plugins;
        menu.addSectionHeader (TRANS ("Add to the chain"));

        for (int i = 0; i < (int) state_.effectNames.size(); ++i)
            (i < state_.deviceCount ? devices : plugins).addItem (i + 1, state_.effectNames[(std::size_t) i]);

        if ((int) state_.effectNames.size() <= state_.deviceCount)
            plugins.addItem (-1, TRANS ("(none scanned yet - rescan VST3 folders)"), false);

        menu.addSubMenu (TRANS ("PhreeDaw devices"), devices);
        menu.addSubMenu (TRANS ("VST3 effects"), plugins);

        // The card's FX key passes the card: open where the mouse is.
        const auto options = &target == &addEffect_ ? juce::PopupMenu::Options().withTargetComponent (&target)
                                                    : juce::PopupMenu::Options().withMousePosition();
        menu.showMenuAsync (options,
                            [this] (int result)
                            {
                                if (result > 0 && onAddEffect)
                                    onAddEffect (result - 1);
                            });
    }
}

void DetailPanel::initRest()
{

    deviceView_.setViewedComponent (&deviceStrip_, false);
    deviceView_.setScrollBarsShown (false, true);
    deviceView_.setScrollBarThickness (8);
    addAndMakeVisible (deviceView_);

    styleSmallLabel (clipName_, theme::text, 13.0f, true);
    styleSmallLabel (clipKind_, theme::textMuted, 9.5f, true);
    styleSmallLabel (clipTrack_, theme::textMuted, 10.0f);
    styleSmallLabel (clipRange_, theme::textMuted, 10.0f);
    styleSmallLabel (clipLoop_, theme::textMuted, 10.0f);
    styleSmallLabel (clipExtra_, theme::textMuted, 10.0f);
    styleSmallLabel (emptyHint_, theme::textMuted, 10.5f);
    emptyHint_.setJustificationType (juce::Justification::centred);
    emptyHint_.setText (TRANS ("Select a clip on the timeline, or a track in the device view."),
                        juce::dontSendNotification);

    styleSmallLabel (takesTitle_, theme::textMuted, 9.5f);
    addAndMakeVisible (takesTitle_);

    for (auto* label : { &clipName_, &clipKind_, &clipTrack_, &clipRange_, &clipLoop_,
                         &clipExtra_, &emptyHint_ })
        addAndMakeVisible (*label);

    styleChip (openClip_, TRANS ("Open"), theme::controlFill, theme::accent, theme::text);
    styleChip (loopClip_, TRANS ("Loop"), theme::controlFill, theme::accent, theme::text);
    styleChip (duplicateClip_, TRANS ("Duplicate"), theme::controlFill, theme::accent, theme::text);
    styleChip (deleteClip_, TRANS ("Delete"), theme::controlFill, theme::recRed, theme::text);
    loopClip_.setClickingTogglesState (false);
    openClip_.onClick = [this] { if (onOpenClip) onOpenClip(); };
    loopClip_.onClick = [this] { if (onToggleClipLoop) onToggleClipLoop(); };
    duplicateClip_.onClick = [this] { if (onDuplicateClip) onDuplicateClip(); };
    deleteClip_.onClick = [this] { if (onDeleteClip) onDeleteClip(); };

    for (auto* button : { &openClip_, &loopClip_, &duplicateClip_, &deleteClip_ })
        addAndMakeVisible (*button);

    updateVisibility();
}

DetailPanel::~DetailPanel() = default;

void DetailPanel::setClipEditor (juce::Component* editor)
{
    if (editor_ != nullptr)
        removeChildComponent (editor_);

    editor_ = editor;

    if (editor_ != nullptr)
        addChildComponent (editor_);

    updateVisibility();
    resized();
}

void DetailPanel::setClipTools (juce::Component* tools)
{
    clipTools_ = tools;

    if (clipTools_ != nullptr)
        addChildComponent (clipTools_);

    updateVisibility();
    resized();
}

void DetailPanel::setAudioEditor (juce::Component* editor)
{
    if (audioEditor_ != nullptr)
        removeChildComponent (audioEditor_);

    audioEditor_ = editor;

    if (audioEditor_ != nullptr)
        addChildComponent (audioEditor_);

    updateVisibility();
    resized();
}

void DetailPanel::setState (State state)
{
    state_ = std::move (state);
    trackLabel_.setText (state_.trackName.isNotEmpty()
                             ? TRANS ("Track  {name}").replace ("{name}", state_.trackName)
                                   + (state_.frozen ? "  ·  "_u + TRANS ("FROZEN") : juce::String())
                             : juce::String(),
                         juce::dontSendNotification);
    instrumentName_.setText (state_.instrumentName.isNotEmpty() ? state_.instrumentName
                                                                : TRANS ("None"),
                             juce::dontSendNotification);
    insertsTitle_.setText (TRANS ("Insert chain  {count}").replace ("{count}", juce::String ((int) state_.inserts.size())),
                           juce::dontSendNotification);

    rebuildCards();

    editInstrument_.setEnabled (state_.instrumentPlugin && ! state_.frozen);
    addEffect_.setEnabled (! state_.frozen);

    clipName_.setText (state_.clipName, juce::dontSendNotification);
    clipKind_.setText (state_.clipKind, juce::dontSendNotification);
    clipTrack_.setText (state_.clipTrack, juce::dontSendNotification);
    clipRange_.setText (state_.clipRange, juce::dontSendNotification);
    clipLoop_.setText (state_.clipLoop, juce::dontSendNotification);
    clipExtra_.setText (state_.clipExtra, juce::dontSendNotification);
    loopClip_.setToggleState (state_.clipLoopEnabled, juce::dontSendNotification);
    loopClip_.setColour (juce::TextButton::buttonColourId,
                         state_.clipLoopEnabled ? theme::accent.withAlpha (0.85f)
                                                : theme::controlFill);
    openClip_.setEnabled (state_.clipMidi);

    rebuildTakeButtons();

    updateVisibility();
    resized();
    repaint();
}

void DetailPanel::setTab (Tab tab)
{
    if (state_.tab == tab)
        return;

    state_.tab = tab;
    updateVisibility();
    resized();
    repaint();

    if (onTabChanged)
        onTabChanged();
}

void DetailPanel::refreshThemeColours()
{
    trackLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    instrumentTitle_.setColour (juce::Label::textColourId, theme::textMuted);
    instrumentName_.setColour (juce::Label::textColourId, theme::text);
    insertsTitle_.setColour (juce::Label::textColourId, theme::textMuted);

    for (auto* label : { &clipName_ })
        label->setColour (juce::Label::textColourId, theme::text);

    for (auto* label : { &clipKind_, &clipTrack_, &clipRange_, &clipLoop_,
                         &clipExtra_, &emptyHint_ })
        label->setColour (juce::Label::textColourId, theme::textMuted);

    styleChip (editInstrument_, TRANS ("Edit"), theme::controlFill, theme::accent, theme::text);
    styleChip (addEffect_, TRANS ("Add effect"), theme::controlFill, theme::accent, theme::text);

    // Cards capture colours when built: rebuild them for the new theme.
    cardsSignature_ = {};
    rebuildCards();

    styleChip (openClip_, TRANS ("Open"), theme::controlFill, theme::accent, theme::text);
    styleChip (duplicateClip_, TRANS ("Duplicate"), theme::controlFill, theme::accent, theme::text);
    styleChip (deleteClip_, TRANS ("Delete"), theme::controlFill, theme::recRed, theme::text);
    styleChip (hideButton_, TRANS ("Hide"), theme::controlFill, theme::accent, theme::text.withAlpha (0.85f));
    loopClip_.setColour (juce::TextButton::buttonColourId,
                         state_.clipLoopEnabled ? theme::accent.withAlpha (0.85f)
                                                : theme::controlFill);
    loopClip_.setColour (juce::TextButton::textColourOffId, theme::text);

    takesTitle_.setColour (juce::Label::textColourId, theme::textMuted);
    takesSignature_ = {};   // the chips captured the old colours
    rebuildTakeButtons();

    repaint();
}

void DetailPanel::updateVisibility()
{
    const bool device = state_.tab == Tab::device;
    const bool clip = ! device;

    trackLabel_.setVisible (true);
    deviceTab_.setVisible (true);
    clipTab_.setVisible (true);
    deviceTab_.setToggleState (device, juce::dontSendNotification);
    clipTab_.setToggleState (clip, juce::dontSendNotification);

    for (auto* component : { (juce::Component*) &instrumentTitle_,
                             (juce::Component*) &instrumentName_,
                             (juce::Component*) &insertsTitle_,
                             (juce::Component*) &editInstrument_,
                             (juce::Component*) &addEffect_ })
        component->setVisible (device);

    deviceView_.setVisible (device);

    const bool clipShown = clip && state_.clipValid;

    for (auto* component : { (juce::Component*) &clipName_,
                             (juce::Component*) &clipKind_,
                             (juce::Component*) &clipTrack_,
                             (juce::Component*) &clipRange_,
                             (juce::Component*) &clipLoop_,
                             (juce::Component*) &clipExtra_,
                             (juce::Component*) &openClip_,
                             (juce::Component*) &loopClip_,
                             (juce::Component*) &duplicateClip_,
                             (juce::Component*) &deleteClip_ })
        component->setVisible (clipShown);

    // One take is not a choice: the TAKES row appears with the second take.
    const bool takesShown = clipShown && takeButtons_.size() > 1;
    takesTitle_.setVisible (takesShown);

    for (auto& button : takeButtons_)
        button->setVisible (takesShown);

    emptyHint_.setVisible (clip && ! state_.clipValid);

    if (editor_ != nullptr)
        editor_->setVisible (clipShown && state_.editorShown);

    if (clipTools_ != nullptr)
        clipTools_->setVisible (clipShown && state_.editorShown);

    if (audioEditor_ != nullptr)
        audioEditor_->setVisible (clipShown && state_.audioEditorShown);
}

bool DetailPanel::isSampleFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac"
        || ext == ".ogg" || ext == ".mp3";
}

bool DetailPanel::isInterestedInDragSource (const SourceDetails& details)
{
    const auto description = details.description.toString();

    if (description.startsWith ("instrument:") || description.startsWith ("effect:"))
        return true;

    return description.startsWith ("file:")
        && isSampleFile (juce::File (description.fromFirstOccurrenceOf ("file:", false, false)));
}

void DetailPanel::itemDragEnter (const SourceDetails& details)
{
    const auto description = details.description.toString();
    dropFileName_ = description.startsWith ("file:")
                        ? juce::File (description.fromFirstOccurrenceOf ("file:", false, false)).getFileName()
                        : juce::String();
    dropActive_ = true;
    repaint();
}

void DetailPanel::itemDragMove (const SourceDetails&)
{
    // The whole strip is one target: nothing moves while the drag is inside it.
}

void DetailPanel::itemDragExit (const SourceDetails&)
{
    dropActive_ = false;
    dropFileName_.clear();
    repaint();
}

void DetailPanel::itemDropped (const SourceDetails& details)
{
    if (const auto description = details.description.toString();
        description.startsWith ("instrument:") || description.startsWith ("effect:"))
    {
        dropActive_ = false;
        dropFileName_.clear();
        repaint();

        if (onBrowserItemDropped)
            onBrowserItemDropped (description);

        return;
    }

    const juce::File file (details.description.toString()
                               .fromFirstOccurrenceOf ("file:", false, false));

    dropActive_ = false;
    dropFileName_.clear();
    repaint();
    dropSampleFile (file, details.localPosition);
}

void DetailPanel::dropSampleFile (const juce::File& file, juce::Point<int> position)
{
    if (! isSampleFile (file) || ! file.existsAsFile())
        return;

    if (drumGrid_.isVisible() && onDrumPadDropped)
    {
        const int pad = drumGrid_.padAt (drumGrid_.getLocalPoint (this, position));

        if (pad >= 0)
        {
            onDrumPadDropped (pad, file);
            return;
        }
    }

    if (onSampleDropped)
        onSampleDropped (file);
}

bool DetailPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
        if (isSampleFile (juce::File (path)))
            return true;

    return false;
}

void DetailPanel::fileDragEnter (const juce::StringArray& files, int, int)
{
    dropFileName_ = juce::File (files[0]).getFileName();
    dropActive_ = true;
    repaint();
}

void DetailPanel::fileDragExit (const juce::StringArray&)
{
    dropActive_ = false;
    dropFileName_.clear();
    repaint();
}

void DetailPanel::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropActive_ = false;
    dropFileName_.clear();
    repaint();

    // The first file goes where it was dropped; on a multisample the rest fill
    // the next free zones (a pad of -1 asks for one).
    bool first = true;

    for (const auto& path : files)
    {
        const juce::File file (path);

        if (! isSampleFile (file))
            continue;

        if (first)
            dropSampleFile (file, { x, y });
        else if (drumGrid_.isVisible() && onDrumPadDropped)
            onDrumPadDropped (-1, file);

        first = false;
    }
}

void DetailPanel::paintOverChildren (juce::Graphics& g)
{
    // A frozen track's devices are in its freeze file (ADR 0125): they stay
    // visible under a cold wash, and the line says how to edit them again.
    if (state_.frozen && state_.tab == Tab::device && ! dropActive_)
    {
        const auto area = deviceView_.getBounds().toFloat();
        g.setColour (theme::soloBlue.withAlpha (0.08f));
        g.fillRoundedRectangle (area, 2.0f);
        g.setColour (theme::soloBlue.withAlpha (0.7f));
        g.drawRoundedRectangle (area.reduced (0.5f), 2.0f, 1.0f);

        const auto hint = getLocalBounds().reduced (10, 7).removeFromBottom (18);
        g.setColour (theme::soloBlue);
        g.setFont (theme::font (10.5f, true));
        g.drawText (TRANS ("Frozen  ·  Unfreeze Track to edit its devices"), hint,
                    juce::Justification::centredRight, false);
    }

    if (! dropActive_)
        return;

    const auto bounds = getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (theme::accent.withAlpha (0.07f));
    g.fillRoundedRectangle (bounds, 3.0f);
    g.setColour (theme::accent);
    g.drawRoundedRectangle (bounds, 3.0f, 2.0f);

    // One line in the corner: what will land where, without covering the cards.
    juce::String text = state_.trackName.isNotEmpty()
                            ? TRANS ("Drop to load {track}'s sampler").replace ("{track}", state_.trackName)
                            : TRANS ("Drop to load the sampler");

    if (dropFileName_.isNotEmpty())
        text += "  ·  "_u + dropFileName_;

    const auto hint = getLocalBounds().reduced (10, 7).removeFromBottom (18);
    g.setColour (theme::accent);
    g.setFont (theme::font (10.5f, true));
    g.drawText (text, hint, juce::Justification::centredRight, false);
}

void DetailPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (bounds, 2.0f);
    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (bounds, 2.0f, 1.0f);

    auto header = getLocalBounds().reduced (8, 6).removeFromTop (22);
    const auto deviceArea = header.removeFromLeft (68);
    header.removeFromLeft (2);
    const auto clipArea = header.removeFromLeft (46);

    // Tab strip: a 2 px accent underline marks the open tab; the labels
    // themselves are the buttons.
    for (const auto& tab : { std::pair<Tab, juce::Rectangle<int>> { Tab::device, deviceArea },
                             std::pair<Tab, juce::Rectangle<int>> { Tab::clip, clipArea } })
    {
        if (state_.tab != tab.first)
            continue;

        g.setColour (theme::accent);
        g.fillRect (tab.second.getX(), tab.second.getBottom() + 2,
                    tab.second.getWidth(), 2);
    }

    // The divider starts after the tab strip: run under the tabs and it reads
    // as a second underline on the closed tab.
    g.setColour (theme::panelBorder.withAlpha (0.65f));
    g.drawHorizontalLine (getLocalBounds().getY() + 34, (float) clipArea.getRight() + 10.0f,
                          (float) getWidth() - 8.0f);

    if (state_.tab == Tab::device && state_.inserts.empty())
    {
        // The empty rack: a recessed slot the size of the device body, with
        // the hint in the middle where the first card will appear.
        auto emptyArea = getLocalBounds().reduced (8, 6);
        emptyArea.removeFromTop (78);

        g.setColour (theme::backgroundTop.interpolatedWith (theme::panel, 0.45f));
        g.fillRoundedRectangle (emptyArea.toFloat(), 2.0f);

        auto textArea = emptyArea.reduced (12, 0);

        g.setColour (theme::text);
        g.setFont (theme::font (11.0f));
        g.drawText (TRANS ("No effects on this track"), textArea.translated (0, -8),
                    juce::Justification::centred, false);

        g.setColour (theme::textMuted);
        g.setFont (theme::font (9.5f));
        g.drawText (TRANS ("Add effect to build the chain"), textArea.translated (0, 10),
                    juce::Justification::centred, false);
    }

    if (state_.tab == Tab::clip)
        paintClipPreview (g);
}

void DetailPanel::paintClipPreview (juce::Graphics& g)
{
    if (previewArea_.isEmpty() || ! state_.clipValid)
        return;

    const auto box = previewArea_.toFloat();
    const auto inner = box.reduced (1.0f);

    // A recessed well, one shade off the panel: the preview is content, not
    // another piece of chrome.
    g.setColour (theme::backgroundTop.interpolatedWith (theme::panel, 0.45f));
    g.fillRoundedRectangle (inner, 3.0f);
    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (inner, 3.0f, 1.0f);

    auto plot = inner.reduced (4.0f);

    if (! state_.previewAvailable)
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (9.5f, true));
        g.drawText (state_.previewAudio ? TRANS ("Audio not loaded") : TRANS ("No note data"),
                    plot, juce::Justification::centred, false);
        return;
    }

    if (state_.previewLoopStart >= 0.0f && state_.previewLoopEnd > state_.previewLoopStart)
    {
        const auto region = juce::Rectangle<float> (
            plot.getX() + plot.getWidth() * state_.previewLoopStart, plot.getY(),
            plot.getWidth() * (state_.previewLoopEnd - state_.previewLoopStart),
            plot.getHeight());
        g.setColour (theme::accent.withAlpha (0.16f));
        g.fillRect (region);
        g.setColour (theme::accent.withAlpha (0.55f));
        g.drawVerticalLine ((int) region.getX(), plot.getY(), plot.getBottom());
        g.drawVerticalLine ((int) region.getRight(), plot.getY(), plot.getBottom());
    }

    if (state_.previewAudio)
    {
        const float mid = plot.getCentreY();
        const float half = plot.getHeight() * 0.47f;
        const auto count = (int) state_.previewPeaks.size();

        g.setColour (state_.previewColour.withAlpha (0.9f));

        for (int i = 0; i < count; ++i)
        {
            const float x = plot.getX() + (float) i / (float) juce::jmax (1, count - 1)
                                                 * plot.getWidth();
            const float peak = juce::jlimit (0.0f, 1.0f, state_.previewPeaks[(std::size_t) i]);
            g.drawVerticalLine ((int) x, mid - peak * half, mid + peak * half);
        }

        g.setColour (state_.previewColour.withAlpha (0.35f));
        g.drawHorizontalLine ((int) mid, plot.getX(), plot.getRight());
        return;
    }

    const auto noteColour = state_.previewColour.withAlpha (0.92f);
    g.setColour (noteColour);

    for (const auto& note : state_.previewNotes)
    {
        const juce::Rectangle<float> rect (
            plot.getX() + note.x * plot.getWidth(),
            plot.getY() + note.y * plot.getHeight(),
            juce::jmax (1.5f, note.w * plot.getWidth()),
            juce::jmax (1.5f, note.h * plot.getHeight()));
        g.fillRoundedRectangle (rect, 1.0f);
    }
}

void DetailPanel::layoutTabs (juce::Rectangle<int> header)
{
    deviceTab_.setBounds (header.removeFromLeft (68).reduced (0, 2));
    header.removeFromLeft (2);
    clipTab_.setBounds (header.removeFromLeft (46).reduced (0, 2));
    hideButton_.setBounds (header.removeFromRight (52).reduced (0, 2));
    trackLabel_.setBounds (header.reduced (0, 2));
}

void DetailPanel::layoutDevice (juce::Rectangle<int> area)
{
    previewArea_ = {};

    auto row = area.removeFromTop (22);
    instrumentTitle_.setBounds (row.removeFromLeft (78));
    editInstrument_.setBounds (row.removeFromRight (58).reduced (0, 1));
    row.removeFromRight (6);
    instrumentName_.setBounds (row);

    area.removeFromTop (4);

    auto titleRow = area.removeFromTop (20);
    addEffect_.setBounds (titleRow.removeFromRight (96).reduced (0, 1));
    titleRow.removeFromRight (8);
    insertsTitle_.setBounds (titleRow);

    area.removeFromTop (4);
    deviceView_.setBounds (area);

    // The scroller takes the overflow sideways.
    const int bodyHeight = std::max (DeviceCard::cellHeight,
                                     area.getHeight() - DeviceCard::titleHeight - 14);
    int x = 0;

    // Every card is laid out at its natural size and then scaled as one
    // piece to the strip height: a taller strip makes the knobs bigger, it
    // never adds rows or empty space (each card fills the strip height).
    const auto place = [&] (DeviceCard& card)
    {
        const int body = card.preferredBodyHeight();
        const int width = card.widthFor (body);
        const int height = body + DeviceCard::titleHeight + 4;
        const float scale = juce::jlimit (0.3f, 2.0f, (float) (bodyHeight + DeviceCard::titleHeight + 4)
                                                          / (float) height);
        card.setTransform ({});
        card.setBounds (0, 0, width, height);
        card.setTransform (juce::AffineTransform::scale (scale).translated ((float) x, 0.0f));
        x += juce::roundToInt ((float) width * scale) + 6;
    };

    // The chain cards are already in signal order, the arpeggiator among them,
    // so this is also the order the audio path uses.
    for (auto& card : midiFxCards_)
        place (*card);

    if (samplerCard_ != nullptr)
        place (*samplerCard_);

    drumGrid_.setVisible (! state_.drumPads.empty());

    if (drumGrid_.isVisible())
    {
        const int side = bodyHeight + DeviceCard::titleHeight + 4;
        drumGrid_.setBounds (x, 0, side + side / 2, side);
        x += drumGrid_.getWidth() + 6;
    }

    for (auto& card : cards_)
        place (*card);

    deviceStrip_.setSize (std::max (x, area.getWidth()), std::max (0, area.getHeight() - 10));
}

void DetailPanel::setInsertValues (int index, const std::vector<float>& values)
{
    if (index < 0 || index >= (int) state_.inserts.size())
        return;

    state_.inserts[(std::size_t) index].values = values;

    if (index < (int) cards_.size())
        cards_[(std::size_t) index]->setValues (values);
}

void DetailPanel::rebuildCards()
{
    if (drumGrid_.getParentComponent() == nullptr)
    {
        deviceStrip_.addChildComponent (drumGrid_);
        drumGrid_.onPadClicked = [this] (int pad) { if (onDrumPadClicked) onDrumPadClicked (pad); };
        drumGrid_.onPadCleared = [this] (int pad) { if (onDrumPadCleared) onDrumPadCleared (pad); };
        drumGrid_.onPadChoose = [this] (int pad) { if (onDrumPadChoose) onDrumPadChoose (pad); };
        drumGrid_.onKitMenu = [this] { if (onDrumKitMenu) onDrumKitMenu(); };
    }

    drumGrid_.kitMenuEnabled = state_.samplerType != nullptr && state_.samplerType->typeId == "drumrack";
    drumGrid_.setPads (state_.drumPads, state_.drumSelected);

    // Rebuild only when the chain's shape changed; otherwise just push the
    // values, so a knob being dragged keeps its mouse grab.
    juce::String signature;

    signature << (state_.samplerType != nullptr
                      ? "sampler:" + state_.samplerType->typeId + ":" + state_.samplerName
                      : juce::String())
              << "#" << (state_.midiEffectType != nullptr
                             ? (state_.midiEffectBypass ? "midi-off" : "midi-on") : "") << "#";

    // The chain's shape: kinds and bypass flags, never knob values, so a drag
    // keeps the card (and its mouse grab).
    for (const auto& row : state_.midiFx)
        signature << row.key << ';';

    signature << "#";

    for (const auto& insert : state_.inserts)
        signature << juce::String (insert.key) << '|' << insert.name << '|'
                  << insert.tooltip << (insert.bypass ? "|b;" : "|a;");

    const auto pushSampler = [this]
    {
        if (samplerCard_ == nullptr)
            return;

        samplerCard_->setValues (state_.samplerValues);

        // Only the sampler has a waveform (PhlySynth uses the same card slot).
        if (state_.samplerType == nullptr || state_.samplerType->typeId != "sampler")
            return;

        const float start = state_.samplerValues.size() > 1 ? state_.samplerValues[0] : 0.0f;
        const float end = state_.samplerValues.size() > 1 ? state_.samplerValues[1] : 1.0f;
        const auto& v = state_.samplerValues;
        const bool loopOn = v.size() > 11 && v[9] >= 0.5f;
        samplerCard_->setWaveform (state_.samplerPeaks, start, end,
                                   loopOn ? v[10] : -1.0f, loopOn ? v[11] : -1.0f);
    };

    if (signature == cardsSignature_ && cards_.size() == state_.inserts.size())
    {
        for (std::size_t i = 0; i < cards_.size(); ++i)
            cards_[i]->setValues (state_.inserts[i].values);

        for (std::size_t i = 0; i < midiFxCards_.size() && i < state_.midiFx.size(); ++i)
            midiFxCards_[i]->setValues (state_.midiFx[i].arp ? state_.midiEffectValues
                                                            : state_.midiFx[i].values);

        pushSampler();
        return;
    }

    cardsSignature_ = signature;
    selectedCard_ = nullptr;
    cards_.clear();
    samplerCard_.reset();
    midiEffectCard_ = nullptr;
    midiFxCards_.clear();

    // One card per chain entry, in signal order: the arpeggiator's row is a
    // card of its own and the move arrows work on both, so the chain can be
    // rearranged from the strip the same way audio inserts are. A device's
    // slot is its index among the devices, which is what the owner's handlers
    // and the control blocks use.
    const int chainCount = (int) state_.midiFx.size();
    int deviceSlot = 0;

    for (int pos = 0; pos < chainCount; ++pos)
    {
        const auto& row = state_.midiFx[(std::size_t) pos];
        const bool canLeft = pos > 0;
        const bool canRight = pos + 1 < chainCount;   // the instrument card is the wall

        if (row.arp)
        {
            if (state_.midiEffectType == nullptr)
                continue;

            auto card = std::make_unique<DeviceCard> (state_.midiEffectType->displayName,
                                                      state_.midiEffectType, false,
                                                      state_.midiEffectBypass, canLeft, canRight);
            card->setValues (state_.midiEffectValues);
            card->onParam = [this] (int param, float value, bool end)
            {
                if (onMidiEffectParam)
                    onMidiEffectParam (param, value, end);
            };
            card->onBypass = [this] { if (onMidiEffectBypass) onMidiEffectBypass(); };
            card->onRemove = [this] { if (onMidiEffectRemove) onMidiEffectRemove(); };
            card->onLeft = [this, pos] { if (onMidiFxMove) onMidiFxMove (pos, -1); };
            card->onRight = [this, pos] { if (onMidiFxMove) onMidiFxMove (pos, 1); };
            deviceStrip_.addAndMakeVisible (*card);
            midiEffectCard_ = card.get();
            midiFxCards_.push_back (std::move (card));
            continue;
        }

        if (row.type == nullptr)
            continue;

        const int slot = deviceSlot++;

        auto card = std::make_unique<DeviceCard> (row.type->displayName, row.type, false,
                                                  row.bypass, canLeft, canRight);
        card->setValues (row.values);

        // The sequencer's 37 cells are the five settings plus a note / on pair
        // per step; its STEP chip opens the pattern page (ADR 0122).
        if (row.type->typeId == "midifx-seq")
            card->showStepsPage (midiFxKnobCount, midiFxSeqStepsFrom, true);

        card->onParam = [this, slot] (int param, float value, bool end)
        {
            if (onMidiFxParam)
                onMidiFxParam (slot, param, value, end);
        };
        card->onBypass = [this, slot] { if (onMidiFxBypass) onMidiFxBypass (slot); };
        card->onRemove = [this, slot] { if (onMidiFxRemove) onMidiFxRemove (slot); };
        card->onLeft = [this, pos] { if (onMidiFxMove) onMidiFxMove (pos, -1); };
        card->onRight = [this, pos] { if (onMidiFxMove) onMidiFxMove (pos, 1); };

        // A live MIDI effect carries factory presets (MidiFx.h) and gets the
        // same Preset chip an audio effect card has. The chip names the device
        // by its slot, so a card that moved still drives the right one.
        if (const auto kind = midiFxKindFromId (row.type->typeId.toStdString().substr (7));
            kind.has_value() && ! midiFxPresets (*kind).empty())
        {
            card->onPresetMenu = [this, slot] { if (onMidiFxPresetMenu) onMidiFxPresetMenu (slot); };
            card->showPresetButton();
        }

        // The step sequencer (ADR 0122): Random draws a new pattern and the
        // < > arrows browse its factory patterns (SHIFT+arrow moves the card).
        if (row.type->typeId == "midifx-seq")
        {
            card->onRandom = [this, slot] { if (onMidiFxRandom) onMidiFxRandom (slot); };
            card->onPresetStep = [this, slot] (int direction)
            {
                if (onMidiFxPresetStep)
                    onMidiFxPresetStep (slot, direction);
            };
            card->showRandomButton (TRANS ("A new random pattern (CTRL+Z undoes it)"));
            card->showPresetArrows();
        }
        deviceStrip_.addAndMakeVisible (*card);
        midiFxCards_.push_back (std::move (card));
    }

    if (state_.samplerType != nullptr)
    {
        samplerCard_ = std::make_unique<DeviceCard> (state_.samplerName.isEmpty()
                                                         ? state_.samplerType->displayName
                                                         : state_.samplerType->displayName + "  ·  "_u + state_.samplerName,
                                                     state_.samplerType, false, false, false, false);
        samplerCard_->onParam = [this] (int param, float value, bool end)
        {
            if (onSamplerParam)
                onSamplerParam (param, value, end);
        };

        if (state_.samplerType->typeId == "phlysynth")
        {
            samplerCard_->onPresetMenu = [this] { if (onInstrumentPresets) onInstrumentPresets(); };
            samplerCard_->onRandom = [this] { if (onInstrumentRandom) onInstrumentRandom(); };
            samplerCard_->onPresetStep = [this] (int d) { if (onInstrumentPresetStep) onInstrumentPresetStep (d); };
            samplerCard_->onArpPage = [this] (bool open) { synthArpPage_ = open; };
            samplerCard_->showPresetButtons();
            samplerCard_->showArpPage (synthCardArpFrom, synthCardStepsFrom, synthArpPage_);
        }
        else if (state_.samplerType->typeId == "sampler")
        {
            // The Sampler's factory bank (InstrumentPresets.h) gets the same
            // Preset chip a stock effect card has, plus the < > arrows.
            samplerCard_->onPresetMenu = [this]
            {
                if (onInstrumentPresetMenu)
                    onInstrumentPresetMenu();
            };
            samplerCard_->onPresetStep = [this] (int d)
            {
                if (onInstrumentBankStep)
                    onInstrumentBankStep (d);
            };
            samplerCard_->showPresetStep();   // the chip and the < > arrows
        }
        deviceStrip_.addAndMakeVisible (*samplerCard_);
        pushSampler();
    }

    for (int i = 0; i < (int) state_.inserts.size(); ++i)
    {
        const auto& insert = state_.inserts[(std::size_t) i];
        auto card = std::make_unique<DeviceCard> (insert.name, insert.phlyType, insert.plugin,
                                                  insert.bypass, i > 0,
                                                  i + 1 < (int) state_.inserts.size());
        card->setTitleTooltip (insert.tooltip);
        card->setValues (insert.values);

        if (insert.phlyType != nullptr && insert.phlyType->typeId == "convolve")
        {
            card->onLoadIr = [this, id = insert.id]
            {
                if (onLoadInsertIr)
                    onLoadInsertIr (id);
            };
            card->onClearIr = [this, id = insert.id]
            {
                if (onClearInsertIr)
                    onClearInsertIr (id);
            };
            card->showIrButtons (insert.tooltip.isNotEmpty());
        }

        // A stock effect with factory presets gets the Preset control; a card
        // without presets (a plugin, a device with no bank) shows no button.
        if (insert.phlyType != nullptr
            && ! effectPresets (insert.phlyType->typeId.toStdString()).empty())
        {
            card->onPresetMenu = [this, i] { if (onInsertPresetMenu) onInsertPresetMenu (i); };
            card->showPresetButton();
        }

        // Every stock effect can roll a random patch (a VST3 has its own UI).
        if (insert.phlyType != nullptr && phlyCanRandomize (*insert.phlyType))
        {
            card->onRandom = [this, i] { if (onInsertRandom) onInsertRandom (i); };
            card->showRandomButton();
        }

        card->onBypass = [this, i] { if (onToggleBypass) onToggleBypass (i); };
        card->onEdit = [this, i] { if (onOpenInsertEditor) onOpenInsertEditor (i); };
        card->onLeft = [this, i] { if (onMoveInsertUp) onMoveInsertUp (i); };
        card->onRight = [this, i] { if (onMoveInsertDown) onMoveInsertDown (i); };
        card->onRemove = [this, i] { if (onRemoveInsert) onRemoveInsert (i); };
        card->onParam = [this, i] (int param, float value, bool end)
        {
            if (onInsertParam)
                onInsertParam (i, param, value, end);
        };
        card->onAutomate = [this, i] (int param)
        {
            if (onInsertAutomate)
                onInsertAutomate (i, param);
        };
        deviceStrip_.addAndMakeVisible (*card);
        cards_.push_back (std::move (card));
    }

    for (auto* child : deviceStrip_.getChildren())
        if (auto* card = dynamic_cast<DeviceCard*> (child))
            card->onSelect = [this, card] { selectCard (card); };

    resized();
}

void DetailPanel::selectCard (DeviceCard* card)
{
    if (selectedCard_ != nullptr)
        selectedCard_->setSelected (false);

    selectedCard_ = card;

    if (card != nullptr)
        card->setSelected (true);
}

void DetailPanel::clearDeviceSelection()
{
    selectCard (nullptr);
}

void DetailPanel::deleteSelectedDevice()
{
    if (selectedCard_ == nullptr)
        return;

    // The handler rebuilds the cards (and destroys this one): take it first.
    const auto remove = selectedCard_->onRemove;
    selectCard (nullptr);

    if (remove)
        remove();
}

void DetailPanel::rebuildTakeButtons()
{
    // Chips are rebuilt only when the list changes shape; the active one is
    // recoloured in place, so clicking a take never removes the button that
    // received the click.
    juce::String signature;

    for (const auto& name : state_.takeNames)
        signature << name << '|';

    if (signature != takesSignature_ || takeButtons_.size() != state_.takeNames.size())
    {
        takesSignature_ = signature;
        takeButtons_.clear();

        for (int i = 0; i < (int) state_.takeNames.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton> (state_.takeNames[(std::size_t) i]);
            styleChip (*button, state_.takeNames[(std::size_t) i], theme::controlFill,
                       theme::accent, theme::text);
            button->onClick = [this, i] { if (onSelectTake) onSelectTake (i); };
            addAndMakeVisible (*button);
            takeButtons_.push_back (std::move (button));
        }
    }

    for (int i = 0; i < (int) takeButtons_.size(); ++i)
    {
        auto& button = *takeButtons_[(std::size_t) i];

        // Row 0 is the take the clip plays right now (ADR 0077): the active
        // take lives in the clip's own fields, never in the take list.
        const bool active = i == 0;
        button.setColour (juce::TextButton::buttonColourId,
                          active ? theme::accent.withAlpha (0.85f) : theme::controlFill);
        button.setColour (juce::TextButton::textColourOffId,
                          active ? juce::Colours::black : theme::text);
        button.setTooltip (i < (int) state_.takeHints.size() ? state_.takeHints[(std::size_t) i]
                                                             : juce::String());
    }

    takesTitle_.setText (state_.takeSummary, juce::dontSendNotification);
}

void DetailPanel::layoutTakes (juce::Rectangle<int> area)
{
    takesTitle_.setBounds (area.removeFromTop (14));
    area.removeFromTop (2);

    const int count = (int) takeButtons_.size();

    if (count == 0)
        return;

    const int gap = 4;
    const int width = juce::jlimit (26, 62, (area.getWidth() - gap * (count - 1)) / juce::jmax (1, count));
    int x = area.getX();

    for (auto& button : takeButtons_)
    {
        button->setBounds (x, area.getY(), width, 22);
        x += width + gap;
    }
}

void DetailPanel::layoutClip (juce::Rectangle<int> area)
{
    emptyHint_.setBounds (area);

    // TAKES runs under the whole strip: seventeen chips do not fit a side
    // column, and the row is the same place whichever editor is open.
    const bool takesShown = state_.clipValid && takeButtons_.size() > 1;
    juce::Rectangle<int> takeRow;

    if (takesShown)
        takeRow = area.removeFromBottom (40);

    juce::Component* activeEditor = state_.editorShown ? editor_
                                   : state_.audioEditorShown ? audioEditor_
                                                             : nullptr;

    if (activeEditor != nullptr)
    {
        // Clip View: properties in a narrow column, the editor gets the rest
        // of the strip (piano roll for patterns, sample editor for audio).
        auto column = area.removeFromLeft (212);
        area.removeFromLeft (8);
        activeEditor->setBounds (area);
        previewArea_ = {};

        clipName_.setBounds (column.removeFromTop (20));
        clipKind_.setBounds (column.removeFromTop (16));
        column.removeFromTop (2);
        clipTrack_.setBounds (column.removeFromTop (16));
        clipRange_.setBounds (column.removeFromTop (16));
        clipLoop_.setBounds (column.removeFromTop (16));
        clipExtra_.setBounds (column.removeFromTop (16));
        column.removeFromTop (8);

        auto firstRow = column.removeFromTop (24);
        openClip_.setBounds (firstRow.removeFromLeft (100).reduced (0, 1));
        firstRow.removeFromLeft (6);
        loopClip_.setBounds (firstRow.reduced (0, 1));
        column.removeFromTop (6);

        auto secondRow = column.removeFromTop (24);
        duplicateClip_.setBounds (secondRow.removeFromLeft (100).reduced (0, 1));
        secondRow.removeFromLeft (6);
        deleteClip_.setBounds (secondRow.reduced (0, 1));

        if (clipTools_ != nullptr && activeEditor == editor_)
        {
            column.removeFromTop (8);
            clipTools_->setBounds (column);
        }

        if (takesShown)
            layoutTakes (takeRow);

        return;
    }

    auto right = area.removeFromRight (216);
    auto left = area;

    clipName_.setBounds (left.removeFromTop (20));

    auto kindRow = left.removeFromTop (16);
    clipKind_.setBounds (kindRow);

    left.removeFromTop (2);
    clipTrack_.setBounds (left.removeFromTop (16));
    clipRange_.setBounds (left.removeFromTop (16));
    clipLoop_.setBounds (left.removeFromTop (16));
    clipExtra_.setBounds (left.removeFromTop (16));

    // The preview is a wide strip under the text: notes and waveforms are
    // read left-to-right, so the width matters more than the height.
    left.removeFromTop (4);
    previewArea_ = left.getHeight() >= 26 ? left : juce::Rectangle<int>();

    right.removeFromLeft (8);

    auto firstRow = right.removeFromTop (24);
    openClip_.setBounds (firstRow.removeFromLeft (86).reduced (0, 1));
    firstRow.removeFromLeft (6);
    loopClip_.setBounds (firstRow.removeFromLeft (70).reduced (0, 1));

    right.removeFromTop (6);

    auto secondRow = right.removeFromTop (24);
    duplicateClip_.setBounds (secondRow.removeFromLeft (110).reduced (0, 1));
    secondRow.removeFromLeft (6);
    deleteClip_.setBounds (secondRow.removeFromLeft (80).reduced (0, 1));

    if (takesShown)
        layoutTakes (takeRow);
}

void DetailPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    layoutTabs (area.removeFromTop (22));

    area.removeFromTop (6);

    if (state_.tab == Tab::device)
        layoutDevice (area);
    else
        layoutClip (area);
}

} // namespace phree::m3
