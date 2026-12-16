// The mixer and the piano roll must paint the same pixels before and after the
// paint caches: a stripe of pixel changes that no timing number would show.
//
// Each frame here is painted into a software juce::Image - whole paints and the
// damage-only repaints a window would do - and every byte of every pixel is
// hashed (FNV-1a, 64 bit). The pinned numbers come from the code before the
// optimisation, printed by the same test; two runs must repeat them, and the
// optimised code must reproduce them exactly. Do not edit a pinned hash to
// make a frame pass: the frame is the picture, and the picture is the contract.
//
// A cache is only safe if everything that changes the picture invalidates it,
// so after the first paint every frame below changes one of: size, theme,
// names, colours, fader, pan, mute, solo, sends, notes, zoom, selection,
// playhead.

#include "ArrangementScene.h"
#include "M3Theme.h"
#include "MixerPanel.h"
#include "PianoRoll.h"
#include "Test.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    constexpr int mixerWidth = 1500;
    constexpr int mixerHeight = 620;
    constexpr int rollWidth = 1200;
    constexpr int rollHeight = 360;

    constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
    constexpr std::uint64_t kFnvPrime = 1099511628211ull;

    /// FNV-1a over every byte of every pixel, alpha included: a one-level
    /// difference anywhere in the picture is a different hash.
    std::uint64_t hashPixels (const juce::Image& image)
    {
        const juce::Image::BitmapData data (image, juce::Image::BitmapData::readOnly);
        std::uint64_t hash = kFnvOffset;

        const auto mix = [&hash] (std::uint8_t byte)
        {
            hash ^= (std::uint64_t) byte;
            hash *= kFnvPrime;
        };

        for (int y = 0; y < data.height; ++y)
        {
            const auto* line = data.getLinePointer (y);

            for (int x = 0; x < data.width; ++x)
                for (int channel = 0; channel < 4; ++channel)
                    mix (line[x * data.pixelStride + channel]);
        }

        return hash;
    }

    juce::Image blankFrame (int width, int height)
    {
        return juce::Image (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    }

    void paintWhole (juce::Component& view, juce::Image& image)
    {
        juce::Graphics g (image);
        g.fillAll (theme::backgroundTop);
        view.paintEntireComponent (g, true);
    }

    /// What the window does with the damage a tick caused.
    void paintDamage (juce::Component& view, juce::Image& image,
                      const RepaintRecorder::Damage& damage)
    {
        juce::Graphics g (image);

        if (! damage.all && ! g.reduceClipRegion (damage.areas))
            return;

        g.fillAll (theme::backgroundTop);
        view.paintEntireComponent (g, true);
    }

    /// Prints what the frame hashed and collects the ones that moved.
    class PinBook
    {
    public:
        explicit PinBook (const char* name) : name_ (name) {}

        void pin (const char* frame, std::uint64_t pinned, const juce::Image& image)
        {
            const auto actual = hashPixels (image);
            const bool matched = actual == pinned;

            std::printf ("  %-62s 0x%016llX%s\n", frame, (unsigned long long) actual,
                         matched ? "" : "   <- not the pinned hash");

            if (matched)
                return;

            char padded[96] {};
            std::snprintf (padded, sizeof (padded), "               %-46s", frame);

            missed_ << padded << " painted 0x" << std::hex << std::uppercase << actual
                    << ", pinned 0x" << pinned << (pinned == 0 ? " (unpinned)" : "") << '\n';
            ++misses_;
        }

        void requireAllMatched() const
        {
            REQUIRE_MSG (missed_.str().empty(), name_ << ": " << misses_ << " frame(s) differ\n"
                                                      << missed_.str());
        }

    private:
        const char* name_;
        int misses_ = 0;
        std::ostringstream missed_;
    };

    /// Puts the palette back: the theme is one mutable global and every later
    /// test in this binary paints with it.
    struct ThemeGuard
    {
        juce::Colour backgroundTop = theme::backgroundTop;
        juce::Colour panel = theme::panel;
        juce::Colour panelBorder = theme::panelBorder;
        juce::Colour accent = theme::accent;
        juce::Colour accentBright = theme::accentBright;
        juce::Colour controlFill = theme::controlFill;
        juce::Colour playGreen = theme::playGreen;
        juce::Colour recRed = theme::recRed;
        juce::Colour text = theme::text;
        juce::Colour textMuted = theme::textMuted;

        void apply (const theme::Palette& palette)
        {
            theme::backgroundTop = palette.backgroundTop;
            theme::panel = palette.panel;
            theme::panelBorder = palette.panelBorder;
            theme::accent = palette.accent;
            theme::accentBright = palette.accentBright;
            theme::controlFill = palette.controlFill;
            theme::playGreen = palette.playGreen;
            theme::recRed = palette.recRed;
            theme::text = palette.text;
            theme::textMuted = palette.textMuted;
        }

        ~ThemeGuard()
        {
            theme::backgroundTop = backgroundTop;
            theme::panel = panel;
            theme::panelBorder = panelBorder;
            theme::accent = accent;
            theme::accentBright = accentBright;
            theme::controlFill = controlFill;
            theme::playGreen = playGreen;
            theme::recRed = recRed;
            theme::text = text;
            theme::textMuted = textMuted;
        }
    };

    // ------------------------------------------------------------------ mixer

    /// 16 strips: twelve tracks with sends, two groups and two returns, plus a
    /// master. `variant` 0 is the first paint; 1 renames and recolours
    /// everything and moves the faders, pans, mutes, solos and sends.
    MixerPanel::State mixerState (int variant)
    {
        MixerPanel::State state;
        const bool changed = variant != 0;

        for (int i = 0; i < 16; ++i)
        {
            MixerPanel::Strip strip;
            strip.id = (model::TrackId) (i + 1);
            strip.colour = theme::trackColours[(std::size_t) i % 8];
            strip.outputName = "Master";

            if (i >= 12 && i < 14)
            {
                strip.group = true;
                strip.name = i == 12 ? "Drums" : "Group 2";
                strip.gainDb = i == 12 ? -6.0 : -3.0;
                strip.outputName = "Master";
            }
            else if (i >= 14)
            {
                strip.returnTrack = true;
                strip.name = i == 14 ? "Reverb" : "Delay";
                strip.gainDb = -9.0;
            }
            else
            {
                strip.name = "Track " + juce::String (i + 1);
                strip.gainDb = -24.0 + 2.5 * (double) i;
                strip.pan = (double) (i % 5 - 2) * 0.5;
                strip.mute = i == 3;
                strip.solo = i == 7;
                strip.eqOn = i % 2 == 0;
                strip.compOn = i % 3 == 0;
                strip.volumeAutomated = i == 5;
                strip.panAutomated = i == 9;
                strip.outputName = i < 6 ? "Master" : "Drums";

                strip.sends.push_back ({ 13, "Reverb", i % 4 == 0 ? 0.0 : 0.25 });
                strip.sends.push_back ({ 15, "Delay", 0.1 + 0.03 * (double) i });

                if (i == 2)
                    strip.sends.push_back ({ 16, "Room", 0.4 });
            }

            if (changed)
            {
                strip.name = strip.name + " !";
                strip.colour = theme::trackColours[(std::size_t) (i + 3) % 8];
                strip.audible = i != 8;
                strip.mute = i == 5;
                strip.solo = i == 1;
                strip.gainDb = std::min (6.0, strip.gainDb + 4.0);
                strip.pan = -strip.pan;
                strip.eqOn = ! strip.eqOn;
                strip.compOn = ! strip.compOn;
                strip.volumeAutomated = i == 11;
                strip.panAutomated = i == 4;

                for (auto& send : strip.sends)
                    send.gain = send.gain > 0.0 ? send.gain * 0.5 : 0.7;
            }

            state.strips.push_back (std::move (strip));
        }

        state.masterName = changed ? "Master !" : "Master";
        state.masterGainDb = changed ? -1.5 : -3.5;
        state.masterLevel = 0.62f;
        return state;
    }

    /// One window tick while the transport plays: the meters move, and a strip
    /// resting, over full scale and with a hold line is in there too.
    void tickMixer (MixerPanel& mixer, int tick)
    {
        mixer.setMasterLevel (0.5f + 0.4f * std::sin ((float) tick * 0.3f));

        for (int strip = 0; strip < 16; ++strip)
        {
            const model::TrackId id = (model::TrackId) (strip + 1);

            if (strip % 7 == 3)
                continue;   // resting at silence

            const auto level = strip == 5 ? 1.2f
                                          : 0.45f + 0.45f * std::sin ((float) (tick + strip) * 0.3f);

            mixer.setStripMeter (id, level, level * 0.8f, level + 0.05f, level);
        }
    }

    juce::KeyPress ctrlKey (juce::juce_wchar character)
    {
        return juce::KeyPress ((int) character, juce::ModifierKeys::ctrlModifier, 0);
    }

    model::Pattern rollPattern (bool edited)
    {
        model::Pattern pattern;
        pattern.id = 1;
        pattern.lengthBeats = 32.0;

        for (int note = 0; note < 256; ++note)
            pattern.notes.push_back ({ (double) note * 0.125, 0.1,
                                       48 + (note * 5) % 36,
                                       edited ? 0.35f + 0.002f * (float) note
                                              : 0.8f });

        if (edited)
            for (auto& note : pattern.notes)
                note.pitch = std::min (127, note.pitch + 3);

        return pattern;
    }
}

