#include "DeviceCard.h"

#include "M3Theme.h"

#include <Eq8Module.h>
#include <PhlyModule.h>

#include <cmath>

namespace phree::m3
{

namespace
{
    void styleChip (juce::TextButton& button, juce::Colour on)
    {
        button.setWantsKeyboardFocus (false);
        // Slightly above the title bar: a chip has to read as a control even
        // when it sits on the card's own header strip.
        button.setColour (juce::TextButton::buttonColourId, theme::controlFill.brighter (0.16f));
        button.setColour (juce::TextButton::buttonOnColourId, on);
        // A chip is an action, not a label: muted text made Edit / Preset /
        // Random read as disabled. The disabled state still dims it.
        button.setColour (juce::TextButton::textColourOffId, theme::text);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    }

    juce::String valueText (const phly::core::ParamDescriptor& param, float value)
    {
        if (param.displayValueFromValue)
        {
            auto text = param.displayValueFromValue (value);

            if (param.displayUnitFromValue)
                text += " " + param.displayUnitFromValue (value);

            return text;
        }

        if (param.textFromValue)
            return param.textFromValue (value);

        return juce::String (value, std::abs (value) < 10.0f ? 2 : 1)
             + (param.unitLabel.isNotEmpty() ? " " + param.unitLabel : juce::String());
    }

    // The curve is drawn at a fixed rate: the EQ shapes below 20 kHz barely
    // move between 44.1 and 192 kHz, and the card has no device rate of its
    // own. This is a display aid, not audio.
    constexpr double curveSampleRate = 48000.0;
    constexpr float curveMinHz = 20.0f;
    constexpr float curveMaxHz = 20000.0f;
    constexpr float curveMaxDb = 20.0f;

    juce::Colour bandColour (int band)
    {
        return theme::trackColours[(std::size_t) band % (sizeof (theme::trackColours) / sizeof (theme::trackColours[0]))];
    }
} // namespace

void DeviceCard::HeaderButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat();

    if (highlighted || down)
    {
        g.setColour (theme::text.withAlpha (down ? 0.14f : 0.07f));
        g.fillRoundedRectangle (bounds, 2.0f);
    }

    g.setColour (isEnabled() ? theme::text.withAlpha (0.85f)
                             : theme::textMuted.withAlpha (0.3f));

    const auto glyph = bounds.reduced (4.0f);
    const auto centre = glyph.getCentre();
    juce::Path path;

    if (glyph_ == Glyph::close)
    {
        const float radius = juce::jmin (glyph.getWidth(), glyph.getHeight()) * 0.5f;
        path.startNewSubPath (centre.x - radius, centre.y - radius);
        path.lineTo (centre.x + radius, centre.y + radius);
        path.startNewSubPath (centre.x + radius, centre.y - radius);
        path.lineTo (centre.x - radius, centre.y + radius);
    }
    else
    {
        const bool left = glyph_ == Glyph::previous;
        const float inner = glyph.getWidth() * 0.42f;

        path.startNewSubPath (left ? glyph.getRight() : glyph.getX(), glyph.getY());
        path.lineTo (left ? glyph.getX() + inner : glyph.getRight() - inner, centre.y);
        path.lineTo (left ? glyph.getRight() : glyph.getX(), glyph.getBottom());
    }

    g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

void DeviceCard::PowerButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    const float diameter = juce::jmin (bounds.getWidth(), bounds.getHeight());
    bounds = juce::Rectangle<float> (diameter, diameter).withCentre (bounds.getCentre());

    const bool on = getToggleState();
    const auto dot = juce::Rectangle<float> (diameter * 0.42f, diameter * 0.42f)
                         .withCentre (bounds.getCentre());

    g.setColour (on ? theme::accent : theme::textMuted.withAlpha (down ? 0.9f : 0.55f));
    g.drawEllipse (bounds.reduced (0.5f), 1.3f);

    if (on)
    {
        g.setColour (theme::accent);
        g.fillEllipse (dot);
    }
    else if (highlighted || down)
    {
        g.setColour (theme::textMuted.withAlpha (0.35f));
        g.fillEllipse (dot);
    }
}

namespace
{
    /// A rotary knob whose right-click is a request (show the parameter's
    /// automation), never the start of a drag that would move the value.
    struct CellKnob final : public juce::Slider
    {
        std::function<void()> onRightClick;

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu())
            {
                if (onRightClick != nullptr)
                    onRightClick();

                return;
            }

            juce::Slider::mouseDown (event);
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu())
                juce::Slider::mouseDrag (event);
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu())
                juce::Slider::mouseUp (event);
        }
    };
}

/// One parameter: a knob, a toggle or a selector, with its name and value.
struct DeviceCard::Cell final : public juce::Component
{
    Cell (DeviceCard& owner, int index, const phly::core::ParamDescriptor& descriptor)
        : card (owner), param (index), desc (descriptor)
    {
        // Sentence case, like a hardware legend: the label names the control,
        // the value under it is what the eye reads while turning.
        label.setText (desc.name, juce::dontSendNotification);
        label.setFont (theme::font (9.0f));
        label.setColour (juce::Label::textColourId, theme::textMuted);
        label.setJustificationType (juce::Justification::centred);
        label.setMinimumHorizontalScale (0.55f);   // long names squeeze, never cut
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);

