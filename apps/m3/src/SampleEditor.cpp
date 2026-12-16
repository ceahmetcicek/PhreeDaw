#include "SampleEditor.h"

#include "Warp.h"
#include <cmath>

namespace phree::m3
{

namespace
{
    constexpr std::int64_t minViewSamples = 64;

    constexpr PitchScale pitchMenuScales[] = {
        PitchScale::major,
        PitchScale::naturalMinor,
        PitchScale::harmonicMinor,
        PitchScale::melodicMinor,
        PitchScale::pentatonicMajor,
        PitchScale::pentatonicMinor,
        PitchScale::dorian,
        PitchScale::phrygian,
        PitchScale::lydian,
        PitchScale::mixolydian,
        PitchScale::locrian
    };

    constexpr int pitchMenuScaleCount =
        (int) (sizeof (pitchMenuScales) / sizeof (pitchMenuScales[0]));

    void styleChip (juce::TextButton& button, juce::Colour off, juce::Colour on,
                    juce::Colour textColour)
    {
        button.setClickingTogglesState (false);
        button.setWantsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonColourId, off);
        button.setColour (juce::TextButton::buttonOnColourId, on);
        button.setColour (juce::TextButton::textColourOffId, textColour);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    }

    juce::String secondsText (std::int64_t samples, double sampleRate)
    {
        const double seconds = sampleRate > 0.0 ? (double) samples / sampleRate : 0.0;
        return juce::String (seconds, 2) + " s";
    }
} // namespace

