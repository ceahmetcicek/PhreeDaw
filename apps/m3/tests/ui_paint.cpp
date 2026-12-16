// A partial repaint must leave exactly the picture a whole paint would.
//
// While the transport runs the arrangement repaints only what moved: the
// playhead's old and new columns and the meters. paint() in turn skips anything
// outside the damage. Damage that is too small leaves stale pixels on screen and
// a cull that is too eager leaves holes, and neither shows up anywhere but in the
// picture, so these tests compare the picture: the last frame plus the damage
// against a whole paint of the same state, every pixel. JUCE's software renderer
// rounds an alpha blend differently at the start of a span, so the edge of a
// damaged area can land a level or two per blended layer away from a whole paint,
// a little more under the fractional window scale. The tolerance covers
// that and nothing else: the faintest thing this view draws, a sub-step grid line,
// is about six levels above its lane.

#include "ArrangementScene.h"
#include "ArrangementView.h"
#include "DrumPadGrid.h"
#include "TempoField.h"
#include "M3Theme.h"
#include "MixerPanel.h"
#include "PianoRoll.h"
#include "Test.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <cstdlib>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    constexpr int viewWidth = 1400;
    constexpr int viewHeight = 620;
    constexpr int roundingLevels = 4;   // see the top of this file

    struct Stage
    {
        ArrangementScene scene;
        ArrangementView view;
        RepaintRecorder::Damage damage;

        explicit Stage (int tracks) : scene (tracks)
        {
            view.setBounds (0, 0, viewWidth, viewHeight);
            view.setVisible (true);
            view.setCachedComponentImage (new RepaintRecorder (damage));
            scene.attach (view);
        }

        /// What the window timer does on one tick. Returns nothing: the view's
        /// damage is in `damage`.
        void tick (int frame, std::int64_t position)
        {
            scene.moveMeters (frame);
            view.setPlayhead (position);

            const auto& tracks = scene.project.tracks();
            std::vector<int> meters;

            for (int track = 0; track < (int) tracks.size(); ++track)
            {
                model::ClipId active = 0;

                for (const auto id : tracks[(std::size_t) track].clipOrder)
                    if (const auto* clip = scene.project.findClip (id);
                        clip != nullptr && position >= clip->placement.start
                        && position < clip->placement.start + clip->placement.length)
                        active = id;

                view.setActiveClip (track, active);
                meters.push_back (track);
            }

            view.repaintTrackMeters (meters);

            view.repaintMasterMeter();
        }
    };

    juce::Image blankFrame (juce::AffineTransform transform, const juce::ImageType& type)
    {
        const auto device = juce::Rectangle<int> (viewWidth, viewHeight).toFloat()
                                .transformedBy (transform).getSmallestIntegerContainer();
        return juce::Image (juce::Image::ARGB, device.getRight(), device.getBottom(), true,
                            type);
    }

    juce::Image paintWhole (juce::Component& view, juce::AffineTransform transform,
                            const juce::ImageType& type = juce::SoftwareImageType())
    {
        auto image = blankFrame (transform, type);
        juce::Graphics g (image);
        g.fillAll (theme::backgroundTop);
        g.addTransform (transform);
        view.paintEntireComponent (g, true);
        return image;
    }

    /// Damage arrives at the window in whole device pixels, rounded outwards,
    /// and the parent's background is under this non-opaque view.
    void paintDamage (juce::Image& image, juce::Component& view,
                      const RepaintRecorder::Damage& damage, juce::AffineTransform transform)
    {
        juce::Graphics g (image);

        if (! damage.all)
        {
            juce::RectangleList<int> device;

            for (const auto& area : damage.areas)
                device.add (area.toFloat().transformedBy (transform).getSmallestIntegerContainer());

            if (! g.reduceClipRegion (device))
                return;
        }

        g.fillAll (theme::backgroundTop);
        g.addTransform (transform);
        view.paintEntireComponent (g, true);
    }

    struct FrameDifference
    {
        int count = 0;
        int largest = 0;
        std::string description;   // empty when the two pictures match
    };

    FrameDifference compareFrames (const juce::Image& actual, const juce::Image& expected)
    {
        const juce::Image::BitmapData a (actual, juce::Image::BitmapData::readOnly);
        const juce::Image::BitmapData b (expected, juce::Image::BitmapData::readOnly);
        int count = 0;
        int largest = 0;
        juce::Rectangle<int> box;
        std::ostringstream samples;

        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x)
            {
                const auto p = a.getPixelColour (x, y);
                const auto q = b.getPixelColour (x, y);

                const int channel = std::max ({ std::abs ((int) p.getRed() - (int) q.getRed()),
                                                std::abs ((int) p.getGreen() - (int) q.getGreen()),
                                                std::abs ((int) p.getBlue() - (int) q.getBlue()) });

                if (channel <= roundingLevels)
                    continue;

                const juce::Rectangle<int> pixel (x, y, 1, 1);
                box = count == 0 ? pixel : box.getUnion (pixel);
                largest = std::max (largest, channel);

                if (count < 12)
                    samples << "\n         (" << x << "," << y << ") got "
                            << p.toDisplayString (false).toStdString()
                            << " want " << q.toDisplayString (false).toStdString();

                ++count;
            }

        if (count == 0)
            return {};

        std::ostringstream out;
        out << count << " pixels differ inside " << box.toString().toStdString()
            << ", largest channel difference " << largest << samples.str();
        return { count, largest, out.str() };
    }

    std::string difference (const juce::Image& actual, const juce::Image& expected)
    {
        return compareFrames (actual, expected).description;
    }

    /// Where the playhead is drawn, read off the picture: its triangle is the
    /// only thing in the accent colour in that row of the ruler.
    int playheadColumn (Stage& stage)
    {
        const auto picture = paintWhole (stage.view, {});
        const juce::Image::BitmapData data (picture, juce::Image::BitmapData::readOnly);

        for (int x = 200; x < data.width; ++x)
            if (data.getPixelColour (x, 11) == theme::accent)
                return x;

        return -1;
    }

    void requireMatches (juce::AffineTransform transform, bool follow, std::int64_t step, int ticks)
    {
        Stage stage (16);
        stage.view.setFollowPlayback (follow);

        auto frame = paintWhole (stage.view, transform);
        std::int64_t position = 0;

        // With a wide step the playhead crosses clip edges, gaps, the markers and
        // both ends of the loop brace inside one test.
        for (int tick = 1; tick <= ticks; ++tick)
        {
            position += step;
            stage.damage = {};
            stage.tick (tick, position);
            paintDamage (frame, stage.view, stage.damage, transform);

            const auto whole = paintWhole (stage.view, transform);
            const auto diff = difference (frame, whole);
            REQUIRE_MSG (diff.empty(), "tick " << tick << " at sample " << position << ": " << diff);
        }
    }

    double damagedArea (const RepaintRecorder::Damage& damage)
    {
        if (damage.all)
            return (double) viewWidth * (double) viewHeight;

        double area = 0.0;

        for (const auto& r : damage.areas)
            area += (double) r.getWidth() * (double) r.getHeight();

        return area;
    }
}