        if (desc.kind == phly::core::ParamKind::Knob || stepped())
        {
            // Normalised 0..1 on the slider so the descriptor's skew applies;
            // a choice turns through its entries one step at a time, like a
            // hardware selector, and names the entry under the knob.
            knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);

            if (stepped())
            {
                knob.setRange (0.0, (double) juce::jmax (1, desc.choices.size() - 1), 1.0);
                knob.setDoubleClickReturnValue (true, (double) juce::roundToInt (desc.defaultValue));
                knob.setMouseDragSensitivity (juce::jmax (60, 24 * desc.choices.size()));
            }
            else
            {
                knob.setRange (0.0, 1.0);
                knob.setDoubleClickReturnValue (true, desc.range.convertTo0to1 (desc.defaultValue));
            }

            knob.setColour (juce::Slider::rotarySliderFillColourId, theme::accent);
            knob.setColour (juce::Slider::rotarySliderOutlineColourId, theme::panelBorder);
            knob.setColour (juce::Slider::thumbColourId, theme::text);
            knob.setWantsKeyboardFocus (false);
            knob.onValueChange = [this] { report (false); };
            knob.onDragEnd = [this] { report (true); };
            knob.onRightClick = [this]
            {
                if (card.onAutomate)
                    card.onAutomate (param);
            };
            addAndMakeVisible (knob);

            value.setFont (theme::font (10.5f));
            value.setColour (juce::Label::textColourId, theme::text);
            value.setJustificationType (juce::Justification::centred);
            value.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (value);
        }
        else if (desc.kind == phly::core::ParamKind::Toggle)
        {
            styleChip (toggle, theme::accent);
            toggle.setButtonText (TRANS ("Off"));
            toggle.setClickingTogglesState (true);
            toggle.onClick = [this]
            {
                toggle.setButtonText (toggle.getToggleState() ? TRANS ("On") : TRANS ("Off"));
                if (card.onParam)
                    card.onParam (param, toggle.getToggleState() ? 1.0f : 0.0f, true);
            };
            addAndMakeVisible (toggle);
        }
        else if (! stepped())
        {
            for (int i = 0; i < desc.choices.size(); ++i)
                choice.addItem (desc.choices[i], i + 1);

            choice.setColour (juce::ComboBox::backgroundColourId, theme::controlFill);
            choice.setColour (juce::ComboBox::textColourId, theme::text);
            choice.setColour (juce::ComboBox::outlineColourId, theme::panelBorder);
            choice.setWantsKeyboardFocus (false);
            choice.onChange = [this]
            {
                if (card.onParam && choice.getSelectedId() > 0)
                    card.onParam (param, (float) (choice.getSelectedId() - 1), true);
            };
            addAndMakeVisible (choice);
        }
    }

    /// A choice is drawn as a stepped knob (the card has no menus).
    [[nodiscard]] bool stepped() const noexcept
    {
        return desc.kind == phly::core::ParamKind::Selector && desc.choices.size() > 1;
    }

    void report (bool end)
    {
        if (stepped())
        {
            const int index = juce::roundToInt (knob.getValue());
            value.setText (desc.choices[index], juce::dontSendNotification);

            if (card.onParam && (end || index != lastIndex))
                card.onParam (param, (float) index, end);

            lastIndex = index;
            return;
        }

        const float plain = desc.range.convertFrom0to1 ((float) knob.getValue());
        value.setText (valueText (desc, plain), juce::dontSendNotification);

        if (card.onParam)
            card.onParam (param, plain, end);
    }

    void set (float plain)
    {
        if (stepped())
        {
            if (knob.isMouseButtonDown())
                return;

            const int index = juce::jlimit (0, desc.choices.size() - 1, (int) std::lround (plain));
            knob.setValue ((double) index, juce::dontSendNotification);
            value.setText (desc.choices[index], juce::dontSendNotification);
            lastIndex = index;
        }
        else if (desc.kind == phly::core::ParamKind::Knob)
        {
            if (knob.isMouseButtonDown())
                return;   // the user is turning it: the model follows, not the knob

            knob.setValue (desc.range.convertTo0to1 (plain), juce::dontSendNotification);
            value.setText (valueText (desc, plain), juce::dontSendNotification);
        }
        else if (desc.kind == phly::core::ParamKind::Toggle)
        {
            toggle.setToggleState (plain >= 0.5f, juce::dontSendNotification);
            toggle.setButtonText (plain >= 0.5f ? TRANS ("On") : TRANS ("Off"));
        }
        else
        {
            choice.setSelectedId ((int) std::lround (plain) + 1, juce::dontSendNotification);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (2, 0);
        label.setBounds (area.removeFromTop (12));

        // Value line reserved for every kind, so a selector or switch sits
        // on the same centre line as the knobs beside it.
        auto valueRow = area.removeFromBottom (13);

        if (desc.kind == phly::core::ParamKind::Knob || stepped())
        {
            value.setBounds (valueRow);
            knob.setBounds (area.withSizeKeepingCentre (std::min (area.getWidth(), area.getHeight()),
                                                        area.getHeight()));
        }
        else
        {
            const auto row = area.withSizeKeepingCentre (area.getWidth(), 18);
            toggle.setBounds (row);
            choice.setBounds (row);
        }
    }

    DeviceCard& card;
    int param;
    const phly::core::ParamDescriptor& desc;
    juce::Label label, value;
    CellKnob knob;
    juce::TextButton toggle;
    juce::ComboBox choice;
    int lastIndex = -1;
};

