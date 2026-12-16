#pragma once

#include <juce_graphics/juce_graphics.h>

#include "PhreeM3Assets.h"

#include <array>
#include <cstddef>

namespace phree::m3::theme
{

// The palette is mutable on purpose: the settings dialog swaps it at runtime
// and every paint reads these names, so a theme switch does not need a second
// copy of the colour list at each call site. Only the message thread touches
// it; nothing here is read by audio code.
inline juce::Colour backgroundTop    { 0xff151619 };
inline juce::Colour backgroundBottom { 0xff151619 };
inline juce::Colour panel            { 0xff1d1e22 };
inline juce::Colour panelBorder      { 0xff2c2e34 };
inline juce::Colour accent           { 0xffe6a052 };
inline juce::Colour accentBright     { 0xfff2bc82 };
inline juce::Colour controlFill      { 0xff26282d };
inline juce::Colour playGreen        { 0xff79b96c };
inline juce::Colour recRed           { 0xffc96b62 };
inline juce::Colour text             { 0xffd6d7db };
inline juce::Colour textMuted        { 0x80d6d7db };
inline juce::Colour gridLine         { 0xff6d7482 };
inline juce::Colour gridLineMinor    { 0xff474c57 };

/// Solo key (ADR 0067): Live's blue in every palette, so solo never reads
/// as the accent-coloured activator next to it.
inline const juce::Colour soloBlue   { 0xff5fb2e6 };
inline juce::Colour trackColours[8] = {
    juce::Colour (0xffd9964f), juce::Colour (0xff6d97b8),
    juce::Colour (0xff7fa072), juce::Colour (0xff9c89b5),
    juce::Colour (0xffc6aa58), juce::Colour (0xff64a09a),
    juce::Colour (0xffbd8092), juce::Colour (0xff95816f)
};

/// One complete set of colours. Grid lines are separate from panelBorder: a
/// seam only has to separate, a bar line has to be readable across the whole
/// timeline.
struct Palette
{
    const char* name = "";
    juce::Colour backgroundTop, backgroundBottom, panel, panelBorder;
    juce::Colour accent, accentBright, controlFill, playGreen, recRed;
    juce::Colour text, textMuted, gridLine, gridLineMinor;
    std::array<juce::Colour, 8> track {};
};

inline Palette carbonPalette()
{
    Palette p;
    p.name = "Carbon";
    p.backgroundTop = juce::Colour (0xff151619);
    p.backgroundBottom = juce::Colour (0xff151619);
    p.panel = juce::Colour (0xff1d1e22);
    p.panelBorder = juce::Colour (0xff2c2e34);
    p.accent = juce::Colour (0xffe6a052);
    p.accentBright = juce::Colour (0xfff2bc82);
    p.controlFill = juce::Colour (0xff26282d);
    p.playGreen = juce::Colour (0xff79b96c);
    p.recRed = juce::Colour (0xffc96b62);
    p.text = juce::Colour (0xffd6d7db);
    p.textMuted = juce::Colour (0x80d6d7db);
    p.gridLine = juce::Colour (0xff6d7482);
    p.gridLineMinor = juce::Colour (0xff474c57);
    p.track = { juce::Colour (0xffd9964f), juce::Colour (0xff6d97b8),
                juce::Colour (0xff7fa072), juce::Colour (0xff9c89b5),
                juce::Colour (0xffc6aa58), juce::Colour (0xff64a09a),
                juce::Colour (0xffbd8092), juce::Colour (0xff95816f) };
    return p;
}

inline Palette slatePalette()
{
    Palette p;
    p.name = "Slate";
    p.backgroundTop = juce::Colour (0xff11151a);
    p.backgroundBottom = juce::Colour (0xff11151a);
    p.panel = juce::Colour (0xff1a2027);
    p.panelBorder = juce::Colour (0xff2b333c);
    p.accent = juce::Colour (0xff5fa8d3);
    p.accentBright = juce::Colour (0xff93c9e8);
    p.controlFill = juce::Colour (0xff232b33);
    p.playGreen = juce::Colour (0xff6fae7a);
    p.recRed = juce::Colour (0xffcf6d6d);
    p.text = juce::Colour (0xffd8dee4);
    p.textMuted = juce::Colour (0x80d8dee4);
    p.gridLine = juce::Colour (0xff6a7a8a);
    p.gridLineMinor = juce::Colour (0xff44505c);
    p.track = { juce::Colour (0xff5fa8d3), juce::Colour (0xff7f9fbf),
                juce::Colour (0xff6fae9c), juce::Colour (0xff9a8fc0),
                juce::Colour (0xffc2a85f), juce::Colour (0xff5fb0a8),
                juce::Colour (0xffb07f9c), juce::Colour (0xff7f8f9f) };
    return p;
}

inline Palette emberPalette()
{
    Palette p;
    p.name = "Ember";
    p.backgroundTop = juce::Colour (0xff16110e);
    p.backgroundBottom = juce::Colour (0xff16110e);
    p.panel = juce::Colour (0xff221b16);
    p.panelBorder = juce::Colour (0xff35291f);
    p.accent = juce::Colour (0xffe07a4f);
    p.accentBright = juce::Colour (0xfff2a074);
    p.controlFill = juce::Colour (0xff2b221b);
    p.playGreen = juce::Colour (0xff8fae6a);
    p.recRed = juce::Colour (0xffd0604f);
    p.text = juce::Colour (0xffe4dcd3);
    p.textMuted = juce::Colour (0x80e4dcd3);
    p.gridLine = juce::Colour (0xff7a6450);
    p.gridLineMinor = juce::Colour (0xff4d3f32);
    p.track = { juce::Colour (0xffe0a05a), juce::Colour (0xffc08050),
                juce::Colour (0xff9faf70), juce::Colour (0xffc07f6f),
                juce::Colour (0xffd0b060), juce::Colour (0xff80a08a),
                juce::Colour (0xffb07080), juce::Colour (0xffa08a70) };
    return p;
}

inline Palette nordPalette()
{
    Palette p;
    p.name = "Nord";
    p.backgroundTop = juce::Colour (0xff141a20);
    p.backgroundBottom = juce::Colour (0xff141a20);
    p.panel = juce::Colour (0xff1b232b);
    p.panelBorder = juce::Colour (0xff2c3a45);
    p.accent = juce::Colour (0xff88c0d0);
    p.accentBright = juce::Colour (0xffa9d6e5);
    p.controlFill = juce::Colour (0xff24303a);
    p.playGreen = juce::Colour (0xffa3be8c);
    p.recRed = juce::Colour (0xffbf616a);
    p.text = juce::Colour (0xffe5e9f0);
    p.textMuted = juce::Colour (0x80e5e9f0);
    p.gridLine = juce::Colour (0xff5d7180);
    p.gridLineMinor = juce::Colour (0xff3b4a56);
    p.track = { juce::Colour (0xff88c0d0), juce::Colour (0xff81a1c1),
                juce::Colour (0xffa3be8c), juce::Colour (0xffb48ead),
                juce::Colour (0xffebcb8b), juce::Colour (0xff8fbcbb),
                juce::Colour (0xffd08770), juce::Colour (0xff9aa7b4) };
    return p;
}

inline Palette violetPalette()
{
    Palette p;
    p.name = "Violet";
    p.backgroundTop = juce::Colour (0xff130f1a);
    p.backgroundBottom = juce::Colour (0xff130f1a);
    p.panel = juce::Colour (0xff1d1729);
    p.panelBorder = juce::Colour (0xff2f2640);
    p.accent = juce::Colour (0xffb98cff);
    p.accentBright = juce::Colour (0xffd0b3ff);
    p.controlFill = juce::Colour (0xff261d36);
    p.playGreen = juce::Colour (0xff7fd1a8);
    p.recRed = juce::Colour (0xffd96a8f);
    p.text = juce::Colour (0xffe6def5);
    p.textMuted = juce::Colour (0x80e6def5);
    p.gridLine = juce::Colour (0xff6b5b85);
    p.gridLineMinor = juce::Colour (0xff463a5a);
    p.track = { juce::Colour (0xffb98cff), juce::Colour (0xff7f9fd6),
                juce::Colour (0xff7fd1a8), juce::Colour (0xffc78fd6),
                juce::Colour (0xffd6c184), juce::Colour (0xff7fc9d6),
                juce::Colour (0xffd68fa0), juce::Colour (0xff9b8fb0) };
    return p;
}

inline Palette mintPalette()
{
    Palette p;
    p.name = "Mint";
    p.backgroundTop = juce::Colour (0xff0f1a16);
    p.backgroundBottom = juce::Colour (0xff0f1a16);
    p.panel = juce::Colour (0xff16241f);
    p.panelBorder = juce::Colour (0xff25382f);
    p.accent = juce::Colour (0xff5fd6a8);
    p.accentBright = juce::Colour (0xff8ee9c4);
    p.controlFill = juce::Colour (0xff1e2f28);
    p.playGreen = juce::Colour (0xff8ee06f);
    p.recRed = juce::Colour (0xffd8735f);
    p.text = juce::Colour (0xffdcece4);
    p.textMuted = juce::Colour (0x80dcece4);
    p.gridLine = juce::Colour (0xff4f7566);
    p.gridLineMinor = juce::Colour (0xff2f4a3f);
    p.track = { juce::Colour (0xff5fd6a8), juce::Colour (0xff6fb8c9),
                juce::Colour (0xffa9c96b), juce::Colour (0xff8fb0d6),
                juce::Colour (0xffd6c178), juce::Colour (0xff5fc9b0),
                juce::Colour (0xffc98fa8), juce::Colour (0xff8fa89b) };
    return p;
}

inline Palette rosePalette()
{
    Palette p;
    p.name = "Rose";
    p.backgroundTop = juce::Colour (0xff1a1114);
    p.backgroundBottom = juce::Colour (0xff1a1114);
    p.panel = juce::Colour (0xff26181d);
    p.panelBorder = juce::Colour (0xff3a242c);
    p.accent = juce::Colour (0xffe8849b);
    p.accentBright = juce::Colour (0xfff7aebd);
    p.controlFill = juce::Colour (0xff312027);
    p.playGreen = juce::Colour (0xff9fcf8f);
    p.recRed = juce::Colour (0xffe0605f);
    p.text = juce::Colour (0xfff0dfe4);
    p.textMuted = juce::Colour (0x80f0dfe4);
    p.gridLine = juce::Colour (0xff7d5561);
    p.gridLineMinor = juce::Colour (0xff4d323b);
    p.track = { juce::Colour (0xffe8849b), juce::Colour (0xffb58fd6),
                juce::Colour (0xff8fc9a8), juce::Colour (0xffd69b8f),
                juce::Colour (0xffd6c08f), juce::Colour (0xff8fb8d6),
                juce::Colour (0xffe0a9c0), juce::Colour (0xffb09aa2) };
    return p;
}

/// Builds a palette from the four decisions a person actually makes
/// (background, panel, accent, ink) and derives the rest - borders, control
/// fills, grid lines, muted ink. The hand-written palettes above stay literal
/// because hand-tuned grid lines are what make them readable; a theme added
/// below is one block of four colours instead of twenty literals.
inline Palette derivedPalette (const char* name, juce::Colour background,
                               juce::Colour panelColour, juce::Colour accentColour,
                               juce::Colour textColour,
                               std::array<juce::Colour, 8> track)
{
    Palette p;
    p.name = name;
    p.backgroundTop = background;
    p.backgroundBottom = background;
    p.panel = panelColour;
    p.panelBorder = panelColour.interpolatedWith (textColour, 0.16f);
    p.accent = accentColour;

    const bool light = background.getPerceivedBrightness() > 0.5f;
    p.accentBright = light ? accentColour.darker (0.22f) : accentColour.brighter (0.25f);
    p.controlFill = light ? panelColour.darker (0.05f) : panelColour.brighter (0.12f);
    p.playGreen = light ? juce::Colour (0xff4f8f47) : juce::Colour (0xff79b96c);
    p.recRed = light ? juce::Colour (0xffb14c44) : juce::Colour (0xffc96b62);
    p.text = textColour;
    p.textMuted = textColour.withAlpha (0.55f);
    p.gridLine = background.interpolatedWith (textColour, 0.34f);
    p.gridLineMinor = background.interpolatedWith (textColour, 0.18f);
    p.track = track;
    return p;
}

inline Palette oceanPalette()
{
    return derivedPalette ("Ocean", juce::Colour (0xff0b1520), juce::Colour (0xff122232),
                           juce::Colour (0xff4fb3d9), juce::Colour (0xffdbe9f2),
                           { juce::Colour (0xff4fb3d9), juce::Colour (0xff5f9fd6),
                             juce::Colour (0xff4fc9b0), juce::Colour (0xff8f9fd6),
                             juce::Colour (0xffd6c184), juce::Colour (0xff5fb8b0),
                             juce::Colour (0xffc98fa8), juce::Colour (0xff7f93a8) });
}

inline Palette forestPalette()
{
    return derivedPalette ("Forest", juce::Colour (0xff0f1710), juce::Colour (0xff17241a),
                           juce::Colour (0xff7fc46b), juce::Colour (0xffe0ecdd),
                           { juce::Colour (0xff7fc46b), juce::Colour (0xff6fae8f),
                             juce::Colour (0xffc4b96a), juce::Colour (0xff9f8fc0),
                             juce::Colour (0xffd6a86f), juce::Colour (0xff6fbfa0),
                             juce::Colour (0xffc48f9f), juce::Colour (0xff8f9f7f) });
}

inline Palette sunsetPalette()
{
    return derivedPalette ("Sunset", juce::Colour (0xff1a1018), juce::Colour (0xff291827),
                           juce::Colour (0xffff9f6b), juce::Colour (0xfff4e3e6),
                           { juce::Colour (0xffff9f6b), juce::Colour (0xffe07a9f),
                             juce::Colour (0xffb98fe0), juce::Colour (0xffe0b06f),
                             juce::Colour (0xff6fa8d6), juce::Colour (0xffd67f8f),
                             juce::Colour (0xffc9a0d6), juce::Colour (0xffbf9a8f) });
}

inline Palette neonPalette()
{
    return derivedPalette ("Neon", juce::Colour (0xff0a0a0f), juce::Colour (0xff14141f),
                           juce::Colour (0xffff4fd8), juce::Colour (0xffeae6ff),
                           { juce::Colour (0xffff4fd8), juce::Colour (0xff4fe0ff),
                             juce::Colour (0xffb6ff4f), juce::Colour (0xff8f6bff),
                             juce::Colour (0xffffff6b), juce::Colour (0xff4fffb6),
                             juce::Colour (0xffff7f9f), juce::Colour (0xff9f8fcf) });
}

inline Palette monoPalette()
{
    return derivedPalette ("Mono", juce::Colour (0xff101112), juce::Colour (0xff1a1b1d),
                           juce::Colour (0xffd8d8d8), juce::Colour (0xffe7e7e7),
                           { juce::Colour (0xffcfcfcf), juce::Colour (0xffa8a8a8),
                             juce::Colour (0xff8f8f8f), juce::Colour (0xffe0e0e0),
                             juce::Colour (0xffb8b8b8), juce::Colour (0xff9a9a9a),
                             juce::Colour (0xffd0c8c0), juce::Colour (0xff7f7f7f) });
}

inline Palette glacierPalette()
{
    return derivedPalette ("Glacier", juce::Colour (0xff0d171c), juce::Colour (0xff14242c),
                           juce::Colour (0xff7fd7e8), juce::Colour (0xffdff0f5),
                           { juce::Colour (0xff7fd7e8), juce::Colour (0xff8fb8d6),
                             juce::Colour (0xffa8d6b0), juce::Colour (0xffa8a0d6),
                             juce::Colour (0xffd6cfa8), juce::Colour (0xff7fc9c4),
                             juce::Colour (0xffc9a8c4), juce::Colour (0xff8fa6ae) });
}

inline Palette crimsonPalette()
{
    return derivedPalette ("Crimson", juce::Colour (0xff150e10), juce::Colour (0xff221418),
                           juce::Colour (0xffe0576b), juce::Colour (0xfff2dfe2),
                           { juce::Colour (0xffe0576b), juce::Colour (0xffcf7f6f),
                             juce::Colour (0xffb98fa8), juce::Colour (0xffc9a86f),
                             juce::Colour (0xff8f9fc4), juce::Colour (0xffc97f8f),
                             juce::Colour (0xffa88fbf), juce::Colour (0xffb09a9a) });
}

/// Light palettes are not an afterthought: the timeline, browser and every
/// label read `text` / `textMuted`, so the same palette shape works once the
/// ink flips. The look-and-feel scheme follows the background brightness.
inline Palette paperPalette()
{
    return derivedPalette ("Paper", juce::Colour (0xfff2efe8), juce::Colour (0xfffbf8f1),
                           juce::Colour (0xffb4562a), juce::Colour (0xff2a2724),
                           { juce::Colour (0xffc97a4a), juce::Colour (0xff5f86a8),
                             juce::Colour (0xff6f8f62), juce::Colour (0xff8f7fa8),
                             juce::Colour (0xffb09a50), juce::Colour (0xff4f8f8a),
                             juce::Colour (0xffb0707f), juce::Colour (0xff8a7a66) });
}

inline Palette sandPalette()
{
    return derivedPalette ("Sand", juce::Colour (0xffefe6d6), juce::Colour (0xfff8f1e2),
                           juce::Colour (0xff8a6a3a), juce::Colour (0xff332b1f),
                           { juce::Colour (0xffa87f4f), juce::Colour (0xff6f8f9f),
                             juce::Colour (0xff7f9f6f), juce::Colour (0xff9f8fbf),
                             juce::Colour (0xffbfa050), juce::Colour (0xff5f9f96),
                             juce::Colour (0xffbf8f8f), juce::Colour (0xff8f7f6f) });
}

/// A palette built from the current theme plus three chosen colours. Track
/// colours and the play/record hues stay the base theme's, so a custom theme
/// still reads as the same DAW rather than a random clash.
inline Palette buildCustomPalette (const Palette& base, juce::Colour background,
                                   juce::Colour panelColour, juce::Colour accentColour)
{
    const bool light = background.getPerceivedBrightness() > 0.5f;
    const auto ink = light ? juce::Colour (0xff1b1917) : juce::Colour (0xffeef0f4);
    auto custom = derivedPalette ("Custom", background, panelColour, accentColour,
                                  ink, base.track);
    custom.playGreen = base.playGreen;
    custom.recRed = base.recRed;
    return custom;
}

inline const std::array<Palette, 16>& palettes()
{
    static const std::array<Palette, 16> all {
        carbonPalette(), slatePalette(), emberPalette(), nordPalette(),
        violetPalette(), mintPalette(), rosePalette(), oceanPalette(),
        forestPalette(), sunsetPalette(), neonPalette(), monoPalette(),
        glacierPalette(), crimsonPalette(), paperPalette(), sandPalette() };
    return all;
}

inline int paletteCount() { return (int) palettes().size(); }

inline int paletteIndexFor (juce::StringRef name)
{
    for (int i = 0; i < paletteCount(); ++i)
        if (juce::String (name).trim().equalsIgnoreCase (palettes()[(std::size_t) i].name))
            return i;

    return 0;
}

inline const char* paletteName (int index)
{
    const int count = paletteCount();
    return palettes()[(std::size_t) (((index % count) + count) % count)].name;
}

inline int currentPaletteIndex = 0;

/// Copies one palette into the globals every paint call reads.
inline void applyPalette (const Palette& p)
{
    backgroundTop = p.backgroundTop;
    backgroundBottom = p.backgroundBottom;
    panel = p.panel;
    panelBorder = p.panelBorder;
    accent = p.accent;
    accentBright = p.accentBright;
    controlFill = p.controlFill;
    playGreen = p.playGreen;
    recRed = p.recRed;
    text = p.text;
    // Secondary text at 70 % of the ink, not 50 %: small labels on a dark
    // panel have to stay readable (palettes keep their own value for
    // reference, the UI uses this one).
    textMuted = p.text.withAlpha (0.70f);
    gridLine = p.gridLine;
    gridLineMinor = p.gridLineMinor;

    for (std::size_t i = 0; i < p.track.size(); ++i)
        trackColours[i] = p.track[i];
}

/// Palette `index` by number, clamped into range.
inline void setPalette (int index)
{
    const int count = paletteCount();
    currentPaletteIndex = ((index % count) + count) % count;
    applyPalette (palettes()[(std::size_t) currentPaletteIndex]);
}

/// Colour of the track at `index`, cycling through the palette.
inline juce::Colour trackColour (int index)
{
    constexpr int count = (int) (sizeof (trackColours) / sizeof (trackColours[0]));
    return trackColours[((index % count) + count) % count];
}

/// Every call site asks for a size from the original compact layout; the UI
/// renders it this much larger so text reads like Live's at normal distance.
inline constexpr float fontScale = 1.15f;
inline constexpr float minFontHeight = 11.5f;

inline juce::Typeface::Ptr typeface (bool bold = false)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (
        PhreeM3Assets::ManropeRegular_ttf, PhreeM3Assets::ManropeRegular_ttfSize);
    static const auto boldFace = juce::Typeface::createSystemTypefaceFor (
        PhreeM3Assets::ManropeBold_ttf, PhreeM3Assets::ManropeBold_ttfSize);

    return bold ? boldFace : regular;
}

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (typeface (bold))
                           .withHeight (juce::jmax (minFontHeight, height * fontScale)));
}

/// UTF-8 text literal: `"BAR  ·  1"_u`. juce::String (const char*) reads
/// bytes as ASCII/Latin-1, which turns the UTF-8 middle dot into "·".
inline juce::String operator""_u (const char* utf8, std::size_t length)
{
    return juce::String::fromUTF8 (utf8, (int) length);
}

} // namespace phree::m3::theme

using phree::m3::theme::operator""_u;