SampleEditor::SampleEditor()
{
    trim_.setTooltip (TRANS ("Trim the clip to the selection"));
    loop_.setTooltip (TRANS ("Loop the selected part of the clip"));
    warp_.setTooltip (TRANS ("Stretch the clip to the project tempo without changing pitch"));

    for (auto* button : { &trim_, &loop_, &warp_ })
        addAndMakeVisible (*button);

    trim_.onClick = [this]
    {
        if (selectionTo() > selectionFrom() && onTrim)
            onTrim (selectionFrom(), selectionTo());
    };

    loop_.onClick = [this]
    {
        if (selectionTo() > selectionFrom() && onLoop)
            onLoop (selectionFrom(), selectionTo());
    };

    warp_.onClick = [this]
    {
        if (! state_.valid)
            return;

        auto warp = state_.warp;
        warp.enabled = ! warp.enabled;

        if (onWarp)
            onWarp (warp);
    };

    bpmLabel_.setText (TRANS ("Original BPM"), juce::dontSendNotification);
    bpmLabel_.setJustificationType (juce::Justification::centredRight);
    bpmLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (bpmLabel_);

    bpm_.setSliderStyle (juce::Slider::IncDecButtons);
    bpm_.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 54, 20);
    bpm_.setRange (model::minWarpBpm, model::maxWarpBpm, 0.1);
    bpm_.setNumDecimalPlacesToDisplay (1);
    bpm_.setWantsKeyboardFocus (true);
    bpm_.setTooltip (TRANS ("Tempo the audio was recorded at; the clip is stretched by originalBpm / project tempo"));

    bpm_.onDragStart = [this] { bpmDragging_ = true; };
    bpm_.onDragEnd = [this] { bpmDragging_ = false; commitBpm(); };
    bpm_.onValueChange = [this]
    {
        updateRatioLabel();

        if (! bpmDragging_)
            commitBpm();
    };
    addAndMakeVisible (bpm_);

    // Manual stretch (ADR 0094): a multiplier on top of originalBpm / tempo,
    // so a clip can be pulled to a speed the project tempo does not imply.
    stretchLabel_.setText (TRANS ("Stretch"), juce::dontSendNotification);
    stretchLabel_.setJustificationType (juce::Justification::centredRight);
    stretchLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (stretchLabel_);

    stretch_.setSliderStyle (juce::Slider::IncDecButtons);
    stretch_.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 48, 20);
    stretch_.setRange (model::minWarpStretch, model::maxWarpStretch, 0.01);
    stretch_.setNumDecimalPlacesToDisplay (2);
    stretch_.setWantsKeyboardFocus (true);
    stretch_.setTooltip (TRANS ("Manual speed multiplier on top of originalBpm / project tempo (x1 = follow the tempo)"));

    stretch_.onDragStart = [this] { stretchDragging_ = true; };
    stretch_.onDragEnd = [this] { stretchDragging_ = false; commitStretch(); };
    stretch_.onValueChange = [this]
    {
        updateRatioLabel();

        if (! stretchDragging_)
            commitStretch();
    };
    addAndMakeVisible (stretch_);

    // WARP anchors (ADR 0094): MARK makes waveform clicks place and drag them.
    mark_.setClickingTogglesState (true);
    mark_.setTooltip (TRANS ("Click the waveform to pin a source point to a content position; drag an anchor to move it, right click removes it"));

    mark_.onClick = [this]
    {
        markMode_ = mark_.getToggleState();
        repaint();
    };
    addAndMakeVisible (mark_);

    ratioLabel_.setJustificationType (juce::Justification::centredLeft);
    ratioLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (ratioLabel_);

    // Slicing (ADR 0084): SLICE toggles marker mode, DETECT fills markers from
    // the transient detector, SPLIT applies them as one undoable clip split.
    sliceModeButton_.setTooltip (TRANS ("Click the waveform to add or remove slice markers"));
    detect_.setTooltip (TRANS ("Find transients and show them as slice markers"));
    anchors_.setTooltip (TRANS ("Find transients and pin them to the 1/16 grid as warp anchors (replaces the clip's anchors, one undo step)"));

    slice_.setTooltip (TRANS ("Split the clip at the markers (one undo step)"));
    toMidi_.setTooltip (TRANS ("Turn the markers into notes on a new MIDI track"));

    for (auto* button : { &sliceModeButton_, &detect_, &anchors_, &slice_, &toMidi_ })
        addAndMakeVisible (*button);

    sliceModeButton_.onClick = [this]
    {
        sliceMode_ = sliceModeButton_.getToggleState();

        if (sliceMode_)
        {
            // A click means "mark", not "start a new selection".
            selectionStart_ = 0;
            selectionEnd_ = 0;
        }

        refreshControls();
        repaint();
    };

    detect_.onClick = [this]
    {
        if (onDetect)
            setSliceMarkers (onDetect ((float) sensitivity_.getValue()));
    };

    anchors_.onClick = [this]
    {
        if (onWarpAnchors)
            onWarpAnchors ((float) sensitivity_.getValue());
    };

    slice_.onClick = [this]
    {
        if (! markers_.empty() && onSlice)
            onSlice (markers_);
    };

    // ADR 0088: aynı işaretler nota başlangıcı olur; audio clip değişmez.
    toMidi_.onClick = [this]
    {
        if (! markers_.empty() && onToMidi)
            onToMidi (markers_);
    };

    // ADR 0099: the selected range is the noise print for Denoise; Declick
    // repairs the selection, or the whole clip when nothing is selected.
    denoise_.setTooltip (TRANS ("Remove the noise in the selected range from the whole clip (select noise only, then press Denoise)"));

    declick_.setTooltip (TRANS ("Rebuild short clicks in the selection, or in the whole clip"));
    // ADR 0102: offline, monophonic snap; the whole clip when nothing is
    // selected. The menu picks chromatic, a major/minor scale or a mode, and
    // the clip gets a new file, like the two repairs beside it.
    pitch_.setTooltip (TRANS ("Click to choose chromatic, a scale or a mode, then snap a monophonic selection (or the whole clip) to it; writes a new clip file"));



    for (auto* button : { &denoise_, &declick_, &pitch_ })
        addAndMakeVisible (*button);

    strengthLabel_.setText (TRANS ("Strength"), juce::dontSendNotification);
    strengthLabel_.setJustificationType (juce::Justification::centredRight);
    strengthLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (strengthLabel_);

    strength_.setSliderStyle (juce::Slider::LinearHorizontal);
    strength_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
    strength_.setRange (0.0, 100.0, 1.0);
    strength_.setValue (100.0, juce::dontSendNotification);
    strength_.setTextValueSuffix (" %");
    strength_.setTooltip (TRANS ("How much of the measured correction to apply: 100% snaps to the target, 50% moves half way"));

    addAndMakeVisible (strength_);

    denoise_.onClick = [this]
    {
        if (selectionTo() > selectionFrom() && onDenoise)
            onDenoise (selectionFrom(), selectionTo());
    };

    declick_.onClick = [this]
    {
        if (onDeclick)
            onDeclick (selectionFrom(), selectionTo());
    };

    pitch_.onClick = [this]
    {
        if (! onPitch)
            return;

        const auto from = selectionFrom();
        const auto to = selectionTo();
        juce::Component::SafePointer<SampleEditor> safe (this);

        static const char* const noteNames[] = {
            "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
        };

        juce::PopupMenu menu;
        menu.addSectionHeader (TRANS ("Correct pitch to"));
        menu.addItem (1, TRANS ("Nearest semitone (chromatic)"));

        // Scale first, key second: eleven scales would make twelve root menus
        // if the old root-first layout were kept.
        for (int scaleIndex = 0; scaleIndex < pitchMenuScaleCount; ++scaleIndex)
        {
            juce::PopupMenu roots;

            for (int root = 0; root < 12; ++root)
                roots.addItem (100 + scaleIndex * 12 + root, noteNames[root]);

            menu.addSubMenu (pitchScaleLabel (pitchMenuScales[scaleIndex]), roots);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pitch_),
                            [safe, from, to] (int result)
        {
            if (safe == nullptr || result == 0)
                return;

            auto scale = PitchScale::chromatic;
            int root = 0;

            if (result >= 100)
            {
                const int scaleIndex = (result - 100) / 12;
                root = (result - 100) % 12;

                if (scaleIndex >= 0 && scaleIndex < pitchMenuScaleCount)
                    scale = pitchMenuScales[scaleIndex];
            }

            if (safe->onPitch)
                safe->onPitch (from, to, scale, root, (float) (safe->strength_.getValue() / 100.0));
        });
    };

    cleanLabel_.setJustificationType (juce::Justification::centredLeft);
    cleanLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (cleanLabel_);

    sensitivityLabel_.setText (TRANS ("Sens"), juce::dontSendNotification);
    sensitivityLabel_.setJustificationType (juce::Justification::centredRight);
    sensitivityLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (sensitivityLabel_);

    sensitivity_.setSliderStyle (juce::Slider::LinearHorizontal);
    sensitivity_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
    sensitivity_.setRange (0.0, 1.0, 0.01);
    sensitivity_.setValue (0.5, juce::dontSendNotification);
    sensitivity_.setTooltip (TRANS ("Detection sensitivity: higher finds quieter hits"));
    addAndMakeVisible (sensitivity_);

    markerLabel_.setJustificationType (juce::Justification::centredLeft);
    markerLabel_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (markerLabel_);

    refreshThemeColours();
}