DeviceCard::DeviceCard (juce::String name, const phly::core::ModuleType* type, bool plugin,
                        bool bypass, bool canMoveLeft, bool canMoveRight)
    : name_ (std::move (name)), type_ (type), plugin_ (plugin), bypass_ (bypass)
{
    eqCurve_ = type_ != nullptr && type_->typeId == "eq8";

    power_.setToggleState (! bypass, juce::dontSendNotification);
    power_.setTooltip (bypass ? TRANS ("Device off (bypassed): click to turn on") : TRANS ("Device on: click to bypass"));

    power_.onClick = [this] { if (onBypass) onBypass(); };
    addAndMakeVisible (power_);

    title_.setText (name_, juce::dontSendNotification);
    title_.setFont (theme::font (11.0f, true));
    title_.setMinimumHorizontalScale (0.85f);   // a little squeeze before a very long name ends in "..."
    title_.setColour (juce::Label::textColourId, bypass ? theme::textMuted : theme::text);
    title_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (title_);

    styleChip (edit_, theme::accent);

    canMoveLeft_ = canMoveLeft;
    canMoveRight_ = canMoveRight;
    left_.setEnabled (canMoveLeft);
    right_.setEnabled (canMoveRight);
    left_.setTooltip (TRANS ("Move left in the chain"));
    right_.setTooltip (TRANS ("Move right in the chain"));
    remove_.setTooltip (TRANS ("Remove the device"));
    edit_.setTooltip (TRANS ("Open the plugin window"));
    left_.onClick = [this] { if (onLeft) onLeft(); };
    right_.onClick = [this] { if (onRight) onRight(); };
    remove_.onClick = [this] { if (onRemove) onRemove(); };
    edit_.onClick = [this] { if (onEdit) onEdit(); };

    for (auto* button : { &left_, &right_, &remove_ })
        addAndMakeVisible (*button);

    addAndMakeVisible (edit_);
    edit_.setVisible (plugin_ || eqCurve_);
    edit_.setTooltip (eqCurve_ ? TRANS ("Open the EQ8 editor") : TRANS ("Open the plugin window"));

    styleChip (ir_, theme::accent);
    styleChip (irClear_, theme::controlFill);
    ir_.setTooltip (TRANS ("Load a WAV/AIFF/FLAC impulse response (one undo)"));
    irClear_.setTooltip (TRANS ("Go back to the built-in Studio Room impulse (one undo)"));
    ir_.onClick = [this] { if (onLoadIr) onLoadIr(); };
    irClear_.onClick = [this] { if (onClearIr) onClearIr(); };
    addChildComponent (ir_);
    addChildComponent (irClear_);

    if (type_ != nullptr)
        for (int i = 0; i < (int) type_->params.size(); ++i)
        {
            auto cell = std::make_unique<Cell> (*this, i, type_->params[(std::size_t) i]);
            cell->setAlpha (bypass ? 0.45f : 1.0f);

            // An EQ8 card is a compact strip: the curve and an EDIT button.
            // The grid of 41 knobs would be 2.5k px wide and unusable; the
            // large editor is where that device is driven (ADR 0066).
            if (! eqCurve_)
                addAndMakeVisible (*cell);

            cells_.push_back (std::move (cell));
        }

    addMouseListener (&selectListener_, true);
}

DeviceCard::~DeviceCard()
{
    removeMouseListener (&selectListener_);
}

void DeviceCard::setSelected (bool selected)
{
    if (selected_ == selected)
        return;

    selected_ = selected;
    repaint();
}

void DeviceCard::showPresetButtons()
{
    presetButtons_ = true;
    styleChip (preset_, theme::accent);
    styleChip (random_, theme::accent);
    preset_.setTooltip (TRANS ("Factory presets, random preset, vary"));
    random_.setTooltip (TRANS ("A new random sound (CTRL+Z undoes it)"));
    styleChip (arp_, theme::accent);
    arp_.setTooltip (TRANS ("Show the arpeggiator and step sequencer (click again for the sound)"));
    preset_.onClick = [this] { if (onPresetMenu) onPresetMenu(); };
    random_.onClick = [this] { if (onRandom) onRandom(); };
    arp_.onClick = [this]
    {
        arpPage_ = ! arpPage_;
        applyArpPage();
        if (onArpPage)
            onArpPage (arpPage_);
    };
    addAndMakeVisible (preset_);
    addAndMakeVisible (random_);
    addAndMakeVisible (arp_);
    arpButton_ = true;

    // On an instrument card the arrows browse presets instead of moving
    // the card (the instrument is always first in the chain).
    left_.setEnabled (true);
    right_.setEnabled (true);
    left_.setTooltip (TRANS ("Previous preset"));
    right_.setTooltip (TRANS ("Next preset"));
    left_.onClick = [this] { if (onPresetStep) onPresetStep (-1); };
    right_.onClick = [this] { if (onPresetStep) onPresetStep (1); };
    resized();
}