PHREE_TEST (partial_repaint_matches_a_whole_paint)
{
    requireMatches ({}, false, 60000, 30);
}

// A normal tick at 120 BPM: the playhead moves a few pixels, or none, at a time.
PHREE_TEST (partial_repaint_matches_a_whole_paint_in_small_steps)
{
    requireMatches ({}, false, 1600, 20);
}

PHREE_TEST (partial_repaint_matches_a_whole_paint_when_the_view_pages)
{
    requireMatches ({}, true, 90000, 20);
}

// The window scales the whole layout as one picture (ADR 0071), usually by a
// fraction, so damage and culling have to survive non-integer pixels.
PHREE_TEST (partial_repaint_matches_a_whole_paint_at_a_fractional_scale)
{
    requireMatches (juce::AffineTransform::scale (1.05f).translated (0.0f, 3.5f), false, 60000, 30);
}

PHREE_TEST (playhead_damage_is_its_own_columns)
{
    Stage stage (16);

    stage.damage = {};
    stage.view.setPlayhead (ArrangementScene::barSamples);

    REQUIRE (! stage.damage.all);
    REQUIRE (! stage.damage.areas.isEmpty());

    // Two columns and two ruler triangles, not a window's worth of pixels.
    REQUIRE (damagedArea (stage.damage) < 0.02 * (double) viewWidth * (double) viewHeight);
}

PHREE_TEST (a_playhead_inside_one_column_damages_nothing)
{
    Stage stage (16);
    stage.view.setPlayhead (ArrangementScene::barSamples);

    // One sample cannot leave the column at any zoom this view allows.
    stage.damage = {};
    stage.view.setPlayhead (ArrangementScene::barSamples + 1);

    REQUIRE (! stage.damage.all);
    REQUIRE (stage.damage.areas.isEmpty());
}