void SampleEditor::refreshThemeColours()
{
    styleChip (trim_, theme::controlFill, theme::accent, theme::text);
    styleChip (loop_, theme::controlFill, theme::accent, theme::text);
    styleChip (warp_, theme::controlFill, theme::accent, theme::text);
    styleChip (sliceModeButton_, theme::controlFill, theme::accent, theme::text);
    styleChip (detect_, theme::controlFill, theme::accent, theme::text);
    styleChip (slice_, theme::controlFill, theme::accent, theme::text);
    styleChip (toMidi_, theme::controlFill, theme::accent, theme::text);
    styleChip (denoise_, theme::controlFill, theme::accent, theme::text);
    styleChip (declick_, theme::controlFill, theme::accent, theme::text);
    styleChip (pitch_, theme::controlFill, theme::accent, theme::text);

    strengthLabel_.setFont (theme::font (9.5f, true));
    strengthLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    strength_.setColour (juce::Slider::backgroundColourId, theme::controlFill);
    strength_.setColour (juce::Slider::trackColourId, theme::accent.withAlpha (0.35f));
    strength_.setColour (juce::Slider::thumbColourId, theme::accentBright);
    strength_.setColour (juce::Slider::textBoxTextColourId, theme::text);
    strength_.setColour (juce::Slider::textBoxBackgroundColourId, theme::controlFill);
    strength_.setColour (juce::Slider::textBoxOutlineColourId, theme::panelBorder);
    sliceModeButton_.setClickingTogglesState (true);
    warp_.setColour (juce::TextButton::buttonColourId,
                     state_.warp.enabled ? theme::accent.withAlpha (0.85f) : theme::controlFill);

    bpmLabel_.setFont (theme::font (9.5f, true));
    bpmLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    ratioLabel_.setFont (theme::font (9.5f, true));
    ratioLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    sensitivityLabel_.setFont (theme::font (9.5f, true));
    sensitivityLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    markerLabel_.setFont (theme::font (9.5f, true));
    markerLabel_.setColour (juce::Label::textColourId, theme::textMuted);
    cleanLabel_.setFont (theme::font (9.5f, true));
    cleanLabel_.setColour (juce::Label::textColourId, theme::textMuted);

    bpm_.setColour (juce::Slider::backgroundColourId, theme::controlFill);
    bpm_.setColour (juce::Slider::trackColourId, theme::accent.withAlpha (0.35f));
    bpm_.setColour (juce::Slider::thumbColourId, theme::accentBright);
    bpm_.setColour (juce::Slider::textBoxTextColourId, theme::text);
    bpm_.setColour (juce::Slider::textBoxBackgroundColourId, theme::controlFill);
    bpm_.setColour (juce::Slider::textBoxOutlineColourId, theme::panelBorder);

    sensitivity_.setColour (juce::Slider::backgroundColourId, theme::controlFill);
    sensitivity_.setColour (juce::Slider::trackColourId, theme::accent.withAlpha (0.35f));
    sensitivity_.setColour (juce::Slider::thumbColourId, theme::accentBright);
    sensitivity_.setColour (juce::Slider::textBoxTextColourId, theme::text);
    sensitivity_.setColour (juce::Slider::textBoxBackgroundColourId, theme::controlFill);
    sensitivity_.setColour (juce::Slider::textBoxOutlineColourId, theme::panelBorder);

    repaint();
}