void DeviceCard::showArpPage (int arpFrom, int stepsFrom, bool open)
{
    const int count = (int) cells_.size();

    if (arpFrom <= 0 || arpFrom > stepsFrom || stepsFrom > count)
        return;

    arpFrom_ = arpFrom;
    stepsFrom_ = stepsFrom;
    arpPage_ = open;

    // A step column is narrow: its number names it, the switch needs no label.
    for (int i = stepsFrom_; i < count; ++i)
    {
        const int step = (i - stepsFrom_) / 2 + 1;
        cells_[(std::size_t) i]->label.setText ((i - stepsFrom_) % 2 == 0 ? juce::String (step) : juce::String(),
                                                juce::dontSendNotification);
    }

    applyArpPage();
}

void DeviceCard::showStepsPage (int settingsFrom, int stepsFrom, bool open)
{
    stepsChip_ = true;

    // The card already has a Preset chip; this one switches the body between
    // the settings and the 16 note / on columns.
    styleChip (arp_, theme::accent);
    arp_.setButtonText (TRANS ("STEPS"));
    arp_.setTooltip (TRANS ("Show or hide the 4x16 step sequencer"));
    arp_.onClick = [this]
    {
        arpPage_ = ! arpPage_;
        applyArpPage();
        if (onArpPage)
            onArpPage (arpPage_);
    };

    if (! arpButton_)
    {
        addAndMakeVisible (arp_);
        arpButton_ = true;
    }

    showArpPage (settingsFrom, stepsFrom, open);
    resized();
}

void DeviceCard::applyArpPage()
{
    arp_.setToggleState (arpPage_, juce::dontSendNotification);

    for (int i = 0; i < (int) cells_.size(); ++i)
        cells_[(std::size_t) i]->setVisible ((i >= arpFrom_) == arpPage_);

    resized();
}

int DeviceCard::arpPageWidth (int rows) const
{
    const int settings = stepsFrom_ - arpFrom_;
    const int steps = ((int) cells_.size() - stepsFrom_ + 1) / 2;
    return ((settings + rows - 1) / rows) * cellWidth + 8 + steps * stepWidth;
}

void DeviceCard::showRandomButton (juce::String tooltip)
{
    randomOnly_ = true;
    styleChip (random_, theme::accent);
    random_.setTooltip (tooltip.isNotEmpty()
                            ? tooltip
                            : TRANS ("Random settings; output and mix stay (CTRL+Z undoes it)"));
    random_.onClick = [this] { if (onRandom) onRandom(); };
    addAndMakeVisible (random_);
    resized();
}

void DeviceCard::showPresetArrows()
{
    // The arrows browse the bank; SHIFT keeps the chain move the card had
    // before, so the device can still be reordered from its own card.
    left_.setEnabled (true);
    right_.setEnabled (true);
    left_.setTooltip (TRANS ("Previous preset (SHIFT: move left in the chain)"));
    right_.setTooltip (TRANS ("Next preset (SHIFT: move right in the chain)"));

    // juce::Button calls clicked (modifiers) and then the plain onClick, so the
    // chain-move handler installed by the constructor has to go: with both
    // wired a single arrow click steps the bank and moves the card at once.
    left_.onClick = nullptr;
    right_.onClick = nullptr;

    left_.onClickWithModifiers = [this] (const juce::ModifierKeys& modifiers)
    {
        if (modifiers.isShiftDown())
        {
            if (canMoveLeft_ && onLeft)
                onLeft();
        }
        else if (onPresetStep)
        {
            onPresetStep (-1);
        }
    };

    right_.onClickWithModifiers = [this] (const juce::ModifierKeys& modifiers)
    {
        if (modifiers.isShiftDown())
        {
            if (canMoveRight_ && onRight)
                onRight();
        }
        else if (onPresetStep)
        {
            onPresetStep (1);
        }
    };
}

void DeviceCard::showPresetButton()
{
    presetOnly_ = true;
    styleChip (preset_, theme::accent);
    preset_.setTooltip (TRANS ("Factory presets for this effect"));
    preset_.onClick = [this] { if (onPresetMenu) onPresetMenu(); };
    addAndMakeVisible (preset_);
    resized();
}

void DeviceCard::showPresetStep()
{
    presetOnly_ = true;
    styleChip (preset_, theme::accent);
    preset_.setTooltip (TRANS ("Factory presets; the arrows step through them"));
    preset_.onClick = [this] { if (onPresetMenu) onPresetMenu(); };
    addAndMakeVisible (preset_);

    // No randomiser here, so the arrows browse the bank on their own.
    left_.setEnabled (true);
    right_.setEnabled (true);
    left_.setTooltip (TRANS ("Previous preset"));
    right_.setTooltip (TRANS ("Next preset"));
    left_.onClick = [this] { if (onPresetStep) onPresetStep (-1); };
    right_.onClick = [this] { if (onPresetStep) onPresetStep (1); };
    resized();
}

