#include "M3LookAndFeel.h"

#include "M3Theme.h"

#include <cmath>

namespace phree::m3
{

namespace
{
    /// A filled rectangle with a 2 px radius: the only shape buttons use.
    constexpr float corner = 2.0f;

    juce::Colour dim (juce::Colour colour, bool enabled)
    {
        return enabled ? colour : colour.withMultipliedAlpha (0.45f);
    }
} // namespace

PhreeLookAndFeel::PhreeLookAndFeel()
{
    setDefaultSansSerifTypeface (theme::typeface());
}

// ---------------------------------------------------------------------------
// Type
// ---------------------------------------------------------------------------

juce::Font PhreeLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return theme::font (11.0f);
}

juce::Font PhreeLookAndFeel::getPopupMenuFont()
{
    return theme::font (11.5f);
}

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

void PhreeLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                             const juce::Colour& backgroundColour,
                                             bool shouldDrawButtonAsHighlighted,
                                             bool shouldDrawButtonAsDown)
{
    // A "phreeFlat" button is a text control: tabs and quiet header actions
    // paint no chrome of their own, the parent draws the underline or divider.
    if ((bool) button.getProperties().getWithDefault ("phreeFlat", false))
        return;

    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);

    // A button whose colour id was never set still has to look like a control,
    // not like a hole in the panel.
    auto fill = backgroundColour.isTransparent() ? theme::controlFill : backgroundColour;

    if (shouldDrawButtonAsDown)
        fill = fill.brighter (0.14f);
    else if (shouldDrawButtonAsHighlighted)
        fill = fill.brighter (0.07f);

    if (! button.isEnabled())
        fill = fill.withMultipliedAlpha (0.55f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, corner);

    // One hairline along the top: a key catches light, a wireframe does not.
    if (button.isEnabled() && fill.getPerceivedBrightness() < 0.6f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawHorizontalLine (1, bounds.getX() + 2.0f, bounds.getRight() - 2.0f);
    }
}

void PhreeLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                       bool, bool)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));

    auto colour = button.findColour (button.getToggleState()
                                         ? juce::TextButton::textColourOnId
                                         : juce::TextButton::textColourOffId);

    g.setColour (dim (colour, button.isEnabled()));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (4, 0),
                      juce::Justification::centred, 1, 0.85f);
}

juce::Font PhreeLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    // A flat tab is a label: it takes the UI size, not the size of the box.
    if ((bool) button.getProperties().getWithDefault ("phreeFlat", false))
        return theme::font (11.0f, button.getToggleState());

    return theme::font (juce::jmin (10.5f, (float) buttonHeight * 0.46f));
}

void PhreeLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                         bool shouldDrawButtonAsHighlighted,
                                         bool shouldDrawButtonAsDown)
{
    const float tickWidth = 14.0f;

    drawTickBox (g, button, 2.0f, ((float) button.getHeight() - tickWidth) * 0.5f,
                 tickWidth, tickWidth, button.getToggleState(), button.isEnabled(),
                 shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    g.setColour (dim (button.findColour (juce::ToggleButton::textColourId), button.isEnabled()));
    g.setFont (theme::font (10.5f));
    g.drawFittedText (button.getButtonText(),
                      button.getLocalBounds().withTrimmedLeft ((int) tickWidth + 8),
                      juce::Justification::centredLeft, 1);
}

void PhreeLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&,
                                    float x, float y, float w, float h,
                                    bool ticked, bool isEnabled,
                                    bool shouldDrawButtonAsHighlighted, bool)
{
    const juce::Rectangle<float> box (x, y, w, h);

    g.setColour (ticked ? theme::accent
                        : theme::controlFill.brighter (shouldDrawButtonAsHighlighted ? 0.12f : 0.0f));
    g.fillRoundedRectangle (box, corner);

    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (box.reduced (0.5f), corner, 1.0f);

    if (ticked)
    {
        g.setColour (juce::Colours::black.withAlpha (isEnabled ? 0.8f : 0.4f));
        auto tick = getTickShape (0.6f);
        g.fillPath (tick, tick.getTransformToScaleToFit (box.reduced (3.0f), true));
    }
}

// ---------------------------------------------------------------------------
// Combo boxes
// ---------------------------------------------------------------------------

void PhreeLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                     int, int, int, int, juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);

    auto fill = box.findColour (juce::ComboBox::backgroundColourId);

    if (isButtonDown)
        fill = fill.brighter (0.10f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, corner);

    g.setColour (dim (box.findColour (juce::ComboBox::outlineColourId), box.isEnabled())
                     .withMultipliedAlpha (0.9f));
    g.drawRoundedRectangle (bounds, corner, 1.0f);

    // A 7 px chevron instead of the stock 20 px arrow zone.
    const float cx = (float) width - 12.0f;
    const float cy = (float) height * 0.5f;

    juce::Path chevron;
    chevron.startNewSubPath (cx - 3.0f, cy - 1.5f);
    chevron.lineTo (cx, cy + 1.8f);
    chevron.lineTo (cx + 3.0f, cy - 1.5f);

    g.setColour (dim (box.findColour (juce::ComboBox::arrowColourId), box.isEnabled()));
    g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
}

void PhreeLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (7, 1, box.getWidth() - 26, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centredLeft);
}

// ---------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------

void PhreeLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const juce::Rectangle<float> bounds ((float) width, (float) height);

    g.fillAll (theme::panel);
    g.setColour (theme::panelBorder);
    g.drawRect (bounds, 1.0f);
}

void PhreeLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                                          bool isSeparator, bool isActive, bool isHighlighted,
                                          bool isTicked, bool hasSubMenu, const juce::String& text,
                                          const juce::String& shortcutKeyText,
                                          const juce::Drawable* icon,
                                          const juce::Colour* textColour)
{
    if (isSeparator)
    {
        auto line = area.reduced (8, 0);
        g.setColour (theme::panelBorder);
        g.fillRect (line.getX(), line.getCentreY(), line.getWidth(), 1);
        return;
    }

    auto row = area.reduced (3, 1);

    if (isHighlighted && isActive)
    {
        g.setColour (theme::accent.withAlpha (0.22f));
        g.fillRoundedRectangle (row.toFloat(), corner);
    }

    auto colour = textColour != nullptr ? *textColour : theme::text;

    if (! isActive)
        colour = colour.withMultipliedAlpha (0.45f);

    auto content = row.reduced (8, 0);

    // Tick column: a dot, not a check mark - it is quieter and reads at 24 px.
    if (isTicked)
    {
        g.setColour (isHighlighted ? theme::accentBright : theme::accent);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f)
                           .withCentre ({ (float) content.getX() + 2.0f,
                                          (float) content.getCentreY() }));
    }

    content.removeFromLeft (isTicked ? 12 : 0);

    if (hasSubMenu)
    {
        const float arrow = 4.0f;
        const float x = (float) content.getRight() - arrow - 2.0f;
        const float y = (float) content.getCentreY();

        juce::Path chevron;
        chevron.startNewSubPath (x, y - arrow);
        chevron.lineTo (x + arrow, y);
        chevron.lineTo (x, y + arrow);

        g.setColour (colour.withAlpha (0.7f));
        g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        content.removeFromRight (12);
    }

    g.setColour (colour);
    g.setFont (getPopupMenuFont());

    if (shortcutKeyText.isNotEmpty())
    {
        auto shortcut = content.removeFromRight (
            juce::GlyphArrangement::getStringWidthInt (theme::font (10.0f), shortcutKeyText) + 12);

        g.setColour (colour.withMultipliedAlpha (0.55f));
        g.setFont (theme::font (10.0f));
        g.drawText (shortcutKeyText, shortcut, juce::Justification::centredRight, true);

        g.setColour (colour);
        g.setFont (getPopupMenuFont());
    }

    if (icon != nullptr)
    {
        icon->drawWithin (g, content.removeFromLeft (row.getHeight()).toFloat(),
                          juce::RectanglePlacement::centred
                              | juce::RectanglePlacement::onlyReduceInSize, 1.0f);
    }

    g.drawFittedText (text, content, juce::Justification::centredLeft, 1);
}

void PhreeLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g,
                                                   const juce::Rectangle<int>& area,
                                                   const juce::String& sectionName)
{
    g.setColour (theme::textMuted);
    g.setFont (theme::font (9.5f, true));

    g.drawFittedText (sectionName, area.getX() + 11, area.getY(), area.getWidth() - 16,
                      area.getHeight() - 3, juce::Justification::bottomLeft, 1);
}

void PhreeLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator,
                                                  int standardMenuItemHeight, int& idealWidth,
                                                  int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 60;
        idealHeight = 9;
        return;
    }

    const auto font = getPopupMenuFont();

    idealWidth = juce::GlyphArrangement::getStringWidthInt (font, text) + 44;
    idealHeight = juce::jmax (24, standardMenuItemHeight);
}

// ---------------------------------------------------------------------------
// Scrollbars
// ---------------------------------------------------------------------------

int PhreeLookAndFeel::getDefaultScrollbarWidth()
{
    return 8;
}

bool PhreeLookAndFeel::areScrollbarButtonsVisible()
{
    return false;
}

void PhreeLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& scrollbar,
                                      int x, int y, int width, int height,
                                      bool isScrollbarVertical, int thumbStartPosition,
                                      int thumbSize, bool isMouseOver, bool isMouseDown)
{
    juce::Rectangle<int> thumb;

    if (isScrollbarVertical)
        thumb = { x, thumbStartPosition, width, thumbSize };
    else
        thumb = { thumbStartPosition, y, thumbSize, height };

    auto colour = scrollbar.findColour (juce::ScrollBar::thumbColourId);

    if (isMouseDown)
        colour = colour.brighter (0.35f);
    else if (isMouseOver)
        colour = colour.brighter (0.18f);

    g.setColour (colour);
    g.fillRoundedRectangle (thumb.reduced (2).toFloat(), 2.0f);
}

// ---------------------------------------------------------------------------
// Sliders
// ---------------------------------------------------------------------------

int PhreeLookAndFeel::getSliderThumbRadius (juce::Slider& slider)
{
    return juce::jmin (7, slider.isHorizontal() ? slider.getHeight() / 2
                                                : slider.getWidth() / 2);
}

void PhreeLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float minSliderPos, float maxSliderPos,
                                         juce::Slider::SliderStyle style, juce::Slider& slider)
{
    const bool horizontal = slider.isHorizontal();

    if (slider.isBar())
    {
        g.setColour (slider.findColour (juce::Slider::trackColourId));
        g.fillRect (horizontal
                        ? juce::Rectangle<float> ((float) x, (float) y, sliderPos - (float) x,
                                                  (float) height)
                        : juce::Rectangle<float> ((float) x, sliderPos, (float) width,
                                                  (float) (y + height) - sliderPos));
        return;
    }

    const bool twoVal = style == juce::Slider::SliderStyle::TwoValueVertical
                        || style == juce::Slider::SliderStyle::TwoValueHorizontal;

    constexpr float thickness = 4.0f;

    const auto track = horizontal
        ? juce::Rectangle<float> ((float) x, (float) y + (float) height * 0.5f - thickness * 0.5f,
                                  (float) width, thickness)
        : juce::Rectangle<float> ((float) x + (float) width * 0.5f - thickness * 0.5f, (float) y,
                                  thickness, (float) height);

    g.setColour (slider.findColour (juce::Slider::backgroundColourId));
    g.fillRoundedRectangle (track, 2.0f);

    const float from = horizontal ? track.getX() : track.getBottom();
    const float to = horizontal ? sliderPos : sliderPos;

    g.setColour (slider.findColour (juce::Slider::trackColourId));

    if (horizontal)
        g.fillRoundedRectangle (track.withLeft (juce::jmin (from, to))
                                     .withRight (juce::jmax (from, to)), 2.0f);
    else
        g.fillRoundedRectangle (track.withTop (juce::jmin (from, to))
                                     .withBottom (juce::jmax (from, to)), 2.0f);

    const float thumbLength = horizontal ? juce::jmin (16.0f, (float) height)
                                         : juce::jmin (16.0f, (float) width);
    const float thumbThickness = 7.0f;

    const auto thumbAt = [&] (float position)
    {
        return (horizontal
                    ? juce::Rectangle<float> (thumbThickness, thumbLength)
                          .withCentre ({ position, track.getCentreY() })
                    : juce::Rectangle<float> (thumbLength, thumbThickness)
                          .withCentre ({ track.getCentreX(), position }))
            .constrainedWithin (juce::Rectangle<float> ((float) x, (float) y,
                                                        (float) width, (float) height));
    };

    g.setColour (slider.findColour (juce::Slider::thumbColourId));
    g.fillRoundedRectangle (thumbAt (sliderPos), 2.0f);

    if (twoVal)
    {
        g.setColour (slider.findColour (juce::Slider::thumbColourId).withAlpha (0.7f));
        g.fillRoundedRectangle (thumbAt (minSliderPos), 2.0f);
        g.fillRoundedRectangle (thumbAt (maxSliderPos), 2.0f);
    }
}

void PhreeLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPosProportional, float rotaryStartAngle,
                                         float rotaryEndAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width,
                                                (float) height);
    const auto centre = bounds.getCentre();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 3.0f;

    if (radius <= 1.0f)
        return;

    const float angle = rotaryStartAngle
                        + juce::jlimit (0.0f, 1.0f, sliderPosProportional)
                              * (rotaryEndAngle - rotaryStartAngle);
    const float thickness = juce::jmax (2.5f, radius * 0.22f);

    juce::Path background;
    background.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                              rotaryStartAngle, rotaryEndAngle, true);

    // The unfilled arc has to be visible on the card body, otherwise a knob
    // reads as a floating slice of colour.
    g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId)
                     .brighter (0.16f));
    g.strokePath (background, juce::PathStrokeType (thickness, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                         rotaryStartAngle, angle, true);

    g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
    g.strokePath (value, juce::PathStrokeType (thickness, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // A pointer line from the middle out, like a knob with a marker.
    const juce::Point<float> tip (centre.x + radius * 0.82f * std::sin (angle),
                                  centre.y - radius * 0.82f * std::cos (angle));
    const juce::Point<float> base (centre.x + radius * 0.24f * std::sin (angle),
                                   centre.y - radius * 0.24f * std::cos (angle));

    g.setColour (slider.findColour (juce::Slider::thumbColourId));
    g.drawLine ({ base, tip }, juce::jmax (1.5f, thickness * 0.55f));
}

// ---------------------------------------------------------------------------
// Trees, text fields, tooltips
// ---------------------------------------------------------------------------

void PhreeLookAndFeel::drawTreeviewPlusMinusBox (juce::Graphics& g,
                                                 const juce::Rectangle<float>& area,
                                                 juce::Colour, bool isOpen, bool isMouseOver)
{
    // A 7 px triangle, no box: the browser's rows are already busy.
    const float size = 7.0f;
    const auto centre = area.getCentre();

    juce::Path triangle;

    if (isOpen)
    {
        triangle.addTriangle (centre.x - size * 0.5f, centre.y - size * 0.35f,
                              centre.x + size * 0.5f, centre.y - size * 0.35f,
                              centre.x, centre.y + size * 0.45f);
    }
    else
    {
        triangle.addTriangle (centre.x - size * 0.35f, centre.y - size * 0.5f,
                              centre.x - size * 0.35f, centre.y + size * 0.5f,
                              centre.x + size * 0.45f, centre.y);
    }

    g.setColour (isMouseOver ? theme::text : theme::textMuted);
    g.fillPath (triangle);
}

void PhreeLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height,
                                                 juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), corner);
}

void PhreeLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height,
                                              juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    const bool focused = editor.hasKeyboardFocus (true) && ! editor.isReadOnly();
    auto bounds = juce::Rectangle<float> ((float) width, (float) height).reduced (0.5f);

    g.setColour (focused ? editor.findColour (juce::TextEditor::focusedOutlineColourId)
                         : editor.findColour (juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (bounds, corner, focused ? 1.5f : 1.0f);
}

void PhreeLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text,
                                    int width, int height)
{
    const juce::Rectangle<float> bounds ((float) width, (float) height);

    g.setColour (theme::panel.brighter (0.10f));
    g.fillRoundedRectangle (bounds.reduced (0.5f), 3.0f);

    g.setColour (theme::panelBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.0f);

    juce::AttributedString attributed;
    attributed.append (text, theme::font (10.5f), theme::text);
    attributed.setJustification (juce::Justification::centredLeft);
    attributed.setWordWrap (juce::AttributedString::byWord);

    juce::TextLayout layout;
    layout.createLayout (attributed, (float) width - 12.0f);
    layout.draw (g, bounds.reduced (6.0f, 3.0f));
}

} // namespace phree::m3