void SampleEditor::setState (State state)
{
    const bool differentClip = state.clipId != state_.clipId;
    const bool lengthChanged = state.contentLength != state_.contentLength;
    state_ = std::move (state);
    committedWarp_ = state_.warp;

    if (differentClip)
    {
        selectionStart_ = 0;
        selectionEnd_ = 0;
        viewStart_ = 0;
        viewLength_ = std::max<std::int64_t> (1, state_.contentLength);
    }
    else if (lengthChanged)
    {
        selectionStart_ = std::clamp<std::int64_t> (selectionStart_, 0, state_.contentLength);
        selectionEnd_ = std::clamp<std::int64_t> (selectionEnd_, 0, state_.contentLength);
        viewLength_ = std::clamp<std::int64_t> (viewLength_, 1,
                                                std::max<std::int64_t> (1, state_.contentLength));
    }

    // Markers are content positions: another clip, or another rendered
    // content length (warp on/off), makes them meaningless.
    if (differentClip || lengthChanged)
        markers_.clear();

    clampView();
    refreshControls();
    repaint();
}

void SampleEditor::setSliceMarkers (std::vector<std::int64_t> markers)
{
    // Only markers inside the clip's placement can do anything: a split at an
    // exact edge would make an empty clip, so neither the detector nor a
    // click is allowed to leave one there.
    markers.erase (std::remove_if (markers.begin(), markers.end(),
                                   [this] (std::int64_t marker)
                                   {
                                       return marker < state_.offset
                                           || marker >= state_.offset + state_.length
                                           || marker > state_.contentLength;
                                   }),
                   markers.end());
    std::sort (markers.begin(), markers.end());
    markers.erase (std::unique (markers.begin(), markers.end()), markers.end());

    markers_ = std::move (markers);
    refreshControls();
    repaint();
}

void SampleEditor::refreshControls()
{
    const bool valid = state_.valid && state_.contentLength > 0;
    const bool hasSelection = valid && selectionTo() > selectionFrom();

    trim_.setEnabled (hasSelection);
    loop_.setEnabled (hasSelection);
    warp_.setEnabled (valid);
    bpm_.setEnabled (valid);

    sliceModeButton_.setEnabled (valid);
    detect_.setEnabled (valid);
    anchors_.setEnabled (valid && state_.warp.enabled);
    slice_.setEnabled (valid && ! markers_.empty());
    toMidi_.setEnabled (valid && ! markers_.empty());
    denoise_.setEnabled (hasSelection);
    declick_.setEnabled (valid);
    pitch_.setEnabled (valid);
    strength_.setEnabled (valid);
    strengthLabel_.setEnabled (valid);
    sensitivity_.setEnabled (valid);

    cleanLabel_.setText (hasSelection
                             ? TRANS ("Noise print {duration}").replace ("{duration}", secondsText (selectionTo() - selectionFrom(), state_.sampleRate))

                             : TRANS ("Select a noise-only range for Denoise"),
                         juce::dontSendNotification);
    sliceModeButton_.setToggleState (sliceMode_, juce::dontSendNotification);

    markerLabel_.setText (markers_.empty()
                              ? TRANS ("no markers")
                              : TRANS ("{count} markers").replace ("{count}", juce::String (markers_.size())),
                          juce::dontSendNotification);

    warp_.setToggleState (state_.warp.enabled, juce::dontSendNotification);
    warp_.setColour (juce::TextButton::buttonColourId,
                     state_.warp.enabled ? theme::accent.withAlpha (0.85f) : theme::controlFill);

    mark_.setEnabled (valid && state_.warp.enabled);
    mark_.setToggleState (markMode_ && state_.warp.enabled, juce::dontSendNotification);
    stretch_.setEnabled (valid);
    stretchLabel_.setEnabled (valid);

    if (std::abs (bpm_.getValue() - state_.warp.originalBpm) > 1.0e-9)
        bpm_.setValue (state_.warp.originalBpm, juce::dontSendNotification);

    if (std::abs (stretch_.getValue() - state_.warp.stretch) > 1.0e-9)
        stretch_.setValue (state_.warp.stretch, juce::dontSendNotification);

    updateRatioLabel();
}

double SampleEditor::baseRatio() const noexcept
{
    if (! state_.warp.enabled || ! (state_.projectTempo > 0.0))
        return 1.0;

    return state_.warp.originalBpm / state_.projectTempo * state_.warp.stretch;
}

