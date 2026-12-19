#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace phly::core
{
struct ModuleType;
}

namespace phree::m3
{

/**
    One device in the Device view (ADR 0043), Ableton style: a title bar with
    the power switch, name and chain controls, and a body sized to fit the
    detail strip. A built-in (Phly) device grows one control per parameter
    from its ParamDescriptors; a VST3 effect shows an EDIT button that opens
    the plugin's own window.

    A view only: it reports gestures through callbacks and the owner applies
    commands (AGENTS.md rule 6). Values are pushed back with setValues().
*/
class DeviceCard final : public juce::Component
{
public:
    static constexpr int titleHeight = 22;
    static constexpr int cellWidth = 54;
    static constexpr int cellHeight = 58;

    /// Like Live: a device is at most two rows of controls high and grows
    /// sideways. A taller detail strip centres the grid instead of turning
    /// the card into a column.
    static constexpr int maxRows = 2;

    /// `type` is null for a plugin effect.
    DeviceCard (juce::String name, const phly::core::ModuleType* type, bool plugin,
                bool bypass, bool canMoveLeft, bool canMoveRight);
    ~DeviceCard() override;

    /// The body height the card's content needs (two rows of controls, plus
    /// the waveform or curve strip). Taller strips do not stretch the card.
    [[nodiscard]] int preferredBodyHeight() const;

    /// Width for a body of `bodyHeight` pixels (rows of cells fill the height).
    [[nodiscard]] int widthFor (int bodyHeight) const;

    /// The title bar's need: its buttons and the name (up to maxTitleText).
    [[nodiscard]] int titleWidth() const;
    static constexpr int maxTitleText = 280;   // "PhlySynth  ·  Dual Filter Pad *" fits

    /// Current parameter values (plain units). Ignored while a knob is held.
    void setValues (const std::vector<float>& values);

    /// Pushes the power state after an external toggle (a mixer pill, undo).
    void setBypass (bool bypass);

    /// Extra detail on the title (for CONVOLVE, the impulse response's path).
    void setTitleTooltip (const juce::String& text);

    /// Instrument card (sampler, ADR 0055): a waveform strip over the knobs
    /// with the start/end window shaded; no power, move or remove buttons.
    void setWaveform (std::vector<float> peaks, float start, float end,
                      float loopStart = -1.0f, float loopEnd = -1.0f);
    static constexpr int waveformHeight = 56;

    /// EQ8 curve strip (ADR 0066): the filter response drawn from the live
    /// parameter values, with one draggable point per enabled band.
    static constexpr int curveHeight = 56;

    std::function<void (int param, float value, bool gestureEnd)> onParam;

    /// Right-click on a knob: the owner shows that parameter's automation
    /// lane (ADR 0124). Unset: a right-click does nothing.
    std::function<void (int param)> onAutomate;

    /// A click anywhere on the card, its knobs included: the owner selects
    /// it, and DELETE then removes this device rather than the track.
    std::function<void()> onSelect;
    void setSelected (bool selected);
    [[nodiscard]] bool isSelected() const noexcept { return selected_; }
    std::function<void()> onBypass, onLeft, onRight, onRemove, onEdit;

    /// CONVOLVE (ADR 0103): a footer with Load IR / Clear IR. The owner
    /// supplies both commands; the card only reports the click.
    std::function<void()> onLoadIr, onClearIr;
    void showIrButtons (bool canClear);

    /// PhlySynth (ADR 0070): Preset, Arp/Seq and Random in the title bar.
    /// Shown once these are set (call before resized).
    std::function<void()> onPresetMenu, onRandom;
    /// The < > arrows step through presets on a PhlySynth card (-1 / +1).
    std::function<void (int direction)> onPresetStep;
    void showPresetButtons();

    /// PhlySynth's two pages: Arp/Seq in the title switches the body between
    /// the sound (cells before arpFrom) and the arp and step sequencer
    /// (settings from arpFrom, a note / on pair per step from stepsFrom).
    /// The owner keeps the page across rebuilds through onArpPage.
    void showArpPage (int arpFrom, int stepsFrom, bool open);
    std::function<void (bool open)> onArpPage;
    static constexpr int stepWidth = 40;

    /// The sequencer card (ADR 0122): the same two pages, but its own STEPS
    /// chip in the title (the settings are the first `settingsFrom` cells).
    /// Call before resized().
    void showStepsPage (int settingsFrom, int stepsFrom, bool open);