void DeviceCard::showIrButtons (bool canClear)
{
    irButtons_ = true;
    ir_.setVisible (true);
    irClear_.setVisible (true);
    irClear_.setEnabled (canClear);
    resized();
}

void DeviceCard::setWaveform (std::vector<float> peaks, float start, float end,
                              float loopStart, float loopEnd)
{
    loopStart_ = loopStart;
    loopEnd_ = loopEnd;
    const bool firstTime = ! instrumentCard_;
    instrumentCard_ = true;
    peaks_ = std::move (peaks);
    waveStart_ = start;
    waveEnd_ = end;

    if (firstTime)
    {
        power_.setVisible (false);

        for (auto* b : { &left_, &right_, &remove_ })
            b->setVisible (false);

        resized();
    }

    repaint();
}

juce::Rectangle<int> DeviceCard::waveformArea() const
{
    if (! instrumentCard_)
        return {};

    return getLocalBounds().reduced (6, 0).withTrimmedTop (titleHeight + 4).withHeight (waveformHeight);
}

int DeviceCard::preferredBodyHeight() const
{
    const int footer = irButtons_ ? 28 : 0;

    if (eqCurve_)
        return curveHeight + 70 + footer;

    if (cells_.empty())
        return 90 + footer;   // plugin card: the EDIT button

    const int rows = std::min (maxRows, (int) cells_.size());
    return rows * cellHeight + 12 + footer
         + (instrumentCard_ ? waveformHeight + 10 : 0);
}

int DeviceCard::widthFor (int bodyHeight) const
{
    // A narrow body (four knobs) left the name no room next to the chips
    // and arrows: the title got zero width and the device had no name.
    return std::max (bodyWidthFor (bodyHeight), titleWidth());
}

int DeviceCard::titleWidth() const
{
    // The same steps resized() takes off the title row.
    int buttons = 8 + 14 + 6 + 18 + 2 + 16 + 2 + 16 + 4;

    if (eqCurve_)
        buttons += 40 + 4;

    if (presetOnly_)
        buttons += 4 + 56 + 6;

    if (stepsChip_)
        buttons += 4 + 56 + 6;

    if (randomOnly_)
        buttons += 56 + 6;

    if (presetButtons_)
        buttons += 4 + 56 + 4 + 56 + 4 + 56 + 6;

    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText (theme::font (11.0f, true), name_, 0.0f, 0.0f);
    // The label draws inside its own border (5 px each side by default):
    // leaving the text only its glyph width cut "Delay" to "Del...".
    const int text = (int) std::ceil (glyphs.getBoundingBox (0, -1, true).getWidth())
                   + title_.getBorderSize().getLeftAndRight() + 2;

    return buttons + std::min (text, maxTitleText);
}

int DeviceCard::bodyWidthFor (int bodyHeight) const
{
    if (cells_.empty())
        return 150;

    if (instrumentCard_)
    {
        const int rows = std::clamp ((bodyHeight - waveformHeight - 10) / cellHeight, 1, maxRows);
        const int columns = ((int) cells_.size() + rows - 1) / rows;
        return std::max (360, columns * cellWidth + 12);
    }

    if (eqCurve_)
        return 460;   // compact strip: curve + EDIT
    const int rows = std::clamp ((bodyHeight - 6) / cellHeight, 1, maxRows);

    // Both pages fit the same width, so switching does not move the chain.
    if (arpFrom_ > 0)
        return std::max ({ 150, ((arpFrom_ + rows - 1) / rows) * cellWidth + 12, arpPageWidth (rows) + 12 });

    const int columns = ((int) cells_.size() + rows - 1) / rows;
    return std::max (150, columns * cellWidth + 12);
}

void DeviceCard::setValues (const std::vector<float>& values)
{
    for (std::size_t i = 0; i < cells_.size() && i < values.size(); ++i)
        cells_[i]->set (values[i]);

    if (eqCurve_)
    {
        values_ = values;
        repaint (curveArea());
    }
}

void DeviceCard::setBypass (bool bypass)
{
    if (bypass == bypass_)
        return;

    bypass_ = bypass;
    power_.setToggleState (! bypass, juce::dontSendNotification);
    power_.setTooltip (bypass ? TRANS ("Device off (bypassed): click to turn on") : TRANS ("Device on: click to bypass"));

    title_.setColour (juce::Label::textColourId, bypass ? theme::textMuted : theme::text);

    for (auto& cell : cells_)
        cell->setAlpha (bypass ? 0.45f : 1.0f);

    repaint();
}

void DeviceCard::setTitleTooltip (const juce::String& text)
{
    title_.setTooltip (text);
}

juce::Rectangle<int> DeviceCard::curveArea() const
{
    if (! eqCurve_)
        return {};

    // The card body is all curve: the EQ8 grid lives in the large editor.
    return getLocalBounds().reduced (6, 0).withTrimmedTop (titleHeight + 4)
                            .withTrimmedBottom (6);
}