PHREE_TEST (meter_damage_stays_in_the_header_column)
{
    Stage stage (16);

    stage.damage = {};
    stage.view.repaintTrackMeters ({ 0 });
    stage.view.repaintMasterMeter();

    REQUIRE (! stage.damage.all);
    REQUIRE (! stage.damage.areas.isEmpty());

    for (const auto& area : stage.damage.areas)
        REQUIRE (area.getRight() <= 200);
}

PHREE_TEST (a_meter_with_no_row_on_screen_damages_nothing)
{
    Stage stage (16);

    stage.damage = {};
    stage.view.repaintTrackMeters ({ -1 });
    stage.view.repaintTrackMeters ({ 10000 });

    REQUIRE (! stage.damage.all);
    REQUIRE (stage.damage.areas.isEmpty());
}

PHREE_TEST (piano_roll_playhead_repaint_matches_a_whole_paint)
{
    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 16.0;

    for (int note = 0; note < 96; ++note)
        pattern.notes.push_back ({ (double) note / 6.0, 0.1, 48 + (note * 5) % 36, 0.8f });

    PianoRoll roll;
    RepaintRecorder::Damage damage;
    roll.setBounds (0, 0, 1000, 360);
    roll.setVisible (true);
    roll.setPattern (pattern, "Pattern", juce::Colours::orange, 1, 4.0);
    roll.setPlayheadBeat (0.0);
    roll.setCachedComponentImage (new RepaintRecorder (damage));

    for (const auto transform : { juce::AffineTransform(), juce::AffineTransform::scale (1.05f).translated (0.0f, 3.5f) })
    {
        auto frame = paintWhole (roll, transform);

        for (int tick = 1; tick <= 40; ++tick)
        {
            damage = {};
            roll.setPlayheadBeat (tick == 40 ? std::optional<double>() : std::optional<double> ((double) tick * 0.31));
            REQUIRE (! damage.all);
            paintDamage (frame, roll, damage, transform);

            const auto diff = difference (frame, paintWhole (roll, transform));
            REQUIRE_MSG (diff.empty(), "tick " << tick << ": " << diff);
        }

        roll.setPlayheadBeat (0.0);
    }
}

PHREE_TEST (mixer_master_meter_repaint_matches_a_whole_paint)
{
    MixerPanel::State state;

    for (int strip = 0; strip < 12; ++strip)
    {
        MixerPanel::Strip s;
        s.id = (model::TrackId) (strip + 1);
        s.name = "Track " + juce::String (strip + 1);
        s.outputName = "Master";
        s.colour = juce::Colours::steelblue;
        s.sends.push_back ({ 100, "Reverb", 0.25 });
        state.strips.push_back (std::move (s));
    }

    MixerPanel mixer;
    RepaintRecorder::Damage damage;
    mixer.setBounds (0, 0, 1200, 620);
    mixer.setVisible (true);
    mixer.setState (state);
    mixer.setCachedComponentImage (new RepaintRecorder (damage));

    for (const auto transform : { juce::AffineTransform(), juce::AffineTransform::scale (1.05f).translated (0.0f, 3.5f) })
    {
        auto frame = paintWhole (mixer, transform);

        for (int tick = 1; tick <= 20; ++tick)
        {
            damage = {};
            mixer.setMasterLevel (0.5f + 0.45f * std::sin ((float) tick * 0.7f));

            // Strip meters: moving, resting, over full scale, and a hold line.
            for (int strip = 0; strip < 12; ++strip)
            {
                const auto level = strip % 3 == 0 ? 0.0f
                                                  : 0.55f + 0.55f * std::sin ((float) (tick + strip) * 0.4f);
                mixer.setStripMeter ((model::TrackId) (strip + 1), level, level * 0.7f, level + 0.1f, level);
            }

            REQUIRE (! damage.all);
            paintDamage (frame, mixer, damage, transform);

            const auto diff = difference (frame, paintWhole (mixer, transform));
            REQUIRE_MSG (diff.empty(), "tick " << tick << ": " << diff);
        }
    }
}

