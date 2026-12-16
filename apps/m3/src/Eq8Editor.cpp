#include "Eq8Editor.h"

#include "M3Theme.h"

#include <Eq8Module.h>
#include <PhlyEqDsp.h>

#include <array>
#include <cmath>

namespace phree::m3
{

namespace
{
    // Display only: the EQ shapes below 20 kHz barely differ between 44.1 and
    // 192 kHz, and this component has no device rate of its own.
    constexpr double displayRate = 48000.0;
    constexpr float minHz = 20.0f;
    constexpr float maxHz = 20000.0f;
    constexpr float maxDb = 20.0f;

    constexpr int headerHeight = 52;
    constexpr int stripHeight = 112;
    constexpr int footerHeight = 22;
    constexpr int scaleWidth = 46;
    constexpr int graphBottomLabels = 20;

    constexpr int paramOn = (int) phly::core::Eq8Module::bandOn;
    constexpr int paramType = (int) phly::core::Eq8Module::bandType;
    constexpr int paramFreq = (int) phly::core::Eq8Module::bandFreq;
    constexpr int paramGain = (int) phly::core::Eq8Module::bandGain;
    constexpr int paramQ = (int) phly::core::Eq8Module::bandQ;

    juce::String typeName (int type)
    {
        switch (type)
        {
            case phly::core::Eq8Module::lowCut:    return TRANS ("Low cut");
            case phly::core::Eq8Module::lowShelf:  return TRANS ("Low shelf");
            case phly::core::Eq8Module::bell:      return TRANS ("Bell");
            case phly::core::Eq8Module::notch:     return TRANS ("Notch");
            case phly::core::Eq8Module::highShelf: return TRANS ("High shelf");
            case phly::core::Eq8Module::highCut:   return TRANS ("High cut");
            default:                               return TRANS ("Bell");
        }
    }

    juce::Colour bandColour (int band)
    {
        return theme::trackColour (band);
    }

    juce::String frequencyText (float hz)
    {
        // juce::String (value, 0) means "shortest form", not "no decimals",
        // so the whole-hertz case is rounded by hand.
        if (hz >= 1000.0f)
            return juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";

        if (hz >= 100.0f)
            return juce::String (juce::roundToInt (hz)) + " Hz";

        return juce::String (hz, 1) + " Hz";
    }

    juce::String gainText (float db)
    {
        return (db >= 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
    }
} // namespace

Eq8Editor::Eq8Editor()
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::NormalCursor);
    setSize (980, 560);
}

void Eq8Editor::setValues (const std::vector<float>& values)
{
    if (drag_ >= 0)
        return;   // the drag is ahead of the model; do not snap the handle back

    values_ = values;
    repaint();
}

void Eq8Editor::resized()
{
    repaint();
}

juce::Rectangle<int> Eq8Editor::graphArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (headerHeight);
    area.removeFromBottom (stripHeight + footerHeight);
    area.removeFromLeft (scaleWidth);
    area.removeFromRight (14);
    area.removeFromBottom (graphBottomLabels);
    return area.reduced (0, 10);
}

juce::Rectangle<int> Eq8Editor::stripArea() const
{
    auto area = getLocalBounds();
    area.removeFromBottom (footerHeight);
    return area.removeFromBottom (stripHeight).reduced (10, 6);
}

juce::Rectangle<int> Eq8Editor::cellArea (int band) const
{
    const auto area = stripArea();
    const auto width = juce::jmax (1, area.getWidth() / phly::core::Eq8Module::numBands);
    return { area.getX() + band * width, area.getY(), width, area.getHeight() };
}

juce::Point<float> Eq8Editor::pointFor (int band) const
{
    const auto area = graphArea().toFloat();
    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size())
        return area.getCentre();

    const float hz = juce::jlimit (minHz, maxHz, values_[i + 2]);
    const auto type = (int) std::lround (values_[i + 1]);
    const float gain = phly::core::Eq8Module::typeUsesGain (type)
                           ? juce::jlimit (-maxDb, maxDb, values_[i + 3])
                           : 0.0f;
    const float x = area.getX() + area.getWidth()
                                 * std::log (hz / minHz) / std::log (maxHz / minHz);
    const float y = area.getCentreY() - gain / (2.0f * maxDb) * area.getHeight();
    return { x, y };
}

int Eq8Editor::bandAt (juce::Point<float> position) const
{
    int best = -1;
    float bestDistance = 22.0f;

    for (int band = 0; band < phly::core::Eq8Module::numBands; ++band)
    {
        if ((std::size_t) (band * 5 + 4) >= values_.size())
            continue;

        const float distance = pointFor (band).getDistanceFrom (position);

        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = band;
        }
    }

    return best;
}