juce::Point<float> DeviceCard::bandPoint (int band) const
{
    const auto area = curveArea().toFloat();
    const auto index = (std::size_t) band;

    if (index * 5 + 4 >= values_.size())
        return area.getCentre();

    const float hz = juce::jlimit (curveMinHz, curveMaxHz, values_[index * 5 + 2]);
    const auto type = (int) std::lround (values_[index * 5 + 1]);
    const float gain = phly::core::Eq8Module::typeUsesGain (type) ? values_[index * 5 + 3] : 0.0f;
    const float x = area.getX() + area.getWidth()
                                 * std::log (hz / curveMinHz) / std::log (curveMaxHz / curveMinHz);
    const float y = area.getCentreY() - juce::jlimit (-curveMaxDb, curveMaxDb, gain)
                                            / (2.0f * curveMaxDb) * area.getHeight();
    return { x, y };
}

int DeviceCard::bandAt (juce::Point<float> position) const
{
    int best = -1;
    float bestDistance = 18.0f;

    for (int band = 0; band < phly::core::Eq8Module::numBands; ++band)
    {
        const auto index = (std::size_t) band;

        if (index * 5 + 4 >= values_.size())
            continue;

        const float distance = bandPoint (band).getDistanceFrom (position);

        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = band;
        }
    }

    return best;
}

void DeviceCard::dragBandTo (int band, juce::Point<float> position)
{
    const auto area = curveArea().toFloat();
    const auto index = std::size_t { (std::size_t) band * 5 };

    if (index + 4 >= values_.size() || ! onParam)
        return;

    const auto x = juce::jlimit (0.0f, 1.0f, (position.x - area.getX()) / juce::jmax (1.0f, area.getWidth()));
    const auto hz = curveMinHz * std::pow (curveMaxHz / curveMinHz, x);
    const auto y = juce::jlimit (-1.0f, 1.0f, (position.y - area.getCentreY()) / juce::jmax (1.0f, area.getHeight() / 2.0f));
    const auto gain = -y * curveMaxDb;

    // A drag on a disabled band switches it on first: the mini curve is a
    // control, not a picture of one.
    if (values_[index] < 0.5f)
    {
        onParam (band * 5 + (int) phly::core::Eq8Module::bandOn, 1.0f, false);
        values_[index] = 1.0f;
    }

    onParam (band * 5 + (int) phly::core::Eq8Module::bandFreq, hz, false);
    values_[index + 2] = hz;

    // Cut and notch bands have no gain; their handle still moves in frequency.
    if (phly::core::Eq8Module::typeUsesGain ((int) std::lround (values_[index + 1])))
    {
        onParam (band * 5 + (int) phly::core::Eq8Module::bandGain, gain, false);
        values_[index + 3] = gain;
    }

    repaint (curveArea());
}

void DeviceCard::mouseDown (const juce::MouseEvent& event)
{
    if (! eqCurve_ || ! curveArea().contains (event.getPosition()))
        return;

    dragBand_ = bandAt (event.position);
}

void DeviceCard::mouseDrag (const juce::MouseEvent& event)
{
    if (dragBand_ < 0)
        return;

    dragBandTo (dragBand_, event.position);
}

void DeviceCard::mouseUp (const juce::MouseEvent&)
{
    if (dragBand_ < 0)
        return;

    // One undo step for the gesture: the frequency parameter carries the
    // final state, which already includes the gain the drag wrote (ADR 0066).
    if (onParam)
        onParam (dragBand_ * 5 + (int) phly::core::Eq8Module::bandFreq,
                 values_[(std::size_t) dragBand_ * 5 + 2], true);

    dragBand_ = -1;
}