int SampleEditor::warpMarkerAt (float x) const
{
    const auto plotWidth = std::max (1.0f, waveformArea_.toFloat().reduced (3.0f).getWidth());
    const auto tolerance = std::max<std::int64_t> (
        1, (std::int64_t) std::ceil ((double) viewLength_ * 4.0 / (double) plotWidth));

    int best = -1;
    std::int64_t bestDistance = tolerance + 1;

    for (std::size_t i = 0; i < state_.warp.markers.size(); ++i)
    {
        const auto distance = std::llabs (state_.warp.markers[i].content - sampleAt (x));

        if (distance <= tolerance && distance < bestDistance)
        {
            bestDistance = distance;
            best = (int) i;
        }
    }

    return best;
}

void SampleEditor::commitStretch()
{
    if (! state_.valid || stretchDragging_)
        return;

    auto warp = state_.warp;
    warp.stretch = stretch_.getValue();

    if (warp == state_.warp || ! model::isValid (warp) || ! onWarp)
        return;

    onWarp (warp);
}

void SampleEditor::commitWarpMarkers()
{
    if (! state_.valid || state_.warp == committedWarp_ || ! onWarp)
        return;

    if (model::isValid (state_.warp))
        onWarp (state_.warp);
}

void SampleEditor::updateRatioLabel()
{
    if (! state_.warp.enabled)
    {
        ratioLabel_.setText (TRANS ("Warp off"), juce::dontSendNotification);
        return;
    }

    const double ratio = state_.projectTempo > 0.0
        ? bpm_.getValue() / state_.projectTempo * stretch_.getValue() : 1.0;
    ratioLabel_.setText ("x" + juce::String (ratio, 3)
                             + (state_.warp.markers.empty()
                                    ? juce::String()
                                    : "  ·  " + TRANS ("{count} anchors").replace ("{count}", juce::String (state_.warp.markers.size()))),
                         juce::dontSendNotification);
}

void SampleEditor::commitBpm()
{
    if (! state_.valid || bpmDragging_)
        return;

    // Editing the source tempo must not silently switch warp on: it only says
    // what the file's tempo is, and the WARP button decides whether to follow
    // the project. Changing it while off is still stored for later.
    model::ClipWarp warp { state_.warp.enabled, bpm_.getValue() };

    if (warp == state_.warp || ! model::isValid (warp))
        return;

    if (onWarp)
        onWarp (warp);
}

void SampleEditor::toggleMarkerAt (std::int64_t sample)
{
    if (state_.length <= 0 || sample < state_.offset || sample >= state_.offset + state_.length)
        return;

    // A click within three pixels of a marker removes it, so a marker can be
    // picked up at any zoom level; anywhere else adds one.
    const auto plotWidth = std::max (1.0f, waveformArea_.toFloat().reduced (3.0f).getWidth());
    const auto tolerance = std::max<std::int64_t> (
        1, (std::int64_t) std::ceil ((double) viewLength_ * 3.0 / (double) plotWidth));

    const auto it = std::find_if (markers_.begin(), markers_.end(),
                                  [sample, tolerance] (std::int64_t marker)
                                  {
                                      return std::abs (marker - sample) <= tolerance;
                                  });

    if (it != markers_.end())
        markers_.erase (it);
    else
    {
        markers_.push_back (sample);
        std::sort (markers_.begin(), markers_.end());
    }

    refreshControls();
    repaint();
}

void SampleEditor::clampView()
{
    const auto total = std::max<std::int64_t> (1, state_.contentLength);
    const auto minimum = std::min (minViewSamples, total);
    viewLength_ = std::clamp<std::int64_t> (viewLength_, minimum, total);
    viewStart_ = std::clamp<std::int64_t> (viewStart_, 0, total - viewLength_);
}

std::int64_t SampleEditor::sampleAt (float x) const
{
    const auto plot = waveformArea_.toFloat().reduced (3.0f);

    if (plot.getWidth() <= 0.0f)
        return viewStart_;

    const double relative = juce::jlimit (0.0, 1.0,
        (double) (x - plot.getX()) / (double) plot.getWidth());
    const auto sample = viewStart_ + (std::int64_t) std::llround (relative * (double) viewLength_);
    return juce::jlimit<std::int64_t> (0, std::max<std::int64_t> (0, state_.contentLength), sample);
}

float SampleEditor::xOf (std::int64_t sample) const
{
    const auto plot = waveformArea_.toFloat().reduced (3.0f);
    const double relative = (double) (sample - viewStart_) / (double) std::max<std::int64_t> (1, viewLength_);
    return plot.getX() + (float) relative * plot.getWidth();
}

