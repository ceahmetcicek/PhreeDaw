#pragma once

#include "ArrangementPlayer.h"
#include "ArrangementView.h"
#include "OutputFade.h"
#include "AudioPool.h"
#include "BrowserPanel.h"
#include "DetailPanel.h"
#include "MidiFx.h"
#include "M3LookAndFeel.h"
#include "SynthInstrument.h"
#include "MidiTake.h"
#include "MidiCC.h"
#include "MixerPanel.h"
#include "PhlyDevices.h"
#include "SampleInstrument.h"
#include "Sidechain.h"
#include "PianoRoll.h"
#include "PluginHost.h"
#include "SampleEditor.h"
#include "SessionContent.h"
#include "ProjectClose.h"
#include "Translations.h"

#include <phree/engine/ClickSource.h>
#include "ContentBank.h"
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace phree::m3
{

class Eq8Editor;
class ShortcutsPanel;
class DrumRackControls;
class MultiSampleControls;
class ArpControls;
class NoteInstrument;
struct GenerateSettings;
struct MediaCollectReport;

/// Nodes the player build just created, captured so automation lanes can
/// address the live effect without a second graph lookup. Pointers are valid
/// for exactly as long as that player.
struct SandboxParamTargets
{
    std::map<model::InsertId, sandbox::SandboxEffectNode*> inserts;
    /// The track's own hosted VST3 instrument (ADR 0073). Same lifetime rule:
    /// valid exactly as long as the player build that produced it.
    std::map<model::TrackId, sandbox::SandboxInstrumentNode*> instruments;
};

/// Flat transport glyph button: triangle for play, square for stop. Drawn with
/// paths rather than text so it does not depend on a font glyph being present.
class TransportButton final : public juce::Button
{
public:
    enum class Kind { play, stop };

    explicit TransportButton (Kind kindToUse);

    void setActive (bool shouldBeActive);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Kind kind;
    bool active_ = false;
};

/**
    Text button that also reports a right click.

    Some switches carry a preference that belongs to them but does not deserve a
    chip of its own (the metronome's count-in): right-clicking the switch opens
    it. A plain TextButton only reports left clicks.
*/
class MenuTextButton final : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    std::function<void()> onRightClick;

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && onRightClick != nullptr)
        {
            onRightClick();
            return;
        }

        juce::TextButton::mouseDown (event);
    }
};