namespace
{
    juce::MouseEvent mouseAt (juce::Component& view, juce::Point<int> at, juce::Point<int> down, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys(),
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, down.toFloat(), now, 1, dragged };
    }

    /// Runs one gesture step and requires the damage alone to bring the picture
    /// up to date, without being a whole repaint.
    template <typename Step>
    void requirePartial (Stage& stage, juce::Image& frame, const char* what, Step step)
    {
        stage.damage = {};
        step();
        REQUIRE_MSG (! stage.damage.all, what << ": repainted everything");
        paintDamage (frame, stage.view, stage.damage, {});

        const auto diff = difference (frame, paintWhole (stage.view, {}));
        REQUIRE_MSG (diff.empty(), what << ": " << diff);
    }
}

// Clips start at the left of the grid; the first audio clip's title band is on
// the second normal track's row. The grid starts at x 200.
PHREE_TEST (dragging_a_clip_repaints_only_its_lanes)
{
    Stage stage (16);
    auto& view = stage.view;

    const juce::Point<int> press (420, 142);   // title band; the row above shows automation
    view.mouseDown (mouseAt (view, press, press, false));

    auto frame = paintWhole (view, {});

    for (int step = 1; step <= 12; ++step)
    {
        const juce::Point<int> at (press.x + step * 37, press.y + (step > 6 ? 90 : 0));

        requirePartial (stage, frame, "drag", [&]
        {
            view.mouseDrag (mouseAt (view, at, press, true));
        });
    }
}

PHREE_TEST (a_mouse_move_that_stays_on_one_snapped_position_damages_nothing)
{
    Stage stage (16);
    auto& view = stage.view;

    const juce::Point<int> press (420, 142);
    view.mouseDown (mouseAt (view, press, press, false));
    view.mouseDrag (mouseAt (view, press.translated (60, 0), press, true));

    stage.damage = {};
    view.mouseDrag (mouseAt (view, press.translated (60, 0), press, true));

    REQUIRE (! stage.damage.all);
    REQUIRE (stage.damage.areas.isEmpty());
}

PHREE_TEST (hovering_a_clip_repaints_only_the_clips_involved)
{
    Stage stage (16);
    auto& view = stage.view;
    auto frame = paintWhole (view, {});

    for (const auto at : { juce::Point<int> (420, 150), juce::Point<int> (420, 240),
                           juce::Point<int> (1300, 240), juce::Point<int> (420, 150) })
    {
        requirePartial (stage, frame, "hover", [&]
        {
            view.mouseMove (mouseAt (view, at, at, false));
        });
    }
}

PHREE_TEST (extending_a_time_selection_repaints_only_the_moving_edge)
{
    Stage stage (16);
    auto& view = stage.view;

    const juce::Point<int> press (400, 160);   // a clip's body, below its title
    view.mouseDown (mouseAt (view, press, press, false));
    view.mouseDrag (mouseAt (view, press.translated (40, 0), press, true));

    auto frame = paintWhole (view, {});

    for (int step = 2; step <= 10; ++step)
    {
        requirePartial (stage, frame, "selection", [&]
        {
            view.mouseDrag (mouseAt (view, press.translated (step * 40, 0), press, true));
        });
    }
}

PHREE_TEST (a_strip_meter_that_did_not_move_damages_nothing)
{
    MixerPanel::State state;
    MixerPanel::Strip strip;
    strip.id = 7;
    strip.name = "Track";
    strip.outputName = "Master";
    state.strips.push_back (strip);

    MixerPanel mixer;
    RepaintRecorder::Damage damage;
    mixer.setBounds (0, 0, 1200, 620);
    mixer.setVisible (true);
    mixer.setState (state);
    mixer.setCachedComponentImage (new RepaintRecorder (damage));

    mixer.setStripMeter (7, 0.5f, 0.5f, 0.6f, 0.6f);
    damage = {};
    mixer.setStripMeter (7, 0.5f, 0.5f, 0.6f, 0.6f);
    mixer.setStripMeter (999, 0.5f, 0.5f, 0.6f, 0.6f);   // no such strip

    REQUIRE (! damage.all);
    REQUIRE (damage.areas.isEmpty());
}

