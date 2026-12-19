#include "MainComponent.h"
#include "EditNames.h"
#include "ShortcutsPanel.h"
#include "SynthPresets.h"
#include "TempoField.h"

#include "MidiImport.h"
#include "RecordingInput.h"
#include "SessionSave.h"
#include "TakePlan.h"
#include "TrackFreeze.h"
#include "PatternEdit.h"
#include "ProjectMedia.h"
#include "ProjectClose.h"
#include "UserLibrary.h"
#include "GenerateEdit.h"
#include "RangeEdit.h"
#include "SliceEdit.h"
#include "AudioToMidi.h"
#include "AudioRepair.h"
#include "PitchCorrection.h"
#include "ArrangementRender.h"
#include "ExportFormat.h"
#include "PhlyDevices.h"
#include "SampleInstrument.h"
#include "DrumRack.h"
#include "MidiArp.h"
#include "MultiSample.h"
#include "Sidechain.h"
#include "Eq8Editor.h"
#include "Mp3Writer.h"
#include "EffectPresets.h"
#include "InstrumentPresets.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <PhlyModule.h>
#include "M3Theme.h"

#include "DenormalFlush.h"
#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <string>

namespace
{
    /// What the node built for a track is made of, so an equal key means the running
    /// node is still the right one. Knob values stay out: nodes read them live and
    /// moving one is no reason to cut a note.
    std::string instrumentCarryKey (const phree::model::Track& track)
    {
        using namespace phree::m3;

        auto key = track.instrument;

        const auto addPaths = [&key] (const auto& slots)
        {
            for (const auto& slot : slots)
                key += '\n' + slot.path;
        };

        if (phree::m3::isDrumRackInstrumentKey (track.instrument))
            addPaths (phree::m3::decodeDrumKit (track.pluginState));
        else if (phree::m3::isMultiSampleInstrumentKey (track.instrument))
            addPaths (phree::m3::decodeZones (track.pluginState));

        for (const auto& device : phree::m3::decodeMidiFx (track.midiFx))
            key += (device.enabled ? "\n+" : "\n-") + std::to_string ((int) device.kind);

        if (! track.arp.empty() && phree::m3::decodeArp (track.arp).enabled)
            key += "\narp " + std::to_string (phree::m3::midiFxArpSlot (track.midiFx));

        return key + '\n';
    }

    /// The state text of an effect's factory preset, or empty when the name is
    /// not in that device's bank.
    std::string effectPresetState (const std::string& key, const juce::String& name)
    {
        if (key.rfind ("phly:", 0) != 0)
            return {};

        for (const auto& preset : phree::m3::effectPresets (key.substr (5)))
            if (preset.name == name)
                return preset.state;

        return {};
    }

    /// The device a live MIDI effect's factory preset stands for, or nothing
    /// when the name is not in that kind's bank.
    std::optional<phree::m3::MidiFxDevice> midiFxPresetDevice (phree::m3::MidiFxKind kind,
                                                              const juce::String& name)
    {
        for (const auto& preset : phree::m3::midiFxPresets (kind))
            if (juce::String (preset.name) == name)
                return phree::m3::MidiFxDevice { kind, true, preset.values };

        return std::nullopt;
    }
}

#if JUCE_WINDOWS
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
    #include <shellapi.h>
#endif

namespace phree::m3
{

namespace
{
    /// How restricted this process is, in Windows' own words ("untrusted",
    /// "low", "medium", "high"); empty when the token cannot be read.
    ///
    /// A DAW started from a script, an installer or a sandboxed shell can run
    /// below the user's level, and then it cannot write the profile at all:
    /// the system Save As dialog refuses every folder with "you don't have
    /// permission to save in this location", which reads like a bug in the
    /// app. Naming the level makes the cause something the user can act on.
    juce::String processIntegrityName ()
    {
        HANDLE token = nullptr;

        if (! OpenProcessToken (GetCurrentProcess(), TOKEN_QUERY, &token))
            return {};

        DWORD size = 0;
        (void) GetTokenInformation (token, TokenIntegrityLevel, nullptr, 0, &size);

        juce::String name;

        if (size > 0)
        {
            std::vector<std::uint8_t> buffer ((std::size_t) size);

            if (GetTokenInformation (token, TokenIntegrityLevel, buffer.data(), size, &size))
            {
                auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*> (buffer.data());
                const auto count = *GetSidSubAuthorityCount (label->Label.Sid);
                const auto rid = *GetSidSubAuthority (label->Label.Sid, (DWORD) count - 1);

                name = rid < SECURITY_MANDATORY_LOW_RID ? "untrusted"
                     : rid < SECURITY_MANDATORY_MEDIUM_RID ? "low"
                     : rid < SECURITY_MANDATORY_HIGH_RID ? "medium"
                     : "high";
            }
        }

        CloseHandle (token);
        return name;
    }

    /// Can this process actually write into `folder`? See canWriteInto
    /// (SessionSave): a probe write, and no folder is created by asking.
    bool canWriteToFolder (const juce::File& folder)
    {
        return canWriteInto (folder);
    }

    /// The custom impulse response of a CONVOLVE insert, or an empty string
    /// for the built-in room. The path lives in the insert state (ADR 0103).
    juce::String insertIrPath (const model::Insert& insert)
    {
        for (const auto& line : juce::StringArray::fromLines (juce::String (insert.state)))
            if (line.startsWith ("ir="))
                return line.substring (3).trim();

        return {};
    }

    /// Replaces the `ir=` line while leaving every parameter line alone, so a
    /// knob gesture keeps the project-relative path (ADR 0103).
    std::string stateWithIrPath (const std::string& state, const juce::String& path)
    {
        juce::StringArray lines;

        for (const auto& line : juce::StringArray::fromLines (juce::String (state)))
            if (! line.startsWith ("ir="))
                lines.add (line);

        if (path.isNotEmpty())
            lines.add ("ir=" + path);

        return lines.joinIntoString ("\n").trimEnd().toStdString();
    }

    /// Height of the title strip on an in-app floating panel.
    constexpr int inAppWindowHeader = 30;

    /// Keeps a floating panel's title bar reachable after the main window
    /// shrinks or the panel is dragged past an edge.
    void clampInAppWindow (juce::Component& window, juce::Rectangle<int> area)
    {
        const int maxX = juce::jmax (0, area.getWidth() - 60);
        const int maxY = juce::jmax (0, area.getHeight() - inAppWindowHeader);
        window.setTopLeftPosition (juce::jlimit (0, maxX, window.getX()),
                                   juce::jlimit (0, maxY, window.getY()));
    }

    /// A menu entry that says which key does the same thing.
    void addMenuItem (juce::PopupMenu& menu, int id, const juce::String& text,
                      const juce::String& keys, bool enabled = true)
    {
        juce::PopupMenu::Item item (text);
        item.itemID = id;
        item.isEnabled = enabled;
        item.shortcutKeyDescription = keys;
        menu.addItem (std::move (item));
    }

    void centreInAppWindow (juce::Component& window, juce::Rectangle<int> area)
    {
        window.setTopLeftPosition ((area.getWidth() - window.getWidth()) / 2,
                                   (area.getHeight() - window.getHeight()) / 2);
        clampInAppWindow (window, area);
    }

    /// A floating panel that lives inside the main window. It has no native
    /// peer, so it never adds a taskbar button or an Alt+Tab entry; the title
    /// strip drags it and Escape hides it (ADR 0060).
    class InAppWindow final : public juce::Component
    {
    public:
        InAppWindow (juce::String title, std::unique_ptr<juce::Component> content,
                     std::function<void()> onVisibility = {})
            : title_ (std::move (title)), content_ (std::move (content)),
              onVisibility_ (std::move (onVisibility))
        {
            jassert (content_ != nullptr);

            setOpaque (true);
            setWantsKeyboardFocus (true);

            addAndMakeVisible (*content_);

            closeButton_.setButtonText (juce::String::charToString (0x00d7));
            closeButton_.setWantsKeyboardFocus (false);
            closeButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
            closeButton_.setColour (juce::TextButton::textColourOffId, theme::text);
            closeButton_.setTooltip (TRANS ("Close"));
            closeButton_.onClick = [this] { hide(); };
            addAndMakeVisible (closeButton_);

            setSize (content_->getWidth(), content_->getHeight() + inAppWindowHeader);
        }

        void hide()
        {
            setVisible (false);

            if (auto* parent = getParentComponent())
                parent->grabKeyboardFocus();

            if (onHidden)
                onHidden();
        }

        void visibilityChanged() override
        {
            if (onVisibility_)
                onVisibility_();
        }

        std::function<void()> onHidden;

        void paint (juce::Graphics& g) override
        {
            auto header = getLocalBounds().removeFromTop (inAppWindowHeader);

            g.fillAll (theme::panel);
            g.setColour (theme::backgroundTop);
            g.fillRect (header);
            g.setColour (theme::panelBorder);
            g.drawRect (getLocalBounds(), 1);
            g.drawHorizontalLine (header.getBottom() - 1, 1.0f,
                                  (float) getWidth() - 1.0f);

            g.setColour (theme::text);
            g.setFont (theme::font (11.5f, true));
            g.drawText (title_, header.reduced (10, 0), juce::Justification::centredLeft);
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto header = area.removeFromTop (inAppWindowHeader);
            closeButton_.setBounds (header.removeFromRight (28).reduced (4));
            content_->setBounds (area);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.y >= inAppWindowHeader)
                return;

            dragging_ = true;
            dragOffset_ = event.getPosition();
            toFront (true);
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! dragging_)
                return;

            auto* parent = getParentComponent();

            if (parent == nullptr)
                return;

            setTopLeftPosition (event.getEventRelativeTo (parent).getPosition() - dragOffset_);
            clampInAppWindow (*this, parent->getLocalBounds());
        }

        void mouseUp (const juce::MouseEvent&) override { dragging_ = false; }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey)
            {
                hide();
                return true;
            }

            return false;
        }

    private:
        juce::String title_;
        std::unique_ptr<juce::Component> content_;
        juce::TextButton closeButton_;
        std::function<void()> onVisibility_;
        bool dragging_ = false;
        juce::Point<int> dragOffset_;
    };

    /// Adds one Windows Firewall rule for this executable on every profile.
    ///
    /// Not a startup action and never silent: it asks Windows for elevation,
    /// which the user either approves or declines. Apps whose hosted plugins
    /// listen on a socket get the firewall prompt at every start until a rule
    /// covers the active network profile; this makes that one-time answer
    /// explicit instead of a mystery dialog after launch.
    bool addFirewallRule (juce::String& error)
    {
       #if JUCE_WINDOWS
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                             .getFullPathName();

        if (exe.isEmpty())
        {
            error = "cannot resolve the executable path";
            return false;
        }

        juce::String arguments ("advfirewall firewall add rule name=\"PhreeDaw M3\"");
        arguments << " dir=in action=allow program=\"" << exe << "\" enable=yes profile=any";

        SHELLEXECUTEINFOW info {};
        info.cbSize = sizeof (info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        info.lpVerb = L"runas";
        info.lpFile = L"netsh.exe";
        info.lpParameters = arguments.toWideCharPointer();
        info.nShow = SW_HIDE;

        if (! ShellExecuteExW (&info))
        {
            error = "Windows declined the permission prompt";
            return false;
        }

        const auto waited = WaitForSingleObject (info.hProcess, 30000);
        DWORD exitCode = 1;
        GetExitCodeProcess (info.hProcess, &exitCode);
        CloseHandle (info.hProcess);

        if (waited != WAIT_OBJECT_0)
        {
            error = "netsh did not finish in time";
            return false;
        }

        if (exitCode != 0)
        {
            error = "netsh returned " + juce::String ((int) exitCode);
            return false;
        }

        return true;
       #else
        juce::ignoreUnused (error);
        return false;
       #endif
    }

    /// Inserts ids are unique across the project (ADR 0041); the next one is
    /// one past the highest. The whole chain is replaced by a command, so a
    /// monotonically increasing id keeps hosts and state addressed stably.
    model::InsertId nextInsertId (const model::Project& project) noexcept
    {
        model::InsertId next = 1;

        for (const auto& track : project.tracks())
            for (const auto& insert : track.inserts)
                next = std::max (next, insert.id + 1);

        for (const auto& insert : project.masterTrack().inserts)   // ADR 0123
            next = std::max (next, insert.id + 1);

        return next;
    }
}

// ---------------------------------------------------------------------------
// TransportButton
// ---------------------------------------------------------------------------

TransportButton::TransportButton (Kind kindToUse)
    : Button (kindToUse == Kind::play ? "Play" : "Stop"), kind (kindToUse)
{
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (kind == Kind::play ? TRANS ("Play / pause (Space)") : TRANS ("Stop (Space)"));
}

void TransportButton::setActive (bool shouldBeActive)
{
    if (active_ == shouldBeActive)
        return;

    active_ = shouldBeActive;
    repaint();
}

void TransportButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);

    auto fill = active_ ? theme::playGreen : theme::controlFill;

    if (highlighted) fill = fill.brighter (0.10f);
    if (down)        fill = fill.darker (0.10f);
    if (! isEnabled()) fill = fill.withAlpha (0.45f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, 2.0f);

    g.setColour (active_ ? theme::playGreen.brighter (0.25f) : theme::panelBorder);
    g.drawRoundedRectangle (bounds, 2.0f, 1.0f);

    const auto glyph = bounds.reduced (juce::jmin (bounds.getWidth(),
                                                   bounds.getHeight()) * 0.30f);

    g.setColour (active_ ? juce::Colours::black
                         : (isEnabled() ? theme::text : theme::textMuted));

    if (kind == Kind::play)
    {
        juce::Path triangle;
        triangle.addTriangle (glyph.getX(), glyph.getY(),
                              glyph.getX(), glyph.getBottom(),
                              glyph.getRight(), glyph.getCentreY());
        g.fillPath (triangle);
    }
    else
    {
        const auto side = juce::jmin (glyph.getWidth(), glyph.getHeight());
        g.fillRect (juce::Rectangle<float> (0.0f, 0.0f, side, side)
                        .withCentre (glyph.getCentre()));
    }
}

// ---------------------------------------------------------------------------
// DetailToggleButton
// ---------------------------------------------------------------------------

MainComponent::DetailToggleButton::DetailToggleButton()
    : Button ("detail-toggle")
{
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (TRANS ("Show / hide the detail panel"));
}

void MainComponent::DetailToggleButton::setOpen (bool shouldBeOpen)
{
    if (open_ == shouldBeOpen)
        return;

    open_ = shouldBeOpen;
    repaint();
}

void MainComponent::DetailToggleButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto side = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto circle = juce::Rectangle<float> (side, side).withCentre (bounds.getCentre());

    auto fill = highlighted ? theme::controlFill.brighter (0.12f) : theme::controlFill;

    if (down)
        fill = fill.darker (0.12f);

    g.setColour (fill);
    g.fillEllipse (circle);
    g.setColour (highlighted ? theme::accent : theme::panelBorder.brighter (0.45f));
    g.drawEllipse (circle.reduced (0.5f), 1.0f);

    // A filled triangle inside the circle: down = fold the strip away, up =
    // bring it back.
    const float glyphWidth = side * 0.52f;
    const float glyphHeight = side * 0.34f;
    auto glyph = juce::Rectangle<float> (glyphWidth, glyphHeight)
                     .withCentre (circle.getCentre());

    juce::Path arrow;

    if (open_)
        arrow.addTriangle (glyph.getX(), glyph.getY(), glyph.getRight(), glyph.getY(),
                           glyph.getCentreX(), glyph.getBottom());
    else
        arrow.addTriangle (glyph.getX(), glyph.getBottom(), glyph.getRight(), glyph.getBottom(),
                           glyph.getCentreX(), glyph.getY());

    g.setColour (highlighted ? theme::text : theme::textMuted);
    g.fillPath (arrow);
}

// ---------------------------------------------------------------------------
// SplitHandle
// ---------------------------------------------------------------------------

MainComponent::SplitHandle::SplitHandle (bool verticalSeam)
    : verticalSeam_ (verticalSeam)
{
    setMouseCursor (verticalSeam ? juce::MouseCursor::LeftRightResizeCursor
                                 : juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::SplitHandle::paint (juce::Graphics& g)
{
    // A hairline that only shows itself on approach: a permanent divider on
    // every seam would draw a grid over the window.
    const auto bounds = getLocalBounds().toFloat();
    const auto line = verticalSeam_
        ? bounds.withWidth (1.0f).withX (bounds.getCentreX())
        : bounds.withHeight (1.0f).withY (bounds.getCentreY());

    g.setColour ((hot_ ? theme::accent : theme::textMuted).withAlpha (hot_ ? 0.85f : 0.18f));
    g.fillRect (line);
}

void MainComponent::SplitHandle::mouseEnter (const juce::MouseEvent&)
{
    hot_ = true;
    repaint();
}

void MainComponent::SplitHandle::mouseExit (const juce::MouseEvent&)
{
    hot_ = false;
    repaint();
}

void MainComponent::SplitHandle::mouseDown (const juce::MouseEvent& event)
{
    // Screen coordinates: the handle itself moves while the seam is dragged,
    // so a position relative to it would feed the drag its own motion.
    start_ = verticalSeam_ ? event.getScreenX() : event.getScreenY();

    if (onDragStart)
        onDragStart();
}

void MainComponent::SplitHandle::mouseDrag (const juce::MouseEvent& event)
{
    if (onDrag)
        onDrag ((verticalSeam_ ? event.getScreenX() : event.getScreenY()) - start_);
}

void MainComponent::SplitHandle::mouseUp (const juce::MouseEvent&)
{
    if (onDragEnd)
        onDragEnd();
}

void MainComponent::SplitHandle::mouseDoubleClick (const juce::MouseEvent&)
{
    // A seam dragged to an awkward size has to be findable again: a double
    // click gives the panel back the size the layout picks.
    if (onReset)
        onReset();
}

void MainComponent::rememberLayout()
{
    // A size that cannot be written still applies for this session; saying so
    // beats a silent revert at the next start (the theme does the same).
    statusText_ = saveSettings()
        ? TRANS ("layout: remembered")
        : TRANS ("layout: not remembered (no writable settings folder)");
    updateStatus();
}

void MainComponent::setBrowserWidth (int pixels)
{
    const int clamped = juce::jlimit (140, 460, pixels);

    if (clamped == browserWidth_)
        return;

    browserWidth_ = clamped;
    resized();
}

void MainComponent::setDetailHeight (int pixels)
{
    const int maxHeight = std::max (140, bodyPanel_.getHeight() - 150);
    const int clamped = juce::jlimit (140, maxHeight, pixels);

    if (clamped == detailHeight_)
        return;

    detailHeight_ = clamped;
    resized();
}

// ---------------------------------------------------------------------------
// MainComponent
// ---------------------------------------------------------------------------

MainComponent::MainComponent()
{
    // The palette has to be in place before any widget captures a colour.
    applySavedTheme();

    setOpaque (true);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);

    refreshLookAndFeelColours();
    // Menus, buttons and combo boxes use the same face as the painted text.
    lookAndFeel_.setDefaultSansSerifTypeface (theme::typeface());
    setLookAndFeel (&lookAndFeel_);

    // Dim layer behind the in-app panels; hidden until one opens.
    addChildComponent (panelScrim_);

    // The wordmark is a name, not a logo: mixed case, one weight, no tracking.
    configureLabel (title_, 14.0f, theme::text, juce::Justification::centredLeft);
    title_.setText ("PhreeDaw", juce::dontSendNotification);
    title_.setFont (theme::font (14.0f, true));

    // One quiet status line at the bottom of the window, where a DAW puts it.
    configureLabel (status_, 10.5f, theme::textMuted, juce::Justification::centredLeft);

    configureLabel (panelTitle_, 10.5f, theme::textMuted, juce::Justification::centredLeft);

    configureLabel (tempoLabel_, 9.5f, theme::textMuted, juce::Justification::centredLeft);
    tempoLabel_.setText (TRANS ("Tempo"), juce::dontSendNotification);

    meterButton_.setTooltip (TRANS ("Time signature: the grid and the bars"));
    meterButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    meterButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    meterButton_.setWantsKeyboardFocus (false);
    meterButton_.onClick = [this] { showMeterMenu(); };

    // A number box: drag it up or down, or click to type (TempoField.h).
    configureTempoField (tempoSlider_);
    tempoSlider_.setValue (124.0, juce::dontSendNotification);
    tempoSlider_.setColour (juce::Slider::backgroundColourId, theme::panel);
    tempoSlider_.setColour (juce::Slider::trackColourId, theme::textMuted.withAlpha (0.18f));
    tempoSlider_.setColour (juce::Slider::thumbColourId, theme::text);
    tempoSlider_.setColour (juce::Slider::textBoxTextColourId, theme::text);
    tempoSlider_.setColour (juce::Slider::textBoxBackgroundColourId, theme::panel);
    tempoSlider_.setColour (juce::Slider::textBoxOutlineColourId, theme::panelBorder);
    tempoSlider_.setTooltip (TRANS ("Project tempo: drag up or down, or click to type; clips, markers and automation stay on their bars"));
    tempoSlider_.onDragStart = [this] { tempoDragging_ = true; };
    tempoSlider_.onDragEnd = [this]
    {
        tempoDragging_ = false;
        commitTempo (tempoSlider_.getValue());
    };
    tempoSlider_.onValueChange = [this]
    {
        const double bpm = tempoSlider_.getValue();

        if (! tempoDragging_)
            commitTempo (bpm);
    };

    configureLabel (positionLabel_, 13.0f, theme::text, juce::Justification::centredLeft);
    positionLabel_.setText (TRANS ("BAR 001   BEAT 1.1"), juce::dontSendNotification);

    arrangementTab_.setClickingTogglesState (false);
    mixerTab_.setClickingTogglesState (false);
    arrangementTab_.setTooltip (TRANS ("Show the arrangement timeline"));
    mixerTab_.setTooltip (TRANS ("Show the mixer: outputs, sends, groups and returns"));
    arrangementTab_.onClick = [this] { showView (View::arrangement); };
    mixerTab_.onClick = [this] { showView (View::mixer); };

    // Mixer gestures. A drag moves the engine's atomic gain nodes; the release
    // writes the model (ADR 0047). Mute/solo/output/send topology changes
    // rebuild, because the graph is built from the model.
    mixerPanel_.onSelect = [this] (model::TrackId id)
    {
        if (id == model::masterTrackId)
        {
            selectMaster();
            return;
        }

        setMasterSelected (false);
        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].id == id)
            {
                lastTrack_ = (int) i;
                break;
            }

        mixerPanel_.setSelectedTrack (id);
        refreshDetailPanel();
    };

    mixerPanel_.onMenu = [this] (model::TrackId id)
    {
        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].id == id)
            {
                showTrackMenu ((int) i);
                return;
            }
    };

    mixerPanel_.onGain = [this] (model::TrackId id, double db, bool commit)
    {
        mixerSetGain (id, db, commit);
    };

    mixerPanel_.onPan = [this] (model::TrackId id, double pan, bool commit)
    {
        mixerSetPan (id, pan, commit);
    };

    mixerPanel_.onSend = [this] (model::TrackId owner, model::TrackId target,
                                 double gain, bool commit)
    {
        mixerSetSend (owner, target, gain, commit);
    };

    mixerPanel_.onMasterGain = [this] (double db, bool commit)
    {
        setMasterGain (db, commit);
    };

    mixerPanel_.onMoveTrack = [this] (model::TrackId id, int target)
    {
        moveTrackTo (id, target);
    };

    mixerPanel_.onMute = [this] (model::TrackId id, bool on)
    {
        mixerSetMuteSolo (id, false, on);
    };

    mixerPanel_.onSolo = [this] (model::TrackId id, bool on)
    {
        mixerSetMuteSolo (id, true, on);
    };

    mixerPanel_.onStripToggle = [this] (model::TrackId id, model::StripSlot slot, bool on)
    {
        toggleStripDevice (id, slot, on);
    };

    mixerPanel_.onStripEdit = [this] (model::TrackId id, model::StripSlot slot)
    {
        openStripEditor (id, slot);
    };

    mixerPanel_.onOutputMenu = [this] (model::TrackId id)
    {
        showTrackOutputMenu (id);
    };

    mixerPanel_.onRename = [this] (model::TrackId id, const juce::String& name)
    {
        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].id == id)
            {
                renameTrack ((int) i, name);
                refreshMixer();
                return;
            }
    };

    mixerPanel_.onAddTrack = [this] { addTrack(); };
    mixerPanel_.onAddGroup = [this] { mixerAddBus (model::TrackKind::group); };
    mixerPanel_.onAddReturn = [this] { mixerAddBus (model::TrackKind::returnTrack); };
    mixerPanel_.onStripWidthChanged = [this] (int) { rememberLayout(); };
    arrangementView_.onLaneHeightChanged = [this] (int) { rememberLayout(); };

    // Panel seams (ADR 0049): the browser's right edge and the detail strip's
    // top edge. Sizes are remembered in settings.txt, like the theme.
    addChildComponent (browserSplit_);
    addChildComponent (detailSplit_);

    browserSplit_.onDragStart = [this] { splitDragStart_ = browserWidth_; };
    browserSplit_.onDrag = [this] (int delta) { setBrowserWidth (splitDragStart_ + delta); };
    browserSplit_.onDragEnd = [this] { rememberLayout(); };
    browserSplit_.onReset = [this]
    {
        if (browserWidth_ == kDefaultBrowserWidth)
            return;

        setBrowserWidth (kDefaultBrowserWidth);
        rememberLayout();
    };

    detailSplit_.onDragStart = [this]
    {
        splitDragStart_ = detailHeight_ > 0 ? detailHeight_ : detailPanel_.getHeight();
    };
    // Dragging the seam upwards makes the strip taller.
    detailSplit_.onDrag = [this] (int delta) { setDetailHeight (splitDragStart_ - delta); };
    detailSplit_.onDragEnd = [this] { rememberLayout(); };
    detailSplit_.onReset = [this]
    {
        if (detailHeight_ == 0)
            return;

        detailHeight_ = 0;   // back to the height the layout picks
        resized();
        rememberLayout();
    };

    playButton_.onClick = [this] { togglePlayFromOrigin(); };

    stopButton_.onClick = [this] { stopAll(); };

    loopButton_.setTooltip (TRANS ("Loop on/off (SHIFT+L). Drag in the ruler's loop strip to set it; CTRL+L loops the selected clip"));
    loopButton_.setClickingTogglesState (false);
    loopButton_.setWantsKeyboardFocus (false);
    loopButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    loopButton_.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    loopButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.8f));
    loopButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    loopButton_.onClick = [this] { toggleArrangementLoop(); };

    // Punch in/out (ADR 0076). It sits with the loop because it borrows the
    // marked region rather than introducing a second one; red, because what it
    // does is record.
    punchButton_.setTooltip (TRANS ("Punch in/out: records only the marked loop region and stops at its out point (SHIFT+P, needs loop off)"));
    punchButton_.setClickingTogglesState (false);
    punchButton_.setWantsKeyboardFocus (false);
    punchButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    punchButton_.setColour (juce::TextButton::buttonOnColourId, theme::recRed);
    punchButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.8f));
    punchButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    punchButton_.onClick = [this] { setPunchEnabled (! punch_.load (std::memory_order_relaxed)); };

    // Metronome (ADR 0050): monitor only. It follows the project tempo and the
    // active engine's position, is never recorded and never exported. Its
    // count-in (ADR 0078) hangs off the same switch, on the right button: a
    // second chip would not fit the transport bar.
    clickButton_.setTooltip (TRANS ("Metronome on/off (hears only, never recorded or exported) - right-click: count-in before recording"));
    clickButton_.setClickingTogglesState (true);
    clickButton_.setWantsKeyboardFocus (false);
    clickButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    clickButton_.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    clickButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.8f));
    clickButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    clickButton_.onClick = [this] { setClickEnabled (clickButton_.getToggleState()); };
    clickButton_.onRightClick = [this] { showClickMenu(); };

    // Input monitoring (ADR 0074). On by default, because that is what
    // recording audio needs; the switch exists so a built-in microphone can be
    // silenced without disarming — disarming would also lose the take.
    monitorButton_.setTooltip (TRANS ("Input monitoring: the armed track hears the input through its inserts and fader (turn off to avoid feedback)"));
    monitorButton_.setClickingTogglesState (true);
    monitorButton_.setWantsKeyboardFocus (false);
    monitorButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    monitorButton_.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    monitorButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.8f));
    monitorButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    monitorButton_.onClick = [this] { setMonitorEnabled (monitorButton_.getToggleState()); };
    monitorButton_.setToggleState (monitorEnabled_.load (std::memory_order_relaxed),
                                   juce::dontSendNotification);

    // MIDI take (ADR 0050): records the keyboard into the selected clip of the
    // armed track. The take is one SetPattern command, so Ctrl+Z drops it.
    recordButton_.setTooltip (TRANS ("Record the armed track: arm it with the circle on its header, then press Rec. MIDI goes into the selected clip or a new one; an audio track records its input."));
    recordButton_.setClickingTogglesState (false);
    recordButton_.setWantsKeyboardFocus (false);
    recordButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    recordButton_.setColour (juce::TextButton::buttonOnColourId, theme::recRed);
    recordButton_.setColour (juce::TextButton::textColourOffId, theme::recRed);
    recordButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    recordButton_.onClick = [this] { toggleRecord(); };

    midiInputBox_.setTooltip (TRANS ("MIDI keyboard: plays the armed (or selected) track"));
    midiInputBox_.setName ("MIDI input");
    midiInputBox_.setColour (juce::ComboBox::backgroundColourId, theme::controlFill);
    midiInputBox_.setColour (juce::ComboBox::textColourId, theme::text);
    midiInputBox_.setColour (juce::ComboBox::outlineColourId, theme::panelBorder);
    midiInputBox_.addItem (TRANS ("MIDI OFF"), 1);
    midiInputBox_.setSelectedId (1, juce::dontSendNotification);
    midiInputBox_.onChange = [this]
    {
        const int id = midiInputBox_.getSelectedId();
        const auto devices = juce::MidiInput::getAvailableDevices();

        if (id <= 1 || id - 2 >= devices.size())
            openMidiInput ({});
        else
            openMidiInput (devices[id - 2].identifier);
    };

    addAndMakeVisible (clickButton_);
    addAndMakeVisible (monitorButton_);
    addAndMakeVisible (recordButton_);
    addAndMakeVisible (midiInputBox_);

    softKeyboard_ = std::make_unique<juce::MidiKeyboardComponent> (
        keyboardState_, juce::MidiKeyboardComponent::horizontalKeyboard);
    softKeyboard_->setAvailableRange (24, 108);
    softKeyboard_->setLowestVisibleKey (36);
    softKeyboard_->setKeyWidth (22.0f);
    softKeyboard_->setOctaveForMiddleC (3);   // MIDI 60 = C3, like Live
    // A S D ... start on MIDI 60 (C3); Z / X move this base (shiftKeyOctave).
    softKeyboard_->setKeyPressBaseOctave (keyOctave_);
    softKeyboard_->setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, theme::accent);
    softKeyboard_->setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,
                              theme::accent.withAlpha (0.3f));
    addChildComponent (*softKeyboard_);
    keyboardState_.addListener (this);

    keysButton_.setTooltip (TRANS ("On-screen keyboard (M): play with the mouse or A W S E D F T G Y H U J K (Z / X octave). REC records it"));
    keysButton_.setWantsKeyboardFocus (false);
    keysButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    keysButton_.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    keysButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    keysButton_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    keysButton_.onClick = [this] { toggleSoftKeyboard(); };
    addAndMakeVisible (keysButton_);

    // Opens the keyboard remembered in settings.txt (silent if none).
    refreshMidiInputs();
    refreshRecordButton();

    // Keyboard shortcuts belong to the window: clicking a transport button
    // must not leave focus on it, where SPACE/ENTER would activate the
    // button instead of the transport.
    for (auto* button : { static_cast<juce::Button*> (&playButton_),
                          static_cast<juce::Button*> (&stopButton_),
                          static_cast<juce::Button*> (&arrangementTab_),
                          static_cast<juce::Button*> (&mixerTab_) })
        button->setWantsKeyboardFocus (false);

    addAndMakeVisible (title_);
    addAndMakeVisible (status_);
    addAndMakeVisible (arrangementTab_);
    addAndMakeVisible (mixerTab_);
    addAndMakeVisible (panelTitle_);
    addAndMakeVisible (tempoLabel_);
    addAndMakeVisible (meterButton_);
    addAndMakeVisible (positionLabel_);
    addAndMakeVisible (playButton_);
    addAndMakeVisible (stopButton_);
    addAndMakeVisible (loopButton_);
    addAndMakeVisible (punchButton_);
    addAndMakeVisible (tempoSlider_);

    arrangementView_.onSeek = [this] (std::int64_t sample)
    {
        seekArrangement (sample);
    };
    arrangementView_.onClipEdited = [this] (model::ClipId clip, int track,
                                            model::Placement placement)
    {
        applyArrangementEdit (clip, track, placement);
    };
    arrangementView_.onClipCopied = [this] (model::ClipId clip, int track, model::Placement placement)
    {
        copyClipTo (clip, track, placement);
    };
    arrangementView_.onClipCreate = [this] (int track, std::int64_t start)
    {
        createClipAt (track, start);
    };
    arrangementView_.onClipOpen = [this] (model::ClipId clip)
    {
        openPianoRoll (clip);
    };
    arrangementView_.onTrackOpen = [this] (int track)
    {
        selectTrack (track);
        detailPanel_.setTab (DetailPanel::Tab::device);

        if (! detailVisible_)
            toggleDetail();   // a double-clicked track shows its devices even when folded
        refreshDetailPanel();
        resized();
    };
    arrangementView_.onTrackGain = [this] (model::TrackId id, double db, bool commit)
    {
        mixerSetGain (id, db, commit);
    };
    arrangementView_.onTrackMenu = [this] (int track) { showTrackMenu (track); };
    watchFrozenEdits();
    arrangementView_.onTrackSelected = [this] (int track) { selectTrack (track); };
    arrangementView_.onMasterSelected = [this] { selectMaster(); };
    arrangementView_.onMasterMenu = [this] { showMasterMenu(); };
    arrangementView_.onTrackArm = [this] (int track) { setArmedTrack (track); };
    arrangementView_.onTrackInputMenu = [this] (int track)
    {
        const auto& tracks = session_.project.tracks();

        if (track >= 0 && track < (int) tracks.size())
            showTakeInputMenu (tracks[(std::size_t) track].id);
    };
    arrangementView_.onTrackRenamed = [this] (int track, const juce::String& name)
    {
        renameTrack (track, name);
    };
    arrangementView_.onClipMixEdited = [this] (model::ClipId clip, model::ClipMix mix)
    {
        applyClipMix (clip, mix, TRANS ("clip: fades set"));
    };
    arrangementView_.onClipMenu = [this] (model::ClipId clip) { showClipMenu (clip); };
    arrangementView_.onAutomationEdited = [this] (model::TrackId track, const std::string& parameter,
                                                  std::vector<model::AutomationPoint> points)
    {
        applyAutomation (track, parameter, std::move (points));
    };
    arrangementView_.onBrowserDrop = [this] (const juce::String& description, int track,
                                             std::int64_t start, bool onLabel)
    {
        applyBrowserItem (description, track, start, onLabel);
    };
    arrangementView_.onNewTrackDrop = [this] (const juce::StringArray& items, std::int64_t start)
    {
        createTrackFromDrop (items, start);
    };

    browserButton_.setTooltip (TRANS ("Show the browser"));
    browserButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    browserButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.85f));
    browserButton_.onClick = [this] { toggleBrowser(); };

    // Same pattern for the bottom strip: the panel hides itself, the header
    // offers the way back.
    detailButton_.setTooltip (TRANS ("Show the device / clip panel"));
    detailButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    detailButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.85f));
    detailButton_.onClick = [this] { toggleDetail(); };

    fileButton_.setTooltip (TRANS ("New / Open / Save As"));
    fileButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    fileButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    fileButton_.setWantsKeyboardFocus (false);
    fileButton_.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (fileButton_);

    editButton_.setTooltip (TRANS ("Undo, clipboard, split and join, new tracks"));
    editButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    editButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    editButton_.setWantsKeyboardFocus (false);
    editButton_.onClick = [this] { showEditMenu(); };
    addAndMakeVisible (editButton_);

    // Preferences live in their own window; the header entry is here so the
    // themes are findable without opening FILE first.
    settingsButton_.setTooltip (TRANS ("Settings: theme and application preferences"));
    settingsButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    settingsButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    settingsButton_.setWantsKeyboardFocus (false);
    settingsButton_.onClick = [this] { showSettings(); };
    addAndMakeVisible (settingsButton_);

    addChildComponent (browserButton_);
    addChildComponent (detailButton_);

    // The corner button Ableton puts at the bottom right: one control for the
    // detail strip, in the same corner open or closed. Added after the strip
    // so it stays on top of it.
    detailToggle_.onClick = [this] { toggleDetail(); };
    addChildComponent (detailToggle_);

    addChildComponent (browser_);

    browser_.onInstrumentChosen = [this] (const std::string& key, const juce::String&)
    {
        applyBrowserItem ("instrument:" + juce::String (key), browserTargetTrack(), 0, true);
    };
    browser_.onEffectChosen = [this] (const std::string& key, const juce::String&)
    {
        applyBrowserItem ("effect:" + juce::String (key), browserTargetTrack(), 0, true);
    };
    browser_.onSynthPresetChosen = [this] (const juce::String& preset)
    {
        applyBrowserItem ("synthpreset:" + preset, browserTargetTrack(), 0, true);
    };
    browser_.onEffectPresetChosen = [this] (const std::string& key, const juce::String& preset)
    {
        applyBrowserItem ("effectpreset:" + juce::String (key) + "|" + preset,
                          browserTargetTrack(), 0, true);
    };
    browser_.onFileChosen = [this] (const juce::File& file)
    {
        // A sample becomes a new MIDI track that plays it.
        if (! file.hasFileExtension ("mid;midi"))
        {
            addSampleTrack (file);
            return;
        }

        // A MIDI file: at the playhead's bar on the selected track.
        const auto bar = samplesPerBar();
        const auto playhead = arrangement_ != nullptr ? arrangement_->positionSamples() : 0;
        const auto start = bar > 0.0 ? (std::int64_t) std::llround (
                               std::floor ((double) playhead / bar + 1.0e-9) * bar) : playhead;
        applyBrowserItem ("file:" + file.getFullPathName(), browserTargetTrack(), start, false);
    };
    browser_.onPreview = [this] (const juce::File& file) { previewFile (file); };
    browser_.onScanPlugins = [this] { scanPlugins(); };
    browser_.onAddPlace = [this] { addBrowserPlace(); };
    arrangementView_.audioSamplesPerPeak = AudioPool::samplesPerPeak;
    arrangementView_.audioPeaks = [this] (model::AudioFileId id, bool right) -> const std::vector<float>*
    {
        const auto* peaks = audioPool_.stereoPeaks (id);

        if (peaks == nullptr)
            return nullptr;

        if (right)
            return peaks->right.empty() ? nullptr : &peaks->right;

        return &peaks->left;
    };
    arrangementView_.audioName = [this] (model::AudioFileId id)
    {
        const auto* file = session_.project.findAudioFile (id);
        return file != nullptr
            ? juce::File (juce::String::fromUTF8 (file->path.c_str())).getFileNameWithoutExtension()
            : juce::String ("AUDIO");
    };
    arrangementView_.onFilesDropped = [this] (const juce::StringArray& files, int track,
                                              std::int64_t start, bool onLabel)
    {
        importFilesAt (files, track, start, onLabel);
    };

    arrangementView_.onAddTrack = [this] { addTrack(); };
    arrangementView_.onMasterGain = [this] (double db, bool commit)
    {
        setMasterGain (db, commit);
    };
    arrangementView_.masterLevelLeft = [this] { return meterLevelLeft_; };
    arrangementView_.masterLevelRight = [this] { return meterLevelRight_; };
    arrangementView_.masterHoldLeft = [this] { return meterHoldLeft_; };
    arrangementView_.masterHoldRight = [this] { return meterHoldRight_; };
    arrangementView_.trackLevel = [this] (int track, bool right) -> float
    {
        const auto& levels = right ? trackMeterRight_ : trackMeterLeft_;
        return track >= 0 && track < (int) levels.size() ? levels[(std::size_t) track] : 0.0f;
    };
    arrangementView_.trackHold = [this] (int track, bool right) -> float
    {
        const auto& holds = right ? trackHoldRight_ : trackHoldLeft_;
        return track >= 0 && track < (int) holds.size() ? holds[(std::size_t) track] : 0.0f;
    };
    arrangementView_.onTrackMuteSolo = [this] (int track, bool solo, bool on)
    {
        setTrackMuteSolo (track, solo, on);
    };
    arrangementView_.onTrackOutputMenu = [this] (int track)
    {
        const auto& tracks = session_.project.tracks();

        if (track >= 0 && track < (int) tracks.size())
            showTrackOutputMenu (tracks[(std::size_t) track].id);
    };
    arrangementView_.onTrackSend = [this] (int track, model::TrackId target,
                                           double gain, bool commit)
    {
        const auto& tracks = session_.project.tracks();

        if (track >= 0 && track < (int) tracks.size())
            mixerSetSend (tracks[(std::size_t) track].id, target, gain, commit);
    };

    arrangementView_.onMoveTrack = [this] (model::TrackId id, int target)
    {
        moveTrackTo (id, target);
    };
    browser_.onHide = [this] { toggleBrowser(); };

    pianoRoll_.onPatternEdited = [this] (model::Pattern pattern)
    {
        applyPatternEdit (std::move (pattern));
    };
    pianoRoll_.onGenerate = [this] { showGeneratePanel(); };
    pianoRoll_.onLoopToggled = [this] { toggleSelectedLoop(); };
    detailPanel_.setClipTools (&pianoRoll_.tools());
    // In Clip View "close" means back to the device chain; the selection
    // would reopen the clip right away otherwise.
    pianoRoll_.onClose = [this]
    {
        detailPanel_.setTab (DetailPanel::Tab::device);
        grabKeyboardFocus();
    };
    // The piano roll lives in the detail strip's clip tab (Clip View, ADR 0042).
    detailPanel_.setClipEditor (&pianoRoll_);
    // Audio clips get the sample editor in the same slot (ADR 0046).
    detailPanel_.setAudioEditor (&sampleEditor_);
    sampleEditor_.onTrim = [this] (std::int64_t from, std::int64_t to)
    {
        trimSelectedAudioClip (from, to);
    };
    sampleEditor_.onLoop = [this] (std::int64_t from, std::int64_t to)
    {
        loopSelectedAudioClip (from, to);
    };
    sampleEditor_.onWarp = [this] (model::ClipWarp warp) { applyClipWarp (warp); };
    sampleEditor_.onDetect = [this] (float sensitivity)
    {
        return detectSliceMarkers (sensitivity);
    };
    sampleEditor_.onWarpAnchors = [this] (float sensitivity)
    {
        anchorsFromDetectedOnsets (sensitivity);
    };
    sampleEditor_.onSlice = [this] (const std::vector<std::int64_t>& markers)
    {
        sliceSelectedAudioClip (markers);
    };
    sampleEditor_.onToMidi = [this] (const std::vector<std::int64_t>& markers)
    {
        sampleToMidi (markers);
    };
    sampleEditor_.onDenoise = [this] (std::int64_t from, std::int64_t to)
    {
        denoiseClip (arrangementView_.selectedClip(), from, to);
    };
    sampleEditor_.onDeclick = [this] (std::int64_t from, std::int64_t to)
    {
        declickClip (arrangementView_.selectedClip(), from, to);
    };
    sampleEditor_.onPitch = [this] (std::int64_t from, std::int64_t to,
                                    PitchScale scale, int root, float strength)
    {
        pitchCorrectClip (arrangementView_.selectedClip(), from, to, scale, root, strength);
    };
    arrangementView_.onLoopEdited = [this] (model::LoopRegion loop, bool commit)
    {
        editLoopFromRuler (loop, commit);
    };
    arrangementView_.onMarkerMoved = [this] (model::MarkerId id, std::int64_t sample)
    {
        editMarker (id, sample, std::nullopt);
    };
    arrangementView_.onMarkerRenamed = [this] (model::MarkerId id, const juce::String& name)
    {
        editMarker (id, std::nullopt, name);
    };
    arrangementView_.onMarkerDeleted = [this] (model::MarkerId id) { deleteMarker (id); };
    arrangementView_.onMarkerAdded = [this] (std::int64_t sample) { addMarkerAt (sample); };
    arrangementView_.onMarkerClicked = [this] (model::MarkerId marker)
    {
        for (const auto& candidate : session_.project.markers())
            if (candidate.id == marker)
            {
                seekArrangement (candidate.sample);
                return;
            }
    };
    addAndMakeVisible (arrangementView_);

    // Bottom detail strip (device chain / selected clip). It only ever reads
    // the project through refreshDetailPanel and reports gestures back here.
    detailPanel_.onOpenInstrument = [this] { detailOpenInstrument(); };
    detailPanel_.onAddEffect = [this] (int index) { detailAddEffect (index); };
    detailPanel_.onOpenInsertEditor = [this] (int index) { detailInsertAction (index, 1); };
    detailPanel_.onInsertPresetMenu = [this] (int index) { showInsertPresetMenu (index); };
    detailPanel_.onInsertRandom = [this] (int index) { randomizeInsert (index); };

    deviceSelectionEnd_.onClick = [this] { detailPanel_.clearDeviceSelection(); };
    arrangementView_.addMouseListener (&deviceSelectionEnd_, true);
    mixerPanel_.addMouseListener (&deviceSelectionEnd_, true);
    pianoRoll_.addMouseListener (&deviceSelectionEnd_, true);
    detailPanel_.onToggleBypass = [this] (int index) { detailInsertAction (index, 2); };
    detailPanel_.onMoveInsertUp = [this] (int index) { detailInsertAction (index, 3); };
    detailPanel_.onMoveInsertDown = [this] (int index) { detailInsertAction (index, 4); };
    detailPanel_.onRemoveInsert = [this] (int index) { detailInsertAction (index, 5); };
    detailPanel_.onLoadInsertIr = [this] (model::InsertId id) { chooseConvolutionIr (id); };
    detailPanel_.onClearInsertIr = [this] (model::InsertId id) { clearConvolutionIr (id); };
    detailPanel_.onInstrumentPresets = [this]
    {
        const int track = lastTrack_;
        synthPresetMenu().showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                         [this, track] (int result) { handleSynthMenuResult (track, result); });
    };
    detailPanel_.onInstrumentRandom = [this] { handleSynthMenuResult (lastTrack_, 39991); };
    detailPanel_.onInstrumentPresetStep = [this] (int direction) { stepSynthPreset (lastTrack_, direction); };
    detailPanel_.onInstrumentPresetMenu = [this] { showInstrumentPresetMenu(); };
    detailPanel_.onInstrumentBankStep = [this] (int direction) { stepInstrumentPreset (lastTrack_, direction); };
    detailPanel_.onSamplerParam = [this] (int param, float value, bool end)
    {
        const auto* track = detailTrack();

        if (track != nullptr && isSynthInstrumentKey (track->instrument))
            detailSynthParam (param, value, end);
        else if (track != nullptr && isDrumRackInstrumentKey (track->instrument))
            detailDrumParam (param, value, end);
        else if (track != nullptr && isMultiSampleInstrumentKey (track->instrument))
            detailZoneParam (param, value, end);
        else
            detailSamplerParam (param, value, end);
    };
    detailPanel_.onInsertParam = [this] (int index, int param, float value, bool end)
    {
        detailInsertParam (index, param, value, end);
    };
    detailPanel_.onInsertAutomate = [this] (int index, int param) { detailInsertAutomate (index, param); };
    detailPanel_.onOpenClip = [this]
    {
        if (const auto clip = arrangementView_.selectedClip(); clip != 0)
            openPianoRoll (clip);
    };
    detailPanel_.onToggleClipLoop = [this] { toggleSelectedLoop(); };
    detailPanel_.onSelectTake = [this] (int row) { selectClipTake (row); };
    detailPanel_.onDuplicateClip = [this] { duplicateSelectedClip(); };
    detailPanel_.onDeleteClip = [this] { deleteSelectedClip(); };
    detailPanel_.onSampleDropped = [this] (const juce::File& file) { loadSampleIntoDevice (file); };
    detailPanel_.onMidiEffectParam = [this] (int param, float value, bool end) { detailArpParam (param, value, end); };
    detailPanel_.onMidiEffectBypass = [this]
    {
        if (const auto* track = detailTrack(); track != nullptr && ! track->arp.empty())
        {
            auto settings = decodeArp (track->arp);
            settings.enabled = ! settings.enabled;
            applyTrackEdit (std::make_unique<model::SetTrackArp> (track->id, encodeArp (settings)),
                            settings.enabled ? TRANS ("arpeggiator: on") : TRANS ("arpeggiator: bypassed"));
            refreshDetailPanel();
        }
    };
    detailPanel_.onMidiEffectRemove = [this]
    {
        if (const auto* track = detailTrack(); track != nullptr && ! track->arp.empty())
        {
            applyTrackEdit (std::make_unique<model::SetTrackArp> (track->id, std::string()),
                            TRANS ("arpeggiator: removed"));
            refreshDetailPanel();
        }
    };
    detailPanel_.onMidiFxParam = [this] (int slot, int param, float value, bool end)
    {
        detailMidiFxParam (slot, param, value, end);
    };
    detailPanel_.onMidiFxBypass = [this] (int slot) { detailMidiFxAction (slot, 1); };
    detailPanel_.onMidiFxRemove = [this] (int slot) { detailMidiFxAction (slot, 2); };
    detailPanel_.onMidiFxMove = [this] (int position, int delta) { detailMidiFxMove (position, delta); };
    detailPanel_.onMidiFxPresetMenu = [this] (int slot) { showMidiFxPresetMenu (slot); };
    detailPanel_.onMidiFxPresetStep = [this] (int slot, int direction) { stepMidiFxPreset (slot, direction); };
    detailPanel_.onMidiFxRandom = [this] (int slot) { randomizeMidiFxSequencer (slot); };
    detailPanel_.onBrowserItemDropped = [this] (const juce::String& description)
    {
        applyBrowserItem (description, browserTargetTrack(), 0, true);
    };
    detailPanel_.onDrumPadDropped = [this] (int pad, const juce::File& file) { setDrumPadSample (pad, file); };
    detailPanel_.onDrumPadClicked = [this] (int pad) { auditionDrumPad (pad); };
    detailPanel_.onDrumPadCleared = [this] (int pad) { clearDrumPad (pad); };
    detailPanel_.onDrumPadChoose = [this] (int pad) { chooseDrumPadSample (pad); };
    detailPanel_.onDrumKitMenu = [this] { showDrumKitMenu(); };
    detailPanel_.onHide = [this] { toggleDetail(); };
    addAndMakeVisible (detailPanel_);

    // Mixer (ADR 0047): hidden until the MIXER tab is shown; refreshMixer
    // rebuilds its strips from the project.
    addChildComponent (mixerPanel_);

    arrangementView_.onSelectionChanged = [this]
    {
        // Selecting a clip brings up Clip View, like Ableton, and marks its
        // track as the selected one. SPACE now starts from this clip.
        if (const auto clip = arrangementView_.selectedClip(); clip != 0)
        {
            setMasterSelected (false);
            playOriginIsClip_ = true;
            detailPanel_.setTab (DetailPanel::Tab::clip);

            if (! detailVisible_)
                toggleDetail();   // a clicked clip is shown even when the strip was folded

            if (const auto trackId = session_.project.trackOf (clip))
                for (std::size_t i = 0; i < session_.project.tracks().size(); ++i)
                    if (session_.project.tracks()[i].id == *trackId)
                        arrangementView_.setSelectedTrack (lastTrack_ = (int) i);
        }

        refreshDetailPanel();
        resized();   // Clip View height depends on whether a pattern is open
    };
    arrangementView_.onTimeSelectionChanged = [this]
    {
        // The lane selection is time, not a clip (ADR 0081). It has no model
        // of its own: the status line is where the range becomes legible.
        if (! arrangementView_.hasTimeSelection())
        {
            // A clip selection replaced the range (its name is already in the
            // detail strip). Only the selection line is retired here, so a
            // take or an edit message does not vanish under a clip click.
            if (timeSelectionStatus_.isNotEmpty() && statusText_ == timeSelectionStatus_)
            {
                timeSelectionStatus_ = {};
                statusText_ = {};
                updateStatus();
            }

            return;
        }

        // Bars for where it sits, seconds for how long it is: the two things a
        // range is used for (export length, loop length) in one line.
        const auto start = arrangementView_.timeSelectionStart();
        const auto end = arrangementView_.timeSelectionEnd();
        const auto seconds = sampleRate_ > 0.0 ? (double) (end - start) / sampleRate_ : 0.0;

        playOrigin_ = start;
        playOriginIsClip_ = false;

        timeSelectionStatus_ = TRANS ("selection: {range}  ·  {seconds} s"_u)
                                   .replace ("{range}", barRangeLabel (start, end))
                                   .replace ("{seconds}",
                                             juce::String (seconds, seconds >= 10.0 ? 1 : 3));
        statusText_ = timeSelectionStatus_;
        updateStatus();
    };
    detailPanel_.onTabChanged = [this] { resized(); };

    // The device opens from the first paint (see paint()): the window is on
    // screen before WASAPI takes its seconds to start. Until it is up the line
    // says so, and Play / Rec wait for it (the ctor below appends the project
    // state behind this sentence).
    statusText_ = TRANS ("audio: opening the device");
    audioSentence_ = statusText_;

    // A window that starts minimised never paints: open the device anyway.
    // openAudioDevice() does nothing once the first paint has opened it.
    juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->openAudioDevice();
    });
    // The change listener is added once the device is open (openAudioDevice):
    // the fallback to the default device, when the saved one is gone, must not
    // be written back over the user's saved choice.
    pluginRack_.setAudioConfig (sampleRate_, maxBlock_);
    pluginRack_.loadList (pluginListFile());
    refreshBrowser();
    arrangementView_.instrumentName = [this] (const std::string& key)
    {
        return instrumentLabelText (key);
    };
    arrangementView_.automationLabel = [this] (model::TrackId track, const std::string& parameter)
    {
        return automationLabelFor (track, parameter);
    };
    arrangementView_.automationStatic = [this] (model::TrackId track, const std::string& parameter)
    {
        return automationStaticFor (track, parameter);
    };

    {
        // Every launch starts a new project; FILE > Open Last Project goes back
        // to the one that was open before. Read it now: the new project's
        // first autosave rewrites last-project.txt.
        lastProjectAtLaunch_ = lastProjectFile();
        projectFile_ = newUntitledProjectFile();
    }

    // A restricted process (started by a script, an installer, or through the
    // system's "unknown publisher" prompt) can be below the user's trust level,
    // and then it cannot write the profile at all: every save fails and even
    // the system folder dialogs refuse. Pick the first place that actually
    // accepts writes once, at startup, so autosave keeps working instead of
    // nagging on every edit.
    bool relocatedSession = false;

    if (! canWriteToFolder (projectFile_.getParentDirectory()))
        for (const auto& candidate : recoveryCandidates (projectFile_))
            if (canWriteToFolder (candidate.getParentDirectory()))
            {
                projectFile_ = candidate;
                relocatedSession = true;
                break;
            }

    juce::String loadError;
    bool loadedSession = false;
    session_ = loadSessionOrDemo (loadedSession, loadError);

    if (loadError.isNotEmpty())
        statusText_ += "  ·  "_u
                    + TRANS ("{error}  ·  new project"_u).replace ("{error}", loadError);
    else
        statusText_ += "  ·  "_u
                    + (loadedSession ? TRANS ("project loaded") : TRANS ("new project"));

    if (relocatedSession)
        statusText_ += "  ·  "_u
                    + TRANS ("profile is read-only, saving to {folder}")
                          .replace ("{folder}", projectFile_.getFullPathName());

    // The user's own folder (ADR 0079): created once, never touched again. A
    // failure is reported and the app carries on without it.
    {
        juce::String libraryError;

        if (! ensureUserLibrary (userLibraryDirectory(), libraryError))
            statusText_ += "  ·  "_u
                        + TRANS ("user library: {error}").replace ("{error}", libraryError);
    }

    updateStatus();

    syncTempoControl();

    unfreezeMissingFiles();   // ADR 0125: before the first build
    rebuildArrangement();
    showView (View::arrangement);
    refreshTransport();
    refreshPositionLabel();

    startTimerHz (30);
    setSize (1240, 820);

    // A project loaded from disk is what an explicit open gives: its baseline
    // is the file as it stands. A fresh untitled bundle has none; it is
    // unsaved from its first edit until the user saves it somewhere.
    if (loadedSession)
    {
        takeBaseline();
    }
    else
    {
        // Nothing to save until the first edit: an untouched new project has
        // no asterisk and closes without a prompt.
        savedBaseline_ = {};
        savedBaseline_.fresh = model::serialise (session_.project);
        refreshTitleDirty();
    }
}

MainComponent::~MainComponent()
{
    // Hide the panels while their pointers are still valid: each one reports
    // the change, and the scrim follows it.
    for (auto* panel : { shortcutsWindow_.get(), settingsWindow_.get(), audioSettingsWindow_.get(), eq8Window_.get(),
                         snapshotNameWindow_.get() })
        if (panel != nullptr)
            panel->setVisible (false);

    releaseAudioWriters();
    recordThread_.stopThread (2000);
    cancelFreeze();   // its thread drives the shared hosts and modules
    keyboardState_.removeListener (this);
    stopTimer();
    deviceManager_.removeChangeListener (this);
    deviceManager_.removeAudioCallback (this);
    deviceManager_.closeAudioDevice();

    // Safety net for paths that bypass the close button (the main window
    // already flushes on close). The callback is detached, so grabbing the
    // plugin chunks here cannot race the audio thread.
    flushSession();

    setLookAndFeel (nullptr);
}

juce::File MainComponent::appDataDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("PhreeDaw");
}

juce::File MainComponent::bundledFactorySamplesDirectory()
{
    // Existing installs keep the pack next to the exe (ADR 0079), and the copy
    // under %LOCALAPPDATA%\Programs\PhreeDaw keeps the same layout. Nothing
    // stops the app when it is missing: that is just "pack not installed".
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getParentDirectory()
               .getChildFile ("Factory Samples");
}

juce::File MainComponent::userLibraryDirectory()
{
    return m3::userLibraryFolder (projectDirectory());
}

juce::File MainComponent::factorySamplesDirectory()
{
    // The install first (projects already point at its files), then the pack
    // the user downloaded into their own library. Empty when neither exists.
    return m3::factoryPackFolder (bundledFactorySamplesDirectory(), userLibraryDirectory());
}

juce::File MainComponent::defaultSessionFile()
{
    // Projects live where a person looks for them — Documents\PhreeDaw — not
    // buried in a roaming profile nobody browses. A project is a folder
    // (ADR 0112), so the fallback is `<Documents>/PhreeDaw/M3/M3.phd`.
    // Settings, the plugin list and the shortcut file stay in AppData.
    const auto folder = projectDirectory().getChildFile ("M3");
    (void) folder.createDirectory();

    return folder.getChildFile ("M3.phd");
}

juce::File MainComponent::projectDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("PhreeDaw");
}

juce::File MainComponent::sessionFile() const
{
    return projectFile_ == juce::File() ? defaultSessionFile() : projectFile_;
}

juce::File MainComponent::newUntitledProjectFile()
{
    const auto folder = projectDirectory().getChildFile ("Projects");
    (void) folder.createDirectory();

    // A project is a folder (ADR 0112): `<name>/<name>.phd`, so the first
    // autosave already writes a bundle and its media sits inside it.
    const auto name = folder.getNonexistentChildFile ("Untitled", "", false);
    return name.getChildFile (name.getFileName() + ".phd");
}

juce::File MainComponent::lastProjectFile()
{
    const auto last = appDataDirectory().getChildFile ("last-project.txt")
                          .loadFileAsString().trim();
    return juce::File::isAbsolutePath (last) ? juce::File (last) : juce::File();
}

void MainComponent::refreshWindowTitle()
{
    // The project in the title bar: two projects can look identical otherwise.
    // The asterisk marks edits no explicit save recorded; windowDirty_ is the
    // last answer, so this stays a pure repaint.
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName ((windowDirty_ ? juce::String ("*") : juce::String())
                         + sessionFile().getFileNameWithoutExtension() + " - PhreeDaw");
}

void MainComponent::parentHierarchyChanged()
{
    refreshWindowTitle();
}

void MainComponent::setProjectFile (const juce::File& file)
{
    projectFile_ = file;
    refreshWindowTitle();
    phlyRack_.setMediaDirectory (file.getParentDirectory());
    (void) appDataDirectory().createDirectory();
    (void) appDataDirectory().getChildFile ("last-project.txt")
               .replaceWithText (file.getFullPathName());
}

SessionProject MainComponent::loadSessionOrDemo (bool& loaded, juce::String& error)
{
    loaded = false;
    error.clear();

    const auto file = sessionFile();

    if (! file.existsAsFile())
        return makeEmptyProject (sampleRate_, 120.0);

    SessionProject result;

    if (! loadProjectFile (file, result, error))
        return makeDemoProject (sampleRate_, 124.0);

    loaded = true;
    return result;
}

bool MainComponent::loadProjectFile (const juce::File& file, SessionProject& out,
                                     juce::String& error)
{
    std::string parseError;
    auto project = model::deserialise (file.loadFileAsString().toStdString(),
                                       parseError);

    if (! project.has_value())
    {
        error = TRANS ("project file invalid: {error}").replace ("{error}", juce::String (parseError));
        return false;
    }

    // Pre-v6 files carry only demo content ids; give them real patterns and
    // track instruments before deriving what the engines play.
    upgradeLegacyDemo (*project);
    (void) retireRemovedInstruments (*project);
    convertToDeviceRate (*project);

    m3::ContentBank bank;
    std::string why;

    // Missing names are collected again by refreshContent() once the session
    // owns the project and its file; here they would only play silence anyway.
    (void) syncSampleInstruments (*project, file);

    if (! contentFromProject (*project, instruments(), bank, why)
        || ! sessionProjectIsPlayable (*project, bank, why))
    {
        error = TRANS ("the project file could not be read: {error}")
                    .replace ("{error}", juce::String (why));
        return false;
    }

    out = SessionProject { std::move (*project), std::move (bank) };
    return true;
}

juce::StringArray MainComponent::syncSampleInstruments (const model::Project& project,
                                                        const juce::File& projectFile)
{
    (void) instruments();   // make sure the bank exists at the device rate

    juce::StringArray missing;

    // A key that already holds a real sample is decoded once. A key that holds
    // the silent buffer is retried: the file may have been missing when the
    // project was first opened and found since (ADR 0112).
    const auto decode = [this, &projectFile, &missing] (const std::string& path)
    {
        if (path.empty())
            return;

        const auto key = sampleInstrumentKey (path);

        if (const auto* existing = instruments_->find (key);
            existing != nullptr && existing->sample != instruments_->silence().sample)
            return;

        const auto file = resolveProjectPath (projectFile,
                                              juce::String::fromUTF8 (path.c_str()));

        if (! file.existsAsFile())
            missing.addIfNotAlreadyThere (file.getFileName());

        // Decoded once per key at the device rate (up to two minutes); a
        // missing file plays silent instead of rejecting the project.
        instruments_->addSample (key,
                                 file.existsAsFile() ? audioPool_.decodePreview (file, sampleRate_, 120.0)
                                                     : nullptr);
    };

    for (const auto& track : project.tracks())
    {
        // Every drum pad is one decoded file in the same bank (ADR 0105).
        if (isDrumRackInstrumentKey (track.instrument))
            for (const auto& pad : decodeDrumKit (track.pluginState))
                decode (pad.path);

        if (isMultiSampleInstrumentKey (track.instrument))
            for (const auto& zone : decodeZones (track.pluginState))
                decode (zone.path);

        if (isSampleInstrumentKey (track.instrument))
            decode (sampleInstrumentPath (track.instrument));
    }

    return missing;
}

std::string MainComponent::projectAudioPath (const juce::File& file)
{
    // Only the install's pack stays absolute (ADR 0112). A copy in the user's
    // library belongs to this machine, so importing from it collects the file.
    if (! file.existsAsFile() || file.isAChildOf (bundledFactorySamplesDirectory()))
        return file.getFullPathName().toStdString();

    // Audio shares the project media folder with impulse responses (ADR 0104),
    // in its own subfolder so the two are easy to tell apart on disk.
    juce::String error;
    const auto stored = collectProjectMedia (sessionFile(), file, "Audio", error);

    // A read-only project folder or a locked file must not block the import:
    // the absolute path still plays on this machine.
    return stored.isNotEmpty() ? stored.toStdString()
                               : file.getFullPathName().toStdString();
}

const InstrumentBank& MainComponent::instruments()
{
    if (instruments_ == nullptr)
        instruments_ = std::make_unique<InstrumentBank> (sampleRate_);

    return *instruments_;
}

bool MainComponent::refreshContent()
{
    m3::ContentBank bank;
    std::string why;

    missingSampleFiles_ = syncSampleInstruments (session_.project, sessionFile());

    if (! contentFromProject (session_.project, instruments(), bank, why))
    {
        statusText_ = TRANS ("content: {reason}").replace ("{reason}", juce::String (why));
        updateStatus();
        return false;
    }

    // The running engines hold their own copies of notes and samples, so the
    // bank can be replaced while audio plays.
    session_.bank = std::move (bank);
    return true;
}

bool MainComponent::saveSession()
{
    // "Don't Save" already put the baseline back and the window is closing:
    // an autosave from here would write the discarded edits again.
    if (autosaveSuppressed_)
        return true;

    // A hosted plugin is the source of truth for its patch: snapshot the live
    // chunk into the model before writing. Transient, so saving never shows up
    // in CTRL+Z.
    (void) capturePluginStates();

    const auto file = sessionFile();
    const auto json = model::serialise (session_.project);

    // An untouched new project that was never written has nothing to
    // protect: writing it would leave an UntitledN folder behind and make it
    // "the last project". The first edit writes it as before.
    if (! file.existsAsFile() && isUntouchedFreshProject (json, savedBaseline_))
        return true;

    const auto saved = saveProjectJson (file, juce::String (json));

    // An untitled project becomes "the last project" once it exists on disk.
    if (saved.succeeded() && file != lastProjectFile())
        (void) appDataDirectory().getChildFile ("last-project.txt")
                   .replaceWithText (file.getFullPathName());

    if (! saved.succeeded())
    {
        // "Save failed" alone leaves the user guessing between a permissions
        // problem (the Windows dialog already said "you don't have permission
        // to save in this location") and a full or locked disk. Ask the folder
        // itself and say which one it is.
        const auto folder = file.getParentDirectory();
        const auto level = processIntegrityName();

        statusText_ = canWriteToFolder (folder)
            ? TRANS ("project: could not write {file}  (disk full, or the file is open elsewhere)")
                  .replace ("{file}", file.getFullPathName())
            : TRANS ("project: no write permission in {folder}{integrity}  - start PhreeDaw from its shortcut")
                  .replace ("{folder}", folder.getFullPathName())
                  .replace ("{integrity}",
                            level.isEmpty()
                                ? juce::String()
                                : "  "_u + TRANS ("(this window runs at {level} integrity)")
                                              .replace ("{level}", level));
        updateStatus();
        return false;
    }

    // The profile directory is not always writable (read-only profile, a
    // sandboxed or low-integrity process). The edit is on disk either way;
    // say where, so nobody has to guess.
    if (saved.recovery)
    {        statusText_ = TRANS ("project: cannot write {file}  ·  recovery copy in {recovery}"_u)
                        .replace ("{file}", file.getFullPathName())
                        .replace ("{recovery}", saved.written.getFullPathName());
        updateStatus();
    }

    return true;
}

bool MainComponent::saveProject()
{
    // A project still in the app's own folder has no name the user chose:
    // Save asks where it goes, exactly like Save As (ADR 0112).
    if (isDefaultProjectLocation (sessionFile(), projectDirectory()))
    {
        saveProjectAs();
        return false;
    }

    if (! saveSession())
        return false;

    takeBaseline();
    statusText_ = TRANS ("project: saved {file}").replace ("{file}", sessionFile().getFileName());
    updateStatus();
    return true;
}

bool MainComponent::projectHasUnsavedChanges()
{
    // A plugin capture can land here again through updateStatus(); the answer
    // it would compute is the one already on screen, so reuse it.
    if (dirtyCheckRunning_)
        return windowDirty_;

    dirtyCheckRunning_ = true;

    // Hosted plugin patches are part of the document (ADR 0028), so they are
    // captured first: a patch tweak is an unsaved change too.
    (void) capturePluginStates();

    const auto current = model::serialise (session_.project);
    dirtyCheckRunning_ = false;

    return phree::m3::hasUnsavedChanges (current, savedBaseline_);
}

void MainComponent::takeBaseline()
{
    (void) capturePluginStates();
    savedBaseline_ = { model::serialise (session_.project), true };
    refreshTitleDirty();
}

void MainComponent::refreshTitleDirty()
{
    windowDirty_ = projectHasUnsavedChanges();
    refreshWindowTitle();
}

void MainComponent::finishAfterSave()
{
    auto next = std::move (afterSave_);
    afterSave_ = nullptr;

    if (next)
        next();
}

void MainComponent::confirmLeaveProject (std::function<void()> proceed)
{
    if (quitPromptOpen_)
        return;   // one prompt is up already: a second click changes nothing

    if (! projectHasUnsavedChanges())
    {
        proceed();
        return;
    }

    const auto name = sessionFile().getFileNameWithoutExtension();
    quitPromptOpen_ = true;

    juce::AlertWindow::showAsync (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("PhreeDaw")
            .withMessage (TRANS ("Save changes to \"{name}\" before closing?")
                              .replace ("{name}", name))
            .withButton (TRANS ("Save"))
            .withButton (TRANS ("Don't Save"))
            .withButton (TRANS ("Cancel")),
        [this, proceed] (int result)
        {
            quitPromptOpen_ = false;

            const auto choice = closePromptChoice (result);

            if (choice == ClosePromptChoice::save)
            {
                // Save As opens its own dialog when the project is still
                // unnamed; it finishes the quit when it lands, and a cancel
                // there leaves the window open.
                const auto asksWhere = isDefaultProjectLocation (sessionFile(),
                                                                projectDirectory());
                afterSave_ = proceed;

                if (! saveProject())
                {
                    if (! asksWhere)
                        afterSave_ = nullptr;   // the save failed; the status says why

                    return;
                }

                finishAfterSave();
            }
            else if (choice == ClosePromptChoice::dontSave)
            {
                if (discardUnsavedChanges())
                    proceed();
            }
            // Cancel, and dismissing the dialog, change nothing.
        });
}

bool MainComponent::discardUnsavedChanges()
{
    const auto file = sessionFile();
    juce::String error;

    if (savedBaseline_.valid)
    {
        if (restoreSavedBaseline (file, savedBaseline_.bytes, error))
            return true;

        // The restore did not land: the file still holds the autosaved edits,
        // so keep the window open and say so rather than close on a lie.
        statusText_ = TRANS ("project: {error}  ·  the autosaved edits are still there"_u)
                          .replace ("{error}", error);
        updateStatus();
        return false;
    }

    // Never explicitly saved: there is no version to go back to. The untitled
    // bundle goes only when it holds nothing but the project file.
    autosaveSuppressed_ = true;

    if (removeUntitledBundle (file, projectDirectory().getChildFile ("Projects"),
                              savedBaseline_, error))
    {
        statusText_ = TRANS ("project: discarded the untitled project");
        updateStatus();
        return true;
    }

    if (error.isNotEmpty())
    {
        statusText_ = TRANS ("project: {error}  ·  the autosaved edits are still there"_u)
                          .replace ("{error}", error);
        updateStatus();
    }

    return true;   // the bundle was kept on purpose: nothing was lost
}

void MainComponent::writeUiSnapshots (const juce::File& folder, const juce::File& project)
{
    (void) folder.createDirectory();

    const auto shoot = [this, &folder] (const juce::String& name)
    {
        const auto file = folder.getChildFile (name + ".png");
        (void) file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), out);
    };

    shoot ("1-new-project");

    if (! project.existsAsFile())
        return;

    openProjectFile (project);
    shoot ("2-arrangement");

    for (const auto& track : session_.project.tracks())
        for (const auto id : track.clipOrder)
            if (const auto* clip = session_.project.findClip (id);
                clip != nullptr && clipPattern (session_.project, *clip) != nullptr
                && arrangementView_.selectedClip() == 0)
                arrangementView_.selectClip (id);

    shoot ("3-clip-selected");
    toggleDetailTab();
    shoot ("4-other-detail-tab");
    showView (View::mixer);
    shoot ("5-mixer");
    showView (View::arrangement);
    showShortcuts();
    shoot ("6-shortcuts");
}

juce::String MainComponent::exportHeadless (const juce::File& project, const juce::File& out)
{
    if (! project.existsAsFile())
        return "export: no project at " + project.getFullPathName();

    openProjectFile (project);
    return exportMixdown (out, std::nullopt);
}

void MainComponent::requestQuit (std::function<void()> quit)
{
    // No flushSession here: after "Don't Save" it would write the discarded
    // edits back, and after "Save" everything is already on disk.
    confirmLeaveProject ([quit] { quit(); });
}

bool MainComponent::capturePluginStates()
{
    bool captured = false;
    std::vector<model::TrackId> ids;

    for (const auto& track : session_.project.tracks())
        ids.push_back (track.id);

    const auto reportTooLarge = [this] (const juce::String& who, std::size_t bytes)
    {
        statusText_ = TRANS ("plugin: {who} state is too large to save ({bytes} bytes)")
                          .replace ("{who}", who)
                          .replace ("{bytes}", juce::String ((int) bytes));
        updateStatus();
    };

    for (const auto id : ids)
    {
        const auto* track = session_.project.findTrack (id);

        if (track == nullptr)
            continue;

        // The instrument chunk.
        if (isPluginInstrumentKey (track->instrument))
        {
            std::string state;

            if (pluginRack_.captureState (id, state) && state != track->pluginState)
            {
                if (state.size() > model::maxTrackPluginStateBytes)
                    reportTooLarge (juce::String (track->name), state.size());
                else
                {
                    undo_.executeTransient (
                        std::make_unique<model::SetTrackPluginState> (id, std::move (state)),
                        session_.project);
                    captured = true;
                }
            }
        }

        // Insert effect chunks. Hosts are addressed by the encoded slot id;
        // the chain is replaced as a whole, so build the updated list first.
        std::vector<model::Insert> inserts = track->inserts;
        bool insertsChanged = false;

        for (auto& insert : inserts)
        {
            if (! isPluginInstrumentKey (insert.key))
                continue;

            std::string state;

            if (! pluginRack_.captureState (PluginRack::insertSlot (insert.id), state)
                || state == insert.state)
                continue;

            if (state.size() > model::maxTrackPluginStateBytes)
            {
                reportTooLarge (juce::String (track->name) + " insert "
                                    + pluginRack_.displayName (insert.key),
                                state.size());
                continue;
            }

            insert.state = std::move (state);
            insertsChanged = true;
        }

        if (insertsChanged)
        {
            undo_.executeTransient (
                std::make_unique<model::SetTrackInserts> (id, std::move (inserts)),
                session_.project);
            captured = true;
        }
    }

    return captured;
}

void MainComponent::flushSession()
{
    if (capturePluginStates())
        (void) saveSession();
}

void MainComponent::configureLabel (juce::Label& label, float height,
                                    juce::Colour colour, juce::Justification justification)
{
    label.setFont (theme::font (height));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
    label.setInterceptsMouseClicks (false, false);
}

void MainComponent::configureAudio()
{
    // The user's choice from Audio Settings wins; first run gets 48 kHz / 512.
    const auto saved = juce::parseXML (audioSettingsFile());
    // Two inputs are opened so the armed track can record (ADR 0053); a saved
    // setup from Audio Settings keeps its own choice.
    const auto initError = deviceManager_.initialise (2, 2, saved.get(), true);

    if (initError.isNotEmpty())
    {
        audioWait_ = AudioWait::failed;
        setAudioSentence (TRANS ("audio unavailable: {reason}").replace ("{reason}", initError));
        return;
    }

    if (saved == nullptr)
    {
        auto setup = deviceManager_.getAudioDeviceSetup();
        setup.sampleRate = 48000.0;
        setup.bufferSize = 512;
        (void) deviceManager_.setAudioDeviceSetup (setup, true);
    }

    if (auto* device = deviceManager_.getCurrentAudioDevice())
    {
        sampleRate_ = device->getCurrentSampleRate() > 0.0
                          ? device->getCurrentSampleRate()
                          : 48000.0;
        maxBlock_ = std::max (device->getCurrentBufferSizeSamples(), 512);
        audioReady_ = true;
        audioWait_ = AudioWait::ready;
        setAudioSentence (TRANS ("{device}   ·   {rate} Hz   ·   {buffer} samples"_u)
                              .replace ("{device}", device->getName())
                              .replace ("{rate}", juce::String (sampleRate_, 0))
                              .replace ("{buffer}", juce::String (device->getCurrentBufferSizeSamples())));
    }
    else
    {
        audioWait_ = AudioWait::failed;
        setAudioSentence (TRANS ("audio unavailable: no output device"));
    }
}

void MainComponent::openAudioDevice()
{
    if (audioWait_ != AudioWait::asking)
        return;

    audioWait_ = AudioWait::opening;

    // The rate the engines were built at in the constructor, before the device
    // said what it runs at.
    const double launchRate = sampleRate_;
    const int launchBlock = maxBlock_;

    configureAudio();

    if (audioReady_ && (std::abs (sampleRate_ - launchRate) > 1.0e-6 || maxBlock_ != launchBlock))
    {
        // The device runs at another rate than the launch default. Put the
        // engines' rate back, so applyDeviceConfig sees the move and does what it
        // already does for a device change: convert the project, re-prepare the
        // plugins, rebuild every engine.
        sampleRate_ = launchRate;
        maxBlock_ = launchBlock;
        applyDeviceConfig();
    }

    // The engine was built before the device existed; it only reaches the device
    // through this call (rebuildArrangement() made it with nothing to attach to).
    if (audioReady_)
        attachAudioCallbackIfReady();

    // One message turn later: the change message JUCE queued while opening the
    // device (the fallback when the saved device is missing) is delivered first,
    // so it cannot rewrite the user's saved choice. Everything from then on is a
    // real device change.
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe != nullptr)
            safe->deviceManager_.addChangeListener (safe.getComponent());
    });

    if (playWhenReady_)
    {
        playWhenReady_ = false;

        if (audioWait_ == AudioWait::ready)
            togglePlayFromOrigin();
    }
}

void MainComponent::setAudioSentence (const juce::String& sentence)
{
    // The audio sentence leads the line (the constructor writes it while the
    // device is still opening); the project state and anything since follow it
    // after the first "  ·  ". Replace the sentence, keep the rest.
    const juce::String separator ("  ·  ");
    juce::String tail;

    if (audioSentence_.isNotEmpty() && statusText_.startsWith (audioSentence_))
    {
        const auto after = statusText_.fromFirstOccurrenceOf (separator, false, true);

        if (after.isNotEmpty())
            tail = separator + after;
    }

    statusText_ = sentence + tail;
    audioSentence_ = sentence;
    updateStatus();
}

void MainComponent::attachAudioCallbackIfReady()
{
    const bool shouldAttach = audioReady_
                           && arrangementReady_.load (std::memory_order_relaxed);

    if (shouldAttach && ! audioCallbackAttached_)
    {
        outputFade_.fadeIn();
        deviceManager_.addAudioCallback (this);
        audioCallbackAttached_ = true;
    }
    else if (! shouldAttach && audioCallbackAttached_)
    {
        deviceManager_.removeAudioCallback (this);
        audioCallbackAttached_ = false;
    }
}

std::unique_ptr<engine::AudioNode> MainComponent::makeStripNode (const model::Track& track,
                                                                  model::StripSlot slot)
{
    if (auto* module = phlyRack_.moduleFor (track.id, slot, track.strip.device (slot)))
        return std::make_unique<PhlyModuleNode> (*module, phlyRack_.liveMark (track.id, slot), phlyRack_.build());

    // The built-in devices always exist; if one ever fails, the slot is left
    // out (the track stays audible) and the reason reaches the status line.
    const auto key = phlyKey (slot == model::StripSlot::eq ? "eq3" : "comp");

    if (pluginErrors_.isNotEmpty())
        pluginErrors_ += "; ";

    pluginErrors_ += TRANS ("{track} strip {device}: unavailable")
                         .replace ("{track}", juce::String (track.name))
                         .replace ("{device}", phlyDisplayName (key));
    return nullptr;
}

void MainComponent::refreshClips()
{
    // A clip or note edit needs no new engine, and rebuilding one means a gap in
    // the sound and every ringing voice cut, each time, while playing.
    const auto missing = audioPool_.sync (session_.project, sampleRate_, sessionFile());

    if (arrangement_ == nullptr || ! missing.isEmpty() || ! refreshContent()
        || ! arrangement_->updateClips (session_.project, session_.bank, &audioPool_.bank(), &audioPool_.warpBank()))
    {
        rebuildArrangement();
        return;
    }

    arrangementLength_ = arrangement_->lengthSamples();
    arrangementView_.setProject (&session_.project, sampleRate_, arrangementLength_);
    arrangementView_.setPlayhead (arrangement_->positionSamples());
    applyArrangementLoop();
    refreshViewChrome();
}

void MainComponent::rebuildArrangement()
{
    // A freeze render drives the shared hosts and rack modules from its own
    // thread (ADR 0125): no second player until it is done, then one rebuild.
    if (freezeJob_ != nullptr)
        return;

    // Everything the old engine does not share happens first, while it still
    // plays: it holds its own copies of notes and samples, and decoding a new
    // file or rendering a warp can take far longer than any gap should.
    refreshContent();
    const auto missingAudio = audioPool_.sync (session_.project, sampleRate_, sessionFile());

    // An edit can arrive while the timeline is playing. Detach the callback
    // before touching the graph, keep the transport position, and resume from
    // there after the rebuilt player is ready.
    const bool wasPlaying = playing_ && arrangement_ != nullptr;
    if (audioCallbackAttached_)
    {
        // A dip, not a click: the engine goes silently. Bounded, in case the
        // device has stopped calling back.
        if (wasPlaying)
        {
            outputFade_.fadeOut();

            for (int waited = 0; waited < 60 && ! outputFade_.isSilent(); ++waited)
                juce::Thread::sleep (1);
        }

        deviceManager_.removeAudioCallback (this);
        audioCallbackAttached_ = false;
    }

    // Read after the fade: the transport ran on under it, and playback resumes
    // where it would have been, not a block back.
    const auto keepPosition = arrangement_ != nullptr
                                  ? arrangement_->positionSamples()
                                  : (std::int64_t) 0;

    arrangementReady_.store (false, std::memory_order_relaxed);

    // A track still made of the same things gets the same instrument in the new
    // player, still sounding. Plugin instruments stay out: their node is tied to
    // a host process.
    const auto tempo = session_.project.tempo();
    const auto carryScope = std::to_string (tempo) + ' ' + std::to_string (sampleRate_) + ' '
                          + std::to_string (maxBlock_);
    std::set<model::TrackId> carryable;

    for (const auto& track : session_.project.tracks())
        if (const auto known = instrumentKeys_.find (track.id);
            known != instrumentKeys_.end() && known->second == instrumentCarryKey (track) + carryScope
            && ! isPluginInstrumentKey (track.instrument))
            carryable.insert (track.id);

    auto carried = wasPlaying ? arrangement_->releaseInstruments (carryable) : ArrangementPlayer::Handover {};
    std::map<model::TrackId, std::string> builtKeys;
    arrangement_.reset();

    // Deferred restart: erasing the host here, with the old player already
    // destroyed and the callback detached, cannot pull it from under audio.
    if (pendingPluginRestart_ != 0)
    {
        pluginRack_.restart (pendingPluginRestart_);
        pendingPluginRestart_ = 0;
    }

    // Insert state may hold paths relative to the project (ADR 0103); the
    // rack resolves them against this folder when it applies state.
    phlyRack_.setMediaDirectory (sessionFile().getParentDirectory());

    // A project can reference a custom CONVOLVE IR that has moved or been
    // deleted. The device falls back to the built-in room in prepare(); say
    // which file is missing instead of leaving a silent difference.
    juce::StringArray missingIr;

    for (const auto& track : session_.project.tracks())
        for (const auto& insert : track.inserts)
            if (const auto* type = phlyTypeFor (insert.key);
                type != nullptr && type->typeId == "convolve")
            {
                const auto path = insertIrPath (insert);

                if (path.isEmpty())
                    continue;

                const auto file = resolveProjectPath (sessionFile(), path);

                if (! file.existsAsFile())
                    missingIr.addIfNotAlreadyThere (file.getFileName());
            }

    phlyRack_.beginBuild();
    auto player = std::make_unique<ArrangementPlayer>();
    player->prepare (sampleRate_, maxBlock_);

    // Plugin tracks get a node over the rack's instance; instances survive
    // this rebuild. The old player is already gone, so replacing an instance
    // here cannot pull it from under a running graph.
    pluginErrors_.clear();
    SandboxParamTargets sandboxTargets;
    const auto makeInstrument = [this, &sandboxTargets] (const model::Track& track) -> std::unique_ptr<NoteInstrument>
    {
        if (isSampleInstrumentKey (track.instrument))
        {
            // Sampler device (ADR 0055): voices read live knob values.
            const auto* bankEntry = instruments().find (track.instrument);
            return std::make_unique<SampleInstrumentNode> (
                bankEntry != nullptr ? bankEntry->sample : nullptr, samplerControlsFor (track));
        }

        // Drum rack (ADR 0105): one decoded file per pad, read-only in the node.
        if (isDrumRackInstrumentKey (track.instrument))
        {
            const auto kit = decodeDrumKit (track.pluginState);
            DrumRackNode::Samples samples;

            for (int pad = 0; pad < drumPadCount; ++pad)
                if (const auto& path = kit[(std::size_t) pad].path; ! path.empty())
                    if (const auto* entry = instruments().find (sampleInstrumentKey (path)))
                        samples[(std::size_t) pad] = entry->sample;

            return std::make_unique<DrumRackNode> (std::move (samples), drumControlsFor (track));
        }

        // Multisample (ADR 0107): one decoded file per zone.
        if (isMultiSampleInstrumentKey (track.instrument))
        {
            const auto zones = decodeZones (track.pluginState);
            MultiSampleNode::Samples samples;

            for (int zone = 0; zone < multiZoneCount; ++zone)
                if (const auto& path = zones[(std::size_t) zone].path; ! path.empty())
                    if (const auto* entry = instruments().find (sampleInstrumentKey (path)))
                        samples[(std::size_t) zone] = entry->sample;

            return std::make_unique<MultiSampleNode> (std::move (samples), zoneControlsFor (track));
        }

        // PhlySynth (ADR 0070): its engine reads the live patch.
        if (isSynthInstrumentKey (track.instrument))
            return std::make_unique<SynthInstrumentNode> (synthControlsFor (track));

        if (! isPluginInstrumentKey (track.instrument))
            return nullptr;

        juce::String error;
        auto* host = pluginRack_.hostFor (track.id, track.instrument,
                                          track.pluginState, error);

        if (host == nullptr)
        {
            pluginErrors_ = TRANS ("{track}: {error}")
                                .replace ("{track}", juce::String (track.name))
                                .replace ("{error}", error);
            return nullptr;   // silent sampler (the bank gave it silence)
        }

        auto node = std::make_unique<sandbox::SandboxInstrumentNode> (*host);

        // ADR 0073: instrument automation lanes address this node for exactly
        // as long as the player that owns it lives.
        sandboxTargets.instruments[track.id] = node.get();
        return node;
    };

    // A track's effect chain (ADR 0041): one sandbox node per active insert,
    // serial after the instrument/audio sources and before the fader. A
    // missing or failed plugin leaves that insert out, so the track stays dry
    // instead of going silent. Bypassed inserts never reach this factory.
    const auto insertFactory = [this, &sandboxTargets] (const model::Track& track,
                                                        const model::Insert& insert)
        -> std::unique_ptr<engine::AudioNode>
    {
        // Built-in PhlyAudio device (ADR 0043): in process, module owned by
        // phlyRack_ so knobs reach it without a rebuild.
        if (insert.key == sidechainKey)
            return std::make_unique<SidechainCompNode> (sidechainControlsFor (insert));

        if (isPhlyKey (insert.key))
        {
            if (auto* module = phlyRack_.moduleFor (insert))
                return std::make_unique<PhlyModuleNode> (*module, phlyRack_.liveMark (insert.id), phlyRack_.build());

            if (pluginErrors_.isNotEmpty())
                pluginErrors_ += "; ";

            pluginErrors_ += TRANS ("{track} insert: unknown device")
                                 .replace ("{track}", juce::String (track.name));
            return nullptr;
        }

        if (! isPluginInstrumentKey (insert.key))
        {
            if (pluginErrors_.isNotEmpty())
                pluginErrors_ += "; ";

            pluginErrors_ += TRANS ("{track} insert: unsupported effect key")
                                 .replace ("{track}", juce::String (track.name));
            return nullptr;
        }

        juce::String error;
        auto* host = pluginRack_.hostFor (PluginRack::insertSlot (insert.id),
                                          insert.key, insert.state, error);

        if (host == nullptr)
        {
            if (pluginErrors_.isNotEmpty())
                pluginErrors_ += "; ";

            pluginErrors_ += TRANS ("{track} insert {device}: {error}")
                                 .replace ("{track}", juce::String (track.name))
                                 .replace ("{device}", pluginRack_.displayName (insert.key))
                                 .replace ("{error}", error);
            return nullptr;
        }

        auto node = std::make_unique<sandbox::SandboxEffectNode> (*host);
        sandboxTargets.inserts.insert_or_assign (insert.id, node.get());
        return node;
    };

    // Fixed channel strip (ADR 0082): EQ3 then COMP, built-in Phly devices
    // owned by phlyRack_ so knob gestures are live and undo only syncs state.
    const auto stripFactory = [this] (const model::Track& track, model::StripSlot slot)
        -> std::unique_ptr<engine::AudioNode>
    {
        return makeStripNode (track, slot);
    };

    // The MIDI effects and the arpeggiator wrap whatever the track plays
    // (ADR 0106). Without any the instrument goes in untouched, so such a
    // track renders as before.
    const auto factory = [this, &makeInstrument, &carried, &builtKeys, &carryScope, tempo] (const model::Track& track)
        -> std::unique_ptr<NoteInstrument>
    {
        builtKeys[track.id] = instrumentCarryKey (track) + carryScope;

        // Made even when a carried node takes the place: this is what writes the
        // model's values into the live controls that node reads, after an undo say.
        auto fresh = withMidiFx (makeInstrument (track), track, tempo);

        if (const auto it = carried.instruments.find (track.id); it != carried.instruments.end())
            return std::move (it->second);

        return fresh;
    };

    const bool built = player->build (session_.project, session_.bank, factory,
                                      &audioPool_.bank(), insertFactory,
                                      &audioPool_.warpBank(), stripFactory);

    instrumentKeys_ = std::move (builtKeys);

    if (built)
        attachParamLanes (*player, sandboxTargets, session_.project);

    if (! missingAudio.isEmpty() || ! missingSampleFiles_.isEmpty())
    {
        // The pool and the sampler bank are both "audio" to the user; one
        // line names every file that could not be opened.
        juce::StringArray missing = missingAudio;
        missing.addArray (missingSampleFiles_);
        statusText_ = TRANS ("audio: missing {files}")
                          .replace ("{files}", missing.joinIntoString (", ").substring (0, 120));
        updateStatus();
    }
    pluginRack_.retain (session_.project);
    phlyRack_.retain (session_.project);

    if (! built)
    {
        playing_ = false;
        arrangementLength_ = 0;
        statusText_ = TRANS ("the project could not start: a clip has a bad position or its content is missing");
        updateStatus();
        arrangementView_.setProject (&session_.project, sampleRate_, 0);
        applyArrangementLoop();
        attachAudioCallbackIfReady();
        refreshViewChrome();
        return;
    }

    arrangement_ = std::move (player);

    // Play runs until Stop, like Live: past the last clip and on an empty
    // project too, so the first thing you do with a new project is not a
    // greyed-out button, and a take is not cut off at the end of the song.
    arrangement_->setStopAtEnd (false);
    arrangement_->setLiveInput (&liveMidi_);
    applyMonitorRouting();
    arrangementLength_ = arrangement_->lengthSamples();

    if (! missingIr.isEmpty())
    {
        const auto notice = TRANS ("IR: missing {files}")
                                .replace ("{files}", missingIr.joinIntoString (", ").substring (0, 100));
        statusText_ = pluginErrors_.isNotEmpty()
                          ? TRANS ("plugin: {errors} · {notice}"_u)
                                .replace ("{errors}", pluginErrors_)
                                .replace ("{notice}", notice)
                          : notice;
        updateStatus();
    }
    else if (pluginErrors_.isNotEmpty())
    {
        statusText_ = TRANS ("plugin: {errors}").replace ("{errors}", pluginErrors_);
        updateStatus();
    }
    // Playing on, nothing is silenced: new instruments have nothing to cut and
    // carried ones keep what they were sounding.
    if (wasPlaying)
        arrangement_->resumePlaying (keepPosition, carried);
    else
        arrangement_->setPositionImmediately (keepPosition);

    arrangementReady_.store (true, std::memory_order_relaxed);

    arrangementView_.setProject (&session_.project, sampleRate_, arrangementLength_);
    arrangementView_.setPlayhead (arrangement_->positionSamples());
    applyArrangementLoop();

    playing_ = wasPlaying;
    arrangement_->setPlaying (playing_);

    attachAudioCallbackIfReady();
    refreshViewChrome();
}

void MainComponent::showView (View view)
{
    // The arrangement and the mixer are two looks at one engine, so switching
    // between them leaves the transport running.
    if (view != View::arrangement)
    {
        // Leaving the timeline ends a MIDI CC pass, so every controller move
        // already queued is part of the take (ADR 0083).
        drainCCQueue();
        commitCCTake();
    }

    view_ = view;

    refreshViewChrome();
    refreshTransport();
    refreshPositionLabel();
    resized();
    repaint();
}

void MainComponent::setMasterSelected (bool selected)
{
    if (masterSelected_ == selected)
        return;

    masterSelected_ = selected;
    arrangementView_.setMasterSelected (selected);

    // The track headers let go of their highlight while the master has it.
    if (selected)
        arrangementView_.setSelectedTrack (-1);
    else
        arrangementView_.setSelectedTrack (lastTrack_);
}

void MainComponent::selectMaster()
{
    // The master channel's devices (ADR 0123) are what Device view shows now.
    arrangementView_.selectClip (0);
    setMasterSelected (true);
    mixerPanel_.setSelectedTrack (model::masterTrackId);
    detailPanel_.setTab (DetailPanel::Tab::device);

    if (view_ == View::arrangement && ! detailVisible_)
        toggleDetail();

    refreshDetailPanel();
    resized();
    grabKeyboardFocus();
}

const model::Track* MainComponent::detailTrack() const
{
    if (masterSelected_ && arrangementView_.selectedClip() == 0)
        return &session_.project.masterTrack();

    if (const auto clipId = arrangementView_.selectedClip(); clipId != 0)
        if (const auto trackId = session_.project.trackOf (clipId))
            if (const auto* track = session_.project.findTrack (*trackId))
                return track;

    const auto& tracks = session_.project.tracks();

    if (tracks.empty())
        return nullptr;

    return &tracks[(std::size_t) juce::jlimit (0, (int) tracks.size() - 1, lastTrack_)];
}

void MainComponent::refreshDetailPanel()
{
    detailPanel_.setVisible (view_ == View::arrangement && detailVisible_);

    if (view_ != View::arrangement)
        return;

    DetailPanel::State state;
    state.tab = detailPanel_.currentTab();

    const auto& tracks = session_.project.tracks();

    if (const auto* track = detailTrack())
    {
        state.trackName = juce::String (track->name);
        state.frozen = track->freeze.has_value();
        state.instrumentPlugin = isPluginInstrumentKey (track->instrument);
        state.instrumentName = track->id == model::masterTrackId
            ? juce::String (TRANS ("master - every track ends here; its devices work on the whole mix"))
            : track->audioTrack
            ? juce::String (TRANS ("audio track - it plays the audio clips on its lane"))
            : track->kind == model::TrackKind::group
            ? juce::String (TRANS ("group - it mixes the tracks inside it"))
            : track->kind == model::TrackKind::returnTrack
            ? juce::String (TRANS ("return - it mixes what the sends bring it"))
            : track->instrument.empty()
            ? juce::String (TRANS ("none - drag one from the browser"))
            : (state.instrumentPlugin ? pluginRack_.displayName (track->instrument)
               : isSampleInstrumentKey (track->instrument)
                   ? TRANS ("Sampler  ·  {name}  (root C3)"_u)
                         .replace ("{name}", instrumentLabelText (track->instrument))
                   : instrumentLabelText (track->instrument));

        for (const auto& insert : track->inserts)
        {
            DetailPanel::InsertRow row;
            row.name = pluginRack_.displayName (insert.key);
            row.id = insert.id;
            row.bypass = insert.bypass;
            row.plugin = isPluginInstrumentKey (insert.key);
            row.key = insert.key;
            row.phlyType = phlyTypeFor (insert.key);

            if (row.phlyType != nullptr && row.phlyType->typeId == "convolve")
            {
                const auto irPath = insertIrPath (insert);

                if (irPath.isNotEmpty())
                {
                    const auto irFile = resolveProjectPath (sessionFile(), irPath);
                    row.name += "  ·  "_u + irFile.getFileName()
                              + (irFile.existsAsFile() ? juce::String()
                                                       : juce::String ("  (missing)"));
                    row.tooltip = irFile.existsAsFile()
                                      ? irFile.getFullPathName()
                                      : "Missing impulse response: " + irFile.getFullPathName();
                }
            }

            if (row.phlyType != nullptr)
                row.values = phlyValues (*row.phlyType, insert.state);

            if (insert.key == sidechainKey)
            {
                const auto sc = decodeSidechain (insert.state);
                row.phlyType = &sidechainDeviceType();

                for (int i = 0; i < (int) SidechainParam::count; ++i)
                    row.values.push_back (sidechainValue (sc, (SidechainParam) i));
            }

            state.inserts.push_back (std::move (row));
        }
    }

    // The sampler is the instrument card in front of the chain (ADR 0055).
    if (const auto* track = detailTrack(); track != nullptr && isSampleInstrumentKey (track->instrument))
    {
        const auto settings = decodeSampler (track->pluginState);
        state.samplerType = &samplerDeviceType();
        state.samplerName = instrumentLabelText (track->instrument);

        for (int i = 0; i < (int) SamplerParam::count; ++i)
            state.samplerValues.push_back (samplerValue (settings, (SamplerParam) i));

        state.samplerPeaks = samplePeaks (track->instrument);
    }

    // PhlySynth's card sits in the same instrument slot (ADR 0070).
    if (const auto* track = detailTrack(); track != nullptr && isSynthInstrumentKey (track->instrument))
    {
        const auto patch = decodeSynth (track->pluginState);
        state.samplerType = &synthCardType();

        // The card title names the preset while it is untouched (Live's
        // device title does the same).
        if (const int preset = currentSynthPreset (*track); preset >= 0)
            state.samplerName = synthPresets()[(std::size_t) preset].name
                              + (synthPresetState (preset) == track->pluginState ? juce::String() : juce::String (" *"));

        for (int i = 0; i < (int) synthCardType().params.size(); ++i)
            state.samplerValues.push_back (patch[(std::size_t) synthCardParam (i)]);
    }

    // The live MIDI effect chain (v26) shows ahead of the instrument, in signal
    // order: entry 0 wraps everything after it, and the arpeggiator sits where
    // its marker puts it (last without one).
    if (const auto* track = detailTrack(); track != nullptr)
    {
        const auto devices = decodeMidiFx (track->midiFx);
        midiFxControlsFor (*track);   // undo/load changes the text without a rebuild

        const bool hasArp = ! track->arp.empty();
        const auto arpSlot = hasArp
            ? juce::jlimit (0, (int) devices.size(), midiFxArpSlot (track->midiFx))
            : -1;

        for (int pos = 0; pos < (int) devices.size() + (hasArp ? 1 : 0); ++pos)
        {
            if (hasArp && pos == arpSlot)
            {
                DetailPanel::MidiFxRow row;
                row.arp = true;
                row.key = "arp";
                state.midiFx.push_back (std::move (row));
                continue;
            }

            const int index = (pos < arpSlot || ! hasArp) ? pos : pos - 1;
            const auto& device = devices[(std::size_t) index];

            DetailPanel::MidiFxRow row;
            row.type = &midiFxDeviceType (device.kind);
            row.bypass = ! device.enabled;
            row.key = std::string (midiFxKindId (device.kind)) + (device.enabled ? ":0" : ":1");

            for (int param = 0; param < midiFxParamCount; ++param)
                row.values.push_back (device.values[(std::size_t) param]);

            state.midiFx.push_back (std::move (row));
        }
    }

    // The MIDI effect shows ahead of the instrument, in signal order.
    if (const auto* track = detailTrack(); track != nullptr && ! track->arp.empty())
    {
        const auto settings = decodeArp (track->arp);
        state.midiEffectType = &arpDeviceType();
        state.midiEffectBypass = ! settings.enabled;
        arpControlsFor (*track);

        for (int i = 0; i < (int) arpDeviceType().params.size(); ++i)
            state.midiEffectValues.push_back (arpCardValue (settings, i));
    }

    // Drum rack (ADR 0105): the card edits the selected pad, the grid picks it.
    if (const auto* track = detailTrack(); track != nullptr && isDrumRackInstrumentKey (track->instrument))
    {
        const auto kit = decodeDrumKit (track->pluginState);
        drumSelectedPad_ = juce::jlimit (0, drumPadCount - 1, drumSelectedPad_);
        const auto& pad = kit[(std::size_t) drumSelectedPad_];

        state.samplerType = &drumPadDeviceType();
        state.samplerName = "Pad " + juce::String (drumSelectedPad_ + 1);
        drumControlsFor (*track);   // undo/redo changes the text without a rebuild

        for (int i = 0; i < (int) DrumPadParam::count; ++i)
            state.samplerValues.push_back (drumPadValue (pad, (DrumPadParam) i));

        for (const auto& each : kit)
            state.drumPads.push_back (
                juce::String::fromUTF8 (each.path.c_str()).replaceCharacter ('\\', '/')
                    .fromLastOccurrenceOf ("/", false, false)
                    .upToLastOccurrenceOf (".", false, false));

        state.drumSelected = drumSelectedPad_;
    }

    // Multisample (ADR 0107): the same grid, one cell per zone.
    if (const auto* track = detailTrack(); track != nullptr && isMultiSampleInstrumentKey (track->instrument))
    {
        const auto zones = decodeZones (track->pluginState);
        drumSelectedPad_ = juce::jlimit (0, multiZoneCount - 1, drumSelectedPad_);
        const auto& zone = zones[(std::size_t) drumSelectedPad_];

        state.samplerType = &zoneDeviceType();
        state.samplerName = "Zone " + juce::String (drumSelectedPad_ + 1);
        zoneControlsFor (*track);

        for (int i = 0; i < (int) ZoneParam::count; ++i)
            state.samplerValues.push_back (zoneValue (zone, (ZoneParam) i));

        for (const auto& each : zones)
            state.drumPads.push_back (
                juce::String::fromUTF8 (each.path.c_str()).replaceCharacter ('\\', '/')
                    .fromLastOccurrenceOf ("/", false, false)
                    .upToLastOccurrenceOf (".", false, false));

        state.drumSelected = drumSelectedPad_;
    }

    // ADD EFFECT: PhreeDaw's own devices first, then scanned VST3 effects.
    for (const auto& type : phlyDeviceTypes())
        state.effectNames.push_back (type.displayName);

    state.effectNames.push_back ("Sidechain");
    state.deviceCount = (int) phlyDeviceTypes().size() + 1;

    for (const auto& effect : pluginRack_.effects())
        state.effectNames.push_back (effect.name);

    // Clip View follows the selection: a pattern clip opens in the embedded
    // piano roll, anything else closes it (the preview shows audio instead).
    {
        const auto selected = arrangementView_.selectedClip();
        const auto* clip = session_.project.findClip (selected);
        const bool pattern = clip != nullptr && clipPattern (session_.project, *clip) != nullptr;

        if (pattern && pianoRollClip_ != selected)
        {
            pianoRollClip_ = selected;
            refreshPianoRoll();
        }
        else if (! pattern && pianoRollClip_ != 0)
        {
            pianoRollClip_ = 0;
            pianoRoll_.clearPattern();
        }

        state.editorShown = pianoRollClip_ != 0;
    }

    if (const auto clipId = arrangementView_.selectedClip(); clipId != 0)
    {
        if (const auto* clip = session_.project.findClip (clipId))
        {
            state.clipValid = true;
            state.clipKind = clip->content.kind == model::ContentKind::Audio ? TRANS ("Audio clip")
                           : clip->content.kind == model::ContentKind::Midi  ? TRANS ("MIDI clip")
                                                                            : TRANS ("Pattern clip");

            juce::String name = TRANS ("Clip");

            if (clip->content.kind == model::ContentKind::Audio)
                name = arrangementView_.audioName
                           ? arrangementView_.audioName (clip->content.id) : TRANS ("Audio");

            state.clipName = name;

            if (const auto trackId = session_.project.trackOf (clipId))
            {
                int index = 0;

                for (const auto& candidate : tracks)
                {
                    if (candidate.id == *trackId)
                        break;

                    ++index;
                }

                if (const auto* clipTrack = session_.project.findTrack (*trackId))
                    state.clipTrack = TRANS ("Track {number}  ·  {name}"_u)
                                          .replace ("{number}",
                                                    juce::String (index + 1).paddedLeft ('0', 2))
                                          .replace ("{name}", juce::String (clipTrack->name));
            }

            // Positions are reported in bars (the unit the ruler shows); the
            // free "extra" line carries notes for patterns and gain for audio.
            const auto bar = samplesPerBar();
            const auto barOf = [bar] (std::int64_t sample)
            {
                return bar > 0.0 ? (int) std::floor ((double) sample / bar) + 1 : 1;
            };

            const auto startBar = barOf (clip->placement.start);
            const auto endBar = barOf (clip->placement.start + clip->placement.length);

            const auto lengthBars = std::max (1, (int) std::lround (clip->placement.length
                                                                  / std::max (1.0, bar)));

            state.clipRange = (lengthBars == 1
                                   ? (endBar > startBar + 1
                                          ? TRANS ("BAR {bar}  ·  1 BAR  (to bar {end})"_u)
                                          : TRANS ("BAR {bar}  ·  1 BAR"_u))
                                   : (endBar > startBar + 1
                                          ? TRANS ("BAR {bar}  ·  {length} BARS  (to bar {end})"_u)
                                          : TRANS ("BAR {bar}  ·  {length} BARS"_u)))
                                  .replace ("{bar}", juce::String (startBar))
                                  .replace ("{length}", juce::String (lengthBars))
                                  .replace ("{end}", juce::String (endBar));

            const bool isPatternClip = clip->content.kind != model::ContentKind::Audio;
            const bool loops = isPatternClip ? ! clip->loop.once : clip->loop.enabled;
            state.clipLoopEnabled = loops;
            state.clipLoop = ! loops ? juce::String (TRANS ("LOOP  OFF"))
                           : isPatternClip ? juce::String (TRANS ("LOOP  ON"))
                                           : TRANS ("LOOP  ON  ·  CONTENT LOOP ACTIVE"_u);

            const auto beats = clip->placement.length
                             * session_.project.tempo() / (sampleRate_ * 60.0);

            if (clip->content.kind == model::ContentKind::Audio)
                state.clipExtra = TRANS ("GAIN {gain} dB   ·   FADES {in}s / {out}s"_u)
                                      .replace ("{gain}", juce::String (clip->mix.gainDb, 1))
                                      .replace ("{in}", juce::String (clip->mix.fadeIn / sampleRate_, 2))
                                      .replace ("{out}", juce::String (clip->mix.fadeOut / sampleRate_, 2));
            else if (const auto* pattern = clipPattern (session_.project, *clip))
                state.clipExtra = TRANS ("{notes} NOTES   ·   {beats} BEATS"_u)
                                      .replace ("{notes}", juce::String ((int) pattern->notes.size()))
                                      .replace ("{beats}", juce::String (beats, 2));
            else
                state.clipExtra = TRANS ("{beats} BEATS").replace ("{beats}", juce::String (beats, 2));

            state.clipMidi = clip->content.kind != model::ContentKind::Audio;

            // ---------------------------------------------------- takes (ADR 0077)
            // Row 0 is the take the clip is playing; Clip::takes follows in
            // order, so row N switches to Clip::takes[N - 1]. Chips name the
            // content, not the slot: a switch swaps performances, so a fixed
            // "T2" would label a different take after every click.
            {
                const auto takeContentLabel = [this] (const model::ContentRef& content)
                {
                    if (content.kind == model::ContentKind::Audio)
                    {
                        const auto name = arrangementView_.audioName
                                              ? arrangementView_.audioName (content.id)
                                              : juce::String (TRANS ("Audio"));

                        return name.substring (0, 8);
                    }

                    return (content.kind == model::ContentKind::Midi ? "M"_u : "P"_u)
                         + juce::String (content.id);
                };

                const auto takeHint = [&takeContentLabel, barOf, bar] (const model::ContentRef& content,
                                                                       const model::Placement& placement)
                {
                    const auto bars = std::max (1, (int) std::lround (
                        placement.length / std::max (1.0, bar)));

                    return TRANS ("{take}  ·  bar {bar}, {bars}"_u)
                        .replace ("{take}", takeContentLabel (content))
                        .replace ("{bar}", juce::String (barOf (placement.start)))
                        .replace ("{bars}", bars == 1
                                                ? TRANS ("1 bar")
                                                : TRANS ("{count} bars")
                                                      .replace ("{count}", juce::String (bars)));
                };

                state.takeNames.push_back (takeContentLabel (clip->content));
                state.takeHints.push_back (TRANS ("PLAYING  ·  {take}"_u)
                                              .replace ("{take}",
                                                        takeHint (clip->content, clip->placement)));

                for (std::size_t i = 0; i < clip->takes.size(); ++i)
                {
                    state.takeNames.push_back (takeContentLabel (clip->takes[i].content));
                    state.takeHints.push_back (TRANS ("TAKE {number} (click to play)  ·  {take}"_u)
                                                  .replace ("{number}", juce::String ((int) i + 1))
                                                  .replace ("{take}",
                                                            takeHint (clip->takes[i].content,
                                                                      clip->takes[i].placement)));
                }

                const auto count = (int) clip->takes.size() + 1;
                state.takeSummary = TRANS ("Takes  {count}   ·   playing  {take}"_u)
                                        .replace ("{count}", juce::String (count))
                                        .replace ("{take}", takeContentLabel (clip->content));
            }

            // ------------------------------------------------ clip preview
            // The panel is a view, so the mapping from samples/beats to the
            // 0..1 preview box happens here, where the project is read.
            int clipTrackIndex = 0;

            if (const auto trackId = session_.project.trackOf (clipId))
                for (const auto& candidate : tracks)
                {
                    if (candidate.id == *trackId)
                        break;

                    ++clipTrackIndex;
                }

            state.previewColour = theme::trackColour (clipTrackIndex);

            const double beatsPerSample = session_.project.tempo() / (60.0 * sampleRate_);
            const double lengthBeats = (double) clip->placement.length * beatsPerSample;

            if (clip->content.kind == model::ContentKind::Audio)
            {
                if (const auto* peaks = audioPool_.peaks (clip->content.id);
                    peaks != nullptr && ! peaks->empty()
                    && clip->placement.length > 0 && AudioPool::samplesPerPeak > 0)
                {
                    constexpr int columns = 240;
                    const double from = (double) clip->placement.offset;
                    const double perColumn = (double) clip->placement.length / (double) columns;

                    state.previewPeaks.reserve ((std::size_t) columns);

                    for (int column = 0; column < columns; ++column)
                    {
                        const auto first = (std::int64_t) std::floor (
                            (from + (double) column * perColumn) / AudioPool::samplesPerPeak);
                        const auto last = (std::int64_t) std::floor (
                            (from + (double) (column + 1) * perColumn) / AudioPool::samplesPerPeak);
                        float peak = 0.0f;

                        for (auto i = std::max<std::int64_t> (0, first);
                             i <= last && i < (std::int64_t) peaks->size(); ++i)
                            peak = std::max (peak, (*peaks)[(std::size_t) i]);

                        state.previewPeaks.push_back (peak);
                    }

                    state.previewAudio = true;
                    state.previewAvailable = true;
                }
            }
            else if (const auto* pattern = clipPattern (session_.project, *clip);
                     pattern != nullptr && ! pattern->notes.empty()
                     && pattern->lengthBeats > 0.0 && lengthBeats > 0.0)
            {
                int lowPitch = 127, highPitch = 0;

                for (const auto& note : pattern->notes)
                {
                    lowPitch = std::min (lowPitch, note.pitch);
                    highPitch = std::max (highPitch, note.pitch);
                }

                const int pad = std::max (1, (highPitch - lowPitch) / 6);
                lowPitch = std::max (0, lowPitch - pad);
                highPitch = std::min (127, highPitch + pad);
                const double pitchSpan = std::max (1, highPitch - lowPitch);
                const double patternBeats = pattern->lengthBeats;
                const double fromBeat = (double) clip->placement.offset * beatsPerSample;
                const double toBeat = fromBeat + lengthBeats;
                constexpr std::size_t maxPreviewNotes = 600;

                for (const auto& note : pattern->notes)
                {
                    // First occurrence of this note at or after the window;
                    // a clip longer than its pattern repeats it, and the
                    // preview has to show that repetition.
                    double beat = note.beat;

                    if (beat < fromBeat)
                        beat += std::ceil ((fromBeat - beat) / patternBeats) * patternBeats;

                    for (; beat < toBeat && state.previewNotes.size() < maxPreviewNotes;
                         beat += patternBeats)
                    {
                        const double x = (beat - fromBeat) / lengthBeats;
                        const double width = std::min (note.length, patternBeats) / lengthBeats;
                        const double y = 1.0 - ((double) note.pitch - (double) lowPitch) / pitchSpan;

                        state.previewNotes.push_back ({
                            (float) juce::jlimit (0.0, 1.0, x),
                            (float) juce::jlimit (0.0, 1.0, y),
                            (float) juce::jlimit (0.002, 1.0 - juce::jlimit (0.0, 1.0, x), width),
                            (float) (0.75 / pitchSpan) });
                    }

                    if (state.previewNotes.size() >= maxPreviewNotes)
                        break;
                }

                state.previewAvailable = ! state.previewNotes.empty();
            }

            if (clip->loop.enabled && clip->loop.end > clip->loop.start
                && clip->placement.length > 0)
            {
                const auto span = (double) clip->placement.length;
                const auto loopStart = (double) (clip->loop.start - clip->placement.offset) / span;
                const auto loopEnd = (double) (clip->loop.end - clip->placement.offset) / span;

                if (loopEnd > 0.0 && loopStart < 1.0)
                {
                    state.previewLoopStart = (float) juce::jlimit (0.0, 1.0, loopStart);
                    state.previewLoopEnd = (float) juce::jlimit (0.0, 1.0, loopEnd);
                }
            }
        }
    }

    // The sample editor shows an audio clip's rendered content (the warped
    // buffer when warp is on): every edit there is in those samples.
    {
        const auto selectedId = arrangementView_.selectedClip();
        const auto* selectedClip = session_.project.findClip (selectedId);

        if (selectedClip != nullptr && selectedClip->content.kind == model::ContentKind::Audio)
        {
            SampleEditor::State sample;
            sample.clipId = selectedId;
            sample.valid = true;
            sample.sampleRate = sampleRate_;
            sample.projectTempo = session_.project.tempo();
            sample.warp = selectedClip->warp;
            sample.colour = state.previewColour;
            sample.offset = selectedClip->placement.offset;
            sample.length = selectedClip->placement.length;
            sample.loopStart = selectedClip->loop.start;
            sample.loopEnd = selectedClip->loop.end;
            sample.loopEnabled = selectedClip->loop.enabled;

            if (const auto key = warpKeyFor (*selectedClip, session_.project.tempo()))
                if (const auto it = audioPool_.warpBank().find (*key);
                    it != audioPool_.warpBank().end())
                {
                    sample.contentLength = it->second.buffer->numSamples();
                    sample.peaks = it->second.leftPeaks;
                    sample.rightPeaks = it->second.rightPeaks;
                }

            if (sample.contentLength <= 0)
            {
                if (const auto it = audioPool_.bank().find (selectedClip->content.id);
                    it != audioPool_.bank().end())
                    sample.contentLength = it->second->numSamples();

                if (const auto* peaks = audioPool_.stereoPeaks (selectedClip->content.id))
                {
                    sample.peaks = peaks->left;
                    sample.rightPeaks = peaks->right;
                }
                else if (const auto* merged = audioPool_.peaks (selectedClip->content.id))
                {
                    sample.peaks = *merged;
                }
            }

            sampleEditor_.setState (std::move (sample));
            sampleEditorClip_ = selectedId;
            state.audioEditorShown = true;
        }
        else if (sampleEditorClip_ != 0)
        {
            sampleEditorClip_ = 0;
            sampleEditor_.setState ({});
        }
    }

    detailPanel_.setState (std::move (state));
    syncEq8Editor();
    syncStripEditor();
}

void MainComponent::detailOpenInstrument()
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    if (! isPluginInstrumentKey (track->instrument))
    {
        statusText_ = TRANS ("instrument: {track} uses a built-in sound (drag another one from the browser to change it)")
                          .replace ("{track}", juce::String (track->name));
        updateStatus();
        return;
    }

    if (! pluginRack_.showEditor (track->id))
    {
        statusText_ = TRANS ("plugin: no editor (or the plugin did not load)");
        updateStatus();
    }
}

void MainComponent::detailAddEffect (int effectIndex)
{
    const auto* track = detailTrack();
    const auto effects = pluginRack_.effects();
    const auto& devices = phlyDeviceTypes();

    if (track == nullptr || effectIndex < 0
        || effectIndex >= (int) (devices.size() + 1 + effects.size()))
        return;

    if (effectIndex < (int) devices.size())
    {
        addPhlyInsert (track->id, devices[(std::size_t) effectIndex].typeId);
        return;
    }

    if (effectIndex == (int) devices.size())
    {
        addInsert (track->id, sidechainKey);
        return;
    }

    effectIndex -= (int) devices.size() + 1;

    auto next = track->inserts;

    const auto& type = effects[(std::size_t) effectIndex];
    next.push_back ({ nextInsertId (session_.project), PluginRack::keyFor (type), false, {} });
    applyTrackEdit (std::make_unique<model::SetTrackInserts> (track->id, std::move (next)),
                    TRANS ("insert: added {device}").replace ("{device}", type.name));
}

juce::String MainComponent::instrumentLabelText (const std::string& key) const
{
    if (key.empty())
        return {};

    if (isPluginInstrumentKey (key))
        return pluginRack_.displayName (key);

    if (isSampleInstrumentKey (key))
        return juce::File (juce::String::fromUTF8 (sampleInstrumentPath (key).c_str()))
                   .getFileNameWithoutExtension();

    if (isDrumRackInstrumentKey (key))
        return "Drum Rack";

    if (isMultiSampleInstrumentKey (key))
        return "Multisample";

    if (isSynthInstrumentKey (key))
        return "PhlySynth";

    auto label = juce::String (key);
    return label.substring (0, 1).toUpperCase() + label.substring (1);
}

std::string MainComponent::instrumentLabel (const std::string& key) const
{
    return instrumentLabelText (key).toStdString();
}

std::unique_ptr<model::Command> MainComponent::instrumentChange (int track, const std::string& key)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return nullptr;

    // The old instrument's label tells whether the name is still automatic.
    return makeSetTrackInstrument (session_.project, track, key, instrumentLabel (key),
                                   instrumentLabel (tracks[(std::size_t) track].instrument));
}

void MainComponent::addSampleTrack (const juce::File& sample)
{
    if (! sample.existsAsFile())
    {
        statusText_ = TRANS ("sampler: {file} is missing").replace ("{file}", sample.getFileName());
        updateStatus();
        return;
    }

    auto command = makeAddTrack (session_.project, sampleInstrumentKey (projectAudioPath (sample)),
                                 sample.getFileNameWithoutExtension().toStdString(), false);

    if (command == nullptr)
    {
        statusText_ = TRANS ("track: the project has the maximum number of tracks");
        updateStatus();
        return;
    }

    detailPanel_.setTab (DetailPanel::Tab::device);
    applyTrackEdit (std::move (command),
                    TRANS ("sampler: {file} on a new track - write notes in the piano roll or play KEYS")
                        .replace ("{file}", sample.getFileName()));

    const auto& tracks = session_.project.tracks();

    for (int i = (int) tracks.size() - 1; i >= 0; --i)
        if (tracks[(std::size_t) i].kind == model::TrackKind::normal)
        {
            selectTrack (i);
            break;
        }

    if (! detailVisible_)
        toggleDetail();
}

void MainComponent::addQuickTrack (bool midi)
{
    // No instrument either way: an audio track takes audio clips, a MIDI
    // track gets one from the browser or the track menu (ADR 0067).
    auto command = makeAddTrack (session_.project, {}, midi ? "MIDI" : "Audio", ! midi);

    if (command == nullptr)
    {
        statusText_ = TRANS ("track: the project has the maximum number of tracks");
        updateStatus();
        return;
    }

    applyTrackEdit (std::move (command),
                    midi ? TRANS ("track: new MIDI track") : TRANS ("track: new audio track"));

    // Select the new one, like Live.
    const auto& tracks = session_.project.tracks();

    for (int i = (int) tracks.size() - 1; i >= 0; --i)
        if (tracks[(std::size_t) i].kind == model::TrackKind::normal)
        {
            selectTrack (i);
            break;
        }
}

void MainComponent::groupSelectedTracks()
{
    auto selection = arrangementView_.selectedTracks();

    if (selection.empty() && lastTrack_ >= 0)
        selection.push_back (lastTrack_);

    model::TrackId lastId = 0;

    for (const auto& track : session_.project.tracks())
        lastId = std::max (lastId, track.id);

    auto command = makeGroupTracks (session_.project, selection);

    if (command == nullptr)
    {
        statusText_ = TRANS ("group: select tracks first (CTRL+click headers), or the group limit is reached");
        updateStatus();
        return;
    }

    applyTrackEdit (std::move (command),
                    (selection.size() == 1
                         ? TRANS ("group: {count} track grouped")
                         : TRANS ("group: {count} tracks grouped"))
                        .replace ("{count}", juce::String ((int) selection.size())));

    // The new group is the selected track afterwards, like Live; its id is
    // the one past every id that existed before.
    const auto& tracks = session_.project.tracks();

    for (int i = 0; i < (int) tracks.size(); ++i)
        if (tracks[(std::size_t) i].id > lastId)
        {
            selectTrack (i);
            break;
        }
}

void MainComponent::ungroupSelectedTrack()
{
    const auto& tracks = session_.project.tracks();

    if (lastTrack_ < 0 || lastTrack_ >= (int) tracks.size()
        || tracks[(std::size_t) lastTrack_].kind != model::TrackKind::group)
    {
        statusText_ = TRANS ("group: select a group track to ungroup it");
        updateStatus();
        return;
    }

    // Its first track takes the selection once the group is gone.
    const auto groupId = tracks[(std::size_t) lastTrack_].id;
    model::TrackId firstChild = 0;

    for (const auto& track : tracks)
        if (track.output == groupId)
        {
            firstChild = track.id;
            break;
        }

    applyTrackEdit (makeUngroup (session_.project, lastTrack_), TRANS ("group: ungrouped"));

    const auto& after = session_.project.tracks();

    for (int i = 0; i < (int) after.size(); ++i)
        if (after[(std::size_t) i].id == firstChild)
        {
            selectTrack (i);
            return;
        }

    selectTrack (std::min (lastTrack_, (int) after.size() - 1));
}

void MainComponent::selectTrack (int track)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    // A track (not a clip) is what Device view shows now.
    setMasterSelected (false);
    lastTrack_ = track;
    arrangementView_.selectClip (0);
    arrangementView_.setSelectedTrack (track);
    detailPanel_.setTab (DetailPanel::Tab::device);
    refreshDetailPanel();
    resized();
    grabKeyboardFocus();
}

void MainComponent::setMasterGain (double db, bool commit)
{
    // Live while dragging (the graph's master fader is atomic), model on
    // release so the whole gesture is one undo step, like a track fader.
    if (arrangement_ != nullptr)
        arrangement_->setMasterGainDb (db);

    if (! commit || session_.project.masterGainDb() == db)
        return;

    undo_.execute (std::make_unique<model::SetMasterGain> (db), session_.project);
    saveSession();
    statusText_ = TRANS ("master: {value} dB").replace ("{value}", juce::String (db, 1));
    updateStatus();
    refreshMixer();
}

void MainComponent::moveTrackTo (model::TrackId id, int targetIndex)
{
    const auto& tracks = session_.project.tracks();

    if (targetIndex < 0 || targetIndex >= (int) tracks.size())
        return;

    if (tracks[(std::size_t) targetIndex].id == id)
        return;   // dropped where it was

    undo_.execute (std::make_unique<model::MoveTrack> (id, (std::size_t) targetIndex),
                   session_.project);

    // Rows and lanes are indexed by position, so both engines come from the
    // new order. The clips, patterns and instruments moved with their track;
    // nothing else in the model changed.
    rebuildArrangement();
    refreshMixer();
    saveSession();

    const auto moved = std::find_if (tracks.begin(), tracks.end(),
                                     [id] (const model::Track& track)
                                     { return track.id == id; });

    if (moved != tracks.end())
        selectTrack ((int) std::distance (tracks.begin(), moved));

    statusText_ = TRANS ("track: moved to {index}").replace ("{index}", juce::String (targetIndex + 1));
    updateStatus();
}

void MainComponent::renameTrack (int track, const juce::String& name)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    const auto trackId = tracks[(std::size_t) track].id;
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackName> (trackId,
                                                         name.toStdString().substr (0, model::maxTrackNameBytes)),
                   session_.project);

    if (undo_.depth() == depth)
        return;

    // A name is not engine input: repaint, no rebuild.
    arrangementView_.repaint();
    refreshDetailPanel();
    statusText_ = TRANS ("track: renamed to {name}").replace ("{name}", name);
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::addPhlyInsert (model::TrackId trackId, const juce::String& typeId)
{
    addInsert (trackId, phlyKey (typeId));
}

void MainComponent::addInsert (model::TrackId trackId, const std::string& key, std::string state)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    auto next = track->inserts;

    // Empty state = the device's default patch (or the plugin's own default).
    // A factory preset arrives with its state, so it is one insert, one undo.
    next.push_back ({ nextInsertId (session_.project), key, false, std::move (state) });

    // Show the chain it went into, like Ableton after a drop.
    for (std::size_t i = 0; i < session_.project.tracks().size(); ++i)
        if (session_.project.tracks()[i].id == trackId)
        {
            lastTrack_ = (int) i;
            arrangementView_.selectClip (0);
            arrangementView_.setSelectedTrack ((int) i);
        }

    detailPanel_.setTab (DetailPanel::Tab::device);
    applyTrackEdit (std::make_unique<model::SetTrackInserts> (trackId, std::move (next)),                     TRANS ("device: added {device}").replace ("{device}", pluginRack_.displayName (key)));
    refreshDetailPanel();
}

void MainComponent::addVocalChain (model::TrackId trackId)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    auto next = track->inserts;
    auto id = nextInsertId (session_.project);

    // The usual order: tame the sibilance, then level the dynamics, then shape
    // the tone. The state strings are a gentle starting point, not a fixed
    // preset: every value stays editable on the device cards. One command
    // keeps the whole chain as one undo step.
    struct ChainEntry
    {
        const char* key;
        const char* state;
    };

    const ChainEntry chain[] = {
        { "phly:deesser",
          "frequency=6500\nthreshold=-30\nrange=10\nattack=1\nrelease=80\noutput=0\nlisten=0\n" },
        { "phly:comp",
          "threshold=-18\nratio=3\nattack=10\nrelease=120\nmakeup=2\n" },
        { "phly:eq3",
          "low=-1.5\nmid=1.5\nhigh=1\nlowfreq=120\nmidfreq=2500\nhighfreq=10000\n" }
    };

    for (const auto& entry : chain)
        next.push_back ({ id++, entry.key, false, entry.state });

    for (std::size_t i = 0; i < session_.project.tracks().size(); ++i)
        if (session_.project.tracks()[i].id == trackId)
        {
            lastTrack_ = (int) i;
            arrangementView_.selectClip (0);
            arrangementView_.setSelectedTrack ((int) i);
        }

    detailPanel_.setTab (DetailPanel::Tab::device);
    applyTrackEdit (std::make_unique<model::SetTrackInserts> (trackId, std::move (next)),                     TRANS ("device: vocal chain (3)"));
    refreshDetailPanel();
}

void MainComponent::applyConvolutionIr (model::InsertId insertId, const juce::String& path)
{
    for (const auto& track : session_.project.tracks())
    {
        auto next = track.inserts;
        int at = -1;

        for (std::size_t i = 0; i < next.size(); ++i)
            if (next[i].id == insertId)
                at = (int) i;

        if (at < 0)
            continue;

        next[(std::size_t) at].state = stateWithIrPath (next[(std::size_t) at].state, path);

        applyTrackEdit (
            std::make_unique<model::SetTrackInserts> (track.id, std::move (next)),
            path.isNotEmpty() ? "insert: IR " + juce::File (path).getFileName()
                              : TRANS ("insert: built-in IR"));
        return;
    }
}

void MainComponent::chooseConvolutionIr (model::InsertId insertId)
{
    auto chooser = std::make_shared<juce::FileChooser> (
        TRANS ("Load impulse response"),
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
        "*.wav;*.aif;*.aiff;*.flac");

    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles,
                          [this, chooser, insertId] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();

        if (file.getFullPathName().isEmpty())
        {
            grabKeyboardFocus();
            return;
        }

        if (! file.existsAsFile())
        {
            statusText_ = TRANS ("IR: file not found");
            updateStatus();
            grabKeyboardFocus();
            return;
        }

        // A wrong extension or a corrupt container would otherwise reach
        // Convolution, fail to load and leave a silent device with a path in
        // the project. Reject it here, while the user is looking at the dialog.
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            statusText_ = TRANS ("IR: cannot read {file}").replace ("{file}", file.getFileName());
            updateStatus();
            grabKeyboardFocus();
            return;
        }

        // Collect the file beside the project and store a relative path, so
        // copying the project folder keeps the IR with it (ADR 0103).
        juce::String copyError;
        const auto stored = collectProjectMedia (sessionFile(), file, "Impulse Responses",
                                                 copyError);

        if (stored.isEmpty())
        {
            statusText_ = TRANS ("IR: {error}")
                              .replace ("{error}", copyError.isNotEmpty() ? copyError
                                                                         : juce::String ("cannot copy"));
            updateStatus();
            grabKeyboardFocus();
            return;
        }

        applyConvolutionIr (insertId, stored);
        grabKeyboardFocus();
    });
}

void MainComponent::clearConvolutionIr (model::InsertId insertId)
{
    applyConvolutionIr (insertId, {});
}

namespace
{
    // Audio thread (ADR 0057): normalised envelope value -> device parameter.
    // Both are atomic stores; the ranges are read-only after start-up.
    void applyPhlyParam (void* context, int param, float normalised) noexcept
    {
        auto* module = static_cast<phly::core::Module*> (context);
        const auto& desc = module->getType().params[(std::size_t) param];
        module->setParam (param, desc.range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, normalised)));
    }

    void applySamplerParam (void* context, int param, float normalised) noexcept
    {
        const auto& desc = samplerDeviceType().params[(std::size_t) param];
        static_cast<SamplerControls*> (context)->set (
            (SamplerParam) param, desc.range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, normalised)));
    }

    // Audio thread (ADR 0072): the node stamps the value with its own stream
    // clock at the next process() call, so an effect that has drifted from the
    // transport after a seek still gets sample-accurate events.
    void applySandboxParam (void* context, int param, float normalised) noexcept
    {
        static_cast<sandbox::SandboxEffectNode*> (context)->queueParameter (
            param, juce::jlimit (0.0f, 1.0f, normalised));
    }

    // Audio thread (ADR 0073): the instrument node stamps the value at the
    // playhead when it publishes the next block, because an instrument follows
    // the transport (an effect stamps its own stream clock instead).
    void applySandboxInstrumentParam (void* context, int param, float normalised) noexcept
    {
        static_cast<sandbox::SandboxInstrumentNode*> (context)->queueParameter (
            param, juce::jlimit (0.0f, 1.0f, normalised));
    }

    /// Decimal parameter index inside an "insert:<id>:<param>" lane. -1 when
    /// the text is not a plain non-negative integer.
    int parseParamIndex (const std::string& text)
    {
        if (text.empty())
            return -1;

        char* end = nullptr;
        const long value = std::strtol (text.c_str(), &end, 10);

        if (end == text.c_str() || *end != '\0' || value < 0 || value > 100000)
            return -1;

        return (int) value;
    }

    /// "insert:<id>:<param>" -> (id, param); false for anything else.
    bool parseInsertLane (const std::string& parameter, model::InsertId& id, std::string& param)
    {
        if (parameter.rfind ("insert:", 0) != 0)
            return false;

        const auto colon = parameter.find (':', 7);

        if (colon == std::string::npos)
            return false;

        id = (model::InsertId) std::strtoull (parameter.c_str() + 7, nullptr, 10);
        param = parameter.substr (colon + 1);
        return id != 0 && ! param.empty();
    }

    /// "plugin:<index>" -> true with the decimal parameter index (ADR 0073);
    /// the track's own hosted VST3 instrument.
    bool parseInstrumentLane (const std::string& parameter, int& index)
    {
        if (parameter.rfind ("plugin:", 0) != 0)
            return false;

        index = parseParamIndex (parameter.substr (7));
        return index >= 0;
    }
}

void MainComponent::attachParamLanes (ArrangementPlayer& player,
                                      const SandboxParamTargets& sandboxTargets,
                                      const model::Project& project)
{
    // Every track's lanes, then the master's (ADR 0124): its device lanes use
    // the same "insert:" names and the same rack modules. A frozen track's
    // device lanes are in its file (ADR 0125); its volume/pan lanes are the
    // automation node's, not these.
    std::vector<const model::Track*> owners;

    for (const auto& track : project.tracks())
        if (! track.freeze.has_value())
            owners.push_back (&track);

    owners.push_back (&project.masterTrack());

    for (const auto* owner : owners)
        for (const auto& lane : owner->automationLanes)
        {
            const auto& track = *owner;

            if (lane.points.empty())
                continue;

            model::InsertId insertId = 0;
            std::string param;

            if (parseInsertLane (lane.parameter, insertId, param))
            {
                // Bypassed inserts have no module in the graph: nothing to drive.
                const model::Insert* active = nullptr;

                for (const auto& insert : track.inserts)
                    if (insert.id == insertId && ! insert.bypass)
                        active = &insert;

                if (active == nullptr)
                    continue;

                // A hosted VST3 effect (ADR 0072): the node stamps the value
                // with its own stream clock, so the transport sample is not
                // used here.
                if (isPluginInstrumentKey (active->key))
                {
                    const auto target = sandboxTargets.inserts.find (insertId);
                    const int index = parseParamIndex (param);

                    if (target != sandboxTargets.inserts.end() && index >= 0)
                        player.addParamLane (lane.points, applySandboxParam,
                                             target->second, index);

                    continue;
                }

                if (auto* module = phlyRack_.find (insertId); module != nullptr)
                    if (const int index = module->getType().indexOf (param); index >= 0)
                        player.addParamLane (lane.points, applyPhlyParam, module, index);
            }
            else if (lane.parameter.rfind ("plugin:", 0) == 0)
            {
                // The track's own hosted VST3 instrument (ADR 0073). A built-in
                // instrument has its own lane family, and a track whose host is
                // missing is silent anyway, so there is nothing to drive.
                int index = -1;

                if (parseInstrumentLane (lane.parameter, index)
                    && isPluginInstrumentKey (track.instrument))
                {
                    const auto target = sandboxTargets.instruments.find (track.id);

                    if (target != sandboxTargets.instruments.end() && target->second != nullptr)
                        player.addParamLane (lane.points, applySandboxInstrumentParam,
                                             target->second, index);
                }
            }
            else if (lane.parameter.rfind ("sampler:", 0) == 0 && isSampleInstrumentKey (track.instrument))
            {
                const int index = samplerDeviceType().indexOf (lane.parameter.substr (8));

                if (index >= 0)
                    player.addParamLane (lane.points, applySamplerParam,
                                         &samplerControlsFor (track), index);
            }
        }
}

juce::String MainComponent::automationLabelFor (model::TrackId trackId, const std::string& parameter) const
{
    model::InsertId insertId = 0;
    std::string param;

    // The track's own VST3 instrument (ADR 0073): a parameter index is only
    // meaningful for the plugin in front of it, so the label is resolved
    // against that track's live host.
    if (parameter.rfind ("plugin:", 0) == 0)
    {
        const int index = parseParamIndex (parameter.substr (7));
        const auto* track = session_.project.findTrack (trackId);

        if (index < 0 || track == nullptr || ! isPluginInstrumentKey (track->instrument))
            return juce::String (parameter);

        const auto name = pluginRack_.displayName (track->instrument);

        if (auto* host = pluginRack_.hostIfPresent (trackId))
            if (index < (int) host->parameters().size())
                return name + " " + juce::String (host->parameters()[(std::size_t) index].name);

        return name + " param " + juce::String (index);
    }

    if (parseInsertLane (parameter, insertId, param))
    {
        std::vector<const model::Track*> owners;

        for (const auto& t : session_.project.tracks())
            owners.push_back (&t);

        owners.push_back (&session_.project.masterTrack());   // ADR 0124

        for (const auto* owner : owners)
            for (const auto& insert : owner->inserts)
                if (insert.id == insertId)
                {
                    if (const auto* type = phlyTypeFor (insert.key))
                        if (const int i = type->indexOf (param); i >= 0)
                            return type->displayName + " " + type->params[(std::size_t) i].name;

                    if (isPluginInstrumentKey (insert.key))
                    {
                        const int i = parseParamIndex (param);

                        if (auto* host = pluginRack_.hostIfPresent (PluginRack::insertSlot (insert.id)))
                            if (i >= 0 && i < (int) host->parameters().size())
                                return pluginRack_.displayName (insert.key) + " "
                                     + juce::String (host->parameters()[(std::size_t) i].name);

                        return pluginRack_.displayName (insert.key) + " param " + juce::String (param);
                    }
                }

        return juce::String (param);
    }

    if (parameter.rfind ("sampler:", 0) == 0)
        if (const int i = samplerDeviceType().indexOf (parameter.substr (8)); i >= 0)
            return "Sampler " + samplerDeviceType().params[(std::size_t) i].name;

    return juce::String (parameter);
}

double MainComponent::automationStaticFor (model::TrackId trackId, const std::string& parameter) const
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return 0.5;

    model::InsertId insertId = 0;
    std::string param;

    if (parseInsertLane (parameter, insertId, param))
    {
        for (const auto& insert : track->inserts)
            if (insert.id == insertId)
            {
                if (const auto* type = phlyTypeFor (insert.key))
                    if (const int i = type->indexOf (param); i >= 0)
                        return type->params[(std::size_t) i].range.convertTo0to1 (
                            phlyValues (*type, insert.state)[(std::size_t) i]);

                if (isPluginInstrumentKey (insert.key))
                {
                    const int i = parseParamIndex (param);

                    if (i >= 0)
                        if (auto* host = pluginRack_.hostIfPresent (PluginRack::insertSlot (insert.id)))
                            if (i < (int) host->parameters().size())
                                return (double) host->parameters()[(std::size_t) i].defaultValue;

                    return 0.5;
                }
            }

        return 0.5;
    }

    if (parameter.rfind ("plugin:", 0) == 0)
    {
        // ADR 0073: without a live host the plugin's own default is the honest
        // static value, so the lane still draws a line instead of nothing.
        const int index = parseParamIndex (parameter.substr (7));

        if (index >= 0 && isPluginInstrumentKey (track->instrument))
            if (auto* host = pluginRack_.hostIfPresent (track->id))
                if (index < (int) host->parameters().size())
                    return (double) host->parameters()[(std::size_t) index].defaultValue;

        return 0.5;
    }

    if (parameter.rfind ("sampler:", 0) == 0)
    {
        const auto& type = samplerDeviceType();

        if (const int i = type.indexOf (parameter.substr (8)); i >= 0)
            return type.params[(std::size_t) i].range.convertTo0to1 (
                samplerValue (decodeSampler (track->pluginState), (SamplerParam) i));
    }

    return 0.5;
}

SamplerControls& MainComponent::samplerControlsFor (const model::Track& track)
{
    auto& slot = samplerControls_[track.id];

    if (slot == nullptr)
        slot = std::make_unique<SamplerControls>();

    // The model is the truth at build time; knobs then move the atomics.
    slot->store (decodeSampler (track.pluginState));
    return *slot;
}

std::vector<float> MainComponent::samplePeaks (const std::string& key)
{
    if (auto it = samplePeaks_.find (key); it != samplePeaks_.end())
        return it->second;

    std::vector<float> peaks;
    const auto* entry = instruments().find (key);

    if (entry != nullptr && entry->sample != nullptr && entry->sample->numSamples() > 1)
    {
        const auto& data = entry->sample->left;
        constexpr std::size_t bins = 320;
        peaks.assign (bins, 0.0f);

        for (std::size_t i = 0; i < data.size(); ++i)
        {
            auto& p = peaks[i * bins / data.size()];
            p = std::max (p, std::abs (data[i]));
        }

        if (const float top = *std::max_element (peaks.begin(), peaks.end()); top > 0.0f)
            for (auto& p : peaks)
                p /= top;
    }

    samplePeaks_[key] = peaks;
    return peaks;
}

void MainComponent::detailSamplerParam (int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr || ! isSampleInstrumentKey (track->instrument)
        || param < 0 || param >= (int) SamplerParam::count)
        return;

    auto settings = decodeSampler (track->pluginState);
    setSamplerValue (settings, (SamplerParam) param, value);

    // Live first: the voices read the atomics on their next block.
    samplerControlsFor (*track).store (settings);

    if (! gestureEnd)
        return;

    // One undo step per gesture; the state text is not engine input.
    const auto text = encodeSampler (settings);

    if (text == track->pluginState)
        return;

    undo_.execute (std::make_unique<model::SetTrackPluginState> (track->id, text), session_.project);
    refreshDetailPanel();
    const auto& desc = samplerDeviceType().params[(std::size_t) param];
    const auto shown = samplerValue (settings, (SamplerParam) param);
    statusText_ = "sampler: " + juce::String (samplerParamId ((SamplerParam) param)) + " "
                + (desc.textFromValue ? desc.textFromValue (shown)
                   : desc.kind == phly::core::ParamKind::Toggle ? juce::String (shown >= 0.5f ? "on" : "off")
                                                                : juce::String (shown, 2));

    if (saveSession())
        updateStatus();
}

ArpControls& MainComponent::arpControlsFor (const model::Track& track)
{
    auto& slot = arpControls_[track.id];

    if (slot == nullptr)
        slot = std::make_unique<ArpControls>();

    slot->store (decodeArp (track.arp));
    return *slot;
}

std::array<MidiFxControls, midiFxMaxDevices>& MainComponent::midiFxControlsFor (const model::Track& track)
{
    auto& block = midiFxControls_[track.id];
    const auto devices = decodeMidiFx (track.midiFx);

    for (std::size_t slot = 0; slot < devices.size() && slot < block.size(); ++slot)
        block[slot].store (devices[slot]);

    return block;
}

std::unique_ptr<NoteInstrument> MainComponent::withMidiFx (std::unique_ptr<NoteInstrument> instrument,
                                                           const model::Track& track, double tempo)
{
    const auto devices = decodeMidiFx (track.midiFx);
    bool anyDevice = false;

    for (const auto& device : devices)
        anyDevice = anyDevice || device.enabled;

    const bool arpOn = ! track.arp.empty() && decodeArp (track.arp).enabled;

    // Without a device or an arpeggiator the instrument goes in untouched, so
    // such a track renders byte-identically.
    if (! anyDevice && ! arpOn)
        return instrument;

    // The four built-in sounds run on a plain SamplerNode without note-offs;
    // under an arpeggiator or a MIDI effect they play through the note
    // instrument instead.
    if (instrument == nullptr)
    {
        const auto* entry = track.instrument.empty() ? nullptr : instruments().find (track.instrument);

        if (entry == nullptr)
            return nullptr;

        auto& controls = samplerControlsFor (track);
        controls.set (SamplerParam::root, (float) entry->rootNote);
        instrument = std::make_unique<SampleInstrumentNode> (entry->sample, controls);
    }

    // The chain is stored as text, so the arpeggiator's slot is the marker line
    // and the devices keep their own order: an effect after the arpeggiator
    // processes the notes it plays. Bypassed devices are not built.
    return buildMidiFxChain (std::move (instrument), track.midiFx, midiFxControlsFor (track),
                             track.arp, arpControlsFor (track), tempo);
}

void MainComponent::addMidiFx (int track, const std::string& key, const juce::String& presetName)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    const auto& target = tracks[(std::size_t) track];

    if (target.kind != model::TrackKind::normal || target.audioTrack)
    {
        statusText_ = TRANS ("midi effect: drop it on a MIDI track");
        updateStatus();
        return;
    }

    const auto name = juce::String (target.name);

    // The arpeggiator keeps its one-per-track slot, ahead of the chain.
    if (key == "arp")
    {
        if (! target.arp.empty())
        {
            statusText_ = TRANS ("midi effect: {track} already has an arpeggiator")
                              .replace ("{track}", name);
            updateStatus();
            return;
        }

        ArpSettings settings;
        settings.enabled = true;
        selectTrack (track);
        detailPanel_.setTab (DetailPanel::Tab::device);
        applyTrackEdit (std::make_unique<model::SetTrackArp> (target.id, encodeArp (settings)),
                        TRANS ("midi effect: arpeggiator on {track}").replace ("{track}", name));
        refreshDetailPanel();
        resized();
        return;
    }

    const auto kind = midiFxKindFromId (key);

    if (! kind.has_value())
    {
        statusText_ = TRANS ("midi effect: unknown device");
        updateStatus();
        return;
    }

    auto device = defaultMidiFxDevice (*kind);

    if (presetName.isNotEmpty())
    {
        const auto preset = midiFxPresetDevice (*kind, presetName);

        if (! preset.has_value())
        {
            statusText_ = TRANS ("midi effect preset: {preset} is not in {device}")
                              .replace ("{preset}", presetName)
                              .replace ("{device}", juce::String (key));
            updateStatus();
            return;
        }

        device = *preset;
    }

    auto devices = decodeMidiFx (target.midiFx);
    const auto arpSlot = midiFxArpSlot (target.midiFx);

    // The chain holds midiFxMaxDevices slots; the eight fixed control
    // blocks are what the engine can address.
    if ((int) devices.size() >= midiFxMaxDevices)
    {
        statusText_ = TRANS ("midi effect: {name} already has {count} devices")
                          .replace ("{name}", name)
                          .replace ("{count}", juce::String (midiFxMaxDevices));
        updateStatus();
        return;
    }

    // A new device goes to the end of the chain; the marker keeps the
    // arpeggiator where it was (and is written now if the arp was last).
    devices.push_back (device);
    selectTrack (track);
    detailPanel_.setTab (DetailPanel::Tab::device);
    applyTrackEdit (std::make_unique<model::SetTrackMidiFx> (target.id,
                                                            encodeMidiFx (devices, arpSlot)),
                    "midi effect: "
                        + juce::String (midiFxDeviceType (*kind).displayName).toLowerCase()
                        + (presetName.isNotEmpty() ? "  " + presetName : juce::String())
                        + " on " + name);
    refreshDetailPanel();
    resized();
}

void MainComponent::detailMidiFxParam (int slot, int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    auto devices = decodeMidiFx (track->midiFx);

    if (slot < 0 || slot >= (int) devices.size() || param < 0 || param >= midiFxParamCount)
        return;

    auto& device = devices[(std::size_t) slot];
    device.values[(std::size_t) param] = clampMidiFxValue (device.kind, param, value);

    // The running node already plays this from the atomics: no rebuild.
    auto& block = midiFxControlsFor (*track);
    block[(std::size_t) slot].store (device);

    if (! gestureEnd)
        return;

    // The marker keeps the arpeggiator where the user put it.
    const auto text = encodeMidiFx (devices, midiFxArpSlot (track->midiFx));

    if (text == track->midiFx)
        return;

    undo_.execute (std::make_unique<model::SetTrackMidiFx> (track->id, text), session_.project);
    refreshDetailPanel();
    statusText_ = TRANS ("midi effect: {parameter}")
                      .replace ("{parameter}",
                                juce::String (midiFxDeviceType (device.kind).params[(std::size_t) param].name));

    if (saveSession())
        updateStatus();
}

void MainComponent::showMidiFxPresetMenu (int slot)
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    const auto devices = decodeMidiFx (track->midiFx);

    if (slot < 0 || slot >= (int) devices.size())
        return;

    const auto kind = devices[(std::size_t) slot].kind;
    const auto& bank = midiFxPresets (kind);

    if (bank.empty())
        return;

    juce::PopupMenu menu;

    for (int i = 0; i < (int) bank.size(); ++i)
        menu.addItem (i + 1, juce::String (bank[(std::size_t) i].name));

    const auto trackId = track->id;
    const auto deviceName = juce::String (midiFxDeviceType (kind).displayName);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, trackId, slot, kind, deviceName] (int result)
    {
        if (result <= 0)
            return;

        const auto& presets = midiFxPresets (kind);
        const auto* row = session_.project.findTrack (trackId);

        if (row == nullptr || result > (int) presets.size())
            return;

        auto devices = decodeMidiFx (row->midiFx);

        if (slot < 0 || slot >= (int) devices.size())
            return;

        auto& device = devices[(std::size_t) slot];

        if (device.kind != kind)
            return;   // the chain changed while the menu was open

        const auto& preset = presets[(std::size_t) (result - 1)];
        device.values = preset.values;

        // The slot keeps its place, so the patch is the same no-rebuild sync a
        // knob move uses: the running node reads the atomics, the text carries
        // the undo step.
        midiFxControlsFor (*row)[(std::size_t) slot].store (device);

        const auto text = encodeMidiFx (devices, midiFxArpSlot (row->midiFx));

        if (text != row->midiFx)
            undo_.execute (std::make_unique<model::SetTrackMidiFx> (row->id, text),
                           session_.project);

        statusText_ = TRANS ("midi effect: {device}  {preset}")
                          .replace ("{device}", deviceName)
                          .replace ("{preset}", juce::String (preset.name));

        if (! saveSession())
            return;

        refreshDetailPanel();
        updateStatus();
    });
}

void MainComponent::stepMidiFxPreset (int slot, int direction)
{
    const auto* track = detailTrack();

    if (track == nullptr || direction == 0)
        return;

    auto devices = decodeMidiFx (track->midiFx);

    if (slot < 0 || slot >= (int) devices.size())
        return;

    auto& device = devices[(std::size_t) slot];
    const auto& bank = midiFxPresets (device.kind);

    if (bank.empty())
        return;

    // The values say which preset is showing: an edited card steps from the
    // preset it started as, so the arrows always move somewhere.
    const int count = (int) bank.size();
    int current = -1;

    for (int i = 0; i < count; ++i)
        if (bank[(std::size_t) i].values == device.values)
        {
            current = i;
            break;
        }

    const int next = current < 0 ? (direction > 0 ? 0 : count - 1)
                                 : ((current + direction) % count + count) % count;

    const auto presetName = juce::String (bank[(std::size_t) next].name);
    const auto deviceName = juce::String (midiFxDeviceType (device.kind).displayName);
    const auto trackId = track->id;

    device.values = bank[(std::size_t) next].values;

    // The slot keeps its place: the running node reads the atomics, the text
    // carries the undo step (the same path a preset picked from the menu uses).
    midiFxControlsFor (*track)[(std::size_t) slot].store (device);

    const auto text = encodeMidiFx (devices, midiFxArpSlot (track->midiFx));

    if (text != track->midiFx)
        undo_.execute (std::make_unique<model::SetTrackMidiFx> (trackId, text), session_.project);

    statusText_ = TRANS ("midi effect: {device}  {preset}")
                      .replace ("{device}", deviceName)
                      .replace ("{preset}", presetName);

    if (! saveSession())
        return;

    refreshDetailPanel();
    updateStatus();
}

void MainComponent::randomizeMidiFxSequencer (int slot)
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    auto devices = decodeMidiFx (track->midiFx);

    if (slot < 0 || slot >= (int) devices.size()
        || devices[(std::size_t) slot].kind != MidiFxKind::sequencer)
        return;

    const auto trackId = track->id;
    const auto trackName = juce::String (track->name);

    auto& device = devices[(std::size_t) slot];
    device = randomSequencerPattern (device, (std::uint32_t) juce::Random::getSystemRandom().nextInt (1 << 30));

    // Same no-rebuild sync as a knob move: the pattern reaches the running node
    // through the atomics, and the text is the single undo step.
    midiFxControlsFor (*track)[(std::size_t) slot].store (device);

    const auto text = encodeMidiFx (devices, midiFxArpSlot (track->midiFx));

    if (text != track->midiFx)
        undo_.execute (std::make_unique<model::SetTrackMidiFx> (trackId, text), session_.project);

    statusText_ = TRANS ("midi effect: random pattern on {track}").replace ("{track}", trackName);

    if (! saveSession())
        return;

    refreshDetailPanel();
    updateStatus();
}

void MainComponent::detailMidiFxAction (int slot, int action)
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    auto devices = decodeMidiFx (track->midiFx);

    if (slot < 0 || slot >= (int) devices.size())
        return;

    auto arpSlot = midiFxArpSlot (track->midiFx);
    juce::String done;

    if (action == 1)
    {
        auto& device = devices[(std::size_t) slot];
        device.enabled = ! device.enabled;
        done = device.enabled ? TRANS ("on") : TRANS ("bypassed");
    }
    else
    {
        devices.erase (devices.begin() + slot);

        // The arpeggiator keeps its place among the devices that are left.
        if (arpSlot > slot)
            --arpSlot;

        done = TRANS ("removed");
    }

    applyTrackEdit (std::make_unique<model::SetTrackMidiFx> (track->id,
                                                             encodeMidiFx (devices, arpSlot)),
                    TRANS ("midi effect: {state}").replace ("{state}", done));
    refreshDetailPanel();
}

void MainComponent::detailMidiFxMove (int chainPosition, int delta)
{
    const auto* track = detailTrack();

    if (track == nullptr || delta == 0)
        return;

    const auto devices = decodeMidiFx (track->midiFx);
    const bool hasArp = ! track->arp.empty();
    auto arpSlot = hasArp ? juce::jlimit (0, (int) devices.size(), midiFxArpSlot (track->midiFx))
                          : -1;
    const int count = (int) devices.size() + (hasArp ? 1 : 0);

    if (chainPosition < 0 || chainPosition >= count)
        return;

    const int target = chainPosition + (delta > 0 ? 1 : -1);

    // The instrument card is the wall: a MIDI effect never moves past it.
    if (target < 0 || target >= count)
        return;

    // The chain as the cards show it: -1 is the arpeggiator, anything else a
    // device slot. Moving one entry is one undo step and one rebuild, because
    // the structure key covers the order.
    std::vector<int> order;
    order.reserve ((std::size_t) count);

    for (int i = 0; i < (int) devices.size(); ++i)
    {
        if (hasArp && i == arpSlot)
            order.push_back (-1);

        order.push_back (i);
    }

    if (hasArp && arpSlot >= (int) devices.size())
        order.push_back (-1);

    std::swap (order[(std::size_t) chainPosition], order[(std::size_t) target]);

    std::vector<MidiFxDevice> moved;
    int movedArpSlot = -1;

    for (int pos = 0; pos < (int) order.size(); ++pos)
    {
        if (order[(std::size_t) pos] < 0)
        {
            movedArpSlot = pos;
            continue;
        }

        moved.push_back (devices[(std::size_t) order[(std::size_t) pos]]);
    }

    const auto text = encodeMidiFx (moved, hasArp ? movedArpSlot : -1);

    if (text == track->midiFx)
        return;

    applyTrackEdit (std::make_unique<model::SetTrackMidiFx> (track->id, text),
                    TRANS ("midi effect: reordered"));
    refreshDetailPanel();
}

void MainComponent::detailArpParam (int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr || track->arp.empty())
        return;

    auto settings = decodeArp (track->arp);
    setArpCardValue (settings, param, value);
    arpControlsFor (*track).store (settings);

    if (! gestureEnd)
        return;

    const auto text = encodeArp (settings);

    if (text == track->arp)
        return;

    // The running node already plays this from the atomics: no rebuild.
    undo_.execute (std::make_unique<model::SetTrackArp> (track->id, text), session_.project);
    refreshDetailPanel();
    statusText_ = TRANS ("arpeggiator: {parameter}")
                      .replace ("{parameter}",
                                juce::String (arpDeviceType().params[(std::size_t) param].name));

    if (saveSession())
        updateStatus();
}

DrumRackControls& MainComponent::drumControlsFor (const model::Track& track)
{
    auto& slot = drumControls_[track.id];

    if (slot == nullptr)
        slot = std::make_unique<DrumRackControls>();

    slot->store (decodeDrumKit (track.pluginState));
    return *slot;
}

void MainComponent::detailDrumParam (int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr || ! isDrumRackInstrumentKey (track->instrument)
        || param < 0 || param >= (int) DrumPadParam::count)
        return;

    auto kit = decodeDrumKit (track->pluginState);
    auto& pad = kit[(std::size_t) drumSelectedPad_];
    setDrumPadValue (pad, (DrumPadParam) param, value);
    drumControlsFor (*track).store (kit);

    if (! gestureEnd)
        return;

    const auto text = encodeDrumKit (kit);

    if (text == track->pluginState)
        return;

    undo_.execute (std::make_unique<model::SetTrackPluginState> (track->id, text),
                   session_.project);
    refreshDetailPanel();
    statusText_ = "drum rack: pad " + juce::String (drumSelectedPad_ + 1) + " "
                + drumPadParamId ((DrumPadParam) param) + " "
                + juce::String (drumPadValue (pad, (DrumPadParam) param), 2);

    if (saveSession())
        updateStatus();
}

MultiSampleControls& MainComponent::zoneControlsFor (const model::Track& track)
{
    auto& slot = zoneControls_[track.id];

    if (slot == nullptr)
        slot = std::make_unique<MultiSampleControls>();

    slot->store (decodeZones (track.pluginState));
    return *slot;
}

void MainComponent::detailZoneParam (int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr || ! isMultiSampleInstrumentKey (track->instrument)
        || param < 0 || param >= (int) ZoneParam::count)
        return;

    auto zones = decodeZones (track->pluginState);
    auto& zone = zones[(std::size_t) drumSelectedPad_];
    setZoneValue (zone, (ZoneParam) param, value);
    zoneControlsFor (*track).store (zones);

    if (! gestureEnd)
        return;

    const auto text = encodeZones (zones);

    if (text == track->pluginState)
        return;

    undo_.execute (std::make_unique<model::SetTrackPluginState> (track->id, text),
                   session_.project);
    refreshDetailPanel();

    statusText_ = "multisample: zone " + juce::String (drumSelectedPad_ + 1) + " "
                + zoneParamId ((ZoneParam) param) + " "
                + juce::String (zoneValue (zone, (ZoneParam) param), 1);

    if (saveSession())
        updateStatus();
}

void MainComponent::showDrumKitMenu()
{
    const auto root = factorySamplesDirectory();
    auto genres = root.findChildFiles (juce::File::findDirectories, false);
    genres.sort();

    if (genres.isEmpty())
    {
        // The pack is a separate download now: say where it goes rather than
        // failing silently.
        statusText_ = TRANS ("drum rack: the factory sample pack is not installed  ·  put it in {folder}"_u)
                          .replace ("{folder}", userLibraryDirectory().getFullPathName());
        updateStatus();
        return;
    }

    juce::PopupMenu menu;

    for (int i = 0; i < genres.size(); ++i)
        menu.addItem (i + 1, genres[i].getFileName());

    menu.showMenuAsync (juce::PopupMenu::Options(), [this, genres] (int result)
    {
        const auto* track = detailTrack();

        if (result <= 0 || track == nullptr || ! isDrumRackInstrumentKey (track->instrument))
            return;

        const auto genre = genres[result - 1];
        const auto files = genre.findChildFiles (juce::File::findFiles, false, "*.wav");

        // First file whose name holds the word; "Hat" must not take "Open" hats.
        const auto pick = [&files] (const juce::String& word, const juce::String& without = {})
        {
            juce::Array<juce::File> sorted (files);
            sorted.sort();

            for (const auto& file : sorted)
            {
                const auto name = file.getFileNameWithoutExtension();

                if (name.containsIgnoreCase (word)
                    && (without.isEmpty() || ! name.containsIgnoreCase (without)))
                    return file;
            }

            return juce::File();
        };

        const juce::File kit[] { pick ("Kick"), pick ("Rim").existsAsFile() ? pick ("Rim") : pick ("Perc"),
                                 pick ("Snare"), pick ("Clap"), pick ("Hat", "Open"), pick ("Open") };
        auto pads = decodeDrumKit (track->pluginState);

        for (int pad = 0; pad < (int) std::size (kit); ++pad)
            if (kit[pad].existsAsFile())
                pads[(std::size_t) pad].path = kit[pad].getFullPathName().toStdString();

        applyTrackEdit (std::make_unique<model::SetTrackPluginState> (track->id, encodeDrumKit (pads)),
                        TRANS ("drum rack: {kit} kit loaded")
                            .replace ("{kit}", genre.getFileName()));
        refreshDetailPanel();
    });
}

void MainComponent::setDrumPadSample (int pad, const juce::File& file)
{
    const auto* track = detailTrack();

    if (track != nullptr && isMultiSampleInstrumentKey (track->instrument))
    {
        auto zones = decodeZones (track->pluginState);

        // A drop outside the grid (pad -1) takes the next free zone.
        for (int i = 0; pad < 0 && i < multiZoneCount; ++i)
            if (zones[(std::size_t) i].path.empty())
                pad = i;

        if (pad < 0 || pad >= multiZoneCount)
        {
            statusText_ = TRANS ("multisample: all {count} zones are in use")
                              .replace ("{count}", juce::String (multiZoneCount));
            updateStatus();
            return;
        }

        auto& zone = zones[(std::size_t) pad];
        zone = SampleZone {};
        zone.path = projectAudioPath (file);

        if (const int root = rootFromFileName (file.getFileNameWithoutExtension().toStdString()); root >= 0)
            zone.root = (float) root;

        drumSelectedPad_ = pad;
        applyTrackEdit (std::make_unique<model::SetTrackPluginState> (track->id, encodeZones (zones)),
                        "multisample: zone " + juce::String (pad + 1) + " = " + file.getFileName());
        refreshDetailPanel();
        return;
    }

    if (track == nullptr || ! isDrumRackInstrumentKey (track->instrument)
        || pad < 0 || pad >= drumPadCount)
        return;

    auto kit = decodeDrumKit (track->pluginState);
    kit[(std::size_t) pad].path = projectAudioPath (file);
    drumSelectedPad_ = pad;

    // A pad's file is build-time input of the node, so this one rebuilds.
    applyTrackEdit (std::make_unique<model::SetTrackPluginState> (track->id, encodeDrumKit (kit)),
                    "drum rack: pad " + juce::String (pad + 1) + " = " + file.getFileName());
    refreshDetailPanel();
}

void MainComponent::chooseDrumPadSample (int pad)
{
    const auto* track = detailTrack();

    if (track == nullptr
        || ! (isDrumRackInstrumentKey (track->instrument) || isMultiSampleInstrumentKey (track->instrument)))
        return;

    // Start where the samples are: the user's library, else Documents.
    auto start = userLibraryDirectory();

    if (! start.isDirectory())
        start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    const auto trackId = track->id;
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Choose a sample"), start, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");

    fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectFiles,
                               [this, pad, trackId] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        const auto* now = detailTrack();

        // The strip may show another track by the time the dialog closes.
        if (file.existsAsFile() && now != nullptr && now->id == trackId)
            setDrumPadSample (pad, file);
    });
}

void MainComponent::clearDrumPad (int pad)
{
    const auto* track = detailTrack();

    if (track != nullptr && isMultiSampleInstrumentKey (track->instrument)
        && pad >= 0 && pad < multiZoneCount)
    {
        auto zones = decodeZones (track->pluginState);
        zones[(std::size_t) pad] = SampleZone {};
        applyTrackEdit (std::make_unique<model::SetTrackPluginState> (track->id, encodeZones (zones)),
                        "multisample: zone " + juce::String (pad + 1) + " cleared");
        refreshDetailPanel();
        return;
    }

    if (track == nullptr || ! isDrumRackInstrumentKey (track->instrument)
        || pad < 0 || pad >= drumPadCount)
        return;

    auto kit = decodeDrumKit (track->pluginState);
    kit[(std::size_t) pad] = DrumPad {};

    applyTrackEdit (std::make_unique<model::SetTrackPluginState> (track->id, encodeDrumKit (kit)),
                    "drum rack: pad " + juce::String (pad + 1) + " cleared");
    refreshDetailPanel();
}

void MainComponent::auditionDrumPad (int pad)
{
    drumSelectedPad_ = juce::jlimit (0, drumPadCount - 1, pad);
    refreshDetailPanel();

    // A zone sounds at its own root; a pad at its fixed note.
    int note = drumFirstNote + drumSelectedPad_;

    if (const auto* track = detailTrack(); track != nullptr && isMultiSampleInstrumentKey (track->instrument))
        note = (int) decodeZones (track->pluginState)[(std::size_t) drumSelectedPad_].root;

    // The same live path a keyboard uses; the rack ignores the note-off.
    liveMidi_.setEnabled (true);
    liveMidi_.setTarget (liveTargetTrack());
    liveMidi_.push (true, note, 0.9f);
    liveMidi_.push (false, note, 0.0f);
    grabKeyboardFocus();
}

SynthControls& MainComponent::synthControlsFor (const model::Track& track)
{
    auto& slot = synthControls_[track.id];

    if (slot == nullptr)
        slot = std::make_unique<SynthControls>();

    // The model is the truth at build time; knobs then move the atomics.
    slot->store (decodeSynth (track.pluginState));
    return *slot;
}

void MainComponent::detailSynthParam (int cardParam, float value, bool gestureEnd)
{
    const auto* track = detailTrack();
    const int param = synthCardParam (cardParam);

    if (track == nullptr || ! isSynthInstrumentKey (track->instrument) || param < 0)
        return;

    auto patch = decodeSynth (track->pluginState);
    patch[(std::size_t) param] = synthParamType().params[(std::size_t) param].range.snapToLegalValue (value);

    // Live first: the engine picks the value up on its next block.
    synthControlsFor (*track).store (patch);

    if (! gestureEnd)
        return;

    const auto text = encodeSynth (patch);

    if (text == track->pluginState)
        return;

    undo_.execute (std::make_unique<model::SetTrackPluginState> (track->id, text), session_.project);
    refreshDetailPanel();
    const auto& desc = synthParamType().params[(std::size_t) param];
    statusText_ = "PhlySynth: " + desc.name + " "
                + (desc.textFromValue ? desc.textFromValue (patch[(std::size_t) param])
                                      : juce::String (patch[(std::size_t) param], 2));

    if (saveSession())
        updateStatus();
}

int MainComponent::currentSynthPreset (const model::Track& track) const
{
    // The patch text of a factory preset is exact, so an untouched preset is
    // found again after a restart; an edited one continues from the last pick.
    for (int i = 0; i < (int) synthPresets().size(); ++i)
        if (synthPresetState (i) == track.pluginState)
            return i;

    if (const auto it = lastSynthPreset_.find (track.id); it != lastSynthPreset_.end())
        return it->second;

    return -1;
}

void MainComponent::stepSynthPreset (int track, int direction)
{
    const auto& tracks = session_.project.tracks();
    const int count = (int) synthPresets().size();

    if (track < 0 || track >= (int) tracks.size() || count == 0)
        return;

    // The list the menu shows, not the catalogue's order: Bass, Lead and the
    // other groups are scattered through the catalogue, so stepping by catalogue
    // index jumped between unrelated sounds.
    const auto order = synthPresetMenuOrder();
    const int current = currentSynthPreset (tracks[(std::size_t) track]);
    const auto found = std::find (order.begin(), order.end(), current);
    const int at = found != order.end() ? (int) (found - order.begin()) : -1;
    const int next = at < 0 ? (direction > 0 ? 0 : count - 1)
                            : ((at + direction) % count + count) % count;
    applySynthPreset (track, order[(std::size_t) next]);
}

void MainComponent::applySynthPreset (int track, int preset)
{
    if (preset < 0 || preset >= (int) synthPresets().size())
        return;

    if (track >= 0 && track < (int) session_.project.tracks().size())
        lastSynthPreset_[session_.project.tracks()[(std::size_t) track].id] = preset;

    applySynthPatch (track, synthPresetState (preset),
                     "PhlySynth: " + synthPresets()[(std::size_t) preset].name);
}

void MainComponent::applySynthPresetNamed (int track, const juce::String& name)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    int index = -1;

    for (int i = 0; i < (int) synthPresets().size(); ++i)
        if (synthPresets()[(std::size_t) i].name == name)
        {
            index = i;
            break;
        }

    if (index < 0)
    {
        statusText_ = TRANS ("PhlySynth: no preset named {preset}").replace ("{preset}", name);
        updateStatus();
        return;
    }

    const auto& target = tracks[(std::size_t) track];

    if (isSynthInstrumentKey (target.instrument))
    {
        applySynthPreset (track, index);
        return;
    }

    // The track does not play PhlySynth yet: swap it in and set the patch as
    // one undo step, so a drop from the browser is one CTRL+Z, not two.
    const auto state = synthPresetState (index);
    const auto trackId = target.id;
    lastSynthPreset_[trackId] = index;

    std::vector<std::unique_ptr<model::Command>> commands;
    commands.push_back (std::make_unique<model::SetTrackInstrument> (trackId, synthInstrumentKey));
    commands.push_back (std::make_unique<model::SetTrackPluginState> (trackId, state));

    applyTrackEdit (std::make_unique<model::CommandGroup> ("LoadSynthPreset", std::move (commands)),                     TRANS ("PhlySynth: {preset}").replace ("{preset}", name));

    // The node reads these atomics, so the new patch sounds without a rebuild.
    if (const auto* after = session_.project.findTrack (trackId); after != nullptr)
        synthControlsFor (*after).store (decodeSynth (state));

    refreshDetailPanel();
}

void MainComponent::applyInstrumentPresetNamed (int track, const std::string& key,
                                               const std::string& name)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    // Only the Sampler has a factory bank of this kind, and its key names its
    // file, so a preset only changes a track that already plays that file.
    if (! isSampleInstrumentKey (key) || tracks[(std::size_t) track].instrument != key)
        return;

    std::string state;
    juce::String display;

    {
        const auto settings = samplerPresetNamed (name);

        if (! settings.has_value())
        {
            statusText_ = TRANS ("Sampler: no preset named {preset}")
                              .replace ("{preset}", juce::String (name));
            updateStatus();
            return;
        }

        // The preset leaves where the file plays from alone: keep the track's
        // own start, end, root and loop window.
        const auto& current = tracks[(std::size_t) track];
        const auto keep = decodeSampler (current.pluginState);
        auto merged = *settings;
        merged.start = keep.start;
        merged.end = keep.end;
        merged.root = keep.root;
        merged.loopStart = keep.loopStart;
        merged.loopEnd = keep.loopEnd;

        state = encodeSampler (merged);
        display = "Sampler: "_u + juce::String (name);
    }

    const auto& target = tracks[(std::size_t) track];
    const auto trackId = target.id;

    if (state == target.pluginState)
        return;   // already playing that preset

    undo_.execute (std::make_unique<model::SetTrackPluginState> (trackId, state),
                   session_.project);
    statusText_ = display;

    // The node reads these atomics, so the new sound plays without a rebuild.
    if (const auto* after = session_.project.findTrack (trackId); after != nullptr)
        samplerControlsFor (*after).store (decodeSampler (state));

    refreshDetailPanel();

    if (saveSession())
        updateStatus();
}

std::vector<std::pair<std::string, std::string>> MainComponent::instrumentBank (const std::string& key)
{
    // Name and category of each preset, in bank order.
    std::vector<std::pair<std::string, std::string>> bank;

    if (isSampleInstrumentKey (key))
        for (const auto& preset : samplerPresets())
            bank.emplace_back (preset.name, preset.category);

    return bank;
}

void MainComponent::stepInstrumentPreset (int track, int direction)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    const auto key = tracks[(std::size_t) track].instrument;
    const auto bank = instrumentBank (key);
    const int count = (int) bank.size();

    if (count == 0)
        return;

    const auto id = tracks[(std::size_t) track].id;
    const auto found = instrumentPresetIndex_.find (id);
    const int at = found != instrumentPresetIndex_.end() ? found->second : -1;
    const int next = at < 0 ? (direction > 0 ? 0 : count - 1)
                            : ((at + direction) % count + count) % count;

    instrumentPresetIndex_[id] = next;
    applyInstrumentPresetNamed (track, key, bank[(std::size_t) next].first);
}

void MainComponent::showInstrumentPresetMenu()
{
    const auto* track = detailTrack();

    if (track == nullptr)
        return;

    const auto key = track->instrument;
    const auto bank = instrumentBank (key);

    if (bank.empty())
        return;   // the chip only exists on those cards

    juce::PopupMenu menu;

    // One submenu per category, in the bank's own order (the browser rows
    // are grouped the same way).
    juce::StringArray categories;

    for (const auto& entry : bank)
        categories.addIfNotAlreadyThere (juce::String (entry.second));

    for (const auto& category : categories)
    {
        juce::PopupMenu group;

        for (int i = 0; i < (int) bank.size(); ++i)
            if (juce::String (bank[(std::size_t) i].second) == category)
                (category.isEmpty() ? menu : group).addItem (i + 1, juce::String (bank[(std::size_t) i].first));

        if (category.isNotEmpty())
            menu.addSubMenu (category, group);
    }

    const auto trackId = track->id;

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, trackId, key, bank] (int result)
    {
        if (result <= 0 || result > (int) bank.size())
            return;

        const auto name = bank[(std::size_t) (result - 1)].first;

        const auto& tracks = session_.project.tracks();

        for (int i = 0; i < (int) tracks.size(); ++i)
            if (tracks[(std::size_t) i].id == trackId)
            {
                if (tracks[(std::size_t) i].instrument != key)
                    return;   // the track changed instrument while the menu was open

                instrumentPresetIndex_[trackId] = result - 1;
                applyInstrumentPresetNamed (i, key, name);
                return;
            }
    });
}

void MainComponent::randomizeInsert (int insertIndex)
{
    const auto* track = detailTrack();

    if (track == nullptr || insertIndex < 0 || insertIndex >= (int) track->inserts.size())
        return;

    auto next = track->inserts;
    auto& insert = next[(std::size_t) insertIndex];
    auto* module = phlyRack_.moduleFor (insert);

    if (module == nullptr)
        return;

    std::vector<float> current;

    for (int p = 0; p < module->getNumParams(); ++p)
        current.push_back (module->getBaseParam (p));

    insert.state = phlyRandomState (module->getType(), current, juce::Time::currentTimeMillis());

    // The live module takes the patch in place, as a preset does: no rebuild.
    if (auto* live = phlyRack_.moduleFor (insert))
    {
        std::vector<float> values;

        for (int p = 0; p < live->getNumParams(); ++p)
            values.push_back (live->getBaseParam (p));

        detailPanel_.setInsertValues (insertIndex, values);
    }

    const auto trackId = track->id;
    const auto name = pluginRack_.displayName (insert.key);
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackInserts> (trackId, std::move (next)), session_.project);

    if (undo_.depth() == depth)
        return;

    statusText_ = name + "  " + TRANS ("random settings");

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::showInsertPresetMenu (int insertIndex)
{
    const auto* track = detailTrack();

    if (track == nullptr || insertIndex < 0 || insertIndex >= (int) track->inserts.size())
        return;

    const auto insert = track->inserts[(std::size_t) insertIndex];

    if (insert.key.rfind ("phly:", 0) != 0)
        return;

    const auto typeId = insert.key.substr (5);
    const auto& bank = effectPresets (typeId);

    if (bank.empty())
        return;   // no button on the card either: cards without presets have none

    juce::PopupMenu menu;

    for (int i = 0; i < (int) bank.size(); ++i)
        menu.addItem (i + 1, bank[(std::size_t) i].name);

    const auto trackId = track->id;
    const auto insertId = insert.id;
    const auto insertName = pluginRack_.displayName (insert.key);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, trackId, insertId, insertIndex, typeId, insertName] (int result)
    {
        const auto& presets = effectPresets (typeId);

        if (result <= 0 || result > (int) presets.size())
            return;

        const auto* row = session_.project.findTrack (trackId);

        if (row == nullptr)
            return;

        auto next = row->inserts;
        const auto at = std::find_if (next.begin(), next.end(),
                                      [insertId] (const model::Insert& candidate)
                                      { return candidate.id == insertId; });

        if (at == next.end())
            return;

        const auto& preset = presets[(std::size_t) (result - 1)];
        at->state = preset.state;

        // The live module takes the patch in place — the same state sync a knob
        // uses, so no engine rebuild for a preset change.
        if (auto* module = phlyRack_.moduleFor (*at))
        {
            std::vector<float> live;
            live.reserve ((std::size_t) module->getNumParams());

            for (int p = 0; p < module->getNumParams(); ++p)
                live.push_back (module->getBaseParam (p));

            detailPanel_.setInsertValues (insertIndex, live);
        }

        const auto depth = undo_.depth();
        undo_.execute (std::make_unique<model::SetTrackInserts> (trackId, std::move (next)),
                       session_.project);

        if (undo_.depth() == depth)
            return;

        statusText_ = insertName + "  " + preset.name;

        if (! saveSession())
            return;

        updateStatus();
    });
}

juce::PopupMenu MainComponent::synthPresetMenu() const
{
    juce::PopupMenu presets;
    std::map<juce::String, juce::PopupMenu> byCategory;
    std::vector<juce::String> order;

    for (int i = 0; i < (int) synthPresets().size(); ++i)
    {
        const auto& p = synthPresets()[(std::size_t) i];
        const auto category = p.category.isEmpty() ? juce::String ("Classics") : p.category;

        if (byCategory.find (category) == byCategory.end())
            order.push_back (category);

        byCategory[category].addItem (40000 + i, p.name);
    }

    for (const auto& category : order)
        presets.addSubMenu (category, byCategory[category]);

    // PhlySynth's RANDOM and "Surprise Me".
    presets.addSeparator();
    presets.addItem (39990, TRANS ("Random preset"));
    presets.addItem (39991, TRANS ("Randomize sound"));
    presets.addItem (39992, TRANS ("Vary sound (small)"));
    presets.addItem (39993, TRANS ("Vary sound (more)"));
    return presets;
}

bool MainComponent::handleSynthMenuResult (int track, int result)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return false;

    if (result >= 39990 && result <= 39993)
    {
        const auto seed = juce::Time::currentTimeMillis();
        const auto current = tracks[(std::size_t) track].pluginState;

        if (result == 39990)
            applySynthPreset (track, 1 + juce::Random (seed).nextInt ((int) synthPresets().size() - 1));
        else
            applySynthPatch (track,
                             synthRandomState (current, result != 39991, result == 39993 ? 0.5f : 0.15f, seed),
                             result == 39991 ? "PhlySynth: random sound" : "PhlySynth: varied sound");

        return true;
    }

    if (result >= 40000 && result < 40000 + (int) synthPresets().size())
    {
        applySynthPreset (track, result - 40000);
        return true;
    }

    return false;
}

void MainComponent::applySynthPatch (int track, const std::string& text, const juce::String& done)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    // One undo step; the engine hears it on its next block.
    const auto& t = tracks[(std::size_t) track];
    undo_.execute (std::make_unique<model::SetTrackPluginState> (t.id, text), session_.project);
    synthControlsFor (t).store (decodeSynth (text));
    refreshDetailPanel();
    statusText_ = done;

    if (saveSession())
        updateStatus();
}

SidechainControls& MainComponent::sidechainControlsFor (const model::Insert& insert)
{
    auto& slot = sidechainControls_[insert.id];

    if (slot == nullptr)
        slot = std::make_unique<SidechainControls>();

    slot->store (decodeSidechain (insert.state));
    return *slot;
}

void MainComponent::detailInsertAutomate (int insertIndex, int param)
{
    const auto* track = detailTrack();

    if (track == nullptr || insertIndex < 0 || insertIndex >= (int) track->inserts.size())
        return;

    const auto& insert = track->inserts[(std::size_t) insertIndex];
    const auto* type = phlyTypeFor (insert.key);

    // Only PhreeDaw devices have lanes addressed by a parameter id; a VST3's
    // own editor has no knobs on the card.
    if (type == nullptr || param < 0 || param >= (int) type->params.size())
        return;

    const auto lane = "insert:" + std::to_string (insert.id) + ":"
                    + type->params[(std::size_t) param].id.toStdString();
    arrangementView_.setAutomationShown (track->id, lane);
    statusText_ = TRANS ("automation: showing {lane} on {track}")
                      .replace ("{lane}", automationLabelFor (track->id, lane))
                      .replace ("{track}", juce::String (track->name));
    updateStatus();
}

void MainComponent::showMasterMenu()
{
    const auto& master = session_.project.masterTrack();
    const auto shown = arrangementView_.automationShown (model::masterTrackId);

    juce::PopupMenu automation;
    automation.addItem (400, TRANS ("Show volume"), true, shown == "volume");
    automation.addItem (402, TRANS ("Hide automation"), ! shown.empty());

    std::vector<std::string> paramLanes;
    addInsertLaneMenus (automation, master, shown, paramLanes);

    automation.addSeparator();
    automation.addItem (403, TRANS ("Clear automation"), ! master.automationLanes.empty());

    juce::PopupMenu menu;
    menu.addSectionHeader (TRANS ("Master"));
    menu.addSubMenu (TRANS ("Automation"), automation);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, paramLanes] (int result)
    {
        if (result >= 6000 && result - 6000 < (int) paramLanes.size())
        {
            arrangementView_.setAutomationShown (model::masterTrackId,
                                                 paramLanes[(std::size_t) (result - 6000)]);
            return;
        }

        if (result == 400 || result == 402)
        {
            arrangementView_.setAutomationShown (model::masterTrackId, result == 400 ? "volume" : "");
            return;
        }

        if (result == 403)
        {
            std::vector<std::unique_ptr<model::Command>> steps;

            for (const auto& lane : session_.project.masterTrack().automationLanes)
                steps.push_back (std::make_unique<model::RemoveAutomationLane> (model::masterTrackId, lane.id));

            applyTrackEdit (std::make_unique<model::CommandGroup> ("ClearAutomation", std::move (steps)),
                            TRANS ("master: automation cleared"));
        }
    });
}

void MainComponent::addInsertLaneMenus (juce::PopupMenu& automation, const model::Track& t,
                                        const std::string& shown, std::vector<std::string>& paramLanes)
{
    for (const auto& insert : t.inserts)
    {
        if (const auto* type = phlyTypeFor (insert.key))
        {
            juce::PopupMenu sub;

            for (const auto& p : type->params)
            {
                const auto key = "insert:" + std::to_string (insert.id) + ":" + p.id.toStdString();
                sub.addItem (6000 + (int) paramLanes.size(), p.name, true, shown == key);
                paramLanes.push_back (key);
            }

            automation.addSubMenu (type->displayName, sub);
            continue;
        }

        if (! isPluginInstrumentKey (insert.key))
            continue;

        // Hosted VST3 effect (ADR 0072). Never create a host from a menu:
        // doing so while the player is attached would pull it from under
        // the audio thread.
        juce::PopupMenu sub;
        auto* host = pluginRack_.hostIfPresent (PluginRack::insertSlot (insert.id));

        if (host == nullptr)
        {
            sub.addItem (-1, TRANS ("(loads when the track plays)"), false);
        }
        else if (host->parameters().empty())
        {
            sub.addItem (-1, TRANS ("(no parameters)"), false);
        }
        else
        {
            for (const auto& p : host->parameters())
            {
                const auto key = "insert:" + std::to_string (insert.id) + ":"
                               + std::to_string (p.index);
                sub.addItem (6000 + (int) paramLanes.size(), juce::String (p.name),
                             true, shown == key);
                paramLanes.push_back (key);
            }
        }

        automation.addSubMenu (pluginRack_.displayName (insert.key), sub);
    }
}

void MainComponent::detailInsertParam (int insertIndex, int param, float value, bool gestureEnd)
{
    const auto* track = detailTrack();

    if (track == nullptr || insertIndex < 0 || insertIndex >= (int) track->inserts.size())
        return;

    setInsertParam (*track, (std::size_t) insertIndex, param, value, gestureEnd);
}

void MainComponent::setInsertParam (const model::Track& track, std::size_t insertIndex,
                                    int param, float value, bool gestureEnd)
{
    const auto insert = track.inserts[insertIndex];

    if (insert.key == sidechainKey)
    {
        if (param < 0 || param >= (int) SidechainParam::count)
            return;

        auto settings = decodeSidechain (insert.state);
        setSidechainValue (settings, (SidechainParam) param, value);
        sidechainControlsFor (insert).store (settings);   // live

        if (! gestureEnd)
            return;

        auto next = track.inserts;
        next[insertIndex].state = encodeSidechain (settings);

        // The source is wiring (the graph gets a tap): rebuild. Knobs are not.
        if (param == (int) SidechainParam::source)
        {
            applyTrackEdit (std::make_unique<model::SetTrackInserts> (track.id, std::move (next)),
                            settings.source == 0 ? juce::String ("sidechain: off")
                                                 : "sidechain: from track " + juce::String (settings.source));
            return;
        }

        undo_.execute (std::make_unique<model::SetTrackInserts> (track.id, std::move (next)),
                       session_.project);

        if (saveSession())
            updateStatus();

        return;
    }
    auto* module = phlyRack_.moduleFor (insert);

    if (module == nullptr || param < 0 || param >= module->getNumParams())
        return;

    // Live: an atomic store the audio thread picks up (Module smooths it).
    module->setParam (param, value);

    // Push the live values into the visible controls now: the model text is
    // only written at the end of the gesture, so waiting for it would leave
    // the card's curve and the large editor a gesture behind.
    {
        std::vector<float> live;
        live.reserve ((std::size_t) module->getNumParams());

        for (int i = 0; i < module->getNumParams(); ++i)
            live.push_back (module->getBaseParam (i));

        if (const auto* shown = detailTrack();
            shown != nullptr && shown->id == track.id && insertIndex < shown->inserts.size())
            detailPanel_.setInsertValues ((int) insertIndex, live);

        if (eq8Editor_ != nullptr && eq8TrackId_ == track.id
            && insertIndex < track.inserts.size() && track.inserts[insertIndex].id == eq8InsertId_)
            eq8Editor_->setValues (live);
    }

    if (! gestureEnd)
        return;

    // One undo step per gesture. Only the state text changes, so the engine
    // is not rebuilt: the module already plays the new value.
    auto next = track.inserts;

    // The module reports its resolved absolute IR path; the model keeps the
    // path as the project stored it (usually relative, ADR 0103).
    const auto previousIr = insertIrPath (next[(std::size_t) insertIndex]);
    next[(std::size_t) insertIndex].state = encodePhlyState (*module);

    if (previousIr.isNotEmpty())
        next[(std::size_t) insertIndex].state = stateWithIrPath (
            next[(std::size_t) insertIndex].state, previousIr);

    phlyRack_.markApplied (insert.id, next[insertIndex].state);

    const auto& desc = module->getType().params[(std::size_t) param];
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackInserts> (track.id, std::move (next)),
                   session_.project);

    if (undo_.depth() == depth)
        return;

    statusText_ = phlyDisplayName (insert.key) + "  " + desc.name + "  "
                + (desc.textFromValue ? desc.textFromValue (module->getBaseParam (param))
                                      : juce::String (module->getBaseParam (param), 2));

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::detailInsertAction (int insertIndex, int action)
{
    const auto* track = detailTrack();

    if (track == nullptr || insertIndex < 0 || insertIndex >= (int) track->inserts.size())
        return;

    const auto trackId = track->id;
    const auto& chain = track->inserts;
    const auto at = (std::size_t) insertIndex;
    const auto insertName = pluginRack_.displayName (chain[at].key);

    if (action == 1)
    {
        // Built-in EQ8 has its own in-app editor (ADR 0066); a plugin opens
        // its own window through the host.
        if (const auto* type = phlyTypeFor (chain[at].key);
            type != nullptr && type->typeId == "eq8")
        {
            openEq8Editor (trackId, chain[at].id);
            return;
        }

        if (! pluginRack_.showEditor (PluginRack::insertSlot (chain[at].id)))
        {
            statusText_ = TRANS ("insert: no editor (bypassed, or the effect did not load)");
            updateStatus();
        }

        return;
    }

    auto next = chain;
    juce::String done;

    if (action == 2)
    {
        next[at].bypass = ! next[at].bypass;
        done = TRANS ("insert: {name} {state}")
                   .replace ("{name}", insertName)
                   .replace ("{state}", next[at].bypass ? TRANS ("bypassed") : TRANS ("enabled"));
    }
    else if (action == 3)
    {
        if (at == 0)
            return;

        std::swap (next[at], next[at - 1]);
        done = TRANS ("insert: reordered {name}").replace ("{name}", insertName);
    }
    else if (action == 4)
    {
        if (at + 1 >= next.size())
            return;

        std::swap (next[at], next[at + 1]);
        done = TRANS ("insert: reordered {name}").replace ("{name}", insertName);
    }
    else if (action == 5)
    {
        next.erase (next.begin() + (std::ptrdiff_t) at);
        done = TRANS ("insert: removed {name}").replace ("{name}", insertName);
    }
    else
    {
        return;
    }

    applyTrackEdit (std::make_unique<model::SetTrackInserts> (trackId, std::move (next)), done);
}

void MainComponent::openEq8Editor (model::TrackId trackId, model::InsertId insertId)
{
    eq8TrackId_ = trackId;
    eq8InsertId_ = insertId;

    if (eq8Window_ == nullptr)
    {
        auto editor = std::make_unique<Eq8Editor>();
        eq8Editor_ = editor.get();

        // The window outlives selection and chain changes, so the edit is
        // addressed by identity, never by the current insert index.
        editor->onParam = [this] (int param, float value, bool gestureEnd)
        {
            for (const auto& track : session_.project.tracks())
                if (track.id == eq8TrackId_)
                    for (std::size_t i = 0; i < track.inserts.size(); ++i)
                        if (track.inserts[i].id == eq8InsertId_)
                        {
                            setInsertParam (track, i, param, value, gestureEnd);
                            return;
                        }
        };

        eq8Window_ = std::make_unique<InAppWindow> ("EQ8", std::move (editor),
                                                    [this] { updatePanelScrim(); });
        addAndMakeVisible (*eq8Window_);
        centreInAppWindow (*eq8Window_, getLocalBounds());
    }

    syncEq8Editor();
    eq8Window_->setVisible (true);
    eq8Window_->toFront (true);
    updatePanelScrim();
}

void MainComponent::syncEq8Editor()
{
    if (eq8Window_ == nullptr || eq8Editor_ == nullptr)
        return;

    for (const auto& track : session_.project.tracks())
        if (track.id == eq8TrackId_)
            for (const auto& insert : track.inserts)
                if (insert.id == eq8InsertId_)
                {
                    if (const auto* type = phlyTypeFor (insert.key); type != nullptr)
                        eq8Editor_->setValues (phlyValues (*type, insert.state));

                    return;
                }

    // The insert was removed: the editor would show a device that is gone.
    eq8Window_->setVisible (false);
}

void MainComponent::toggleStripDevice (model::TrackId trackId, model::StripSlot slot, bool on)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    auto strip = track->strip;

    if (strip.device (slot).on == on)
        return;

    strip.device (slot).on = on;

    applyTrackEdit (std::make_unique<model::SetTrackStrip> (trackId, std::move (strip)),
                    (slot == model::StripSlot::eq ? TRANS ("strip: EQ {state}")
                                                  : TRANS ("strip: dynamics {state}"))
                        .replace ("{state}", on ? TRANS ("on") : TRANS ("off")));
    syncStripEditor();
}

void MainComponent::setStripParam (model::TrackId trackId, model::StripSlot slot,
                                   int param, float value, bool gestureEnd)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    auto* module = phlyRack_.moduleFor (trackId, slot, track->strip.device (slot));

    if (module == nullptr || param < 0 || param >= module->getNumParams())
        return;

    // Live: an atomic store the audio thread picks up (Module smooths it).
    module->setParam (param, value);

    // Push the live values into the open card now: the model text is only
    // written at the end of the gesture.
    if (stripCard_ != nullptr && stripTrackId_ == trackId && stripSlot_ == slot)
    {
        std::vector<float> live;
        live.reserve ((std::size_t) module->getNumParams());

        for (int i = 0; i < module->getNumParams(); ++i)
            live.push_back (module->getBaseParam (i));

        stripCard_->setValues (live);
    }

    if (! gestureEnd)
        return;

    // One undo step per gesture. Only the state text changes, so the engine
    // is not rebuilt: the module already plays the new value.
    auto strip = track->strip;
    auto& device = strip.device (slot);
    device.state = encodePhlyState (*module);
    phlyRack_.markApplied (trackId, slot, device.state);

    const auto& desc = module->getType().params[(std::size_t) param];
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackStrip> (trackId, std::move (strip)),
                   session_.project);

    if (undo_.depth() == depth)
        return;

    const auto key = phlyKey (slot == model::StripSlot::eq ? "eq3" : "comp");
    statusText_ = phlyDisplayName (key) + "  " + desc.name + "  "
                + (desc.textFromValue ? desc.textFromValue (module->getBaseParam (param))
                                      : juce::String (module->getBaseParam (param), 2));

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::openStripEditor (model::TrackId trackId, model::StripSlot slot)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    stripTrackId_ = trackId;
    stripSlot_ = slot;

    const auto key = phlyKey (slot == model::StripSlot::eq ? "eq3" : "comp");
    const auto* type = phlyTypeFor (key);
    const auto& device = track->strip.device (slot);

    auto card = std::make_unique<DeviceCard> (phlyDisplayName (key), type, false,
                                              ! device.on, false, false);
    stripCard_ = card.get();

    card->onBypass = [this]
    {
        if (const auto* shown = session_.project.findTrack (stripTrackId_))
            toggleStripDevice (stripTrackId_, stripSlot_,
                               ! shown->strip.device (stripSlot_).on);
    };

    card->onParam = [this] (int param, float value, bool gestureEnd)
    {
        setStripParam (stripTrackId_, stripSlot_, param, value, gestureEnd);
    };

    card->onRemove = [this]
    {
        if (stripWindow_ != nullptr)
            stripWindow_->setVisible (false);

        updatePanelScrim();
    };

    const int body = std::max (DeviceCard::cellHeight, 128);
    card->setSize (card->widthFor (body), body + DeviceCard::titleHeight);

    // One window, rebuilt for the slot that was opened: EQ and COMP are
    // different cards, and a stale card must never edit the other device.
    stripWindow_ = std::make_unique<InAppWindow> (
        juce::String (track->name) + "  ·  " + phlyDisplayName (key), std::move (card),
        [this] { updatePanelScrim(); });
    addAndMakeVisible (*stripWindow_);
    centreInAppWindow (*stripWindow_, getLocalBounds());

    syncStripEditor();
    stripWindow_->setVisible (true);
    stripWindow_->toFront (true);
    updatePanelScrim();
}

void MainComponent::syncStripEditor()
{
    if (stripWindow_ == nullptr || stripCard_ == nullptr)
        return;

    const auto* track = session_.project.findTrack (stripTrackId_);

    if (track == nullptr)
    {
        stripWindow_->setVisible (false);
        return;
    }

    const auto& device = track->strip.device (stripSlot_);
    const auto key = phlyKey (stripSlot_ == model::StripSlot::eq ? "eq3" : "comp");

    stripCard_->setBypass (! device.on);

    if (const auto* type = phlyTypeFor (key); type != nullptr)
        stripCard_->setValues (phlyValues (*type, device.state));
}

void MainComponent::refreshViewChrome()
{
    const bool mixer = view_ == View::mixer;

    // The arrangement is rescaled and rebuilt when a tempo change is committed
    // (ADR 0036).
    tempoSlider_.setEnabled (true);

    if (mixer)
    {
        panelTitle_.setText (TRANS ("Mixer  ·  {count} tracks"_u)
                                 .replace ("{count}",
                                           juce::String ((int) session_.project.tracks().size())),
                             juce::dontSendNotification);
    }
    else
    {
        const int bars = arrangementLength_ > 0
            ? (int) std::ceil ((double) arrangementLength_ / samplesPerBar())
            : 0;
        const auto tracks = (int) session_.project.normalTrackCount();

        panelTitle_.setText (TRANS ("Arrangement  ·  {bars}  ·  {tracks}"_u)
                                 .replace ("{bars}", bars == 1
                                                        ? TRANS ("1 bar")
                                                        : TRANS ("{count} bars")
                                                              .replace ("{count}", juce::String (bars)))
                                 .replace ("{tracks}", tracks == 1
                                                          ? TRANS ("1 track")
                                                          : TRANS ("{count} tracks")
                                                                .replace ("{count}", juce::String (tracks))),
                             juce::dontSendNotification);
    }

    const auto styleTab = [] (juce::TextButton& button, bool active)
    {
        button.setColour (juce::TextButton::buttonColourId,
                          active ? theme::accent.withAlpha (0.16f) : theme::controlFill);
        button.setColour (juce::TextButton::buttonOnColourId,
                          active ? theme::accent.withAlpha (0.16f) : theme::controlFill);
        button.setColour (juce::TextButton::textColourOffId,
                          active ? theme::accentBright : theme::textMuted);
        button.setColour (juce::TextButton::textColourOnId,
                          active ? theme::accentBright : theme::textMuted);
    };

    styleTab (arrangementTab_, view_ == View::arrangement);
    styleTab (mixerTab_, mixer);
    panelTitle_.setVisible (true);
    arrangementView_.setVisible (view_ == View::arrangement);
    browserButton_.setVisible (false);
    detailButton_.setVisible (false);
    browser_.setVisible (view_ == View::arrangement && browserVisible_);
    mixerPanel_.setVisible (mixer);

    if (mixer)
        refreshMixer();

    refreshTransport();
    refreshDetailPanel();
}

void MainComponent::seekArrangement (std::int64_t sample)
{
    if (arrangement_ == nullptr)
        return;

    // The timeline is a child component; return keyboard focus to the window
    // so SPACE keeps working after clicking the ruler.
    grabKeyboardFocus();
    playOrigin_ = sample;
    playOriginIsClip_ = false;
    arrangement_->requestSeek (sample);
    arrangementView_.setPlayhead (sample);
    refreshPositionLabel();
}

void MainComponent::applyArrangementEdit (model::ClipId clipId, int track,
                                          model::Placement placement)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto& tracks = session_.project.tracks();
    const auto currentTrack = session_.project.trackOf (clipId);

    if (track >= 0 && track < (int) tracks.size() && currentTrack.has_value()
        && tracks[(std::size_t) track].id != *currentTrack)
    {
        moveClipToTrack (clipId, track, placement);
        return;
    }

    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->placement == placement)
        return;

    const auto oldPlacement = clip->placement;

    // The drag lands where it was dropped: whatever sits under the new span
    // steps aside (trimmed, split or removed) in this same undo step.
    const auto& editTracks = session_.project.tracks();
    const auto clipTrack = session_.project.trackOf (clipId);
    int targetIndex = -1;

    for (int i = 0; i < (int) editTracks.size(); ++i)
        if (clipTrack.has_value() && editTracks[(std::size_t) i].id == *clipTrack)
            targetIndex = i;

    undo_.execute (makePlacementReplacing (session_.project, clipId, targetIndex, placement),
                   session_.project);

    const auto* updated = session_.project.findClip (clipId);

    if (updated == nullptr || updated->placement != placement)
    {
        statusText_ = TRANS ("arrangement: clip could not be placed there");
        updateStatus();
        arrangementView_.setPlayhead (arrangement_->positionSamples());
        return;
    }

    refreshClips();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    // Classify by which edge moved: a left trim changes the start but keeps
    // the end; a right trim keeps the start. A move keeps the length (even
    // when a 1-sample alignment nudge shifts the start).
    const bool sameLength = oldPlacement.length == updated->placement.length;
    const bool sameStart = oldPlacement.start == updated->placement.start;
    const bool sameEnd = oldPlacement.start + oldPlacement.length
                       == updated->placement.start + updated->placement.length;

    if (sameLength && ! sameStart)
        statusText_ = TRANS ("arrangement: clip moved");
    else if (sameStart || sameEnd)
        statusText_ = TRANS ("arrangement: clip trimmed");
    else
        statusText_ = TRANS ("arrangement: clip moved and trimmed");

    if (! saveSession())
    {
        grabKeyboardFocus();
        return;
    }

    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::moveClipToTrack (model::ClipId clipId, int track,
                                     model::Placement placement)
{
    const auto& tracks = session_.project.tracks();
    const auto* clip = session_.project.findClip (clipId);
    const auto sourceId = session_.project.trackOf (clipId);

    if (clip == nullptr || ! sourceId.has_value()
        || track < 0 || track >= (int) tracks.size())
        return;

    const auto& target = tracks[(std::size_t) track];

    if (target.kind == model::TrackKind::normal
        && (clip->content.kind == model::ContentKind::Audio) != target.audioTrack)
    {
        statusText_ = clip->content.kind == model::ContentKind::Audio
                          ? TRANS ("arrangement: audio clips go on an audio track")
                          : TRANS ("arrangement: MIDI clips go on a MIDI track");
        updateStatus();
        refreshArrangement();
        return;
    }

    // Crossing lanes clears the target span too: the drop overwrites what it
    // lands on instead of being refused.
    undo_.execute (makePlacementReplacing (session_.project, clipId, track, placement),
                   session_.project);

    if (session_.project.trackOf (clipId) != target.id)
    {
        statusText_ = TRANS ("arrangement: clip could not be moved there");
        updateStatus();
        return;
    }

    refreshClips();

    if (arrangement_ == nullptr)
        return;

    statusText_ = TRANS ("arrangement: clip moved to {track}")
                      .replace ("{track}", juce::String (target.name));
    refreshPianoRoll();

    if (! saveSession())
    {
        grabKeyboardFocus();
        return;
    }

    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::createClipAt (int track, std::int64_t start)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return;

    if (tracks[(std::size_t) track].audioTrack)
    {
        statusText_ = TRANS ("arrangement: an audio track takes audio files; notes go on a MIDI track");
        updateStatus();
        return;
    }

    const auto barStart = std::max<std::int64_t> (0, start);
    const auto length = std::max<std::int64_t> (
        1, (std::int64_t) std::llround (samplesPerBar()));
    const auto trackId = tracks[(std::size_t) track].id;

    if (! session_.project.canPlace (trackId, barStart, length))
    {
        statusText_ = TRANS ("arrangement: no room for a new clip at that bar");
        updateStatus();
        return;
    }

    // A drawn clip gets its own empty one-bar pattern, so writing notes into
    // it never edits another clip (ADR 0024). Pattern + clip are one undo step.
    const auto meter = session_.project.timeSignature();

    model::Pattern pattern;
    pattern.id = nextPatternId (session_.project);
    pattern.lengthBeats = (double) meter.numerator * 4.0 / (double) meter.denominator;

    model::Clip newClip;
    newClip.id = nextClipId (session_.project);
    newClip.content = { model::ContentKind::Pattern, pattern.id };
    newClip.placement = { barStart, length };
    const std::optional<model::Clip> clip = newClip;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddPattern> (pattern));
    steps.push_back (std::make_unique<model::AddClip> (trackId, newClip));
    undo_.execute (std::make_unique<model::CommandGroup> ("NewClip", std::move (steps)),
                   session_.project);

    if (session_.project.findClip (clip->id) == nullptr)
    {
        statusText_ = TRANS ("arrangement: the clip could not be added there");
        updateStatus();
        return;
    }

    refreshClips();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    arrangementView_.selectClip (clip->id);
    openPianoRoll (clip->id);

    const auto bar = samplesPerBar() > 0.0
        ? (int) std::llround ((double) barStart / samplesPerBar()) + 1
        : 1;
    statusText_ = TRANS ("arrangement: clip created at BAR {bar}")
                      .replace ("{bar}", juce::String (bar).paddedLeft ('0', 3));

    // A clip on a track with no instrument plays nothing, and nothing says so.
    if (const auto* created = session_.project.findTrack (trackId);
        created != nullptr && created->instrument.empty())
        statusText_ += "  ·  "_u
                    + TRANS ("no sound yet: drag an instrument from the browser onto this track");

    if (! saveSession())
    {
        grabKeyboardFocus();
        return;
    }

    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::showTrackMenu (int track)
{
    const auto& tracks = session_.project.tracks();

    if ((view_ != View::arrangement && view_ != View::mixer)
        || track < 0 || track >= (int) tracks.size())
        return;

    setMasterSelected (false);
    lastTrack_ = track;

    const bool isNormal = tracks[(std::size_t) track].kind == model::TrackKind::normal;

    const auto current = tracks[(std::size_t) track].instrument;

    juce::PopupMenu menu;
    menu.addSectionHeader (juce::String (tracks[(std::size_t) track].name)
                           + (isNormal ? "  ·  Instrument"_u : "  ·  Bus"_u));

    // A group/return is a summing point: it has no instrument to choose
    // (ADR 0047). Inserts, automation, rename and delete still apply.
    const auto plugins = pluginRack_.instruments();

    if (isNormal && ! tracks[(std::size_t) track].audioTrack)
    {
        // What plays on a track is picked from the browser; here it only goes.
        menu.addItem (100, TRANS ("Remove instrument"), ! current.empty());

        // PhlySynth factory presets (ADR 0070); also on the card's title bar.
        if (isSynthInstrumentKey (current))
            menu.addSubMenu (TRANS ("PhlySynth preset"), synthPresetMenu());

        menu.addItem (302, TRANS ("Open instrument editor"), isPluginInstrumentKey (current));
        menu.addItem (303, TRANS ("Import MIDI or audio file..."));
        menu.addItem (304, TRANS ("Restart instrument"), isPluginInstrumentKey (current));
    }

    // Track insert chain (ADR 0041). Effects are hosted in their own process
    // like instruments; the bridge carries the track signal in, and the node's
    // latency (bridge + plugin) goes into the graph's PDC.
    const auto& chain = tracks[(std::size_t) track].inserts;
    const auto insertEffects = pluginRack_.effects();
    std::vector<model::InsertId> insertIds;
    juce::PopupMenu insertsMenu;
    insertsMenu.addSectionHeader (TRANS ("INSERTS  {count}")
                                      .replace ("{count}", juce::String ((int) chain.size())));

    for (std::size_t i = 0; i < chain.size(); ++i)
    {
        const auto& insert = chain[i];
        insertIds.push_back (insert.id);

        juce::PopupMenu one;
        one.addItem (20000 + (int) i * 10 + 1, TRANS ("Open editor"),
                    isPluginInstrumentKey (insert.key));
        one.addItem (20000 + (int) i * 10 + 2, insert.bypass ? TRANS ("Enable") : TRANS ("Bypass"));
        one.addItem (20000 + (int) i * 10 + 3, TRANS ("Move up"), i > 0);
        one.addItem (20000 + (int) i * 10 + 4, TRANS ("Move down"), i + 1 < chain.size());
        one.addItem (20000 + (int) i * 10 + 6, TRANS ("Restart effect"),
                    isPluginInstrumentKey (insert.key));

        // Convolve can host a user impulse response. The path lives in the
        // insert state ("ir=...") so the project carries it; the menu only
        // chooses it, the actual load happens in the rebuild's prepare().
        if (const auto* type = phlyTypeFor (insert.key);
            type != nullptr && type->typeId == "convolve")
        {
            const auto irPath = insertIrPath (insert);

            one.addSeparator();
            one.addItem (-1, TRANS ("IR: {name}")
                                    .replace ("{name}", irPath.isNotEmpty()
                                                             ? juce::File (irPath).getFileName()
                                                             : juce::String ("STUDIO ROOM")),
                         false);
            one.addItem (20000 + (int) i * 10 + 7, TRANS ("Load IR..."));
            one.addItem (20000 + (int) i * 10 + 8, TRANS ("Clear IR"), irPath.isNotEmpty());
        }

        one.addSeparator();
        one.addItem (20000 + (int) i * 10 + 5, TRANS ("Remove"));

        insertsMenu.addSubMenu (juce::String ((int) i + 1) + ".  "_u
                                    + pluginRack_.displayName (insert.key)
                                    + (insert.bypass ? TRANS ("  (bypassed)") : juce::String()),
                                one);
    }

    if (chain.empty())
        insertsMenu.addItem (-1, TRANS ("(no effects on this track)"), false);

    insertsMenu.addSeparator();
    juce::PopupMenu addEffect;

    for (std::size_t i = 0; i < insertEffects.size(); ++i)
        addEffect.addItem (30000 + (int) i, insertEffects[i].name, true);

    if (insertEffects.empty())
        addEffect.addItem (-1, TRANS ("(none scanned yet)"), false);

    juce::PopupMenu addDevice;
    const auto& devices = phlyDeviceTypes();

    for (std::size_t i = 0; i < devices.size(); ++i)
        addDevice.addItem (31000 + (int) i, devices[i].displayName, true);

    addDevice.addItem (31000 + (int) devices.size(), "SIDECHAIN", true);

    insertsMenu.addSubMenu (TRANS ("Add PhreeDaw device"), addDevice);
    insertsMenu.addSubMenu (TRANS ("Add VST3 effect"), addEffect);
    insertsMenu.addItem (30500, TRANS ("Vocal chain  (De-esser, Comp, EQ)"));
    insertsMenu.addItem (30400, TRANS ("Scan VST3 folders"));
    menu.addSubMenu (TRANS ("Inserts  {count}").replace ("{count}", juce::String ((int) chain.size())),
                      insertsMenu);

    // Automation (ADR 0034): which envelope the lane shows and edits.
    const auto shown = arrangementView_.automationShown (tracks[(std::size_t) track].id);
    juce::PopupMenu automation;
    automation.addItem (400, TRANS ("Show volume"), true, shown == "volume");
    automation.addItem (401, TRANS ("Show pan"), true, shown == "pan");
    automation.addItem (402, TRANS ("Hide automation"), ! shown.empty());

    // Device parameters (ADR 0057): one submenu per device.
    std::vector<std::string> paramLanes;
    {
        const auto& t = tracks[(std::size_t) track];

        const auto addDeviceLanes = [&] (const juce::String& title, const phly::core::ModuleType& type,
                                    const std::string& prefix)
        {
            juce::PopupMenu sub;

            for (const auto& p : type.params)
            {
                const auto key = prefix + p.id.toStdString();
                sub.addItem (6000 + (int) paramLanes.size(), p.name, true, shown == key);
                paramLanes.push_back (key);
            }

            automation.addSubMenu (title, sub);
        };

        if (isSampleInstrumentKey (t.instrument))
            addDeviceLanes ("Sampler", samplerDeviceType(), "sampler:");

        // The track's own hosted VST3 instrument (ADR 0073). Same rule as the
        // effect submenus below: a menu never creates a host.
        if (isPluginInstrumentKey (t.instrument))
        {
            juce::PopupMenu sub;
            auto* host = pluginRack_.hostIfPresent (t.id);

            if (host == nullptr)
            {
                sub.addItem (-1, TRANS ("(loads when the track plays)"), false);
            }
            else if (host->parameters().empty())
            {
                sub.addItem (-1, TRANS ("(no parameters)"), false);
            }
            else
            {
                for (const auto& p : host->parameters())
                {
                    const auto key = "plugin:" + std::to_string (p.index);
                    sub.addItem (6000 + (int) paramLanes.size(), juce::String (p.name),
                                 true, shown == key);
                    paramLanes.push_back (key);
                }
            }

            automation.addSubMenu (pluginRack_.displayName (t.instrument), sub);
        }

        addInsertLaneMenus (automation, t, shown, paramLanes);
    }
    automation.addSeparator();
    automation.addItem (403, TRANS ("Clear automation"),
                        ! tracks[(std::size_t) track].automationLanes.empty());

    // MIDI CC automation (ADR 0083): learn a controller onto a lane, then ride
    // it live; with write on, the ride becomes one undoable automation pass.
    const auto& bindings = tracks[(std::size_t) track].midiCCBindings;
    const auto trackId = tracks[(std::size_t) track].id;
    juce::PopupMenu midiCC;

    for (const auto& binding : bindings)
        midiCC.addItem (-1, TRANS ("CC {controller}  ->  {lane}")
                                 .replace ("{controller}", juce::String (binding.controller))
                                 .replace ("{lane}", automationLabelFor (trackId, binding.parameter)),
                         false);

    if (! bindings.empty())
        midiCC.addSeparator();

    midiCC.addItem (410, TRANS ("Learn volume"));
    midiCC.addItem (411, TRANS ("Learn pan"));
    midiCC.addItem (412, shown.empty()
                           ? TRANS ("Learn shown lane  (nothing shown)")
                           : TRANS ("Learn shown lane  ({lane})")
                                 .replace ("{lane}", automationLabelFor (trackId, shown)),
                    ! shown.empty());
    midiCC.addItem (413, TRANS ("Write CC automation"), true, ccWrite_);
    midiCC.addItem (414, TRANS ("Clear CC bindings"), ! bindings.empty());
    automation.addSubMenu (TRANS ("MIDI CC"), midiCC);

    menu.addSubMenu (TRANS ("Automation"), automation);

    // Track freeze (ADR 0125): the live chain is rendered to a file and the
    // file plays instead; unfreezing brings the chain back untouched.
    if (isNormal)
    {
        menu.addSeparator();

        if (tracks[(std::size_t) track].freeze.has_value())
            menu.addItem (207, TRANS ("Unfreeze Track"));
        else
            menu.addItem (206, TRANS ("Freeze Track"), freezeJob_ == nullptr);
    }

    menu.addSeparator();
    menu.addItem (205, TRANS ("Rename  (double-click the name)"));
    menu.addItem (200, TRANS ("Delete track"),
                  tracks[(std::size_t) track].kind != model::TrackKind::normal
                      || session_.project.normalTrackCount() > 1);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, trackId, plugins, insertEffects, insertIds, paramLanes, shown] (int result)
    {
        if (result >= 6000 && result - 6000 < (int) paramLanes.size())
        {
            arrangementView_.setAutomationShown (trackId, paramLanes[(std::size_t) (result - 6000)]);
            return;
        }

        // Resolve the index again: the project may have changed while the
        // menu was open.
        const auto& now = session_.project.tracks();
        int index = -1;

        for (std::size_t i = 0; i < now.size(); ++i)
            if (now[i].id == trackId)
                index = (int) i;

        if (result == 0 || index < 0)
            return;

        const auto name = juce::String (now[(std::size_t) index].name);

        if (result == 300)
        {
            scanPlugins();
            return;
        }

        if (result == 301)
        {
            addPluginFile (trackId);
            return;
        }

        if (result == 303)
        {
            chooseMidiFile (trackId);
            return;
        }

        if (result == 30400)
        {
            scanPlugins();
            return;
        }

        if (result == 30500)
        {
            addVocalChain (trackId);
            return;
        }

        // One insert's submenu: editor / bypass / move / remove.
        if (result >= 20000 && result - 20000 < (int) insertIds.size() * 10)
        {
            const auto slot = (std::size_t) (result - 20000) / 10;
            const int action = (result - 20000) % 10;
            const auto insertId = insertIds[slot];
            const auto& chainNow = now[(std::size_t) index].inserts;
            int at = -1;

            for (std::size_t i = 0; i < chainNow.size(); ++i)
                if (chainNow[i].id == insertId)
                    at = (int) i;

            if (at < 0)
                return;

            if (action == 1)
            {
                if (! pluginRack_.showEditor (PluginRack::insertSlot (insertId)))
                {
                    statusText_ = TRANS ("insert: no editor (bypassed, or the effect did not load)");
                    updateStatus();
                }

                return;
            }

            if (action == 6)
            {
                // Same deferred restart as a track instrument: the old player
                // (and its node over this host) must be gone first.
                pendingPluginRestart_ = PluginRack::insertSlot (insertId);
                rebuildArrangement();
                grabKeyboardFocus();

                if (arrangement_ != nullptr)
                {
                    statusText_ = TRANS ("insert: restarted {device}")
                                      .replace ("{device}",
                                                pluginRack_.displayName (chainNow[(std::size_t) at].key));
                    updateStatus();
                }

                return;
            }

            // Convolve impulse response: the menu and the device card share
            // these two commands (ADR 0103).
            if (action == 7)
            {
                chooseConvolutionIr (insertId);
                return;
            }

            if (action == 8)
            {
                clearConvolutionIr (insertId);
                return;
            }

            auto next = chainNow;
            const auto insertName = pluginRack_.displayName (chainNow[(std::size_t) at].key);

            if (action == 2)
                next[(std::size_t) at].bypass = ! next[(std::size_t) at].bypass;
            else if (action == 3)
            {
                if (at == 0)
                    return;

                std::swap (next[(std::size_t) at], next[(std::size_t) at - 1]);
            }
            else if (action == 4)
            {
                if (at + 1 >= (int) next.size())
                    return;

                std::swap (next[(std::size_t) at], next[(std::size_t) at + 1]);
            }
            else if (action == 5)
                next.erase (next.begin() + at);
            else
                return;

            const auto done = action == 2
                ? "insert: " + insertName
                      + (next[(std::size_t) std::min (at, (int) next.size() - 1)].bypass
                             ? " bypassed" : " enabled")
                : action == 5 ? "insert: removed " + insertName
                              : "insert: reordered " + insertName;

            applyTrackEdit (
                std::make_unique<model::SetTrackInserts> (trackId, std::move (next)), done);
            return;
        }

        // Add one of the scanned effect plugins.
        if (result == 31000 + (int) phlyDeviceTypes().size())
        {
            addInsert (trackId, sidechainKey);
            return;
        }

        if (result >= 31000 && result - 31000 < (int) phlyDeviceTypes().size())
        {
            addPhlyInsert (trackId, phlyDeviceTypes()[(std::size_t) (result - 31000)].typeId);
            return;
        }

        if (result >= 30000 && result - 30000 < (int) insertEffects.size())
        {
            const auto& type = insertEffects[(std::size_t) (result - 30000)];
            auto next = now[(std::size_t) index].inserts;

            next.push_back ({ nextInsertId (session_.project),
                             PluginRack::keyFor (type), false, {} });
            applyTrackEdit (
                std::make_unique<model::SetTrackInserts> (trackId, std::move (next)),
                "insert: added " + type.name);
            return;
        }

        if (result >= 400 && result <= 402)
        {
            arrangementView_.setAutomationShown (trackId, result == 400 ? "volume"
                                                        : result == 401 ? "pan" : "");
            return;
        }

        if (result == 403)
        {
            std::vector<std::unique_ptr<model::Command>> steps;

            for (const auto& lane : now[(std::size_t) index].automationLanes)
                steps.push_back (std::make_unique<model::RemoveAutomationLane> (trackId, lane.id));

            applyTrackEdit (std::make_unique<model::CommandGroup> ("ClearAutomation", std::move (steps)),
                            TRANS ("track: {track} automation cleared").replace ("{track}", name));
            return;
        }

        // MIDI CC automation (ADR 0083).
        if (result >= 410 && result <= 414)
        {
            if (result == 410)
                armCCLearn (trackId, "volume");
            else if (result == 411)
                armCCLearn (trackId, "pan");
            else if (result == 412 && ! shown.empty())
                armCCLearn (trackId, shown);
            else if (result == 413)
                setCCWrite (! ccWrite_);
            else if (result == 414)
                clearMidiCC (trackId);

            return;
        }

        if (handleSynthMenuResult (index, result))
            return;

        if (result == 302)
        {
            if (! pluginRack_.showEditor (trackId))
            {
                statusText_ = TRANS ("plugin: no editor (or the plugin did not load)");
                updateStatus();
            }

            return;
        }

        if (result == 304)
        {
            pendingPluginRestart_ = trackId;
            rebuildArrangement();
            grabKeyboardFocus();

            if (arrangement_ != nullptr)
            {
                statusText_ = TRANS ("plugin: restarted {plugin}").replace ("{plugin}", name);
                updateStatus();
            }

            return;
        }

        if (result >= 1000 && result - 1000 < (int) plugins.size())
        {
            const auto& type = plugins[(std::size_t) (result - 1000)];
            applyTrackEdit (instrumentChange (index, PluginRack::keyFor (type)),
                            "track: " + name + " plays " + type.name);
            return;
        }

        if (result == 206)
        {
            freezeTracks ({ trackId });
            return;
        }

        if (result == 207)
        {
            unfreezeTracks ({ trackId });
            return;
        }

        if (result == 205)
        {
            if (view_ == View::mixer)
                mixerPanel_.beginTrackRename (trackId);
            else
                arrangementView_.beginTrackRename (index);

            return;
        }

        if (result == 200)
        {
            applyTrackEdit (makeRemoveTrack (session_.project, index),
                            TRANS ("track: {track} deleted").replace ("{track}", name));
            return;
        }

        const auto& keys = InstrumentBank::keys();
        const std::string key = result == 100 ? std::string()
                                              : keys[(std::size_t) (result - 1)];
        applyTrackEdit (instrumentChange (index, key),
                        "track: " + name + " plays "
                            + (key.empty() ? juce::String ("nothing")
                                           : instrumentLabelText (key)));
    });
}

juce::File MainComponent::pluginListFile() const
{
    return PluginRack::defaultListFile();
}

void MainComponent::scanPlugins()
{
    // Each bundle is probed in a child process on a background thread; the
    // window stays usable and the timer shows progress.
    const bool started = pluginRack_.startScan ([this] (const juce::String& report)
    {
        pluginRack_.saveList (pluginListFile());
        refreshBrowser();
        statusText_ = TRANS ("plugins: {instruments}, {effects} found")
                          .replace ("{instruments}",
                                    juce::String ((int) pluginRack_.instruments().size()) + " "_u
                                        + TRANS ("instruments"))
                          .replace ("{effects}",
                                    juce::String ((int) pluginRack_.effects().size()) + " "_u
                                        + TRANS ("effects"));

        if (report.isNotEmpty())
            statusText_ += "  ·  "_u + report.substring (0, 140);

        updateStatus();
    });

    statusText_ = started ? TRANS ("plugins: scanning VST3 folders...")
                          : TRANS ("plugins: a scan is already running");
    updateStatus();
}

void MainComponent::addPluginFile (model::TrackId trackId)
{
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Choose a VST3 instrument"),
        juce::File ("C:\\Program Files\\Common Files\\VST3"), "*.vst3");

    const auto browseFlags = juce::FileBrowserComponent::openMode
                     | juce::FileBrowserComponent::canSelectFiles
                     | juce::FileBrowserComponent::canSelectDirectories;

    fileChooser_->launchAsync (browseFlags, [this, trackId] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();

        if (file != juce::File())
            usePluginBundle (trackId, file);
    });
}

juce::File MainComponent::browserPlacesFile() const
{
    return appDataDirectory().getChildFile ("browser-places.txt");
}

void MainComponent::refreshBrowser()
{
    browser_.setSuspended (true);
    std::vector<BrowserPanel::Instrument> builtIn, plugins;

    for (const auto& key : InstrumentBank::keys())
        builtIn.push_back ({ instrumentLabelText (key), key });

    for (const auto& type : pluginRack_.instruments())
        plugins.push_back ({ type.name, PluginRack::keyFor (type) });

    browser_.setInstruments (builtIn, plugins);

    std::vector<BrowserPanel::Instrument> devices, pluginEffects;

    for (const auto& type : phlyDeviceTypes())
        devices.push_back ({ type.displayName, phlyKey (type.typeId) });

    devices.push_back ({ "Sidechain", sidechainKey });

    for (const auto& type : pluginRack_.effects())
        pluginEffects.push_back ({ type.name, PluginRack::keyFor (type) });

    browser_.setEffects (devices, pluginEffects);

    juce::Array<juce::File> places;

    for (auto location : { juce::File::userMusicDirectory, juce::File::userDesktopDirectory,
                           juce::File::userDocumentsDirectory })
        places.add (juce::File::getSpecialLocation (location));

    places.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"));

    juce::StringArray extra;
    extra.addLines (browserPlacesFile().loadFileAsString());

    for (const auto& line : extra)
        if (line.trim().isNotEmpty())
            places.addIfNotAlreadyThere (juce::File (line.trim()));

    browser_.setPlaces (places);

    // One entry per genre folder in the shipped pack (ADR 0079).
    juce::Array<juce::File> factoryGenres;
    const auto factoryRoot = factorySamplesDirectory();

    if (factoryRoot.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (
                 factoryRoot, false, "*",
                 juce::File::findDirectories | juce::File::ignoreHiddenFiles))
            factoryGenres.add (entry.getFile());

    factoryGenres.sort();
    browser_.setFactorySamples (factoryGenres);
    browser_.setUserLibrary (userLibraryDirectory());

    auto extensions = audioPool_.extensions();
    browser_.setFileExtensions (extensions);
    browser_.setSuspended (false);
}

void MainComponent::toggleBrowser()
{
    browserVisible_ = ! browserVisible_;
    browser_.setVisible (view_ == View::arrangement && browserVisible_);
    resized();
}

void MainComponent::toggleDetail()
{
    detailVisible_ = ! detailVisible_;
    detailPanel_.setVisible (view_ == View::arrangement && detailVisible_);

    // The corner button points at what it will do: down to fold the strip
    // away, up to bring it back.
    detailToggle_.setOpen (detailVisible_);
    resized();
}

void MainComponent::addBrowserPlace()
{
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Add a folder to the browser"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory));

    fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectDirectories,
                               [this] (const juce::FileChooser& chooser)
    {
        const auto folder = chooser.getResult();

        if (! folder.isDirectory())
            return;

        auto places = browserPlacesFile().loadFileAsString();
        places << folder.getFullPathName() << "\n";

        if (! browserPlacesFile().getParentDirectory().createDirectory()
            || ! browserPlacesFile().replaceWithText (places))
        {
            statusText_ = TRANS ("browser: could not save the folder list (shown for this session)");
            updateStatus();
        }

        auto current = browser_.places();
        current.addIfNotAlreadyThere (folder);
        browser_.setPlaces (current);
    });
}

int MainComponent::browserTargetTrack() const
{
    // The selected clip's track, else the track whose menu was used last.
    if (const auto selected = arrangementView_.selectedClip(); selected != 0)
        if (const auto trackId = session_.project.trackOf (selected))
        {
            const auto& tracks = session_.project.tracks();

            for (std::size_t i = 0; i < tracks.size(); ++i)
                if (tracks[i].id == *trackId)
                    return (int) i;
        }

    return std::clamp (lastTrack_, 0, std::max (0, (int) session_.project.tracks().size() - 1));
}

void MainComponent::createTrackFromDrop (const juce::StringArray& items, std::int64_t start)
{
    if (items.isEmpty())
        return;

    std::string key;
    juce::String label = TRANS ("empty");
    juce::StringArray files;
    juce::String synthPreset;   // a preset dropped under the tracks

    for (const auto& item : items)
    {
        if (item.startsWith ("instrument:") && key.empty())
        {
            key = item.fromFirstOccurrenceOf ("instrument:", false, false).toStdString();
            label = pluginRack_.displayName (key);
        }
        else if (item.startsWith ("synthpreset:") && synthPreset.isEmpty())
        {
            // A preset dragged under the tracks makes a PhlySynth track that
            // plays it; the preset is applied once the track exists.
            synthPreset = item.fromFirstOccurrenceOf ("synthpreset:", false, false);
            key = synthInstrumentKey;
            label = "PhlySynth";
        }
        else if (item.startsWith ("file:"))
        {
            files.add (item.fromFirstOccurrenceOf ("file:", false, false));
        }

        // "effect:" is skipped: an insert needs a track to sit on, and the
        // drop happened where there is none yet.
    }

    if (key.empty() && files.isEmpty())
    {
        statusText_ = TRANS ("drop an instrument or a file under the last track to add one");
        updateStatus();
        return;
    }

    std::vector<model::TrackId> before;

    for (const auto& track : session_.project.tracks())
        before.push_back (track.id);

    // Only audio files and no instrument make an audio track; a MIDI file or
    // an instrument needs a MIDI one (ADR 0109).
    bool audioFile = false;

    for (const auto& file : files)
        if (const auto ext = juce::File (file).getFileExtension().toLowerCase();
            ext != ".mid" && ext != ".midi" && ext != ".vst3")
            audioFile = true;

    const bool makeAudioTrack = key.empty() && audioFile;
    auto command = makeAddTrack (session_.project, key,
                                 makeAudioTrack ? std::string ("Audio") : instrumentLabel (key),
                                 makeAudioTrack);

    if (command == nullptr)
    {
        statusText_ = TRANS ("track: could not add");
        updateStatus();
        return;
    }

    applyTrackEdit (std::move (command), "track: added (" + label + ")");

    // Groups and returns sort after the normal tracks, so the new track is
    // found by id rather than assumed to be last.
    int index = -1;

    for (int i = 0; i < (int) session_.project.tracks().size(); ++i)
        if (std::find (before.begin(), before.end(),
                       session_.project.tracks()[(std::size_t) i].id) == before.end())
        {
            index = i;
            break;
        }

    if (index < 0)
        return;

    lastTrack_ = index;
    selectTrack (index);

    // The files land at the drop point on the track that was just created.
    if (! files.isEmpty())
        importFilesAt (files, index, start, false);

    if (synthPreset.isNotEmpty())
        applySynthPresetNamed (index, synthPreset);
}

void MainComponent::applyBrowserItem (const juce::String& description, int track,
                                      std::int64_t start, bool onLabel)
{
    const auto& tracks = session_.project.tracks();

    if (view_ != View::arrangement || track < 0 || track >= (int) tracks.size())
        return;

    lastTrack_ = track;

    // A factory preset row names its preset (never an index): the device is
    // loaded with that state in one undo step.
    if (description.startsWith ("synthpreset:"))
    {
        const auto preset = description.fromFirstOccurrenceOf ("synthpreset:", false, false);

        // An audio track has no instrument: this one gets its own MIDI track.
        if (tracks[(std::size_t) track].audioTrack)
        {
            createTrackFromDrop ({ description }, start);
            return;
        }

        applySynthPresetNamed (track, preset);
        return;
    }

    if (description.startsWith ("effectpreset:"))
    {
        const auto rest = description.fromFirstOccurrenceOf ("effectpreset:", false, false);
        const auto key = rest.upToFirstOccurrenceOf ("|", false, false);
        const auto presetName = rest.fromFirstOccurrenceOf ("|", false, false);

        // A MIDI effect preset adds the device with those values at the end of
        // the chain: the same path as dropping the effect itself, one undo.
        if (key.startsWith ("midifx:"))
        {
            addMidiFx (track, key.substring (7).toStdString(), presetName);
            return;
        }

        const auto state = effectPresetState (key.toStdString(), presetName);

        if (state.empty())
        {
            statusText_ = TRANS ("effect preset: {preset} is not in {device}")
                              .replace ("{preset}", presetName)
                              .replace ("{device}", key);
            updateStatus();
            return;
        }

        addInsert (tracks[(std::size_t) track].id, key.toStdString(), state);
        return;
    }

    // A MIDI effect sits in the track's chain (ADR 0106/0113).
    if (description.startsWith ("effect:midifx:"))
    {
        addMidiFx (track, description.fromFirstOccurrenceOf ("effect:midifx:", false, false)
                             .toStdString(), {});
        return;
    }

    // An effect dropped anywhere on a track goes to the end of its chain.
    if (description.startsWith ("effect:"))
    {
        const auto key = description.fromFirstOccurrenceOf ("effect:", false, false).toStdString();
        addInsert (tracks[(std::size_t) track].id, key);
        return;
    }

    if (description.startsWith ("instrument:"))
    {
        // An audio track has no instrument: this one gets its own MIDI track.
        if (tracks[(std::size_t) track].audioTrack)
        {
            createTrackFromDrop ({ description }, start);
            return;
        }

        const auto key = description.fromFirstOccurrenceOf ("instrument:", false, false).toStdString();
        const auto name = juce::String (tracks[(std::size_t) track].name);
        auto command = instrumentChange (track, key);

        if (command == nullptr)
        {
            statusText_ = TRANS ("track: {track} already plays that").replace ("{track}", name);
            updateStatus();
            return;
        }

        applyTrackEdit (std::move (command), "track: " + name + " plays "
                                                 + pluginRack_.displayName (key));
        return;
    }

    if (description.startsWith ("file:"))
        importFilesAt ({ description.fromFirstOccurrenceOf ("file:", false, false) },
                       track, start, onLabel);
}

void MainComponent::loadSampleIntoDevice (const juce::File& file)
{
    const auto& tracks = session_.project.tracks();

    // A drum rack takes the file on the selected pad instead of becoming a
    // sampler; DetailPanel already handled a drop right on a pad.
    if (lastTrack_ >= 0 && lastTrack_ < (int) tracks.size()
        && isDrumRackInstrumentKey (tracks[(std::size_t) lastTrack_].instrument))
    {
        setDrumPadSample (drumSelectedPad_, file);
        return;
    }

    if (lastTrack_ >= 0 && lastTrack_ < (int) tracks.size()
        && isMultiSampleInstrumentKey (tracks[(std::size_t) lastTrack_].instrument))
    {
        setDrumPadSample (-1, file);
        return;
    }

    if (lastTrack_ < 0 || lastTrack_ >= (int) tracks.size())
    {
        statusText_ = TRANS ("sampler: select a track first");
        updateStatus();
        return;
    }

    const auto& track = tracks[(std::size_t) lastTrack_];

    if (track.kind != model::TrackKind::normal || track.audioTrack)
    {
        statusText_ = TRANS ("sampler: drop a sample on a MIDI track");
        updateStatus();
        return;
    }

    const auto name = juce::String (track.name);

    if (! file.existsAsFile())
    {
        statusText_ = TRANS ("sampler: {file} is missing").replace ("{file}", file.getFileName());
        updateStatus();
        return;
    }

    const auto path = projectAudioPath (file);
    auto command = instrumentChange (lastTrack_, sampleInstrumentKey (path));

    if (command == nullptr)
    {
        statusText_ = TRANS ("sampler: {track} already plays that").replace ("{track}", name);
        updateStatus();
        return;
    }

    // The device tab shows the sampler that just appeared; the notes written
    // for the track (piano roll or a live MIDI take) play it from then on.
    detailPanel_.setTab (DetailPanel::Tab::device);
    applyTrackEdit (std::move (command),
                    TRANS ("sampler: {file} on {track} - write notes in the piano roll or play KEYS")
                        .replace ("{file}", file.getFileName())
                        .replace ("{track}", name));
}

void MainComponent::applyClipMix (model::ClipId clipId, model::ClipMix mix,
                                  const juce::String& done)
{
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->mix == mix)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetClipMix> (clipId, mix), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("clip: that gain or fade could not be applied");
        updateStatus();
        return;
    }

    // Gain and fades are baked into the player's segments at build time.
    refreshClips();
    statusText_ = done;
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::applyAutomation (model::TrackId trackId, const std::string& parameter,
                                     std::vector<model::AutomationPoint> points)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr)
        return;

    const model::AutomationLane* existing = nullptr;
    model::AutomationId nextId = 1;

    // Lane ids are unique project-wide, the master's lanes included (ADR 0124).
    std::vector<const model::Track*> owners;

    for (const auto& t : session_.project.tracks())
        owners.push_back (&t);

    owners.push_back (&session_.project.masterTrack());

    for (const auto* t : owners)
        for (const auto& lane : t->automationLanes)
        {
            nextId = std::max (nextId, lane.id + 1);

            if (t->id == trackId && lane.parameter == parameter)
                existing = &lane;
        }

    std::unique_ptr<model::Command> command;

    if (points.empty())
    {
        if (existing == nullptr)
            return;

        // No points left: the lane goes and the fader takes over again.
        command = std::make_unique<model::RemoveAutomationLane> (trackId, existing->id);
    }
    else if (existing == nullptr)
    {
        command = std::make_unique<model::AddAutomationLane> (
            trackId, model::AutomationLane { nextId, parameter, std::move (points) });
    }
    else
    {
        command = std::make_unique<model::SetAutomationLane> (
            trackId, model::AutomationLane { existing->id, parameter, std::move (points) });
    }

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("automation: that change could not be applied");
        updateStatus();
        arrangementView_.repaint();
        return;
    }

    // Envelopes are copied into the player's automation node at build time.
    rebuildArrangement();
    statusText_ = TRANS ("automation: {parameter} on {track}")
                      .replace ("{parameter}", parameter)
                      .replace ("{track}", juce::String (track->name));
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

std::unique_ptr<model::Command> MainComponent::soloCommand (model::TrackId id, bool on) const
{
    if (! on || juce::ModifierKeys::getCurrentModifiers().isCommandDown())
        return std::make_unique<model::SetTrackSolo> (id, on);

    std::vector<std::unique_ptr<model::Command>> steps;

    for (const auto& track : session_.project.tracks())
        if (track.solo && track.id != id)
            steps.push_back (std::make_unique<model::SetTrackSolo> (track.id, false));

    steps.push_back (std::make_unique<model::SetTrackSolo> (id, true));
    return std::make_unique<model::CommandGroup> ("Solo", std::move (steps));
}

void MainComponent::setTrackMuteSolo (int trackIndex, bool solo, bool on)
{
    const auto& tracks = session_.project.tracks();

    if (trackIndex < 0 || trackIndex >= (int) tracks.size())
        return;

    const auto& track = tracks[(std::size_t) trackIndex];
    const auto trackId = track.id;
    const auto trackName = juce::String (track.name);

    std::unique_ptr<model::Command> command;

    if (solo)
        command = soloCommand (trackId, on);
    else
        command = std::make_unique<model::SetTrackMute> (trackId, on);

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
        return;

    // Audibility is fader state, not graph topology (ADR 0047): apply it live
    // so a mute or solo during playback does not stop the transport.
    applySilenceState();
    statusText_ = (solo ? (on ? TRANS ("solo on: {track}") : TRANS ("solo off: {track}"))
                        : (on ? TRANS ("mute on: {track}") : TRANS ("mute off: {track}")))
                      .replace ("{track}", trackName);
    grabKeyboardFocus();
    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::applySilenceState()
{
    for (const auto& track : session_.project.tracks())
    {
        const bool silenced = ! session_.project.trackAudible (track.id);

        if (arrangement_ != nullptr)
            arrangement_->setTrackSilenced (track.id, silenced);

    }
}

// --------------------------------------------------------------- mixer (ADR 0047)

void MainComponent::refreshMixer()
{
    const auto& tracks = session_.project.tracks();

    MixerPanel::State state;

    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = tracks[i];

        MixerPanel::Strip strip;
        strip.id = track.id;
        strip.name = track.name;
        strip.group = track.kind == model::TrackKind::group;
        strip.returnTrack = track.kind == model::TrackKind::returnTrack;
        strip.mute = track.mute;
        strip.solo = track.solo;
        strip.audible = session_.project.trackAudible (track.id);
        strip.eqOn = track.strip.eq.on;
        strip.compOn = track.strip.comp.on;
        strip.gainDb = track.gainDb;
        strip.pan = track.pan;
        strip.output = track.output;
        strip.colour = theme::trackColour ((int) i);

        if (const auto* output = session_.project.findTrack (track.output))
            strip.outputName = juce::String (output->name);
        else
            strip.outputName = TRANS ("Master");

        for (const auto& lane : track.automationLanes)
        {
            if (lane.points.empty())
                continue;

            if (lane.parameter == "volume")
                strip.volumeAutomated = true;
            else if (lane.parameter == "pan")
                strip.panAutomated = true;
        }

        // One send row per return, even at zero gain: the row is the control
        // that creates the send, so it has to exist before the model does.
        if (track.kind != model::TrackKind::returnTrack)
        {
            for (const auto& other : tracks)
            {
                if (other.kind != model::TrackKind::returnTrack)
                    continue;

                MixerPanel::SendRow row;
                row.target = other.id;
                row.name = juce::String (other.name);

                for (const auto& send : track.sends)
                    if (send.target == other.id)
                        row.gain = send.gain;

                strip.sends.push_back (std::move (row));
            }
        }

        state.strips.push_back (std::move (strip));
    }

    state.masterLevel = meterLevel_;
    state.masterGainDb = session_.project.masterGainDb();
    mixerPanel_.setState (std::move (state));

    model::TrackId selected = 0;

    if (masterSelected_)
        selected = model::masterTrackId;
    else if (! tracks.empty())
        selected = tracks[(std::size_t) juce::jlimit (0, (int) tracks.size() - 1,
                                                      lastTrack_)].id;

    mixerPanel_.setSelectedTrack (selected);

    // No track-kind caps (ADR 0097): the buttons are always live.
    mixerPanel_.setAddEnabled (true, true, true);
}

void MainComponent::mixerSetGain (model::TrackId id, double db, bool commit)
{
    if (arrangement_ != nullptr)
        arrangement_->setTrackGainDb (id, db);

    if (! commit)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackGain> (id, db), session_.project);

    if (undo_.depth() == depth)
        return;

    // The live GainNode already holds the value: no rebuild, so a release
    // during playback cannot click.
    const auto* track = session_.project.findTrack (id);
    statusText_ = TRANS ("mixer: {track}  {value} dB")
                      .replace ("{track}", juce::String (track != nullptr ? track->name : "?"))
                      .replace ("{value}", juce::String (db, 1));
    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::mixerSetPan (model::TrackId id, double pan, bool commit)
{
    if (arrangement_ != nullptr)
        arrangement_->setTrackPan (id, pan);

    if (! commit)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackPan> (id, pan), session_.project);

    if (undo_.depth() == depth)
        return;

    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::mixerSetSend (model::TrackId owner, model::TrackId target,
                                  double gain, bool commit)
{
    if (arrangement_ != nullptr)
        arrangement_->setTrackSendGain (owner, target, gain);

    if (! commit)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackSend> (owner, target, gain),
                   session_.project);

    if (undo_.depth() == depth)
        return;

    // A send node exists only while the model has the send: rebuild so a send
    // that just came alive (or died) reaches the graph.
    rebuildArrangement();

    statusText_ = gain <= 0.0
                      ? TRANS ("mixer: send off")
                      : TRANS ("mixer: send  {value} dB")
                            .replace ("{value}", juce::String (20.0 * std::log10 (gain), 1));
    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::mixerSetMuteSolo (model::TrackId id, bool solo, bool on)
{
    const auto depth = undo_.depth();

    if (solo)
        undo_.execute (soloCommand (id, on), session_.project);
    else
        undo_.execute (std::make_unique<model::SetTrackMute> (id, on), session_.project);

    if (undo_.depth() == depth)
        return;

    // Mute/solo only changes audibility, which the running engines apply to
    // their faders live. Rebuilding here would stop playback (and a take).
    applySilenceState();

    const auto* track = session_.project.findTrack (id);
    statusText_ = (solo ? (on ? TRANS ("solo on: {track}") : TRANS ("solo off: {track}"))
                        : (on ? TRANS ("mute on: {track}") : TRANS ("mute off: {track}")))
                      .replace ("{track}",
                                juce::String (track != nullptr ? track->name : "?"));
    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::showTrackOutputMenu (model::TrackId id)
{
    const auto* track = session_.project.findTrack (id);

    if (track == nullptr || track->kind == model::TrackKind::returnTrack)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader (TRANS ("Output  ·  {track}"_u)
                               .replace ("{track}", juce::String::fromUTF8 (track->name.c_str())));
    menu.addItem (1, TRANS ("Master"), true, track->output == 0);

    // The menu ids index this list, so a rebuild between opening and choosing
    // cannot make the same id mean another group.
    std::vector<model::TrackId> targets;

    for (const auto& other : session_.project.tracks())
    {
        if (other.kind != model::TrackKind::group || other.id == id)
            continue;

        // Skip groups that already reach this track: routing into them would
        // make a cycle (the model rejects it anyway; not offering it is
        // clearer).
        bool reaches = false;

        for (model::TrackId cur = other.output; cur != 0;)
        {
            if (cur == id)
            {
                reaches = true;
                break;
            }

            const auto* parent = session_.project.findTrack (cur);
            cur = parent != nullptr ? parent->output : 0;
        }

        if (reaches)
            continue;

        targets.push_back (other.id);
        menu.addItem (2 + (int) targets.size() - 1,
                      juce::String::fromUTF8 (other.name.c_str()),
                      true, track->output == other.id);
    }

    menu.addSeparator();
    menu.addItem (1000, TRANS ("New group for this track..."));

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, id, targets] (int result)
    {
        if (result == 0)
            return;

        if (result == 1000)
        {
            mixerAddGroupFor (id);
            return;
        }

        const int index = result - 2;

        if (index >= 0 && index < (int) targets.size())
            mixerSetOutput (id, targets[(std::size_t) index]);
    });
}

void MainComponent::mixerSetOutput (model::TrackId id, model::TrackId output)
{
    const auto* track = session_.project.findTrack (id);

    if (track == nullptr || track->output == output)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetTrackOutput> (id, output), session_.project);

    if (undo_.depth() == depth)
        return;

    rebuildArrangement();

    const auto* target = session_.project.findTrack (output);
    statusText_ = TRANS ("mixer: {from} -> {to}")
                      .replace ("{from}", juce::String (track->name))
                      .replace ("{to}", target != nullptr ? juce::String (target->name)
                                                           : TRANS ("master"));
    refreshMixer();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::mixerAddBus (model::TrackKind kind)
{
    auto command = makeAddBus (session_.project, kind);

    if (command == nullptr)
    {
        statusText_ = TRANS ("mixer: could not add bus");
        updateStatus();
        return;
    }

    applyTrackEdit (std::move (command),
                    kind == model::TrackKind::group ? TRANS ("mixer: group added")
                                                    : TRANS ("mixer: return added"));
}

void MainComponent::mixerAddGroupFor (model::TrackId id)
{
    const auto* track = session_.project.findTrack (id);

    if (track == nullptr || track->kind == model::TrackKind::returnTrack)
        return;

    auto add = makeAddBus (session_.project, model::TrackKind::group);

    if (add == nullptr)
    {
        statusText_ = TRANS ("mixer: could not add group");
        updateStatus();
        return;
    }

    // The new group takes the next free id; makeAddBus and this walk use the
    // same rule, so the routing command names the track AddTrack creates.
    model::TrackId newId = 1;

    for (const auto& other : session_.project.tracks())
        newId = std::max (newId, other.id + 1);

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::move (add));
    steps.push_back (std::make_unique<model::SetTrackOutput> (id, newId));

    applyTrackEdit (std::make_unique<model::CommandGroup> ("RouteToNewGroup",
                                                           std::move (steps)),
                    TRANS ("mixer: group created and track routed"));
}


namespace
{
    /// The FILE > Snapshots naming prompt (ADR 0085). In-app, like every other
    /// floating panel (ADR 0060); Enter accepts, Escape closes.
    class SnapshotNamePanel final : public juce::Component
    {
    public:
        SnapshotNamePanel (juce::String heading, const juce::String& initial,
                           std::function<bool (const juce::String&, juce::String&)> onAccept)
            : onAccept_ (std::move (onAccept))
        {
            setSize (380, 132);

            heading_.setText (std::move (heading), juce::dontSendNotification);
            heading_.setFont (theme::font (10.0f, true));
            heading_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (heading_);

            editor_.setText (initial, false);
            editor_.setSelectAllWhenFocused (true);
            editor_.setInputRestrictions ((int) model::maxSnapshotNameBytes);
            editor_.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
            editor_.setColour (juce::TextEditor::textColourId, theme::text);
            editor_.setColour (juce::TextEditor::outlineColourId, theme::panelBorder);
            editor_.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
            editor_.onReturnKey = [this] { commit(); };
            editor_.onEscapeKey = [this] { if (onClose) onClose(); };
            addAndMakeVisible (editor_);

            error_.setFont (theme::font (9.5f));
            error_.setColour (juce::Label::textColourId, theme::recRed);
            addAndMakeVisible (error_);

            okButton_.setButtonText (TRANS ("OK"));
            okButton_.setWantsKeyboardFocus (false);
            okButton_.onClick = [this] { commit(); };
            addAndMakeVisible (okButton_);

            cancelButton_.setButtonText (TRANS ("Cancel"));
            cancelButton_.setWantsKeyboardFocus (false);
            cancelButton_.onClick = [this] { if (onClose) onClose(); };
            addAndMakeVisible (cancelButton_);
        }

        void focusEditor()
        {
            editor_.grabKeyboardFocus();
            editor_.selectAll();
        }

        std::function<void()> onClose;

    private:
        void commit()
        {
            const auto name = editor_.getText().trim();
            juce::String error;

            if (name.isEmpty())
                error = TRANS ("Give the snapshot a name.");
            else if (name.getNumBytesAsUTF8() > (int) model::maxSnapshotNameBytes)
                error = TRANS ("The name is too long (max 64 UTF-8 bytes).");
            else if (onAccept_ && onAccept_ (name, error))
            {
                if (onClose)
                    onClose();

                return;
            }

            error_.setText (error, juce::dontSendNotification);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (14);

            heading_.setBounds (area.removeFromTop (16));
            area.removeFromTop (4);
            editor_.setBounds (area.removeFromTop (28));
            area.removeFromTop (2);
            error_.setBounds (area.removeFromTop (14));

            auto buttons = area.removeFromBottom (26);
            okButton_.setBounds (buttons.removeFromRight (78));
            buttons.removeFromRight (8);
            cancelButton_.setBounds (buttons.removeFromRight (78));
        }

        juce::Label heading_, error_;
        juce::TextEditor editor_;
        juce::TextButton okButton_, cancelButton_;
        std::function<bool (const juce::String&, juce::String&)> onAccept_;
    };

    // ---------------------------------------------------------- generators
    // (ADR 0087) One panel for melody, rhythm and chord generation; the pure
    // note rules live in GenerateEdit, so this class only maps widgets to a
    // GenerateSettings and hands it over.

    juce::String keyName (int pitchClass)
    {
        static const char* const names[] { "C", "C#", "D", "D#", "E", "F",
                                           "F#", "G", "G#", "A", "A#", "B" };
        return names[(std::size_t) (((pitchClass % 12) + 12) % 12)];
    }

    juce::String describeGenerate (const GenerateSettings& settings)
    {
        switch (settings.kind)
        {
            case GeneratorKind::rhythm:
                return settings.rhythm == RhythmStyle::breakbeat ? TRANS ("breakbeat")
                     : settings.rhythm == RhythmStyle::halfTime ? TRANS ("half-time rhythm")
                                                               : TRANS ("four on the floor");
            case GeneratorKind::chords:
                return TRANS ("chords {progression} in {key}")
                    .replace ("{progression}",
                              settings.progression == ChordProgression::majorTwoFiveOne
                                  ? "ii-V-I"
                                  : settings.progression == ChordProgression::minorPop
                                      ? "i-VI-III-VII"
                                      : "I-V-vi-IV")
                    .replace ("{key}", keyName (settings.rootPitchClass));
            case GeneratorKind::melody:
            default:
                return TRANS ("melody in {key} {scale}")
                    .replace ("{key}", keyName (settings.rootPitchClass))
                    .replace ("{scale}", settings.scale == MelodyScale::minor ? TRANS ("minor")
                                           : settings.scale == MelodyScale::pentatonic ? TRANS ("pentatonic")
                                                                                       : TRANS ("major"));
        }
    }

    class GeneratePanel final : public juce::Component
    {
    public:
        explicit GeneratePanel (std::function<void (const GenerateSettings&)> onGenerate)
            : onGenerate_ (std::move (onGenerate))
        {
            setSize (380, 220);

            for (auto* label : { &typeLabel_, &keyLabel_, &styleLabel_, &densityLabel_, &seedLabel_ })
            {
                label->setFont (theme::font (10.0f, true));
                label->setColour (juce::Label::textColourId, theme::textMuted);
                addAndMakeVisible (*label);
            }

            typeLabel_.setText (TRANS ("Type"), juce::dontSendNotification);
            keyLabel_.setText (TRANS ("Key"), juce::dontSendNotification);
            styleLabel_.setText (TRANS ("Scale"), juce::dontSendNotification);
            densityLabel_.setText (TRANS ("Density"), juce::dontSendNotification);
            seedLabel_.setText (TRANS ("Seed"), juce::dontSendNotification);

            typeBox_.addItem (TRANS ("Melody"), 1);
            typeBox_.addItem (TRANS ("Rhythm"), 2);
            typeBox_.addItem (TRANS ("Chords"), 3);
            typeBox_.setSelectedId (1, juce::dontSendNotification);
            typeBox_.setWantsKeyboardFocus (false);
            typeBox_.onChange = [this] { refreshStyleItems(); };
            addAndMakeVisible (typeBox_);

            for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
                keyBox_.addItem (keyName (pitchClass), pitchClass + 1);

            keyBox_.setSelectedId (1, juce::dontSendNotification);
            keyBox_.setWantsKeyboardFocus (false);
            addAndMakeVisible (keyBox_);

            styleBox_.setWantsKeyboardFocus (false);
            addAndMakeVisible (styleBox_);

            densityBox_.addItem (TRANS ("Sparse"), 1);
            densityBox_.addItem (TRANS ("Medium"), 2);
            densityBox_.addItem (TRANS ("Busy"), 3);
            densityBox_.setSelectedId (2, juce::dontSendNotification);
            densityBox_.setWantsKeyboardFocus (false);
            addAndMakeVisible (densityBox_);

            seedEditor_.setText ("1", false);
            seedEditor_.setInputRestrictions (9, "0123456789");
            seedEditor_.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
            seedEditor_.setColour (juce::TextEditor::textColourId, theme::text);
            seedEditor_.setColour (juce::TextEditor::outlineColourId, theme::panelBorder);
            seedEditor_.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
            seedEditor_.onReturnKey = [this] { generate(); };
            addAndMakeVisible (seedEditor_);

            newSeedButton_.setButtonText (TRANS ("New"));
            newSeedButton_.setWantsKeyboardFocus (false);
            newSeedButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
            newSeedButton_.setColour (juce::TextButton::textColourOffId, theme::text);
            newSeedButton_.setTooltip (TRANS ("Another variation"));
            newSeedButton_.onClick = [this]
            {
                seedEditor_.setText (
                    juce::String (juce::Random::getSystemRandom().nextInt (999999)), false);
            };
            addAndMakeVisible (newSeedButton_);

            generateButton_.setButtonText (TRANS ("Generate"));
            generateButton_.setWantsKeyboardFocus (false);
            generateButton_.setColour (juce::TextButton::buttonColourId, theme::accent);
            generateButton_.setColour (juce::TextButton::textColourOffId, theme::text);
            generateButton_.setTooltip (TRANS ("Replace the pattern's notes (one undo)"));
            generateButton_.onClick = [this] { generate(); };
            addAndMakeVisible (generateButton_);

            closeButton_.setButtonText (TRANS ("Close"));
            closeButton_.setWantsKeyboardFocus (false);
            closeButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
            closeButton_.setColour (juce::TextButton::textColourOffId, theme::text);
            closeButton_.onClick = [this] { if (onClose) onClose(); };
            addAndMakeVisible (closeButton_);

            refreshStyleItems();
        }

        std::function<void()> onClose;

    private:
        [[nodiscard]] GeneratorKind selectedKind() const
        {
            switch (typeBox_.getSelectedId())
            {
                case 2: return GeneratorKind::rhythm;
                case 3: return GeneratorKind::chords;
                default: return GeneratorKind::melody;
            }
        }

        void refreshStyleItems()
        {
            const auto kind = selectedKind();
            styleBox_.clear (juce::dontSendNotification);

            if (kind == GeneratorKind::melody)
            {
                styleLabel_.setText (TRANS ("Scale"), juce::dontSendNotification);
                styleBox_.addItem (TRANS ("Major"), 1);
                styleBox_.addItem (TRANS ("Minor"), 2);
                styleBox_.addItem (TRANS ("Pentatonic"), 3);
            }
            else if (kind == GeneratorKind::rhythm)
            {
                styleLabel_.setText (TRANS ("Pattern"), juce::dontSendNotification);
                styleBox_.addItem (TRANS ("Four on the floor"), 1);
                styleBox_.addItem (TRANS ("Breakbeat"), 2);
                styleBox_.addItem (TRANS ("Half-time"), 3);
            }
            else
            {
                styleLabel_.setText (TRANS ("Progression"), juce::dontSendNotification);
                styleBox_.addItem (TRANS ("I - V - vi - IV"), 1);
                styleBox_.addItem (TRANS ("ii - V - I - vi"), 2);
                styleBox_.addItem (TRANS ("i - VI - III - VII"), 3);
            }

            styleBox_.setSelectedId (1, juce::dontSendNotification);
            keyBox_.setEnabled (kind != GeneratorKind::rhythm);
            densityBox_.setEnabled (kind == GeneratorKind::melody);
        }

        void generate()
        {
            GenerateSettings settings;
            settings.kind = selectedKind();
            settings.rootPitchClass = juce::jlimit (0, 11, keyBox_.getSelectedId() - 1);
            settings.seed = (unsigned) std::max (0, seedEditor_.getText().getIntValue());

            const int style = std::max (1, styleBox_.getSelectedId()) - 1;

            if (settings.kind == GeneratorKind::melody)
                settings.scale = style == 1 ? MelodyScale::minor
                               : style == 2 ? MelodyScale::pentatonic
                                            : MelodyScale::major;
            else if (settings.kind == GeneratorKind::rhythm)
                settings.rhythm = style == 1 ? RhythmStyle::breakbeat
                                : style == 2 ? RhythmStyle::halfTime
                                             : RhythmStyle::fourOnTheFloor;
            else
                settings.progression = style == 1 ? ChordProgression::majorTwoFiveOne
                                     : style == 2 ? ChordProgression::minorPop
                                                  : ChordProgression::majorPop;

            const int density = std::max (1, densityBox_.getSelectedId());
            settings.density = density == 1 ? 0.25 : density == 3 ? 0.7 : 0.45;

            if (onGenerate_)
                onGenerate_ (settings);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (14);

            const auto row = [&area] (juce::Label& label, juce::Component& box)
            {
                auto line = area.removeFromTop (26);
                label.setBounds (line.removeFromLeft (86));
                box.setBounds (line);
                area.removeFromTop (6);
            };

            row (typeLabel_, typeBox_);
            row (keyLabel_, keyBox_);
            row (styleLabel_, styleBox_);
            row (densityLabel_, densityBox_);

            auto seedRow = area.removeFromTop (26);
            seedLabel_.setBounds (seedRow.removeFromLeft (86));
            newSeedButton_.setBounds (seedRow.removeFromRight (52));
            seedRow.removeFromRight (6);
            seedEditor_.setBounds (seedRow);

            auto buttons = area.removeFromBottom (26);
            generateButton_.setBounds (buttons.removeFromLeft (96));
            closeButton_.setBounds (buttons.removeFromRight (78));
        }

        juce::Label typeLabel_, keyLabel_, styleLabel_, densityLabel_, seedLabel_;
        juce::ComboBox typeBox_, keyBox_, styleBox_, densityBox_;
        juce::TextEditor seedEditor_;
        juce::TextButton newSeedButton_, generateButton_, closeButton_;
        std::function<void (const GenerateSettings&)> onGenerate_;
    };
} // namespace

void MainComponent::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (sessionFile().getFileName());
    menu.addItem (1, TRANS ("New"));

    // Templates (ADR 0062): New from one, or save the current project as one.
    const auto templates = templateFiles();
    juce::PopupMenu fromTemplate;

    for (int i = 0; i < templates.size(); ++i)
        fromTemplate.addItem (100 + i, templates[i].getFileNameWithoutExtension());

    if (templates.isEmpty())
        fromTemplate.addItem (-1, TRANS ("(no templates yet - Save as Template)"), false);

    menu.addSubMenu (TRANS ("New from Template"), fromTemplate);
    menu.addItem (2, TRANS ("Open..."));

    const auto lastProject = openLastProjectTarget (lastProjectAtLaunch_, lastProjectFile(), sessionFile());
    menu.addItem (13, TRANS ("Open Last Project")
                          + (lastProject.existsAsFile() ? "  (" + lastProject.getFileName() + ")"
                                                        : juce::String()),
                  lastProject.existsAsFile());
    addMenuItem (menu, 15, TRANS ("Save"), "Ctrl+S");
    menu.addItem (3, TRANS ("Save As..."));
    menu.addItem (14, TRANS ("Collect All and Save"));
    menu.addItem (9, TRANS ("Save as Template..."));
    menu.addSeparator();

    // Mix snapshots (ADR 0085): capture/list/update/delete. The list is built
    // from the model each time the menu opens, so it can never go stale.
    juce::PopupMenu snapshotMenu;
    snapshotMenu.addItem (900, TRANS ("Capture..."),
                          session_.project.snapshots().size() < model::maxSnapshots);

    const auto& snapshots = session_.project.snapshots();
    std::vector<model::SnapshotId> snapshotIds;
    snapshotIds.reserve (snapshots.size());

    if (! snapshots.empty())
        snapshotMenu.addSeparator();

    for (std::size_t i = 0; i < snapshots.size(); ++i)
    {
        snapshotIds.push_back (snapshots[i].id);

        juce::PopupMenu entry;
        const int base = 1000 + (int) i * 3;
        entry.addItem (base, TRANS ("Recall"));
        entry.addItem (base + 1, TRANS ("Update with Current Mix"));
        entry.addItem (base + 2, TRANS ("Delete"));
        snapshotMenu.addSubMenu (juce::String::fromUTF8 (snapshots[i].name.c_str()), entry);
    }

    if (snapshots.empty())
        snapshotMenu.addItem (-1, TRANS ("(no snapshots yet)"), false);

    menu.addSubMenu (TRANS ("Snapshots"), snapshotMenu);
    menu.addSeparator();

    menu.addItem (4, TRANS ("Export Audio..."), arrangementLength_ > 0);
    {
        const auto loop = session_.project.loopRegion();
        menu.addItem (6, TRANS ("Export Loop Region..."), loop.end > loop.start);
        menu.addItem (12, TRANS ("Export Selection..."),
                      arrangementView_.hasTimeSelection());
        menu.addItem (7, TRANS ("Export Stems (one file per track)..."), arrangementLength_ > 0);

        juce::PopupMenu format;
        format.addItem (20, "16-bit", true, exportBits_ == 16);
        format.addItem (21, "24-bit", true, exportBits_ == 24);
        format.addItem (22, "32-bit float (WAV / AIFF)", true, exportBits_ == 32);
        format.addSeparator();
        format.addItem (23, TRANS ("Dither when exporting 16-bit"), true, exportDither_);
        format.addSeparator();

        // Örnekleme oranı (ADR 0091): render cihaz oranında kalır, yalnız
        // yazılan dosya dönüştürülür; bu bir tercihtir, proje verisi değil.
        format.addItem (24, TRANS ("Device rate ({rate} Hz)")
                                  .replace ("{rate}", juce::String ((int) sampleRate_)),
                          true, exportRate_ == 0);
        format.addItem (25, "44.1 kHz", true, exportRate_ == 44100);
        format.addItem (26, "48 kHz", true, exportRate_ == 48000);
        format.addItem (27, "88.2 kHz", true, exportRate_ == 88200);
        format.addItem (28, "96 kHz", true, exportRate_ == 96000);
        format.addItem (29, "192 kHz", true, exportRate_ == 192000);
        format.addSeparator();

        // MP3 bitrate (Media Foundation encoder): only .mp3 files use it.
        format.addItem (30, "MP3 128 kbps", true, exportMp3Kbps_ == 128);
        format.addItem (31, "MP3 192 kbps", true, exportMp3Kbps_ == 192);
        format.addItem (32, "MP3 256 kbps", true, exportMp3Kbps_ == 256);
        format.addItem (33, "MP3 320 kbps", true, exportMp3Kbps_ == 320);
        menu.addSubMenu (TRANS ("Export Format"), format);
    }
    menu.addSeparator();
    menu.addItem (5, TRANS ("Audio Settings..."));
    menu.addItem (8, TRANS ("Settings..."));
    addMenuItem (menu, 10, TRANS ("Keyboard Shortcuts..."), "F1");
    menu.addSeparator();
    menu.addItem (11, TRANS ("About PhreeDaw..."));

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton_),
                        [this, templates, snapshotIds] (int result)
                        {
                            if (result == 900)
                            {
                                captureSnapshot();
                            }
                            else if (result >= 1000
                                     && result < 1000 + (int) snapshotIds.size() * 3)
                            {
                                const int slot = (result - 1000) / 3;
                                const int action = (result - 1000) % 3;
                                const auto id = snapshotIds[(std::size_t) slot];

                                if (action == 0)
                                    recallSnapshot (id);
                                else if (action == 1)
                                    updateSnapshot (id);
                                else
                                    deleteSnapshot (id);
                            }
                            else if (result >= 20 && result <= 29)
                            {
                                if (result == 23)
                                    exportDither_ = ! exportDither_;
                                else if (result >= 24)
                                    exportRate_ = result == 24 ? 0
                                                : result == 25 ? 44100
                                                : result == 26 ? 48000
                                                : result == 27 ? 88200
                                                : result == 28 ? 96000 : 192000;
                                else
                                    exportBits_ = result == 20 ? 16 : result == 21 ? 24 : 32;

                                (void) saveSettings();
                                statusText_ = TRANS ("export format: {bits}, {rate}{dither}")
                                                  .replace ("{bits}", juce::String (exportBits_)
                                                                          + (exportBits_ == 32 ? TRANS ("-bit float")
                                                                                               : TRANS ("-bit")))
                                                  .replace ("{rate}", exportRate_ > 0
                                                                           ? (exportRate_ % 1000 == 0
                                                                                  ? juce::String (exportRate_ / 1000)
                                                                                  : juce::String (exportRate_ / 1000.0, 1))
                                                                                + TRANS (" kHz")
                                                                           : TRANS ("device rate"))
                                                  .replace ("{dither}", exportDither_ ? TRANS (", dither on 16-bit")
                                                                                      : juce::String());
                                updateStatus();
                            }
                            else if (result >= 30 && result <= 33)
                            {
                                exportMp3Kbps_ = mp3Bitrate (result == 30 ? 128
                                                          : result == 31 ? 192
                                                          : result == 32 ? 256 : 320);
                                (void) saveSettings();
                                statusText_ = TRANS ("export format: MP3 {kbps} kbps")
                                                  .replace ("{kbps}", juce::String (exportMp3Kbps_));
                                updateStatus();
                            }
                            else if (result >= 100 && result - 100 < templates.size())
                                newProject (templates[result - 100]);
                            else if (result == 9) saveAsTemplate();
                            else if (result == 10) showShortcuts();
                            else if (result == 1) newProject();
                            else if (result == 2) openProject();
                            else if (result == 13)
                                confirmLeaveProject ([this]
                                {
                                    flushSession();
                                    openProjectFile (openLastProjectTarget (lastProjectAtLaunch_, lastProjectFile(), sessionFile()));
                                });
                            else if (result == 15) saveProject();
                            else if (result == 3) saveProjectAs();
                            else if (result == 14) collectAllAndSave();
                            else if (result == 4) exportAudio (std::nullopt);
                            else if (result == 6) exportAudio (session_.project.loopRegion());
                            else if (result == 12)
                                exportAudio (model::LoopRegion { true,
                                                                 arrangementView_.timeSelectionStart(),
                                                                 arrangementView_.timeSelectionEnd() });
                            else if (result == 7) exportStems();
                            else if (result == 5) showAudioSettings();
                            else if (result == 8) showSettings();
                            else if (result == 11) showAbout();
                        });
}

void MainComponent::showSnapshotNamePanel (
    const juce::String& title, const juce::String& initial,
    std::function<bool (const juce::String&, juce::String&)> onAccept)
{
    auto panel = std::make_unique<SnapshotNamePanel> (title, initial, std::move (onAccept));
    auto* panelPointer = panel.get();

    snapshotNameWindow_ = std::make_unique<InAppWindow> (
        title, std::move (panel), [this] { updatePanelScrim(); });
    addAndMakeVisible (*snapshotNameWindow_);
    centreInAppWindow (*snapshotNameWindow_, getLocalBounds());

    panelPointer->onClose = [this]
    {
        if (snapshotNameWindow_ != nullptr)
            snapshotNameWindow_->setVisible (false);

        updatePanelScrim();
        grabKeyboardFocus();
    };

    snapshotNameWindow_->setVisible (true);
    snapshotNameWindow_->toFront (true);
    updatePanelScrim();
    panelPointer->focusEditor();
}

void MainComponent::captureSnapshot()
{
    showSnapshotNamePanel (TRANS ("Capture mix snapshot"), TRANS ("Mix"),
        [this] (const juce::String& name, juce::String& error)
        {
            auto& snapshots = session_.project.snapshots();

            if (snapshots.size() >= model::maxSnapshots)
            {
                error = TRANS ("At most {count} snapshots per project.")
                            .replace ("{count}", juce::String ((int) model::maxSnapshots));
                return false;
            }

            const auto text = name.toStdString();

            for (const auto& snapshot : snapshots)
                if (snapshot.name == text)
                {
                    error = TRANS ("A snapshot with this name already exists.");
                    return false;
                }

            model::SnapshotId id = 1;

            for (const auto& snapshot : snapshots)
                id = std::max (id, snapshot.id + 1);

            const auto depth = undo_.depth();
            undo_.execute (std::make_unique<model::CaptureSnapshot> (id, text),
                           session_.project);

            if (undo_.depth() == depth)
            {
                error = TRANS ("The snapshot could not be stored in this project.");
                return false;
            }

            statusText_ = TRANS ("snapshot: captured \"{name}\"").replace ("{name}", name);
            updateStatus();
            (void) saveSession();
            return true;
        });
}

void MainComponent::updateSnapshot (model::SnapshotId id)
{
    const auto* snapshot = session_.project.findSnapshot (id);

    if (snapshot == nullptr)
        return;

    const auto name = juce::String::fromUTF8 (snapshot->name.c_str());
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::UpdateSnapshot> (id), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("snapshot: it could not be updated");
        updateStatus();
        return;
    }

    statusText_ = TRANS ("snapshot: updated \"{name}\"").replace ("{name}", name);
    updateStatus();
    (void) saveSession();
}

void MainComponent::deleteSnapshot (model::SnapshotId id)
{
    const auto* snapshot = session_.project.findSnapshot (id);

    if (snapshot == nullptr)
        return;

    const auto name = juce::String::fromUTF8 (snapshot->name.c_str());
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::DeleteSnapshot> (id), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("snapshot: it could not be deleted");
        updateStatus();
        return;
    }

    statusText_ = TRANS ("snapshot: deleted \"{name}\"").replace ("{name}", name);
    updateStatus();
    (void) saveSession();
}

void MainComponent::showGeneratePanel()
{
    if (! pianoRoll_.hasPattern())
    {
        statusText_ = TRANS ("generate: open a pattern clip first");
        updateStatus();
        return;
    }

    // One panel, reused: the seed and the last choices survive a close.
    if (generateWindow_ == nullptr)
    {
        auto panel = std::make_unique<GeneratePanel> (
            [this] (const GenerateSettings& settings) { generateIntoPianoRoll (settings); });

        auto* panelPointer = panel.get();
        generateWindow_ = std::make_unique<InAppWindow> (
            TRANS ("Generate MIDI"), std::move (panel), [this] { updatePanelScrim(); });
        addAndMakeVisible (*generateWindow_);
        centreInAppWindow (*generateWindow_, getLocalBounds());

        panelPointer->onClose = [this]
        {
            if (generateWindow_ != nullptr)
                generateWindow_->setVisible (false);

            updatePanelScrim();
            grabKeyboardFocus();
        };
    }

    generateWindow_->setVisible (true);
    generateWindow_->toFront (true);
    updatePanelScrim();
}

void MainComponent::generateIntoPianoRoll (const GenerateSettings& settings)
{
    const auto* before = session_.project.findPattern (pianoRoll_.patternId());

    if (before == nullptr)
    {
        statusText_ = TRANS ("generate: no pattern to fill");
        updateStatus();
        return;
    }

    auto generated = generateNotes (*before, settings);

    if (generated.notes.empty())
    {
        statusText_ = TRANS ("generate: the pattern cycle is empty");
        updateStatus();
        return;
    }

    const auto count = (int) generated.notes.size();
    applyPatternEdit (std::move (generated));

    // applyPatternEdit reports the plain note count; the generator's own
    // status says what was generated.
    statusText_ = TRANS ("generate: {what} · {count} notes"_u)
                      .replace ("{what}", describeGenerate (settings))
                      .replace ("{count}", juce::String (count));
    updateStatus();
}

void MainComponent::recallSnapshot (model::SnapshotId id)
{
    const auto* snapshot = session_.project.findSnapshot (id);

    if (snapshot == nullptr)
        return;

    // Copy the name before the command runs: the undo history must name the
    // step even if a later edit replaces the snapshot.
    const auto name = juce::String::fromUTF8 (snapshot->name.c_str());
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::RecallSnapshot> (id), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("snapshot: it could not be recalled, the tracks or effects have changed too much");
        updateStatus();
        return;
    }

    // A snapshot changes routing, sends, inserts and strips, all build-time
    // input of the engines, so both are rebuilt; PDC is recomputed by the
    // build. The strip rack keeps its modules and only picks up new state.
    rebuildArrangement();
    phlyRack_.syncStates (session_.project);
    syncStripEditor();
    refreshMixer();
    refreshDetailPanel();
    arrangementView_.repaint();

    statusText_ = TRANS ("snapshot: recalled \"{name}\"").replace ("{name}", name);
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::showAbout()
{
    // The version comes from the build (project(VERSION) in the root
    // CMakeLists), so the About box, the application object and the Windows
    // file version cannot drift apart.
    const auto text =
        juce::String ("PhreeDaw ") + JUCE_APPLICATION_VERSION_STRING + "\n\n"
        + TRANS ("A Windows DAW: an arrangement and a mixer over one clip model.\n\nAGPLv3 - no warranty. Built with JUCE.\n\nSettings, templates and the plugin list:\n")
        + appDataDirectory().getFullPathName();

    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            TRANS ("About PhreeDaw"), text);
}

void MainComponent::adoptSession (SessionProject project)
{
    closePianoRoll();
    cancelFreeze();   // a render of the old project has nowhere to land
    session_ = std::move (project);
    undo_ = model::UndoStack {};
    watchFrozenEdits();
    unfreezeMissingFiles();

    // A new project may be autosaved again: the suppression after "Don't
    // Save" belonged to the project that is gone.
    autosaveSuppressed_ = false;

    syncTempoControl();

    phlyRack_.forgetLive();
    instrumentKeys_.clear();   // another project: nothing of the last one carries over
    rebuildArrangement();
    seekArrangement (0);
    refreshTransport();
    refreshPositionLabel();
    refreshViewChrome();
    grabKeyboardFocus();
}

juce::File MainComponent::templateFolder()
{
    return appDataDirectory().getChildFile ("Templates");
}

juce::Array<juce::File> MainComponent::templateFiles()
{
    auto files = templateFolder().findChildFiles (juce::File::findFiles, false, "*.phd");
    files.sort();
    return files;
}

void MainComponent::saveAsTemplate()
{
    flushSession();
    (void) templateFolder().createDirectory();

    fileChooser_ = std::make_unique<juce::FileChooser> (
        "Save as template", templateFolder().getChildFile ("My Template.phd"), "*.phd");

    fileChooser_->launchAsync (juce::FileBrowserComponent::saveMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [this] (const juce::FileChooser& chooser)
    {
        auto file = chooser.getResult();

        if (file == juce::File())
            return;

        // Templates live in one folder so FILE > New from Template finds them.
        file = templateFolder().getChildFile (file.withFileExtension ("phd").getFileName());

        // Absolute media paths: the template is not beside the project's media.
        if (! file.replaceWithText (juce::String (model::serialise (
                                        projectWithAbsoluteMedia (session_.project, sessionFile()))),
                                    false, false, "\n"))
        {
            statusText_ = TRANS ("template: cannot write {file}")
                              .replace ("{file}", file.getFullPathName());
            updateStatus();
            return;
        }

        statusText_ = TRANS ("template: saved {name}")
                          .replace ("{name}", file.getFileNameWithoutExtension());
        updateStatus();
    });
}

juce::File MainComponent::shortcutsFile()
{
    return appDataDirectory().getChildFile ("shortcuts.txt");
}

void MainComponent::loadShortcuts()
{
    shortcutMap_.clear();
    const auto file = shortcutsFile();

    if (! file.existsAsFile())
    {
        // A commented starter file: users remap by editing a line.
        (void) appDataDirectory().createDirectory();
        (void) file.replaceWithText (
            "# PhreeDaw keyboard shortcuts (ADR 0062)\n"
            "# One mapping per line:   your key = built-in key\n"
            "# Keys use JUCE names, e.g. ctrl + D, shift + L, F5, spacebar, cursor left.\n"
            "# Example: make F5 play/stop and ctrl + B duplicate:\n"
            "#   F5 = spacebar\n"
            "#   ctrl + B = ctrl + D\n"
            "# Built-in keys: ctrl + S save, spacebar play/stop, ctrl + Z undo,\n"
            "# ctrl + shift + Z redo, ctrl + S save,\n"
            "# ctrl + C/X/V/D clip clipboard, ctrl + E split, ctrl + J join, ctrl + L loop clip,\n"
            "# ctrl + 1/2 grid, I / O loop in/out, shift + L loop on/off, M marker,\n"
            "# ctrl + cursor left/right markers, delete remove.\n");
        return;
    }

    shortcutMap_ = parseShortcutFile (file.loadFileAsString());
}

void MainComponent::showShortcuts()
{
    if (shortcutsWindow_ == nullptr)
    {
        auto panel = std::make_unique<ShortcutsPanel>();
        panel->onChangeKeys = [this] { editShortcuts(); };
        panel->loadMappings = [this] { return shortcutMap_; };

        // Every add or remove goes through the same file, so the keys work at
        // once and a hand edit and the panel never disagree (ADR 0062).
        panel->onMappingsChanged = [this] (const ShortcutMappings& mappings)
        {
            const auto file = shortcutsFile();
            (void) appDataDirectory().createDirectory();

            const auto written = file.replaceWithText (
                writeShortcutFile (file.loadFileAsString(), mappings), false, false, "\n");

            loadShortcuts();
            shortcutsStamp_ = shortcutsFile().getLastModificationTime();
            statusText_ = written
                              ? TRANS ("shortcuts: {count} key(s) of your own, working now")
                                    .replace ("{count}", juce::String ((int) mappings.size()))
                              : TRANS ("shortcuts: cannot write {file}")
                                    .replace ("{file}", file.getFullPathName());
            updateStatus();
        };

        shortcutsPanel_ = panel.get();

        shortcutsWindow_ = std::make_unique<InAppWindow> (TRANS ("Keyboard shortcuts"), std::move (panel),
                                                          [this] { updatePanelScrim(); });
        addAndMakeVisible (*shortcutsWindow_);
        centreInAppWindow (*shortcutsWindow_, getLocalBounds());
    }

    // The file may have been edited by hand since the last visit.
    loadShortcuts();

    if (shortcutsPanel_ != nullptr)
        shortcutsPanel_->refresh();

    shortcutsWindow_->setVisible (true);
    shortcutsWindow_->toFront (true);
    updatePanelScrim();
}

void MainComponent::showEditMenu()
{
    // Every entry is its shortcut, pressed: the menu cannot drift from the keys,
    // and it is where someone finds out the keys exist.
    struct Entry
    {
        juce::String text;
        const char* keys;
        juce::KeyPress press;
        bool enabled;
    };

    const auto ctrl = juce::ModifierKeys::commandModifier;
    const auto ctrlShift = juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier;
    const bool arranging = view_ == View::arrangement;
    const bool clipSelected = arranging && arrangementView_.selectedClip() != 0;
    const auto undoName = undo_.undoName();
    const auto redoName = undo_.redoName();

    const std::vector<Entry> entries {
        { undoName.empty() ? TRANS ("Undo")
                           : TRANS ("Undo {what}").replace ("{what}", editDisplayName (undoName)),
          "Ctrl+Z", juce::KeyPress ('z', ctrl, 0), ! undoName.empty() },
        { redoName.empty() ? TRANS ("Redo")
                           : TRANS ("Redo {what}").replace ("{what}", editDisplayName (redoName)),
          "Ctrl+Shift+Z", juce::KeyPress ('z', ctrlShift, 0), ! redoName.empty() },
        {},
        { TRANS ("Cut Clip"), "Ctrl+X", juce::KeyPress ('x', ctrl, 0), clipSelected },
        { TRANS ("Copy Clip"), "Ctrl+C", juce::KeyPress ('c', ctrl, 0), clipSelected },
        { TRANS ("Paste Clip"), "Ctrl+V", juce::KeyPress ('v', ctrl, 0), arranging },
        { TRANS ("Duplicate Clip"), "Ctrl+D", juce::KeyPress ('d', ctrl, 0), clipSelected },
        { TRANS ("Delete"), "Delete", juce::KeyPress (juce::KeyPress::deleteKey), true },
        {},
        { TRANS ("Split at Playhead"), "Ctrl+E", juce::KeyPress ('e', ctrl, 0),
          clipSelected || (arranging && arrangementView_.hasTimeSelection()) },
        { TRANS ("Join with Next Clip"), "Ctrl+J", juce::KeyPress ('j', ctrl, 0), clipSelected },
        { TRANS ("Loop Selection"), "Ctrl+L", juce::KeyPress ('l', ctrl, 0),
          clipSelected || (arranging && arrangementView_.hasTimeSelection()) },
        {},
        { TRANS ("New Audio Track"), "Ctrl+T", juce::KeyPress ('t', ctrl, 0), true },
        { TRANS ("New MIDI Track"), "Ctrl+Shift+T", juce::KeyPress ('t', ctrlShift, 0), true },
        { TRANS ("Group Selected Tracks"), "Ctrl+G", juce::KeyPress ('g', ctrl, 0), true },
        { TRANS ("Ungroup"), "Ctrl+Shift+G", juce::KeyPress ('g', ctrlShift, 0), true },
    };

    juce::PopupMenu menu;

    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].keys == nullptr)
            menu.addSeparator();
        else
            addMenuItem (menu, (int) i + 1, entries[i].text, entries[i].keys, entries[i].enabled);
    }

    // Track freeze (ADR 0125), for the selected track(s). No shortcut.
    bool canFreeze = false;
    bool canUnfreeze = false;

    for (const auto id : selectedTrackIds())
        if (const auto* track = session_.project.findTrack (id);
            track != nullptr && track->kind == model::TrackKind::normal)
        {
            canFreeze = canFreeze || ! track->freeze.has_value();
            canUnfreeze = canUnfreeze || track->freeze.has_value();
        }

    menu.addSeparator();
    menu.addItem (1001, TRANS ("Freeze Track"), canFreeze && freezeJob_ == nullptr);
    menu.addItem (1002, TRANS ("Unfreeze Track"), canUnfreeze);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&editButton_),
                        [this, entries] (int result)
                        {
                            if (result == 1001)
                                freezeTracks (selectedTrackIds());
                            else if (result == 1002)
                                unfreezeTracks (selectedTrackIds());
                            else if (result > 0 && result <= (int) entries.size())
                                keyPressed (entries[(std::size_t) result - 1].press);
                        });
}

void MainComponent::editShortcuts()
{
    loadShortcuts();   // creates the starter file when missing
    shortcutsFile().startAsProcess();
    statusText_ = TRANS ("shortcuts: edit {file}, save it, and the new keys work right away")
                      .replace ("{file}", shortcutsFile().getFileName());
    updateStatus();
}

void MainComponent::newProject (const juce::File& fromTemplate)
{
    // Unsaved edits: Save / Don't Save / Cancel before any dialog opens, so a
    // cancelled prompt never leaves a stray save dialog behind.
    confirmLeaveProject ([this, fromTemplate]
    {
    // Every edit is already saved; flush plugin patches before leaving.
    flushSession();

    fileChooser_ = std::make_unique<juce::FileChooser> (
        "New project", sessionFile().getParentDirectory().getChildFile ("Untitled.phd"),
        "*.phd");

    fileChooser_->launchAsync (juce::FileBrowserComponent::saveMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [this, fromTemplate] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();

        if (file == juce::File())
            return;

        const auto target = projectFileForSave (file.withFileExtension ("phd"));

        if (target == juce::File())
            return;

        const auto proceed = [this, fromTemplate, target]
        {
            // Check before adopting: a new project that cannot be written
            // should leave the current one on screen, not a copy that only
            // exists in memory.
            if (! canWriteToFolder (target.getParentDirectory()))
            {
                showSavePermissionError (target.getParentDirectory());
                return;
            }

            SessionProject start;
            juce::String error;

            if (fromTemplate != juce::File() && ! loadProjectFile (fromTemplate, start, error))
            {
                statusText_ = TRANS ("template: {error}").replace ("{error}", error);
                updateStatus();
                return;
            }

            setProjectFile (target);
            adoptSession (fromTemplate != juce::File() ? std::move (start)
                                                      : makeEmptyProject (sampleRate_, 120.0));

            MediaCollectReport report;
            juce::String saveError;

            if (! saveProjectBundle (fromTemplate != juce::File() ? fromTemplate : target,
                                     target, report, saveError))
            {
                statusText_ = saveError;
                updateStatus();
                return;
            }

            takeBaseline();
            statusText_ = TRANS (fromTemplate != juce::File()
                                     ? "project: new {folder} from {template}"
                                     : "project: new {folder}")
                              .replace ("{folder}", target.getParentDirectory().getFileName())
                              .replace ("{template}", fromTemplate.getFileNameWithoutExtension());
            appendMediaReport (report);
            updateStatus();
        };

        // The chooser warned about `chosen`; the bundle file is
        // `<name>/<name>.phd`, which may be another project.
        if (target.existsAsFile())
            juce::AlertWindow::showAsync (
                juce::MessageBoxOptions()
                    .withIconType (juce::MessageBoxIconType::WarningIcon)
                    .withTitle (TRANS ("New project"))
                    .withMessage (TRANS ("Replace {file}?")
                                      .replace ("{file}", target.getFullPathName()))
                    .withButton (TRANS ("Replace"))
                    .withButton (TRANS ("Cancel")),
                [proceed] (int result)
                {
                    if (result == 1)
                        proceed();
                });
        else
            proceed();
    });
    });
}


void MainComponent::openProject()
{
    confirmLeaveProject ([this]
    {
    flushSession();

    fileChooser_ = std::make_unique<juce::FileChooser> (
        "Open project", sessionFile().getParentDirectory(), "*.phd");

    fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::canSelectDirectories,
                               [this] (const juce::FileChooser& chooser)
    {
        const auto chosen = chooser.getResult();

        if (chosen == juce::File())
            return;

        const auto file = chosen.isDirectory() ? projectFileInFolder (chosen) : chosen;

        if (file == juce::File() || ! file.existsAsFile())
        {
            statusText_ = TRANS ("project: no single .phd inside {folder}")
                              .replace ("{folder}", chosen.getFullPathName());
            updateStatus();
            return;
        }

        openProjectFile (file);
    });
    });
}

void MainComponent::openFromShell (const juce::File& fileOrBundle)
{
    const auto file = fileOrBundle.isDirectory() ? projectFileInFolder (fileOrBundle) : fileOrBundle;

    if (file == juce::File() || ! file.existsAsFile())
    {
        statusText_ = TRANS ("project: no single .phd inside {folder}")
                          .replace ("{folder}", fileOrBundle.getFullPathName());
        updateStatus();
        return;
    }

    if (file == sessionFile())
        return;   // already open

    // Nothing done in this window yet (the fresh project PhreeDaw starts
    // with, or a project just opened): no edit to lose, so no question.
    if (undo_.depth() == 0)
    {
        flushSession();
        openProjectFile (file);
        return;
    }

    confirmLeaveProject ([this, file]
    {
        flushSession();
        openProjectFile (file);
    });
}

void MainComponent::openProjectFile (const juce::File& file)
{
    SessionProject loaded;
    juce::String error;

    // A bad file leaves the current project untouched.
    if (! loadProjectFile (file, loaded, error))
    {
        statusText_ = TRANS ("{error}  ·  kept {file}"_u)
                          .replace ("{error}", error)
                          .replace ("{file}", sessionFile().getFileName());
        updateStatus();
        return;
    }

    setProjectFile (file);
    adoptSession (std::move (loaded));
    takeBaseline();   // an open is an explicit save point: the file as loaded
    statusText_ = TRANS ("project: opened {file}").replace ("{file}", file.getFileName());
    updateStatus();
}

void MainComponent::saveProjectAs (bool includeFactory)
{
    // The Windows dialog, like every other app: it is what people know, and it
    // comes with their places and shortcuts. The chosen name becomes a project
    // folder (ADR 0112), so the user still picks a name, not a file.
    fileChooser_ = std::make_unique<juce::FileChooser> (
        "Save project as", sessionFile(), "*.phd");

    fileChooser_->launchAsync (juce::FileBrowserComponent::saveMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [this, includeFactory] (const juce::FileChooser& chooser)
    {
        const auto chosen = chooser.getResult();

        if (chosen == juce::File())
        {
            afterSave_ = nullptr;   // cancelled: a pending save-then-quit stops
            return;
        }

        const auto target = projectFileForSave (chosen.withFileExtension ("phd"));
        const auto previous = sessionFile();

        if (target == juce::File())
        {
            afterSave_ = nullptr;
            return;
        }

        const auto proceed = [this, target, previous, includeFactory]
        {
            if (! canWriteToFolder (target.getParentDirectory()))
            {
                showSavePermissionError (target.getParentDirectory());
                return;
            }

            MediaCollectReport report;
            juce::String error;

            if (! saveProjectBundle (previous, target, report, error, includeFactory))
            {
                statusText_ = error;
                updateStatus();
                return;
            }

            takeBaseline();
            statusText_ = TRANS ("project: saved as {folder}")
                              .replace ("{folder}", target.getParentDirectory().getFullPathName());
            appendMediaReport (report);
            updateStatus();
            finishAfterSave();
        };

        // The dialog warned about `chosen`, but the bundle file is
        // `<name>/<name>.phd`; ask before replacing that one.
        if (target.existsAsFile() && target != previous)
            juce::AlertWindow::showAsync (
                juce::MessageBoxOptions()
                    .withIconType (juce::MessageBoxIconType::WarningIcon)
                    .withTitle (TRANS ("Save project as"))
                    .withMessage (TRANS ("Replace {file}?")
                                      .replace ("{file}", target.getFullPathName()))
                    .withButton (TRANS ("Replace"))
                    .withButton (TRANS ("Cancel")),
                [this, proceed] (int result)
                {
                    if (result == 1)
                        proceed();
                    else
                        afterSave_ = nullptr;   // cancelled: stay open
                });
        else
            proceed();
    });
}

void MainComponent::collectAllAndSave()
{
    const auto source = sessionFile();

    // Still inside the app's own Documents folder: the project has no name the
    // user chose yet, so ask where the bundle goes and collect into that one
    // (ADR 0112). Cancelling the dialog changes nothing.
    if (isDefaultProjectLocation (source, projectDirectory()))
    {
        saveProjectAs (true);
        return;
    }

    const auto target = projectFileForSave (source);

    if (target == juce::File())
        return;

    if (! canWriteToFolder (target.getParentDirectory()))
    {
        showSavePermissionError (target.getParentDirectory());
        return;
    }

    MediaCollectReport report;
    juce::String error;

    if (! saveProjectBundle (source, target, report, error, true))
    {
        statusText_ = error;
        updateStatus();
        return;
    }

    takeBaseline();
    statusText_ = TRANS ("project: collected into {folder}")
                      .replace ("{folder}", target.getParentDirectory().getFullPathName());
    appendMediaReport (report);
    updateStatus();

    if (! report.missing.isEmpty() || ! report.failed.isEmpty())
        showMediaReport (report);
}

bool MainComponent::saveProjectBundle (const juce::File& sourceFile,
                                       const juce::File& targetFile,
                                       MediaCollectReport& report,
                                       juce::String& error,
                                       bool includeFactory)
{
    error.clear();

    // Hosted plugin patches are part of the document (ADR 0028).
    (void) capturePluginStates();

    auto collected = collectAllProjectMedia (session_.project, sourceFile, targetFile,
                                             includeFactory ? juce::File() : bundledFactorySamplesDirectory());

    const auto saved = saveProjectJson (targetFile,
                                        juce::String (model::serialise (collected.project)));

    if (! saved.succeeded() || saved.written != targetFile)
    {
        error = TRANS ("project: could not write {file}")
                    .replace ("{file}", targetFile.getFullPathName());

        if (saved.succeeded())
            error += "  ·  "_u
                     + TRANS ("recovery copy in {file}")
                           .replace ("{file}", saved.written.getFullPathName());

        return false;
    }

    // The document now points at the copies; the live model must too, or the
    // next autosave would write the old paths back. This is a save-time
    // relocation, not a user edit.
    session_.project = std::move (collected.project);
    report = std::move (collected.report);

    // A relocation does invalidate undo for path-bearing state: the old entry
    // holds the previous relative path, which would resolve inside the *new*
    // bundle. Copying in place keeps every old path valid, so history stays.
    if (report.files > 0 && targetFile.getParentDirectory() != sourceFile.getParentDirectory())
    {
        undo_ = model::UndoStack {};
        watchFrozenEdits();
    }

    setProjectFile (targetFile);

    // New sample keys resolve in the target folder. The running engines keep
    // their buffers; the next rebuild picks up the same files.
    (void) refreshContent();

    return true;
}

void MainComponent::showSavePermissionError (const juce::File& folder)
{
    const auto level = processIntegrityName();

    juce::AlertWindow::showMessageBoxAsync (
        juce::MessageBoxIconType::WarningIcon, TRANS ("Save project"),
        TRANS ("This window cannot write {folder}.\n\n{integrity}Start PhreeDaw from its shortcut (or run it as administrator) and it can save here.")
            .replace ("{folder}", folder.getFullPathName())
            .replace ("{integrity}",
                      level.isEmpty()
                          ? juce::String()
                          : TRANS ("It runs at {level} integrity, below your own account.\n")
                                .replace ("{level}", level)));
}

void MainComponent::appendMediaReport (const MediaCollectReport& report)
{
    if (report.files > 0)
        statusText_ += "  ·  "_u
                    + (report.files == 1
                           ? TRANS ("media: 1 file")
                           : TRANS ("media: {count} files")
                                 .replace ("{count}", juce::String (report.files)));

    if (! report.missing.isEmpty())
        statusText_ += "  ·  "_u
                    + TRANS ("{count} missing")
                          .replace ("{count}", juce::String (report.missing.size()));

    if (! report.failed.isEmpty())
        statusText_ += "  ·  "_u
                    + TRANS ("{count} not copied")
                          .replace ("{count}", juce::String (report.failed.size()));
}

void MainComponent::showMediaReport (const MediaCollectReport& report)
{
    juce::String text;

    if (! report.missing.isEmpty())
        text << "These files are referenced but were not found. Their paths stay "
                "absolute so the project still opens on this machine:\n\n"
             << report.missing.joinIntoString ("\n").substring (0, 1200) << "\n\n";

    if (! report.failed.isEmpty())
        text << "These files could not be copied:\n\n"
             << report.failed.joinIntoString ("\n").substring (0, 1200);

    if (text.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, TRANS ("Collect All and Save"), text);
}

void MainComponent::exportStems()
{
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Export stems to a folder"), sessionFile().getParentDirectory());

    fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectDirectories,
                               [this] (const juce::FileChooser& chooser)
    {
        const auto folder = chooser.getResult();

        if (folder == juce::File() || ! folder.isDirectory())
            return;

        // One render per normal track, soloed in a copy of the project, so
        // the stems sum back to the mix (returns/buses fed by that track
        // come with it, ADR 0059).
        const auto base = sessionFile().getFileNameWithoutExtension();
        int written = 0;
        juce::StringArray problems;
        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            if (tracks[i].kind != model::TrackKind::normal)
                continue;

            model::Project copy = session_.project;
            model::UndoStack scratch;

            for (const auto& t : copy.tracks())
                if (t.solo)
                    scratch.execute (std::make_unique<model::SetTrackSolo> (t.id, false), copy);

            scratch.execute (std::make_unique<model::SetTrackSolo> (tracks[i].id, true), copy);

            auto name = juce::File::createLegalFileName (
                base + " - " + juce::String ((int) i + 1).paddedLeft ('0', 2) + " "
                + juce::String::fromUTF8 (tracks[i].name.c_str()));
            const auto file = folder.getChildFile (name + ".wav");

            exportProject_ = &copy;
            statusText_ = TRANS ("stems: rendering {file}...").replace ("{file}", name);
            updateStatus();
            const auto result = exportMixdown (file, std::nullopt);
            exportProject_ = nullptr;

            if (result.startsWith ("export: wrote"))
                ++written;
            else
                problems.add (name + ": " + result);
        }

        statusText_ = (written == 1
                           ? TRANS ("stems: 1 file in {folder}")
                           : TRANS ("stems: {count} files in {folder}")
                                 .replace ("{count}", juce::String (written)))
                          .replace ("{folder}", folder.getFileName())
                      + (problems.isEmpty() ? juce::String()
                                            : "  ·  "_u + problems.joinIntoString ("; "));
        updateStatus();
    });
}

void MainComponent::exportAudio (std::optional<model::LoopRegion> region)
{
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Export audio (WAV / AIFF / FLAC / MP3)"),
        sessionFile().getSiblingFile (sessionFile().getFileNameWithoutExtension() + ".wav"),
        "*.wav;*.aif;*.aiff;*.flac;*.mp3");

    fileChooser_->launchAsync (juce::FileBrowserComponent::saveMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [this, region] (const juce::FileChooser& chooser)
    {
        auto file = chooser.getResult();

        if (file == juce::File())
            return;

        if (! file.hasFileExtension ("wav;aif;aiff;flac;mp3"))
            file = file.withFileExtension ("wav");

        statusText_ = TRANS ("export: rendering {file}...").replace ("{file}", file.getFileName());
        updateStatus();
        statusText_ = exportMixdown (file, region);
        updateStatus();
    });
}

juce::String MainComponent::exportMixdown (const juce::File& file,
                                          std::optional<model::LoopRegion> region)
{
    // Offline render on the message thread: the live callback is detached
    // for the duration and the live player is rebuilt afterwards, so the
    // sandboxed hosts are only ever driven by one player at a time.
    flushSession();

    // A stem render passes a soloed copy; a mixdown renders the project.
    const model::Project& renderProject = exportProject_ != nullptr ? *exportProject_ : session_.project;

    if (audioCallbackAttached_)
    {
        deviceManager_.removeAudioCallback (this);
        audioCallbackAttached_ = false;
    }

    playing_ = false;
    arrangementReady_.store (false, std::memory_order_relaxed);
    arrangement_.reset();
    refreshContent();

    std::vector<sandbox::HostProcess*> hosts;
    juce::String pluginError;
    (void) audioPool_.sync (renderProject, sampleRate_, sessionFile());
    juce::String result;
    std::vector<float> left, right;

    {
        ArrangementPlayer player;
        player.prepare (sampleRate_, maxBlock_);

        const bool exportBuilt = buildOfflinePlayer (player, renderProject, hosts, pluginError, false);

        if (! exportBuilt)
        {
            result = TRANS ("export: the project could not be rendered, a clip has a bad position or its content is missing");
        }
        else if (player.lengthSamples() <= 0)
        {
            result = TRANS ("export: the arrangement is empty");
        }
        else
        {
            // Whole song: two seconds after the last clip for releases and
            // reverb tails. A region (the loop, or a time selection — ADR
            // 0081) renders exactly that span, so it repeats seamlessly when
            // the file is looped.
            const bool inRegion = region.has_value() && region->end > region->start;
            const std::int64_t from = inRegion ? region->start : 0;
            const auto frames = inRegion ? region->end - region->start
                                         : player.lengthSamples() + (std::int64_t) std::llround (sampleRate_ * 2.0);
            juce::String abortReason;

            // The render outruns the hosts, which fill their rings at their
            // own pace: wait until each has rendered what was published.
            const auto waitForHosts = [&]
            {
                for (auto* host : hosts)
                {
                    const auto deadline = juce::Time::getMillisecondCounter() + 5000;

                    while (host->renderedSamples() < host->publishedHead())
                    {
                        if (! host->isAlive())
                        {
                            abortReason = TRANS ("a plugin host crashed");
                            return false;
                        }

                        if (juce::Time::getMillisecondCounter() > deadline)
                        {
                            abortReason = TRANS ("a plugin host stopped responding");
                            return false;
                        }

                        juce::Thread::sleep (1);
                    }
                }

                return true;
            };

            const juce::ScopedNoDenormals noDenormals;

            if (! renderOffline (player, from, frames, maxBlock_, left, right, waitForHosts))
                result = "export: aborted, " + (abortReason.isNotEmpty() ? abortReason
                                                                          : TRANS ("render failed"));
        }
    }

    if (result.isEmpty())
        result = writeAudioFile (file, left, right);

    // Back to live playback with a fresh player over the same hosts.
    phlyRack_.forgetLive();   // the render reset the modules for its own block size
    rebuildArrangement();

    if (pluginError.isNotEmpty() && result.startsWith ("export: wrote"))
        result += "  ·  "_u + TRANS ("plugin: {errors}").replace ("{errors}", pluginError);

    return result;
}

bool MainComponent::buildOfflinePlayer (ArrangementPlayer& player, const model::Project& renderProject,
                                        std::vector<sandbox::HostProcess*>& hosts,
                                        juce::String& pluginError, bool withStrips)
{
    SandboxParamTargets exportTargets;
    const auto makeInstrument = [&] (const model::Track& track) -> std::unique_ptr<NoteInstrument>
    {
        if (isSampleInstrumentKey (track.instrument))
        {
            // Sampler device (ADR 0055): voices read live knob values.
            const auto* bankEntry = instruments().find (track.instrument);
            return std::make_unique<SampleInstrumentNode> (
                bankEntry != nullptr ? bankEntry->sample : nullptr, samplerControlsFor (track));
        }

        // Drum rack (ADR 0105): one decoded file per pad, read-only in the node.
        if (isDrumRackInstrumentKey (track.instrument))
        {
            const auto kit = decodeDrumKit (track.pluginState);
            DrumRackNode::Samples samples;

            for (int pad = 0; pad < drumPadCount; ++pad)
                if (const auto& path = kit[(std::size_t) pad].path; ! path.empty())
                    if (const auto* entry = instruments().find (sampleInstrumentKey (path)))
                        samples[(std::size_t) pad] = entry->sample;

            return std::make_unique<DrumRackNode> (std::move (samples), drumControlsFor (track));
        }

        // Multisample (ADR 0107): one decoded file per zone.
        if (isMultiSampleInstrumentKey (track.instrument))
        {
            const auto zones = decodeZones (track.pluginState);
            MultiSampleNode::Samples samples;

            for (int zone = 0; zone < multiZoneCount; ++zone)
                if (const auto& path = zones[(std::size_t) zone].path; ! path.empty())
                    if (const auto* entry = instruments().find (sampleInstrumentKey (path)))
                        samples[(std::size_t) zone] = entry->sample;

            return std::make_unique<MultiSampleNode> (std::move (samples), zoneControlsFor (track));
        }

        // PhlySynth (ADR 0070): its engine reads the live patch.
        if (isSynthInstrumentKey (track.instrument))
            return std::make_unique<SynthInstrumentNode> (synthControlsFor (track));

        if (! isPluginInstrumentKey (track.instrument))
            return nullptr;

        juce::String error;
        auto* host = pluginRack_.hostFor (track.id, track.instrument,
                                          track.pluginState, error);

        if (host == nullptr)
        {
            pluginError = juce::String (track.name) + ": " + error;
            return nullptr;
        }

        hosts.push_back (host);
        auto node = std::make_unique<sandbox::SandboxInstrumentNode> (*host);
        exportTargets.instruments[track.id] = node.get();   // ADR 0073
        return node;
    };

    // The export is the same graph as live playback, inserts included
    // (ADR 0041); otherwise a mixdown would silently drop every effect.
    const auto insertFactory = [&] (const model::Track& track,
                                    const model::Insert& insert)
        -> std::unique_ptr<engine::AudioNode>
    {
        if (insert.key == sidechainKey)
            return std::make_unique<SidechainCompNode> (sidechainControlsFor (insert));

        if (isPhlyKey (insert.key))
        {
            if (auto* module = phlyRack_.moduleFor (insert))
                return std::make_unique<PhlyModuleNode> (*module);

            pluginError = juce::String (track.name) + " insert: unknown device";
            return nullptr;
        }

        if (! isPluginInstrumentKey (insert.key))
        {
            pluginError = juce::String (track.name) + " insert: unsupported effect key";
            return nullptr;
        }

        juce::String error;
        auto* host = pluginRack_.hostFor (PluginRack::insertSlot (insert.id),
                                          insert.key, insert.state, error);

        if (host == nullptr)
        {
            pluginError = juce::String (track.name) + " insert "
                        + pluginRack_.displayName (insert.key) + ": " + error;
            return nullptr;
        }

        hosts.push_back (host);
        auto node = std::make_unique<sandbox::SandboxEffectNode> (*host);
        exportTargets.inserts.insert_or_assign (insert.id, node.get());
        return node;
    };

    // Fixed channel strip (ADR 0082): the same rack modules as live playback.
    const auto stripFactory = [this] (const model::Track& track, model::StripSlot slot)
        -> std::unique_ptr<engine::AudioNode>
    {
        if (auto* module = phlyRack_.moduleFor (track.id, slot, track.strip.device (slot)))
            return std::make_unique<PhlyModuleNode> (*module);

        return nullptr;
    };

    // The MIDI effects and the arpeggiator wrap whatever the track plays
    // (ADR 0106). Without any the instrument goes in untouched, so such a
    // track renders as before.
    const auto factory = [this, &makeInstrument, tempo = renderProject.tempo()] (const model::Track& track)
        -> std::unique_ptr<NoteInstrument>
    {
        return withMidiFx (makeInstrument (track), track, tempo);
    };

    const bool built = player.build (renderProject, session_.bank, factory,
                                     &audioPool_.bank(), insertFactory, &audioPool_.warpBank(),
                                     withStrips ? StripFactory (stripFactory) : StripFactory {});

    if (built)
        attachParamLanes (player, exportTargets, renderProject);

    return built;
}

// ------------------------------------------------------------ track freeze

/// One freeze render (ADR 0125). Built on the message thread, rendered and
/// written on its own thread, collected by pollFreeze(). The thread only
/// touches what is in here plus the shared hosts and rack modules the player
/// was built over; no live player exists while it runs.
struct MainComponent::FreezeJob final : public juce::Thread
{
    enum class Abort { none, cancelled, hostCrashed, hostStalled, renderFailed, writeFailed };

    FreezeJob() : juce::Thread ("PhreeDaw freeze") {}

    ~FreezeJob() override
    {
        stopThread (15000);
    }

    void run() override
    {
        const juce::ScopedNoDenormals noDenormals;

        const bool rendered = renderFreeze (*player, sampleRate, blockSize, render,
                                            [this] (std::int64_t done, std::int64_t expected)
        {
            progress.store (expected > 0 ? std::min (0.99, (double) done / (double) expected) : 0.0,
                            std::memory_order_relaxed);

            if (threadShouldExit())
            {
                abort = Abort::cancelled;
                return false;
            }

            return waitForHosts();
        });

        if (! rendered && abort == Abort::none)
            abort = Abort::renderFailed;

        if (rendered && ! render.left.empty() && ! write())
            abort = Abort::writeFailed;

        finished.store (true, std::memory_order_release);
    }

    /// The render outruns the hosts, which fill their rings at their own
    /// pace: wait until each has rendered what was published (as the export).
    bool waitForHosts()
    {
        for (auto* host : hosts)
        {
            const auto deadline = juce::Time::getMillisecondCounter() + 5000;

            while (host->renderedSamples() < host->publishedHead())
            {
                if (! host->isAlive())
                {
                    abort = Abort::hostCrashed;
                    return false;
                }

                if (juce::Time::getMillisecondCounter() > deadline)
                {
                    abort = Abort::hostStalled;
                    return false;
                }

                if (threadShouldExit())
                {
                    abort = Abort::cancelled;
                    return false;
                }

                juce::Thread::sleep (1);
            }
        }

        return true;
    }

    /// 32-bit float at the engine rate: the pool reads it back sample for
    /// sample, so the frozen track plays exactly what was rendered.
    bool write()
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

        if (stream == nullptr)
            return false;

        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                       .withSampleRate (sampleRate)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (32));   // WAV 32-bit is IEEE float

        if (writer == nullptr)
            return false;

        const float* channels[] = { render.left.data(), render.right.data() };
        const bool ok = writer->writeFromFloatArrays (channels, 2, (int) render.left.size());
        writer.reset();
        return ok;
    }

    model::TrackId track = 0;
    juce::String trackName;
    model::Project project;   // the render copy; the player was built from it
    model::Project before;    // the session when it started: a stale render is dropped
    std::unique_ptr<ArrangementPlayer> player;
    std::vector<sandbox::HostProcess*> hosts;
    double sampleRate = 48000.0;
    int blockSize = 512;
    juce::File file;
    FreezeRender render;
    Abort abort = Abort::none;
    std::atomic<double> progress { 0.0 };
    std::atomic<bool> finished { false };
};

std::vector<model::TrackId> MainComponent::selectedTrackIds() const
{
    const auto& tracks = session_.project.tracks();
    auto selection = arrangementView_.selectedTracks();

    if (selection.empty() && lastTrack_ >= 0)
        selection.push_back (lastTrack_);

    std::vector<model::TrackId> ids;

    for (const auto index : selection)
        if (index >= 0 && index < (int) tracks.size())
            ids.push_back (tracks[(std::size_t) index].id);

    return ids;
}

void MainComponent::freezeTracks (const std::vector<model::TrackId>& tracks)
{
    for (const auto id : tracks)
        if (const auto* track = session_.project.findTrack (id);
            track != nullptr && ! track->freeze.has_value()
            && std::find (freezeQueue_.begin(), freezeQueue_.end(), id) == freezeQueue_.end())
            freezeQueue_.push_back (id);

    startNextFreeze();
}

void MainComponent::unfreezeTracks (const std::vector<model::TrackId>& tracks)
{
    std::vector<std::unique_ptr<model::Command>> steps;
    juce::StringArray names;

    for (const auto id : tracks)
    {
        const auto* track = session_.project.findTrack (id);

        if (track == nullptr || ! track->freeze.has_value())
            continue;

        names.add (juce::String (track->name));
        steps.push_back (std::make_unique<model::SetTrackFreeze> (id, std::nullopt));

        // The pool entry goes with the last user of it; the file stays on
        // disk, so undo brings the freeze straight back.
        if (session_.project.audioFileUseCount (track->freeze->audio) == 1)
            steps.push_back (std::make_unique<model::RemoveAudioFile> (track->freeze->audio));
    }

    if (steps.empty())
    {
        statusText_ = TRANS ("unfreeze: no frozen track selected");
        updateStatus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("UnfreezeTrack", std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
        return;

    afterFreezeChange();
    statusText_ = TRANS ("unfreeze: {tracks} play their devices again")
                      .replace ("{tracks}", names.joinIntoString (", "));
    updateStatus();
}

void MainComponent::afterFreezeChange()
{
    rebuildArrangement();
    phlyRack_.syncStates (session_.project);
    syncStripEditor();
    refreshMixer();
    refreshDetailPanel();
    arrangementView_.repaint();
}

void MainComponent::startNextFreeze()
{
    while (freezeJob_ == nullptr && ! freezeQueue_.empty())
    {
        const auto id = freezeQueue_.front();
        freezeQueue_.erase (freezeQueue_.begin());

        const auto* track = session_.project.findTrack (id);

        if (track == nullptr)
            continue;

        const auto name = juce::String (track->name);
        const auto refuse = [this, &name] (const juce::String& reason)
        {
            statusText_ = TRANS ("freeze: {track} cannot be frozen, {reason}")
                              .replace ("{track}", name)
                              .replace ("{reason}", reason);
            updateStatus();
        };

        switch (freezeRefusal (session_.project, id))
        {
            case FreezeRefusal::none: break;
            case FreezeRefusal::noTrack:       refuse (TRANS ("the track is gone")); continue;
            case FreezeRefusal::notNormal:     refuse (TRANS ("it is a group or return track")); continue;
            case FreezeRefusal::alreadyFrozen: refuse (TRANS ("it is already frozen")); continue;
            case FreezeRefusal::noClips:       refuse (TRANS ("it has no clips")); continue;
            case FreezeRefusal::sidechain:     refuse (TRANS ("its sidechain compressor listens to another track")); continue;
        }

        auto copy = makeFreezeRenderProject (session_.project, id);
        const auto folder = projectMediaDirectory (sessionFile()).getChildFile ("Freeze");

        if (! copy.has_value() || ! folder.createDirectory())
        {
            refuse (copy.has_value() ? TRANS ("cannot write {file}").replace ("{file}", folder.getFullPathName())
                                     : TRANS ("render failed"));
            continue;
        }

        // The render takes the live player's place, like an export: the
        // sandboxed hosts and rack modules are only ever driven by one player.
        if (audioCallbackAttached_)
        {
            deviceManager_.removeAudioCallback (this);
            audioCallbackAttached_ = false;
        }

        playing_ = false;
        arrangementReady_.store (false, std::memory_order_relaxed);
        arrangement_.reset();
        refreshContent();
        (void) audioPool_.sync (session_.project, sampleRate_, sessionFile());

        auto job = std::make_unique<FreezeJob>();
        job->track = id;
        job->trackName = name;
        job->project = std::move (*copy);
        job->before = session_.project;
        job->sampleRate = sampleRate_;
        job->blockSize = maxBlock_;
        job->file = folder.getNonexistentChildFile (juce::File::createLegalFileName (name) + " freeze",
                                                    ".wav", false);
        job->player = std::make_unique<ArrangementPlayer>();
        job->player->prepare (sampleRate_, maxBlock_);

        juce::String pluginError;
        const bool built = buildOfflinePlayer (*job->player, job->project, job->hosts, pluginError, true);

        // A device that did not load would be missing from the file: the
        // track stays live instead (ADR 0125).
        if (! built || pluginError.isNotEmpty())
        {
            job.reset();
            phlyRack_.forgetLive();
            rebuildArrangement();
            statusText_ = TRANS ("freeze: {track} stays unfrozen, {reason}")
                              .replace ("{track}", name)
                              .replace ("{reason}", built ? pluginError
                                                          : TRANS ("a clip has a bad position or its content is missing"));
            updateStatus();
            continue;
        }

        freezeJob_ = std::move (job);
        freezeJob_->startThread();
        statusText_ = TRANS ("freeze: rendering {track}  {percent}%")
                          .replace ("{track}", name)
                          .replace ("{percent}", "0");
        updateStatus();
    }
}

void MainComponent::pollFreeze()
{
    if (freezeNotice_.isNotEmpty())
    {
        statusText_ = statusText_.isNotEmpty() ? statusText_ + "  ·  "_u + freezeNotice_ : freezeNotice_;
        freezeNotice_.clear();
        updateStatus();
    }

    if (frozenEditRefused_)
    {
        // A refused edit may already have reached a knob or the piano roll:
        // put every editor back on the model.
        frozenEditRefused_ = false;
        phlyRack_.syncStates (session_.project);
        syncStripEditor();
        refreshPianoRoll();
        refreshDetailPanel();
        arrangementView_.repaint();
        statusText_ = frozenEditCommand_ == "SetTempo"
                          ? TRANS ("tempo: unfreeze the frozen tracks first, their files are rendered at this tempo")
                          : TRANS ("frozen track: unfreeze it to edit its clips, notes or devices");
        updateStatus();
    }

    if (freezeJob_ == nullptr)
        return;

    if (! freezeJob_->finished.load (std::memory_order_acquire))
    {
        const auto percent = juce::String ((int) std::lround (freezeJob_->progress.load (std::memory_order_relaxed) * 100.0));
        const auto text = TRANS ("freeze: rendering {track}  {percent}%")
                              .replace ("{track}", freezeJob_->trackName)
                              .replace ("{percent}", percent);

        if (text != statusText_)
        {
            statusText_ = text;
            updateStatus();
        }

        return;
    }

    auto job = std::move (freezeJob_);
    job->stopThread (1000);
    job->player.reset();        // nodes over the shared hosts and modules go first
    phlyRack_.forgetLive();     // the render reset the modules for its own block size

    const auto name = job->trackName;
    juce::String result;
    bool frozen = false;

    using Abort = FreezeJob::Abort;

    if (job->abort != Abort::none)
    {
        const auto reason = job->abort == Abort::hostCrashed  ? TRANS ("a plugin host crashed")
                          : job->abort == Abort::hostStalled  ? TRANS ("a plugin host stopped responding")
                          : job->abort == Abort::cancelled    ? TRANS ("cancelled")
                          : job->abort == Abort::writeFailed  ? TRANS ("cannot write {file}").replace ("{file}", job->file.getFullPathName())
                                                              : TRANS ("render failed");
        result = TRANS ("freeze: {track} stays unfrozen, {reason}")
                     .replace ("{track}", name)
                     .replace ("{reason}", reason);
    }
    else if (job->render.left.empty())
    {
        result = TRANS ("freeze: {track} is silent, nothing to freeze").replace ("{track}", name);
    }
    else if (session_.project.findTrack (job->track) == nullptr
             || ! model::sameFrozenContent (job->before, session_.project, job->track))
    {
        result = TRANS ("freeze: {track} changed while it rendered, freeze it again").replace ("{track}", name);
    }
    else
    {
        juce::String error;
        const auto stored = collectProjectMedia (sessionFile(), job->file, "Freeze", error);

        model::AudioFileId poolId = 1;

        for (const auto& file : session_.project.audioFiles())
            poolId = std::max (poolId, file.id + 1);

        model::AudioFile file;
        file.id = poolId;
        file.path = stored.toStdString();
        file.lengthSamples = (std::int64_t) job->render.left.size();
        file.sampleRate = job->sampleRate;
        file.channels = 2;

        std::vector<std::unique_ptr<model::Command>> steps;
        steps.push_back (std::make_unique<model::AddAudioFile> (file));
        steps.push_back (std::make_unique<model::SetTrackFreeze> (
            job->track, model::TrackFreeze { poolId, job->render.start }));

        const auto depth = undo_.depth();

        if (stored.isNotEmpty())
            undo_.execute (std::make_unique<model::CommandGroup> ("FreezeTrack", std::move (steps)),
                           session_.project);

        frozen = undo_.depth() > depth;
        result = frozen ? TRANS ("freeze: {track} frozen, it plays {file}")
                              .replace ("{track}", name)
                              .replace ("{file}", job->file.getFileName())
                        : TRANS ("freeze: {track} stays unfrozen, {reason}")
                              .replace ("{track}", name)
                              .replace ("{reason}", error.isNotEmpty() ? error : TRANS ("render failed"));
    }

    if (! frozen)
        (void) job->file.deleteFile();

    job.reset();
    afterFreezeChange();
    statusText_ = result;
    updateStatus();
    startNextFreeze();
}

void MainComponent::cancelFreeze()
{
    freezeQueue_.clear();

    if (freezeJob_ == nullptr)
        return;

    freezeJob_->signalThreadShouldExit();
    freezeJob_->stopThread (15000);
    freezeJob_->player.reset();
    (void) freezeJob_->file.deleteFile();
    freezeJob_.reset();
    phlyRack_.forgetLive();
}

void MainComponent::unfreezeMissingFiles()
{
    // A freeze file that is gone leaves the track live (ADR 0125): its chain
    // is all still there. Not an undo step: this is how the file opens.
    std::vector<std::unique_ptr<model::Command>> steps;
    juce::StringArray files, tracks;

    for (const auto& track : session_.project.tracks())
    {
        if (! track.freeze.has_value())
            continue;

        const auto* audio = session_.project.findAudioFile (track.freeze->audio);
        const auto file = audio != nullptr
                              ? resolveProjectPath (sessionFile(), juce::String::fromUTF8 (audio->path.c_str()))
                              : juce::File();

        if (file.existsAsFile())
            continue;

        files.addIfNotAlreadyThere (file.getFileName());
        tracks.add (juce::String (track.name));
        steps.push_back (std::make_unique<model::SetTrackFreeze> (track.id, std::nullopt));
    }

    if (steps.empty())
        return;

    undo_.executeTransient (std::make_unique<model::CommandGroup> ("UnfreezeTrack", std::move (steps)),
                            session_.project);
    freezeNotice_ = TRANS ("freeze: {files} missing, {tracks} opened unfrozen")
                        .replace ("{files}", files.joinIntoString (", ").substring (0, 100))
                        .replace ("{tracks}", tracks.joinIntoString (", ").substring (0, 100));
}

void MainComponent::watchFrozenEdits()
{
    // The model refuses edits under a frozen track (ADR 0125); the UI says so
    // and resyncs on the next tick, after the handler that tried is done.
    undo_.onFrozenEdit = [this] (const std::string& command)
    {
        frozenEditRefused_ = true;
        frozenEditCommand_ = command;
    };
}

juce::String MainComponent::writeAudioFile (const juce::File& file,
                                            const std::vector<float>& left,
                                            const std::vector<float>& right)
{
    // MP3 is encoded by Windows, not by a JUCE format writer.
    if (file.hasFileExtension ("mp3"))
        return writeMp3File (file, left, right);

    std::unique_ptr<juce::AudioFormat> format;

    if (file.hasFileExtension ("aif;aiff"))
        format = std::make_unique<juce::AiffAudioFormat>();
    else if (file.hasFileExtension ("flac"))
        format = std::make_unique<juce::FlacAudioFormat>();
    else
        format = std::make_unique<juce::WavAudioFormat>();

    // Write next to the target and swap in, like project saves.
    juce::TemporaryFile temp (file);
    std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream();

    if (stream == nullptr)
        return TRANS ("export: cannot write {file}").replace ("{file}", file.getFullPathName());

    // Bit depth from FILE > Export Format (ADR 0063); FLAC has no float.
    const int bits = file.hasFileExtension ("flac") ? std::min (exportBits_, 24) : exportBits_;

    // Export oranı (ADR 0091): render her zaman cihaz oranında çalışır;
    // yalnız yazılan dosya dönüştürülür. 0 = "cihaz oranı" (dönüşüm yok).
    const int rate = exportRate_ > 0 ? exportRate_ : (int) sampleRate_;

    // Takes ownership of the stream on success.
    auto writer = format->createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                       .withSampleRate ((double) rate)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (bits));

    if (writer == nullptr)
        return TRANS ("export: no {bits}-bit writer for {format}")
                   .replace ("{bits}", juce::String (bits))
                   .replace ("{format}", file.getFileExtension());

    std::vector<float> l, r;

    if (rate != (int) sampleRate_)
        resampleStereo (left, right, sampleRate_, (double) rate, l, r);
    else
    {
        // Device rate: byte-identical to the previous export path.
        l = left;
        r = right;
    }

    // Dither yalnız 16 bite indirirken (24-bit gürültü tabanı daha düşük)
    // ve her zaman resample sonrası: hedef orana aittir.
    if (exportDither_ && bits <= 16)
    {
        applyTpdfDither (l, bits, 17);
        applyTpdfDither (r, bits, 91);
    }

    const float* channels[] = { l.data(), r.data() };

    if (! writer->writeFromFloatArrays (channels, 2, (int) l.size()))
        return TRANS ("export: write failed for {file}").replace ("{file}", file.getFullPathName());

    writer.reset();   // flush and close before the swap

    if (! temp.overwriteTargetFileWithTemporary())
        return TRANS ("export: cannot replace {file}").replace ("{file}", file.getFullPathName());

    float peak = 0.0f;

    for (std::size_t i = 0; i < l.size(); ++i)
    {
        peak = std::max (peak, std::abs (l[i]));

        if (i < r.size())
            peak = std::max (peak, std::abs (r[i]));
    }

    const auto rateLabel = exportRate_ > 0
        ? (exportRate_ % 1000 == 0 ? juce::String (exportRate_ / 1000)
                                   : juce::String (exportRate_ / 1000.0, 1)) + " kHz"
        : juce::String ("device rate (") + juce::String ((int) sampleRate_) + " Hz)";

    const auto peakDb = juce::Decibels::gainToDecibels (peak, -120.0f);
    return TRANS ("export: wrote {file}  ·  {seconds} s  ·  peak {peak} dB  ·  {bits}{dithered}  ·  {rate}{clipped}"_u)
               .replace ("{file}", file.getFileName())
               .replace ("{seconds}", juce::String ((double) l.size() / rate, 1))
               .replace ("{peak}", juce::String (peakDb, 1))
               .replace ("{bits}", juce::String (bits)
                                      + (bits == 32 ? TRANS ("-bit float") : TRANS ("-bit")))
               .replace ("{dithered}",
                         exportDither_ && bits <= 16 ? " "_u + TRANS ("dithered")
                                                     : juce::String())
               .replace ("{rate}", rateLabel)
               .replace ("{clipped}",
                         peak > 1.0f && bits < 32 ? "  ·  "_u + TRANS ("CLIPPED")
                                                  : juce::String());
}

juce::String MainComponent::writeMp3File (const juce::File& file,
                                          const std::vector<float>& left,
                                          const std::vector<float>& right)
{
    // The OS encoder takes 44.1 or 48 kHz: convert once, from the device rate.
    const int wanted = exportRate_ > 0 ? exportRate_ : (int) sampleRate_;
    const int rate = mp3SampleRate (wanted);

    std::vector<float> l, r;

    if (rate != (int) sampleRate_)
        resampleStereo (left, right, sampleRate_, (double) rate, l, r);
    else
    {
        l = left;
        r = right;
    }

    if (r.size() < l.size())
        r.resize (l.size(), 0.0f);

    // The encoder takes 16-bit PCM: dither the same way a 16-bit WAV export is.
    if (exportDither_)
    {
        applyTpdfDither (l, 16, 17);
        applyTpdfDither (r, 16, 91);
    }

    // The sink writer picks the container from the extension, so the temporary
    // copy has to keep the target's .mp3 name before the swap.
    juce::TemporaryFile temp (file);

    if (! temp.getFile().hasFileExtension ("mp3"))
        return TRANS ("export: cannot use a temporary name for {file}")
                   .replace ("{file}", file.getFullPathName());

    const auto error = writeMp3 (temp.getFile(), l.data(), r.data(), (int) l.size(),
                                 rate, exportMp3Kbps_);

    if (error.isNotEmpty())
        return TRANS ("export: {error}").replace ("{error}", error);

    if (! temp.overwriteTargetFileWithTemporary())
        return TRANS ("export: cannot replace {file}").replace ("{file}", file.getFullPathName());

    float peak = 0.0f;

    for (std::size_t i = 0; i < l.size(); ++i)
    {
        peak = std::max (peak, std::abs (l[i]));

        if (i < r.size())
            peak = std::max (peak, std::abs (r[i]));
    }

    const auto rateLabel = rate == 44100 ? juce::String ("44.1 kHz") : juce::String ("48 kHz");
    const auto peakDb = juce::Decibels::gainToDecibels (peak, -120.0f);
    return TRANS ("export: wrote {file}  ·  {seconds} s  ·  peak {peak} dB  ·  MP3 {kbps} kbps  ·  {rate}{clipped}"_u)
               .replace ("{file}", file.getFileName())
               .replace ("{seconds}", juce::String ((double) l.size() / rate, 1))
               .replace ("{peak}", juce::String (peakDb, 1))
               .replace ("{kbps}", juce::String (exportMp3Kbps_))
               .replace ("{rate}", rateLabel)
               .replace ("{clipped}", peak > 1.0f ? "  ·  "_u + TRANS ("CLIPPED")
                                                  : juce::String());
}

juce::File MainComponent::audioSettingsFile()
{
    return appDataDirectory().getChildFile ("audio-settings.xml");
}

void MainComponent::convertToDeviceRate (model::Project& project)
{
    // Positions are counted at the project's rate; the engines run at the
    // device rate. Keep them equal by rescaling, never by resampling time.
    if (auto change = makeSampleRateChange (project, sampleRate_))
    {
        model::UndoStack scratch;
        scratch.executeTransient (std::move (change), project);
    }
}

void MainComponent::PanelScrim::paint (juce::Graphics& g)
{
    // Flat, not a gradient: the panel should read as the only lit surface.
    g.fillAll (juce::Colours::black.withAlpha (0.40f));
}

void MainComponent::updatePanelScrim()
{
    const std::array<juce::Component*, 6> panels { settingsWindow_.get(),
                                                   audioSettingsWindow_.get(),
                                                   eq8Window_.get(),
                                                   stripWindow_.get(),
                                                   snapshotNameWindow_.get(),
                                                   generateWindow_.get() };

    bool anyVisible = false;

    for (auto* panel : panels)
        anyVisible = anyVisible || (panel != nullptr && panel->isVisible());

    panelScrim_.setBounds (getLocalBounds());
    panelScrim_.setVisible (anyVisible);

    if (! anyVisible)
        return;

    // The scrim belongs above the window content but below every panel; raising
    // the panels again keeps a second open panel reachable.
    panelScrim_.toFront (false);

    for (auto* panel : panels)
        if (panel != nullptr && panel->isVisible())
            panel->toFront (false);
}

void MainComponent::showAudioSettings()
{
    // In-app panel, not a DialogWindow: settings must not add a second
    // taskbar/Alt+Tab entry (ADR 0060). The selector observes deviceManager_,
    // so it is built once and only shown again on later opens.
    if (audioSettingsWindow_ == nullptr)
    {
        auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (
            deviceManager_, 0, 2, 2, 2, false, false, true, false);
        selector->setSize (520, 420);

        audioSettingsWindow_ = std::make_unique<InAppWindow> (TRANS ("Audio settings"),
                                                              std::move (selector),
                                                              [this] { updatePanelScrim(); });
        addAndMakeVisible (*audioSettingsWindow_);
        centreInAppWindow (*audioSettingsWindow_, getLocalBounds());
    }

    audioSettingsWindow_->setVisible (true);
    audioSettingsWindow_->toFront (true);
    updatePanelScrim();
}

juce::File MainComponent::settingsFile()
{
    return appDataDirectory().getChildFile ("settings.txt");
}

juce::File MainComponent::fallbackSettingsFile()
{
    // Same place the project save falls back to (SessionSave): a profile that
    // refuses writes would otherwise forget the theme at every start.
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
               .getChildFile ("PhreeDaw")
               .getChildFile ("settings.txt");
}

void MainComponent::applySavedTheme()
{
    auto file = settingsFile();

    if (! file.existsAsFile())
        file = fallbackSettingsFile();

    int customFlag = 0;
    juce::Colour background, panelColour, accent;

    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
    {
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (line.startsWith ("theme="))
            themeIndex_ = theme::paletteIndexFor (value);
        else if (line.startsWith ("language="))
            interfaceLanguage_ = value;
        else if (line.startsWith ("custom="))
            customFlag = value.getIntValue();
        else if (line.startsWith ("custom.bg="))
            background = juce::Colour::fromString (value);
        else if (line.startsWith ("custom.panel="))
            panelColour = juce::Colour::fromString (value);
        else if (line.startsWith ("custom.accent="))
            accent = juce::Colour::fromString (value);
        else if (line.startsWith ("browserWidth="))
            browserWidth_ = juce::jlimit (140, 460, value.getIntValue());
        else if (line.startsWith ("detailHeight="))
            detailHeight_ = juce::jlimit (0, 1200, value.getIntValue());
        else if (line.startsWith ("laneHeight="))
            arrangementView_.setLaneHeight (value.getIntValue());
        else if (line.startsWith ("stripWidth=") && value.getIntValue() > 0)
            mixerPanel_.setStripWidth (value.getIntValue());
        else if (line.startsWith ("exportBits="))
            exportBits_ = value.getIntValue() == 16 ? 16 : value.getIntValue() == 32 ? 32 : 24;
        else if (line.startsWith ("exportDither="))
            exportDither_ = value.getIntValue() != 0;
        else if (line.startsWith ("exportRate="))
        {
            // 0 / tanınmayan değer = cihaz oranı; eski ayar dosyalarında
            // satır yoksa da cihaz oranı kalır (ADR 0091).
            const auto rate = exportRateFromHz (value.getIntValue());
            exportRate_ = rate == ExportRate::device
                              ? 0
                              : exportRateHz (rate, (int) sampleRate_);
        }
        else if (line.startsWith ("exportMp3Kbps="))
            exportMp3Kbps_ = mp3Bitrate (value.getIntValue());
        else if (line.startsWith ("click="))
            clickEnabled_ = value.getIntValue() != 0;
        else if (line.startsWith ("count-in="))
            preCountBars_ = juce::jlimit (0, 2, value.getIntValue());
        else if (line.startsWith ("midi="))
            midiDeviceId_ = value;
    }

    clickButton_.setToggleState (clickEnabled_, juce::dontSendNotification);

    themeIndex_ = juce::jlimit (0, theme::paletteCount() - 1, themeIndex_);

    const auto& base = theme::palettes()[(std::size_t) themeIndex_];
    customActive_ = false;

    // A half-written custom block must not paint a transparent window: all
    // three colours have to be opaque before the override is honoured.
    if (customFlag == 1 && background.isOpaque() && panelColour.isOpaque()
        && accent.isOpaque())
    {
        customBackground_ = background;
        customPanel_ = panelColour;
        customAccent_ = accent;
        customActive_ = true;
        theme::applyPalette (theme::buildCustomPalette (base, background, panelColour, accent));
        return;
    }

    customBackground_ = base.backgroundTop;
    customPanel_ = base.panel;
    customAccent_ = base.accent;
    theme::setPalette (themeIndex_);
}

bool MainComponent::saveSettings()
{
    juce::String text = "theme=" + juce::String (theme::paletteName (themeIndex_)) + "\n";

    // The interface language (ADR 0118): a preference like the theme, read at
    // the next start before the window is built.
    text << "language=" << interfaceLanguage_ << "\n";

    if (customActive_)
        text << "custom=1\n"
             << "custom.bg=" << customBackground_.toString() << "\n"
             << "custom.panel=" << customPanel_.toString() << "\n"
             << "custom.accent=" << customAccent_.toString() << "\n";

    // Panel sizes (ADR 0049) travel with the theme: both are preferences, not
    // project data.
    text << "browserWidth=" << browserWidth_ << "\n"
         << "detailHeight=" << detailHeight_ << "\n"
         << "laneHeight=" << arrangementView_.laneHeightSetting() << "\n"
         << "stripWidth=" << mixerPanel_.preferredStripWidth() << "\n";

    // Input preferences (ADR 0050): the metronome state and the last keyboard.
    text << "click=" << (clickEnabled_ ? 1 : 0) << "\n";
    text << "count-in=" << preCountBars_ << "\n";
    text << "exportBits=" << exportBits_ << "\n"
         << "exportDither=" << (exportDither_ ? 1 : 0) << "\n"
         << "exportRate=" << exportRate_ << "\n"
         << "exportMp3Kbps=" << exportMp3Kbps_ << "\n";

    if (midiDeviceId_.isNotEmpty())
        text << "midi=" << midiDeviceId_ << "\n";

    // A preference, not data: the canonical file is tried first, then the
    // same writable fallback the project save uses.
    (void) appDataDirectory().createDirectory();

    if (settingsFile().replaceWithText (text))
        return true;

    (void) fallbackSettingsFile().getParentDirectory().createDirectory();
    return fallbackSettingsFile().replaceWithText (text);
}

void MainComponent::applySavedInterfaceLanguage()
{
    // The same file and the same fallback the theme reads (ADR 0118). Called
    // before the first component exists; unknown codes mean English.
    auto file = settingsFile();

    if (! file.existsAsFile())
        file = fallbackSettingsFile();

    juce::String code ("en");

    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        if (line.startsWith ("language="))
            code = line.fromFirstOccurrenceOf ("=", false, false).trim();

    applyInterfaceLanguage (code);
}

void MainComponent::setInterfaceLanguage (const juce::String& code)
{
    // Saved with the other preferences; the window is not rebuilt, so the new
    // language shows at the next start (ADR 0118).
    interfaceLanguage_ = code;
    (void) saveSettings();
}

void MainComponent::refreshLookAndFeelColours()
{
    // Light palettes (Paper, Sand) need the light scheme or every popup menu
    // and scrollbar keeps dark chrome over a pale window.
    const bool light = theme::backgroundTop.getPerceivedBrightness() > 0.5f;
    auto scheme = light ? juce::LookAndFeel_V4::getLightColourScheme()
                        : juce::LookAndFeel_V4::getDarkColourScheme();
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::windowBackground,
                        theme::backgroundTop);
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::widgetBackground,
                        theme::controlFill);
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultText, theme::text);
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultFill, theme::accent);
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::highlightedFill, theme::accent);
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::menuBackground, theme::panel);
    lookAndFeel_.setColourScheme (scheme);
}

void MainComponent::refreshThemeColours()
{
    // A palette swap cannot reach colours captured by constructors, so the
    // few that are stored get re-applied here.
    if (eq8Window_ != nullptr)
        eq8Window_->repaint();
    tempoSlider_.setColour (juce::Slider::backgroundColourId, theme::panel);
    tempoSlider_.setColour (juce::Slider::trackColourId, theme::textMuted.withAlpha (0.18f));
    tempoSlider_.setColour (juce::Slider::thumbColourId, theme::text);
    tempoSlider_.setColour (juce::Slider::textBoxTextColourId, theme::text);
    tempoSlider_.setColour (juce::Slider::textBoxBackgroundColourId, theme::panel);
    tempoSlider_.setColour (juce::Slider::textBoxOutlineColourId, theme::panelBorder);

    // Transport chips that carry their own state colour, rebuilt on a swap.
    for (auto* button : { static_cast<juce::TextButton*> (&clickButton_), &monitorButton_,
                          &loopButton_, &punchButton_ })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
        button->setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.8f));
    }

    // The two reveal buttons are header chrome that hides itself, so nothing
    // else restyles them after a palette swap.
    for (auto* button : { &browserButton_, &detailButton_ })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::controlFill);
        button->setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.85f));
    }

    detailToggle_.repaint();

    arrangementView_.refreshThemeColours();
    detailPanel_.refreshThemeColours();
    sampleEditor_.refreshThemeColours();
    refreshViewChrome();
    refreshPianoRoll();
    repaint();
}

void MainComponent::applyTheme (int index, bool save)
{
    themeIndex_ = juce::jlimit (0, theme::paletteCount() - 1, index);
    theme::setPalette (themeIndex_);
    customActive_ = false;

    const auto& base = theme::palettes()[(std::size_t) themeIndex_];
    customBackground_ = base.backgroundTop;
    customPanel_ = base.panel;
    customAccent_ = base.accent;

    refreshLookAndFeelColours();
    refreshThemeColours();

    const bool remembered = ! save || saveSettings();

    statusText_ = TRANS ("theme: {name}").replace ("{name}", theme::paletteName (themeIndex_))
                + (remembered ? juce::String()
                              : "  -  "_u + TRANS ("not remembered (no writable settings folder)"));
    updateStatus();
}

void MainComponent::applyCustomColour (int slot, juce::Colour colour, bool save)
{
    if (slot == 0)
        customBackground_ = colour;
    else if (slot == 1)
        customPanel_ = colour;
    else
        customAccent_ = colour;

    customActive_ = true;
    theme::applyPalette (theme::buildCustomPalette (
        theme::palettes()[(std::size_t) themeIndex_], customBackground_, customPanel_,
        customAccent_));

    refreshLookAndFeelColours();
    refreshThemeColours();

    const bool remembered = ! save || saveSettings();

    statusText_ = TRANS ("theme: Custom  ·  from {name}"_u)
                          .replace ("{name}", theme::paletteName (themeIndex_))
                + (remembered ? juce::String()
                              : "  -  "_u + TRANS ("not remembered (no writable settings folder)"));
    updateStatus();
}

namespace
{
    /// The settings dialog: a theme chooser today. It paints with the live
    /// palette, so switching repaints the dialog as well as the main window.
    class SettingsPanel final : public juce::Component
    {
    public:
        SettingsPanel (int current, bool customActive, juce::Colour background,
                       juce::Colour panelColour, juce::Colour accentColour,
                       std::function<void (int)> onThemeChosen,
                       std::function<void (int, juce::Colour)> onCustomChosen,
                       const juce::String& languageCode,
                       std::function<void (const juce::String&)> onLanguageChosen)
            : onTheme_ (std::move (onThemeChosen)), onCustom_ (std::move (onCustomChosen)),
              onLanguage_ (std::move (onLanguageChosen)),
              customActive_ (customActive), background_ (background),
              panelColour_ (panelColour), accentColour_ (accentColour)
        {
            setSize (470, 440);

            themeLabel_.setText (TRANS ("Theme"), juce::dontSendNotification);
            themeLabel_.setFont (theme::font (10.0f, true));
            themeLabel_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (themeLabel_);

            for (int i = 0; i < theme::paletteCount(); ++i)
                themeBox_.addItem (theme::paletteName (i), i + 1);

            themeBox_.setSelectedId (current + 1, juce::dontSendNotification);
            themeBox_.setWantsKeyboardFocus (false);
            themeBox_.onChange = [this]
            {
                if (onTheme_)
                    onTheme_ (themeBox_.getSelectedId() - 1);

                repaint();
            };

            addAndMakeVisible (themeBox_);

            hint_.setText (TRANS ("Colours apply immediately and are remembered for the next start."),
                           juce::dontSendNotification);
            hint_.setFont (theme::font (9.5f));
            hint_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (hint_);

            languageLabel_.setText (TRANS ("Language"), juce::dontSendNotification);
            languageLabel_.setFont (theme::font (10.0f, true));
            languageLabel_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (languageLabel_);

            // The names are the languages' own, never translated (ADR 0118).
            const auto languages = interfaceLanguages();

            for (std::size_t i = 0; i < languages.size(); ++i)
                languageBox_.addItem (languages[i].second, (int) i + 1);

            int languageId = 1;

            for (std::size_t i = 0; i < languages.size(); ++i)
                if (languages[i].first == languageCode)
                    languageId = (int) i + 1;

            languageBox_.setSelectedId (languageId, juce::dontSendNotification);
            languageBox_.setWantsKeyboardFocus (false);
            languageBox_.onChange = [this]
            {
                const auto choices = interfaceLanguages();
                const auto index = languageBox_.getSelectedId() - 1;

                if (index < 0 || index >= (int) choices.size())
                    return;

                if (onLanguage_)
                    onLanguage_ (choices[(std::size_t) index].first);

                restartHint_.setText (TRANS ("Restart PhreeDaw to change the language."),
                                      juce::dontSendNotification);
            };
            addAndMakeVisible (languageBox_);

            restartHint_.setFont (theme::font (9.5f));
            restartHint_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (restartHint_);

            // ------------------------------------------------------ custom
            customLabel_.setText (TRANS ("Customise"), juce::dontSendNotification);
            customLabel_.setFont (theme::font (10.0f, true));
            customLabel_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (customLabel_);

            for (auto* button : { &backgroundButton_, &panelButton_, &accentButton_ })
            {
                button->setWantsKeyboardFocus (false);
                button->setTooltip (TRANS ("Pick a colour"));
                addAndMakeVisible (*button);
            }

            backgroundButton_.onClick = [this]
            {
                openSwatches (0, backgroundButton_, false);
            };
            panelButton_.onClick = [this]
            {
                openSwatches (1, panelButton_, false);
            };
            accentButton_.onClick = [this]
            {
                openSwatches (2, accentButton_, true);
            };

            customHint_.setText (customActive_
                                     ? "Custom is on: these three colours override the theme's own.\n"
                                       "The track colours come from the theme above."
                                     : "Pick any colour to start a custom theme on top of the one above.\n"
                                       "Choosing a theme again resets the custom colours.",
                                 juce::dontSendNotification);
            customHint_.setFont (theme::font (9.5f));
            customHint_.setColour (juce::Label::textColourId, theme::textMuted);
            customHint_.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (customHint_);

            refreshSwatches();

            // Windows: hosted plugins open network sockets, so the firewall
            // keeps asking on every start until the app is allowed once.
            windowsLabel_.setText (TRANS ("Windows"), juce::dontSendNotification);
            windowsLabel_.setFont (theme::font (10.0f, true));
            windowsLabel_.setColour (juce::Label::textColourId, theme::textMuted);
            addAndMakeVisible (windowsLabel_);

            firewallButton_.setButtonText (TRANS ("Allow through firewall"));
            firewallButton_.setWantsKeyboardFocus (false);
            firewallButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
            firewallButton_.setColour (juce::TextButton::textColourOffId, theme::text);
            firewallButton_.setTooltip (TRANS ("Adds a Windows Firewall rule for this executable, all profiles"));
            firewallButton_.onClick = [this]
            {
                if (onAllowFirewall)
                    onAllowFirewall();
            };
            addAndMakeVisible (firewallButton_);

            firewallHint_.setText (TRANS ("Windows asks for network access when a hosted plugin opens a socket.\nAllow it once here (needs the Windows permission prompt) and\nthe security dialog stops appearing at start-up."),
                                   juce::dontSendNotification);
            firewallHint_.setFont (theme::font (9.5f));
            firewallHint_.setColour (juce::Label::textColourId, theme::textMuted);
            firewallHint_.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (firewallHint_);
        }

        /// Progress / result of the firewall button, posted from its worker.
        void setFirewallStatus (const juce::String& text)
        {
            firewallHint_.setText (text, juce::dontSendNotification);
            firewallButton_.setEnabled (false);
        }

    private:
        /// Twelve surfaces for background / panel and twelve accents. A full
        /// HSV picker would be more knobs than a DAW needs for a theme; these
        /// cover the dark-to-light range and stay readable with the ink the
        /// palette derives.
        static const std::array<juce::Colour, 12>& surfaceSwatches()
        {
            static const std::array<juce::Colour, 12> all {
                juce::Colour (0xff0b0b0d), juce::Colour (0xff14161a),
                juce::Colour (0xff0d1722), juce::Colour (0xff0e1712),
                juce::Colour (0xff170f1c), juce::Colour (0xff1a1410),
                juce::Colour (0xfff2efe8), juce::Colour (0xffefe6d6),
                juce::Colour (0xffe9eef2), juce::Colour (0xffdfe9f5),
                juce::Colour (0xfff4e9d6), juce::Colour (0xfff7e6ea) };
            return all;
        }

        static const std::array<juce::Colour, 12>& accentSwatches()
        {
            static const std::array<juce::Colour, 12> all {
                juce::Colour (0xffe6a052), juce::Colour (0xff5fa8d3),
                juce::Colour (0xff4fc9b0), juce::Colour (0xff7fc46b),
                juce::Colour (0xffb98cff), juce::Colour (0xffe0579b),
                juce::Colour (0xffe0576b), juce::Colour (0xffff9f6b),
                juce::Colour (0xff88d0e8), juce::Colour (0xffd6c184),
                juce::Colour (0xff9aa7b4), juce::Colour (0xffd8d8d8) };
            return all;
        }

        void refreshSwatches()
        {
            paintSwatch (backgroundButton_, background_);
            paintSwatch (panelButton_, panelColour_);
            paintSwatch (accentButton_, accentColour_);
        }

        static void paintSwatch (juce::TextButton& button, juce::Colour colour)
        {
            button.setColour (juce::TextButton::buttonColourId, colour);
            button.setColour (juce::TextButton::textColourOffId,
                              colour.getPerceivedBrightness() > 0.5f
                                  ? juce::Colours::black.withAlpha (0.75f)
                                  : juce::Colours::white.withAlpha (0.85f));
        }

        void openSwatches (int slot, juce::TextButton& target, bool accents)
        {
            const auto& options = accents ? accentSwatches() : surfaceSwatches();

            juce::PopupMenu menu;
            menu.addSectionHeader (slot == 0 ? TRANS ("Background")
                                             : slot == 1 ? TRANS ("Panel") : TRANS ("Accent"));

            for (std::size_t i = 0; i < options.size(); ++i)
                menu.addColouredItem ((int) i + 1, options[i].toDisplayString (false), options[i]);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                                [this, slot, accents] (int result)
                                {
                                    if (result <= 0)
                                        return;

                                    const auto& list = accents ? accentSwatches()
                                                               : surfaceSwatches();
                                    const auto index = (std::size_t) (result - 1);

                                    if (index >= list.size())
                                        return;

                                    if (slot == 0)
                                        background_ = list[index];
                                    else if (slot == 1)
                                        panelColour_ = list[index];
                                    else
                                        accentColour_ = list[index];

                                    customActive_ = true;
                                    refreshSwatches();
                                    customHint_.setText (
                                        "Custom is on: these three colours override the theme's own.\n"
                                        "The track colours come from the theme above.",
                                        juce::dontSendNotification);

                                    if (onCustom_)
                                        onCustom_ (slot, list[index]);

                                    repaint();
                                });
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::panel);
            g.setColour (theme::panelBorder);
            g.drawRect (getLocalBounds(), 1);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16);

            auto row = area.removeFromTop (28);
            themeLabel_.setBounds (row.removeFromLeft (64));
            themeBox_.setBounds (row.removeFromLeft (220));

            area.removeFromTop (8);
            hint_.setBounds (area.removeFromTop (18));

            area.removeFromTop (8);
            auto languageRow = area.removeFromTop (28);
            languageLabel_.setBounds (languageRow.removeFromLeft (64));
            languageBox_.setBounds (languageRow.removeFromLeft (220));
            area.removeFromTop (4);
            restartHint_.setBounds (area.removeFromTop (18));

            area.removeFromTop (10);

            area.removeFromTop (12);
            customLabel_.setBounds (area.removeFromTop (16));
            area.removeFromTop (4);

            auto swatchRow = area.removeFromTop (30);
            const int swatchWidth = (swatchRow.getWidth() - 12) / 3;
            backgroundButton_.setBounds (swatchRow.removeFromLeft (swatchWidth));
            swatchRow.removeFromLeft (6);
            panelButton_.setBounds (swatchRow.removeFromLeft (swatchWidth));
            swatchRow.removeFromLeft (6);
            accentButton_.setBounds (swatchRow);

            area.removeFromTop (6);
            customHint_.setBounds (area.removeFromTop (30));

            area.removeFromTop (12);
            windowsLabel_.setBounds (area.removeFromTop (16));
            area.removeFromTop (4);
            firewallButton_.setBounds (area.removeFromTop (26).removeFromLeft (200));
            area.removeFromTop (6);
            firewallHint_.setBounds (area);
        }

    public:
        std::function<void()> onAllowFirewall;

    private:
        juce::Label themeLabel_, hint_;
        juce::Label customLabel_, customHint_;
        juce::Label languageLabel_, restartHint_;
        juce::Label windowsLabel_, firewallHint_;
        juce::TextButton firewallButton_;
        juce::TextButton backgroundButton_ { TRANS ("Background") };
        juce::TextButton panelButton_ { TRANS ("Panel") };
        juce::TextButton accentButton_ { TRANS ("Accent") };
        juce::ComboBox themeBox_, languageBox_;
        std::function<void (int)> onTheme_;
        std::function<void (int, juce::Colour)> onCustom_;
        std::function<void (const juce::String&)> onLanguage_;
        bool customActive_ = false;
        juce::Colour background_, panelColour_, accentColour_;
    };
} // namespace

void MainComponent::showSettings()
{
    // In-app panel, not a DialogWindow (ADR 0060). Built once and reused so
    // the firewall worker's SafePointer stays valid across closes.
    if (settingsWindow_ == nullptr)
    {
        auto panel = std::make_unique<SettingsPanel> (
            themeIndex_, customActive_, customBackground_, customPanel_, customAccent_,
            [this] (int index) { applyTheme (index, true); },
            [this] (int slot, juce::Colour colour) { applyCustomColour (slot, colour, true); },
            interfaceLanguage_,
            [this] (const juce::String& code) { setInterfaceLanguage (code); });

        juce::Component::SafePointer<SettingsPanel> safePanel (panel.get());

        panel->onAllowFirewall = [safePanel]
        {
            if (safePanel != nullptr)                    safePanel->setFirewallStatus (TRANS ("Waiting for the Windows permission prompt..."));

            // netsh can block on the UAC prompt, so it never runs on the message
            // thread; the result comes back through callAsync to the panel.
            juce::Thread::launch ([safePanel]
            {
                juce::String error;
                const bool allowed = addFirewallRule (error);

                juce::MessageManager::callAsync ([safePanel, allowed, error]
                {
                    if (safePanel == nullptr)
                        return;

                    safePanel->setFirewallStatus (
                        allowed ? TRANS ("Allowed on every network profile. The security prompt will not come back.")
                                : TRANS ("Not added ({error}). You can also press Allow when Windows asks.")
                                      .replace ("{error}", error));
                });
            });
        };

        settingsWindow_ = std::make_unique<InAppWindow> (TRANS ("Settings"), std::move (panel),
                                                         [this] { updatePanelScrim(); });
        addAndMakeVisible (*settingsWindow_);
        centreInAppWindow (*settingsWindow_, getLocalBounds());
    }

    settingsWindow_->setVisible (true);
    settingsWindow_->toFront (true);
    updatePanelScrim();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto xml = deviceManager_.createStateXml())
    {
        (void) appDataDirectory().createDirectory();
        (void) xml->writeTo (audioSettingsFile());
    }

    applyDeviceConfig();
}

void MainComponent::applyDeviceConfig()
{
    auto* device = deviceManager_.getCurrentAudioDevice();

    if (device == nullptr)
    {
        audioWait_ = AudioWait::failed;
        setAudioSentence (TRANS ("audio unavailable: no output device"));
        return;
    }

    const double rate = device->getCurrentSampleRate() > 0.0 ? device->getCurrentSampleRate()
                                                             : 48000.0;
    const int block = std::max (device->getCurrentBufferSizeSamples(), 512);
    const bool changed = std::abs (rate - sampleRate_) > 1.0e-6 || block != maxBlock_;
    audioReady_ = true;
    audioWait_ = AudioWait::ready;

    if (changed)
    {
        // Plugin patches live in the hosts: copy them into the model before
        // the rack drops hosts prepared for the old config.
        (void) capturePluginStates();

        if (audioCallbackAttached_)
        {
            deviceManager_.removeAudioCallback (this);
            audioCallbackAttached_ = false;
        }

        playing_ = false;
        arrangementReady_.store (false, std::memory_order_relaxed);
        arrangement_.reset();

        sampleRate_ = rate;
        maxBlock_ = block;
        instruments_.reset();   // built-in sounds are rendered at the rate
        pluginRack_.setAudioConfig (sampleRate_, maxBlock_);

        // Following the device rate is not an edit: an untouched new project
        // stays untouched.
        const bool untouched = isUntouchedFreshProject (model::serialise (session_.project),
                                                        savedBaseline_);
        convertToDeviceRate (session_.project);

        if (untouched)
            savedBaseline_.fresh = model::serialise (session_.project);

        rebuildArrangement();
        (void) saveSession();
    }

    setAudioSentence (device->getName()
                          + "   ·   "_u + juce::String (sampleRate_, 0) + " Hz"
                          + "   ·   "_u + juce::String (device->getCurrentBufferSizeSamples())
                          + " samples");
}

std::shared_ptr<const dsp::SampleBuffer> MainComponent::clipBuffer (const model::Clip& clip) const
{
    if (clip.content.kind != model::ContentKind::Audio)
        return nullptr;

    const auto& bank = audioPool_.bank();
    const auto it = bank.find (clip.content.id);
    return it != bank.end() ? it->second : nullptr;
}

void MainComponent::normalizeClip (model::ClipId clipId)
{
    const auto* clip = session_.project.findClip (clipId);
    const auto buffer = clip != nullptr ? clipBuffer (*clip) : nullptr;

    if (buffer == nullptr)
    {
        statusText_ = TRANS ("normalize: audio not loaded");
        updateStatus();
        return;
    }

    // Peak of what the clip plays (offset .. offset + length), gain to 0 dB.
    // Non-destructive: only the clip gain changes (ADR 0064).
    const auto from = (std::size_t) std::max<std::int64_t> (0, clip->placement.offset);
    const auto to = (std::size_t) std::min<std::int64_t> (buffer->numSamples(),
                                                          clip->placement.offset + clip->placement.length);
    float peak = 0.0f;

    for (std::size_t i = from; i < to; ++i)
        peak = std::max ({ peak, std::abs (buffer->left[i]),
                           i < buffer->right.size() ? std::abs (buffer->right[i]) : 0.0f });

    if (! (peak > 1.0e-6f))
    {
        statusText_ = TRANS ("normalize: the clip is silent");
        updateStatus();
        return;
    }

    auto mix = clip->mix;
    mix.gainDb = juce::jlimit (model::minClipGainDb, model::maxClipGainDb,
                               (double) -juce::Decibels::gainToDecibels (peak));
    applyClipMix (clipId, mix,
                  TRANS ("clip: normalized (gain {gain} dB)")
                      .replace ("{gain}", juce::String (mix.gainDb, 1)));
}

void MainComponent::reverseClip (model::ClipId clipId)
{
    const auto* clip = session_.project.findClip (clipId);
    const auto buffer = clip != nullptr ? clipBuffer (*clip) : nullptr;
    const auto track = session_.project.trackOf (clipId);
    const model::AudioFile* source = nullptr;

    for (const auto& file : session_.project.audioFiles())
        if (clip != nullptr && file.id == clip->content.id)
            source = &file;

    if (buffer == nullptr || source == nullptr || ! track.has_value())
    {
        statusText_ = TRANS ("reverse: audio not loaded");
        updateStatus();
        return;
    }

    // Like Live: a reversed copy of the file is written next to the source
    // (Documents / temp when that folder is read-only), and the clip plays it.
    const auto original = resolveProjectPath (sessionFile(),
                                              juce::String::fromUTF8 (source->path.c_str()));
    const auto name = original.getFileNameWithoutExtension() + " (reversed).wav";
    juce::File target;
    std::unique_ptr<juce::OutputStream> stream;

    for (const auto& folder : { original.getParentDirectory(),
                                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                    .getChildFile ("PhreeDaw Recordings"),
                                juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("PhreeDaw Recordings") })
    {
        (void) folder.createDirectory();
        target = folder.getChildFile (name);

        if (target.existsAsFile() && target.deleteFile() == false)
            target = folder.getNonexistentChildFile (original.getFileNameWithoutExtension() + " (reversed)", ".wav");

        stream = target.createOutputStream();

        if (stream != nullptr)
            break;
    }

    if (stream == nullptr)
    {
        statusText_ = TRANS ("reverse: no writable folder for the reversed file");
        updateStatus();
        return;
    }

    const auto frames = (int) buffer->numSamples();
    std::vector<float> l ((std::size_t) frames), r ((std::size_t) frames);

    for (int i = 0; i < frames; ++i)
    {
        l[(std::size_t) i] = buffer->left[(std::size_t) (frames - 1 - i)];
        r[(std::size_t) i] = buffer->right.size() == buffer->left.size()
                                 ? buffer->right[(std::size_t) (frames - 1 - i)] : l[(std::size_t) i];
    }

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                   .withSampleRate (sampleRate_)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (32));
    const float* channels[] = { l.data(), r.data() };

    if (writer == nullptr || ! writer->writeFromFloatArrays (channels, 2, frames))
    {
        statusText_ = TRANS ("reverse: write failed");
        updateStatus();
        return;
    }

    writer.reset();

    juce::String error;
    auto probed = audioPool_.probe (target, error);

    if (! probed.has_value())
    {
        statusText_ = TRANS ("reverse: {reason}").replace ("{reason}", error);
        updateStatus();
        return;
    }

    model::AudioFileId poolId = 1;

    for (const auto& file : session_.project.audioFiles())
        poolId = std::max (poolId, file.id + 1);

    probed->id = poolId;
    probed->path = projectAudioPath (target);

    // Mirror the played window: what started the clip now ends it. Fades swap.
    auto reversed = *clip;
    reversed.content.id = poolId;
    reversed.placement.offset = std::max<std::int64_t> (
        0, (std::int64_t) frames - clip->placement.offset - clip->placement.length);
    std::swap (reversed.mix.fadeIn, reversed.mix.fadeOut);

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddAudioFile> (*probed));
    steps.push_back (std::make_unique<model::RemoveClip> (clipId));
    steps.push_back (std::make_unique<model::AddClip> (*track, reversed));

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("ReverseClip", std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("reverse: could not be applied");
        updateStatus();
        return;
    }

    refreshClips();
    arrangementView_.selectClip (clipId);
    statusText_ = TRANS ("clip: reversed ({file})").replace ("{file}", target.getFileName());

    if (saveSession())
        updateStatus();
}

const model::AudioFile* MainComponent::sourceAudioFile (const model::Clip& clip) const
{
    for (const auto& file : session_.project.audioFiles())
        if (file.id == clip.content.id)
            return &file;

    return nullptr;
}

bool MainComponent::replaceClipAudio (model::ClipId clipId, std::vector<float> left,
                                      std::vector<float> right, const juce::String& suffix,
                                      const juce::String& commandName, const juce::String& status)
{
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || left.empty() || (! right.empty() && right.size() != left.size()))
    {
        statusText_ = TRANS ("repair: audio not loaded");
        updateStatus();
        return false;
    }

    const model::AudioFile* source = sourceAudioFile (*clip);

    if (source == nullptr)
    {
        statusText_ = TRANS ("repair: source file is not in the pool");
        updateStatus();
        return false;
    }

    // Like Reverse: the repaired copy sits next to the source, with the same
    // fallback folders when that one is read-only. A new name every time, so
    // the previous repair (and its undo) keeps its file.
    const auto original = resolveProjectPath (sessionFile(),
                                              juce::String::fromUTF8 (source->path.c_str()));
    const auto baseName = original.getFileNameWithoutExtension() + " (" + suffix + ")";
    juce::File target;
    std::unique_ptr<juce::OutputStream> stream;

    for (const auto& folder : { original.getParentDirectory(),
                                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                    .getChildFile ("PhreeDaw Recordings"),
                                juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("PhreeDaw Recordings") })
    {
        (void) folder.createDirectory();
        target = folder.getChildFile (baseName + ".wav");

        if (target.existsAsFile())
            target = folder.getNonexistentChildFile (baseName, ".wav");

        stream = target.createOutputStream();

        if (stream != nullptr)
            break;
    }

    if (stream == nullptr)
    {
        statusText_ = TRANS ("repair: no writable folder for the repaired file");
        updateStatus();
        return false;
    }

    const int channels = right.empty() ? 1 : 2;
    const float* channelData[2] = { left.data(), right.empty() ? left.data() : right.data() };
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                   .withSampleRate (sampleRate_)
                                                   .withNumChannels (channels)
                                                   .withBitsPerSample (32));

    if (writer == nullptr || ! writer->writeFromFloatArrays (channelData, channels,
                                                             (int) left.size()))
    {
        statusText_ = TRANS ("repair: write failed");
        updateStatus();
        return false;
    }

    writer.reset();

    juce::String error;
    auto probed = audioPool_.probe (target, error);

    if (! probed.has_value())
    {
        statusText_ = TRANS ("repair: {reason}").replace ("{reason}", error);
        updateStatus();
        return false;
    }

    model::AudioFileId poolId = 1;

    for (const auto& file : session_.project.audioFiles())
        poolId = std::max (poolId, file.id + 1);

    probed->id = poolId;
    probed->path = projectAudioPath (target);

    // The clip keeps its id, placement, loop and fades: the repaired buffer
    // has exactly the length the clip is already playing. A warped buffer is
    // written at its rendered length, so the warp flag must come off or it
    // would be stretched a second time.
    const bool hadWarp = clip->warp.enabled;
    auto replaced = *clip;
    replaced.content.id = poolId;

    if (hadWarp)
    {
        replaced.warp.enabled = false;
        replaced.warp.markers.clear();
    }

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddAudioFile> (*probed));
    steps.push_back (std::make_unique<model::SetClipContent> (clipId, replaced.content));

    if (hadWarp)
        steps.push_back (std::make_unique<model::SetClipWarp> (clipId, replaced.warp));

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> (commandName.toStdString(),
                                                           std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("{what}: could not be applied")
                          .replace ("{what}", editDisplayName (commandName.toStdString()));
        updateStatus();
        return false;
    }

    refreshClips();
    refreshDetailPanel();
    statusText_ = status + "  ·  "_u + target.getFileName();

    if (! saveSession())
        return false;

    updateStatus();
    return true;
}

void MainComponent::denoiseClip (model::ClipId clipId, std::int64_t from, std::int64_t to)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto* clip = session_.project.findClip (clipId);
    const auto buffer = clip != nullptr ? clipBuffer (*clip) : nullptr;

    if (buffer == nullptr)
    {
        statusText_ = TRANS ("denoise: audio not loaded");
        updateStatus();
        return;
    }

    const auto length = (std::int64_t) buffer->numSamples();
    from = std::clamp<std::int64_t> (from, 0, length);
    to = std::clamp<std::int64_t> (to, from, length);

    // The print has to be stationary enough to measure; 20 ms is the same
    // minimum the DSP applies (and at least one analysis window).
    const auto minimumPrint = std::max<std::int64_t> (
        1024, (std::int64_t) std::llround (sampleRate_ * 0.02));

    if (to - from < minimumPrint)
    {
        statusText_ = TRANS ("denoise: select at least {ms} ms of noise only")
                          .replace ("{ms}", juce::String (1000.0 * (double) minimumPrint / sampleRate_, 0));
        updateStatus();
        return;
    }

    auto left = buffer->left;
    auto right = buffer->right;

    // The pool always decodes to two sides (mono fills both). The source file's
    // channel count is what decides whether the repair writes mono or stereo.
    const auto* source = sourceAudioFile (*clip);

    if (source == nullptr || source->channels <= 1)
        right.clear();

    const auto report = denoiseWithNoisePrint (left, right, sampleRate_, from, to, 1.0f);

    if (! report.applied)
    {
        statusText_ = TRANS ("denoise: could not measure the selected noise print");
        updateStatus();
        return;
    }

    const auto reduction = std::max (0.0f, report.noiseBeforeDb - report.noiseAfterDb);
    const auto printSeconds = (double) report.noisePrintSamples / sampleRate_;
    const auto status = "denoise: noise -" + juce::String (reduction, 1) + " dB"
                      + "  ·  print "_u + juce::String (printSeconds, 2) + " s";

    (void) replaceClipAudio (clipId, std::move (left), std::move (right), "denoised",
                             "DenoiseClip", status);
}

void MainComponent::declickClip (model::ClipId clipId, std::int64_t from, std::int64_t to)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto* clip = session_.project.findClip (clipId);
    const auto buffer = clip != nullptr ? clipBuffer (*clip) : nullptr;

    if (buffer == nullptr)
    {
        statusText_ = TRANS ("declick: audio not loaded");
        updateStatus();
        return;
    }

    const auto length = (std::int64_t) buffer->numSamples();
    from = std::clamp<std::int64_t> (from, 0, length);
    to = std::clamp<std::int64_t> (to, from, length);

    if (to <= from)
    {
        from = 0;
        to = length;
    }

    auto left = buffer->left;
    auto right = buffer->right;

    const auto* source = sourceAudioFile (*clip);

    if (source == nullptr || source->channels <= 1)
        right.clear();

    const auto report = declickSpikes (left, right, from, to);

    if (report.repairedSamples == 0)
    {
        statusText_ = TRANS ("declick: no short clicks found");
        updateStatus();
        return;
    }

    const auto status = "declick: " + juce::String ((int) report.repairedRuns) + " click(s)"
                      + "  ·  "_u + juce::String ((int) report.repairedSamples) + " samples";

    (void) replaceClipAudio (clipId, std::move (left), std::move (right), "declicked",
                             "DeclickClip", status);
}

void MainComponent::pitchCorrectClip (model::ClipId clipId, std::int64_t from, std::int64_t to,
                                     PitchScale scale, int root, float strength)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto* clip = session_.project.findClip (clipId);
    const auto buffer = clip != nullptr ? clipBuffer (*clip) : nullptr;

    if (buffer == nullptr)
    {
        statusText_ = TRANS ("pitch: audio not loaded");
        updateStatus();
        return;
    }

    const auto length = (std::int64_t) buffer->numSamples();
    from = std::clamp<std::int64_t> (from, 0, length);
    to = std::clamp<std::int64_t> (to, from, length);

    // No selection means the whole clip, like Declick; Pitch is useful on a
    // one-shot that was recorded a little flat.
    if (to <= from)
    {
        from = 0;
        to = length;
    }

    auto left = buffer->left;
    auto right = buffer->right;

    const auto* source = sourceAudioFile (*clip);

    if (source == nullptr || source->channels <= 1)
        right.clear();

    const auto report = correctPitch (left, right, sampleRate_, from, to, scale, root,
                                      (double) strength);

    if (! report.applied)
    {
        statusText_ = TRANS ("pitch: {reason}").replace ("{reason}", juce::String (report.why));
        updateStatus();
        return;
    }

    static const char* const noteNames[] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const auto targetName = scale == PitchScale::chromatic
        ? juce::String ("chromatic")
        : juce::String (noteNames[((root % 12) + 12) % 12]) + " " + pitchScaleName (scale);

    auto status = "pitch: " + juce::String (report.correctedSegments) + " note(s)"
                + "  ·  median "_u + juce::String (report.medianCents, 0) + " cents"
                + "  ·  "_u + targetName;

    if (strength < 0.999f)
        status << "  ·  " << juce::String (juce::roundToInt (strength * 100.0f)) << "%";

    (void) replaceClipAudio (clipId, std::move (left), std::move (right), "pitched",
                             "CorrectPitch", status);
}

void MainComponent::showClipMenu (model::ClipId clipId)
{
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || view_ != View::arrangement)
        return;

    juce::PopupMenu menu;
    const bool audio = clip->content.kind == model::ContentKind::Audio;
    const auto current = clip->mix;

    if (audio)
    {
        menu.addSectionHeader (TRANS ("Clip gain"));
        const double presets[] = { 6.0, 3.0, 0.0, -3.0, -6.0, -12.0 };

        for (int i = 0; i < (int) std::size (presets); ++i)
            menu.addItem (10 + i, (presets[i] > 0 ? "+" : "") + juce::String (presets[i], 0) + " dB",
                          true, std::abs (current.gainDb - presets[i]) < 1.0e-6);

        menu.addSeparator();
        menu.addItem (30, TRANS ("Reset fades"), current.fadeIn != 0 || current.fadeOut != 0);
        menu.addSeparator();
        menu.addItem (70, TRANS ("Normalize (peak to 0 dB)"));
        menu.addItem (71, TRANS ("Reverse"));

        juce::PopupMenu pitch;
        const auto t = clip->warp.transpose;
        pitch.addItem (80, TRANS ("+1 semitone"));
        pitch.addItem (81, TRANS ("-1 semitone"));
        pitch.addItem (82, TRANS ("+1 octave"));
        pitch.addItem (83, TRANS ("-1 octave"));
        pitch.addSeparator();
        pitch.addItem (84, TRANS ("Original pitch"), std::abs (t) > 1.0e-6);
        menu.addSubMenu (TRANS ("Transpose  ({amount} st)")
                             .replace ("{amount}", juce::String (t > 0 ? "+" : "")
                                                      + juce::String (t, 0)),
                         pitch);
        menu.addSeparator();
    }
    else
    {
        menu.addItem (40, TRANS ("Edit notes"));
        menu.addSeparator();
    }

    menu.addItem (62, TRANS ("Duplicate  (CTRL+D)"));
    menu.addItem (63, TRANS ("Copy  (CTRL+C)"));
    menu.addItem (64, TRANS ("Cut  (CTRL+X)"));
    menu.addSeparator();
    menu.addItem (60, TRANS ("Split at playhead  (CTRL+E)"));
    menu.addItem (61, TRANS ("Join with next  (CTRL+J)"));
    menu.addItem (50, TRANS ("Delete clip"));

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, clipId] (int result)
    {
        const auto* target = session_.project.findClip (clipId);

        if (target == nullptr || result == 0)
            return;

        auto mix = target->mix;
        const double presets[] = { 6.0, 3.0, 0.0, -3.0, -6.0, -12.0 };

        if (result >= 10 && result < 10 + (int) std::size (presets))
        {
            mix.gainDb = presets[result - 10];
            applyClipMix (clipId, mix,
                          TRANS ("clip: gain {gain} dB")
                              .replace ("{gain}", juce::String (mix.gainDb, 1)));
        }
        else if (result == 30)
        {
            mix.fadeIn = 0;
            mix.fadeOut = 0;
            applyClipMix (clipId, mix, TRANS ("clip: fades reset"));
        }
        else if (result == 40)
        {
            openPianoRoll (clipId);
        }
        else if (result == 70)
        {
            normalizeClip (clipId);
        }
        else if (result >= 80 && result <= 84)
        {
            auto warp = target->warp;
            warp.transpose = result == 84 ? 0.0
                           : juce::jlimit (-48.0, 48.0, warp.transpose + (result == 80 ? 1.0 : result == 81 ? -1.0
                                                                            : result == 82 ? 12.0 : -12.0));
            const auto depth = undo_.depth();
            undo_.execute (std::make_unique<model::SetClipWarp> (clipId, warp), session_.project);

            if (undo_.depth() != depth)
            {
                // The shifted render happens in AudioPool::sync on rebuild.
                rebuildArrangement();
                statusText_ = TRANS ("clip: transpose {value} semitones")
                                  .replace ("{value}",
                                            juce::String (warp.transpose > 0 ? "+" : "")
                                                + juce::String (warp.transpose, 0));

                if (saveSession())
                    updateStatus();
            }
        }
        else if (result == 71)
        {
            reverseClip (clipId);
        }
        else if (result == 50)
        {
            arrangementView_.selectClip (clipId);
            deleteSelectedClip();
        }
        else if (result >= 62 && result <= 64)
        {
            arrangementView_.selectClip (clipId);

            if (result == 62)
                duplicateSelectedClip();
            else
                copySelectedClip (result == 64);
        }
        else if (result == 60 || result == 61)
        {
            arrangementView_.selectClip (clipId);
            splitOrJoinSelectedClip (result == 61);
        }
    });
}

void MainComponent::previewFile (const juce::File& file)
{
    // First 30 s at the device rate; replacing the buffer is lock free.
    auto buffer = audioPool_.decodePreview (file, sampleRate_, 30.0);

    if (buffer == nullptr)
    {
        statusText_ = TRANS ("preview: cannot read {file}").replace ("{file}", file.getFileName());
        updateStatus();
        return;
    }

    previewSampler_.allNotesOff();
    previewSampler_.setBuffer (buffer);
    previewSampler_.scheduleNoteOn (0, 0.8f, 1.0);   // in the past: next block
    statusText_ = TRANS ("preview: {file}").replace ("{file}", file.getFileName());
    updateStatus();
}

void MainComponent::stopPreview()
{
    previewSampler_.allNotesOff();
}

bool MainComponent::importAudioAt (int track, std::int64_t start,
                                   const juce::File& file, std::int64_t& end,
                                   juce::String& error)
{
    const auto& tracks = session_.project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return false;

    const auto trackId = tracks[(std::size_t) track].id;
    auto probed = audioPool_.probe (file, error);

    if (! probed.has_value())
        return false;

    probed->path = projectAudioPath (file);

    // Same path already in the pool: share the entry (and its decode).
    model::AudioFileId poolId = 0;
    model::AudioFileId nextId = 1;

    for (const auto& existing : session_.project.audioFiles())
    {
        nextId = std::max (nextId, existing.id + 1);

        if (existing.path == probed->path)
            poolId = existing.id;
    }

    // The clip covers the whole file at the engine rate.
    const auto length = std::max<std::int64_t> (1, (std::int64_t) std::llround (
        (double) probed->lengthSamples * sampleRate_ / probed->sampleRate));

    // Same rule as a dragged clip (ADR 0051): what is dropped wins. Anything
    // under the imported span is trimmed, split or removed first, so dropping
    // an audio file onto an occupied lane lands instead of being refused.
    // One id counter for the whole group: a split neighbour needs an id, and
    // the imported clip must not be handed the same one.
    model::ClipId clipId = nextClipId (session_.project);
    auto steps = spanClearingSteps (session_.project, 0, track,
                                    { start, length, 0 }, clipId);

    if (poolId == 0)
    {
        poolId = nextId;
        probed->id = poolId;
        steps.push_back (std::make_unique<model::AddAudioFile> (*probed));
    }

    model::Clip clip;
    clip.id = clipId;
    clip.content = { model::ContentKind::Audio, poolId };
    clip.placement = { start, length, 0 };
    steps.push_back (std::make_unique<model::AddClip> (trackId, clip));

    undo_.execute (std::make_unique<model::CommandGroup> ("ImportAudio", std::move (steps)),
                   session_.project);

    if (session_.project.findClip (clip.id) == nullptr)
    {
        error = TRANS ("{file}: could not be imported").replace ("{file}", file.getFileName());
        return false;
    }

    end = start + length;
    return true;
}

void MainComponent::chooseMidiFile (model::TrackId trackId)
{
    fileChooser_ = std::make_unique<juce::FileChooser> (
        TRANS ("Import a MIDI or audio file"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.mid;*.midi;*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");

    fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectFiles,
                               [this, trackId] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        const auto& tracks = session_.project.tracks();

        if (file == juce::File())
            return;

        // Same path as a drop on the track header: after the track's last clip.
        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].id == trackId)
                importFilesAt (juce::StringArray { file.getFullPathName() }, (int) i, 0, true);
    });
}

bool MainComponent::usePluginBundle (model::TrackId trackId, const juce::File& bundle)
{
    juce::String report;
    const int added = pluginRack_.addVst3File (bundle, report);
    pluginRack_.saveList (pluginListFile());
    refreshBrowser();

    if (added == 0)
    {
        statusText_ = TRANS ("plugins: {report}").replace ("{report}", report);
        updateStatus();
        return false;
    }

    // Use the first instrument from that bundle on the track right away.
    for (const auto& type : pluginRack_.instruments())
    {
        if (type.fileOrIdentifier != bundle.getFullPathName())
            continue;

        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].id == trackId)
                applyTrackEdit (instrumentChange ((int) i, PluginRack::keyFor (type)),
                                TRANS ("track: plays {what}").replace ("{what}", type.name));

        return true;
    }

    statusText_ = TRANS ("plugins: {file} has no instrument")
                      .replace ("{file}", bundle.getFileName());
    updateStatus();
    return false;
}

void MainComponent::importFilesAt (const juce::StringArray& files, int track,
                                   std::int64_t start, bool onLabel)
{
    const auto& tracks = session_.project.tracks();

    if (view_ != View::arrangement || track < 0 || track >= (int) tracks.size())
        return;

    const auto trackId = tracks[(std::size_t) track].id;
    const auto meter = session_.project.timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0 / (double) meter.denominator;
    const double samplesPerBeat = sampleRate_ * 60.0 / session_.project.tempo();

    // Several MIDI files land one after another from the drop bar; each is
    // its own undo step ("ImportMidi" = AddPattern + AddClip).
    auto dropAt = std::max<std::int64_t> (0, start);
    int imported = 0;
    model::ClipId lastClip = 0;
    juce::StringArray problems;

    for (const auto& path : files)
    {
        const juce::File file (path);
        const auto ext = file.getFileExtension().toLowerCase();

        if (ext == ".vst3")
        {
            usePluginBundle (trackId, file);
            continue;
        }

        // One kind of content per track (ADR 0109): what does not belong here
        // gets a track of its own at the drop point.
        const bool audioFile = ext != ".mid" && ext != ".midi";
        const auto& targetTrack = session_.project.tracks()[(std::size_t) track];

        if (targetTrack.kind == model::TrackKind::normal
            && (audioFile ? (! targetTrack.audioTrack && ! onLabel) : targetTrack.audioTrack))
        {
            // An audio track that is free at this point takes it before a new one.
            int freeAudioTrack = -1;

            if (audioFile)
                for (int i = 0; i < (int) session_.project.tracks().size() && freeAudioTrack < 0; ++i)
                {
                    const auto& candidate = session_.project.tracks()[(std::size_t) i];

                    if (candidate.audioTrack && session_.project.canPlace (candidate.id, dropAt, 1))
                        freeAudioTrack = i;
                }

            if (freeAudioTrack < 0)
            {
                createTrackFromDrop ({ "file:" + path }, dropAt);
                continue;
            }

            track = freeAudioTrack;
        }

        if (audioFile)
        {
            // An audio file on a MIDI track's header makes it a sampler of that
            // file (ADR 0054); on an audio track it is a clip, like on the lane.
            if (onLabel && ! session_.project.tracks()[(std::size_t) track].audioTrack)
            {
                const auto key = sampleInstrumentKey (projectAudioPath (file));

                if (auto command = instrumentChange (track, key))
                {
                    applyTrackEdit (std::move (command),
                                    TRANS ("sampler: {file} on C3 - play the piano roll or KEYS")
                                        .replace ("{file}", file.getFileName()));
                    lastTrack_ = track;
                    selectTrack (track);
                }

                ++imported;
                continue;
            }

            juce::String error;
            std::int64_t end = 0;

            if (! importAudioAt (track, dropAt, file, end, error))
            {
                problems.add (error);
                continue;
            }

            ++imported;
            lastClip = nextClipId (session_.project) - 1;
            dropAt = end;
            continue;
        }

        if (onLabel)
            dropAt = nextFreeTrackStart (tracks[(std::size_t) track]);

        juce::String error;
        const auto notes = readMidiNotes (file, error);

        if (! notes.has_value())
        {
            problems.add (error);
            continue;
        }

        auto pattern = patternFromNotes (*notes, beatsPerBar, nextPatternId (session_.project));
        const auto length = std::max<std::int64_t> (
            1, (std::int64_t) std::llround (pattern.lengthBeats * samplesPerBeat));

        model::Clip clip;
        clip.id = nextClipId (session_.project);
        clip.content = { model::ContentKind::Pattern, pattern.id };
        clip.placement = { dropAt, length };

        // An imported MIDI file lands the way a dragged clip does: whatever is
        // under it gives way, in this one undo step (ADR 0051). The clip's id
        // joins that shared counter, so a split neighbour cannot take it.
        auto steps = spanClearingSteps (session_.project, 0, track, clip.placement,
                                        clip.id);
        steps.push_back (std::make_unique<model::AddPattern> (std::move (pattern)));
        steps.push_back (std::make_unique<model::AddClip> (trackId, clip));
        undo_.execute (std::make_unique<model::CommandGroup> ("ImportMidi", std::move (steps)),
                       session_.project);

        if (session_.project.findClip (clip.id) == nullptr)
        {
            problems.add (TRANS ("{file}: could not be imported")
                              .replace ("{file}", file.getFileName()));
            continue;
        }

        ++imported;
        lastClip = clip.id;
        dropAt += length;
    }

    if (imported > 0)
    {
        rebuildArrangement();
        arrangementView_.selectClip (lastClip);
        statusText_ = (imported == 1
                           ? TRANS ("import: 1 file on {track}")
                           : TRANS ("import: {count} files on {track}")
                                 .replace ("{count}", juce::String (imported)))
                          .replace ("{track}", juce::String (tracks[(std::size_t) track].name));
    }

    if (! problems.isEmpty())
        statusText_ = (imported > 0 ? statusText_ + "  ·  "_u : TRANS ("import:") + " "_u)
                    + problems.joinIntoString ("; ").substring (0, 160);

    updateStatus();
    grabKeyboardFocus();

    if (imported > 0)
        saveSession();
}

void MainComponent::addTrack()
{
    // Ask what the new track should play instead of guessing.
    const auto& keys = InstrumentBank::keys();
    const auto plugins = pluginRack_.instruments();

    juce::PopupMenu menu;
    menu.addSectionHeader (TRANS ("New track"));
    menu.addItem (1, TRANS ("Audio / empty track (no instrument)"));
    menu.addSeparator();

    for (std::size_t i = 0; i < keys.size(); ++i)
        menu.addItem (100 + (int) i, instrumentLabelText (keys[i]));

    juce::PopupMenu vst3;

    for (std::size_t i = 0; i < plugins.size(); ++i)
        vst3.addItem (1000 + (int) i, plugins[i].name);

    if (plugins.empty())
        vst3.addItem (-1, TRANS ("(none scanned yet - use a track menu or the browser)"), false);

    menu.addSubMenu (TRANS ("VST3 instrument"), vst3);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, plugins] (int result)
    {
        std::string key;
        juce::String label;
        const auto& keys = InstrumentBank::keys();

        if (result == 1)
            label = TRANS ("empty");
        else if (result >= 100 && result < 100 + (int) keys.size())
            key = keys[(std::size_t) (result - 100)], label = instrumentLabelText (key);
        else if (result >= 1000 && result - 1000 < (int) plugins.size())
            key = PluginRack::keyFor (plugins[(std::size_t) (result - 1000)]),
            label = plugins[(std::size_t) (result - 1000)].name;
        else
            return;   // menu dismissed: no track

        if (auto command = makeAddTrack (session_.project, key, instrumentLabel (key)))
            applyTrackEdit (std::move (command),
                            TRANS ("track: added ({what})").replace ("{what}", label));
    });
}

void MainComponent::applyTrackEdit (std::unique_ptr<model::Command> command,
                                    const juce::String& done)
{
    if (command == nullptr)
        return;

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("track: that change could not be applied");
        updateStatus();
        return;
    }

    // Track count, instruments and slot tables are build-time input of both
    // engines.
    rebuildArrangement();
    refreshPianoRoll();
    refreshViewChrome();

    statusText_ = done;

    // The popup menu took focus; give it back before anything can bail out.
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::openPianoRoll (model::ClipId clipId)
{
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr)
    {
        statusText_ = TRANS ("piano roll: clip has no pattern");
        updateStatus();
        return;
    }

    // Audio clips have no notes: double-click / OPEN shows the sample editor,
    // which is the Clip View editor for audio.
    if (clip->content.kind == model::ContentKind::Audio)
    {
        arrangementView_.selectClip (clipId);

        if (! detailVisible_)
            detailVisible_ = true;

        detailPanel_.setTab (DetailPanel::Tab::clip);
        refreshDetailPanel();
        resized();
        sampleEditor_.grabKeyboardFocus();
        return;
    }

    if (clipPattern (session_.project, *clip) == nullptr)
    {
        statusText_ = TRANS ("piano roll: clip has no pattern");
        updateStatus();
        return;
    }

    // Double-click / OPEN: show the clip in Clip View and focus its notes.
    arrangementView_.selectClip (clipId);
    pianoRollClip_ = clipId;
    refreshPianoRoll();

    if (! detailVisible_)
        detailVisible_ = true;

    detailPanel_.setTab (DetailPanel::Tab::clip);
    refreshDetailPanel();
    resized();
    pianoRoll_.grabKeyboardFocus();
}

void MainComponent::closePianoRoll()
{
    if (pianoRollClip_ == 0)
        return;

    pianoRollClip_ = 0;
    pianoRoll_.clearPattern();
    refreshDetailPanel();
    resized();
    grabKeyboardFocus();
}

void MainComponent::refreshPianoRoll()
{
    if (pianoRollClip_ == 0)
        return;

    const auto* clip = session_.project.findClip (pianoRollClip_);
    const auto* pattern = clip != nullptr ? clipPattern (session_.project, *clip)
                                          : nullptr;
    const auto trackId = clip != nullptr ? session_.project.trackOf (clip->id)
                                         : std::nullopt;

    if (pattern == nullptr || ! trackId.has_value())
    {
        closePianoRoll();   // the clip was deleted or undone away
        return;
    }

    const auto& tracks = session_.project.tracks();
    int trackIndex = 0;

    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == *trackId)
            trackIndex = (int) i;

    const auto meter = session_.project.timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0 / (double) meter.denominator;
    const auto& track = tracks[(std::size_t) trackIndex];

    pianoRoll_.setDrumMode (isDrumRackInstrumentKey (track.instrument));
    pianoRoll_.setTempo (session_.project.tempo());

    if (const auto* openClip = session_.project.findClip (pianoRollClip_))
        pianoRoll_.setLoopOn (! openClip->loop.once);

    pianoRoll_.setPattern (*pattern,
                           juce::String (track.name)
                               + (track.instrument.empty() ? juce::String ("  (no instrument)")
                                                           : juce::String()),
                           theme::trackColour (trackIndex),
                           (int) session_.project.patternUseCount (pattern->id),
                           beatsPerBar);
}

void MainComponent::applyPatternEdit (model::Pattern pattern)
{
    const auto id = pattern.id;
    const auto* before = session_.project.findPattern (id);

    if (before == nullptr)
        return;

    const auto previous = *before;
    undo_.execute (std::make_unique<model::SetPattern> (std::move (pattern)),
                   session_.project);

    const auto* after = session_.project.findPattern (id);

    if (after == nullptr || *after == previous)
    {
        statusText_ = TRANS ("piano roll: that edit could not be applied");
        updateStatus();
        refreshPianoRoll();   // drop the editor's preview
        return;
    }

    // Notes are build-time input of the engine, which keeps its playhead across
    // the rebuild.
    refreshClips();

    statusText_ = TRANS ("piano roll: {count} notes")
                      .replace ("{count}", juce::String ((int) after->notes.size()));
    refreshPianoRoll();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::updatePianoRollPlayhead()
{
    if (pianoRollClip_ == 0 || arrangement_ == nullptr)
        return;

    const auto* clip = session_.project.findClip (pianoRollClip_);
    const auto* pattern = clip != nullptr ? clipPattern (session_.project, *clip)
                                          : nullptr;

    if (pattern == nullptr)
        return;

    const auto position = arrangement_->positionSamples();
    const auto end = clip->placement.start + clip->placement.length;

    if (position < clip->placement.start || position >= end)
    {
        pianoRoll_.setPlayheadBeat (std::nullopt);
        return;
    }

    // Same cycle rule as ArrangementPlayer: the clip repeats its loop slice
    // (or the whole pattern) from its placement start.
    const double samplesPerBeat = sampleRate_ * 60.0 / session_.project.tempo();
    const auto window = loopWindowFor (clip->loop, pattern->lengthBeats, samplesPerBeat);
    const double cycleStart = window.active ? window.startBeat : 0.0;
    const double cycleEnd = window.active ? window.endBeat : pattern->lengthBeats;
    const double elapsed = (double) (position - clip->placement.start) / samplesPerBeat;

    pianoRoll_.setPlayheadBeat (cycleStart + std::fmod (elapsed, cycleEnd - cycleStart));
}


void MainComponent::splitOrJoinSelectedClip (bool join)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clip = arrangementView_.selectedClip();

    if (clip == 0)
    {            statusText_ = join ? TRANS ("join: select the left clip")
                               : TRANS ("split: select a clip under the playhead");
        updateStatus();
        return;
    }

    const auto at = arrangement_->positionSamples();
    auto command = join ? makeClipJoin (session_.project, clip)
                        : makeClipSplit (session_.project, clip, at, nextClipId (session_.project));

    if (command == nullptr)
    {
        statusText_ = join ? TRANS ("join: the next clip does not continue this one")
                           : TRANS ("split: the playhead is not inside the selected clip");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
    {            statusText_ = join ? TRANS ("join: those clips could not be joined")
                               : TRANS ("split: the clip could not be split there");
        updateStatus();
        return;
    }

    refreshClips();
    arrangementView_.selectClip (clip);
    statusText_ = join ? TRANS ("clip: joined") : TRANS ("clip: split at playhead");
    refreshPianoRoll();
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

juce::String MainComponent::barRangeLabel (std::int64_t start, std::int64_t end) const
{
    // Padded like the transport readout, so the selection, the ruler and the
    // playhead position all count bars the same way.
    const auto bar = samplesPerBar();
    const auto barOf = [bar] (std::int64_t sample)
    {
        return bar > 0.0 ? (int) std::floor ((double) sample / bar + 1.0e-9) + 1 : 1;
    };

    return TRANS ("BAR {first} - {last}")
        .replace ("{first}", juce::String (barOf (start)).paddedLeft ('0', 3))
        .replace ("{last}", juce::String (barOf (end)).paddedLeft ('0', 3));
}

void MainComponent::deleteTimeSelection()
{
    if (view_ != View::arrangement)
        return;

    const auto start = arrangementView_.timeSelectionStart();
    const auto end = arrangementView_.timeSelectionEnd();
    const auto label = barRangeLabel (start, end);
    const auto chosenTracks = arrangementView_.timeSelectionTracks();
    auto steps = rangeDeleteSteps (session_.project, start, end, &chosenTracks);

    if (steps.empty())
    {
        statusText_ = TRANS ("selection: nothing under {range}").replace ("{range}", label);
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    // Every track's surgery is one group: one CTRL+Z puts the range back.
    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("DeleteTime", std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("selection: that time could not be deleted");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    rebuildArrangement();
    refreshDetailPanel();
    saveSession();
    statusText_ = TRANS ("selection: deleted {range}").replace ("{range}", label);
    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::splitTimeSelection()
{
    if (view_ != View::arrangement)
        return;

    const auto start = arrangementView_.timeSelectionStart();
    const auto end = arrangementView_.timeSelectionEnd();
    const auto label = barRangeLabel (start, end);
    const auto chosenTracks = arrangementView_.timeSelectionTracks();
    auto steps = rangeSplitSteps (session_.project, start, end, &chosenTracks);

    if (steps.empty())
    {
        statusText_ = TRANS ("selection: no clip crosses {range}").replace ("{range}", label);
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("SplitRange", std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("selection: it could not be split at those points");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    rebuildArrangement();
    refreshDetailPanel();
    saveSession();
    statusText_ = TRANS ("selection: split at the edges of {range}").replace ("{range}", label);
    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::loopTimeSelection()
{
    if (view_ != View::arrangement)
        return;

    const auto start = arrangementView_.timeSelectionStart();
    const auto end = arrangementView_.timeSelectionEnd();

    // The same command the ruler and I / O use (ADR 0045), so a loop made from
    // a selection is one undo step and is saved with the project.
    commitLoop ({ true, start, end },
                TRANS ("loop: from {range}").replace ("{range}", barRangeLabel (start, end)));
}

void MainComponent::copySelectedClip (bool cut)
{
    if (view_ != View::arrangement)
        return;

    const auto id = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (id);
    const auto track = session_.project.trackOf (id);

    if (clip == nullptr || ! track.has_value())
    {
        statusText_ = cut ? TRANS ("cut: select a clip") : TRANS ("copy: select a clip");
        updateStatus();
        return;
    }

    // Snapshot the content now: later edits to the original do not leak in.
    clipClipboard_.clip = *clip;
    clipClipboard_.track = *track;
    clipClipboard_.pattern.reset();

    if (clip->content.kind == model::ContentKind::Pattern)
        if (const auto* pattern = session_.project.findPattern (clip->content.id))
            clipClipboard_.pattern = *pattern;

    clipClipboard_.valid = true;

    if (cut)
    {
        deleteSelectedClip();
        statusText_ = TRANS ("clip: cut");
    }
    else
    {
        statusText_ = TRANS ("clip: copied");
    }

    updateStatus();
}

void MainComponent::placeClipCopy (const model::Clip& source, const model::Pattern* pattern,
                                   model::TrackId track, std::int64_t start, const juce::String& what)
{
    const auto& tracks = session_.project.tracks();
    int trackIndex = -1;

    for (int i = 0; i < (int) tracks.size(); ++i)
        if (tracks[(std::size_t) i].id == track)
            trackIndex = i;

    if (start < 0 || trackIndex < 0)
        return;

    // The copy lands the way a drop does (ADR 0051): the span is cleared
    // first, so a copy placed right after its source takes the place of
    // whatever starts there. Duplicate used to be refused with "no room" as
    // soon as another clip followed the source — which is every clip that
    // sits back to back with its neighbour, i.e. most of them (found in the
    // window, 28 Oct). Split tails and the copy share one id counter so they
    // cannot be given the same id.
    const model::Placement placement { start, source.placement.length, source.placement.offset };
    model::ClipId newClip = nextClipId (session_.project);
    auto steps = spanClearingSteps (session_.project, 0, trackIndex, placement, newClip);

    auto copy = makeClipCopy (source, pattern, track, start, newClip,
                              nextPatternId (session_.project));

    if (copy == nullptr)
        return;

    steps.push_back (std::move (copy));

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("CopyClip", std::move (steps)),
                   session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("{what}: could not be applied").replace ("{what}", what);
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    refreshClips();
    arrangementView_.selectClip (newClip);
    statusText_ = TRANS ("clip: {what}").replace ("{what}", what);
    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::pasteClip()
{
    if (view_ != View::arrangement || arrangement_ == nullptr || ! clipClipboard_.valid)
        return;

    // Onto the selected clip's track (else where it was copied from), at the playhead.
    auto track = session_.project.trackOf (arrangementView_.selectedClip());

    if (! track.has_value() && session_.project.findTrack (clipClipboard_.track) != nullptr)
        track = clipClipboard_.track;

    if (! track.has_value())
    {
        statusText_ = TRANS ("paste: select a clip on the target track");
        updateStatus();
        return;
    }

    placeClipCopy (clipClipboard_.clip,
                   clipClipboard_.pattern.has_value() ? &*clipClipboard_.pattern : nullptr,
                   *track, arrangement_->positionSamples(), "pasted");
}

void MainComponent::copyClipTo (model::ClipId clipId, int track, model::Placement placement)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto& tracks = session_.project.tracks();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || track < 0 || track >= (int) tracks.size())
        return;

    const auto& target = tracks[(std::size_t) track];

    if (target.kind == model::TrackKind::normal
        && (clip->content.kind == model::ContentKind::Audio) != target.audioTrack)
    {
        statusText_ = clip->content.kind == model::ContentKind::Audio
                          ? TRANS ("arrangement: audio clips go on an audio track")
                          : TRANS ("arrangement: MIDI clips go on a MIDI track");
        updateStatus();
        refreshArrangement();
        return;
    }

    const auto source = *clip;
    std::optional<model::Pattern> pattern;

    if (source.content.kind == model::ContentKind::Pattern)
        if (const auto* found = session_.project.findPattern (source.content.id))
            pattern = *found;

    placeClipCopy (source, pattern.has_value() ? &*pattern : nullptr, target.id, placement.start,
                   TRANS ("copied"));
}

void MainComponent::duplicateTimeSelection()
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto start = arrangementView_.timeSelectionStart();
    const auto end = arrangementView_.timeSelectionEnd();
    const auto length = end - start;
    const auto chosen = arrangementView_.timeSelectionTracks();

    if (length <= 0 || chosen.empty())
        return;

    // One undo step: clear the destination, then the copies (ADR 0051).
    auto steps = rangeDuplicateSteps (session_.project, start, end, chosen);
    const bool copies = ! steps.empty();

    const auto label = barRangeLabel (start, end);

    if (! copies)
    {
        statusText_ = TRANS ("selection: nothing under {range}").replace ("{range}", label);
        updateStatus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::CommandGroup> ("DuplicateTime", std::move (steps)), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("selection: the copy could not be placed");
        updateStatus();
        return;
    }

    rebuildArrangement();
    arrangementView_.setTimeSelection (end, end + length);   // the next CTRL+D continues
    refreshDetailPanel();
    saveSession();
    statusText_ = TRANS ("selection: duplicated {range}").replace ("{range}", label);
    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::duplicateSelectedClip()
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto id = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (id);
    const auto track = session_.project.trackOf (id);

    if (clip == nullptr || ! track.has_value())
    {
        statusText_ = TRANS ("duplicate: select a clip");
        updateStatus();
        return;
    }

    const auto source = *clip;
    const model::Pattern* pattern = source.content.kind == model::ContentKind::Pattern
                                        ? session_.project.findPattern (source.content.id)
                                        : nullptr;
    std::optional<model::Pattern> patternCopy;

    if (pattern != nullptr)
        patternCopy = *pattern;   // the command group adds a pattern: do not point into the project

    placeClipCopy (source, patternCopy.has_value() ? &*patternCopy : nullptr, *track,
                   source.placement.start + source.placement.length, "duplicated");
}

void MainComponent::deleteSelectedTracks()
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    auto selection = arrangementView_.selectedTracks();

    if (selection.empty() && lastTrack_ >= 0)
        selection.push_back (lastTrack_);

    if (selection.empty())
    {
        statusText_ = TRANS ("arrangement: select a track, clip or range to delete");
        updateStatus();
        return;
    }

    const auto& tracks = session_.project.tracks();
    const auto count = selection.size();
    const auto name = selection.front() >= 0
                          && selection.front() < (int) tracks.size()
                          ? juce::String::fromUTF8 (
                                tracks[(std::size_t) selection.front()].name.c_str())
                          : juce::String ("track");

    // Keep the row where the selection started: after the rebuild the same
    // index is the next track below it, or the new last track.
    const int target = std::min (selection.front(), (int) tracks.size() - 1);
    auto command = makeRemoveTracks (session_.project, selection);

    if (command == nullptr)
    {
        statusText_ = count == 1
                          ? "track: cannot delete the last audio/MIDI track"
                          : "tracks: cannot delete every audio/MIDI track";
        updateStatus();
        return;
    }

    applyTrackEdit (std::move (command),
                    count == 1
                        ? TRANS ("track: {track} deleted").replace ("{track}", name)
                        : TRANS ("tracks: {count} deleted").replace ("{count}", juce::String ((int) count)));

    const auto& after = session_.project.tracks();

    if (! after.empty())
        selectTrack (std::clamp (target, 0, (int) after.size() - 1));
}

void MainComponent::deleteSelectedClip()
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clip = arrangementView_.selectedClip();

    if (clip == 0)
    {
        statusText_ = TRANS ("arrangement: select a clip to delete");
        updateStatus();
        return;
    }

    undo_.execute (std::make_unique<model::RemoveClip> (clip),
                   session_.project);

    if (session_.project.findClip (clip) != nullptr)
    {
        statusText_ = TRANS ("arrangement: the clip could not be deleted");
        updateStatus();
        return;
    }

    rebuildArrangement();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    statusText_ = TRANS ("arrangement: clip deleted");
    refreshPianoRoll();

    if (! saveSession())
    {
        grabKeyboardFocus();
        return;
    }

    updateStatus();
    grabKeyboardFocus();
}

std::int64_t MainComponent::nextFreeTrackStart (const model::Track& track) const
{
    std::int64_t end = 0;

    for (const auto clipId : track.clipOrder)
        if (const auto* clip = session_.project.findClip (clipId))
            end = std::max (end, clip->placement.start + clip->placement.length);

    const double bar = samplesPerBar();

    if (bar > 0.0)
        return (std::int64_t) std::llround (std::ceil ((double) end / bar) * bar);

    return end;
}

MainComponent::EditSnapshot MainComponent::captureEditSnapshot() const
{
    const auto& tracks = session_.project.tracks();
    std::size_t clipCount = 0;

    for (const auto& track : tracks)
        clipCount += track.clipOrder.size();

    EditSnapshot snapshot;
    snapshot.placements.reserve (clipCount);

    for (const auto& track : tracks)
    {
        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = session_.project.findClip (clipId);

            if (clip == nullptr)
                continue;

            snapshot.placements.emplace_back (clipId, clip->placement);
            snapshot.loops.emplace_back (clipId, clip->loop);
            snapshot.warps.emplace_back (clipId, clip->warp);
            snapshot.contents.emplace_back (clipId, clip->content);
        }
    }

    snapshot.markers = session_.project.markers();
    snapshot.patterns = session_.project.patterns();
    snapshot.audioFiles = session_.project.audioFiles();

    for (const auto& track : tracks)
        snapshot.automation.push_back (track.automationLanes);

    for (const auto& track : tracks)
        // A drum pad's file is engine build input too; its knobs are not.
        if (isMultiSampleInstrumentKey (track.instrument))
        {
            std::string files = track.instrument + "|" + track.arp + "|"
                              + midiFxStructureKey (track.midiFx);

            for (const auto& zone : decodeZones (track.pluginState))
                files += "|" + zone.path;

            snapshot.instruments.push_back (files);
        }
        else if (isDrumRackInstrumentKey (track.instrument))
        {
            std::string files = track.instrument + "|" + track.arp + "|"
                              + midiFxStructureKey (track.midiFx);

            for (const auto& pad : decodeDrumKit (track.pluginState))
                files += "|" + pad.path;

            snapshot.instruments.push_back (files);
        }
        else
        {
            // Only the chain's shape is build input: a knob edit reaches the
            // running node through the atomics and must not rebuild.
            snapshot.instruments.push_back (track.instrument + "|" + track.arp + "|"
                                            + midiFxStructureKey (track.midiFx));
        }

    // The master's devices (ADR 0123) are build input like any track's.
    std::vector<const model::Track*> deviceTracks;

    for (const auto& track : tracks)
        deviceTracks.push_back (&track);

    deviceTracks.push_back (&session_.project.masterTrack());

    for (const auto* deviceTrack : deviceTracks)
    {
        const auto& track = *deviceTrack;

        // A built-in device's state is applied live (PhlyRack::syncStates),
        // so a knob undo must not count as a graph change.
        auto inserts = track.inserts;

        for (auto& insert : inserts)
            if (isPhlyKey (insert.key))
                insert.state.clear();
            else if (insert.key == sidechainKey)   // only the source is wiring
                insert.state = std::to_string (decodeSidechain (insert.state).source);

        snapshot.inserts.push_back (std::move (inserts));
    }

    for (const auto* track : deviceTracks)
    {
        auto strip = track->strip;
        strip.eq.state.clear();
        strip.comp.state.clear();
        snapshot.strips.push_back (std::move (strip));
    }

    for (const auto& track : tracks)
        snapshot.muteSolo.push_back ((track.mute ? 1 : 0) | (track.solo ? 2 : 0));
    for (const auto& track : tracks)
        snapshot.trackOrder.push_back (track.id);

    for (const auto& track : tracks)
    {
        snapshot.gains.push_back (track.gainDb);
        snapshot.pans.push_back (track.pan);
        snapshot.outputs.push_back (track.output);
        snapshot.sends.push_back (track.sends);
    }

    snapshot.tempo = session_.project.tempo();
    snapshot.meter = session_.project.timeSignature();
    snapshot.masterGainDb = session_.project.masterGainDb();

    for (const auto& track : tracks)
        snapshot.freezes.push_back (track.freeze);

    return snapshot;
}

bool MainComponent::selectedClipLoopContext (const model::Clip*& clip,
                                              std::int64_t& contentSamples,
                                              double& samplesPerBeat)
{
    clip = nullptr;
    contentSamples = 0;
    samplesPerBeat = 0.0;

    if (view_ != View::arrangement || arrangement_ == nullptr)
        return false;

    clip = session_.project.findClip (arrangementView_.selectedClip());

    if (clip == nullptr)
    {
        statusText_ = TRANS ("loop: select a clip first");
        updateStatus();
        return false;
    }

    const auto* content = session_.bank.find (clip->content.id);

    samplesPerBeat = sampleRate_ * 60.0 / session_.project.tempo();
    contentSamples = clipContentSamples (*clip);

    if (clip->content.kind != model::ContentKind::Audio && content == nullptr)
    {
        statusText_ = TRANS ("loop: clip has no content");
        updateStatus();
        return false;
    }

    if (! (samplesPerBeat > 0.0) || contentSamples <= 1)
    {
        statusText_ = TRANS ("loop: clip content is too short");
        updateStatus();
        return false;
    }

    return true;
}

std::int64_t MainComponent::clipContentSamples (const model::Clip& clip) const
{
    if (clip.content.kind == model::ContentKind::Audio)
    {
        // The rendered buffer is what the timeline and the editor address;
        // without a render the decoded file is the best available length.
        if (const auto key = warpKeyFor (clip, session_.project.tempo()))
            if (const auto it = audioPool_.warpBank().find (*key);
                it != audioPool_.warpBank().end())
                return it->second.buffer->numSamples();

        if (const auto it = audioPool_.bank().find (clip.content.id);
            it != audioPool_.bank().end())
            return it->second->numSamples();

        return 0;
    }

    if (const auto* content = session_.bank.find (clip.content.id))
    {
        const double samplesPerBeat = sampleRate_ * 60.0 / session_.project.tempo();
        return (std::int64_t) std::llround (content->lengthBeats * samplesPerBeat);
    }

    return 0;
}

void MainComponent::syncTempoControl()
{
    const auto meter = session_.project.timeSignature();
    meterButton_.setButtonText (juce::String (meter.numerator) + "/" + juce::String (meter.denominator));
    clickTempo_.store (session_.project.tempo(), std::memory_order_relaxed);
    tempoSlider_.setValue (session_.project.tempo(),
                           juce::dontSendNotification);
}

void MainComponent::showMeterMenu()
{
    static constexpr model::TimeSignature meters[] { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 },
                                                     { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
    const auto current = session_.project.timeSignature();
    juce::PopupMenu menu;
    int id = 1;

    for (const auto& meter : meters)
        menu.addItem (id++, juce::String (meter.numerator) + "/" + juce::String (meter.denominator),
                      true, meter == current);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&meterButton_),
                        [this] (int result)
                        {
                            if (result > 0 && result <= (int) std::size (meters))
                                applyTimeSignature (meters[result - 1]);
                        });
}

void MainComponent::applyTimeSignature (model::TimeSignature meter)
{
    if (meter == session_.project.timeSignature())
        return;

    undo_.execute (std::make_unique<model::SetTimeSignature> (meter), session_.project);

    if (! (meter == session_.project.timeSignature()))
    {
        statusText_ = TRANS ("time signature: that one could not be applied");
        updateStatus();
        return;
    }

    // Clips stay where they are in time; the bars and the grid move around them.
    rebuildArrangement();
    refreshPianoRoll();
    syncTempoControl();

    statusText_ = TRANS ("time signature: {meter}")
                      .replace ("{meter}", juce::String (meter.numerator) + "/"
                                                + juce::String (meter.denominator));
    updateStatus();
    (void) saveSession();
}

void MainComponent::commitTempo (double bpm)
{
    if (! (bpm > 0.0) || std::abs (bpm - session_.project.tempo()) < 0.001)
        return;

    // Rescale every sample position with the tempo so the music stays on
    // its bars; one undo step (ADR 0036).
    if (auto command = makeTempoChange (session_.project, bpm))
        undo_.execute (std::move (command), session_.project);

    const double applied = session_.project.tempo();

    if (std::abs (applied - bpm) > 1.0e-6)
    {
        statusText_ = TRANS ("tempo: that value could not be applied");
        updateStatus();
        syncTempoControl();
        return;
    }

    rebuildArrangement();

    refreshPianoRoll();
    syncTempoControl();

    statusText_ = TRANS ("tempo: {bpm} BPM  ·  next bar"_u)
                      .replace ("{bpm}", juce::String (applied, 1));

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::commitLoopChange (model::ClipId clipId, const model::Loop& loop,
                                      double samplesPerBeat)
{
    undo_.execute (std::make_unique<model::SetLoop> (clipId, loop),
                   session_.project);

    const auto* updated = session_.project.findClip (clipId);

    if (updated == nullptr || ! (updated->loop == loop))
    {
        statusText_ = TRANS ("loop: that change could not be applied");
        updateStatus();
        return;
    }

    // Loop points change scheduling in both engines; the session is stopped
    // while the arrangement is visible, so rebuilding it here is safe.
    refreshClips();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    statusText_ = loop.enabled
        ? TRANS ("loop: {start} – {end} beats"_u)
              .replace ("{start}", juce::String (loop.start / samplesPerBeat, 2))
              .replace ("{end}", juce::String (loop.end / samplesPerBeat, 2))
        : TRANS ("loop: off");

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::selectClipTake (int row)
{
    if (view_ != View::arrangement || arrangement_ == nullptr || row <= 0)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* before = session_.project.findClip (clipId);

    // A stale chip (the list moved under the click) is a no-op, not an undo
    // entry: the panel's rows are advisory, the project is the truth.
    if (before == nullptr || row > (int) before->takes.size())
    {
        statusText_ = TRANS ("takes: select a clip first");
        updateStatus();
        return;
    }

    const auto target = before->takes[(std::size_t) (row - 1)];   // copy: the command swaps it in

    undo_.execute (std::make_unique<model::SwitchClipTake> (clipId, row - 1),
                   session_.project);

    const auto* after = session_.project.findClip (clipId);

    if (after == nullptr || ! (after->content == target.content)
        || ! (after->placement == target.placement))
    {
        statusText_ = TRANS ("takes: that take would overlap a neighbour");
        updateStatus();
        return;
    }

    // The engine's clip table carries the content ref, so a swap needs a
    // rebuild.
    refreshClips();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    refreshPianoRoll();
    refreshDetailPanel();

    statusText_ = TRANS ("takes: now playing {take}  ·  {count} takes"_u)
                      .replace ("{take}",
                                after->content.kind == model::ContentKind::Pattern
                                    ? "P"_u + juce::String (after->content.id)
                                    : juce::String (after->content.id))
                      .replace ("{count}", juce::String ((int) after->takes.size() + 1));

    if (! saveSession())
    {
        grabKeyboardFocus();
        return;
    }

    updateStatus();
    grabKeyboardFocus();
}

void MainComponent::trimSelectedAudioClip (std::int64_t from, std::int64_t to)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return;

    const auto contentSamples = clipContentSamples (*clip);

    if (contentSamples <= 0)
    {
        statusText_ = TRANS ("trim: audio is not loaded");
        updateStatus();
        return;
    }

    from = std::clamp<std::int64_t> (from, 0, contentSamples);
    to = std::clamp<std::int64_t> (to, 0, contentSamples);

    if (to <= from)
    {
        statusText_ = TRANS ("trim: select a range in the waveform");
        updateStatus();
        return;
    }

    auto placement = clip->placement;
    placement.offset = from;
    placement.length = to - from;

    // Growing the clip must not run into the next one on the track. Trim the
    // selection at that boundary rather than fail the whole edit.
    if (const auto trackId = session_.project.trackOf (clipId))
        if (const auto* track = session_.project.findTrack (*trackId))
        {
            auto nextStart = std::numeric_limits<std::int64_t>::max();

            for (const auto id : track->clipOrder)
                if (const auto* other = session_.project.findClip (id);
                    other != nullptr && other->placement.start > placement.start)
                    nextStart = std::min (nextStart, other->placement.start);

            if (nextStart != std::numeric_limits<std::int64_t>::max())
                placement.length = std::max<std::int64_t> (
                    1, std::min (placement.length, nextStart - placement.start));
        }

    undo_.execute (std::make_unique<model::SetPlacement> (clipId, placement),
                   session_.project);

    const auto* updated = session_.project.findClip (clipId);

    if (updated == nullptr || updated->placement != placement)
    {
        statusText_ = TRANS ("trim: edit blocked");
        updateStatus();
        return;
    }

    // The placement slice is in rendered-content samples: the warped buffer
    // may already be cached, so no new render is needed for a plain trim.
    refreshClips();
    refreshDetailPanel();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    statusText_ = TRANS ("trim: {seconds} s  ·  {from} – {to} samples"_u)
                      .replace ("{seconds}", juce::String ((double) placement.length / sampleRate_, 2))
                      .replace ("{from}", juce::String (placement.offset))
                      .replace ("{to}", juce::String (placement.offset + placement.length));

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::loopSelectedAudioClip (std::int64_t from, std::int64_t to)
{
    const model::Clip* clip = nullptr;
    std::int64_t contentSamples = 0;
    double samplesPerBeat = 0.0;

    if (! selectedClipLoopContext (clip, contentSamples, samplesPerBeat))
        return;

    if (clip->content.kind != model::ContentKind::Audio)
        return;

    from = std::clamp<std::int64_t> (from, 0, contentSamples);
    to = std::clamp<std::int64_t> (to, 0, contentSamples);

    if (to <= from)
    {
        statusText_ = TRANS ("loop: select a range in the waveform");
        updateStatus();
        return;
    }

    const model::Loop loop { true, from, to };

    if (! model::isValid (loop))
    {
        statusText_ = TRANS ("loop: selection would leave an empty loop");
        updateStatus();
        return;
    }

    commitLoopChange (clip->id, loop, samplesPerBeat);
}

void MainComponent::applyClipWarp (model::ClipWarp warp)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return;

    if (warp == clip->warp)
    {
        statusText_ = TRANS ("warp: no change");
        updateStatus();
        return;
    }

    // A file shorter than the stretcher's analysis window has no render: the
    // model would be rescaled while playback fell back to the plain buffer.
    // Refuse instead, with the same threshold warpBuffer() applies.
    // Manual stretch is part of the effective ratio (ADR 0094).
    const double ratio = warp.enabled
        ? warp.originalBpm / session_.project.tempo() * warp.stretch : 1.0;

    if (warp.enabled && (std::abs (ratio - 1.0) > 1.0e-6 || ! warp.markers.empty()))
    {
        const auto it = audioPool_.bank().find (clip->content.id);

        if (it != audioPool_.bank().end()
            && ! markersRenderable (it->second->numSamples(), ratio, warp.markers, sampleRate_))
        {
            statusText_ = TRANS ("warp: clip or anchor segment is too short to stretch");
            updateStatus();
            return;
        }
    }

    auto command = makeWarpChange (session_.project, clipId, warp);

    if (command == nullptr)
    {
        statusText_ = TRANS ("warp: the original BPM is out of range");
        updateStatus();
        return;
    }

    undo_.execute (std::move (command), session_.project);

    const auto* updated = session_.project.findClip (clipId);

    // The command may nudge anchor contents to keep them strictly increasing,
    // so compare the fields the user set, not the whole struct (ADR 0094).
    if (updated == nullptr
        || updated->warp.enabled != warp.enabled
        || updated->warp.originalBpm != warp.originalBpm
        || updated->warp.stretch != warp.stretch
        || updated->warp.transpose != warp.transpose)
    {
        statusText_ = TRANS ("warp: that change could not be applied");
        updateStatus();
        return;
    }

    // The warped buffer is rendered by AudioPool::sync inside the rebuild;
    // until it exists the player falls back to the plain file.
    refreshClips();
    refreshDetailPanel();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    if (warp.enabled)
    {
        statusText_ = TRANS ("warp: on at {bpm} BPM  ·  x{ratio}"_u)
                          .replace ("{bpm}", juce::String (warp.originalBpm, 1))
                          .replace ("{ratio}", juce::String (ratio, 3))
                      + (warp.markers.empty()
                             ? juce::String()
                             : "  ·  "_u
                                   + TRANS ("{count} anchors")
                                         .replace ("{count}", juce::String (warp.markers.size())));
    }
    else
    {
        statusText_ = TRANS ("warp: off");
    }

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::anchorsFromDetectedOnsets (float sensitivity)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return;

    if (! clip->warp.enabled)
    {
        statusText_ = TRANS ("anchors: turn warp on first");
        updateStatus();
        return;
    }

    // Only the slice the clip actually plays: an anchor outside the placement
    // would stretch audio nobody hears.
    auto onsets = detectSliceMarkers (sensitivity);
    std::erase_if (onsets, [clip] (std::int64_t sample)
    {
        return sample < clip->placement.offset
            || sample >= clip->placement.offset + clip->placement.length;
    });

    if (onsets.empty())
    {
        statusText_ = TRANS ("anchors: no onsets to pin");
        updateStatus();
        return;
    }

    const double tempo = session_.project.tempo();
    const double ratio = warpRatio (*clip, tempo);
    const double samplesPerBeat = sampleRate_ * 60.0 / std::max (1.0, tempo);
    const auto bank = audioPool_.bank().find (clip->content.id);
    const auto sourceSamples = bank != audioPool_.bank().end()
        ? bank->second->numSamples() : std::int64_t { 0 };

    // A 1/16 grid over a short one-shot can leave segments below the
    // stretcher's analysis window; fall back to coarser grids instead of
    // refusing outright. The first grid that renders wins.
    std::vector<model::WarpMarker> anchors;

    for (const double beats : { 0.25, 0.5, 1.0 })
    {
        const auto grid = std::max<std::int64_t> (1, (std::int64_t) std::llround (samplesPerBeat * beats));
        anchors = anchorsFromTransients (onsets, ratio, clip->warp.markers, grid);

        if (anchors.empty())
            continue;

        if (sourceSamples <= 0 || markersRenderable (sourceSamples, ratio, anchors, sampleRate_))
            break;

        anchors.clear();
    }

    if (anchors.empty())
    {
        statusText_ = TRANS ("anchors: onsets collapse onto even a 1-beat grid");
        updateStatus();
        return;
    }

    auto warp = clip->warp;
    warp.markers = std::move (anchors);
    applyClipWarp (warp);
}

std::vector<std::int64_t> MainComponent::detectSliceMarkers (float sensitivity) const
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return {};

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return {};

    // The editor addresses rendered content: the warped buffer when there is
    // one, the decoded file otherwise.
    std::shared_ptr<const dsp::SampleBuffer> buffer;

    if (const auto key = warpKeyFor (*clip, session_.project.tempo()))
        if (const auto it = audioPool_.warpBank().find (*key); it != audioPool_.warpBank().end())
            buffer = it->second.buffer;

    if (buffer == nullptr)
        if (const auto it = audioPool_.bank().find (clip->content.id); it != audioPool_.bank().end())
            buffer = it->second;

    if (buffer == nullptr || buffer->numSamples() <= 0)
        return {};

    const auto numSamples = buffer->numSamples();
    std::vector<float> mono ((std::size_t) numSamples, 0.0f);

    for (std::size_t i = 0; i < (std::size_t) numSamples; ++i)
    {
        const auto left = i < buffer->left.size() ? buffer->left[i] : 0.0f;
        const auto right = i < buffer->right.size() ? buffer->right[i] : 0.0f;
        mono[i] = 0.5f * (left + right);
    }

    return detectTransients (mono.data(), numSamples, sampleRate_, sensitivity);
}

void MainComponent::sliceSelectedAudioClip (const std::vector<std::int64_t>& markers)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return;

    // Every piece would inherit the loop and repeat its own copy of the same
    // region; that is not what slicing means. Make the user decide first.
    if (clip->loop.enabled)
    {
        statusText_ = TRANS ("slice: turn the loop off first");
        updateStatus();
        return;
    }

    const auto segments = planSlices (clip->placement.start, clip->placement.offset,
                                      clip->placement.length, markers);

    if (segments.empty())
    {
        statusText_ = markers.empty() ? TRANS ("slice: no markers")
                                      : TRANS ("slice: markers are outside the clip");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    // Segment starts are the split points; the first one is the clip itself.
    std::vector<std::int64_t> points;
    points.reserve (segments.size() - 1);

    for (std::size_t i = 1; i < segments.size(); ++i)
        points.push_back (segments[i].start);

    auto command = makeClipSlice (session_.project, clipId, points,
                                  nextClipId (session_.project));

    if (command == nullptr)
    {
        statusText_ = TRANS ("slice: markers are not inside the clip");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("slice: edit blocked");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    refreshClips();
    refreshDetailPanel();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    // The plan has been applied: the old markers would only confuse the left
    // piece, whose placement is now just the first segment.
    sampleEditor_.clearSliceMarkers();        statusText_ = TRANS ("slice: {count} clips")
                          .replace ("{count}", juce::String (segments.size()));

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::sampleToMidi (const std::vector<std::int64_t>& markers)
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto clipId = arrangementView_.selectedClip();
    const auto* clip = session_.project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
        return;

    // İşaretler zaten content sample cinsinden gelir; görünen clip aralığını
    // beat'e çevirip dönüşümü yapıyoruz. Placement offset'i işaretlerden
    // düşülür, böylece pattern'in 0. beat'i görünen clip başına oturur.
    const double tempo = session_.project.tempo();
    const double lengthBeats = (double) clip->placement.length * tempo
                             / (60.0 * sampleRate_);

    const auto notes = notesFromOnsets (markers, clip->placement.offset,
                                        clip->placement.length, sampleRate_,
                                        tempo, lengthBeats);

    if (notes.empty())
    {
        statusText_ = TRANS ("to midi: no onsets in range");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    // Aynı sample yeni track'te çalar (pitch 60 = dosyanın kendi perdesi).
    // Dosya diskte yoksa track sessiz kalır; komut yine kurulur.
    std::string instrumentKey;
    bool sampleMissing = false;

    if (const auto* file = session_.project.findAudioFile (clip->content.id))
    {
        if (resolveProjectPath (sessionFile(), juce::String::fromUTF8 (file->path.c_str()))
                .existsAsFile())
            instrumentKey = sampleInstrumentKey (file->path);
        else
            sampleMissing = true;
    }
    else
    {
        sampleMissing = true;
    }

    const std::string trackName = instrumentKey.empty()
        ? std::string ("MIDI")
        : instrumentLabel (instrumentKey);

    std::vector<model::TrackId> before;
    before.reserve (session_.project.tracks().size());

    for (const auto& track : session_.project.tracks())
        before.push_back (track.id);

    auto command = makeSampleToMidiCommand (session_.project, clipId, notes,
                                            instrumentKey, trackName);

    if (command == nullptr)
    {
        statusText_ = TRANS ("to midi: cannot add a track");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::move (command), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("to midi: edit blocked");
        updateStatus();
        grabKeyboardFocus();
        return;
    }

    rebuildArrangement();

    if (arrangement_ == nullptr)
        return; // rebuild already reported the failure

    // Yeni track'i ve clip'ini bul: komut id'leri kendi hesapladığı için
    // geriye kalan tek yol, komut öncesi listede olmayan track'tir.
    const model::Track* createdTrack = nullptr;
    const model::Clip* createdClip = nullptr;

    for (const auto& track : session_.project.tracks())
    {
        if (std::find (before.begin(), before.end(), track.id) != before.end())
            continue;

        createdTrack = &track;

        if (! track.clipOrder.empty())
            createdClip = session_.project.findClip (track.clipOrder.front());

        break;
    }

    if (createdClip != nullptr)
        arrangementView_.selectClip (createdClip->id);

    statusText_ = TRANS ("to midi: {count} notes on {track}")
                      .replace ("{count}", juce::String ((int) notes.size()))
                      .replace ("{track}", createdTrack != nullptr
                                                ? juce::String (createdTrack->name)
                                                : juce::String (trackName));

    if (sampleMissing)
        statusText_ << "  ·  "_u << TRANS ("sample missing, silent");

    grabKeyboardFocus();

    if (! saveSession())
        return;

    updateStatus();
}

void MainComponent::setLoopEdgeAtPlayhead (bool startEdge)
{
    const model::Clip* clip = nullptr;
    std::int64_t contentSamples = 0;
    double samplesPerBeat = 0.0;

    if (! selectedClipLoopContext (clip, contentSamples, samplesPerBeat))
        return;

    const auto minLength = std::max<std::int64_t> (
        1, (std::int64_t) std::llround (samplesPerBeat));

    if (contentSamples <= minLength)
    {
        statusText_ = TRANS ("loop: clip content is shorter than one beat");
        updateStatus();
        return;
    }

    const auto position = arrangement_->positionSamples();

    if (position < clip->placement.start)
    {
        statusText_ = TRANS ("loop: playhead is before the selected clip");
        updateStatus();
        return;
    }

    const auto relative = (position - clip->placement.start) % contentSamples;
    auto loop = clip->loop;

    // A loop saved at another tempo may no longer fit the content.
    if (loop.end <= loop.start)
    {
        loop.start = 0;
        loop.end = contentSamples;
    }

    loop.start = std::clamp<std::int64_t> (loop.start, 0,
                                           contentSamples - minLength);
    loop.end = std::clamp<std::int64_t> (loop.end,
                                         loop.start + minLength,
                                         contentSamples);

    if (startEdge)
        loop.start = std::clamp<std::int64_t> (relative, 0,
                                               loop.end - minLength);
    else
        loop.end = std::clamp<std::int64_t> (relative,
                                             loop.start + minLength,
                                             contentSamples);

    loop.enabled = true;

    if (! model::isValid (loop))
    {
        statusText_ = TRANS ("loop: point would leave an empty loop");
        updateStatus();
        return;
    }

    commitLoopChange (clip->id, loop, samplesPerBeat);
}

void MainComponent::toggleSelectedLoop()
{
    const model::Clip* clip = nullptr;
    std::int64_t contentSamples = 0;
    double samplesPerBeat = 0.0;

    if (! selectedClipLoopContext (clip, contentSamples, samplesPerBeat))
        return;

    auto loop = clip->loop;

    // A pattern clip: LOOP says whether the notes repeat across the clip.
    if (clip->content.kind != model::ContentKind::Audio)
    {
        loop.enabled = false;
        loop.once = ! loop.once;
        commitLoopChange (clip->id, loop, samplesPerBeat);
        refreshPianoRoll();
        return;
    }

    if (loop.enabled)
    {
        loop.enabled = false;
    }
    else
    {
        const auto minLength = std::max<std::int64_t> (
            1, (std::int64_t) std::llround (samplesPerBeat));

        if (contentSamples <= minLength)
        {
            statusText_ = TRANS ("loop: clip content is shorter than one beat");
            updateStatus();
            return;
        }

        if (loop.end <= loop.start)
        {
            loop.start = 0;
            loop.end = contentSamples;
        }

        loop.start = std::clamp<std::int64_t> (loop.start, 0,
                                               contentSamples - minLength);
        loop.end = std::clamp<std::int64_t> (loop.end,
                                             loop.start + minLength,
                                             contentSamples);
        loop.enabled = true;
    }

    commitLoopChange (clip->id, loop, samplesPerBeat);
}

void MainComponent::undoLastEdit (bool redo)
{
    // A take still being recorded is committed first, so CTRL+Z during a take
    // removes that take (and CTRL+SHIFT+Z brings it back).

    const auto name = redo ? undo_.redoName() : undo_.undoName();

    if (name.empty())
    {
        statusText_ = redo ? TRANS ("redo: nothing to redo") : TRANS ("undo: nothing to undo");
        updateStatus();
        return;
    }

    const auto before = captureEditSnapshot();
    const auto& tracksBeforeHistory = session_.project.tracks();
    const model::TrackId selectedTrackBeforeHistory =
        lastTrack_ >= 0 && lastTrack_ < (int) tracksBeforeHistory.size()
            ? tracksBeforeHistory[(std::size_t) lastTrack_].id
            : model::TrackId {};
    const bool changed = redo ? undo_.redo (session_.project)
                              : undo_.undo (session_.project);

    if (! changed)
    {
        statusText_ = TRANS ("history: command could not be applied");
        updateStatus();
        return;
    }

    const auto after = captureEditSnapshot();
    const bool placementChanged = before.placements != after.placements;
    const bool loopChanged = before.loops != after.loops;
    const bool clipContentChanged = before.contents != after.contents;
    const bool tempoChanged = std::abs (before.tempo - after.tempo) > 1.0e-9;
    const bool meterChanged = ! (before.meter == after.meter);
    const bool trackOrderChanged = before.trackOrder != after.trackOrder;
    const bool stripsChanged = before.strips != after.strips;
    const bool masterGainChanged = std::abs (before.masterGainDb - after.masterGainDb) > 1.0e-9;
    const bool faderChanged = before.gains != after.gains || before.pans != after.pans;
    const bool routingChanged = before.outputs != after.outputs || before.sends != after.sends;
    const bool mixerChanged = faderChanged || routingChanged;
    const bool markersChanged = before.markers != after.markers;
    const bool contentChanged = before.patterns != after.patterns
                             || before.audioFiles != after.audioFiles
                             || before.automation != after.automation
                             || before.instruments != after.instruments
                             || before.inserts != after.inserts
                             || before.warps != after.warps
                             || before.freezes != after.freezes
                             || clipContentChanged;

    // Mute/solo is audibility, not topology: undoing it must not rebuild an
    // engine (that would stop playback). Push it to the faders instead.
    const bool muteSoloChanged = before.muteSolo != after.muteSolo;

    // Rebuild only the engine whose build-time snapshot is now stale. Each
    // rebuild detaches the callback and restores its own transport, so undoing
    // while the arrangement plays keeps the playhead.
    // Clips and notes alone reach the running engine without a rebuild.
    const bool onlyClips = before.automation == after.automation && before.instruments == after.instruments
                        && before.inserts == after.inserts && before.freezes == after.freezes
                        && ! tempoChanged && ! meterChanged
                        && ! trackOrderChanged && ! stripsChanged && ! routingChanged;

    if (onlyClips && (placementChanged || loopChanged || contentChanged))
        refreshClips();
    else if (placementChanged || loopChanged || tempoChanged || meterChanged || contentChanged || trackOrderChanged
        || stripsChanged || routingChanged)
        rebuildArrangement();

    phlyRack_.syncStates (session_.project);   // device knob undo/redo
    syncStripEditor();   // the strip card also lives in Mixer view (no detail panel)

    for (const auto& track : session_.project.tracks())   // sidechain knob undo/redo
        for (const auto& insert : track.inserts)
            if (auto it = sidechainControls_.find (insert.id); it != sidechainControls_.end())
                it->second->store (decodeSidechain (insert.state));

    for (const auto& track : session_.project.tracks())   // sampler knob undo/redo
        if (auto it = samplerControls_.find (track.id); it != samplerControls_.end())
            it->second->store (decodeSampler (track.pluginState));

    for (const auto& track : session_.project.tracks())   // MIDI effect knob undo/redo
        midiFxControlsFor (track);
    applyArrangementLoop();                    // loop undo/redo
    arrangementView_.repaint();                // names (rename undo) need no rebuild
    refreshDetailPanel();                      // device knobs show the restored values

    if (tempoChanged || meterChanged)
    {
        rebuildArrangement();
        syncTempoControl();
    }

    if ((placementChanged || loopChanged || tempoChanged || meterChanged || contentChanged || trackOrderChanged
         || stripsChanged)
        && arrangement_ == nullptr)
        return; // rebuildArrangement already reported the failure

    if (muteSoloChanged)
        applySilenceState();

    // Fader/pan edits are applied live by the mixer (no rebuild). An undo of a
    // snapshot recall can land here too, so push the restored values to
    // whichever engine is alive; routing/send changes already rebuilt above.
    if (faderChanged)
    {
        for (const auto& track : session_.project.tracks())
        {
            if (arrangement_ != nullptr)
            {
                arrangement_->setTrackGainDb (track.id, track.gainDb);
                arrangement_->setTrackPan (track.id, track.pan);
            }

        }
    }

    if (trackOrderChanged)
    {
        arrangementView_.setProject (&session_.project, sampleRate_, arrangementLength_);

        const auto& tracks = session_.project.tracks();
        const auto selected = std::find_if (tracks.begin(), tracks.end(),
                                            [selectedTrackBeforeHistory] (const model::Track& track)
                                            { return track.id == selectedTrackBeforeHistory; });
        if (selected != tracks.end())
            selectTrack ((int) std::distance (tracks.begin(), selected));
        else if (! tracks.empty())
            selectTrack (std::clamp (lastTrack_, 0, (int) tracks.size() - 1));

        refreshMixer();
    }

    if (stripsChanged)
        refreshMixer();

    if (mixerChanged)
        refreshMixer();

    if (masterGainChanged)
    {
        if (arrangement_ != nullptr)
            arrangement_->setMasterGainDb (after.masterGainDb);
        refreshMixer();
    }

    statusText_ = (redo ? TRANS ("redo: {what}") : TRANS ("undo: {what}"))
                      .replace ("{what}", editDisplayName (name));

    // Markers are ruler-only: repaint, never rebuild an engine.
    if (markersChanged)
        arrangementView_.repaint();

    refreshPianoRoll();

    // Refresh the view before saving: a failed save must not leave the mixer
    // or the timeline showing the pre-undo state (this environment cannot
    // write %APPDATA%, so that path is the normal one here).
    updateStatus();
    refreshViewChrome();
    refreshPositionLabel();

    (void) saveSession();

    updateStatus();
}

void MainComponent::applyArrangementLoop()
{
    // The loop lives in the project (ADR 0045); this pushes it to the player,
    // the ruler and the LOOP button.
    const auto loop = session_.project.loopRegion();
    const bool active = loop.enabled && loop.end > loop.start;

    if (arrangement_ != nullptr)
        arrangement_->setLoopRegion (active, loop.start, loop.end);

    arrangementView_.setLoopRegion (loop.enabled, loop.start, loop.end);
    loopButton_.setToggleState (active, juce::dontSendNotification);
}

juce::String MainComponent::barText (std::int64_t sample) const
{
    const auto bar = std::max (1.0, samplesPerBar());
    return "BAR " + juce::String ((int) std::floor ((double) sample / bar + 1.0e-9) + 1);
}

bool MainComponent::commitLoop (model::LoopRegion loop, const juce::String& done)
{
    if (loop == session_.project.loopRegion())
    {
        applyArrangementLoop();
        return true;
    }

    const auto depth = undo_.depth();
    undo_.execute (std::make_unique<model::SetLoopRegion> (loop), session_.project);

    if (undo_.depth() == depth)
    {
        statusText_ = TRANS ("loop: could not be applied");
        applyArrangementLoop();   // drop any ruler preview
        updateStatus();
        return false;
    }

    applyArrangementLoop();
    statusText_ = done;
    grabKeyboardFocus();

    if (saveSession())
        updateStatus();

    return true;
}

void MainComponent::editLoopFromRuler (model::LoopRegion loop, bool commit)
{
    if (! commit)
    {
        // Live while dragging: playback follows the brace, no undo entry yet.
        if (arrangement_ != nullptr)
            arrangement_->setLoopRegion (loop.enabled && loop.end > loop.start, loop.start, loop.end);

        return;
    }

    commitLoop (loop, loop.end <= loop.start
                          ? TRANS ("loop: cleared")
                          : TRANS ("loop: {from} to {to}")
                                .replace ("{from}", barText (loop.start))
                                .replace ("{to}", barText (loop.end))
                            + (loop.enabled ? juce::String() : TRANS ("  (off)")));
}

void MainComponent::setArrangementLoopIn()
{
    if (arrangement_ == nullptr)
        return;

    const auto bar = std::max<std::int64_t> (1, (std::int64_t) std::llround (samplesPerBar()));
    const auto position = arrangement_->positionSamples();
    auto loop = session_.project.loopRegion();
    loop.start = position;

    if (loop.end <= loop.start)
        loop.end = loop.start + bar;

    loop.enabled = true;
    commitLoop (loop, TRANS ("loop in at {bar}").replace ("{bar}", barText (loop.start)));
}

void MainComponent::setArrangementLoopOut()
{
    if (arrangement_ == nullptr)
        return;

    const auto bar = std::max<std::int64_t> (1, (std::int64_t) std::llround (samplesPerBar()));
    const auto position = arrangement_->positionSamples();
    auto loop = session_.project.loopRegion();
    loop.end = std::max<std::int64_t> (1, position);

    if (loop.end <= loop.start)
        loop.start = std::max<std::int64_t> (0, loop.end - bar);

    loop.enabled = true;
    commitLoop (loop, TRANS ("loop out at {bar}").replace ("{bar}", barText (loop.end)));
}

void MainComponent::toggleArrangementLoop()
{
    if (arrangement_ == nullptr)
        return;

    auto loop = session_.project.loopRegion();

    if (loop.end <= loop.start)
    {
        // No loop yet: four bars from the bar under the playhead.
        const double bar = std::max (1.0, samplesPerBar());
        const auto position = arrangement_->positionSamples();
        loop.start = (std::int64_t) std::llround (std::floor ((double) position / bar + 1.0e-9) * bar);
        loop.end = loop.start + (std::int64_t) std::llround (4.0 * bar);
        loop.enabled = false;
    }

    loop.enabled = ! loop.enabled;
    commitLoop (loop, loop.enabled ? TRANS ("loop: on") : TRANS ("loop: off"));
}

void MainComponent::loopSelectedClip()
{
    const auto* clip = session_.project.findClip (arrangementView_.selectedClip());

    if (clip == nullptr)
    {
        statusText_ = TRANS ("loop: select a clip (CTRL+L loops its span)");
        updateStatus();
        return;
    }

    commitLoop ({ true, clip->placement.start, clip->placement.start + clip->placement.length },
                TRANS ("loop: around the selected clip"));
}

void MainComponent::addMarkerAt (std::int64_t position)
{
    if (view_ != View::arrangement)
        return;

    position = std::max<std::int64_t> (0, position);
    const auto id = nextMarkerId (session_.project);
    model::Marker marker { id, position, "Marker " + std::to_string (id) };

    const auto countBefore = session_.project.markers().size();
    undo_.execute (std::make_unique<model::AddMarker> (std::move (marker)), session_.project);

    if (session_.project.markers().size() == countBefore)
    {
        statusText_ = TRANS ("marker: not added");
        updateStatus();
        return;
    }

    grabKeyboardFocus();
    arrangementView_.repaint();
    statusText_ = TRANS ("marker: added at {bar}  (double-click it to rename)")
                      .replace ("{bar}", barText (position));

    if (saveSession())
        updateStatus();
}

void MainComponent::addMarkerAtPlayhead()
{
    if (arrangement_ != nullptr)
        addMarkerAt (arrangement_->positionSamples());
}

void MainComponent::editMarker (model::MarkerId id, std::optional<std::int64_t> sample,
                                std::optional<juce::String> name)
{
    const model::Marker* found = nullptr;

    for (const auto& marker : session_.project.markers())
        if (marker.id == id)
            found = &marker;

    if (found == nullptr)
        return;

    auto edited = *found;

    if (sample.has_value())
        edited.sample = std::max<std::int64_t> (0, *sample);

    if (name.has_value())
        edited.name = name->toStdString().substr (0, 120);

    if (edited == *found)
    {
        arrangementView_.repaint();
        return;
    }

    undo_.execute (std::make_unique<model::SetMarker> (edited), session_.project);
    arrangementView_.repaint();
    statusText_ = name.has_value()
                      ? TRANS ("marker: renamed to {name}").replace ("{name}", *name)
                      : TRANS ("marker: moved to {bar}").replace ("{bar}", barText (edited.sample));
    grabKeyboardFocus();

    if (saveSession())
        updateStatus();
}

void MainComponent::deleteMarker (model::MarkerId id)
{
    const auto countBefore = session_.project.markers().size();
    undo_.execute (std::make_unique<model::RemoveMarker> (id), session_.project);

    if (session_.project.markers().size() == countBefore)
        return;

    arrangementView_.repaint();
    statusText_ = TRANS ("marker: deleted");
    grabKeyboardFocus();

    if (saveSession())
        updateStatus();
}

void MainComponent::jumpToMarker (bool next)
{
    if (arrangement_ == nullptr || session_.project.markers().empty())
        return;

    // A little slack so "previous" while playing just past a marker goes to
    // the one before it, not back to the same one.
    const auto position = arrangement_->positionSamples();
    const auto slack = (std::int64_t) std::llround (sampleRate_ * 0.25);
    const model::Marker* target = nullptr;

    for (const auto& marker : session_.project.markers())
    {
        if (next && marker.sample > position && (target == nullptr || marker.sample < target->sample))
            target = &marker;

        if (! next && marker.sample < position - slack && (target == nullptr || marker.sample > target->sample))
            target = &marker;
    }

    if (target == nullptr)
    {
        statusText_ = next ? TRANS ("marker: none after the playhead")
                           : TRANS ("marker: none before the playhead");
        updateStatus();
        return;
    }

    seekArrangement (target->sample);
    statusText_ = TRANS ("marker: {name}")
                      .replace ("{name}", juce::String::fromUTF8 (target->name.c_str()));
    updateStatus();
}

void MainComponent::removeMarkerNearPlayhead()
{
    if (view_ != View::arrangement || arrangement_ == nullptr)
        return;

    const auto position = arrangement_->positionSamples();
    const auto marker = nearestMarker (session_.project, position);
    const auto bar = std::max (1.0, samplesPerBar());

    // Removing the nearest marker from anywhere on the timeline would be
    // surprising; one bar around the playhead is the action's scope.
    if (! marker.has_value()
        || std::abs (marker->sample - position) > (std::int64_t) std::llround (bar))
    {
        statusText_ = TRANS ("marker: none within one bar of the playhead");
        updateStatus();
        return;
    }

    deleteMarker (marker->id);
}

void MainComponent::refreshArrangement()
{
    if (arrangement_ == nullptr)
    {
        arrangementView_.setPlayhead (0);

        for (int track = 0; track < (int) session_.project.tracks().size(); ++track)
            arrangementView_.setActiveClip (track, 0);

        return;
    }

    arrangementView_.setPlayhead (arrangement_->positionSamples());

    for (int track = 0; track < (int) session_.project.tracks().size(); ++track)
        arrangementView_.setActiveClip (track, arrangement_->activeClipId (track));
}

double MainComponent::samplesPerBar() const
{
    const auto meter = session_.project.timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0
                             / (double) meter.denominator;
    return sampleRate_ * 60.0 / session_.project.tempo() * beatsPerBar;
}

void MainComponent::setPlaying (bool shouldPlay)
{
    if (arrangement_ == nullptr)
        return;

    // No rewind here: the player restarts from the top when the playhead sits
    // exactly on the end, and plays from the playhead when it is past it.
    arrangement_->setPlaying (shouldPlay);
    playing_ = shouldPlay;
    refreshTransport();
}

void MainComponent::togglePlayFromOrigin()
{
    if (playing_)
    {
        stopAll();
        return;
    }

    // The device opens after the window (startup report): Play before it is ready
    // waits for it instead of starting a transport that would not move (the
    // engine only advances in the device's callback).
    if (audioWait_ != AudioWait::ready)
    {
        if (audioWait_ == AudioWait::failed)
        {
            statusText_ = TRANS ("audio: no device - FILE > Audio Settings");
            updateStatus();
            return;
        }

        if (playWhenReady_)
        {
            playWhenReady_ = false;
            statusText_ = TRANS ("audio: play cancelled - the device is still opening");
        }
        else
        {
            playWhenReady_ = true;
            statusText_ = TRANS ("audio: opening the device - play starts when it is ready");
        }

        updateStatus();
        return;
    }

    // Always from the marker the user set, never from where the last run ended.
    returnToPlayOrigin();
    setPlaying (true);
}

void MainComponent::returnToPlayOrigin()
{
    if (playOriginIsClip_)
    {
        if (const auto* clip = session_.project.findClip (arrangementView_.selectedClip()))
            playOrigin_ = clip->placement.start;
        else
            playOriginIsClip_ = false;
    }

    const auto origin = playOrigin_;
    const bool fromClip = playOriginIsClip_;
    seekArrangement (origin);
    playOriginIsClip_ = fromClip;
}

void MainComponent::stopAll()
{
    playWhenReady_ = false;   // Stop cancels a Play that is waiting for the device
    setPlaying (false);
    returnToPlayOrigin();
    refreshArrangement();
    refreshPositionLabel();
}

void MainComponent::refreshTransport()
{
    const bool hasEngine = arrangement_ != nullptr;

    playButton_.setActive (playing_);
    playButton_.setEnabled (hasEngine);
    stopButton_.setEnabled (playing_ || hasEngine);
    refreshPositionLabel();
}

void MainComponent::refreshPositionLabel()
{
    std::int64_t position = 0;
    bool hasPosition = false;

    if (arrangement_ != nullptr)
    {
        position = arrangement_->positionSamples();
        hasPosition = true;
    }

    if (! hasPosition)
    {
        positionLabel_.setText (TRANS ("BAR {bar}   BEAT {beat}")
                                    .replace ("{bar}", "001")
                                    .replace ("{beat}", "1.1"),
                                juce::dontSendNotification);
        return;
    }

    const double tempo = session_.project.tempo();
    const auto meter = session_.project.timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0
                             / (double) meter.denominator;
    const double samplesPerBeat = sampleRate_ * 60.0 / tempo;
    const double beat = (double) position / samplesPerBeat;

    // A bar-snapped seek lands on an integer sample, which is usually a
    // fraction of a sample away from the exact beat grid. Without this
    // tolerance the display shows "BAR 002 BEAT 4.4" for the start of bar 3.
    constexpr double boundaryEpsilon = 1.0e-3;   // in beats
    double barIndex = std::floor (beat / beatsPerBar);
    double beatInBar = beat - barIndex * beatsPerBar;

    if (beatsPerBar - beatInBar < boundaryEpsilon)
    {
        ++barIndex;
        beatInBar = 0.0;
    }

    int beatNumber = (int) std::floor (beatInBar) + 1;
    double beatFraction = beatInBar - std::floor (beatInBar);

    if (1.0 - beatFraction < boundaryEpsilon)
    {
        ++beatNumber;
        beatFraction = 0.0;
    }

    const int sixteenth = (int) std::floor (beatFraction * 4.0) + 1;

    positionLabel_.setText (TRANS ("BAR {bar}   BEAT {beat}.{sixteenth}")
                                .replace ("{bar}", juce::String ((int) barIndex + 1).paddedLeft ('0', 3))
                                .replace ("{beat}", juce::String (beatNumber))
                                .replace ("{sixteenth}", juce::String (sixteenth)),
                            juce::dontSendNotification);
}

void MainComponent::updateStatus()
{
    status_.setText (statusText_, juce::dontSendNotification);

    // Every edit ends in a status update, so this is where the title's
    // asterisk appears or goes. The comparison serialises the project, so it
    // only runs on a change of answer, not on every repaint.
    if (projectHasUnsavedChanges() != windowDirty_)
    {
        windowDirty_ = ! windowDirty_;
        refreshWindowTitle();
    }
}

void MainComponent::timerCallback()
{
    pollFreeze();
    // Stopping the transport ends an audio take, like Live. Nothing is
    // finished before the first block has been written, so the play request
    // and the callback have time to agree about the start position.
    if (audioRecording_ && arrangement_ != nullptr && ! arrangement_->isPlaying()
        && anyTakeStarted())
        finishAudioRecording();

    // Punch out (ADR 0076): the audio thread reports that the window is
    // written out, and the take closes here while playback carries on.
    if (audioRecording_ && punchDone_.exchange (false, std::memory_order_relaxed))
        finishAudioRecording();

    // MIDI CC automation (ADR 0083): the MIDI thread only enqueues. Resolve
    // and apply here; the pass closes when the arrangement stops, so a ride is
    // one undo step however many controller messages it took.
    drainCCQueue();

    const bool ccPlaying = arrangement_ != nullptr && arrangement_->isPlaying();

    if (ccWasPlaying_ && ! ccPlaying)
        commitCCTake();

    ccWasPlaying_ = ccPlaying;

    const auto peakLeft = peakLeft_.exchange (0.0f, std::memory_order_relaxed);
    const auto peakRight = peakRight_.exchange (0.0f, std::memory_order_relaxed);
    const auto previousLevel = meterLevel_;
    const auto previousLeft = meterLevelLeft_;
    const auto previousRight = meterLevelRight_;
    const auto previousHoldLeft = meterHoldLeft_;
    const auto previousHoldRight = meterHoldRight_;

    meterLevelLeft_ = std::max (peakLeft, meterLevelLeft_ * 0.84f);
    meterLevelRight_ = std::max (peakRight, meterLevelRight_ * 0.84f);

    if (meterLevelLeft_ < 0.0005f)
        meterLevelLeft_ = 0.0f;

    if (meterLevelRight_ < 0.0005f)
        meterLevelRight_ = 0.0f;

    // Peak-hold: 1.5 s at the highest recent level, then a release of about
    // 0.45 per second. Wall-clock time, not tick counts, so a stalled or
    // coalesced timer does not shorten the hold. UI thread only.
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double elapsed = lastMeterTimeMs_ > 0.0
                               ? std::clamp ((nowMs - lastMeterTimeMs_) / 1000.0, 0.0, 0.25)
                               : 0.0;
    lastMeterTimeMs_ = nowMs;

    constexpr double holdMs = 1500.0;
    constexpr float releasePerSecond = 0.45f;

    const auto updateHold = [nowMs, elapsed] (float level, float& hold,
                                              double& holdUntilMs)
    {
        if (level > hold)
        {
            hold = level;
            holdUntilMs = nowMs + holdMs;
        }
        else if (nowMs >= holdUntilMs)
        {
            hold = std::max (level, hold - (float) (releasePerSecond * elapsed));

            if (hold < 0.0005f)
                hold = 0.0f;
        }
    };

    updateHold (meterLevelLeft_, meterHoldLeft_, meterHoldUntilLeftMs_);
    updateHold (meterLevelRight_, meterHoldRight_, meterHoldUntilRightMs_);

    // Per-track meters (ADR 0097). The arrangement's meter nodes publish
    // post-fader peaks; this is the only reader, so one exchange per frame.
    const auto trackCount = (std::size_t) session_.project.tracks().size();
    const bool arrangementShown = arrangementView_.isVisible();
    std::vector<int> movedMeters;

    if (trackMeterLeft_.size() != trackCount)
    {
        trackMeterLeft_.resize (trackCount, 0.0f);
        trackMeterRight_.resize (trackCount, 0.0f);
        trackHoldLeft_.resize (trackCount, 0.0f);
        trackHoldRight_.resize (trackCount, 0.0f);
        trackHoldUntilLeftMs_.resize (trackCount, 0.0);
        trackHoldUntilRightMs_.resize (trackCount, 0.0);
    }

    const int readableTracks = arrangement_ != nullptr
                                   ? std::min ((int) trackCount, arrangement_->trackCount())
                                   : 0;

    for (int track = 0; track < (int) trackCount; ++track)
    {
        float peakL = 0.0f;
        float peakR = 0.0f;

        if (track < readableTracks)
            arrangement_->takeTrackPeak (track, peakL, peakR);

        const auto previousL = trackMeterLeft_[(std::size_t) track];
        const auto previousR = trackMeterRight_[(std::size_t) track];
        const auto previousHoldL = trackHoldLeft_[(std::size_t) track];
        const auto previousHoldR = trackHoldRight_[(std::size_t) track];

        auto& levelL = trackMeterLeft_[(std::size_t) track];
        auto& levelR = trackMeterRight_[(std::size_t) track];
        levelL = std::max (peakL, levelL * 0.84f);
        levelR = std::max (peakR, levelR * 0.84f);

        if (levelL < 0.0005f)
            levelL = 0.0f;

        if (levelR < 0.0005f)
            levelR = 0.0f;

        updateHold (levelL, trackHoldLeft_[(std::size_t) track],
                    trackHoldUntilLeftMs_[(std::size_t) track]);
        updateHold (levelR, trackHoldRight_[(std::size_t) track],
                    trackHoldUntilRightMs_[(std::size_t) track]);

        if (levelL != previousL || levelR != previousR
            || trackHoldLeft_[(std::size_t) track] != previousHoldL
            || trackHoldRight_[(std::size_t) track] != previousHoldR)
            movedMeters.push_back (track);
    }

    // Only the meters that moved: a whole repaint of the arrangement every tick
    // costs far more than everything else this timer does.
    if (arrangementShown && ! movedMeters.empty())
        arrangementView_.repaintTrackMeters (movedMeters);

    // The transport bar and the mixer keep one bar; the arrangement strip
    // uses the two channel values below.
    meterLevel_ = std::max (meterLevelLeft_, meterLevelRight_);

    // paint() owns the bar, so nothing else redraws it: without this the meter
    // is drawn once at startup and stays a dead strip for the session.
    if (meterLevel_ != previousLevel
        || meterLevelLeft_ != previousLeft
        || meterLevelRight_ != previousRight
        || meterHoldLeft_ != previousHoldLeft
        || meterHoldRight_ != previousHoldRight)
    {
        repaint (meterStrip().getSmallestIntegerContainer().expanded (2));

        // The arrangement's pinned master channel row shows the same peak.
        if (arrangementShown)
            arrangementView_.repaintMasterMeter();
    }

    // Live keyboard routing follows the selection: the queue carries the track
    // id so the audio thread never has to guess.
    liveMidi_.setTarget (liveTargetTrack());

    // Take notes arrive here, before the commit below can close the take.
    drainTakeQueue();

    // A take ends when the transport does, not only when REC is pressed again.
    {
        const bool nowCapturing = capturing();

        if (nowCapturing)
            takeLastBeat_ = playheadBeats();

        if (wasCapturing_ && ! nowCapturing && recordArmed_)
        {
            recordArmed_ = false;
            refreshRecordButton();
            commitMidiTake();
        }

        wasCapturing_ = nowCapturing;
    }

    if (pluginRack_.isScanning())
    {
        statusText_ = TRANS ("plugins: scanning {what}")
                          .replace ("{what}", pluginRack_.scanProgress());
        updateStatus();
    }

    if (const auto health = pluginRack_.pollHealth(); health.isNotEmpty())
    {
        statusText_ = health;
        updateStatus();
    }

    if (arrangement_ != nullptr)
        playing_ = arrangement_->isPlaying();

    if (view_ == View::arrangement)
    {
        arrangementView_.setFollowPlayback (playing_);
        refreshArrangement();
        updatePianoRollPlayhead();
    }
    else if (view_ == View::mixer)
    {
        // The master meter is the same peak the transport bar shows; nothing
        // else in the mixer changes per block.
        mixerPanel_.setMasterLevel (meterLevel_);

        const auto& tracks = session_.project.tracks();

        for (std::size_t i = 0; i < tracks.size() && i < trackMeterLeft_.size(); ++i)
            mixerPanel_.setStripMeter (tracks[i].id, trackMeterLeft_[i], trackMeterRight_[i],
                                       trackHoldLeft_[i], trackHoldRight_[i]);
    }

    refreshTransport();
}

void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const int block = device != nullptr ? device->getCurrentBufferSizeSamples() : 512;
    const auto size = (std::size_t) std::max (block, 1);

    monoLeft_.assign (size, 0.0f);
    monoRight_.assign (size, 0.0f);

    // Preview scratch (message thread, before the callback runs).
    previewReady_.store (false, std::memory_order_release);
    const auto previewSize = (std::size_t) std::max (block, maxBlock_);
    previewLeft_.assign (previewSize, 0.0f);
    previewRight_.assign (previewSize, 0.0f);
    previewSampler_.prepare (sampleRate_, (int) previewSize);
    previewReady_.store (true, std::memory_order_release);

    // Metronome voices are preallocated: prepare() off the audio thread only.
    clickSource_.prepare (sampleRate_);
    clickClock_.prepare (sampleRate_);
}

void MainComponent::audioDeviceStopped()
{
}

// ---------------------------------------------------------------------------
// Live keyboard and metronome (ADR 0050)
// ---------------------------------------------------------------------------

double MainComponent::samplesPerBeat() const
{
    const double bpm = std::clamp (session_.project.tempo(), 20.0, 999.0);
    return sampleRate_ * 60.0 / bpm;
}

double MainComponent::playheadBeats() const
{
    const double spb = samplesPerBeat();

    if (! (spb > 0.0))
        return 0.0;

    const auto position = arrangement_ != nullptr ? arrangement_->positionSamples() : 0;

    return (double) position / spb;
}

model::TrackId MainComponent::liveTargetTrack() const
{
    if (! armedTracks_.empty())
        return primaryArmedTrack();

    const auto& tracks = session_.project.tracks();

    if (tracks.empty())
        return 0;

    return tracks[(std::size_t) std::clamp (lastTrack_, 0, (int) tracks.size() - 1)].id;
}

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*,
                                               const juce::MidiMessage& message)
{
    // Two producers (the MIDI device thread and the on-screen keyboard on
    // the message thread) feed single-producer queues: serialise them here.
    // Only producers take this lock; the audio thread never does (rule 1).
    const juce::SpinLock::ScopedLockType producer (midiProducerLock_);

    if (message.isNoteOn())
    {
        const int pitch = message.getNoteNumber();
        const auto velocity = (float) message.getFloatVelocity();

        liveMidi_.push (true, pitch, velocity);
        // Stamp the beat here: this thread sees the key first, and the take
        // queue is what keeps the take's vector off it (AGENTS.md rules 1-2).
        takeQueue_.push (true, pitch, velocity, playheadBeats());
        return;
    }

    if (message.isNoteOff())
    {
        liveMidi_.push (false, message.getNoteNumber(), 0.0f);
        takeQueue_.push (false, message.getNoteNumber(), 0.0f, playheadBeats());
        return;
    }

    // Panic messages from the keyboard release everything the queue holds.
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        const auto beat = playheadBeats();

        for (int pitch = 0; pitch < 128; ++pitch)
        {
            liveMidi_.push (false, pitch, 0.0f);
            takeQueue_.push (false, pitch, 0.0f, beat);
        }

        return;
    }

    // MIDI CC automation (ADR 0083): stamp the arrangement sample here and
    // let the message thread resolve the binding. The MIDI thread never reads
    // the project (AGENTS.md rule 2: queues carry the data).
    if (message.isController())
    {
        const auto sample = arrangement_ != nullptr ? arrangement_->positionSamples() : 0;
        ccQueue_.push (message.getControllerNumber(), message.getControllerValue(), sample);
    }
}

void MainComponent::handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity)
{
    // Same path as a hardware keyboard: heard live, captured by REC.
    handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (1, note, velocity));
}

void MainComponent::handleNoteOff (juce::MidiKeyboardState*, int, int note, float)
{
    handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOff (1, note));
}

void MainComponent::updateLiveMidiEnabled()
{
    liveMidi_.setEnabled (midiInput_ != nullptr || softKeyboardVisible_);
}

void MainComponent::shiftKeyOctave (int steps)
{
    const auto next = std::clamp (keyOctave_ + steps, 0, 9);

    if (next == keyOctave_)
    {            statusText_ = TRANS ("keys: octave {octave} (limit)")
                              .replace ("{octave}", juce::String (keyOctave_));
        updateStatus();
        return;
    }

    // A key held under the old octave would never get its note off: JUCE's
    // keyboard remembers the notes it started by octave, so the move waits for
    // a clean hand instead of leaving a note stuck.
    bool anyHeld = false;

    for (int note = 0; note < 128 && ! anyHeld; ++note)
        anyHeld = keyboardState_.isNoteOn (1, note);

    if (anyHeld)
    {
        statusText_ = TRANS ("keys: release the keys to change octave");
        updateStatus();
        return;
    }

    keyOctave_ = next;

    if (softKeyboard_ != nullptr)
        softKeyboard_->setKeyPressBaseOctave (keyOctave_);

    // C number, not the raw base: A plays 12 * base, and the app calls MIDI 60 C3.
    statusText_ = TRANS ("keys: A = C{octave}  (Z / X shift octave)")
                      .replace ("{octave}", juce::String (keyOctave_ - 2));
    updateStatus();
}

void MainComponent::toggleSoftKeyboard()
{
    softKeyboardVisible_ = ! softKeyboardVisible_;
    keyboardState_.allNotesOff (1);
    keysButton_.setToggleState (softKeyboardVisible_, juce::dontSendNotification);
    updateLiveMidiEnabled();
    liveMidi_.setTarget (liveTargetTrack());
    resized();

    // Typing plays notes while the keyboard has focus; other keys (SPACE,
    // CTRL+Z ...) fall through to the window.
    if (softKeyboardVisible_)
        softKeyboard_->grabKeyboardFocus();
    else
        grabKeyboardFocus();

    statusText_ = softKeyboardVisible_
                      ? TRANS ("keys: play with the mouse or A W S E D F T G Y H U J K, Z / X octave (A = C{octave})")
                            .replace ("{octave}", juce::String (keyOctave_ - 2))
                      : TRANS ("keys: hidden");
    updateStatus();
}

void MainComponent::refreshMidiInputs()
{
    const auto devices = juce::MidiInput::getAvailableDevices();

    midiInputBox_.clear (juce::dontSendNotification);
    midiInputBox_.addItem (TRANS ("MIDI OFF"), 1);

    int wanted = 1;

    for (int i = 0; i < devices.size(); ++i)
    {
        midiInputBox_.addItem (devices[i].name, i + 2);

        if (devices[i].identifier == midiDeviceId_)
            wanted = i + 2;
    }

    midiInputBox_.setSelectedId (wanted, juce::dontSendNotification);

    // Reopening keeps a remembered device working; the settings file is not
    // touched again (nothing changed).
    openMidiInput (wanted == 1 ? juce::String() : devices[wanted - 2].identifier,
                   false);

    if (wanted == 1 && midiDeviceId_.isNotEmpty())
    {
        // The remembered device is gone: forget it so the next start is silent
        // instead of looking for something that is not there.
        midiDeviceId_.clear();
    }
}

void MainComponent::openMidiInput (const juce::String& identifier, bool save)
{
    midiInput_.reset();
    updateLiveMidiEnabled();
    midiDeviceId_ = identifier;

    if (identifier.isEmpty())
    {
        midiInputBox_.setSelectedId (1, juce::dontSendNotification);
        midiInputBox_.setTooltip (TRANS ("MIDI keyboard is off"));

        if (save)
        {
            statusText_ = TRANS ("midi: off");
            updateStatus();
            (void) saveSettings();
        }

        return;
    }

    const auto devices = juce::MidiInput::getAvailableDevices();

    for (int i = 0; i < devices.size(); ++i)
    {
        if (devices[i].identifier != identifier)
            continue;

        midiInput_ = juce::MidiInput::openDevice (identifier, this);

        if (midiInput_ == nullptr)
        {
            statusText_ = TRANS ("midi: {device} could not be opened")
                              .replace ("{device}", devices[i].name);
            midiInputBox_.setTooltip (statusText_);
            updateStatus();
            return;
        }

        midiInput_->start();
        updateLiveMidiEnabled();
        midiInputBox_.setSelectedId (i + 2, juce::dontSendNotification);
        midiInputBox_.setTooltip (TRANS ("MIDI in: {device}").replace ("{device}", devices[i].name));

        if (save)
        {
            statusText_ = TRANS ("midi: {device}").replace ("{device}", devices[i].name);
            updateStatus();
            (void) saveSettings();
        }

        return;
    }

    statusText_ = TRANS ("midi: device not found");
    updateStatus();
}

void MainComponent::setClickEnabled (bool on)
{
    clickEnabled_ = on;
    clickButton_.setToggleState (on, juce::dontSendNotification);

    // A metronome that forgets it was on is a surprise at the next start, so
    // say so when the preference could not be written.
    const bool saved = saveSettings();

    statusText_ = on ? TRANS ("click: on (hears only)") : TRANS ("click: off");

    if (! saved)
        statusText_ << "  ·  "_u << TRANS ("settings not saved");

    updateStatus();
}

std::int64_t MainComponent::countInSamples() const
{
    if (preCountBars_ <= 0)
        return 0;

    // A bar is numerator * 4 / denominator quarter notes, so 6/8 is three
    // beats (Project.h), and samplesPerBeat() is one quarter note.
    const auto meter = session_.project.timeSignature();
    const auto barBeats = (double) meter.numerator * 4.0 / (double) meter.denominator;
    const auto samples = (double) preCountBars_ * barBeats * samplesPerBeat();

    return samples > 0.0 ? (std::int64_t) std::llround (samples) : 0;
}

void MainComponent::setPreCountBars (int bars)
{
    preCountBars_ = juce::jlimit (0, 2, bars);

    // Like CLICK: a preference that must survive the next launch, and one worth
    // saying out loud when it could not be written.
    const bool saved = saveSettings();

    statusText_ = preCountBars_ == 0
        ? TRANS ("count-in: off")
        : TRANS ("count-in: {bars} before recording")
              .replace ("{bars}", preCountBars_ == 1
                                     ? TRANS ("1 bar")
                                     : TRANS ("{count} bars")
                                           .replace ("{count}", juce::String (preCountBars_)));

    if (! saved)
        statusText_ << "  ·  "_u << TRANS ("settings not saved");

    updateStatus();
}

void MainComponent::showClickMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, TRANS ("Count-in: off"), true, preCountBars_ == 0);
    menu.addItem (2, TRANS ("Count-in: 1 bar"), true, preCountBars_ == 1);
    menu.addItem (3, TRANS ("Count-in: 2 bars"), true, preCountBars_ == 2);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&clickButton_),
                        [this] (int result)
    {
        if (result > 0)
            setPreCountBars (result - 1);
    });
}

juce::Rectangle<float> MainComponent::meterStrip() const
{
    return { (float) transportPanel_.getRight() - 74.0f,
             (float) transportPanel_.getCentreY() - 1.5f,
             64.0f, 3.0f };
}

void MainComponent::setMonitorEnabled (bool on)
{
    monitorEnabled_.store (on, std::memory_order_relaxed);
    monitorButton_.setToggleState (on, juce::dontSendNotification);
    applyMonitorRouting();

    statusText_ = on ? TRANS ("monitor: armed track hears the input")
                     : TRANS ("monitor: off");
    updateStatus();
}

void MainComponent::setPunchEnabled (bool on)
{
    punch_.store (on, std::memory_order_relaxed);
    punchButton_.setToggleState (on, juce::dontSendNotification);

    const auto loop = session_.project.loopRegion();

    // The switch is on even when it cannot be used yet: the status line says
    // what is missing, and marking the region afterwards needs no second
    // click. REC then explains the same thing instead of starting a take.
    if (! on)
        statusText_ = TRANS ("punch: off");
    else if (loop.end <= loop.start)
        statusText_ = TRANS ("punch: on - mark a region first (drag in the ruler's loop strip, or SHIFT+L)");
    else
        statusText_ = TRANS ("punch: on - audio records {from} - {to}")
                          .replace ("{from}", barText (loop.start))
                          .replace ("{to}", barText (loop.end))
                      + (loop.enabled ? TRANS (" - turn loop off (SHIFT+L) first")
                                      : juce::String());

    updateStatus();
}

void MainComponent::applyMonitorRouting()
{
    // One monitor at a time: the track armed last is the one being played into
    // (ADR 0075 keeps per-track monitoring for the multichannel step).
    if (arrangement_ != nullptr)
        arrangement_->setMonitorTrack (monitorEnabled_.load (std::memory_order_relaxed)
                                           ? primaryArmedTrack() : 0);
}

bool MainComponent::isArmed (model::TrackId id) const
{
    return id != 0 && std::find (armedTracks_.begin(), armedTracks_.end(), id) != armedTracks_.end();
}

model::TrackId MainComponent::primaryArmedTrack() const
{
    return armedTracks_.empty() ? 0 : armedTracks_.back();
}

int MainComponent::takeInputFor (model::TrackId id) const
{
    if (const auto found = takeInputs_.find (id); found != takeInputs_.end())
        return found->second;

    return 2;   // TakeInput::stereo, the behaviour before ADR 0075
}

void MainComponent::setTakeInput (model::TrackId id, int mode)
{
    const auto* track = session_.project.findTrack (id);

    if (track == nullptr)
        return;

    takeInputs_[id] = mode;

    const auto label = mode == (int) TakeInput::input1 ? TRANS ("input 1")
                     : mode == (int) TakeInput::input2 ? TRANS ("input 2")
                                                       : TRANS ("inputs 1+2 (stereo)");

    statusText_ = TRANS ("take input: {track}  ·  {input}"_u)
                      .replace ("{track}", juce::String (track->name))
                      .replace ("{input}", label);
    updateStatus();
}

void MainComponent::showTakeInputMenu (model::TrackId id)
{
    const auto* track = session_.project.findTrack (id);

    if (track == nullptr || track->kind != model::TrackKind::normal)
        return;

    const auto current = takeInputFor (id);

    juce::PopupMenu menu;
    menu.addSectionHeader (TRANS ("Input  ·  {track}"_u)
                               .replace ("{track}", juce::String (track->name)));
    menu.addItem (1, TRANS ("Input 1 (mono)"), true, current == (int) TakeInput::input1);
    menu.addItem (2, TRANS ("Input 2 (mono)"), true, current == (int) TakeInput::input2);
    menu.addItem (3, TRANS ("Inputs 1+2 (stereo)"), true, current == (int) TakeInput::stereo);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, id] (int result)
    {
        if (result >= 1 && result <= 3)
            setTakeInput (id, result - 1);
    });
}

void MainComponent::setArmedTrack (int trackIndex)
{
    const auto& tracks = session_.project.tracks();

    if (trackIndex < 0 || trackIndex >= (int) tracks.size())
    {
        armedTracks_.clear();
    }
    else
    {
        // Arming toggles, and several tracks can be armed (ADR 0075): one
        // audio take is written per armed track. Toggling one off moves the
        // keyboard back to the track armed before it.
        const auto id = tracks[(std::size_t) trackIndex].id;

        if (const auto found = std::find (armedTracks_.begin(), armedTracks_.end(), id);
            found != armedTracks_.end())
            armedTracks_.erase (found);
        else
            armedTracks_.push_back (id);
    }

    arrangementView_.setArmedTracks (armedTracks_);
    liveMidi_.setTarget (liveTargetTrack());
    applyMonitorRouting();

    if (armedTracks_.empty())
        statusText_ = TRANS ("arm: off");
    else if (armedTracks_.size() == 1)
        statusText_ = TRANS ("armed: {track}")
                          .replace ("{track}", juce::String (
                              session_.project.findTrack (primaryArmedTrack())->name));
    else
        statusText_ = TRANS ("armed: {count} tracks")
                          .replace ("{count}", juce::String ((int) armedTracks_.size()));

    updateStatus();
}

model::ClipId MainComponent::recordTargetClip() const
{
    const model::Clip* clip = session_.project.findClip (arrangementView_.selectedClip());

    // Pattern and Midi clips both hold notes; Audio clips have no pattern to
    // record into.
    if (clip == nullptr || clip->content.kind == model::ContentKind::Audio)
        return 0;

    const auto track = session_.project.trackOf (clip->id);

    if (! track.has_value() || ! isArmed (*track))
        return 0;

    // Under the playhead only: notes played somewhere else belong to a clip
    // of their own there, not folded into a clip that happens to be selected.
    if (const auto position = arrangement_ != nullptr ? arrangement_->positionSamples() : 0;
        position < clip->placement.start
        || position >= clip->placement.start + clip->placement.length)
        return 0;

    return clip->id;
}

bool MainComponent::capturing() const
{
    if (! recordArmed_ || (recordClip_ == 0 && recordNewClipTrack_ == 0))
        return false;

    return arrangement_ != nullptr && arrangement_->isPlaying();
}

bool MainComponent::startAudioRecording()
{
    auto* device = deviceManager_.getCurrentAudioDevice();

    if (audioWait_ != AudioWait::ready)
    {
        // A take cannot be queued: the input is not open, so the samples would
        // never arrive. Say which case it is rather than "no device".
        statusText_ = audioWait_ == AudioWait::failed
                        ? "record: no audio device (FILE > Audio Settings)"_u
                        : "record: the audio device is still opening - press Rec again when it is ready"_u;
        updateStatus();
        return true;   // handled: the message says why
    }

    if (device == nullptr || arrangement_ == nullptr)
        return false;

    if (device->getActiveInputChannels().countNumberOfSetBits() == 0)
    {
        statusText_ = TRANS ("record: no audio input (FILE > Audio Settings: enable an input)");
        updateStatus();
        return true;   // handled: the message says why
    }

    // Punch in/out (ADR 0076) records the marked loop region and nothing else.
    // It borrows that region instead of introducing a second one (one clip
    // model, no speculative state). Loop playback already takes a clip per
    // turn, so punch is the one-pass version and asks for loop to be off:
    // with the transport looping, a pass' last `latency` samples would be
    // captured after the wrap and land out of order in the file.
    const auto loop = session_.project.loopRegion();
    const bool punch = punch_.load (std::memory_order_relaxed);

    if (punch && loop.end <= loop.start)
    {
        statusText_ = TRANS ("record: punch is on but no region is marked (drag in the ruler's loop strip, or SHIFT+L)");
        updateStatus();
        return true;
    }

    if (punch && loop.enabled)
    {
        statusText_ = TRANS ("record: punch needs loop off (SHIFT+L) - loop recording already gives one clip per turn");
        updateStatus();
        return true;
    }

    // Takes go next to the project, in "<project> Recordings".
    // If that folder is not writable, Documents, then the temp folder.
    const auto takeName = "Take " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    juce::File folder;

    for (const auto& candidate : { sessionFile().getSiblingFile (sessionFile().getFileNameWithoutExtension()
                                                                 + " Recordings"),
                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                       .getChildFile ("PhreeDaw Recordings"),
                                   juce::File::getSpecialLocation (juce::File::tempDirectory)
                                       .getChildFile ("PhreeDaw Recordings") })
    {
        (void) candidate.createDirectory();

        // One probe file decides the folder for every take of this pass, so a
        // half-open set can never end up split across two places.
        const auto probe = candidate.getChildFile (".phreedaw-write-test");

        if (probe.create().wasOk())
        {
            probe.deleteFile();
            folder = candidate;
            break;
        }
    }

    if (! folder.isDirectory())
    {
        statusText_ = TRANS ("record: cannot write a take file next to the project");
        updateStatus();
        return true;
    }

    juce::WavAudioFormat wav;
    const auto& tracks = session_.project.tracks();

    for (auto& slot : takeSlots_)
    {
        slot.writer.store (nullptr, std::memory_order_release);
        slot.startSample.store (-1, std::memory_order_release);
        slot.frames.store (0, std::memory_order_release);
        slot.gateStart.store (-1, std::memory_order_release);
        slot.gateEnd.store (-1, std::memory_order_release);
    }

    punchDone_.store (false, std::memory_order_relaxed);
    audioTakes_.clear();

    if (! recordThread_.isThreadRunning())
        recordThread_.startThread();

    int slotIndex = 0;

    for (const auto id : armedTracks_)
    {
        if (slotIndex >= maxAudioTakes)
            break;

        const auto* track = session_.project.findTrack (id);

        if (track == nullptr)
            continue;

        auto file = folder.getNonexistentChildFile (
            takeName + " " + juce::String (track->name).retainCharacters (
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-"),
            ".wav", false);

        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

        if (stream == nullptr)
            continue;

        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                       .withSampleRate (sampleRate_)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (24));

        if (writer == nullptr)
            continue;

        AudioTake take;
        take.track = id;
        take.file = file;
        // ~3 s of FIFO at 48 kHz: the disk thread drains it long before it fills.
        take.writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (
            writer.release(), recordThread_, 1 << 17);

        takeSlots_[(std::size_t) slotIndex].mode.store (takeInputFor (id),
                                                       std::memory_order_relaxed);
        audioTakes_.push_back (std::move (take));
        ++slotIndex;
    }

    if (audioTakes_.empty())
    {
        statusText_ = TRANS ("record: no take file could be opened");
        updateStatus();
        return true;
    }

    // What the player hears is late by the graph and the device output; what
    // the input captures is late by the device input. A take is shifted back
    // by both so it lands where it was played (AGENTS.md rule 4: record path).
    recordLatency_ = std::max (0, arrangement_->latencySamples())
                   + std::max (0, device->getOutputLatencyInSamples())
                   + std::max (0, device->getInputLatencyInSamples());

    // The punch window in playhead time: the input arriving while the playhead
    // is at p holds what was played at p - latency, so the region is captured
    // one latency later, and the take is then placed back on the region with
    // no lead-in to skip (ADR 0076).
    //
    // Count-in (ADR 0078): only when the transport is starting from a stop, so
    // a take that begins mid-roll is never pushed back. The click follows the
    // transport, so playing the bars *before* the record point is the count-in;
    // the same gate then holds the writers off until the record point, which
    // keeps the counted-in bars out of the take (AGENTS.md rule 3).
    const auto recordSample = punch ? loop.start
                                    : (std::int64_t) arrangement_->positionSamples();
    const auto countIn = playing_ ? 0 : countInSamples();
    const auto countInPlan = planCountIn (recordSample, countIn);

    const auto gateStart = punch ? loop.start + (std::int64_t) recordLatency_
                                 : (countIn > 0 ? countInPlan.gateSample + (std::int64_t) recordLatency_
                                                : (std::int64_t) -1);
    const auto gateEnd = punch ? loop.end + (std::int64_t) recordLatency_ : (std::int64_t) -1;

    // A punched take is one pass over the region, so it never splits per turn.
    recordLoopLength_ = punch || ! loop.enabled || loop.end <= loop.start
                            ? 0 : loop.end - loop.start;

    // What the take is *meant* to cover, kept for the comp decision: the
    // capture itself can stop a block short of the out point (ADR 0077).
    recordPunchSpan_ = punch ? model::Placement { loop.start, loop.end - loop.start, 0 }
                             : model::Placement {};

    // Publish only after every file is open, so the callback never sees a
    // half-built set: either all armed tracks record or none does. The window
    // goes in before the writer, so the callback that sees a writer also sees
    // its gate.
    for (std::size_t i = 0; i < audioTakes_.size(); ++i)
    {
        takeSlots_[i].gateStart.store (gateStart, std::memory_order_relaxed);
        takeSlots_[i].gateEnd.store (gateEnd, std::memory_order_relaxed);
        takeSlots_[i].writer.store (audioTakes_[i].writer.get(), std::memory_order_release);
    }

    audioRecording_ = true;
    recordArmed_ = true;
    refreshRecordButton();

    if (! playing_)
    {
        // Count-in (ADR 0078): the writers are already published and their gate
        // sits in the future, so seeking back now records nothing of the run-up.
        if (countInPlan.seekSample != recordSample)
            seekArrangement (countInPlan.seekSample);

        setPlaying (true);
    }

    statusText_ = (audioTakes_.size() == 1
                       ? TRANS ("record: 1 take - press REC or stop to finish")
                       : TRANS ("record: {count} takes - press REC or stop to finish")
                             .replace ("{count}", juce::String ((int) audioTakes_.size())));

    if (audioTakes_.size() == 1)
        if (const auto* track = session_.project.findTrack (audioTakes_.front().track))
            statusText_ = TRANS ("record: audio on {track} - press REC or stop to finish")
                              .replace ("{track}", juce::String (track->name));

    if (punch)
        statusText_ = TRANS ("record: punch {from} - {to} on {tracks} - stops at the out point")
                          .replace ("{from}", barText (loop.start))
                          .replace ("{to}", barText (loop.end))
                          .replace ("{tracks}", audioTakes_.size() == 1
                                                    ? TRANS ("1 track")
                                                    : TRANS ("{count} tracks")
                                                          .replace ("{count}", juce::String ((int) audioTakes_.size())));

    if (countIn > 0)
    {
        statusText_ << "  ·  "
                    << (preCountBars_ == 1
                            ? TRANS ("1 bar count-in")
                            : TRANS ("{count} bars count-in")
                                  .replace ("{count}", juce::String (preCountBars_)));

        // A punch keeps its marked region, so there the count-in is the thing
        // that gets shorter; a plain take moves instead (see planCountIn).
        if (countInPlan.shortened)
            statusText_ << (punch ? TRANS (" (shortened: the region starts at the top)")
                                  : TRANS (" (no room before the record point: the take starts later)"));
    }

    juce::ignoreUnused (tracks);
    updateStatus();
    return true;
}

bool MainComponent::anyTakeStarted() const
{
    for (std::size_t i = 0; i < audioTakes_.size() && i < takeSlots_.size(); ++i)
        if (takeSlots_[i].writer.load (std::memory_order_acquire) != nullptr
            && takeSlots_[i].startSample.load (std::memory_order_acquire) >= 0)
            return true;

    return false;
}

void MainComponent::releaseAudioWriters()
{
    // Unpublish every take first, then wait until the audio callback has run
    // twice more (it may hold an old pointer for one block). A stopped device
    // makes no callbacks, so the bounded wait also covers that case.
    for (auto& slot : takeSlots_)
        slot.writer.store (nullptr, std::memory_order_release);

    const auto seen = callbackCount_.load (std::memory_order_acquire);
    const auto deadline = juce::Time::getMillisecondCounter() + 300;

    while (callbackCount_.load (std::memory_order_acquire) < seen + 2
           && juce::Time::getMillisecondCounter() < deadline)
        juce::Thread::sleep (1);

    for (auto& take : audioTakes_)
        take.writer.reset();   // flushes the FIFO and closes the file
}void MainComponent::finishAudioRecording()
{
    if (! audioRecording_)
        return;

    audioRecording_ = false;
    recordArmed_ = false;
    refreshRecordButton();
    releaseAudioWriters();

    const auto latency = (std::int64_t) recordLatency_;

    // Loop recording (ADR 0075): every turn of the loop becomes its own clip.
    // The length was fixed when the take started (and is 0 for a punch), so a
    // take keeps its layout even if the region is changed while it records.
    const auto loopLength = recordLoopLength_;
    bool anyGated = false;

    // Read once and forget it: the comp decision below needs this run's region,
    // and the next take must not inherit it.
    const auto punchSpan = recordPunchSpan_;
    recordPunchSpan_ = {};

    struct PlannedTake
    {
        model::TrackId track = 0;
        model::AudioFile file;
        std::vector<TakeSegment> segments;
    };

    std::vector<PlannedTake> plans;
    juce::String failure;
    model::AudioFileId poolId = 1;

    for (const auto& existing : session_.project.audioFiles())
        poolId = std::max (poolId, existing.id + 1);

    for (std::size_t i = 0; i < audioTakes_.size(); ++i)
    {
        auto& take = audioTakes_[i];
        const auto start = i < takeSlots_.size()
            ? takeSlots_[i].startSample.load (std::memory_order_acquire) : -1;
        const auto frames = i < takeSlots_.size()
            ? takeSlots_[i].frames.load (std::memory_order_acquire) : 0;

        // A punched take was gated in capture time, so its first written frame
        // already belongs on the region: there is no latency lead-in to skip,
        // and the clip starts `latency` before that frame (ADR 0076).
        const bool gated = i < takeSlots_.size()
            && takeSlots_[i].gateStart.load (std::memory_order_acquire) >= 0;

        anyGated = anyGated || gated;

        const auto placementStart = gated ? start - latency : start;
        auto segments = splitTakeIntoSegments (placementStart, frames, gated ? 0 : latency,
                                               loopLength);

        // Nothing audible: the transport never ran, or the take is shorter
        // than its own latency. The file has no content worth keeping.
        if (segments.empty())
        {
            take.file.deleteFile();
            continue;
        }

        juce::String error;
        auto probed = audioPool_.probe (take.file, error);

        if (! probed.has_value())
        {
            if (failure.isEmpty())
                failure = error;
            continue;
        }

        probed->id = poolId++;
        probed->path = projectAudioPath (take.file);

        PlannedTake plan;
        plan.track = take.track;
        plan.file = *probed;
        plan.segments = std::move (segments);
        plans.push_back (std::move (plan));
    }

    audioTakes_.clear();

    if (plans.empty())
    {
        statusText_ = failure.isNotEmpty() ? TRANS ("record: {error}").replace ("{error}", failure)
                                          : TRANS ("record: nothing recorded (was the transport playing?)");
        updateStatus();
        return;
    }

    // What a take covers is cleared before anything lands (ADR 0051): the
    // recording wins over what was under it, trimmed or split like a drop.
    // Every track's span is [first segment start, end of its last segment),
    // which is the span the take occupied on the timeline.
    std::vector<std::unique_ptr<model::Command>> steps;
    model::ClipId nextId = nextClipId (session_.project);
    std::vector<model::ClipId> added;

    /// Clips that received the take instead of being replaced (ADR 0077) and
    /// what they should be playing afterwards, checked once the group ran.
    std::vector<std::pair<model::ClipId, model::ContentRef>> comped;

    for (const auto& plan : plans)
    {
        int trackIndex = -1;

        for (int i = 0; i < (int) session_.project.tracks().size(); ++i)
            if (session_.project.tracks()[(std::size_t) i].id == plan.track)
                trackIndex = i;

        if (trackIndex < 0)
            continue;

        const auto& firstSegment = plan.segments.front();
        const auto& lastSegment = plan.segments.back();
        const model::Placement span { firstSegment.start,
                                      lastSegment.start + lastSegment.length - firstSegment.start,
                                      firstSegment.offset };

        // ADR 0077: a take that lands exactly on an existing audio clip becomes
        // a take of it, so the performance it replaced waits one click away in
        // the TAKES row instead of being cut away. Loop recording gives one
        // segment per turn, so only a single-segment take can comp.
        //
        // A punched take is measured by the region the user marked, not by the
        // frames that arrived: the gate closes on a block boundary, so a 1-bar
        // punch came back 768 samples short and matched nothing (found in the
        // window, 28 Oct). The take takes the clip's own span instead, so the
        // performance replaces the clip without resizing it.
        const auto compSpan = takeCompSpan (punchSpan, span);

        if (const auto* target = plan.segments.size() == 1
                                     ? clipForRecordedTake (session_.project, plan.track, compSpan)
                                     : nullptr)
        {
            const model::ClipId targetId = target->id;

            model::ClipTake take;
            take.content = { model::ContentKind::Audio, plan.file.id };
            take.placement = { target->placement.start, target->placement.length, 0 };   // its own 0

            steps.push_back (std::make_unique<model::AddAudioFile> (plan.file));
            steps.push_back (std::make_unique<model::AddClipTake> (targetId, take));
            comped.emplace_back (targetId, take.content);
            continue;
        }

        // Otherwise the span is cleared before anything lands (ADR 0051): the
        // recording wins over what was under it, trimmed or split like a drop.
        // The take's clip ids and the ids a split neighbour needs come from
        // one counter: separate ones collided and made the AddClip fail.
        for (auto& step : spanClearingSteps (session_.project, 0, trackIndex, span, nextId))
            steps.push_back (std::move (step));

        steps.push_back (std::make_unique<model::AddAudioFile> (plan.file));

        for (const auto& segment : plan.segments)
        {
            model::Clip clip;
            clip.id = nextId++;
            clip.content = { model::ContentKind::Audio, plan.file.id };
            clip.placement = { segment.start, segment.length, segment.offset };

            added.push_back (clip.id);
            steps.push_back (std::make_unique<model::AddClip> (plan.track, clip));
        }
    }

    if (added.empty() && comped.empty())
    {
        statusText_ = TRANS ("record: the take could not be added");
        updateStatus();
        return;
    }

    // One command for the whole pass: arming three tracks records three clips
    // and a loop records one per turn, but a single undo puts it all back.
    undo_.execute (std::make_unique<model::CommandGroup> ("RecordAudio", std::move (steps)),
                   session_.project);

    const auto addedCount = (int) std::count_if (added.begin(), added.end(),
                                                 [this] (model::ClipId id)
                                                 { return session_.project.findClip (id) != nullptr; });

    // A rejected AddClipTake (full list, or a neighbour appeared under it) must
    // not be reported as a take.
    const auto compedCount = (int) std::count_if (comped.begin(), comped.end(),
                                                  [this] (const auto& target)
                                                  {
                                                      const auto* clip = session_.project.findClip (target.first);
                                                      return clip != nullptr && clip->content == target.second;
                                                  });

    if (addedCount == 0 && compedCount == 0)
    {
        statusText_ = TRANS ("record: the take could not be added");
        updateStatus();
        return;
    }

    rebuildArrangement();
    arrangementView_.selectClip (addedCount > 0 ? added.front() : comped.front().first);
    refreshDetailPanel();   // the TAKES row shows what just landed

    const auto trackCount = (int) std::min (plans.size(), added.size());

    juce::String recorded;

    if (addedCount > 0)
        recorded = TRANS ("{clips} on {tracks}")
                       .replace ("{clips}", addedCount == 1
                                               ? TRANS ("1 clip")
                                               : TRANS ("{count} clips")
                                                     .replace ("{count}", juce::String (addedCount)))
                       .replace ("{tracks}", trackCount == 1
                                                ? TRANS ("1 track")
                                                : TRANS ("{count} tracks")
                                                      .replace ("{count}", juce::String (trackCount)));

    if (compedCount > 0)
    {
        const auto* target = session_.project.findClip (comped.front().first);

        recorded += (recorded.isEmpty() ? juce::String() : ", "_u)
                  + (compedCount == 1
                         ? TRANS ("1 take into the clip")
                         : TRANS ("{count} takes into clips")
                               .replace ("{count}", juce::String (compedCount)))
                  + (target != nullptr && compedCount == 1
                         ? TRANS (" ({count} takes)")
                               .replace ("{count}", juce::String ((int) target->takes.size() + 1))
                         : juce::String());
    }

    statusText_ = TRANS ("record: {what}")
                      .replace ("{what}", recorded)
                + (loopLength > 0
                       ? "  ·  "_u
                             + TRANS ("{count} loop turns")
                                   .replace ("{count}", juce::String (addedCount / std::max (trackCount, 1)))
                       : juce::String())
                + (anyGated ? "  ·  "_u + TRANS ("punch region") : juce::String())
                + "  ·  "_u
                + TRANS ("latency {count} samples compensated")
                      .replace ("{count}", juce::String (recordLatency_));

    if (saveSession())
        updateStatus();
}

void MainComponent::refreshRecordButton()
{
    recordButton_.setToggleState (recordArmed_, juce::dontSendNotification);
    recordButton_.setColour (juce::TextButton::textColourOffId, theme::recRed);
    recordButton_.setButtonText (recordArmed_ ? TRANS ("Rec  •"_u) : TRANS ("Rec"));
}

void MainComponent::toggleRecord()
{
    if (audioRecording_)
    {
        finishAudioRecording();
        return;
    }

    if (recordArmed_)
    {
        // Keys pressed a moment ago are part of the take that is ending.
        drainTakeQueue();
        recordArmed_ = false;
        refreshRecordButton();
        commitMidiTake();
        return;
    }

    if (armedTracks_.empty())
    {
        statusText_ = TRANS ("record: arm a track first (the circle on its header)");
        updateStatus();
        return;
    }

    const auto clipId = recordTargetClip();
    const auto* clip = session_.project.findClip (clipId);
    const auto* pattern = clip != nullptr ? clipPattern (session_.project, *clip) : nullptr;

    if (clip == nullptr || pattern == nullptr || ! (pattern->lengthBeats > 0.0))
    {
        // Audio takes land on audio tracks only (ADR 0109).
        bool anyAudio = false;
        bool anyMidi = false;

        for (const auto id : armedTracks_)
            if (const auto* armed = session_.project.findTrack (id); armed != nullptr)
                (armed->audioTrack ? anyAudio : anyMidi) = true;

        if (anyAudio && anyMidi)
        {
            statusText_ = TRANS ("record: arm MIDI tracks or audio tracks, not both at once");
            updateStatus();
            return;
        }

        if (anyAudio)
        {
            if (view_ != View::arrangement)
            {
                statusText_ = TRANS ("record: audio records from the Arrangement view");
                updateStatus();
            }
            else if (! startAudioRecording())
            {
                statusText_ = TRANS ("record: no audio device (File > Audio Settings)");
                updateStatus();
            }

            return;
        }

        // Nothing selected to record into: the take becomes a clip of its own,
        // as long as it turns out to be, starting on the bar the playhead is in.
        // Inside a transport loop the take can come back to the loop's start.
        const auto loop = session_.project.loopRegion();
        const auto position = arrangement_ != nullptr ? arrangement_->positionSamples() : 0;
        const auto earliest = loop.enabled && loop.end > loop.start ? std::min (position, loop.start)
                                                                    : position;
        const double bar = samplesPerBar();

        recordNewClipTrack_ = primaryArmedTrack();
        recordNewClipStart_ = bar > 0.0
            ? (std::int64_t) std::llround (std::floor ((double) earliest / bar) * bar) : 0;
        midiTake_.startOpenEnded ((double) recordNewClipStart_ / samplesPerBeat());
        startMidiTake();

        const auto* track = session_.project.findTrack (recordNewClipTrack_);
        statusText_ = TRANS ("record: new clip on {track} - press Rec or Stop to finish")
                          .replace ("{track}", track != nullptr ? juce::String (track->name)
                                                                : juce::String());

        if (track != nullptr && track->instrument.empty())
            statusText_ += "  ·  "_u
                        + TRANS ("this track has no instrument, so the notes will not sound yet");

        updateStatus();
        return;
    }

    recordClip_ = clipId;

    // The take lands in the clip's cycle: the cycle starts at its placement
    // (minus a left trim, `offset`).
    const double originBeat = (double) (clip->placement.start - clip->placement.offset) / samplesPerBeat();
    midiTake_.start (originBeat, pattern->lengthBeats);
    startMidiTake();

    statusText_ = TRANS ("record: into the selected clip - press Rec or Stop to finish");
    updateStatus();
}

void MainComponent::startMidiTake()
{
    recordArmed_ = true;
    wasCapturing_ = false;
    takeLastBeat_ = playheadBeats();
    refreshRecordButton();

    // Like an audio take: Rec is the one button, the transport follows it.
    if (! playing_)
        setPlaying (true);
}

void MainComponent::drainTakeQueue()
{
    TakeEvent events[32];
    int count = 0;

    while ((count = takeQueue_.drain (events, 32)) > 0)
        for (int i = 0; i < count; ++i)
        {
            if (events[i].on)
                captureNoteOn (events[i].pitch, events[i].beat, events[i].velocity);
            else
                captureNoteOff (events[i].pitch, events[i].beat);
        }
}

void MainComponent::captureNoteOn (int pitch, double beat, float velocity)
{
    if (! capturing())
        return;

    midiTake_.noteOn (pitch, beat, velocity);
}

void MainComponent::captureNoteOff (int pitch, double beat)
{
    midiTake_.noteOff (pitch, beat);
}

void MainComponent::commitMidiTake()
{
    // Keys still held when the take ends are closed now, so they are audible in
    // the pattern instead of vanishing. At the last beat the take saw: by now
    // Stop may already have sent the playhead back to where it started.
    midiTake_.finishAll (takeLastBeat_);

    const auto recorded = midiTake_.noteCount();
    const auto clipId = recordClip_;
    const auto newClipTrack = recordNewClipTrack_;

    recordClip_ = 0;
    recordNewClipTrack_ = 0;

    if (recorded == 0)
    {
        midiTake_.clear();
        statusText_ = TRANS ("record: no notes played, nothing was added");
        updateStatus();
        return;
    }

    if (newClipTrack != 0)
    {
        const auto& tracks = session_.project.tracks();
        int track = -1;

        for (int i = 0; i < (int) tracks.size(); ++i)
            if (tracks[(std::size_t) i].id == newClipTrack)
                track = i;

        auto made = makeRecordedClip (session_.project, track, recordNewClipStart_,
                                      samplesPerBeat(), midiTake_);
        midiTake_.clear();

        if (made.command != nullptr)
            undo_.execute (std::move (made.command), session_.project);

        if (session_.project.findClip (made.clip) == nullptr)
        {
            statusText_ = TRANS ("record: the take could not be added to that track");
            updateStatus();
            return;
        }

        rebuildArrangement();

        if (arrangement_ != nullptr)
        {
            arrangementView_.selectClip (made.clip);
            openPianoRoll (made.clip);
        }

        statusText_ = (recorded == 1
                           ? TRANS ("recorded 1 note into a new clip")
                           : TRANS ("recorded {count} notes into a new clip")
                                 .replace ("{count}", juce::String (recorded)));
        updateStatus();
        (void) saveSession();
        return;
    }

    const auto* clip = session_.project.findClip (clipId);
    const auto* current = clip != nullptr ? clipPattern (session_.project, *clip) : nullptr;

    if (clip == nullptr || current == nullptr)
    {
        midiTake_.clear();
        statusText_ = TRANS ("record: the target clip is gone");
        updateStatus();
        return;
    }

    auto pattern = *current;
    midiTake_.appendTo (pattern);
    midiTake_.clear();

    // One SetPattern command: the take is a single undo step whatever it holds.
    applyPatternEdit (std::move (pattern));

    statusText_ = TRANS ("recorded {count} notes").replace ("{count}", juce::String (recorded));
    updateStatus();
}

// ---------------------------------------------------------------------------
// MIDI CC automation (ADR 0083)
// ---------------------------------------------------------------------------

void MainComponent::drainCCQueue()
{
    CCEvent events[32];
    int count = 0;

    while ((count = ccQueue_.drain (events, 32)) > 0)
        for (int i = 0; i < count; ++i)
            handleCCEvent (events[i]);
}

void MainComponent::handleCCEvent (const CCEvent& event)
{
    // A learn arm takes the next controller, whatever track it came from, and
    // then behaves like a normal binding for this same event.
    if (ccLearnTrack_ != 0 && ! ccLearnParameter_.empty())
    {
        const auto track = ccLearnTrack_;
        const auto parameter = ccLearnParameter_;
        ccLearnTrack_ = 0;
        ccLearnParameter_.clear();
        bindMidiCC (track, event.controller, parameter);
    }

    // Only the arrangement carries CC points: its playhead is the sample the
    // MIDI thread stamped, and lanes live on the timeline.
    const bool recording = ccWrite_ && view_ == View::arrangement
                        && arrangement_ != nullptr && arrangement_->isPlaying();

    for (const auto& track : session_.project.tracks())
        for (const auto& binding : track.midiCCBindings)
            if (binding.controller == event.controller)
            {
                applyCCValue (track, binding.parameter, ccLaneValue (binding.parameter, event.value));

                if (recording)
                    ccTake_.record (track.id, binding.parameter, event.sample, event.value);

                break;   // one binding per controller per track (model invariant)
            }
}

void MainComponent::applyCCValue (const model::Track& track, const std::string& parameter,
                                  double value)
{
    // Live feedback for the values a controller can move without a rebuild.
    // The model is not written: a CC ride becomes automation points on stop,
    // never a stream of undoable fader commands.
    if (parameter == "volume")
    {
        if (arrangement_ != nullptr)
            arrangement_->setTrackGainDb (track.id, value);

        return;
    }

    if (parameter == "pan")
    {
        if (arrangement_ != nullptr)
            arrangement_->setTrackPan (track.id, value);

        return;
    }

    // Device lanes are normalised 0..1 (ADR 0057). Only the built-in devices
    // are driven live: a hosted VST3 parameter is owned by another process, so
    // its binding records and plays back but does not move the knob live.
    const float normalised = (float) std::clamp (value, 0.0, 1.0);

    if (parameter.rfind ("sampler:", 0) == 0)
    {
        if (! isSampleInstrumentKey (track.instrument))
            return;

        const int index = samplerDeviceType().indexOf (parameter.substr (8));

        if (index < 0)
            return;

        const auto& desc = samplerDeviceType().params[(std::size_t) index];
        samplerControlsFor (track).set ((SamplerParam) index,
                                        desc.range.convertFrom0to1 (normalised));
        return;
    }

    model::InsertId insertId = 0;
    std::string param;

    if (! parseInsertLane (parameter, insertId, param))
        return;

    auto* module = phlyRack_.find (insertId);

    if (module == nullptr)
        return;

    const int index = module->getType().indexOf (param);

    if (index < 0 || index >= module->getNumParams())
        return;

    const auto& desc = module->getType().params[(std::size_t) index];
    module->setParam (index, desc.range.convertFrom0to1 (normalised));
}

void MainComponent::armCCLearn (model::TrackId trackId, const std::string& parameter)
{
    if (! model::isValidAutomationParameter (parameter)
        || session_.project.findTrack (trackId) == nullptr)
        return;

    ccLearnTrack_ = trackId;
    ccLearnParameter_ = parameter;
    statusText_ = TRANS ("midi cc: move a controller to learn {lane}")
                      .replace ("{lane}", automationLabelFor (trackId, parameter));
    updateStatus();
}

void MainComponent::bindMidiCC (model::TrackId trackId, int controller,
                                const std::string& parameter)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr || controller < 0 || controller > 127)
        return;

    auto bindings = track->midiCCBindings;

    // One controller and one parameter per binding: a learn replaces whatever
    // held either of them instead of stacking two drivers on one lane.
    bindings.erase (std::remove_if (bindings.begin(), bindings.end(),
                                    [controller, &parameter] (const model::MidiCCBinding& b)
                                    {
                                        return b.controller == controller
                                            || b.parameter == parameter;
                                    }),
                    bindings.end());

    if (bindings.size() >= model::maxMidiCCBindings)
    {
        statusText_ = TRANS ("midi cc: a track holds {count} bindings")
                          .replace ("{count}", juce::String ((int) model::maxMidiCCBindings));
        updateStatus();
        return;
    }

    bindings.push_back ({ controller, parameter });
    std::sort (bindings.begin(), bindings.end(),
               [] (const model::MidiCCBinding& a, const model::MidiCCBinding& b)
               { return a.controller < b.controller; });

    applyTrackEdit (
        std::make_unique<model::SetTrackMidiCCBindings> (trackId, std::move (bindings)),
        "midi cc: CC " + juce::String (controller) + " -> "
            + automationLabelFor (trackId, parameter));
}

void MainComponent::clearMidiCC (model::TrackId trackId)
{
    const auto* track = session_.project.findTrack (trackId);

    if (track == nullptr || track->midiCCBindings.empty())
        return;

    applyTrackEdit (std::make_unique<model::SetTrackMidiCCBindings> (
                        trackId, std::vector<model::MidiCCBinding> {}),
                    TRANS ("midi cc: bindings cleared"));
}

void MainComponent::setCCWrite (bool write)
{
    if (write == ccWrite_)
        return;

    ccWrite_ = write;

    if (write)
    {
        ccTake_.clear();
        ccWasPlaying_ = arrangement_ != nullptr && arrangement_->isPlaying();
        statusText_ = TRANS ("midi cc: write on - ride a bound controller while the arrangement plays");
        updateStatus();
        return;
    }

    // A pass ends when write is switched off, exactly as it ends on stop: the
    // points go in as one undo step so the ride is never half-recorded.
    drainCCQueue();

    if (ccTake_.empty())
    {
        statusText_ = TRANS ("midi cc: write off");
        updateStatus();
        return;
    }

    commitCCTake();
}

void MainComponent::commitCCTake()
{
    if (ccTake_.empty())
        return;

    const auto points = ccTake_.pointCount();
    auto lanes = ccTake_.merge (session_.project);
    const bool overflowed = ccTake_.overflow();
    ccTake_.clear();

    if (overflowed || lanes.empty())
    {
        statusText_ = overflowed
            ? TRANS ("midi cc: too many points, the pass was dropped")
            : TRANS ("midi cc: nothing to write");
        updateStatus();
        return;
    }

    // One CommandGroup for every lane the pass touched: a ride is one undo.
    applyTrackEdit (makeCCAutomationCommand (session_.project, std::move (lanes)),
                    TRANS ("midi cc: recorded {count} points")
                        .replace ("{count}", juce::String ((int) points)));
}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                      int numInputChannels,
                                                      float* const* outputChannelData,
                                                      int numOutputChannels,
                                                      int numSamples,
                                                      const juce::AudioIODeviceCallbackContext&)
{
    for (int channel = 0; channel < numOutputChannels; ++channel)
        if (outputChannelData[channel] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[channel], numSamples);

    if (! audioReady_ || numSamples <= 0)
        return;

    if (! arrangementReady_.load (std::memory_order_relaxed) || arrangement_ == nullptr)
        return;

    phree::m3::enableDenormalFlush();

    const auto render = [this] (float* left, float* right, int samples) noexcept
    {
        // The block's start, read *before* the engine advances: the click is
        // mixed on top afterwards (the engine overwrites the buffer), and it
        // must sit on the same samples as the music, not a block later.
        const auto clockSample = clickEnabled_ ? arrangement_->positionSamples() : 0;

        arrangement_->process (left, right, samples);

        // Metronome (ADR 0050): monitor only, mixed on top of the engine and
        // outside it, so it is never recorded to a clip and never reaches an
        // export. The grid is the transport's absolute timeline, so seeks and
        // loop wraps land on the beats they always do.
        if (clickEnabled_)
        {
            const bool playingNow = arrangement_->isPlaying();
            const double clickTempo = clickTempo_.load (std::memory_order_relaxed);
            clickClock_.setTempo (clickTempo);
            clickClock_.setPosition (clockSample);

            if (playingNow)
                clickClock_.start();
            else
                clickClock_.stop();

            clickSource_.render (left, right, samples, clockSample, clickClock_);
        }

        // Browser preview on top. Buffers were sized at device start; the
        // sampler is lock free and preallocated (AGENTS.md rule 1).
        if (previewReady_.load (std::memory_order_acquire)
            && samples <= (int) previewLeft_.size())
        {
            float* preview[] = { previewLeft_.data(), previewRight_.data() };
            previewSampler_.process (preview, 2, samples);

            for (int i = 0; i < samples; ++i)
            {
                left[i] += previewLeft_[(std::size_t) i];
                right[i] += previewRight_[(std::size_t) i];
            }
        }
    };

    // Audio recording (ADR 0053, ADR 0075): one take per armed track, each from
    // the input it was assigned. The timeline position is read before the
    // engine advances, so it names the block's first sample. Real-time safe:
    // atomic loads, one channel pick and ThreadedWriter::write (no locks, no
    // allocation, bounded by the fixed slot array).
    if (arrangement_->isPlaying())
    {
        const auto blockStart = arrangement_->positionSamples();

        for (auto& slot : takeSlots_)
        {
            auto* writer = slot.writer.load (std::memory_order_acquire);

            if (writer == nullptr)
                continue;

            const auto gateStart = slot.gateStart.load (std::memory_order_relaxed);
            const auto gateEnd = slot.gateEnd.load (std::memory_order_relaxed);
            int offset = 0;
            int count = numSamples;

            // Punch in/out (ADR 0076): a gated take writes only the part of
            // the block inside the window, so the region's edges are cut
            // sample-accurately instead of rounded to a block (AGENTS.md rule
            // 3). `finished` tells the message thread the take is complete;
            // the callback itself never closes a file or touches the model.
            if (gateStart >= 0)
            {
                const auto slice = sliceTakeBlock (blockStart, numSamples, gateStart, gateEnd);

                if (slice.finished)
                    punchDone_.store (true, std::memory_order_relaxed);

                offset = slice.offset;
                count = slice.count;

                if (count <= 0)
                    continue;
            }

            auto expected = (std::int64_t) -1;
            slot.startSample.compare_exchange_strong (expected, blockStart + offset,
                                                      std::memory_order_acq_rel);

            const auto pair = pickTakeInput (inputChannelData, numInputChannels,
                                             slot.mode.load (std::memory_order_relaxed));

            if (pair.left == nullptr)
                continue;

            const float* channels[] = { pair.left + offset, pair.right + offset };

            if (writer->write (channels, count))
                slot.frames.fetch_add (count, std::memory_order_relaxed);
        }
    }

    // Input monitoring (ADR 0074): the armed track hears the device input
    // through its own inserts, fader and sends. The pointers are the device's
    // own buffers and live exactly as long as this callback, so nothing is
    // copied; the player consumes them in the process() call right after.
    // Active while stopped too: that is when a player is checking their level.
    if (monitorEnabled_.load (std::memory_order_relaxed)
        && numInputChannels > 0
        && inputChannelData[0] != nullptr)
    {
        const float* inL = inputChannelData[0];
        const float* inR = numInputChannels > 1 && inputChannelData[1] != nullptr
            ? inputChannelData[1] : inL;

        arrangement_->setMonitorInput (inL, inR, numSamples);
    }

    float callbackPeakLeft = 0.0f;
    float callbackPeakRight = 0.0f;

    if (numOutputChannels >= 2
        && outputChannelData[0] != nullptr
        && outputChannelData[1] != nullptr)
    {
        render (outputChannelData[0], outputChannelData[1], numSamples);
        outputFade_.process (outputChannelData[0], outputChannelData[1], numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            callbackPeakLeft = std::max (callbackPeakLeft, std::abs (outputChannelData[0][i]));
            callbackPeakRight = std::max (callbackPeakRight, std::abs (outputChannelData[1][i]));
        }
    }
    else if (numOutputChannels == 1 && outputChannelData[0] != nullptr)
    {
        if ((int) monoLeft_.size() < numSamples)
            return;

        render (monoLeft_.data(), monoRight_.data(), numSamples);
        outputFade_.process (monoLeft_.data(), nullptr, numSamples);
        std::memcpy (outputChannelData[0], monoLeft_.data(),
                     (std::size_t) numSamples * sizeof (float));

        // One output channel: both meters follow it.
        for (int i = 0; i < numSamples; ++i)
        {
            callbackPeakLeft = std::max (callbackPeakLeft, std::abs (monoLeft_[(std::size_t) i]));
            callbackPeakRight = callbackPeakLeft;
        }
    }
    else
    {
        return;
    }

    if (callbackPeakLeft > peakLeft_.load (std::memory_order_relaxed))
        peakLeft_.store (callbackPeakLeft, std::memory_order_relaxed);

    if (callbackPeakRight > peakRight_.load (std::memory_order_relaxed))
        peakRight_.store (callbackPeakRight, std::memory_order_relaxed);

    callbackCount_.fetch_add (1, std::memory_order_release);
}

bool MainComponent::keyStateChanged (bool isKeyDown)
{
    // KEYS stays a keyboard while it is open, wherever the focus went after a
    // click (timeline, browser...): the on-screen keyboard polls its keys.
    if (softKeyboardVisible_ && softKeyboard_ != nullptr && ! softKeyboard_->hasKeyboardFocus (false))
        return softKeyboard_->keyStateChanged (isKeyDown);

    return false;
}

void MainComponent::toggleDetailTab()
{
    const bool toClip = detailPanel_.tab() == DetailPanel::Tab::device;
    detailPanel_.setTab (toClip ? DetailPanel::Tab::clip : DetailPanel::Tab::device);

    // The clip tab shows the selected clip's notes, as a click on it would.
    if (const auto clip = arrangementView_.selectedClip(); toClip && clip != 0)
        openPianoRoll (clip);

    refreshDetailPanel();
    resized();
}

bool MainComponent::keyPressed (const juce::KeyPress& incoming)
{
    if (incoming.getKeyCode() == juce::KeyPress::tabKey && incoming.getModifiers().isShiftDown())
    {
        // SHIFT+TAB flips Clip / Device View; pressed twice quickly it folds
        // the strip away (the second press puts the view back first), and
        // with the strip folded one press brings it back.
        const auto now = juce::Time::getMillisecondCounter();

        if (detailVisible_ && lastShiftTab_ != 0 && now - lastShiftTab_ < 400)
        {
            lastShiftTab_ = 0;
            toggleDetailTab();
            toggleDetail();
            return true;
        }

        lastShiftTab_ = now;

        if (! detailVisible_)
            toggleDetail();
        else
            toggleDetailTab();

        return true;
    }

    if (juce::CharacterFunctions::toLowerCase (incoming.getTextCharacter()) == 'm'
        && ! incoming.getModifiers().isCommandDown() && ! incoming.getModifiers().isAltDown()
        && ! incoming.getModifiers().isShiftDown())
    {
        toggleSoftKeyboard();
        return true;
    }

    // KEYS open: plain note letters and Z / X belong to the keyboard, not to
    // shortcuts. CTRL / ALT combinations, SPACE etc. still reach the app.
    if (softKeyboardVisible_ && softKeyboard_ != nullptr
        && ! incoming.getModifiers().isCommandDown() && ! incoming.getModifiers().isAltDown())
    {
        const auto c = juce::CharacterFunctions::toLowerCase (incoming.getTextCharacter());

        if (c == 'z' || c == 'x')
        {
            // JUCE's MidiKeyboardComponent has no octave keys: its keyPressed
            // only reports whether a note key was registered, so forwarding
            // z / x there did nothing (found in the window, 28 Oct).
            shiftKeyOctave (c == 'x' ? 1 : -1);
            return true;
        }

        if (c != 0 && juce::String ("awsedftgyhujkolp").containsChar (c))
            return true;   // the note itself comes from keyStateChanged
    }

    // User shortcuts (ADR 0062): a remapped key acts as the built-in one.
    // The file is re-read when it changed, so edits apply without a restart.
    if (const auto stamp = shortcutsFile().getLastModificationTime(); stamp != shortcutsStamp_)
    {
        shortcutsStamp_ = stamp;
        loadShortcuts();
    }

    auto key = incoming;

    for (const auto& [from, to] : shortcutMap_)
        if (from == incoming)
        {
            key = to;
            break;
        }

    if (key == juce::KeyPress::F1Key)
    {
        showShortcuts();
        return true;
    }

    // Live's key for its other main view; Shift+Tab was handled above.
    if (key == juce::KeyPress::tabKey)
    {
        showView (view_ == View::arrangement ? View::mixer : View::arrangement);
        return true;
    }

    // Escape closes an open in-app panel (ADR 0060). The panel is not a modal
    // window, so this is the keyboard way out besides its X button.
    if (key == juce::KeyPress::escapeKey)
    {
        bool closed = false;

        for (auto* panel : { shortcutsWindow_.get(), settingsWindow_.get(), audioSettingsWindow_.get(), eq8Window_.get(),
                             stripWindow_.get(), snapshotNameWindow_.get() })
            if (panel != nullptr && panel->isVisible())
            {
                panel->setVisible (false);
                closed = true;
            }

        if (closed)
        {
            grabKeyboardFocus();
            return true;
        }
    }

    const auto mods = key.getModifiers();

    // Key codes 1..26 are the ASCII control codes Windows sends for Ctrl+A..Z.
    // They only exist with Ctrl held, even when JUCE's modifier flags missed
    // the Ctrl key-down (seen after menus/focus changes), so they count too.
    const bool controlCode = key.getKeyCode() >= 1 && key.getKeyCode() <= 26;

    if ((mods.isCommandDown() || controlCode) && ! mods.isAltDown())
    {
        const auto code = key.getKeyCode();
        const auto character =
            juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

        // With Ctrl held, Windows can report the ASCII control code instead of
        // the letter (Ctrl+Z arrives as key code 26 with no text character on
        // some layouts), so accept both forms.
        const auto isCtrlLetter = [&] (char letter)
        {
            const int upper = letter - 'a' + 'A';
            return code == upper || code == letter
                || character == (juce::juce_wchar) letter
                || code == letter - 'a' + 1;
        };

        const bool isZ = isCtrlLetter ('z');
        const bool isY = isCtrlLetter ('y');

        if (isCtrlLetter ('s'))
        {
            // CTRL+S: File -> Save. At the default location Save means Save As,
            // so this may open the Windows dialog instead.
            saveProject();
            return true;
        }

        if (isCtrlLetter ('g'))
        {
            // CTRL+G groups the selected tracks, CTRL+SHIFT+G dissolves the
            // selected group (Live keys, ADR 0067).
            if (mods.isShiftDown())
                ungroupSelectedTrack();
            else
                groupSelectedTracks();

            return true;
        }

        if (isCtrlLetter ('t'))
        {
            // CTRL+T new audio track, CTRL+SHIFT+T new MIDI track (Live keys).
            addQuickTrack (mods.isShiftDown());
            return true;
        }

        if (view_ == View::arrangement && (isCtrlLetter ('e') || isCtrlLetter ('j')))
        {
            // Ctrl+E splits at the playhead, or at both edges of a time
            // selection; Ctrl+J joins (Ableton keys).
            if (isCtrlLetter ('e') && arrangementView_.hasTimeSelection())
                splitTimeSelection();
            else
                splitOrJoinSelectedClip (isCtrlLetter ('j'));

            return true;
        }

        if (view_ == View::arrangement && (code == '1' || code == '2'))
        {
            statusText_ = TRANS ("grid: {grid}")
                              .replace ("{grid}", arrangementView_.stepGrid (code == '1' ? -1 : 1));
            updateStatus();
            return true;
        }

        if (view_ == View::arrangement)
        {
            // Clip clipboard (the piano roll handles these itself when focused).
            if (isCtrlLetter ('c') || isCtrlLetter ('x'))
            {
                copySelectedClip (isCtrlLetter ('x'));
                return true;
            }

            if (isCtrlLetter ('v'))
            {
                pasteClip();
                return true;
            }

            if (isCtrlLetter ('d'))
            {
                // CTRL+D repeats the range right after itself when there is
                // one, otherwise the selected clip.
                if (arrangementView_.hasTimeSelection())
                    duplicateTimeSelection();
                else
                    duplicateSelectedClip();

                return true;
            }

            if (isCtrlLetter ('l'))
            {
                // CTRL+L loops the selection when there is one, otherwise the
                // selected clip's span.
                if (arrangementView_.hasTimeSelection())
                    loopTimeSelection();
                else
                    loopSelectedClip();

                return true;
            }

            // CTRL+LEFT / CTRL+RIGHT: previous / next marker.
            if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
            {
                jumpToMarker (code == juce::KeyPress::rightKey);
                return true;
            }
        }

        if (isZ)
        {
            // Ctrl+Z undoes; Ctrl+Shift+Z redoes, like most DAWs.
            undoLastEdit (mods.isShiftDown());
            return true;
        }

        if (isY)
        {
            undoLastEdit (true);
            return true;
        }
    }

    if (view_ == View::arrangement
        && (key == juce::KeyPress::deleteKey
            || key == juce::KeyPress::backspaceKey))
    {
        // Selected notes come first, wherever the keyboard focus happens to be:
        // losing a whole clip to a Delete meant for its notes is the worst case.
        if (pianoRoll_.isShowing() && pianoRoll_.hasNoteSelection())
            return pianoRoll_.keyPressed (key);

        // A selected device card takes DELETE: the device goes, not the
        // track it sits on.
        if (detailPanel_.hasDeviceSelection())
        {
            detailPanel_.deleteSelectedDevice();
            return true;
        }

        // A time selection deletes the time it covers on the lanes it crosses;
        // with no range, Delete acts on the selected clip, or on the selected
        // track headers when no clip is selected (Ableton, ADR 0081).
        if (arrangementView_.hasTimeSelection())
            deleteTimeSelection();
        else if (arrangementView_.selectedClip() != 0)
            deleteSelectedClip();
        else if (arrangementView_.headersHaveFocus())
            deleteSelectedTracks();
        else
        {
            statusText_ = TRANS ("arrangement: nothing to delete here (select a clip, a range or a track header)");
            updateStatus();
        }

        return true;
    }

    if (view_ == View::arrangement)
    {
        const auto character =
            juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

        if (character == 'l' && mods.isShiftDown()
            && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            toggleArrangementLoop();
            return true;
        }

        if (character == 'p' && mods.isShiftDown()
            && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            setPunchEnabled (! punch_.load (std::memory_order_relaxed));
            return true;
        }

        if (character == 'l' && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            toggleSelectedLoop();
            return true;
        }

        if (character == 'm' && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            if (mods.isShiftDown())
                removeMarkerNearPlayhead();
            else
                addMarkerAtPlayhead();

            return true;
        }

        if (! mods.isCommandDown() && ! mods.isAltDown())
        {
            if (character == 'i')
            {
                setArrangementLoopIn();
                return true;
            }

            if (character == 'o')
            {
                setArrangementLoopOut();
                return true;
            }
        }

        if (key.getTextCharacter() == '[' || key.getTextCharacter() == ']')
        {
            setLoopEdgeAtPlayhead (key.getTextCharacter() == '[');
            return true;
        }
    }

    // Getting around without the mouse. Letters above took what
    // they wanted; none of these collide, and a focused text box never gets here.
    if (view_ == View::arrangement && ! mods.isCommandDown() && ! mods.isAltDown())
    {
        const auto code = key.getKeyCode();
        const auto character = key.getTextCharacter();

        if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        {
            seekArrangement (code == juce::KeyPress::homeKey ? 0 : arrangementLength_);
            return true;
        }

        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            if (arrangement_ != nullptr)
                seekArrangement (stepOnGrid (arrangement_->positionSamples(),
                                             mods.isShiftDown() ? samplesPerBar()
                                                                : arrangementView_.gridStepSamples(),
                                             code == juce::KeyPress::rightKey ? 1 : -1));

            return true;
        }

        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        {
            arrangementView_.selectNeighbourTrack (code == juce::KeyPress::downKey ? 1 : -1);
            return true;
        }

        if (character == '+' || character == '=' || character == '-')
        {
            arrangementView_.zoomAtPlayhead (character != '-');
            return true;
        }
    }

    if (key == juce::KeyPress::spaceKey)
    {
        togglePlayFromOrigin();
        return true;
    }

    return false;
}

void MainComponent::paint (juce::Graphics& g)
{
    // The window is on screen: open the audio device now, not in the constructor.
    // WASAPI can take seconds (startup report), and the window has to paint first.
    // Queued, so this paint is finished before the message thread is blocked.
    if (! firstPaintSeen_)
    {
        firstPaintSeen_ = true;
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->openAudioDevice(); });
    }

    g.fillAll (theme::backgroundTop);

    // Flat panels with a 1 px divider: no cards, no rounded corners worth
    // noticing. The content does the talking, the chrome stays quiet.
    for (const auto& panel : { transportPanel_, bodyPanel_ })
    {
        const juce::Graphics::ScopedSaveState onlyThisPanel (g);

        if (! g.reduceClipRegion (panel.expanded (1)))
            continue;

        // While playing, this sits under the playhead and the meters 30 times a
        // second. A rounded path under that many small rectangles costs far more
        // than the rest of the tick; well inside the corners it is just a fill.
        if (panel.reduced (5).contains (g.getClipBounds()))
        {
            g.setColour (theme::panel);
            g.fillRect (g.getClipBounds());
            continue;
        }

        g.setColour (theme::panel);
        g.fillRoundedRectangle (panel.toFloat(), 3.0f);
        g.setColour (theme::panelBorder);
        g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 3.0f, 1.0f);
    }

    // Thin level bar at the right end of the control bar, where the meter of a
    // hardware console sits. Small on purpose: the view is the instrument.
    const auto meter = meterStrip();

    g.setColour (theme::controlFill);
    g.fillRoundedRectangle (meter, 1.5f);

    if (meterLevel_ > 0.0f)
    {
        g.setColour (meterLevel_ > 0.88f ? juce::Colours::red : theme::accent);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * std::min (meterLevel_, 1.0f)),
                                1.5f);
    }
}

void MainComponent::resized()
{
    panelScrim_.setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (10);

    // Header: the wordmark and the two menus on the left, the view switcher on
    // the right, the way a DAW's control bar is laid out.
    auto header = area.removeFromTop (26);
    title_.setBounds (header.removeFromLeft (110));
    header.removeFromLeft (10);

    fileButton_.setBounds (header.removeFromLeft (54).reduced (0, 3));
    header.removeFromLeft (6);
    editButton_.setBounds (header.removeFromLeft (54).reduced (0, 3));
    header.removeFromLeft (6);
    settingsButton_.setBounds (header.removeFromLeft (78).reduced (0, 3));

    auto tabs = header.removeFromRight (268);
    mixerTab_.setBounds (tabs.removeFromRight (72).reduced (0, 3));
    tabs.removeFromRight (4);
    arrangementTab_.setBounds (tabs.removeFromRight (112).reduced (0, 3));

    area.removeFromTop (6);

    // Transport: one control bar, one row, like a mixer's top panel.
    transportPanel_ = area.removeFromTop (46);
    {
        auto transport = transportPanel_.reduced (10, 8);

        playButton_.setBounds (transport.removeFromLeft (32).withSizeKeepingCentre (32, 30));
        transport.removeFromLeft (4);
        stopButton_.setBounds (transport.removeFromLeft (32).withSizeKeepingCentre (32, 30));
        transport.removeFromLeft (4);
        loopButton_.setBounds (transport.removeFromLeft (56).withSizeKeepingCentre (56, 30));

        // Punch (ADR 0076) shares the row only when it fits: the tempo, the
        // position and the right-hand block (meter, MIDI picker, REC, CLICK,
        // MON) already need 912 px from here, so below ~978 the chip hides and
        // SHIFT+P still reaches it - no control is squeezed out of existence.
        const bool punchFits = transport.getWidth() >= 978;

        if (punchFits)
        {
            transport.removeFromLeft (4);
            punchButton_.setBounds (transport.removeFromLeft (56).withSizeKeepingCentre (56, 30));
        }

        punchButton_.setVisible (punchFits);
        transport.removeFromLeft (16);

        tempoLabel_.setBounds (transport.removeFromLeft (40));
        meterButton_.setBounds (transport.removeFromLeft (38).withSizeKeepingCentre (38, 22));
        transport.removeFromLeft (6);
        tempoSlider_.setBounds (transport.removeFromLeft (66).withSizeKeepingCentre (66, 22));

        transport.removeFromLeft (14);

        positionLabel_.setBounds (transport.removeFromLeft (158));

        // The meter lives at the far right; keyboard and click (ADR 0050) sit
        // just before it, where the bar is otherwise empty.
        transport.removeFromRight (76);

        keysButton_.setBounds (transport.removeFromRight (52).withSizeKeepingCentre (52, 26));
        transport.removeFromRight (8);
        midiInputBox_.setBounds (transport.removeFromRight (172).withSizeKeepingCentre (172, 24));
        transport.removeFromRight (8);
        recordButton_.setBounds (transport.removeFromRight (56).withSizeKeepingCentre (56, 26));
        transport.removeFromRight (6);
        clickButton_.setBounds (transport.removeFromRight (60).withSizeKeepingCentre (60, 26));
        transport.removeFromRight (6);
        monitorButton_.setBounds (transport.removeFromRight (56).withSizeKeepingCentre (56, 26));

    }

    auto footer = area.removeFromBottom (16);
    status_.setBounds (footer);
    area.removeFromBottom (4);
    area.removeFromTop (8);

    bodyPanel_ = area;

    // The detail toggle lives in the panel's bottom-right corner, on top of
    // whatever is there: the strip when it is open, the timeline when not.
    detailToggle_.setBounds (bodyPanel_.getRight() - 38, bodyPanel_.getBottom() - 38, 28, 28);

    detailToggle_.setVisible (view_ == View::arrangement);
    detailToggle_.setOpen (detailVisible_);

    // The detail strip's preview area reaches that corner; keep the button
    // above it so it stays drawn and clickable with the strip open.
    if (detailToggle_.isVisible())
        detailToggle_.toFront (false);

    {
        auto body = bodyPanel_.reduced (10, 8);
        auto bodyHeader = body.removeFromTop (20);

        // The browser owns its "HIDE" control. When it is collapsed, the
        // "BROWSER" reveal button takes the browser's old place at the far
        // left, where the panel used to begin.
        const bool revealBrowser = view_ == View::arrangement && ! browserVisible_;
        browserButton_.setVisible (revealBrowser);

        if (revealBrowser)
        {
            browserButton_.setBounds (bodyHeader.removeFromLeft (76).reduced (0, 1));
            bodyHeader.removeFromLeft (6);
        }

        const bool revealDetail = view_ == View::arrangement && ! detailVisible_;
        detailButton_.setVisible (revealDetail);

        if (revealDetail)
        {
            detailButton_.setBounds (bodyHeader.removeFromLeft (76).reduced (0, 1));
            bodyHeader.removeFromLeft (6);
        }

        panelTitle_.setBounds (bodyHeader.removeFromLeft (620));
        body.removeFromTop (6);

        // Both sizes come from settings.txt once the user has dragged a seam;
        // the clamps keep the timeline alive in a small window.
        const int openBrowser = juce::jlimit (140, std::max (140, body.getWidth() - 320),
                                             browserWidth_);

        if (view_ == View::arrangement && browserVisible_)
        {
            browser_.setBounds (body.removeFromLeft (openBrowser));
            body.removeFromLeft (6);
        }

        browserSplit_.setVisible (view_ == View::arrangement && browserVisible_);

        if (browserSplit_.isVisible())
        {
            // A seam has to be worth aiming at: the visible line is 1 px, the
            // grab area is 12 and reaches into the browser's edge.
            browserSplit_.setBounds (browser_.getRight() - 5, browser_.getY(),
                                     12, browser_.getHeight());
            browserSplit_.toFront (false);
        }

        // Detail view (device / clip) is docked under the timeline unless it
        // is hidden; the piano roll opens above it, so the two never fight for
        // the bottom. Hiding the strip gives that space back to the timeline.
        detailPanel_.setVisible (view_ == View::arrangement && detailVisible_);

        softKeyboard_->setVisible (softKeyboardVisible_);

        if (softKeyboardVisible_)
        {
            // The whole range fills the width: no empty strip on the right.
            const auto keys = body.removeFromBottom (64);
            int whiteKeys = 0;

            for (int note = softKeyboard_->getRangeStart(); note <= softKeyboard_->getRangeEnd(); ++note)
                whiteKeys += juce::MidiMessage::isMidiNoteBlack (note) ? 0 : 1;

            softKeyboard_->setKeyWidth ((float) keys.getWidth() / (float) std::max (1, whiteKeys));
            softKeyboard_->setLowestVisibleKey (softKeyboard_->getRangeStart());
            softKeyboard_->setBounds (keys);
            body.removeFromBottom (6);
        }

        if (view_ == View::arrangement && detailVisible_)
        {
            // Tall enough for the clip preview to read as a strip rather than
            // a sliver; with the note editor open (Clip View) it takes about
            // half, like Ableton's detail view. The timeline keeps the rest.
            const bool editing = (pianoRollClip_ != 0 || sampleEditorClip_ != 0)
                              && detailPanel_.currentTab() == DetailPanel::Tab::clip;
            const int maxDetail = std::max (140, body.getHeight() - 150);
            const int detailHeight = editing
                ? juce::jlimit (260, std::max (260, body.getHeight() - 160), body.getHeight() / 2)
                : (detailHeight_ > 0 ? juce::jlimit (140, maxDetail, detailHeight_)
                                     : juce::jlimit (200, 280, body.getHeight() / 3));
            detailPanel_.setBounds (body.removeFromBottom (detailHeight));
            body.removeFromBottom (6);
        }

        detailSplit_.setVisible (view_ == View::arrangement && detailVisible_);

        if (detailSplit_.isVisible())
        {
            detailSplit_.setBounds (detailPanel_.getX(), detailPanel_.getY() - 8,
                                    detailPanel_.getWidth(), 12);
            detailSplit_.toFront (false);
        }

        arrangementView_.setBounds (body);

        mixerPanel_.setBounds (body);
    }

    // Floating panels follow the window: never leave their title strip
    // outside it after a resize (ADR 0060).
    for (auto* panel : { shortcutsWindow_.get(), settingsWindow_.get(), audioSettingsWindow_.get(), eq8Window_.get(),
                         snapshotNameWindow_.get() })
        if (panel != nullptr && panel->isVisible())
            clampInAppWindow (*panel, getLocalBounds());
}

} // namespace phree::m3