void DeviceCard::paintEqCurve (juce::Graphics& g)
{
    const auto area = curveArea();

    if (area.isEmpty() || values_.size() < (std::size_t) phly::core::Eq8Module::outputParam + 1)
        return;

    using namespace phly::core;
    const auto bounds = area.toFloat();

    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillRoundedRectangle (bounds, 2.0f);

    // Frequency grid: 100 Hz, 1 kHz, 10 kHz.
    const auto hzToX = [&bounds] (float hz)
    {
        return bounds.getX() + bounds.getWidth()
                                   * std::log (hz / curveMinHz) / std::log (curveMaxHz / curveMinHz);
    };

    for (const float hz : { 100.0f, 1000.0f, 10000.0f })
    {
        const float x = hzToX (hz);
        g.setColour (theme::panelBorder.withAlpha (0.8f));
        g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
    }

    // dB grid: -12, 0, +12.
    for (const float db : { -12.0f, 0.0f, 12.0f })
    {
        const float y = bounds.getCentreY() - db / (2.0f * curveMaxDb) * bounds.getHeight();
        g.setColour (db == 0.0f ? theme::panelBorder : theme::panelBorder.withAlpha (0.5f));
        g.drawHorizontalLine ((int) y, bounds.getX(), bounds.getRight());
    }

    // Magnitude response: the same coefficient maths the audio path uses, so
    // the drawn curve is the filter, not an approximation of it.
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
            values_[i + 2], values_[i + 3], values_[i + 4], curveSampleRate,
            (int) std::lround (values_[(std::size_t) Eq8Module::slopeParamIndex (band)]));
    }

    const auto outputGain = std::pow (10.0f, values_[(std::size_t) Eq8Module::outputParam] / 20.0f);

    juce::Path curve;

    for (int px = 0; px <= area.getWidth(); ++px)
    {
        const float x = (float) px / juce::jmax (1.0f, (float) area.getWidth() - 1.0f);
        const double hz = curveMinHz * std::pow (curveMaxHz / curveMinHz, x);
        double magnitude = outputGain;

        for (int band = 0; band < Eq8Module::numBands; ++band)
            if (active[(std::size_t) band])
                magnitude *= phly::eq_dsp::magnitudeAt (cascades[(std::size_t) band], hz, curveSampleRate);

        const auto db = juce::jlimit (-curveMaxDb, curveMaxDb,
                                      (float) (20.0 * std::log10 (juce::jmax (1.0e-6, magnitude))));
        const float y = bounds.getCentreY() - db / (2.0f * curveMaxDb) * bounds.getHeight();

        if (px == 0)
            curve.startNewSubPath ((float) area.getX(), y);
        else
            curve.lineTo ((float) area.getX() + (float) px, y);
    }

    auto filled = curve;
    filled.lineTo (bounds.getRight(), bounds.getCentreY());
    filled.lineTo (bounds.getX(), bounds.getCentreY());
    filled.closeSubPath();

    g.setColour (theme::accent.withAlpha (0.14f));
    g.fillPath (filled);
    g.setColour (theme::accentBright);
    g.strokePath (curve, juce::PathStrokeType (1.6f));

    // Axis labels last: the curve fill must not dim them, and a 14 px box
    // keeps the 11.5 px font from being clipped at the bottom edge.
    g.setColour (theme::textMuted);
    g.setFont (theme::font (8.0f));

    for (const float hz : { 100.0f, 1000.0f, 10000.0f })
    {
        const float x = hzToX (hz);
        g.drawText (hz >= 1000.0f ? juce::String (hz / 1000.0f, 0) + "k" : juce::String (hz, 0),
                    juce::Rectangle<float> (x - 16.0f, bounds.getBottom() - 16.0f, 32.0f, 14.0f),
                    juce::Justification::centred);
    }

    // Band handles: every band is a live handle, hollow when the band is off.
    for (int band = 0; band < Eq8Module::numBands; ++band)
    {
        const auto point = bandPoint (band);
        const auto disc = juce::Rectangle<float> (13.0f, 13.0f).withCentre (point);
        const bool on = active[(std::size_t) band];

        if (on)
        {
            g.setColour (bandColour (band));
            g.fillEllipse (disc);
            g.setColour (theme::backgroundTop);
            g.drawEllipse (disc, 2.0f);
        }
        else
        {
            g.setColour (bandColour (band).withAlpha (0.5f));
            g.drawEllipse (disc, 1.5f);
        }

        g.setColour (on ? theme::backgroundTop : theme::textMuted);
        g.setFont (theme::font (8.0f, true));
        g.drawText (juce::String (band + 1), disc, juce::Justification::centred);
    }
}

void DeviceCard::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);

    // A device is a flat block with a header strip, not a card with an accent
    // outline: the chain reads as one rack, not a row of boxes.
    g.setColour (theme::panel.brighter (bypass_ ? 0.02f : 0.05f));
    g.fillRoundedRectangle (bounds, 2.0f);

    g.setColour (theme::controlFill.withAlpha (bypass_ ? 0.35f : 0.75f));
    g.fillRect (bounds.withHeight ((float) titleHeight));

    g.setColour (theme::panelBorder);
    g.drawHorizontalLine (titleHeight - 1, bounds.getX() + 1.0f, bounds.getRight() - 1.0f);
    g.drawRoundedRectangle (bounds, 2.0f, 1.0f);

    if (selected_)
    {
        g.setColour (theme::accent);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 2.0f, 1.5f);
    }

    if (eqCurve_)
        paintEqCurve (g);

    if (const auto wave = waveformArea(); ! wave.isEmpty())
    {
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRoundedRectangle (wave.toFloat(), 2.0f);

        const float x1 = (float) wave.getX() + waveStart_ * (float) wave.getWidth();
        const float x2 = (float) wave.getX() + waveEnd_ * (float) wave.getWidth();
        g.setColour (theme::accent.withAlpha (0.12f));
        g.fillRect (x1, (float) wave.getY(), x2 - x1, (float) wave.getHeight());

        const float mid = (float) wave.getCentreY();
        const float half = (float) wave.getHeight() * 0.45f;

        for (std::size_t i = 0; i < peaks_.size(); ++i)
        {
            const float x = (float) wave.getX() + (float) i * (float) wave.getWidth() / (float) peaks_.size();
            const bool inside = x >= x1 && x <= x2;
            g.setColour (inside ? theme::accentBright : theme::textMuted.withAlpha (0.4f));
            const float h = std::max (0.5f, peaks_[i] * half);
            g.drawVerticalLine ((int) x, mid - h, mid + h);
        }

        g.setColour (theme::accent);
        g.drawVerticalLine ((int) x1, (float) wave.getY(), (float) wave.getBottom());
        g.drawVerticalLine ((int) x2, (float) wave.getY(), (float) wave.getBottom());

        if (loopStart_ >= 0.0f && loopEnd_ > loopStart_)
        {
            // Loop brace along the bottom of the strip.
            const float l1 = (float) wave.getX() + loopStart_ * (float) wave.getWidth();
            const float l2 = (float) wave.getX() + loopEnd_ * (float) wave.getWidth();
            g.setColour (theme::playGreen);
            g.fillRect (l1, (float) wave.getBottom() - 5.0f, l2 - l1, 4.0f);
            g.drawVerticalLine ((int) l1, (float) wave.getY(), (float) wave.getBottom());
            g.drawVerticalLine ((int) l2, (float) wave.getY(), (float) wave.getBottom());
        }

        if (peaks_.empty())
        {
            g.setColour (theme::textMuted);
            g.setFont (theme::font (9.5f));
            g.drawText (TRANS ("sample file not found"), wave, juce::Justification::centred);
        }
    }

    if (cells_.empty())
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::font (9.5f));
        g.drawText (plugin_ ? TRANS ("VST3 effect") : TRANS ("No controls"),
                    getLocalBounds().withTrimmedTop (titleHeight).removeFromTop (40),
                    juce::Justification::centred);
    }
}