int Eq8Editor::cellAt (juce::Point<float> position) const
{
    if (! stripArea().toFloat().contains (position))
        return -1;

    for (int band = 0; band < phly::core::Eq8Module::numBands; ++band)
        if (cellArea (band).toFloat().contains (position))
            return band;

    return -1;
}

bool Eq8Editor::bandIsOn (int band) const
{
    const auto i = (std::size_t) band * 5;
    return i + 4 < values_.size() && values_[i] >= 0.5f;
}

void Eq8Editor::report (int param, float value, bool gestureEnd)
{
    if (onParam)
        onParam (param, value, gestureEnd);
}

void Eq8Editor::dragBandTo (int band, juce::Point<float> position)
{
    const auto area = graphArea().toFloat();
    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size())
        return;

    const auto x = juce::jlimit (0.0f, 1.0f, (position.x - area.getX()) / juce::jmax (1.0f, area.getWidth()));
    const auto hz = minHz * std::pow (maxHz / minHz, x);
    const auto y = juce::jlimit (-1.0f, 1.0f, (position.y - area.getCentreY()) / juce::jmax (1.0f, area.getHeight() / 2.0f));
    const auto gain = -y * maxDb;

    report (band * 5 + paramFreq, hz, false);
    values_[i + 2] = hz;

    // Cuts and notches have no gain; their handle only moves sideways.
    if (phly::core::Eq8Module::typeUsesGain ((int) std::lround (values_[i + 1])))
    {
        report (band * 5 + paramGain, gain, false);
        values_[i + 3] = gain;
    }

    repaint();
}

void Eq8Editor::setQ (int band, float q)
{
    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size())
        return;

    if (! bandIsOn (band))
    {
        values_[i] = 1.0f;
        report (band * 5 + paramOn, 1.0f, false);
    }

    const auto value = juce::jlimit (0.1f, 18.0f, q);
    values_[i + 4] = value;
    report (band * 5 + paramQ, value, true);
    repaint();
}

void Eq8Editor::setType (int band, int type)
{
    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size() || type < 0 || type >= phly::core::Eq8Module::numTypes)
        return;

    values_[i + 1] = (float) type;
    report (band * 5 + paramType, (float) type, true);
    repaint();
}

void Eq8Editor::showTypeMenu (int band, juce::Point<int> screenPosition)
{
    const auto i = (std::size_t) band * 5;

    if (band < 0 || i + 4 >= values_.size())
        return;

    const auto current = (int) std::lround (values_[i + 1]);




    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());

    for (int type = 0; type < phly::core::Eq8Module::numTypes; ++type)
        menu.addItem (type + 1, typeName (type), true, type == current);

    juce::Component::SafePointer<Eq8Editor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options()
                            .withTargetComponent (this)
                            .withTargetScreenArea ({ screenPosition.x, screenPosition.y, 1, 1 }),
                        [safe, band] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->setType (band, result - 1);
                        });
}

void Eq8Editor::toggleBand (int band)
{
    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size())
        return;

    values_[i] = bandIsOn (band) ? 0.0f : 1.0f;
    report (band * 5 + paramOn, values_[i], true);
    repaint();
}
void Eq8Editor::mouseDown (const juce::MouseEvent& event)
{
    const auto inGraph = graphArea().toFloat().contains (event.position);
    const auto band = inGraph ? bandAt (event.position) : cellAt (event.position);

    selected_ = band;
    hover_ = band;

    if (band < 0)
    {
        drag_ = -1;
        repaint();
        return;
    }

    if (event.mods.isPopupMenu())
    {
        drag_ = -1;
        showTypeMenu (band, event.getScreenPosition());
        repaint();
        return;
    }

    if (event.getNumberOfClicks() > 1)
    {
        toggleBand (band);
        drag_ = -1;
        repaint();
        return;
    }

    drag_ = inGraph ? band : -1;
    moved_ = false;
    repaint();
}

void Eq8Editor::mouseDrag (const juce::MouseEvent& event)
{
    if (drag_ < 0)
        return;

    // A drag on a disabled band turns it on first: the point is always a live
    // control, not a picture of one.
    if (! moved_)
    {
        moved_ = true;

        if (! bandIsOn (drag_))
        {
            values_[(std::size_t) drag_ * 5] = 1.0f;
            report (drag_ * 5 + paramOn, 1.0f, false);
        }
    }

    dragBandTo (drag_, event.position);
}

