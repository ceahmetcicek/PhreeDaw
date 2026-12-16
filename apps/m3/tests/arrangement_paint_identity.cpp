// The arrangement view must paint the exact same pixels before and after
// any paint caching / optimizations.
//
// Each frame is painted into a software juce::Image (1400 x 620, or resized)
// and every byte of every pixel is hashed (FNV-1a, 64-bit). The pinned
// hashes come from the unoptimized code, printed by this test; two runs must
// repeat them, and the optimized code must reproduce them exactly.
//
// A cache is only safe if everything that changes the picture invalidates it:
// zoom, scroll, size, theme, clip content, colour, name, selection, fades, gain.

#include "ArrangementScene.h"
#include "ArrangementView.h"
#include "M3Theme.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <chrono>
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
    constexpr int viewWidth = 1400;
    constexpr int viewHeight = 620;

    constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
    constexpr std::uint64_t kFnvPrime = 1099511628211ull;

    /// FNV-1a over every byte of every pixel, alpha included.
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

    juce::MouseEvent mouseAt (juce::Component& view, juce::Point<int> at, juce::Point<int> down, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys(),
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, down.toFloat(), now, 1, dragged };
    }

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
        juce::Colour trackColours[8];

        ThemeGuard()
        {
            for (int i = 0; i < 8; ++i)
                trackColours[i] = theme::trackColours[i];
        }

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
            for (int i = 0; i < 8; ++i)
                theme::trackColours[i] = trackColours[i];
        }
    };
}

