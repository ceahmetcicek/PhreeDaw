// What it costs to keep the arrangement moving while the transport runs: a 30 Hz
// window tick moves the playhead and the meters, then the damaged area paints.
//
// NOT registered with ctest: timings depend on the machine. Run by hand in a
// Release build:
//   build\apps\m3\Release\phree_bench_ui.exe
//
// A frame paints into an image, so this measures the paint calls on the message
// thread. `software` is JUCE's CPU renderer; `direct2d` records into a GPU image
// and does not wait for the GPU, which is the same work the window hands over.

#include "ArrangementScene.h"
#include "ArrangementView.h"
#include "M3Theme.h"
#include "MixerPanel.h"
#include "PianoRoll.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    using Clock = std::chrono::steady_clock;

    constexpr int width = 1400;
    constexpr int height = 620;
    constexpr int frames = 240;
    constexpr int runs = 3;
    constexpr std::int64_t samplesPerTick = 1600;   // 48 kHz at 30 Hz

    void tick (ArrangementView& view, ArrangementScene& scene, std::int64_t position)
    {
        view.setPlayhead (position);

        std::vector<int> meters;

        for (int track = 0; track < (int) scene.levels.size(); ++track)
            meters.push_back (track);

        view.repaintTrackMeters (meters);
        view.repaintMasterMeter();
    }

    struct Result
    {
        double medianUs = 0.0;
        double meanUs = 0.0;
        double worstUs = 0.0;
        double dirtyFraction = 0.0;
    };

    Result measure (int tracks, const juce::ImageType& type, std::int64_t startSample)
    {
        std::vector<double> frameTimes;
        double dirtyFraction = 0.0;

        for (int run = 0; run < runs; ++run)
        {
            ArrangementScene scene (tracks);
            ArrangementView view;
            RepaintRecorder::Damage damage;

            view.setBounds (0, 0, width, height);
            view.setVisible (true);
            view.setCachedComponentImage (new RepaintRecorder (damage));
            scene.attach (view);
            view.setFollowPlayback (true);

            juce::Image image (juce::Image::ARGB, width, height, true, type);
            std::int64_t position = startSample;

            // One whole paint first: the fonts and glyph caches are warm in a
            // running app, so they should not count against the first frame.
            {
                juce::Graphics g (image);
                g.fillAll (theme::backgroundTop);
                view.paintEntireComponent (g, true);
            }

            for (int frame = 0; frame < frames; ++frame)
            {
                damage = {};
                scene.moveMeters (frame);
                position += samplesPerTick;

                const auto start = Clock::now();

                tick (view, scene, position);

                {
                    juce::Graphics g (image);

                    if (! damage.all)
                        g.reduceClipRegion (damage.areas);

                    g.fillAll (theme::backgroundTop);
                    view.paintEntireComponent (g, true);
                }

                const auto elapsed = std::chrono::duration<double, std::micro> (Clock::now() - start).count();

                if (run > 0 || frame >= 8)
                    frameTimes.push_back (elapsed);

                double area = (double) width * (double) height;

                if (! damage.all)
                {
                    area = 0.0;

                    for (const auto& r : damage.areas)
                        area += (double) r.getWidth() * (double) r.getHeight();
                }

                dirtyFraction += area / ((double) width * (double) height);
            }
        }

        Result result;
        std::sort (frameTimes.begin(), frameTimes.end());
        result.medianUs = frameTimes[frameTimes.size() / 2];
        result.worstUs = frameTimes.back();

        double sum = 0.0;

        for (const auto t : frameTimes)
            sum += t;

        result.meanUs = sum / (double) frameTimes.size();
        result.dirtyFraction = dirtyFraction / (double) (frames * runs);
        return result;
    }

    void report (const char* name, const Result& r)
    {
        // A 30 Hz tick has 33.3 ms; the share is what one tick costs of that.
        std::printf ("%-34s %9.0f us median  %9.0f us mean  %9.0f us worst  %6.1f %% of a tick  %6.1f %% dirty\n",
                     name, r.medianUs, r.meanUs, r.worstUs, r.meanUs / 33333.0 * 100.0, r.dirtyFraction * 100.0);
    }

    /// One whole paint, what a clip drag or a page costs; and the same frame
    /// with next to nothing to draw, which is the renderer's own overhead.
    void measureFixed (const char* name, int tracks, const juce::ImageType& type, bool whole)
    {
        ArrangementScene scene (tracks);
        ArrangementView view;

        view.setBounds (0, 0, width, height);
        view.setVisible (true);
        scene.attach (view);
        scene.moveMeters (3);

        juce::Image image (juce::Image::ARGB, width, height, true, type);
        std::vector<double> frameTimes;

        for (int frame = 0; frame < 60; ++frame)
        {
            const auto start = Clock::now();

            {
                juce::Graphics g (image);

                if (! whole)
                    g.reduceClipRegion (0, 0, 1, 1);

                g.fillAll (theme::backgroundTop);
                view.paintEntireComponent (g, true);
            }

            if (frame >= 4)
                frameTimes.push_back (std::chrono::duration<double, std::micro> (Clock::now() - start).count());
        }

        std::sort (frameTimes.begin(), frameTimes.end());
        std::printf ("%-34s %9.0f us median\n", name, frameTimes[frameTimes.size() / 2]);
    }

    /// One tick of a panel that only shows a moving playhead or master meter.
    template <typename Update>
    void measurePanel (const char* name, juce::Component& panel, RepaintRecorder::Damage& damage, Update update)
    {
        panel.setVisible (true);

        juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true,
                           juce::SoftwareImageType());
        std::vector<double> frameTimes;

        for (int frame = 0; frame < 240; ++frame)
        {
            damage = {};
            const auto start = Clock::now();

            update (frame);

            if (damage.all || ! damage.areas.isEmpty())
            {
                juce::Graphics g (image);

                if (! damage.all)
                    g.reduceClipRegion (damage.areas);

                g.fillAll (theme::backgroundTop);
                panel.paintEntireComponent (g, true);
            }

            if (frame >= 8)
                frameTimes.push_back (std::chrono::duration<double, std::micro> (Clock::now() - start).count());
        }

        std::sort (frameTimes.begin(), frameTimes.end());
        std::printf ("%-34s %9.0f us median\n", name, frameTimes[frameTimes.size() / 2]);
    }

    /// A clip dragged along its lane, one snapped step per mouse move.
    void measureDrag (const juce::ImageType& type, const char* name)
    {
        ArrangementScene scene (16);
        ArrangementView view;
        RepaintRecorder::Damage damage;
        view.setBounds (0, 0, width, height);
        view.setVisible (true);
        view.setCachedComponentImage (new RepaintRecorder (damage));
        scene.attach (view);

        const auto event = [&view] (juce::Point<int> at, juce::Point<int> down, bool dragged)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys(),
                                     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, down.toFloat(), now, 1, dragged);
        };

        const juce::Point<int> press (420, 142);
        view.mouseDown (event (press, press, false));

        juce::Image image (juce::Image::ARGB, width, height, true, type);
        std::vector<double> frameTimes;

        for (int frame = 0; frame < 60; ++frame)
        {
            damage = {};
            const auto start = Clock::now();
            view.mouseDrag (event (press.translated ((frame + 1) * 37, 0), press, true));

            {
                juce::Graphics g (image);

                if (! damage.all)
                    g.reduceClipRegion (damage.areas);

                g.fillAll (theme::backgroundTop);
                view.paintEntireComponent (g, true);
            }

            frameTimes.push_back (std::chrono::duration<double, std::micro> (Clock::now() - start).count());
        }

        std::sort (frameTimes.begin(), frameTimes.end());
        std::printf ("%-34s %9.0f us median\n", name, frameTimes[frameTimes.size() / 2]);
    }

    void measurePianoRoll()
    {
        model::Pattern pattern;
        pattern.id = 1;
        pattern.lengthBeats = 32.0;

        for (int note = 0; note < 256; ++note)
            pattern.notes.push_back ({ (double) note * 0.125, 0.1, 48 + (note * 5) % 36, 0.8f });

        PianoRoll roll;
        RepaintRecorder::Damage damage;
        roll.setBounds (0, 0, 1200, 360);
        roll.setPattern (pattern, "Pattern", juce::Colours::orange, 1, 4.0);
        roll.setCachedComponentImage (new RepaintRecorder (damage));

        measurePanel ("piano roll tick, 256 notes", roll, damage, [&roll] (int frame)
        {
            roll.setPlayheadBeat ((double) frame * 0.0667);
        });
    }

    void measureMixer()
    {
        MixerPanel::State state;

        for (int strip = 0; strip < 16; ++strip)
        {
            MixerPanel::Strip s;
            s.id = (model::TrackId) (strip + 1);
            s.name = "Track " + juce::String (strip + 1);
            s.outputName = "Master";
            s.colour = juce::Colours::steelblue;
            s.sends.push_back ({ 100, "Reverb", 0.25 });
            s.sends.push_back ({ 101, "Delay", 0.1 });
            state.strips.push_back (std::move (s));
        }

        MixerPanel mixer;
        RepaintRecorder::Damage damage;
        mixer.setBounds (0, 0, 1500, 620);
        mixer.setState (state);
        mixer.setCachedComponentImage (new RepaintRecorder (damage));

        measurePanel ("mixer tick, 16 strips", mixer, damage, [&mixer] (int frame)
        {
            mixer.setMasterLevel (0.5f + 0.4f * std::sin ((float) frame * 0.3f));

            for (int strip = 0; strip < 16; ++strip)
            {
                const auto level = 0.5f + 0.4f * std::sin ((float) (frame + strip) * 0.3f);
                mixer.setStripMeter ((model::TrackId) (strip + 1), level, level * 0.8f, level + 0.05f, level);
            }
        });
        measurePanel ("mixer tick, silence", mixer, damage, [&mixer] (int)
        {
            mixer.setMasterLevel (0.0f);
        });
    }
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI gui;

    // Clear of the marker labels: the playhead runs across clips and lanes.
    const std::int64_t start = ArrangementScene::barSamples * 3;

    std::printf ("Arrangement paint, %d x %d, %d frames x %d runs\n\n", width, height, frames, runs);

    report ("software, 4 tracks", measure (4, juce::SoftwareImageType(), start));
    report ("software, 8 tracks", measure (8, juce::SoftwareImageType(), start));
    report ("software, 16 tracks", measure (16, juce::SoftwareImageType(), start));
    report ("software, 64 tracks", measure (64, juce::SoftwareImageType(), start));
    report ("direct2d, 16 tracks", measure (16, juce::NativeImageType(), start));

    std::printf ("\n");
    measureFixed ("whole paint, software, 16 tracks", 16, juce::SoftwareImageType(), true);
    measureFixed ("whole paint, direct2d, 16 tracks", 16, juce::NativeImageType(), true);
    measureFixed ("empty frame, software", 16, juce::SoftwareImageType(), false);
    measureFixed ("empty frame, direct2d", 16, juce::NativeImageType(), false);

    std::printf ("\n");
    measureDrag (juce::SoftwareImageType(), "clip drag step, software");
    measureDrag (juce::NativeImageType(), "clip drag step, direct2d");
    measurePianoRoll();
    measureMixer();

    return 0;
}
