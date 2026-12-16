#pragma once

#include "SandboxBridge.h"

#include <phree/model/Project.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    Owns the VST3 list and one host process per track instrument or insert
    effect (ADR 0029, ADR 0041). Scanning stays in this process; hosting
    always runs in a child process, so a plugin crash takes down only that
    track or insert.

    Message thread only, except `hostFor` being called during player builds.
*/
class PluginRack
{
public:
    PluginRack();
    ~PluginRack();

    /// Device rate/size. Changing it drops the hosts; they are recreated by
    /// the next player build.
    void setAudioConfig (double sampleRate, int maxBlockSize);

    /**
        Scans the default VST3 folders in the background. Every bundle is
        probed in a child process (this executable with --scan-vst3), so a
        plugin that crashes or blocks on a dialog during the probe is killed
        after a timeout and reported as failed instead of taking the DAW down.
        `onDone` runs on the message thread with the failure report.
        Returns false if a scan is already running.
    */
    bool startScan (std::function<void (const juce::String& report)> onDone);

    [[nodiscard]] bool isScanning() const noexcept;

    /// "12/57" while scanning, empty otherwise. Message thread.
    [[nodiscard]] juce::String scanProgress() const;

    /// Child-process side of a scan: writes every type found in `bundle` to
    /// stdout as XML. Returns the process exit code.
    static int runScanChild (const juce::String& bundle);

    /**
        Headless smoke test of the whole hosting path: loads the first
        instrument in `bundle` in a sandbox process, plays a one-bar C-minor
        arpeggio through a real ArrangementPlayer + SandboxInstrumentNode and
        prints peak/RMS, latency, underruns and the state round-trip.
        Exit code 0 when the plugin made sound, 1 when silent, 2 when it did
        not load (or the player could not be built), 3 when the state document
        changed, 4 for an unexpected crash, 5 for a stalled host.

        `crashAfterBlocks` is a test hook: the host process exits after that
        many rendered blocks, so the same smoke proves crash isolation against
        a real plugin process, not only the fake host in the unit tests.
    */
    static int runRenderSmoke (const juce::String& bundle, int crashAfterBlocks = 0);

    /**
        Headless smoke for a track insert effect (ADR 0041): loads the first
        effect in `bundle` in its own host process, plays a one-bar bass
        pattern through the bridge input ring and SandboxEffectNode, and
        prints peak/RMS, latency, underruns and the state round-trip. Exit
        codes match runRenderSmoke (0 sound, 1 silent, 2 load failure, 3 state
        mismatch, 4 crash, 5 stall).
    */
    static int runRenderEffect (const juce::String& bundle);

    /// Standard location of the scanned plugin list, shared by the app and
    /// the matrix runner: `%APPDATA%\PhreeDaw\vst3-plugins.xml`.
    [[nodiscard]] static juce::File defaultListFile();


    /**
        Runs the render smoke for every instrument and effect in the scanned
        list, each in its own host process, and reports OK / SILENT / LOAD /
        CRASH / STALL / STATE per plugin plus a summary. Instruments get the
        arpeggio; effects get the bass pattern through the insert bridge
        (ADR 0041). An empty file means defaultListFile(). Returns 0 when
        nothing crashed or stalled, 1 for a crash/stall, 2 when the list is
        missing or has no plugin.
    */
    static int runPluginMatrix (const juce::File& listFile = {});

    /// Adds every plugin type in one .vst3 bundle (fast, no folder walk).
    int addVst3File (const juce::File& bundle, juce::String& report);

    bool loadList (const juce::File&);
    bool saveList (const juce::File&) const;

    /// Known instrument plugins, sorted by name.
    [[nodiscard]] std::vector<juce::PluginDescription> instruments() const;

    /// Known effect plugins (everything that is not an instrument), sorted.
    [[nodiscard]] std::vector<juce::PluginDescription> effects() const;

    /// Slot id of an insert effect's host (ADR 0041): hostFor, captureState,
    /// showEditor and restart take it in place of a track id. Track ids never
    /// reach the top bit.
    [[nodiscard]] static constexpr model::TrackId insertSlot (model::InsertId id) noexcept
    {
        return id | (model::TrackId { 1 } << 63);
    }

    [[nodiscard]] static std::string keyFor (const juce::PluginDescription&);
    [[nodiscard]] juce::String displayName (const std::string& key) const;

    /// The host process for a track playing `key`, created on first use (and
    /// restarted if the previous one died). Null with `error` set when the
    /// plugin is unknown or the host failed to load. Call only while no
    /// player references the track's previous host.
    sandbox::HostProcess* hostFor (model::TrackId, const std::string& key,
                                   const std::string& state, juce::String& error,
                                   int crashAfterBlocks = 0);

    /// The live host for a slot, or null. Never creates or restarts one, so
    /// menu/label code can ask without pulling a host from under the player.
    [[nodiscard]] sandbox::HostProcess* hostIfPresent (model::TrackId) const;

    /// Copies the live chunk out of a track's host. False when the track has
    /// no live host or it did not answer in time.
    bool captureState (model::TrackId, std::string& bytes);

    /// Shows/hides the plugin's editor (a window owned by the host process).
    bool showEditor (model::TrackId);

    /// Stops and drops a track's host; the next player build starts a new one.
    void restart (model::TrackId);

    /// Drops hosts whose track no longer plays that plugin, and insert hosts
    /// whose insert is gone or changed plugin. Call after the players have
    /// been rebuilt.
    void retain (const model::Project&);

    /// Returns a message the first time a host is found dead, then empty.
    [[nodiscard]] juce::String pollHealth();

private:
    struct Slot
    {
        std::string key;
        std::unique_ptr<sandbox::HostProcess> host;
        bool crashReported = false;
    };

    class ScanJob;

    juce::AudioPluginFormatManager formats_;
    juce::KnownPluginList list_;
    std::map<model::TrackId, Slot> slots_;
    std::unique_ptr<ScanJob> scan_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
};

/// `--plugin-host <mapping> [ownerWindow]` entry point: creates the host
/// engine for this process and keeps it alive on the message loop.
void startPluginHost (const juce::String& mappingName, std::uintptr_t ownerWindow = 0);
void stopPluginHost();

} // namespace phree::m3