PHREE_TEST (arrangement_paint_identity)
{
    ThemeGuard mainGuard;
    PinBook book ("arrangement_paint_identity");
    ArrangementScene scene (16);
    ArrangementView view;
    model::UndoStack undo;

    view.setBounds (0, 0, viewWidth, viewHeight);
    view.setVisible (true);
    scene.attach (view);

    // Initial state:
    // Audio clip 1004 has initial fades and gain
    undo.execute (std::make_unique<model::SetClipMix> (
                      1004, model::ClipMix { -3.5, ArrangementScene::barSamples / 2, ArrangementScene::barSamples / 2 }),
                  scene.project);

    // Select clip 1004
    view.selectClip (1004);

    // Hover over audio clip 1004 so its fades are rendered
    const juce::Point<int> hoverPos (300, 200);
    view.mouseMove (mouseAt (view, hoverPos, hoverPos, false));

    auto frame = blankFrame (viewWidth, viewHeight);

    // 1. Initial view at 1400 x 620
    paintWhole (view, frame);
    book.pin ("initial 16-track arrangement at 1400 x 620", 0x1B7E7B1DBD9100C0ULL, frame);

    // 2. Zoom in around playhead
    view.zoomAtPlayhead (true);
    paintWhole (view, frame);
    book.pin ("zoom in around playhead", 0x6C27926926D04326ULL, frame);

    // 3. Zoom back to normal
    view.zoomAtPlayhead (false);
    paintWhole (view, frame);
    book.pin ("zoom back to normal", 0x1B7E7B1DBD9100C0ULL, frame);

    // 4. Zoom out around playhead
    view.zoomAtPlayhead (false);
    paintWhole (view, frame);
    book.pin ("zoom out around playhead", 0x9BECE6F98327A9D0ULL, frame);

    // 5. Zoom restored
    view.zoomAtPlayhead (true);
    paintWhole (view, frame);
    book.pin ("zoom restored", 0x1B7E7B1DBD9100C0ULL, frame);

    // 6. Horizontal scroll
    {
        juce::MouseWheelDetails wheelH;
        wheelH.deltaX = -0.25f;
        wheelH.deltaY = 0.0f;
        view.mouseWheelMove (mouseAt (view, { 500, 300 }, { 500, 300 }, false), wheelH);
        paintWhole (view, frame);
        book.pin ("scrolled horizontally", 0x2148CE907E05DB01ULL, frame);
    }

    // 7. Vertical scroll
    {
        juce::MouseWheelDetails wheelV;
        wheelV.deltaX = 0.0f;
        wheelV.deltaY = -0.5f;
        view.mouseWheelMove (mouseAt (view, { 500, 300 }, { 500, 300 }, false), wheelV);
        paintWhole (view, frame);
        book.pin ("scrolled vertically", 0xFC12E0C9F0ADCD9AULL, frame);
    }

    // 8. Scroll restored to origin
    {
        juce::MouseWheelDetails wheelRestoreH;
        wheelRestoreH.deltaX = 1.0f;
        wheelRestoreH.deltaY = 0.0f;
        view.mouseWheelMove (mouseAt (view, { 500, 300 }, { 500, 300 }, false), wheelRestoreH);

        juce::MouseWheelDetails wheelRestoreV;
        wheelRestoreV.deltaX = 0.0f;
        wheelRestoreV.deltaY = 1.0f;
        view.mouseWheelMove (mouseAt (view, { 500, 300 }, { 500, 300 }, false), wheelRestoreV);

        paintWhole (view, frame);
        book.pin ("scroll restored to origin", 0x1B7E7B1DBD9100C0ULL, frame);
    }

    // 9. Resized to 1180 x 560
    view.setBounds (0, 0, 1180, 560);
    auto frameResized = blankFrame (1180, 560);
    paintWhole (view, frameResized);
    book.pin ("resized to 1180 x 560", 0x7FE5D63804C3AC70ULL, frameResized);

    // 10. Resized back to 1400 x 620
    view.setBounds (0, 0, viewWidth, viewHeight);
    paintWhole (view, frame);
    book.pin ("resized back to 1400 x 620", 0x1B7E7B1DBD9100C0ULL, frame);

    // 11. Theme swap
    {
        ThemeGuard guard;
        guard.apply (theme::slatePalette());
        view.refreshThemeColours();
        paintWhole (view, frame);
        book.pin ("swapped to slate theme", 0x294F25BE1B29552CULL, frame);
    }
    view.refreshThemeColours();
    paintWhole (view, frame);
    book.pin ("theme restored", 0x1B7E7B1DBD9100C0ULL, frame);

    // 12. Selection changed to pattern clip 1000
    view.selectClip (1000);
    paintWhole (view, frame);
    book.pin ("pattern clip 1000 selected", 0xE42B993D863F64C1ULL, frame);

    // 13. Clip moved
    undo.execute (std::make_unique<model::MoveClip> (1004, ArrangementScene::barSamples), scene.project);
    view.repaint();
    paintWhole (view, frame);
    book.pin ("audio clip 1004 moved by one bar", 0x9750BCF3BFFE6AE8ULL, frame);

    // 14. Clip content changed (waveform peaks)
    {
        auto& peaks = scene.peaksLeft[(model::AudioFileId) 2001];
        for (std::size_t i = 0; i < peaks.size() / 2; ++i)
            peaks[i] = 1.0f - peaks[i];
    }
    view.repaint();
    paintWhole (view, frame);
    book.pin ("audio clip content (peaks) modified", 0xFD32F19480875BB8ULL, frame);

    // 15. Track colour changed
    theme::trackColours[1] = juce::Colours::turquoise;
    view.repaint();
    paintWhole (view, frame);
    book.pin ("track colour changed to turquoise", 0x8CB3844EBAB0F967ULL, frame);

    // 16. Track and audio clip name changed
    undo.execute (std::make_unique<model::SetTrackName> (2, "Lead Vocals"), scene.project);
    view.audioName = [] (model::AudioFileId id) { return "Vocals " + juce::String ((int) id); };
    view.repaint();
    paintWhole (view, frame);
    book.pin ("track and audio clip name changed", 0x229EEEA3DE13F173ULL, frame);

    // 17. Fades changed and hovered
    undo.execute (std::make_unique<model::SetPlacement> (
                      1004, model::Placement { ArrangementScene::barSamples, ArrangementScene::barSamples * 4, 0 }),
                  scene.project);
    undo.execute (std::make_unique<model::SetClipMix> (
                      1004, model::ClipMix { -3.5, ArrangementScene::barSamples, ArrangementScene::barSamples / 2 }),
                  scene.project);
    view.mouseMove (mouseAt (view, { 500, 150 }, { 500, 150 }, false));
    view.repaint();
    paintWhole (view, frame);
    book.pin ("fades modified and hovered", 0x82CD6B9246D65E5CULL, frame);

    // 18. Clip gain changed
    undo.execute (std::make_unique<model::SetClipMix> (
                      1004, model::ClipMix { 4.2, ArrangementScene::barSamples, ArrangementScene::barSamples / 2 }),
                  scene.project);
    view.repaint();
    paintWhole (view, frame);
    book.pin ("clip gain changed to +4.2 dB", 0xE0745E272CAB10D3ULL, frame);

    book.requireAllMatched();
}