void SampleEditor::resized()
{
    auto area = getLocalBounds().reduced (6, 5);
    auto header = area.removeFromTop (24);

    trim_.setBounds (header.removeFromLeft (58).reduced (0, 1));
    header.removeFromLeft (4);
    loop_.setBounds (header.removeFromLeft (58).reduced (0, 1));
    header.removeFromLeft (4);
    warp_.setBounds (header.removeFromLeft (58).reduced (0, 1));
    header.removeFromLeft (4);
    mark_.setBounds (header.removeFromLeft (58).reduced (0, 1));
    header.removeFromLeft (8);
    bpmLabel_.setBounds (header.removeFromLeft (80));
    bpm_.setBounds (header.removeFromLeft (84).reduced (0, 1));
    header.removeFromLeft (6);
    stretchLabel_.setBounds (header.removeFromLeft (46));
    stretch_.setBounds (header.removeFromLeft (76).reduced (0, 1));
    header.removeFromLeft (8);
    ratioLabel_.setBounds (header);

    auto sliceRow = area.removeFromTop (24);
    sliceModeButton_.setBounds (sliceRow.removeFromLeft (62).reduced (0, 1));
    sliceRow.removeFromLeft (4);
    detect_.setBounds (sliceRow.removeFromLeft (62).reduced (0, 1));
    sliceRow.removeFromLeft (4);
    anchors_.setBounds (sliceRow.removeFromLeft (68).reduced (0, 1));
    sliceRow.removeFromLeft (8);
    sensitivityLabel_.setBounds (sliceRow.removeFromLeft (34));
    sensitivity_.setBounds (sliceRow.removeFromLeft (120).reduced (0, 1));
    sliceRow.removeFromLeft (8);
    slice_.setBounds (sliceRow.removeFromLeft (62).reduced (0, 1));
    sliceRow.removeFromLeft (4);
    toMidi_.setBounds (sliceRow.removeFromLeft (72).reduced (0, 1));
    sliceRow.removeFromLeft (8);
    markerLabel_.setBounds (sliceRow);

    auto cleanRow = area.removeFromTop (24);
    denoise_.setBounds (cleanRow.removeFromLeft (74).reduced (0, 1));
    cleanRow.removeFromLeft (4);
    declick_.setBounds (cleanRow.removeFromLeft (74).reduced (0, 1));
    cleanRow.removeFromLeft (4);
    pitch_.setBounds (cleanRow.removeFromLeft (62).reduced (0, 1));
    cleanRow.removeFromLeft (6);
    strengthLabel_.setBounds (cleanRow.removeFromLeft (48));
    strength_.setBounds (cleanRow.removeFromLeft (96).reduced (0, 1));
    cleanRow.removeFromLeft (8);
    cleanLabel_.setBounds (cleanRow);

    area.removeFromTop (6);
    waveformArea_ = area;
}