// Tracks with nothing on them show what to do; the hint has to survive the
// playhead passing through it like everything else in a lane.
PHREE_TEST (partial_repaint_matches_a_whole_paint_on_empty_lanes)
{
    ArrangementScene scene (4, false);
    ArrangementView view;
    RepaintRecorder::Damage damage;

    view.setBounds (0, 0, viewWidth, viewHeight);
    view.setVisible (true);
    view.setCachedComponentImage (new RepaintRecorder (damage));
    scene.attach (view);

    auto frame = paintWhole (view, {});
    std::int64_t position = 0;

    for (int tick = 1; tick <= 25; ++tick)
    {
        position += 20000;
        damage = {};
        view.setPlayhead (position);
        paintDamage (frame, view, damage, {});

        const auto diff = difference (frame, paintWhole (view, {}));
        REQUIRE_MSG (diff.empty(), "tick " << tick << ": " << diff);
    }
}

PHREE_TEST (arrow_keys_walk_the_track_rows)
{
    Stage stage (4);
    std::vector<int> selected;
    stage.view.onTrackSelected = [&selected] (int track) { selected.push_back (track); };

    // Nothing selected yet: the first press lands on the top row.
    stage.view.selectNeighbourTrack (1);
    REQUIRE_EQ (selected.size(), (std::size_t) 1);

    const int first = selected.back();
    stage.view.setSelectedTrack (first);

    stage.view.selectNeighbourTrack (1);
    REQUIRE_EQ (selected.size(), (std::size_t) 2);
    REQUIRE (selected.back() != first);
    stage.view.setSelectedTrack (selected.back());

    stage.view.selectNeighbourTrack (-1);
    REQUIRE_EQ (selected.back(), first);
    stage.view.setSelectedTrack (first);

    // Already on the top row: nothing to move to.
    const auto before = selected.size();
    stage.view.selectNeighbourTrack (-1);
    REQUIRE_EQ (selected.size(), before);
}

// Zooming from the keyboard must not move what is under the playhead: that is
// the point you were looking at when you pressed the key.
PHREE_TEST (keyboard_zoom_keeps_the_playhead_in_place)
{
    Stage stage (4);
    stage.view.setPlayhead (ArrangementScene::barSamples * 3);

    const auto xBefore = playheadColumn (stage);
    stage.view.zoomAtPlayhead (true);
    REQUIRE (std::abs (playheadColumn (stage) - xBefore) <= 1);

    stage.view.zoomAtPlayhead (false);
    REQUIRE (std::abs (playheadColumn (stage) - xBefore) <= 1);
}

PHREE_TEST (a_silent_mixer_damages_nothing)
{
    MixerPanel mixer;
    RepaintRecorder::Damage damage;
    mixer.setBounds (0, 0, 1200, 620);
    mixer.setVisible (true);
    mixer.setCachedComponentImage (new RepaintRecorder (damage));

    damage = {};   // attaching the recorder is itself a repaint
    mixer.setMasterLevel (0.0f);

    REQUIRE (! damage.all);
    REQUIRE (damage.areas.isEmpty());
}

// A check run by hand, not a test: the window paints through Direct2D, which
// antialiases a path differently under a clip made of several rectangles, so a
// partial repaint is not pixel-exact there. Run with --direct2d. It paints into
// GPU images and opens no window. It reports what differs and fails on damage
// that was missed: more than a few antialiased pixels, or a large area.
static int checkDirect2D()
{
    const juce::AffineTransform transforms[] { {}, juce::AffineTransform::scale (1.05f).translated (0.0f, 3.5f) };
    const juce::NativeImageType gpu;
    int worstCount = 0;
    int worstLevels = 0;
    int unreadable = 0;

    // About 23 for the playhead triangle, plus a misread block of 32 that a control
    // comparison cannot catch when it lands in the partial frame. A stale playhead
    // is over a hundred on its first tick and well over a thousand later.
    constexpr int allowedPixels = 96;

    for (const auto& transform : transforms)
    {
        Stage stage (16);
        auto frame = paintWhole (stage.view, transform, gpu);
        std::int64_t position = 0;

        for (int tick = 1; tick <= 40; ++tick)
        {
            position += 60000;
            stage.damage = {};
            stage.tick (tick, position);
            paintDamage (frame, stage.view, stage.damage, transform);

            const auto whole = paintWhole (stage.view, transform, gpu);
            const auto found = compareFrames (frame, whole);
            const auto control = compareFrames (paintWhole (stage.view, transform, gpu), whole);

            // Now and then an 8 x 4 block reads back wrong from the GPU, between
            // two whole paints as well. That frame says nothing about repainting.
            if (control.count > 0)
            {
                ++unreadable;
            }
            else
            {
                if (found.count > allowedPixels)
                    std::printf ("tick %d: %s\n", tick, found.description.c_str());

                worstCount = std::max (worstCount, found.count);
                worstLevels = std::max (worstLevels, found.largest);
            }

            // The next tick starts from the true picture, so one odd frame is
            // reported once and not carried along.
            frame = whole;
        }
    }

    std::printf ("Direct2D, partial against whole: at most %d pixels differ per frame, up to %d levels; %d of 80 frames unreadable\n",
                 worstCount, worstLevels, unreadable);
    return worstCount <= allowedPixels ? 0 : 1;
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && std::string (argv[1]) == "--direct2d")
        return checkDirect2D();

    return phree::test::runAll();
}