    /// A stock effect with factory presets: Preset in the title bar and
    /// nothing else (Random and Arp/Seq belong to the instrument card). Call before
    /// resized().
    void showPresetButton();

    /// A Random chip, left of Preset (onRandom): a stock effect's settings or
    /// the step sequencer's pattern; `tooltip` names which. Call before
    /// resized().
    void showRandomButton (juce::String tooltip = {});

    /// The Sampler card: the Preset chip and the < > arrows, without the
    /// Random and Arp/Seq chips PhlySynth has. Call before resized().
    void showPresetStep();

    /// The sequencer card: < > browse its factory presets and SHIFT+arrow still
    /// moves the card in the chain, so reordering survives. Call before
    /// resized().
    void showPresetArrows();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Cell;

    /// A 12 px ring with a dot: on reads as a lit indicator, off as an empty
    /// ring. A button because it is one, drawn like hardware.
    class PowerButton final : public juce::Button
    {
    public:
        PowerButton() : juce::Button ("Power") { setWantsKeyboardFocus (false); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    };

    juce::String name_;
    const phly::core::ModuleType* type_;
    bool plugin_;
    bool bypass_;

    /// Chain controls drawn as vector glyphs: a text button at this size gets
    /// the 7 px font of a 16 px box and reads as a speck.
    class HeaderButton final : public juce::Button
    {
    public:
        enum class Glyph { previous, next, close };

        explicit HeaderButton (Glyph glyph)
            : juce::Button (""), glyph_ (glyph) { setWantsKeyboardFocus (false); }

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

        /// A click that reports its modifiers: the sequencer card's arrows
        /// step presets, SHIFT+arrow moves the card in the chain (ADR 0122).
        std::function<void (const juce::ModifierKeys&)> onClickWithModifiers;

        void clicked (const juce::ModifierKeys& modifiers) override
        {
            if (onClickWithModifiers != nullptr)
                onClickWithModifiers (modifiers);
            else
                juce::Button::clicked (modifiers);
        }

    private:
        Glyph glyph_;
    };

    PowerButton power_;
    HeaderButton left_ { HeaderButton::Glyph::previous };
    HeaderButton right_ { HeaderButton::Glyph::next };
    HeaderButton remove_ { HeaderButton::Glyph::close };
    juce::TextButton edit_ { TRANS ("Edit") };
    juce::TextButton preset_ { TRANS ("Preset") };
    juce::TextButton random_ { TRANS ("Random") };
    juce::TextButton arp_ { TRANS ("Arp/Seq") };
    int arpFrom_ = -1, stepsFrom_ = -1;
    bool arpPage_ = false;
    bool arpButton_ = false;
    bool stepsChip_ = false;
    void applyArpPage();
    [[nodiscard]] int arpPageWidth (int rows) const;
    juce::TextButton ir_ { TRANS ("Load IR") };
    juce::TextButton irClear_ { TRANS ("Clear IR") };
    bool presetButtons_ = false;
    bool selected_ = false;

    /// Hears clicks on the card and every child (a knob takes its own).
    struct SelectListener final : public juce::MouseListener
    {
        explicit SelectListener (DeviceCard& c) : card (c) {}
        void mouseDown (const juce::MouseEvent&) override { if (card.onSelect) card.onSelect(); }
        DeviceCard& card;
    };
    SelectListener selectListener_ { *this };
    bool presetOnly_ = false;
    bool randomOnly_ = false;
    bool canMoveLeft_ = false, canMoveRight_ = false;
    bool irButtons_ = false;
    juce::Label title_;
    std::vector<std::unique_ptr<Cell>> cells_;
    std::vector<float> peaks_;
    float waveStart_ = 0.0f, waveEnd_ = 1.0f, loopStart_ = -1.0f, loopEnd_ = -1.0f;
    bool instrumentCard_ = false;
    [[nodiscard]] juce::Rectangle<int> waveformArea() const;
    [[nodiscard]] int bodyWidthFor (int bodyHeight) const;

    bool eqCurve_ = false;
    std::vector<float> values_;
    int dragBand_ = -1;
    [[nodiscard]] juce::Rectangle<int> curveArea() const;
    void paintEqCurve (juce::Graphics&);
    [[nodiscard]] juce::Point<float> bandPoint (int band) const;
    [[nodiscard]] int bandAt (juce::Point<float>) const;
    void dragBandTo (int band, juce::Point<float> position);

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
};

} // namespace phree::m3