void DeviceCard::resized()
{
    auto area = getLocalBounds().reduced (4, 0);
    auto title = area.removeFromTop (titleHeight).reduced (0, 3);

    power_.setBounds (title.removeFromLeft (14).withSizeKeepingCentre (12, 12));
    title.removeFromLeft (6);

    // An EQ8 card carries a parameter grid, so its editor button lives in
    // the title row rather than in the body (ADR 0066).
    if (eqCurve_)
    {
        edit_.setBounds (title.removeFromRight (40).reduced (0, 1));
        title.removeFromRight (4);
    }

    remove_.setBounds (title.removeFromRight (18));
    title.removeFromRight (2);

    if (presetOnly_)
    {
        title.removeFromRight (4);
        preset_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (6);
    }

    if (stepsChip_)
    {
        title.removeFromRight (4);
        arp_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (6);
    }

    if (randomOnly_)
    {
        random_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (6);
    }

    if (presetButtons_)
    {
        title.removeFromRight (4);
        random_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (4);
        arp_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (4);
        preset_.setBounds (title.removeFromRight (56).reduced (0, 1));
        title.removeFromRight (6);
    }

    right_.setBounds (title.removeFromRight (16));
    title.removeFromRight (2);
    left_.setBounds (title.removeFromRight (16));
    title.removeFromRight (4);
    title_.setBounds (title);

    area.removeFromTop (4);

    if (irButtons_)
    {
        auto footer = area.removeFromTop (28);
        ir_.setBounds (footer.removeFromLeft (64).reduced (0, 3));
        footer.removeFromLeft (4);
        irClear_.setBounds (footer.removeFromLeft (64).reduced (0, 3));
        area.removeFromTop (2);
    }

    if (instrumentCard_)
        area.removeFromTop (waveformHeight + 6);

    if (eqCurve_)
    {
        area.removeFromTop (curveHeight + 6);
        return;   // the large editor holds the controls (ADR 0066)
    }

    if (cells_.empty())
    {
        edit_.setBounds (area.removeFromTop (60).withSizeKeepingCentre (90, 26));
        return;
    }

    const int rows = std::clamp (area.getHeight() / cellHeight, 1, maxRows);

    if (arpFrom_ > 0 && arpPage_)
    {
        // Settings in the usual grid, then one narrow column per step: the
        // note knob on top, its switch below (one row: the notes only).
        const int width = arpPageWidth (rows);
        int x = area.getX() + std::max (0, (area.getWidth() - width) / 2);
        const int top = area.getY() + std::max (0, (area.getHeight() - rows * cellHeight) / 2);

        for (int i = arpFrom_; i < stepsFrom_; ++i)
        {
            const int k = i - arpFrom_;
            cells_[(std::size_t) i]->setBounds (x + (k / rows) * cellWidth, top + (k % rows) * cellHeight,
                                                cellWidth, cellHeight);
        }

        x += ((stepsFrom_ - arpFrom_ + rows - 1) / rows) * cellWidth + 8;

        for (int i = stepsFrom_; i < (int) cells_.size(); ++i)
        {
            const int k = i - stepsFrom_;
            const bool gate = k % 2 != 0;
            auto& cell = *cells_[(std::size_t) i];
            cell.setVisible (! gate || rows > 1);
            cell.setBounds (x + (k / 2) * stepWidth, top + (gate ? cellHeight : 0), stepWidth, cellHeight);
        }

        return;
    }

    const int pageCells = arpFrom_ > 0 ? arpFrom_ : (int) cells_.size();
    const int columns = (pageCells + rows - 1) / rows;

    // The grid is centred in the card both ways: equal margins left/right
    // and above/below, whatever the card's width.
    const int left = area.getX() + std::max (0, (area.getWidth() - columns * cellWidth) / 2);
    const int top = area.getY() + std::max (0, (area.getHeight() - rows * cellHeight) / 2);

    for (int i = 0; i < pageCells; ++i)
    {
        const int column = i / rows;
        const int row = i % rows;
        cells_[(std::size_t) i]->setBounds (left + column * cellWidth, top + row * cellHeight,
                                            cellWidth, cellHeight);
    }
}

} // namespace phree::m3
