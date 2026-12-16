// A rebuild while playing hands the running instruments to the new player. What
// they are sounding must carry on as if nothing happened: the measure is the
// audio itself, compared sample by sample with a pass that had no rebuild.

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "MidiArp.h"
#include "MidiFx.h"
#include "SampleInstrument.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kSampleRate = 48000.0;
    constexpr int kBlock = 480;
    constexpr double kSamplesPerBeat = 24000.0;
    constexpr int kBlocksPerBeat = 50;
    constexpr model::ClipId kClip = 50;

    using Notes = decltype (model::Pattern::notes);

    const Notes ringing {
        { 0.0, 3.5, 60, 0.9f },   // on before the rebuild, off after it
        { 0.5, 12.0, 67, 0.7f },  // still on at the end
        { 3.0, 1.0, 72, 0.8f },   // begins after the rebuild
    };

    const Notes oneNote { { 0.0, 2.0, 60, 0.9f } };   // on for two beats

    struct Scene
    {
        model::Project project;
        model::UndoStack undo;
        ContentBank bank;

        explicit Scene (const Notes& notes)
        {
            undo.execute (std::make_unique<model::SetTempo> (120.0), project);
            undo.execute (std::make_unique<model::SetSampleRate> (kSampleRate), project);

            model::Track track;
            track.id = 1;
            track.name = "Notes";
            undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);

            model::Pattern pattern;
            pattern.id = 500;
            pattern.lengthBeats = 16.0;
            pattern.notes = notes;
            undo.execute (std::make_unique<model::AddPattern> (pattern), project);

            ClipContent content;
            content.lengthBeats = 16.0;
            content.sample = std::make_shared<dsp::SampleBuffer>();

            for (const auto& note : pattern.notes)
                content.notes.push_back ({ note.beat, note.velocity, note.pitch });

            bank.set (500, std::move (content));

            model::Clip clip;
            clip.id = kClip;
            clip.content = { model::ContentKind::Pattern, 500 };
            clip.placement = { 0, (std::int64_t) (16.0 * kSamplesPerBeat), 0 };
            undo.execute (std::make_unique<model::AddClip> (1, clip), project);
        }
    };

    using Maker = std::function<std::unique_ptr<NoteInstrument>()>;

    void render (ArrangementPlayer& player, int blocks, std::vector<float>* out = nullptr)
    {
        std::vector<float> left ((std::size_t) kBlock), right ((std::size_t) kBlock);

        for (int block = 0; block < blocks; ++block)
        {
            player.process (left.data(), right.data(), kBlock);

            if (out != nullptr)
            {
                out->insert (out->end(), left.begin(), left.end());
                out->insert (out->end(), right.begin(), right.end());
            }
        }
    }

    [[nodiscard]] std::unique_ptr<ArrangementPlayer> startPlayer (Scene& scene, const Maker& make)
    {
        auto player = std::make_unique<ArrangementPlayer>();
        player->prepare (kSampleRate, kBlock);
        REQUIRE (player->build (scene.project, scene.bank,
                                [&] (const model::Track&) { return make(); }));
        player->setStopAtEnd (false);
        player->setPlaying (true);
        return player;
    }

    /// What the window does on a structural edit, from the release to the new player.
    [[nodiscard]] std::unique_ptr<ArrangementPlayer> handOver (std::unique_ptr<ArrangementPlayer> player,
                                                               Scene& scene, const Maker& make, bool carry)
    {
        const auto position = player->positionSamples();
        auto handover = carry ? player->releaseInstruments ({ 1 }) : ArrangementPlayer::Handover {};
        player.reset();

        player = std::make_unique<ArrangementPlayer>();
        player->prepare (kSampleRate, kBlock);

        REQUIRE (player->build (scene.project, scene.bank,
                                [&] (const model::Track& track) -> std::unique_ptr<NoteInstrument>
                                {
                                    if (const auto it = handover.instruments.find (track.id);
                                        it != handover.instruments.end())
                                        return std::move (it->second);

                                    return make();
                                }));

        player->setStopAtEnd (false);
        player->resumePlaying (position, handover);
        player->setPlaying (true);   // the window asks again, whatever it did before
        return player;
    }

    /// Five beats with `rebuilds` handovers evenly through them.
    std::vector<float> pass (const Maker& make, int rebuilds, bool carry)
    {
        constexpr int blocks = 5 * kBlocksPerBeat;

        Scene scene (ringing);
        std::vector<float> out;
        auto player = startPlayer (scene, make);

        const int stretch = blocks / (rebuilds + 1);

        for (int r = 0; r < rebuilds; ++r)
        {
            render (*player, stretch, &out);
            player = handOver (std::move (player), scene, make, carry);
        }

        render (*player, blocks - stretch * rebuilds, &out);
        return out;
    }

    int differingSamples (const std::vector<float>& a, const std::vector<float>& b)
    {
        int count = 0;

        for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
            if (a[i] != b[i])
                ++count;

        return count;
    }

    float peakOf (const std::vector<float>& samples)
    {
        float peak = 0.0f;

        for (const float sample : samples)
            peak = std::max (peak, std::abs (sample));

        return peak;
    }

    /// A decaying tone long enough to ring past every note-off in the scene.
    std::shared_ptr<const dsp::SampleBuffer> ringingTone()
    {
        static const auto buffer = []
        {
            auto tone = std::make_shared<dsp::SampleBuffer>();
            const auto length = (std::size_t) (kSampleRate * 3.0);
            tone->left.resize (length);

            for (std::size_t i = 0; i < length; ++i)
                tone->left[i] = 0.5f * (float) (std::sin (2.0 * 3.14159265358979 * 220.0 * (double) i / kSampleRate)
                                                * std::exp (-(double) i / kSampleRate));

            tone->right = tone->left;
            tone->sampleRate = kSampleRate;
            return tone;
        }();

        return buffer;
    }

    /// Controls outlive their nodes, exactly like the app's per-track blocks.
    /// Gate with a long release: every note keeps sounding after it ends.
    SamplerControls& samplerControls()
    {
        static SamplerControls controls;
        static const bool stored = []
        {
            SamplerSettings settings;
            settings.gate = true;
            settings.releaseMs = 400.0f;
            controls.store (settings);
            return true;
        }();

        (void) stored;
        return controls;
    }

    Maker sampler()
    {
        return [] { return std::make_unique<SampleInstrumentNode> (ringingTone(), samplerControls()); };
    }

    /// Everything that keeps state of its own about held notes, around a real voice.
    Maker samplerBehindMidiEffects()
    {
        static ArpControls arp;
        static MidiFxControls chord, echo;

        ArpSettings settings;
        settings.enabled = true;
        arp.store (settings);
        chord.store (defaultMidiFxDevice (MidiFxKind::chord));
        echo.store (defaultMidiFxDevice (MidiFxKind::echo));

        return []
        {
            std::unique_ptr<NoteInstrument> node = std::make_unique<SampleInstrumentNode> (ringingTone(), samplerControls());
            node = makeMidiFx (MidiFxKind::chord, std::move (node), chord, 120.0);
            node = std::make_unique<ArpInstrument> (std::move (node), arp, 120.0);
            return makeMidiFx (MidiFxKind::echo, std::move (node), echo, 120.0);
        };
    }

    /// Plays nothing and says which pitches it has been left holding.
    class HeldNotes final : public NoteInstrument
    {
    public:
        explicit HeldNotes (std::set<int>& held) : held_ (held) {}

        void noteOn (std::int64_t, int pitch, float) noexcept override { held_.insert (pitch); }
        void noteOff (std::int64_t, int pitch) noexcept override { held_.erase (pitch); }
        void allNotesOff() noexcept override { held_.clear(); }
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const*, int, int) noexcept override {}

    private:
        std::set<int>& held_;
    };
}