/**
    M3 window: the arrangement and the mixer over one project, with one engine
    (ArrangementPlayer) behind both.

    Arrangement drags are committed through model::SetPlacement and the player
    is rebuilt at the held transport position, so an edit can happen while the
    timeline is playing. Ctrl+Z / Ctrl+Shift+Z undo and redo the last model
    command; the engine is rebuilt only when its build-time inputs changed.
*/
class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,
                            private juce::Timer,
                            private juce::ChangeListener,
                            private juce::AudioIODeviceCallback,
                            private juce::MidiInputCallback,
                            private juce::MidiKeyboardState::Listener
{
public:
    MainComponent();
    ~MainComponent() override;

    /// Pull hosted plugin patches out of the live instances and, if any
    /// changed, write the session. The window calls this on close so a patch
    /// tweak is not lost when nothing else was edited afterwards.
    void flushSession();

    /// A quit request (window X, Alt+F4, Windows' own close): asks about
    /// unsaved edits and calls `quit` once it is safe to. With nothing
    /// unsaved it quits at once, as it always did.
    void requestQuit (std::function<void()> quit);

    /// Pictures of the window's main states as PNG files in `folder`, without
    /// opening a window (--ui-snapshot): layout can be reviewed with nothing on
    /// screen. `project` is opened first when it exists.
    void writeUiSnapshots (const juce::File& folder, const juce::File& project);

    /// Headless mixdown (--export-mix): opens `project` and renders the whole
    /// arrangement to `out` (format from the extension) the same way
    /// File > Export does. Returns the status line it ends with.
    juce::String exportHeadless (const juce::File& project, const juce::File& out);

    /// Applies the interface language remembered in settings.txt (ADR 0118).
    /// Called once from initialise(), before any component is built: a TRANS()
    /// is resolved when the component that shows it is constructed.
    static void applySavedInterfaceLanguage();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:

    /// Ableton's corner triangle, in a circle so it reads as a control and is
    /// easy to hit: points down while the detail strip is open, up when it is
    /// closed.
    class DetailToggleButton final : public juce::Button
    {
    public:
        DetailToggleButton();

        void setOpen (bool shouldBeOpen);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        bool open_ = true;
    };

    /// A thin seam you can drag (ADR 0049). It reports how far the mouse moved
    /// along its axis; the owner resizes the panels on either side and saves
    /// the result on release.
    class SplitHandle final : public juce::Component
    {
    public:
        explicit SplitHandle (bool verticalSeam);

        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        std::function<void()> onDragStart;
        std::function<void (int delta)> onDrag;
        std::function<void()> onDragEnd;
        /// Double click: the seam's way back to the size the layout picks.
        std::function<void()> onReset;

    private:
        bool verticalSeam_;
        bool hot_ = false;
        int start_ = 0;
    };

    enum class View
    {
        arrangement,
        mixer
    };

    void timerCallback() override;

    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    // On-screen keyboard (ADR 0052): mouse or computer keys play the same
    // live path as a MIDI device (monitoring + REC take).
    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void toggleSoftKeyboard();
    /// Z / X over the on-screen keyboard: moves the octave the computer keys
    /// play in. JUCE's keyboard has no octave keys of its own, so the mapping
    /// is owned here (ADR 0052).
    void shiftKeyOctave (int steps);
    void updateLiveMidiEnabled();
    juce::MidiKeyboardState keyboardState_;
    std::unique_ptr<juce::MidiKeyboardComponent> softKeyboard_;
    juce::TextButton keysButton_ { TRANS ("Keys") };
    bool softKeyboardVisible_ = false;
    /// KeyPress base octave (JUCE maps A to 12 * base): 5 puts A on MIDI 60,
    /// which the app calls C3. 0..9 keeps every mapped key inside 0..119.
    int keyOctave_ = 5;
    juce::SpinLock midiProducerLock_;

    // ------------------------------------------------------------------
    // Live keyboard and metronome (ADR 0050)
    // ------------------------------------------------------------------
    /// Fills the combo from the current device list; keeps the saved device
    /// selected when it is still plugged in.
    void refreshMidiInputs();
    /// Opens `identifier` (empty = off) and remembers it in settings.txt.
    void openMidiInput (const juce::String& identifier, bool save = true);
    /// Ticks for "now" in beats, for the take's note positions.
    [[nodiscard]] double playheadBeats() const;
    [[nodiscard]] double samplesPerBeat() const;
    void refreshRecordButton();
    /// Track the keyboard plays on: the armed track, else the selected one.
    [[nodiscard]] model::TrackId liveTargetTrack() const;
    /// Armed track only; arm is UI state (the model has no arm field).
    void setArmedTrack (int trackIndex);
    /// Input monitoring on/off (ADR 0074): the armed track's own chain hears
    /// the device input. Off is the only way to rehearse against a built-in
    /// microphone without disarming.
    void setMonitorEnabled (bool on);
    /// The thin console-style level bar at the right end of the control bar.
    /// paint() draws it and the timer repaints it, so both ask for one rect.
    [[nodiscard]] juce::Rectangle<float> meterStrip() const;
    /// Message thread. Hands the player the track that should monitor, or 0.
    /// Called whenever the armed track, the switch or the player changes.
    void applyMonitorRouting();
    [[nodiscard]] model::ClipId recordTargetClip() const;
    void toggleRecord();

    // Audio recording (ADR 0053). The audio thread only touches the atomic
    // writer pointer and JUCE's lock-free ThreadedWriter FIFO; the file is
    // written by recordThread_ and becomes a clip on the message thread.
    bool startAudioRecording();
    void finishAudioRecording();
    void releaseAudioWriters();
    /// True once the callback has written a block of any take. The timer ends
    /// a take when the transport stops, but never before the first block: the
    /// play request and the callback settling are one block apart.
    [[nodiscard]] bool anyTakeStarted() const;
    /// One armed track's take (ADR 0075). The audio callback reads only the
    /// atomics in takeSlots_; the file and its writer belong to this thread.
    struct TakeSlot
    {
        std::atomic<juce::AudioFormatWriter::ThreadedWriter*> writer { nullptr };
        std::atomic<int> mode { 2 };              // TakeInput
        std::atomic<std::int64_t> startSample { -1 };
        std::atomic<std::int64_t> frames { 0 };
        /// Punch window in playhead time (ADR 0076); -1 = record the whole
        /// take. Published before the writer, so the callback that sees the
        /// writer also sees the window.
        std::atomic<std::int64_t> gateStart { -1 };
        std::atomic<std::int64_t> gateEnd { -1 };
    };

    struct AudioTake
    {
        model::TrackId track = 0;
        juce::File file;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    };

    static constexpr int maxAudioTakes = 16;

    juce::TimeSliceThread recordThread_ { "PhreeDaw recorder" };
    std::array<TakeSlot, maxAudioTakes> takeSlots_ {};
    std::vector<AudioTake> audioTakes_;
    std::atomic<std::uint64_t> callbackCount_ { 0 };
    int recordLatency_ = 0;
    bool audioRecording_ = false;
    std::vector<float> silentInput_;
    void captureNoteOn (int pitch, double beat, float velocity);
    void captureNoteOff (int pitch, double beat);
    /// Message thread: turns queued keyboard events into take notes.
    void drainTakeQueue();
    [[nodiscard]] bool capturing() const;
    /// Writes the take into the clip's pattern as one undoable command.
    void commitMidiTake();

    // MIDI CC automation (ADR 0083). The MIDI thread only enqueues; every
    // model read/write happens on the message thread.
    void drainCCQueue();
    void handleCCEvent (const CCEvent&);
    void applyCCValue (const model::Track&, const std::string& parameter, double value);
    void armCCLearn (model::TrackId, const std::string& parameter);
    void bindMidiCC (model::TrackId, int controller, const std::string& parameter);
    void clearMidiCC (model::TrackId);
    void setCCWrite (bool);
    void commitCCTake();
    void setClickEnabled (bool);
    /// Count-in length in samples for the current tempo and meter (ADR 0078).
    [[nodiscard]] std::int64_t countInSamples() const;
    void setPreCountBars (int bars);
    void showClickMenu();
    void audioDeviceIOCallbackWithContext (const float* const*,
                                           int,
                                           float* const*,
                                           int,
                                           int,
                                           const juce::AudioIODeviceCallbackContext&) override;

    void configureAudio();

    /// Opens the audio device. Called from the first paint, not the constructor:
    /// the window has to be on screen before WASAPI takes its seconds to start
    /// (startup report). Same settings and same two inputs as before (ADR 0053).
    void openAudioDevice();
    /// Writes the audio sentence at the front of the status line and keeps what
    /// follows it (the project state, or a message the user caused since).
    void setAudioSentence (const juce::String& sentence);

    /// File -> Audio Settings: device, sample rate, buffer (ADR 0037).
    void showAudioSettings();
    /// Device manager change: saves the setup and, when the rate or block
    /// size moved, converts the project and rebuilds every engine.
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void applyDeviceConfig();
    [[nodiscard]] static juce::File audioSettingsFile();

    /// Preferences (today only the theme) live next to the project file:
    /// `%APPDATA%/PhreeDaw/settings.txt`.
    [[nodiscard]] static juce::File settingsFile();
    /// `%TEMP%/PhreeDaw/settings.txt`: where the theme is remembered when the
    /// profile directory cannot be written (same fallback as a project save).
    [[nodiscard]] static juce::File fallbackSettingsFile();
    void showSettings();
    void applyTheme (int index, bool save);
    /// Language choice (ADR 0118): a preference like the theme, applied at the
    /// next start rather than live.
    void setInterfaceLanguage (const juce::String& code);
    juce::String interfaceLanguage_ { "en" };

    /// Panel sizes from a seam drag or from settings.txt. Both clamp to the
    /// window so a size remembered on a bigger screen cannot squeeze the
    /// timeline out of existence.
    void setBrowserWidth (int pixels);
    void setDetailHeight (int pixels);
    /// Writes the panel sizes (and the theme) and says whether it stuck.
    void rememberLayout();
    /// `slot`: 0 background, 1 panel, 2 accent. Builds a custom palette on top
    /// of the selected theme's track colours and applies it immediately.
    void applyCustomColour (int slot, juce::Colour colour, bool save);
    void refreshLookAndFeelColours();
    /// Re-applies stored colours (chips, buttons, labels) after a palette swap.
    void refreshThemeColours();
    /// Reads `settings.txt`: the theme name and, when present, the custom
    /// background / panel / accent that override it.
    void applySavedTheme();
    /// True when the preference reached disk; the theme still applies when it
    /// did not (the status line then says it will not be remembered).
    bool saveSettings();
    /// Moves a loaded project to the device rate (transient, not undoable).
    void convertToDeviceRate (model::Project&);
    void configureLabel (juce::Label&, float height, juce::Colour, juce::Justification);

    /// `<Documents>/PhreeDaw/M3/M3.phd`: the fallback bundle. Every launch
    /// starts an untitled bundle instead; M3 saves only the model JSON, and the
    /// demo content bank is deterministic and regenerated on load.
    [[nodiscard]] juce::File sessionFile() const;
    [[nodiscard]] SessionProject loadSessionOrDemo (bool& loaded, juce::String& error);
    bool saveSession();

    //--- Saved baseline: Save, Don't Save, the title asterisk ----------------
    // Autosave keeps writing the project file after every edit (crash
    // protection). `savedBaseline_` is the project as of the last *explicit*
    // save, so it is what "unsaved changes" and "Don't Save" are measured
    // against.
    SaveBaseline savedBaseline_;
    bool windowDirty_ = false;         // last answer shown in the title
    bool dirtyCheckRunning_ = false;   // re-entrancy guard (plugin capture)
    bool autosaveSuppressed_ = false;  // after "Don't Save": no write may undo it
    bool quitPromptOpen_ = false;      // one prompt at a time
    std::function<void()> afterSave_;  // run when the explicit save lands (quit)

    /// File -> Save (CTRL+S): writes the saved document and takes the
    /// baseline. At the default location this is Save As, dialog included.
    bool saveProject();
    [[nodiscard]] bool projectHasUnsavedChanges();
    void takeBaseline();
    void refreshTitleDirty();
    void finishAfterSave();
    /// "Don't Save": writes the baseline back. False (with a status) when the
    /// restore could not be written; the autosaved file is then kept.
    bool discardUnsavedChanges();
    /// Runs `proceed` at once when nothing is unsaved, otherwise after Save /
    /// Don't Save in the three-button prompt. Cancel does nothing.
    void confirmLeaveProject (std::function<void()> proceed);

    /// Collects every referenced media file into `targetFile`'s folder, writes
    /// the project there and adopts the rewritten paths (ADR 0112). `sourceFile`
    /// is where the live model's relative paths resolve today (a template or the
    /// previous bundle). False with `error` when the project itself was not
    /// written; `report` still says what happened to the media.
    /// `includeFactory`: Collect All copies the installed factory samples
    /// too, so the folder is the whole project; a plain save leaves them with
    /// the installation (ADR 0104).
    bool saveProjectBundle (const juce::File& sourceFile, const juce::File& targetFile,
                            MediaCollectReport& report, juce::String& error,
                            bool includeFactory = false);

    /// The project every edit is saved to: the last opened / saved-as file,
    /// or the default M3.phd. Remembered in last-project.txt.
    [[nodiscard]] static juce::File appDataDirectory();
    /// The pack the app reads from: the install next to the executable when it
    /// is there, otherwise the copy downloaded into the user library. Empty
    /// when the pack is not installed at all (ADR 0079).
    [[nodiscard]] static juce::File factorySamplesDirectory();
    /// The install's own pack: ADR 0112 keeps its files absolute because they
    /// belong to the machine's PhreeDaw, while a library copy is per-machine
    /// and is collected into the project.
    [[nodiscard]] static juce::File bundledFactorySamplesDirectory();
    /// `<Documents>/PhreeDaw/User Library`: created on launch, never touched.
    [[nodiscard]] static juce::File userLibraryDirectory();
    [[nodiscard]] static juce::File projectDirectory();
    [[nodiscard]] static juce::File defaultSessionFile();
    [[nodiscard]] bool loadProjectFile (const juce::File&, SessionProject& out, juce::String& error);
    void setProjectFile (const juce::File&);
    /// A name no project on disk has yet; nothing is written until the first edit.
    [[nodiscard]] static juce::File newUntitledProjectFile();
    void refreshWindowTitle();
    void parentHierarchyChanged() override;

    // File menu: New / Open... / Save As... / Collect All and Save.
    void showFileMenu();
    void showEditMenu();
    void refreshClips();
    void showShortcuts();
    void showMeterMenu();
    void applyTimeSignature (model::TimeSignature);
    void showAbout();
    void newProject (const juce::File& fromTemplate = {});
    /// Save As and Collect All and Save share this: collect, write, adopt.
    void collectAllAndSave();
    void showSavePermissionError (const juce::File& folder);
    void appendMediaReport (const MediaCollectReport& report);
    void showMediaReport (const MediaCollectReport& report);

    // Mix snapshots (ADR 0085): capture the current mix, recall one as a
    // single undo step, update it with the current mix, or delete it.
    void captureSnapshot();
    void recallSnapshot (model::SnapshotId);
    void updateSnapshot (model::SnapshotId);
    void deleteSnapshot (model::SnapshotId);
    /// A small in-app naming panel (ADR 0060): the callback returns false and
    /// fills `error` to keep the panel open on a rejected name.
    void showSnapshotNamePanel (
        const juce::String& title, const juce::String& initial,
        std::function<bool (const juce::String&, juce::String&)> onAccept);

    /// MIDI generators (ADR 0087): one in-app panel for melody, rhythm and
    /// chords, and the path that turns its settings into one SetPattern.
    void showGeneratePanel();
    void generateIntoPianoRoll (const GenerateSettings&);

    // Templates and user shortcuts (ADR 0062).
    [[nodiscard]] static juce::File templateFolder();
    [[nodiscard]] static juce::Array<juce::File> templateFiles();
    void saveAsTemplate();
    [[nodiscard]] static juce::File shortcutsFile();
    void loadShortcuts();
    void editShortcuts();
    std::vector<std::pair<juce::KeyPress, juce::KeyPress>> shortcutMap_;
    /// The F1 panel, kept so a later visit re-reads the file: it is created
    /// once and lives with its window.
    ShortcutsPanel* shortcutsPanel_ = nullptr;
    juce::Time shortcutsStamp_;
    void openProject();
    void openProjectFile (const juce::File&);

public:
    /// A project opened from Windows (a double-click on a .phd, or its
    /// bundle folder): asks about unsaved edits first, like File > Open.
    void openFromShell (const juce::File& fileOrBundle);

private:
    [[nodiscard]] static juce::File lastProjectFile();
    void toggleDetailTab();
    void togglePlayFromOrigin();
    void returnToPlayOrigin();
    std::int64_t playOrigin_ = 0;     // where SPACE starts: the ruler click or the selection
    bool playOriginIsClip_ = false;   // follows the selected clip if it is moved
    void saveProjectAs (bool includeFactory = false);

    /// File -> Export Audio: offline stereo mixdown of the whole arrangement
    /// plus a 2 s tail, 24-bit WAV / AIFF / FLAC. Render cihaz oranında
    /// çalışır; dosya Export Format oranında yazılır (ADR 0091).
    /// Bir bölge seçiliyse yalnız o aralık render edilir (loop veya zaman seçimi).
    void exportAudio (std::optional<model::LoopRegion> region);
    void exportStems();

    // Audio clip processing (ADR 0064).
    [[nodiscard]] std::shared_ptr<const dsp::SampleBuffer> clipBuffer (const model::Clip&) const;
    void normalizeClip (model::ClipId);
    void reverseClip (model::ClipId);
    /// Offline repair (ADR 0099): a selected noise print for denoise, short
    /// spikes in the selection (or the whole clip) for declick. Both write a
    /// new 32-bit file and repoint the clip in one undo step.
    void denoiseClip (model::ClipId, std::int64_t from, std::int64_t to);
    void declickClip (model::ClipId, std::int64_t from, std::int64_t to);
    /// Offline monophonic pitch correction (ADR 0102): snap the selection, or
    /// the whole clip when empty, to the chosen scale (chromatic by default).
    /// One new file and one undo step, like the repairs above.
    void pitchCorrectClip (model::ClipId, std::int64_t from, std::int64_t to,
                           PitchScale scale = PitchScale::chromatic, int root = 0,
                           float strength = 1.0f);
    /// Pool entry behind a clip's content, or null when it left the pool.
    [[nodiscard]] const model::AudioFile* sourceAudioFile (const model::Clip&) const;
    bool replaceClipAudio (model::ClipId, std::vector<float> left, std::vector<float> right,
                           const juce::String& suffix, const juce::String& commandName,
                           const juce::String& status);
    int exportBits_ = 24;          // 16 / 24 / 32 (float), ADR 0063
    bool exportDither_ = true;     // TPDF when writing 16-bit
    int exportRate_ = 0;           // 0 = cihaz oranı, değilse Hz (ADR 0091)
    int exportMp3Kbps_ = 320;      // MP3 bitrate: 128 / 192 / 256 / 320
    const model::Project* exportProject_ = nullptr;   // set while a stem renders
    juce::String exportMixdown (const juce::File&, std::optional<model::LoopRegion> region);

    /// The export graph over `project` (ADR 0041): shared rack modules and
    /// plugin hosts, MIDI effects and device lanes. Strips only when asked:
    /// the mixdown has always rendered without them. Message thread, with the
    /// live player gone.
    bool buildOfflinePlayer (ArrangementPlayer&, const model::Project& project,
                             std::vector<sandbox::HostProcess*>& hosts,
                             juce::String& pluginError, bool withStrips);

    // Track freeze (ADR 0125). One render at a time, on its own thread; the
    // live player stays down until it is done, and rebuilds wait for it.
    struct FreezeJob;
    std::unique_ptr<FreezeJob> freezeJob_;
    std::vector<model::TrackId> freezeQueue_;
    bool frozenEditRefused_ = false;
    std::string frozenEditCommand_;
    juce::String freezeNotice_;
    void freezeTracks (const std::vector<model::TrackId>& tracks);
    void unfreezeTracks (const std::vector<model::TrackId>& tracks);
    [[nodiscard]] std::vector<model::TrackId> selectedTrackIds() const;
    void startNextFreeze();
    void pollFreeze();
    void cancelFreeze();
    void unfreezeMissingFiles();
    void watchFrozenEdits();
    void afterFreezeChange();
    juce::String writeAudioFile (const juce::File&, const std::vector<float>& left,
                                 const std::vector<float>& right);
    /// .mp3: resamples to 44.1/48 kHz, dithers for 16-bit and hands the file to
    /// Media Foundation's encoder through a temporary .mp3, then swaps it in.
    juce::String writeMp3File (const juce::File&, const std::vector<float>& left,
                               const std::vector<float>& right);
    /// Replaces the open project (after New / Open) and rebuilds everything.
    void adoptSession (SessionProject);

    /// Copies each plugin track's live chunk and each insert effect's live
    /// chunk into the model through transient commands (no undo entry). True
    /// if anything changed.
    bool capturePluginStates();

    /// Re-derives session_.bank from the model (patterns + track
    /// instruments, ADR 0024). Called before every engine rebuild so the
    /// engines always play what the model says. False (with a status) if the
    /// project cannot be played.
    bool refreshContent();
    [[nodiscard]] const InstrumentBank& instruments();
    void attachAudioCallbackIfReady();
    void rebuildArrangement();
    void showView (View view);
    void refreshViewChrome();
    void refreshMixer();
    void mixerSetGain (model::TrackId, double db, bool commit);
    void mixerSetPan (model::TrackId, double pan, bool commit);
    void mixerSetSend (model::TrackId owner, model::TrackId target, double gain, bool commit);
    void mixerSetMuteSolo (model::TrackId, bool solo, bool on);
    void mixerSetOutput (model::TrackId, model::TrackId output);
    /// Master fader (ADR 0069): live to the engines while dragging, one
    /// SetMasterGain (and one save) on release.
    void setMasterGain (double db, bool commit);
    /// Drag reorder (ADR 0069): MoveTrack, then both engines rebuild from the
    /// new track order and the moved track stays selected.
    void moveTrackTo (model::TrackId, int targetIndex);

    /// The shared OUT menu (mixer strip and arrangement header, ADR 0047):
    /// Master, every group that would not make a cycle, "New group...".
    void showTrackOutputMenu (model::TrackId);

    void mixerAddBus (model::TrackKind kind);
    void mixerAddGroupFor (model::TrackId);

    /// Pushes `trackAudible` for every track into both engines without a
    /// rebuild: mute/solo are fader state, so playback keeps running (ADR 0047).
    void applySilenceState();

    void setPlaying (bool shouldPlay);
    void stopAll();
    void toggleSelectedLegato();
    void refreshLegatoButton();
    void refreshFollowControls();
    void seekArrangement (std::int64_t sample);
    void applyArrangementEdit (model::ClipId, int track, model::Placement);
    void moveClipToTrack (model::ClipId, int track, model::Placement);
    void createClipAt (int track, std::int64_t start);
    void showTrackMenu (int track);
    void setTrackMuteSolo (int track, bool solo, bool on);

    /// SOLO on a track: exclusive (every other solo goes off in the same undo
    /// step) unless CTRL is held, which adds it to the soloed ones.
    [[nodiscard]] std::unique_ptr<model::Command> soloCommand (model::TrackId, bool on) const;
    void addTrack();
    void scanPlugins();
    void addPluginFile (model::TrackId);
    /// Adds a .vst3 bundle to the list and puts its first instrument on the
    /// track. Returns false (status set) when the bundle has no instrument.
    bool usePluginBundle (model::TrackId, const juce::File& bundle);
    void importFilesAt (const juce::StringArray& files, int track,
                        std::int64_t start, bool onLabel);
    void chooseMidiFile (model::TrackId);

    // Browser (ADR 0032).
    void refreshBrowser();
    void toggleBrowser();
    void toggleDetail();
    void addBrowserPlace();
    [[nodiscard]] juce::File browserPlacesFile() const;
    [[nodiscard]] int browserTargetTrack() const;
    void applyBrowserItem (const juce::String& description, int track,
                           std::int64_t start, bool onLabel);
    /// A drop on the empty space under the last track: a track that plays the
    /// dropped instrument, or an audio track that receives the dropped files.
    void createTrackFromDrop (const juce::StringArray& items, std::int64_t start);
    void previewFile (const juce::File&);
    void applyClipMix (model::ClipId, model::ClipMix, const juce::String& done);
    void showClipMenu (model::ClipId);
    void applyAutomation (model::TrackId, const std::string& parameter,
                          std::vector<model::AutomationPoint> points);
    void stopPreview();
    /// Copies `file` into the project's media folder and returns the path to
    /// store in the model (project-relative, ADR 0104). A file already in that
    /// folder, or a factory sample, keeps its current path. Falls back to the
    /// absolute path when the copy fails, so an import still plays locally.
    [[nodiscard]] std::string projectAudioPath (const juce::File&);
    /// One audio file -> one audio clip at `start` on the `track` lane index
    /// ("ImportAudio"). Reuses the pool entry when the same path is already in
    /// the project, and clears whatever the clip lands on first (ADR 0051).
    bool importAudioAt (int track, std::int64_t start, const juce::File&,
                        std::int64_t& end, juce::String& error);
    [[nodiscard]] juce::File pluginListFile() const;
    void applyTrackEdit (std::unique_ptr<model::Command>, const juce::String& done);

    // Time selection (ADR 0081): what the lanes report as a range, applied to
    // the clips under it. Each one is a single undo entry.
    void deleteTimeSelection();
    void splitTimeSelection();
    void loopTimeSelection();
    /// "BAR 001 - 002": the selection, the loop and the status line all say
    /// time the same way.
    [[nodiscard]] juce::String barRangeLabel (std::int64_t start, std::int64_t end) const;

    // Bottom detail strip (detail view): device chain and selected clip.
    void refreshDetailPanel();
    /// The track the device tab is showing: the selected clip's track, or the
    /// track the browser last targeted when nothing is selected.
    [[nodiscard]] const model::Track* detailTrack() const;
    /// The master channel as the selected one (ADR 0123): Device view edits
    /// its chain until a track or clip is selected.
    void setMasterSelected (bool selected);
    void selectMaster();
    bool masterSelected_ = false;
    void detailOpenInstrument();
    void detailAddEffect (int effectIndex);
    /// One insert edit: 1 editor, 2 bypass, 3 up, 4 down, 5 remove.
    void detailInsertAction (int insertIndex, int action);
    void detailInsertParam (int insertIndex, int param, float value, bool gestureEnd);

    /// Right-click on an insert card's knob (ADR 0124): show that parameter's
    /// lane on the device's track, or on the master's row.
    void detailInsertAutomate (int insertIndex, int param);

    /// Right-click on the MASTER header (ADR 0124): its automation lanes.
    void showMasterMenu();

    /// One submenu per insert of `track` with its automatable parameters;
    /// each item's lane name is appended to `paramLanes`, its id is 6000 +
    /// that index. Never creates a plugin host.
    void addInsertLaneMenus (juce::PopupMenu& automation, const model::Track& track,
                             const std::string& shown, std::vector<std::string>& paramLanes);
    /// A sample dropped on the detail strip (ADR 0080): the selected track
    /// becomes a sampler of that file, so the notes written for it play it.
    void loadSampleIntoDevice (const juce::File&);
    /// The same edit addressed by track and insert identity, so an open
    /// in-app editor keeps working after the selection or chain order moved.
    void setInsertParam (const model::Track&, std::size_t insertIndex,
                         int param, float value, bool gestureEnd);
    /// EQ8 editor window (ADR 0066): one in-app panel per open insert.
    void openEq8Editor (model::TrackId, model::InsertId);
    void syncEq8Editor();

    /// Fixed channel strip (ADR 0082): the device node for one slot, shared by
    /// both engines. Null only if the built-in module failed to load.
    std::unique_ptr<engine::AudioNode> makeStripNode (const model::Track&, model::StripSlot);
    /// Mixer pills: on/off changes the graph (rebuild), a knob is live state.
    void toggleStripDevice (model::TrackId, model::StripSlot, bool on);
    void setStripParam (model::TrackId, model::StripSlot, int param, float value,
                        bool gestureEnd);
    /// Strip device editor window, addressed by (track, slot) so it survives
    /// selection and rebuilds.
    void openStripEditor (model::TrackId, model::StripSlot);
    void syncStripEditor();

    // Track names (Ableton habit): a track is named after its instrument
    // until the user renames it; header click selects, double-click renames.
    [[nodiscard]] juce::String instrumentLabelText (const std::string& key) const;
    /// Decodes every "sample:" instrument the project names into the bank,
    /// resolving relative paths against `projectFile` (the file being opened,
    /// not the session's previous file). Returns the names of files that could
    /// not be found; they play silence.
    [[nodiscard]] juce::StringArray syncSampleInstruments (const model::Project&,
                                                           const juce::File& projectFile);
    [[nodiscard]] std::string instrumentLabel (const std::string& key) const;
    [[nodiscard]] std::unique_ptr<model::Command> instrumentChange (int track, const std::string& key);
    void selectTrack (int track);
    void addQuickTrack (bool midi);

    /// A double-clicked sample in the browser: a new MIDI track that plays it
    /// with the Sampler (Ableton's Simpler habit), selected, Device View up.
    void addSampleTrack (const juce::File& sample);
    void groupSelectedTracks();
    void ungroupSelectedTrack();
    void renameTrack (int track, const juce::String& name);
    void refreshSessionTrackLabels();
    void addPhlyInsert (model::TrackId, const juce::String& typeId);
    /// Appends an insert ("phly:..." or "vst3:...") to a track's chain.
    /// `state` is the device state it starts with (a factory preset); empty
    /// means the device's default patch.
    void addInsert (model::TrackId, const std::string& key, std::string state = {});
    /// The insert card's Preset button: the device's factory presets, applied
    /// to that insert as one undo step (index into the device tab's inserts).
    void showInsertPresetMenu (int insertIndex);
    void randomizeInsert (int insertIndex);
    /// Appends De-esser -> Comp -> EQ as one chain (one undo step).
    void addVocalChain (model::TrackId);
    /// CONVOLVE custom IR (ADR 0103): set or clear the "ir=" line in the
    /// insert state. Both are one undo step.
    void chooseConvolutionIr (model::InsertId);
    void clearConvolutionIr (model::InsertId);
    void applyConvolutionIr (model::InsertId, const juce::String& path);

    void openPianoRoll (model::ClipId);
    void closePianoRoll();
    void refreshPianoRoll();
    void applyPatternEdit (model::Pattern);
    void updatePianoRollPlayhead();

    // Audio clip sample editor (ADR 0046): the selection becomes the placement
    // slice or the loop region, and the warp setting goes through one command
    // that rescales the content positions with it.
    void trimSelectedAudioClip (std::int64_t from, std::int64_t to);
    void loopSelectedAudioClip (std::int64_t from, std::int64_t to);
    void applyClipWarp (model::ClipWarp);
    /// Slice markers for the selected audio clip (ADR 0084): transient onsets
    /// in its rendered content, in content samples. Empty when nothing is
    /// decoded. Message thread; allocates the mono mixdown.
    [[nodiscard]] std::vector<std::int64_t> detectSliceMarkers (float sensitivity) const;

    /// Detects the clip's onsets and replaces its warp anchors with those
    /// snapped to the 1/16 grid (ADR 0095); one SetClipWarp undo step.
    void anchorsFromDetectedOnsets (float sensitivity);
    /// Splits the selected audio clip at `markers` (content samples) as one
    /// undoable "SliceClip" step. No markers, a marker outside the clip or an
    /// enabled loop leaves the project untouched and says why in the status.
    void sliceSelectedAudioClip (const std::vector<std::int64_t>& markers);
    /// ADR 0088: the selected audio clip's markers become notes on a new MIDI
    /// track (one undoable "SampleToMidi" step). The audio clip is not changed.
    void sampleToMidi (const std::vector<std::int64_t>& markers);
    /// Rendered content length of a clip in samples (warped when it has a
    /// render, decoded file otherwise, beat length for pattern content).
    [[nodiscard]] std::int64_t clipContentSamples (const model::Clip&) const;

    void deleteSelectedClip();
    /// DELETE with track headers selected (one or many): removes the tracks
    /// and their groups' subtrees as one undo step.
    void deleteSelectedTracks();
    /// CTRL+E / CTRL+J: split the selected clip at the playhead, or join it
    /// with the clip that continues it (ADR 0038).
    void splitOrJoinSelectedClip (bool join);

    // Clip clipboard (ADR 0039): CTRL+C / X / V, CTRL+D duplicates after itself.
    void copySelectedClip (bool cut);
    void pasteClip();
    void duplicateSelectedClip();
    void copyClipTo (model::ClipId, int track, model::Placement);
    void duplicateTimeSelection();
    void placeClipCopy (const model::Clip&, const model::Pattern*, model::TrackId,
                        std::int64_t start, const juce::String& what);
    void createSessionSlotClip();
    void deleteSessionSlotClip();
    [[nodiscard]] std::int64_t nextFreeTrackStart (const model::Track&) const;
    void setLoopEdgeAtPlayhead (bool startEdge);
    void toggleSelectedLoop();
    /// TAKES chip clicked (ADR 0077): `row` indexes the panel's take list,
    /// where row 0 is the active take, so row N switches to the Nth alt take.
    void selectClipTake (int row);
    void setArrangementLoopIn();
    void setArrangementLoopOut();
    void addMarkerAtPlayhead();
    void removeMarkerNearPlayhead();
    void toggleArrangementLoop();
    void applyArrangementLoop();
    bool selectedClipLoopContext (const model::Clip*& clip,
                                  std::int64_t& contentSamples,
                                  double& samplesPerBeat);
    void commitLoopChange (model::ClipId, const model::Loop&, double samplesPerBeat);
    void finishTakeNow();
    void commitTake();
    void commitTempo (double bpm);
    void syncTempoControl();
    void undoLastEdit (bool redo);
    void refreshArrangement();
    void refreshTransport();
    void refreshPositionLabel();
    void updateStatus();

    [[nodiscard]] double samplesPerBar() const;

    /// The model fields the two playback engines snapshot at build time.
    /// undoLastEdit compares it before/after a history step to rebuild only
    /// the engine that the undone command actually invalidated.
    struct EditSnapshot
    {
        std::vector<std::pair<model::ClipId, model::Placement>> placements;
        std::vector<std::pair<model::ClipId, model::Loop>> loops;
        std::vector<std::pair<model::ClipId, model::ClipWarp>> warps;
        /// What each clip plays. A take switch changes this without touching
        /// the placement, so undo has to notice it too (ADR 0077).
        std::vector<std::pair<model::ClipId, model::ContentRef>> contents;
        std::vector<model::Marker> markers;
        std::vector<model::Pattern> patterns;
        std::vector<model::AudioFile> audioFiles;
        std::vector<std::vector<model::AutomationLane>> automation;
        std::vector<std::string> instruments;
        std::vector<std::vector<model::Insert>> inserts;
        /// Fixed channel strip per track (ADR 0082). State text is cleared:
        /// a knob edit is applied live, only the on/off flags change topology.
        std::vector<model::ChannelStrip> strips;
        std::vector<int> muteSolo;      // bit 0 mute, bit 1 solo
        std::vector<model::TrackId> trackOrder;
        /// Fader/pan and routing (ADR 0085). A recall changes these without
        /// touching a clip; undo has to refresh the mixer, and a routing or
        /// send change needs both engines rebuilt.
        std::vector<double> gains;
        std::vector<double> pans;
        std::vector<model::TrackId> outputs;
        std::vector<std::vector<model::Send>> sends;
        double tempo = 0.0;
        model::TimeSignature meter;
        double masterGainDb = 0.0;
        /// Freeze per track (ADR 0125): which chain the engine builds.
        std::vector<std::optional<model::TrackFreeze>> freezes;

        friend bool operator== (const EditSnapshot&, const EditSnapshot&) = default;
    };

    [[nodiscard]] EditSnapshot captureEditSnapshot() const;

    PhreeLookAndFeel lookAndFeel_;

    juce::Label title_, status_, tempoLabel_, positionLabel_,
                panelTitle_;

    juce::TextButton arrangementTab_ { TRANS ("Arrangement") };
    juce::TextButton mixerTab_ { TRANS ("Mixer") };
    TransportButton playButton_ { TransportButton::Kind::play };
    TransportButton stopButton_ { TransportButton::Kind::stop };
    juce::Slider tempoSlider_;
    // A click in the arrangement, mixer or piano roll ends a device
    // selection, so DELETE goes back to clips and tracks. Declared before
    // those views: it outlives their listener lists.
    struct ClickListener final : public juce::MouseListener
    {
        std::function<void()> onClick;
        void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    };
    ClickListener deviceSelectionEnd_;

    ArrangementView arrangementView_;
    DetailPanel detailPanel_;
    MixerPanel mixerPanel_;
    PianoRoll pianoRoll_;
    SampleEditor sampleEditor_;
    juce::TextButton browserButton_ { TRANS ("Browser") };
    juce::TextButton detailButton_ { TRANS ("Detail") };
    /// The detail strip's own control, in the same corner whether it is open
    /// or closed.
    DetailToggleButton detailToggle_;

    // Panel seams (ADR 0049): browser width, detail-strip height.
    SplitHandle browserSplit_ { true };
    SplitHandle detailSplit_ { false };
    static constexpr int kDefaultBrowserWidth = 210;
    int browserWidth_ = kDefaultBrowserWidth;
    int detailHeight_ = 0;     // 0 = the height the layout picks
    int splitDragStart_ = 0;   // size when the current drag began

    juce::TextButton fileButton_ { TRANS ("File") };
    juce::TextButton editButton_ { TRANS ("Edit") };
    juce::TextButton meterButton_ { "4/4" };
    /// Preferences (themes) next to FILE: the dialog is its own window, so the
    /// header only needs one small entry point.
    juce::TextButton settingsButton_ { TRANS ("Settings") };
    juce::File projectFile_;
    juce::File lastProjectAtLaunch_;   // last-project.txt as this session found it

    struct ClipClipboard
    {
        bool valid = false;
        model::Clip clip;
        std::optional<model::Pattern> pattern;   // content snapshot at copy time
        model::TrackId track = 0;
    };
    ClipClipboard clipClipboard_;
    BrowserPanel browser_;
    bool browserVisible_ = true;
    bool detailVisible_ = true;
    juce::uint32 lastShiftTab_ = 0;   // SHIFT+TAB twice within 400 ms folds the strip
    int lastTrack_ = 0;               // track the browser's double-click targets

    /// Browser preview: a dedicated sampler mixed after the engines. Message
    /// thread is its only scheduler (SPSC), the audio thread its only reader.
    dsp::SamplerNode previewSampler_;
    std::vector<float> previewLeft_, previewRight_;
    std::atomic<bool> previewReady_ { false };
    model::ClipId pianoRollClip_ = 0;   // clip whose pattern is open, 0 = closed
    model::ClipId sampleEditorClip_ = 0;   // audio clip the sample editor shows


    /// Hover hints for busy controls ("arm: visual only for now", clip
    /// lengths). Deliberately short delay so the hint feels
    /// attached to the pointer.
    juce::TooltipWindow tooltipWindow_ { this, 350 };

    juce::Rectangle<int> transportPanel_, bodyPanel_;


    SessionProject session_;
    std::unique_ptr<InstrumentBank> instruments_;   // built at the device rate
    juce::StringArray missingSampleFiles_;           // last sync, for the status line

    /// Hosted plugin instances. Declared before the engines so it is
    /// destroyed after them: player nodes reference its instances.
    PluginRack pluginRack_;

    // Built-in PhlyAudio devices (ADR 0043). Declared before the players so
    // it outlives every graph node that points at one of its modules.
    PhlyRack phlyRack_;

    // Sampler devices (ADR 0055): live knob values per track, outliving the
    // graph nodes that read them; waveform overviews per sample key.
    std::map<model::TrackId, std::unique_ptr<SamplerControls>> samplerControls_;
    std::map<std::string, std::vector<float>> samplePeaks_;
    SamplerControls& samplerControlsFor (const model::Track&);
    std::map<model::TrackId, std::unique_ptr<SynthControls>> synthControls_;
    SynthControls& synthControlsFor (const model::Track&);
    std::map<model::TrackId, std::unique_ptr<DrumRackControls>> drumControls_;
    DrumRackControls& drumControlsFor (const model::Track&);
    int drumSelectedPad_ = 0;   // view state, like the slice markers
    void detailDrumParam (int param, float value, bool gestureEnd);
    void setDrumPadSample (int pad, const juce::File& file);
    /// Asks for an audio file and puts it on the drum pad / multisample zone.
    void chooseDrumPadSample (int pad);
    void clearDrumPad (int pad);
    void auditionDrumPad (int pad);
    void showDrumKitMenu();
    std::map<model::TrackId, std::unique_ptr<MultiSampleControls>> zoneControls_;
    MultiSampleControls& zoneControlsFor (const model::Track&);
    void detailZoneParam (int param, float value, bool gestureEnd);
    std::map<model::TrackId, std::unique_ptr<ArpControls>> arpControls_;
    ArpControls& arpControlsFor (const model::Track&);
    void detailArpParam (int param, float value, bool gestureEnd);

    /// One fixed block of knob values per track, one slot per chain position.
    /// Slots stay put across engine rebuilds, so a reorder never re-targets a
    /// running device; the audio thread only ever reads these atomics.
    std::map<model::TrackId, std::array<MidiFxControls, midiFxMaxDevices>> midiFxControls_;
    std::array<MidiFxControls, midiFxMaxDevices>& midiFxControlsFor (const model::Track&);
    void detailMidiFxParam (int slot, int param, float value, bool gestureEnd);
    /// 1 bypasses the slot's device, 2 removes it: one undo step each.
    void detailMidiFxAction (int slot, int action);
    /// Moves the chain card at `chainPosition` (the arpeggiator included) one
    /// slot, never past the instrument card: one SetTrackMidiFx, one undo step.
    void detailMidiFxMove (int chainPosition, int delta);
    /// A chain card's Preset chip: the slot keeps its place and takes the
    /// preset's values, one undo step, with the running node following the
    /// atomics like a knob move (no rebuild).
    void showMidiFxPresetMenu (int slot);
    /// The sequencer card's < > arrows: move `slot` to the next/previous
    /// factory preset of its bank (one undo step).
    void stepMidiFxPreset (int slot, int direction);
    /// The sequencer card's Random chip: draw a new pattern for `slot`
    /// (one undo step; the device's mode and root stay).
    void randomizeMidiFxSequencer (int slot);
    /// Adds a chain device to `track`, or the arpeggiator when `key` is "arp".
    /// An empty `preset` is the device's defaults; a name that is not in its
    /// bank is refused with a status line. One undo step, like a drop.
    void addMidiFx (int track, const std::string& key, const juce::String& preset);
    [[nodiscard]] std::unique_ptr<NoteInstrument> withMidiFx (std::unique_ptr<NoteInstrument>,
                                                              const model::Track&, double tempo);
    void detailSynthParam (int cardParam, float value, bool gestureEnd);
    void applySynthPreset (int track, int preset);
    /// The browser's preset rows name a preset, never an index: PhlySynth is
    /// loaded on the track first when it is not there yet, then the preset.
    void applySynthPresetNamed (int track, const juce::String& name);
    /// A Sampler factory preset, by name (InstrumentPresets.h), on a track that
    /// already plays `key` (the preset never moves which file plays): one undo
    /// step. An unknown name is refused with a status line.
    void applyInstrumentPresetNamed (int track, const std::string& key, const std::string& name);
    /// The Sampler card's Preset chip: its factory bank, applied to the
    /// selected track as one undo step.
    void showInstrumentPresetMenu();

    /// Names of the Sampler bank with their categories, in bank order, for a
    /// `sample:` key; empty for any other key.
    [[nodiscard]] static std::vector<std::pair<std::string, std::string>> instrumentBank (const std::string& key);

    /// The < > arrows: the next or previous preset after the one last applied
    /// on the track (the first or last when none was).
    void stepInstrumentPreset (int track, int direction);
    std::map<model::TrackId, int> instrumentPresetIndex_;
    void applySynthPatch (int track, const std::string& text, const juce::String& done);
    juce::PopupMenu synthPresetMenu() const;
    void stepSynthPreset (int track, int direction);
    [[nodiscard]] int currentSynthPreset (const model::Track&) const;
    std::map<model::TrackId, int> lastSynthPreset_;   // view state: where < > continue from
    bool handleSynthMenuResult (int track, int result);

    // Sidechain compressors (ADR 0058), per insert id; outlive the graph.
    std::map<model::InsertId, std::unique_ptr<SidechainControls>> sidechainControls_;
    SidechainControls& sidechainControlsFor (const model::Insert&);

    // Device parameter automation (ADR 0057). `project` is the one the player
    // was built from; a frozen track's device lanes are baked (ADR 0125).
    void attachParamLanes (ArrangementPlayer&, const SandboxParamTargets&,
                           const model::Project& project);
    [[nodiscard]] juce::String automationLabelFor (model::TrackId, const std::string& parameter) const;
    [[nodiscard]] double automationStaticFor (model::TrackId, const std::string& parameter) const;
    std::vector<float> samplePeaks (const std::string& key);
    void detailSamplerParam (int param, float value, bool gestureEnd);
    AudioPool audioPool_;   // decoded audio-pool entries (ADR 0031)
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::String pluginErrors_;

    /// Track whose hosted plugin should be restarted by the next engine
    /// rebuild. The restart must happen after the old player (whose nodes hold
    /// that host) is gone, never while the audio thread can still reach it.
    model::TrackId pendingPluginRestart_ = 0;

    model::UndoStack undo_;
    std::unique_ptr<ArrangementPlayer> arrangement_;

    // Live keyboard (ADR 0050): one SPSC queue, drained by whichever engine
    // is audible. The click lives outside both engines because it is monitor
    // only: never recorded, never exported.
    LiveMidi liveMidi_;
    std::unique_ptr<juce::MidiInput> midiInput_;
    juce::ComboBox midiInputBox_;
    MenuTextButton clickButton_ { "Click" };
    juce::TextButton monitorButton_ { "Mon" };
    juce::TextButton recordButton_ { "Rec" };
    juce::TextButton punchButton_ { "Punch" };
    juce::String midiDeviceId_;
    bool clickEnabled_ = false;
    /// Count-in bars before a take (ADR 0078). UI state like CLICK, so it lives
    /// in the settings file, not in the project; 0 = off, up to 2 bars.
    int preCountBars_ = 0;
    /// Input monitoring (ADR 0074): the armed track hears the device input
    /// through its own inserts and fader. The switch is there so a built-in
    /// microphone can be silenced without disarming the take. Atomic because
    /// the audio callback reads it; written on the message thread only.
    std::atomic<bool> monitorEnabled_ { true };

    /// Punch in/out (ADR 0076): an audio take writes only the marked region
    /// and ends by itself at its out point, while playback carries on. UI
    /// state like arm and MON, so it is not in the project file. Atomic
    /// because the audio callback reads it.
    std::atomic<bool> punch_ { false };
    /// Audio thread: the punch window has been written out, the message
    /// thread may close the take (it cannot call finishAudioRecording()).
    std::atomic<bool> punchDone_ { false };
    /// The punch region as it was when the take started (ADR 0076/0077). A
    /// gated capture can end a block short of the out point, so comping asks
    /// whether the take covers the region the user marked — not how many
    /// frames the audio thread happened to receive.
    model::Placement recordPunchSpan_;
    /// Loop length captured when the take started, so a punch or loop take
    /// keeps its layout even if the region is changed while it records.
    std::int64_t recordLoopLength_ = 0;
    void setPunchEnabled (bool on);
    engine::ClickSource clickSource_;
    engine::Transport clickClock_;

    /// Arm is UI state, not model data: it decides where the keyboard plays
    /// and where takes land. Several tracks can be armed at once (ADR 0075);
    /// the keyboard follows the one armed last. Empty = nothing armed.
    std::vector<model::TrackId> armedTracks_;
    [[nodiscard]] bool isArmed (model::TrackId id) const;
    [[nodiscard]] model::TrackId primaryArmedTrack() const;

    /// Which device input a track records (ADR 0075, TakeInput). UI state like
    /// arm, so it is not in the project file; a reopened project starts stereo.
    [[nodiscard]] int takeInputFor (model::TrackId id) const;
    std::map<model::TrackId, int> takeInputs_;
    /// Right-click on an arm chip (ADR 0075).
    void showTakeInputMenu (model::TrackId);
    void setTakeInput (model::TrackId, int mode);
    bool recordArmed_ = false;
    bool wasCapturing_ = false;
    model::ClipId recordClip_ = 0;
    /// A take with no clip to land in: where its clip will go once it is over.
    model::TrackId recordNewClipTrack_ = 0;
    std::int64_t recordNewClipStart_ = 0;
    double takeLastBeat_ = 0.0;
    void startMidiTake();
    /// Beat math lives in MidiTake so it can be tested without a window.
    MidiTake midiTake_;
    /// The MIDI thread stamps the beat and enqueues; only this thread (the
    /// timer) touches midiTake_. Same SPSC ring as LiveMidi.
    TakeQueue takeQueue_;

    /// MIDI CC automation (ADR 0083): the MIDI thread stamps the arrangement
    /// sample and enqueues; the message thread resolves the binding, applies
    /// it live and records points into ccTake_.
    CCQueue ccQueue_;
    CCTake ccTake_;
    bool ccWrite_ = false;
    bool ccWasPlaying_ = false;
    model::TrackId ccLearnTrack_ = 0;
    std::string ccLearnParameter_;

    juce::String statusText_;
    /// The words of the two messages that are rewritten in place: the audio
    /// sentence leads the line and is replaced when the device answers, and the
    /// time-range line is retired when the range goes. Both are kept so the
    /// checks survive a translated line (no English prefix to match).
    juce::String audioSentence_;
    juce::String timeSelectionStatus_;
    int themeIndex_ = 0;

    /// Custom theme state: the three colours a person picks in Settings. They
    /// are layered on `themeIndex_`'s palette, so track colours, play green
    /// and record red stay the chosen theme's.
    bool customActive_ = false;
    juce::Colour customBackground_, customPanel_, customAccent_;

    View view_ = View::arrangement;
    std::int64_t arrangementLength_ = 0;
    // Transport loop and markers (ADR 0045): state is in the project.
    juce::TextButton loopButton_ { "Loop" };
    [[nodiscard]] juce::String barText (std::int64_t sample) const;
    bool commitLoop (model::LoopRegion, const juce::String& done);
    void editLoopFromRuler (model::LoopRegion, bool commit);
    void loopSelectedClip();
    void addMarkerAt (std::int64_t sample);
    void editMarker (model::MarkerId, std::optional<std::int64_t> sample,
                     std::optional<juce::String> name);
    void deleteMarker (model::MarkerId);
    void jumpToMarker (bool next);
    bool audioCallbackAttached_ = false;

    juce::AudioDeviceManager deviceManager_;
    std::vector<float> monoLeft_, monoRight_;
    // Post-master peaks, one atomic per channel: the audio callback stores the
    // block peak, the timer exchanges it and applies the meter's decay. Plain
    // atomics, no locks or allocation (AGENTS.md rule 1).
    OutputFade outputFade_;
    std::map<model::TrackId, std::string> instrumentKeys_;   // what each track played in the last build
    std::atomic<double> clickTempo_ { 120.0 };   // the metronome reads this, not the project
    std::atomic<float> peakLeft_ { 0.0f };
    std::atomic<float> peakRight_ { 0.0f };

    double sampleRate_ = 48000.0;
    int maxBlock_ = 4096;
    float meterLevel_ = 0.0f;          // max of the two, transport/mixer meter
    float meterLevelLeft_ = 0.0f;
    float meterLevelRight_ = 0.0f;

    // Peak-hold: the highest recent channel peak, held for a moment then
    // released. UI thread only; the audio callback never sees these.
    float meterHoldLeft_ = 0.0f;
    float meterHoldRight_ = 0.0f;
    double meterHoldUntilLeftMs_ = 0.0;
    double meterHoldUntilRightMs_ = 0.0;
    double lastMeterTimeMs_ = 0.0;

    // Per-track meters (ADR 0097): the arrangement player's meter nodes are
    // exchanged once per frame and decayed/held on the UI thread. Indexed like
    // Project::tracks().
    std::vector<float> trackMeterLeft_;
    std::vector<float> trackMeterRight_;
    std::vector<float> trackHoldLeft_;
    std::vector<float> trackHoldRight_;
    std::vector<double> trackHoldUntilLeftMs_;
    std::vector<double> trackHoldUntilRightMs_;
    bool audioReady_ = false;
    /// The device opens after the window paints, so the transport, the recorder
    /// and the status line have to know it is not up yet.
    enum class AudioWait { asking, opening, ready, failed };
    AudioWait audioWait_ = AudioWait::asking;
    bool playWhenReady_ = false;   // Space / Play pressed while the device opened
    bool firstPaintSeen_ = false;
    std::atomic<bool> arrangementReady_ { false };
    bool playing_ = false;
    bool tempoDragging_ = false;

    bool takeOverflowed_ = false;
    bool rebuilding_ = false;

    /// Dims the arrangement behind an open in-app panel. It sits between the
    /// window content and the panel, swallows stray clicks so a half-hidden
    /// control cannot be edited by accident, and never takes focus.
    class PanelScrim final : public juce::Component
    {
    public:
        PanelScrim() { setInterceptsMouseClicks (true, false); }

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override {}
    };

    PanelScrim panelScrim_;

    /// Shows or hides the scrim so it is visible exactly while one of the
    /// floating panels is, and keeps it directly beneath them in z-order.
    void updatePanelScrim();

    /// In-app floating panels (ADR 0060): no native peer, so no taskbar
    /// button and no Alt+Tab entry. Declared after deviceManager_ so the
    /// audio selector inside them is destroyed before the manager it watches.
    std::unique_ptr<juce::Component> settingsWindow_;
    std::unique_ptr<juce::Component> shortcutsWindow_;
    std::unique_ptr<juce::Component> audioSettingsWindow_;
    std::unique_ptr<juce::Component> eq8Window_;
    Eq8Editor* eq8Editor_ = nullptr;
    model::TrackId eq8TrackId_ = 0;
    model::InsertId eq8InsertId_ = 0;

    /// The fixed channel strip's device editor (ADR 0082): one window, showing
    /// whichever (track, slot) was opened last.
    std::unique_ptr<juce::Component> stripWindow_;
    DeviceCard* stripCard_ = nullptr;
    model::TrackId stripTrackId_ = 0;
    model::StripSlot stripSlot_ = model::StripSlot::eq;

    /// Snapshot naming panel (ADR 0085). Rebuilt for each prompt; the window
    /// owns the panel and the panel owns the accepted callback.
    std::unique_ptr<juce::Component> snapshotNameWindow_;

    /// MIDI generator panel (ADR 0087). Built once so the seed and the last
    /// choices survive a close; the window owns the panel.
    std::unique_ptr<juce::Component> generateWindow_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace phree::m3

