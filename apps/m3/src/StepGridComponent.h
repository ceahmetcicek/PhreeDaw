#pragma once

#include "StepGrid.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <utility>

namespace phree::m3
{

/// Izgaranın piano roll içindeki yüksekliği (başlık dahil).
inline constexpr int stepGridHeight = 88;

/**
    Piano roll'un altında açılıp kapanan 4x16 adım ızgarası (ADR 0089).

    Görünüm yalnız bir kopyayı tutar: sol tık `toggleStep`, sağ tık
    `cycleStepVelocity` çağırır ve sonucu `onEdited` ile sahibine verir. Sahip
    (PianoRoll) bunu mevcut `commit()` yolundan tek `SetPattern` olarak yazar;
    model buradan değiştirilmez.
*/
class StepGridComponent final : public juce::Component
{
public:
    StepGridComponent();
    ~StepGridComponent() override;

    /// Izgaranın gösterdiği pattern'i ve ölçü uzunluğunu tazeler.
    void setPattern (const model::Pattern&, double beatsPerBar);

    /// Satırlar Drum Rack pad'lerini mi, sabit notaları mı gösteriyor (ADR 0107).
    void setDrumRows (bool drums);

    /// Her tıklamada düzenlenmiş yeni pattern (tek undo'luk yazma).
    std::function<void (model::Pattern)> onEdited;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    bool drums_ = false;
    [[nodiscard]] juce::Rectangle<int> headerArea() const;
    [[nodiscard]] juce::Rectangle<int> bodyArea() const;
    [[nodiscard]] juce::Rectangle<int> cellBounds (int row, int col) const;
    [[nodiscard]] std::optional<std::pair<int, int>> cellAt (juce::Point<int>) const;
    void changeBar (int delta);
    void refreshBarLabel();

    model::Pattern pattern_;
    double beatsPerBar_ = 4.0;
    int bar_ = 0;

    juce::Label barLabel_;
    juce::TextButton prevBar_ { "<" };
    juce::TextButton nextBar_ { ">" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepGridComponent)
};

} // namespace phree::m3