PHREE_TEST (a_carried_instrument_sounds_as_if_nothing_was_rebuilt)
{
    const auto unbroken = pass (sampler(), 0, true);
    const auto carried = pass (sampler(), 1, true);

    REQUIRE (peakOf (unbroken) > 0.01f);
    REQUIRE_EQ (carried.size(), unbroken.size());
    REQUIRE_EQ (differingSamples (carried, unbroken), 0);
}

PHREE_TEST (many_rebuilds_in_a_row_carry_the_same_voices)
{
    const auto unbroken = pass (sampler(), 0, true);
    const auto carried = pass (sampler(), 5, true);

    REQUIRE_EQ (carried.size(), unbroken.size());
    REQUIRE_EQ (differingSamples (carried, unbroken), 0);
}

PHREE_TEST (midi_effects_and_the_arpeggiator_carry_as_well)
{
    const auto unbroken = pass (samplerBehindMidiEffects(), 0, true);
    const auto carried = pass (samplerBehindMidiEffects(), 3, true);

    REQUIRE (peakOf (unbroken) > 0.01f);
    REQUIRE_EQ (carried.size(), unbroken.size());
    REQUIRE_EQ (differingSamples (carried, unbroken), 0);
}

// The control: what the tests above would see if nothing were carried. It also
// proves the comparison can fail.
PHREE_TEST (without_carrying_the_ringing_notes_are_cut)
{
    const auto unbroken = pass (sampler(), 0, true);
    const auto cut = pass (sampler(), 1, false);

    REQUIRE (differingSamples (cut, unbroken) > 1000);
}