void SampleEditor::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);

    const auto plot = waveformArea_.toFloat().reduced (1.0f);

    if (plot.getWidth() <= 0.0f || plot.getHeight() <= 0.0f)
        return;

    g.setColour (theme::backgroundTop.interpolatedWith (theme::panel, 0.45f));
    g.fillRoundedRectangle (plot, 3.0f);
    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (plot, 3.0f, 1.0f);

    if (! state_.valid || state_.contentLength <= 0 || state_.peaks.empty())
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (10.0f, true));
        g.drawText (TRANS ("Audio not loaded"), plot.toNearestInt(), juce::Justification::centred, false);
        return;
    }

    const auto area = plot.reduced (3.0f);
    const auto total = (double) std::max<std::int64_t> (1, state_.contentLength);

    // Loop region and the clip's current slice, both in content samples.
    if (state_.loopEnabled && state_.loopEnd > state_.loopStart)
    {
        const auto x1 = xOf (state_.loopStart);
        const auto x2 = xOf (state_.loopEnd);
        g.setColour (theme::accent.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float> (x1, area.getY(), x2 - x1, area.getHeight()));
        g.setColour (theme::accent.withAlpha (0.55f));
        g.drawVerticalLine ((int) x1, area.getY(), area.getBottom());
        g.drawVerticalLine ((int) x2, area.getY(), area.getBottom());
    }

    if (state_.length > 0)
    {
        const auto x1 = xOf (state_.offset);
        const auto x2 = xOf (state_.offset + state_.length);
        g.setColour (state_.colour.withAlpha (0.07f));
        g.fillRect (juce::Rectangle<float> (x1, area.getY(), x2 - x1, area.getHeight()));
    }

    // Waveform: filled envelope, max peak per pixel column. Filling the
    // body (instead of one hard line per pixel) makes dense audio read as a
    // shape and hides the column seams at fractional display scaling. Stereo
    // material gets one band per channel; mono stays on the centre line.
    const int width = std::max (1, (int) area.getWidth());

    const auto peakAt = [&] (const std::vector<float>& peaks, int pixel)
    {
        const auto peakCount = (std::int64_t) peaks.size();

        if (peakCount <= 0)
            return 0.0f;

        const double samplesPerPeak = total / (double) peakCount;
        const double from = (double) viewStart_ + (double) viewLength_ * pixel / width;
        const double to = (double) viewStart_ + (double) viewLength_ * (pixel + 1) / width;

        auto first = (std::int64_t) std::floor (from / samplesPerPeak);
        auto last = (std::int64_t) std::floor (to / samplesPerPeak);
        first = std::clamp<std::int64_t> (first, 0, peakCount - 1);
        last = std::clamp<std::int64_t> (last, first, peakCount - 1);

        float peak = 0.0f;

        for (auto i = first; i <= last; ++i)
            peak = std::max (peak, peaks[(std::size_t) i]);

        return std::clamp (peak, 0.0f, 1.0f);
    };

    const auto drawEnvelope = [&] (const std::vector<float>& peaks,
                                   float top, float bottom)
    {
        if (bottom - top < 4.0f)
            return;

        const float mid = (top + bottom) * 0.5f;
        const float half = (bottom - top) * 0.46f;
        juce::Path envelope;
        envelope.startNewSubPath (area.getX(), mid - peakAt (peaks, 0) * half);

        for (int pixel = 1; pixel < width; ++pixel)
            envelope.lineTo (area.getX() + (float) pixel, mid - peakAt (peaks, pixel) * half);

        for (int pixel = width - 1; pixel >= 0; --pixel)
            envelope.lineTo (area.getX() + (float) pixel, mid + peakAt (peaks, pixel) * half);

        envelope.closeSubPath();

        g.setColour (state_.colour.withAlpha (0.62f));
        g.fillPath (envelope);
        g.setColour (state_.colour.brighter (0.2f).withAlpha (0.9f));
        g.strokePath (envelope, juce::PathStrokeType (0.8f,
                                                      juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    };

    const bool stereo = ! state_.rightPeaks.empty()
                        && state_.rightPeaks.size() == state_.peaks.size();

    if (stereo)
    {
        const float split = area.getCentreY();
        drawEnvelope (state_.peaks, area.getY(), split - 1.0f);
        drawEnvelope (state_.rightPeaks, split + 1.0f, area.getBottom());

        g.setColour (state_.colour.withAlpha (0.28f));
        g.drawHorizontalLine ((int) split, area.getX(), area.getRight());
    }
    else
    {
        drawEnvelope (state_.peaks, area.getY(), area.getBottom());

        g.setColour (state_.colour.withAlpha (0.28f));
        g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());
    }

    // Selection on top, so it reads over the loop and the waveform.
    if (selectionTo() > selectionFrom())
    {
        const auto x1 = xOf (selectionFrom());
        const auto x2 = xOf (selectionTo());
        g.setColour (theme::accent.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (x1, area.getY(), x2 - x1, area.getHeight()));
        g.setColour (theme::accentBright.withAlpha (0.9f));
        g.drawVerticalLine ((int) x1, area.getY(), area.getBottom());
        g.drawVerticalLine ((int) x2, area.getY(), area.getBottom());

        g.setFont (theme::font (9.0f, true));
        g.setColour (theme::textMuted);
        g.drawText (TRANS ("Sel  {from} - {to}")
                        .replace ("{from}", secondsText (selectionFrom(), state_.sampleRate))
                        .replace ("{to}", secondsText (selectionTo(), state_.sampleRate)),

                    area.toNearestInt().reduced (4, 2), juce::Justification::bottomLeft, false);
    }

    // Warp anchors (ADR 0094): a thin line plus a square at the top, drawn
    // under the slice markers so the two modes stay readable apart.
    if (state_.warp.enabled && ! state_.warp.markers.empty())
    {
        for (std::size_t i = 0; i < state_.warp.markers.size(); ++i)
        {
            const auto content = state_.warp.markers[i].content;

            if (content < viewStart_ || content > viewStart_ + viewLength_)
                continue;

            const auto x = xOf (content);
            const bool active = draggingWarpMarker_ && draggedWarpMarker_ == (int) i;

            g.setColour (theme::accent.withAlpha (active ? 0.95f : 0.7f));
            g.drawVerticalLine ((int) x, area.getY() + 8.0f, area.getBottom());
            g.fillRect (juce::Rectangle<float> (x - 3.0f, area.getY(), 6.0f, 6.0f));
        }
    }

    // Slice markers on top of the selection: one line and a small handle per
    // marker, so they read over the waveform at any zoom.
    if (! markers_.empty())
    {
        g.setColour (theme::accentBright.withAlpha (0.95f));

        for (const auto marker : markers_)
        {
            if (marker < viewStart_ || marker > viewStart_ + viewLength_)
                continue;

            const auto x = xOf (marker);
            g.drawVerticalLine ((int) x, area.getY(), area.getBottom());

            juce::Path handle;
            handle.addTriangle (x - 4.0f, area.getY(), x + 4.0f, area.getY(),
                                x, area.getY() + 7.0f);
            g.fillPath (handle);
        }
    }

    // Zoom / scroll hint, and where the view sits in the content.
    g.setFont (theme::font (9.0f));
    g.setColour (theme::textMuted.withAlpha (0.7f));
    g.drawText (secondsText (viewStart_, state_.sampleRate) + " - "
                    + secondsText (viewStart_ + viewLength_, state_.sampleRate)
                    + "  /  " + secondsText (state_.contentLength, state_.sampleRate),
                area.toNearestInt().reduced (4, 2), juce::Justification::bottomRight, false);
}