// A multisample zone used to be fillable only by a drag from the browser: a
// click on an empty zone did nothing (8 Nov 2026). An empty pad now asks for a
// file; a filled one still plays; a brand new drum rack still offers its kits.
PHREE_TEST (an_empty_pad_asks_for_a_file_and_a_filled_one_plays)
{
    using phree::m3::DrumPadGrid;

    const auto press = [] (DrumPadGrid& grid, juce::Point<int> at)
    {
        const auto now = juce::Time::getCurrentTime();
        grid.mouseDown ({ juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
                          juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &grid, &grid,
                          now, at.toFloat(), now, 1, false });
    };

    DrumPadGrid grid;
    grid.setSize (200, 200);
    std::vector<juce::String> names (16);
    names[0] = "Kick";
    grid.setPads (names, 0);

    int chosen = -1, clicked = -1, kits = 0;
    grid.onPadChoose = [&chosen] (int pad) { chosen = pad; };
    grid.onPadClicked = [&clicked] (int pad) { clicked = pad; };
    grid.onKitMenu = [&kits] { ++kits; };

    press (grid, { 25, 175 });    // bottom left: pad 1, filled
    REQUIRE_EQ (clicked, 0);
    REQUIRE_EQ (chosen, -1);

    press (grid, { 175, 25 });    // top right: pad 16, empty
    REQUIRE_EQ (chosen, 15);
    REQUIRE_EQ (clicked, 0);

    // A new, empty drum rack: the first click is still the kit menu.
    grid.setPads (std::vector<juce::String> (16), 0);
    grid.kitMenuEnabled = true;
    chosen = -1;
    press (grid, { 25, 175 });
    REQUIRE_EQ (kits, 1);
    REQUIRE_EQ (chosen, -1);

    // An empty multisample (no kit menu) asks for the zone's file.
    grid.kitMenuEnabled = false;
    press (grid, { 75, 175 });
    REQUIRE_EQ (chosen, 1);
}

// The BPM box was a slider with a typed-in number: dragging on the number did
// nothing. It is a drag box now: up raises the tempo, down lowers it, relative
// to where the drag began (8 Nov 2026).
PHREE_TEST (dragging_the_bpm_box_up_or_down_changes_the_tempo)
{
    juce::Slider slider;
    phree::m3::configureTempoField (slider);
    slider.setSize (66, 22);
    slider.setValue (124.0, juce::dontSendNotification);

    const auto event = [&slider] (juce::Point<int> at, juce::Point<int> down, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
                                 juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &slider, &slider, now, down.toFloat(),
                                 now, 1, dragged);
    };

    const juce::Point<int> centre { 33, 11 };

    // Pressing does not jump the tempo to where the mouse is.
    slider.mouseDown (event (centre, centre, false));
    REQUIRE (std::abs (slider.getValue() - 124.0) < 1.0e-9);

    // 42 px up: a tenth of the drag range, 14 BPM.
    slider.mouseDrag (event (centre.translated (0, -42), centre, true));
    REQUIRE_MSG (std::abs (slider.getValue() - 138.0) < 0.15, "up: " << slider.getValue());

    // Back down past the start: lower than where it began.
    slider.mouseDrag (event (centre.translated (0, 21), centre, true));
    REQUIRE_MSG (std::abs (slider.getValue() - 117.0) < 0.15, "down: " << slider.getValue());
    slider.mouseUp (event (centre.translated (0, 21), centre, true));

    // Sideways movement alone changes nothing.
    slider.setValue (124.0, juce::dontSendNotification);
    slider.mouseDown (event (centre, centre, false));
    slider.mouseDrag (event (centre.translated (30, 0), centre, true));
    REQUIRE (std::abs (slider.getValue() - 124.0) < 1.0e-9);
    slider.mouseUp (event (centre.translated (30, 0), centre, true));
}