PHREE_TEST (mixer_paint_identity)
{
    PinBook book ("mixer_paint_identity");
    MixerPanel mixer;
    RepaintRecorder::Damage damage;

    mixer.setBounds (0, 0, mixerWidth, mixerHeight);
    mixer.setVisible (true);
    mixer.setState (mixerState (0));
    mixer.setCachedComponentImage (new RepaintRecorder (damage));

    auto frame = blankFrame (mixerWidth, mixerHeight);

    // One whole paint first: the fonts and glyph caches are warm in a running
    // app, so they should not count against the frames below.
    paintWhole (mixer, frame);

    for (int tick = 1; tick <= 12; ++tick)
    {
        damage = {};
        tickMixer (mixer, tick);
        REQUIRE (! damage.all);
        paintDamage (mixer, frame, damage);
    }

    book.pin ("16 strips after 12 meter ticks", 0x25C41105B6C8A7EEull, frame);

    paintWhole (mixer, frame);
    book.pin ("the same state, one whole paint", 0x25C41105B6C8A7EEull, frame);

    // Size: geometry, strip width that fits and the master's place.
    mixer.setBounds (0, 0, 1180, 560);
    frame = blankFrame (1180, 560);
    paintWhole (mixer, frame);
    book.pin ("resized to 1180 x 560", 0xE3E2A765F931BD6Eull, frame);

    // Strip width dragged by the user.
    mixer.setStripWidth (72);
    paintWhole (mixer, frame);
    book.pin ("strip width 72", 0x21BF06D93D2FB819ull, frame);

    // Names, colours, fader, pan, mute, solo, sends, audibility, master.
    mixer.setState (mixerState (1));
    paintWhole (mixer, frame);
    book.pin ("renamed, recoloured, faders/pans/mutes/solos/sends moved", 0xD6026C23BE294E91ull, frame);

    // Selection ring.
    mixer.setSelectedTrack (5);
    paintWhole (mixer, frame);
    book.pin ("track 5 selected", 0xAED9939CC1D7D097ull, frame);

    // Theme: the palette is swapped at runtime and every paint reads it.
    {
        ThemeGuard guard;
        guard.apply (theme::slatePalette());
        paintWhole (mixer, frame);
        book.pin ("another theme", 0x317B8B07D186F1D2ull, frame);
    }

    paintWhole (mixer, frame);
    book.pin ("the theme put back", 0xAED9939CC1D7D097ull, frame);

    // ------------------------------------------------------------ paint cache
    // Every frame here changes one thing the strip art depends on, paints the
    // whole panel once and then lets one meter tick repaint only the damage it
    // caused: a cache that is not invalidated shows the old picture in both.
    {
        const auto mouseAt = [&mixer] (juce::Point<int> at)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                                     at.toFloat(), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     &mixer, &mixer, now, at.toFloat(), now, 1, false);
        };

        auto current = mixerState (1);

        const auto change = [&] (const char* whole, const char* tick, int tickIndex,
                                 MixerPanel::State next, std::uint64_t pinWhole,
                                 std::uint64_t pinTick)
        {
            current = std::move (next);
            damage = {};
            mixer.setState (current);
            paintDamage (mixer, frame, damage);
            book.pin (whole, pinWhole, frame);

            damage = {};
            tickMixer (mixer, tickIndex);
            REQUIRE (! damage.all);
            paintDamage (mixer, frame, damage);
            book.pin (tick, pinTick, frame);
        };

        { auto next = current; next.strips[4].name = "Renamed";
          change ("a strip renamed", "a tick after the rename", 20, next,
                  0xF0C4EDAE0F9CE6BFull, 0x81D62149538B9F07ull); }

        { auto next = current; next.strips[4].colour = juce::Colour (0xff2244aa);
          change ("a strip recoloured", "a tick after the recolour", 21, next,
                  0xBE8839F872104B2Eull, 0x1E1F06607293934Eull); }

        { auto next = current; next.strips[6].gainDb = 4.5;
          change ("a fader moved", "a tick after the fader", 22, next,
                  0xB7C25289E9725F29ull, 0x278C11A71B4F933Dull); }

        { auto next = current; next.strips[6].pan = 0.75;
          change ("a pan moved", "a tick after the pan", 23, next,
                  0xF17BFE2B7AFE116Dull, 0x780ED72B1D618CA1ull); }

        { auto next = current; next.strips[7].mute = ! next.strips[7].mute;
          change ("a strip muted", "a tick after the mute", 24, next,
                  0xC6924D7D87111B81ull, 0x7E5853A1090A5D19ull); }

        { auto next = current; next.strips[8].solo = ! next.strips[8].solo;
          change ("a strip soloed", "a tick after the solo", 25, next,
                  0xFED2A0ABC55AFF83ull, 0x850A219201405703ull); }

        { auto next = current; next.strips[2].sends[0].gain = 0.85;
          next.strips[2].sends.push_back ({ 15, "Room 2", 0.3 });
          change ("a send moved and another added", "a tick after the sends", 26, next,
                  0x3E946FC354E6EA3Dull, 0x741B153E0BFF37DCull); }

        { auto next = current; next.strips[2].sends.pop_back();
          change ("a send removed", "a tick after the send went", 27, next,
                  0x7B440AFAF1687B28ull, 0x61D94BF357CE463Dull); }

        damage = {};
        mixer.setSelectedTrack (9);
        paintDamage (mixer, frame, damage);
        book.pin ("another track selected", 0x7DE5713A424C1D42ull, frame);
        damage = {};
        tickMixer (mixer, 28);
        paintDamage (mixer, frame, damage);
        book.pin ("a tick after the selection", 0xEEFD91B0D96244FBull, frame);

        { auto next = current;
          MixerPanel::Strip extra;
          extra.id = 99;
          extra.name = "Added";
          extra.colour = theme::trackColours[3];
          extra.gainDb = -12.0;
          extra.outputName = "Master";
          next.strips.push_back (extra);
          change ("a strip added", "a tick after the add", 29, next,
                  0x2EBF1AD4BD7A225Full, 0xC74223FD1196DDFBull); }

        { auto next = current; next.strips.pop_back();
          change ("a strip removed", "a tick after the remove", 30, next,
                  0xC094D58E03217523ull, 0xE3A654FAB700CBDFull); }

        damage = {};
        mixer.setStripWidth (96);
        paintDamage (mixer, frame, damage);
        book.pin ("strip width 96", 0x348D90DA3D500724ull, frame);
        damage = {};
        tickMixer (mixer, 31);
        paintDamage (mixer, frame, damage);
        book.pin ("a tick at the new strip width", 0xE798ECCE3DDDE9E0ull, frame);

        mixer.setBounds (0, 0, 1300, 600);
        frame = blankFrame (1300, 600);
        paintWhole (mixer, frame);
        book.pin ("resized to 1300 x 600", 0xE2D56E82E1E4EDE8ull, frame);
        damage = {};
        tickMixer (mixer, 32);
        paintDamage (mixer, frame, damage);
        book.pin ("a tick after the resize", 0x900680E39EBBEFDCull, frame);

        {
            juce::MouseWheelDetails wheel;
            wheel.deltaX = -0.3f;
            wheel.deltaY = 0.0f;
            damage = {};
            mixer.mouseWheelMove (mouseAt ({ 400, 300 }), wheel);
            paintDamage (mixer, frame, damage);
            book.pin ("scrolled sideways", 0x16C5C792F9B2F539ull, frame);
        }

        damage = {};
        tickMixer (mixer, 33);
        paintDamage (mixer, frame, damage);
        book.pin ("a tick after the scroll", 0x6E2B9558D6C959D5ull, frame);

        {
            ThemeGuard guard;
            guard.apply (theme::slatePalette());
            paintWhole (mixer, frame);
            book.pin ("another theme again", 0xA1D95ACBDE195676ull, frame);
            damage = {};
            tickMixer (mixer, 34);
            paintDamage (mixer, frame, damage);
            book.pin ("a tick in the other theme", 0xF8954D34936468A2ull, frame);
        }

        paintWhole (mixer, frame);
        book.pin ("the theme back at the end", 0xC52D48235C0A16ADull, frame);
        damage = {};
        tickMixer (mixer, 35);
        paintDamage (mixer, frame, damage);
        book.pin ("a tick at the end", 0x0123CDCB0DF34005ull, frame);
    }

    book.requireAllMatched();
}