void SampleEditor::mouseDown (const juce::MouseEvent& event)
{
    if (! state_.valid || state_.contentLength <= 0
        || ! waveformArea_.contains (event.getPosition()))
        return;

    if (sliceMode_)
    {
        toggleMarkerAt (sampleAt ((float) event.position.x));
        return;
    }

    if (markMode_ && state_.warp.enabled)
    {
        const int hit = warpMarkerAt ((float) event.position.x);
        auto& markers = state_.warp.markers;

        if (event.mods.isRightButtonDown())
        {
            if (hit >= 0)
            {
                markers.erase (markers.begin() + hit);
                commitWarpMarkers();
                refreshControls();
                repaint();
            }

            return;
        }

        if (hit >= 0)
        {
            draggingWarpMarker_ = true;
            draggedWarpMarker_ = hit;
            repaint();
            return;
        }

        const auto content = sampleAt ((float) event.position.x);

        if (content <= 0 || content >= state_.contentLength
            || markers.size() >= model::maxWarpMarkers)
            return;

        model::WarpMarker marker;
        marker.content = content;
        marker.source = warpSourceForContent (content, baseRatio(), markers);

        auto sorted = markers;
        sorted.push_back (marker);
        std::sort (sorted.begin(), sorted.end(),
                   [] (const model::WarpMarker& a, const model::WarpMarker& b)
                   { return a.source < b.source; });
        state_.warp.markers = std::move (sorted);

        commitWarpMarkers();
        refreshControls();
        repaint();
        return;
    }

    selectionStart_ = sampleAt ((float) event.position.x);
    selectionEnd_ = selectionStart_;
    draggingSelection_ = true;
    refreshControls();
    repaint();
}

void SampleEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (draggingWarpMarker_ && draggedWarpMarker_ >= 0
        && (std::size_t) draggedWarpMarker_ < state_.warp.markers.size())
    {
        auto& markers = state_.warp.markers;
        const auto index = (std::size_t) draggedWarpMarker_;
        const auto lower = index == 0 ? 1 : markers[index - 1].content + 1;
        const auto upper = index + 1 == markers.size()
            ? std::max<std::int64_t> (1, state_.contentLength - 1)
            : markers[index + 1].content - 1;

        if (upper >= lower)
            markers[index].content = std::clamp (sampleAt ((float) event.position.x), lower, upper);

        updateRatioLabel();
        repaint();
        return;
    }

    if (! draggingSelection_ || sliceMode_)
        return;

    selectionEnd_ = sampleAt ((float) event.position.x);
    refreshControls();
    repaint();
}

void SampleEditor::mouseUp (const juce::MouseEvent&)
{
    draggingSelection_ = false;

    if (draggingWarpMarker_)
    {
        draggingWarpMarker_ = false;
        draggedWarpMarker_ = -1;
        commitWarpMarkers();
        refreshControls();
        repaint();
    }
}

void SampleEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (! state_.valid || state_.contentLength <= 0
        || ! waveformArea_.contains (event.getPosition()))
        return;

    selectionStart_ = 0;
    selectionEnd_ = state_.contentLength;
    refreshControls();
    repaint();
}

void SampleEditor::mouseWheelMove (const juce::MouseEvent& event,
                                   const juce::MouseWheelDetails& wheel)
{
    if (! state_.valid || state_.contentLength <= 0
        || ! waveformArea_.contains (event.getPosition()))
        return;

    if (event.mods.isShiftDown())
    {
        // Scroll the view by 10 % of its width per notch.
        const auto step = std::max<std::int64_t> (1, viewLength_ / 10);
        viewStart_ += wheel.deltaY > 0.0f ? -step : step;
        clampView();
        repaint();
        return;
    }

    // Zoom around the pointer, so the sample under it stays put.
    const auto anchor = sampleAt ((float) event.position.x);
    const double relative = (double) (anchor - viewStart_)
                          / (double) std::max<std::int64_t> (1, viewLength_);
    const double factor = wheel.deltaY > 0.0f ? 0.8 : 1.25;
    const auto wanted = (std::int64_t) std::llround ((double) viewLength_ * factor);

    viewLength_ = std::clamp<std::int64_t> (wanted, std::min (minViewSamples, state_.contentLength),
                                            state_.contentLength);
    viewStart_ = anchor - (std::int64_t) std::llround (relative * (double) viewLength_);
    clampView();
    repaint();
}

} // namespace phree::m3
