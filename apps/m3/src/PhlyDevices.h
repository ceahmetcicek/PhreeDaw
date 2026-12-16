#pragma once

#include "MidiFx.h"

#include <array>
#include <cstdint>
#include <phree/engine/AudioNode.h>
#include <phree/model/Project.h>

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace phly::core
{
class Module;
struct ModuleType;
}

namespace phree::m3
{

/**
    PhlyAudio's effect cores as PhreeDaw built-in devices (ADR 0043).

    An insert whose key is "phly:<typeId>" runs a phly::core::Module in
    process. Its model state is the parameter values as text ("id=value"
    lines), so a project stays readable and diffable. The module instances
    live here, not in the graph, so turning a knob reaches the running sound
    without rebuilding the engine (Module parameters are atomics).
*/
[[nodiscard]] bool isPhlyKey (const std::string& key) noexcept;
[[nodiscard]] std::string phlyKey (const juce::String& typeId);

/// Every device, in PhlyAudio's palette order (Nest and Synth are not here).
[[nodiscard]] const std::vector<phly::core::ModuleType>& phlyDeviceTypes();

/// A random patch for a stock effect, as state text: every knob anywhere in
/// its range, every switch and selector at any setting, from `current`
/// (plain values, one per parameter). Output, mix, makeup and bypass keep
/// their current values, so RANDOM never blasts the level or empties the
/// effect. Same seed, same patch.
[[nodiscard]] std::string phlyRandomState (const phly::core::ModuleType& type,
                                           const std::vector<float>& current, juce::int64 seed);

/// True if RANDOM has anything to change on the type (a meter has not).
[[nodiscard]] bool phlyCanRandomize (const phly::core::ModuleType& type);

/// Device type for a key, or null for an unknown / non-Phly key.
[[nodiscard]] const phly::core::ModuleType* phlyTypeFor (const std::string& key);

/// "FILTER" for "phly:filter"; the key itself when unknown.
[[nodiscard]] juce::String phlyDisplayName (const std::string& key);

/// The sampler device's parameters as a card description (ADR 0055); order
/// matches SamplerParam.
[[nodiscard]] const phly::core::ModuleType& samplerDeviceType();

[[nodiscard]] const phly::core::ModuleType& drumPadDeviceType();
[[nodiscard]] const phly::core::ModuleType& zoneDeviceType();
[[nodiscard]] const phly::core::ModuleType& arpDeviceType();

/// One live MIDI effect's card description; knob order matches its parameter
/// indices in MidiFx.h.
[[nodiscard]] const phly::core::ModuleType& midiFxDeviceType (MidiFxKind);

/// The sidechain compressor's card description (ADR 0058); order matches
/// SidechainParam. Source = track position (0 = none).
[[nodiscard]] const phly::core::ModuleType& sidechainDeviceType();

/// Plain parameter values a state stands for (defaults where it is silent).
[[nodiscard]] std::vector<float> phlyValues (const phly::core::ModuleType&, const std::string& state);

/// Parameter values as "id=value" lines (base values, not modulation).
[[nodiscard]] std::string encodePhlyState (const phly::core::Module&);

/// Applies "id=value" lines; unknown ids are ignored and missing ones go back
/// to their defaults, so an empty state is the default patch. A relative
/// `ir=` path is resolved against `baseDirectory` (the project's folder), so
/// projects can store media paths that travel with them (ADR 0103).
void applyPhlyState (phly::core::Module&, const std::string& state,
                     const juce::File& baseDirectory = {});

/**
    Graph node over a module owned by PhlyRack. process() wraps the graph's
    channel pointers in a non-owning AudioBuffer (no allocation) and flushes
    denormals for the block (AGENTS.md rule 7).
*/
/**
    When a device's module was last prepared and in which engine build. The rack's
    modules outlive the player, so a device still in the next graph, at the same
    rate and block size, has nothing to prepare: its reverb or delay tail simply
    keeps ringing through an edit somewhere else in the project.
*/
struct PhlyLiveMark
{
    double sampleRate = 0.0;
    int maxBlockSize = 0;
    std::uint64_t build = 0;
};

class PhlyModuleNode final : public engine::AudioNode
{
public:
    /// Without a mark the node always prepares and resets: an offline render must
    /// start from silence. With one, see PhlyLiveMark.
    explicit PhlyModuleNode (phly::core::Module& module, PhlyLiveMark* mark = nullptr,
                             std::uint64_t build = 0) noexcept
        : module_ (module), mark_ (mark), build_ (build) {}

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "PhlyModuleNode"; }