// A MIDI effect remembers what each input note played. A seek wipes that, and the
// note-off from the new player would then release nothing: a note stuck for good.
PHREE_TEST (a_note_held_through_midi_effects_still_ends)
{
    std::set<int> held;
    MidiFxControls controls;
    auto device = defaultMidiFxDevice (MidiFxKind::chord);
    device.values = { 7.0f, 0.0f, 0.0f, 0.0f };
    controls.store (device);

    const Maker make = [&]
    {
        return makeMidiFx (MidiFxKind::chord, std::make_unique<HeldNotes> (held), controls, 120.0);
    };

    Scene scene (oneNote);
    auto player = startPlayer (scene, make);

    render (*player, kBlocksPerBeat);
    REQUIRE (held == std::set<int> ({ 60, 67 }));

    player = handOver (std::move (player), scene, make, true);
    REQUIRE (held == std::set<int> ({ 60, 67 }));

    render (*player, 2 * kBlocksPerBeat);
    REQUIRE (held.empty());
}

// The edit that caused the rebuild can also take the clip with it: the note-off
// the instrument is waiting for is then gone.
PHREE_TEST (a_note_whose_clip_is_gone_does_not_hang)
{
    std::set<int> held;
    const Maker make = [&] { return std::make_unique<HeldNotes> (held); };

    Scene scene (oneNote);
    auto player = startPlayer (scene, make);

    render (*player, kBlocksPerBeat);
    REQUIRE (held == std::set<int> ({ 60 }));

    scene.undo.execute (std::make_unique<model::RemoveClip> (kClip), scene.project);
    player = handOver (std::move (player), scene, make, true);
    REQUIRE (held.empty());
}

PHREE_TEST (only_the_instruments_asked_for_are_released)
{
    Scene scene (oneNote);
    auto player = startPlayer (scene, sampler());
    render (*player, 2);

    REQUIRE (player->releaseInstruments ({ 99 }).instruments.empty());
}

// Keyboard monitoring moves the nodes while the transport stands still. They are
// not on the playhead then, and a stopped transport has no notes to keep anyway.
PHREE_TEST (a_stopped_player_releases_nothing)
{
    Scene scene (oneNote);
    auto player = startPlayer (scene, sampler());
    render (*player, 2);

    player->setPlaying (false);
    render (*player, 1);

    REQUIRE (player->releaseInstruments ({ 1 }).instruments.empty());
}

// A player that gave its instruments away is only good for being destroyed, but
// a stray callback must not reach them.
PHREE_TEST (a_player_without_its_instruments_stays_silent)
{
    Scene scene (ringing);
    auto player = startPlayer (scene, sampler());
    render (*player, 4);

    const auto handover = player->releaseInstruments ({ 1 });
    REQUIRE_EQ (handover.instruments.size(), (std::size_t) 1);

    std::vector<float> out;
    render (*player, 2, &out);
    REQUIRE (peakOf (out) == 0.0f);
}