PHREE_TEST (piano_roll_paint_identity)
{
    PinBook book ("piano_roll_paint_identity");
    PianoRoll roll;
    RepaintRecorder::Damage damage;

    roll.setBounds (0, 0, rollWidth, rollHeight);
    roll.setVisible (true);
    roll.setPattern (rollPattern (false), "Pattern", juce::Colours::orange, 1, 4.0);
    roll.setPlayheadBeat (0.0);
    roll.setCachedComponentImage (new RepaintRecorder (damage));

    auto frame = blankFrame (rollWidth, rollHeight);
    paintWhole (roll, frame);

    for (int tick = 1; tick <= 40; ++tick)
    {
        damage = {};
        roll.setPlayheadBeat ((double) tick * 0.31);
        REQUIRE (! damage.all);
        paintDamage (roll, frame, damage);
    }

    paintWhole (roll, frame);
    book.pin ("256 notes after 40 playhead ticks", 0xC2EA490E657462E4ull, frame);

    // Selection: every note gets its outline.
    REQUIRE (roll.keyPressed (ctrlKey ('a')));
    paintWhole (roll, frame);
    book.pin ("all notes selected", 0xEFBCEE3EF36DB76Aull, frame);

    // Zoom in (grid 1/32) and back out (1/16): the vertical lines and the
    // note snap change with it.
    REQUIRE (roll.keyPressed (ctrlKey ('1')));
    paintWhole (roll, frame);
    book.pin ("grid 1/32", 0x83D30879F4B8F3DBull, frame);

    REQUIRE (roll.keyPressed (ctrlKey ('2')));
    paintWhole (roll, frame);
    book.pin ("grid 1/16", 0xEFBCEE3EF36DB76Aull, frame);

    // Notes and velocities replaced.
    roll.setPattern (rollPattern (true), "Pattern", juce::Colours::orange, 1, 4.0);
    paintWhole (roll, frame);
    book.pin ("notes transposed, velocities reshaped", 0x718398CF223C6B26ull, frame);

    // Size: rows, grid and the velocity lane all move.
    roll.setBounds (0, 0, 900, 300);
    frame = blankFrame (900, 300);
    paintWhole (roll, frame);
    book.pin ("resized to 900 x 300", 0x1556F4DA58FF7A08ull, frame);

    // Theme.
    {
        ThemeGuard guard;
        guard.apply (theme::emberPalette());
        paintWhole (roll, frame);
        book.pin ("another theme", 0x937A1C13623AA75Dull, frame);
    }

    paintWhole (roll, frame);
    book.pin ("the theme put back", 0x1556F4DA58FF7A08ull, frame);

    // Playhead hidden: the line leaves the picture.
    roll.setPlayheadBeat (std::nullopt);
    paintWhole (roll, frame);
    book.pin ("playhead hidden", 0xD23A6A68EF760905ull, frame);

    book.requireAllMatched();
}