    /// The module is resting on silence (ADR 0119): process() leaves the
    /// silent block as it is and only advances the module's clocks.
    [[nodiscard]] bool isResting() const noexcept { return resting_; }

private:
    phly::core::Module& module_;
    PhlyLiveMark* mark_;
    std::uint64_t build_;
    bool keepState_ = false;

    // Rest on silence (ADR 0119). Audio thread only.
    std::uint32_t restVersion_ = 0;   // the module's parameter version at rest
    int restCountdown_ = 1;           // silent blocks until the next atRest() question
    int restBackoff_ = 1;
    bool resting_ = false;
};

/// The module instance of every Phly insert, by insert id. Message thread.
class PhlyRack
{
public:
    PhlyRack();
    ~PhlyRack();

    /// Where relative media paths in insert state resolve (the project's
    /// folder). Changing it re-applies every live module's state on the next
    /// sync, so a Save As into another folder does not keep stale paths.
    void setMediaDirectory (const juce::File&);

    /// The module for `insert`, created on first use; re-created when the
    /// insert changed device type, and re-synced when the model state differs
    /// from what was last applied (undo, load). Null for an unknown key.
    phly::core::Module* moduleFor (const model::Insert& insert);

    /// The live module of an insert, if it exists (for the device UI).
    [[nodiscard]] phly::core::Module* find (model::InsertId) const;

    /// The module for one fixed channel-strip slot (ADR 0082), keyed by
    /// (track, slot). Created on first use and re-synced when the model state
    /// differs from what was last applied (undo, load).
    phly::core::Module* moduleFor (model::TrackId, model::StripSlot,
                                   const model::StripDevice&);

    /// The live module of a strip slot, if it exists (for the device UI).
    [[nodiscard]] phly::core::Module* find (model::TrackId, model::StripSlot) const;

    /// Pushes model state into every live module whose state changed (after
    /// undo/redo of a knob edit, which does not rebuild the engine).
    void syncStates (const model::Project&);

    /// Records `state` as applied (the UI already set the module live).
    void markApplied (model::InsertId, const std::string& state);

    /// The same for one strip slot.
    void markApplied (model::TrackId, model::StripSlot, const std::string& state);

    /// A new engine is about to be built. Marks from the one before it count;
    /// a device that sat out a build (bypassed) starts clean.
    void beginBuild() noexcept { ++build_; }

    /// No device carries its state into the next engine: another project, or an
    /// offline render has been through the modules.
    void forgetLive() noexcept { build_ += 2; }

    [[nodiscard]] std::uint64_t build() const noexcept { return build_; }

    /// The mark of a live slot, null when the slot does not exist.
    [[nodiscard]] PhlyLiveMark* liveMark (model::InsertId);
    [[nodiscard]] PhlyLiveMark* liveMark (model::TrackId, model::StripSlot);

    /// Drops modules whose insert is gone. Call after players were rebuilt.
    void retain (const model::Project&);

private:
    struct Slot
    {
        std::string key;
        std::string appliedState;
        std::unique_ptr<phly::core::Module> module;
        PhlyLiveMark live;
    };

    using StripKey = std::pair<model::TrackId, model::StripSlot>;

    std::map<model::InsertId, Slot> slots_;
    std::map<StripKey, Slot> stripSlots_;
    juce::File mediaDirectory_;
    std::uint64_t build_ = 0;
};

} // namespace phree::m3