void Eq8Editor::mouseUp (const juce::MouseEvent&)
{
    if (drag_ < 0 || ! moved_)
    {
        drag_ = -1;
        return;
    }

    // One undo step for the whole gesture. The frequency carries the final
    // state, which already includes the gain the drag wrote.
    const auto i = (std::size_t) drag_ * 5;

    if (i + 4 < values_.size())
        report (drag_ * 5 + paramFreq, values_[i + 2], true);

    drag_ = -1;
    moved_ = false;
    repaint();
}

void Eq8Editor::mouseMove (const juce::MouseEvent& event)
{
    if (drag_ >= 0)
        return;

    const auto band = graphArea().toFloat().contains (event.position)
                        ? bandAt (event.position)
                        : cellAt (event.position);

    if (band != hover_)
    {
        hover_ = band;
        setMouseCursor (band >= 0 ? juce::MouseCursor::PointingHandCursor
                                  : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void Eq8Editor::mouseExit (const juce::MouseEvent&)
{
    if (hover_ != -1)
    {
        hover_ = -1;
        repaint();
    }
}

void Eq8Editor::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto band = graphArea().toFloat().contains (event.position)
                        ? bandAt (event.position)
                        : cellAt (event.position);

    if (band < 0)
        return;

    const auto i = (std::size_t) band * 5;

    if (i + 4 >= values_.size())
        return;

    selected_ = band;

    // Wheel up opens the bell (higher Q); one notch is ~1.25x.
    setQ (band, values_[i + 4] * std::pow (1.25f, wheel.deltaY * 4.0f));
}

void Eq8Editor::paint (juce::Graphics& g)
{
    g.fillAll (theme::backgroundTop);

    if (values_.size() < (std::size_t) phly::core::Eq8Module::outputParam + 1)
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (13.0f));
        g.drawText (TRANS ("EQ8 is not loaded"), getLocalBounds(), juce::Justification::centred);
        return;
    }

    using namespace phly::core;
    const auto area = graphArea();
    const auto bounds = area.toFloat();

    // ---- header: selected band, large and readable -------------------------
    {
        auto header = getLocalBounds().removeFromTop (headerHeight).reduced (14, 0);
        auto output = header.removeFromRight (200);

        g.setColour (theme::textMuted);
        g.setFont (theme::font (9.0f, true));
        g.drawText (TRANS ("Output gain"), output.removeFromTop (18), juce::Justification::centredRight);
        g.setColour (theme::text);
        g.setFont (theme::font (12.0f, true));
        g.drawText (gainText (values_[(std::size_t) Eq8Module::outputParam]),
                    output, juce::Justification::centredRight);

        if (selected_ < 0 || (std::size_t) (selected_ * 5 + 4) >= values_.size())
        {
            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (TRANS ("EQ Eight"), header.removeFromTop (26), juce::Justification::centredLeft);
            g.setColour (theme::textMuted);
            g.setFont (theme::font (10.0f));
            g.drawText (TRANS ("Click a band below, or drag a point on the curve."),
                        header, juce::Justification::centredLeft);
        }
        else
        {
            const auto i = (std::size_t) selected_ * 5;
            const auto type = juce::jlimit (0, 5, (int) std::lround (values_[i + 1]));

            auto line = header.removeFromTop (28);
            auto badge = line.removeFromLeft (26);
            g.setColour (bandColour (selected_));
            g.fillEllipse (badge.toFloat().withSizeKeepingCentre (20.0f, 20.0f));
            g.setColour (juce::Colours::black);
            g.setFont (theme::font (11.0f, true));
            g.drawText (juce::String (selected_ + 1),
                        badge.toFloat().withSizeKeepingCentre (20.0f, 20.0f),
                        juce::Justification::centred);

            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (juce::String (typeName (type)) + "   "
                            + frequencyText (values_[i + 2]),
                        line, juce::Justification::centredLeft);

            g.setColour (bandIsOn (selected_) ? theme::text : theme::textMuted);
            g.setFont (theme::font (11.0f));
            auto detail = header;
            detail.removeFromLeft (26);
            g.drawText ((Eq8Module::typeUsesGain (type) ? gainText (values_[i + 3]) + "   " : juce::String())
                            + "Q " + juce::String (values_[i + 4], 2)
                            + (bandIsOn (selected_) ? "" : "   " + TRANS ("Off")),
                        detail, juce::Justification::centredLeft);
        }
    }

    // ---- graph ------------------------------------------------------------
    g.setColour (juce::Colour (0xff0e0f12));
    g.fillRoundedRectangle (bounds, 3.0f);

    const auto hzToX = [&bounds] (float hz)
    {
        return bounds.getX() + bounds.getWidth()
                                   * std::log (hz / minHz) / std::log (maxHz / minHz);
    };

    const auto dbToY = [&bounds] (float db)
    {
        return bounds.getCentreY() - db / (2.0f * maxDb) * bounds.getHeight();
    };

    struct FreqLine { float hz; const char* text; };
    static const FreqLine freqLines[] {
        { 20.0f, "20" }, { 30.0f, "" }, { 50.0f, "50" }, { 100.0f, "100" },
        { 200.0f, "200" }, { 300.0f, "" }, { 500.0f, "500" }, { 1000.0f, "1k" },
        { 2000.0f, "2k" }, { 3000.0f, "" }, { 5000.0f, "5k" }, { 10000.0f, "10k" },
        { 20000.0f, "20k" }
    };

    for (const auto& line : freqLines)
    {
        const float x = hzToX (line.hz);
        const bool major = line.text[0] != '\0';
        g.setColour (theme::panelBorder.withAlpha (major ? 0.95f : 0.4f));
        g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());

        if (major)
        {
            g.setColour (theme::textMuted);
            g.setFont (theme::font (10.0f));
            g.drawText (line.text,
                        juce::Rectangle<float> (x - 20.0f, bounds.getBottom() + 3.0f, 40.0f, 14.0f),
                        juce::Justification::centred);
        }
    }

    for (float db = -18.0f; db <= 18.0f; db += 6.0f)
    {
        const float y = dbToY (db);
        g.setColour (db == 0.0f ? theme::panelBorder.brighter (0.35f)
                                : theme::panelBorder.withAlpha (0.55f));
        g.drawHorizontalLine ((int) y, bounds.getX(), bounds.getRight());

        g.setColour (db == 0.0f ? theme::text : theme::textMuted.withAlpha (0.8f));
        g.setFont (theme::font (10.0f));
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db),
                    juce::Rectangle<float> ((float) area.getX() - (float) scaleWidth + 4.0f,
                                            y - 7.0f, (float) scaleWidth - 12.0f, 14.0f),
                    juce::Justification::centredRight);
    }

    // ---- response: the same cascades the audio thread builds --------------
    std::array<phly::eq_dsp::Cascade, Eq8Module::numBands> cascades;
    std::array<bool, Eq8Module::numBands> active {};

    for (int band = 0; band < Eq8Module::numBands; ++band)
    {
        const auto i = (std::size_t) band * 5;

        if (values_[i] < 0.5f)
            continue;

        active[(std::size_t) band] = true;
        cascades[(std::size_t) band] = phly::eq_dsp::makeCascade (
            Eq8Module::shapeFor ((int) std::lround (values_[i + 1])),
            values_[i + 2], values_[i + 3], values_[i + 4], displayRate,
            (int) std::lround (values_[(std::size_t) Eq8Module::slopeParamIndex (band)]));
    }

    const auto outputGain = std::pow (10.0f, values_[(std::size_t) Eq8Module::outputParam] / 20.0f);
    juce::Path curve;

    for (int px = 0; px <= area.getWidth(); ++px)
    {
        const float x = (float) px / juce::jmax (1.0f, (float) area.getWidth() - 1.0f);
        const double hz = minHz * std::pow (maxHz / minHz, x);
        double magnitude = outputGain;

        for (int band = 0; band < Eq8Module::numBands; ++band)
            if (active[(std::size_t) band])
                magnitude *= phly::eq_dsp::magnitudeAt (cascades[(std::size_t) band], hz, displayRate);

        const auto db = juce::jlimit (-maxDb, maxDb,
                                      (float) (20.0 * std::log10 (juce::jmax (1.0e-6, magnitude))));
        const float y = dbToY (db);

        if (px == 0)
            curve.startNewSubPath ((float) area.getX(), y);
        else
            curve.lineTo ((float) area.getX() + (float) px, y);
    }

    auto filled = curve;
    filled.lineTo (bounds.getRight(), bounds.getCentreY());
    filled.lineTo (bounds.getX(), bounds.getCentreY());
    filled.closeSubPath();

    g.setGradientFill (juce::ColourGradient (theme::accent.withAlpha (0.24f), bounds.getCentreX(),
                                             bounds.getY(), theme::accent.withAlpha (0.02f),
                                             bounds.getCentreX(), bounds.getCentreY(), false));
    g.fillPath (filled);
    g.setColour (theme::accentBright);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // ---- band handles -----------------------------------------------------
    for (int band = 0; band < Eq8Module::numBands; ++band)
    {
        if ((std::size_t) (band * 5 + 4) >= values_.size())
            continue;

        const auto point = pointFor (band);
        const bool on = active[(std::size_t) band];
        const bool hot = band == selected_ || band == drag_ || band == hover_;
        const auto size = hot ? 24.0f : 20.0f;
        const auto disc = juce::Rectangle<float> (size, size).withCentre (point);

        if (hot && on)
        {
            g.setColour (bandColour (band).withAlpha (0.22f));
            g.fillEllipse (disc.expanded (5.0f));
        }

        if (on)
        {
            g.setColour (bandColour (band));
            g.fillEllipse (disc);
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.drawEllipse (disc, 1.5f);
            g.setColour (juce::Colours::black);
        }
        else
        {
            g.setColour (bandColour (band).withAlpha (0.55f));
            g.drawEllipse (disc, 1.8f);
            g.setColour (theme::textMuted);
        }

        g.setFont (theme::font (11.0f, true));
        g.drawText (juce::String (band + 1), disc, juce::Justification::centred);
    }

    // ---- band strip -------------------------------------------------------
    const auto strip = stripArea();
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRoundedRectangle (strip.toFloat(), 4.0f);

    for (int band = 0; band < Eq8Module::numBands; ++band)
    {
        const auto cell = cellArea (band);
        const auto i = (std::size_t) band * 5;

        if (i + 4 >= values_.size())
            continue;

        const bool on = bandIsOn (band);
        const bool chosen = band == selected_;

        if (chosen)
        {
            g.setColour (theme::accent.withAlpha (0.12f));
            g.fillRoundedRectangle (cell.toFloat().reduced (2.0f), 3.0f);
            g.setColour (theme::accent.withAlpha (0.55f));
            g.drawRoundedRectangle (cell.toFloat().reduced (2.0f), 3.0f, 1.0f);
        }

        // Hairline between cells, like a channel strip.
        if (band > 0)
        {
            g.setColour (theme::panelBorder.withAlpha (0.7f));
            g.drawVerticalLine (cell.getX(), (float) cell.getY() + 8.0f,
                                (float) cell.getBottom() - 8.0f);
        }

        auto content = cell.reduced (9, 7);
        auto top = content.removeFromTop (20);
        auto badge = top.removeFromLeft (18);

        g.setColour (on ? bandColour (band) : theme::panelBorder.brighter (0.25f));
        g.fillEllipse (badge.toFloat().withSizeKeepingCentre (15.0f, 15.0f));
        g.setColour (on ? juce::Colours::black : theme::textMuted);
        g.setFont (theme::font (9.0f, true));
        g.drawText (juce::String (band + 1),
                    badge.toFloat().withSizeKeepingCentre (15.0f, 15.0f),
                    juce::Justification::centred);

        g.setColour (on ? theme::text : theme::textMuted);
        g.setFont (theme::font (8.5f, true));
        g.drawText (typeName ((int) std::lround (values_[i + 1])),
                    top.reduced (3, 0), juce::Justification::centredLeft);

        g.setColour (on ? theme::playGreen : theme::textMuted.withAlpha (0.55f));
        g.setFont (theme::font (8.0f, true));
        g.drawText (on ? TRANS ("On") : TRANS ("Off"), top, juce::Justification::centredRight);

        g.setColour (on ? theme::text : theme::textMuted.withAlpha (0.75f));
        g.setFont (theme::font (12.5f, true));
        g.drawText (frequencyText (values_[i + 2]),
                    content.removeFromTop (19), juce::Justification::centredLeft);

        g.setColour (on ? theme::textMuted : theme::textMuted.withAlpha (0.55f));
        g.setFont (theme::font (9.5f));
        juce::String detail = "Q " + juce::String (values_[i + 4], 2);

        if (Eq8Module::typeUsesGain ((int) std::lround (values_[i + 1])))
            detail = gainText (values_[i + 3]) + "  ·  " + detail;

        g.drawText (detail, content.removeFromTop (15), juce::Justification::centredLeft);
    }

    // ---- footer -----------------------------------------------------------
    g.setColour (theme::textMuted);
    g.setFont (theme::font (10.0f));
    g.drawText (TRANS ("Drag: frequency / gain (a drag switches the band on)   |   wheel: Q   |   double-click: on / off   |   right-click: band type"),

                getLocalBounds().removeFromBottom (footerHeight).reduced (14, 0),
                juce::Justification::centredLeft);
}

} // namespace phree::m3
