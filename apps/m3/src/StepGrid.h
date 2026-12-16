#pragma once

#include <phree/model/Pattern.h>

#include <array>

namespace phree::m3
{

/**
    Adım sekanslayıcı ızgarasının saf mantığı (ADR 0089).

    4 satır sabit pitch, sütunlar bir ölçünün 16'lık adımlarıdır. Piano roll
    yalnız bu fonksiyonları çağırır: her tıklama yeni bir pattern döndürür ve
    tek `model::SetPattern` komutu olarak yazılır. Projeye buradan dokunulmaz.
*/

/// Bir 16'lık adımın uzunluğu (beat).
inline constexpr double stepGridBeats = 0.25;

/// Izgara satırlarının sabit pitch'leri: C4, D4, E4, F4.
using StepRows = std::array<int, 4>;
inline constexpr StepRows stepGridPitches { 60, 62, 64, 65 };

/// Drum Rack'te satırlar fabrika kitinin Kick, Snare, Clap, Hat pad'leridir (ADR 0107).
inline constexpr StepRows stepGridDrumPitches { 36, 38, 39, 40 };

/// Ölçüdeki adım sayısı: round(beatsPerBar / 0.25), 1..32
/// (4/4 -> 16, 3/4 -> 12). Geçersiz ölçüde 4/4 varsayılır.
[[nodiscard]] int stepsInBar (double beatsPerBar) noexcept;

/// Pattern'in kaç ölçü sürdüğü (yukarı yuvarlanır, en az 1).
[[nodiscard]] int barsInPattern (const model::Pattern&, double beatsPerBar) noexcept;

/// `bar` (0 tabanlı) ve `step`in pattern içindeki beat konumu.
[[nodiscard]] double stepBeat (int bar, int step, double beatsPerBar) noexcept;

/// Adımda aynı pitch'te başlayan nota var mı (1e-6 beat toleransı).
[[nodiscard]] bool stepIsOn (const model::Pattern&, int row, int bar, int step,
                             double beatsPerBar,
                                  const StepRows& rows = stepGridPitches) noexcept;

/// 0 = kapalı; açıksa notanın velocity'si.
[[nodiscard]] float stepVelocity (const model::Pattern&, int row, int bar, int step,
                                  double beatsPerBar,
                                  const StepRows& rows = stepGridPitches) noexcept;

/// Açıksa o adımda başlayan notaları (aynı pitch, uzun olsa bile) siler;
/// kapalıysa 0.25 beat'lik (döngü sonunda kırpılan) bir nota ekler, velocity
/// 0.8. Sonuç kanonik sırada; `id` ve `lengthBeats` korunur. Adım döngü
/// sonunu aşıyorsa değişiklik yapılmaz.
[[nodiscard]] model::Pattern toggleStep (model::Pattern, int row, int bar, int step,
                                         double beatsPerBar,
                                  const StepRows& rows = stepGridPitches);

/// Açık adımın velocity'sini 0.4 -> 0.7 -> 1.0 -> 0.4 döndürür; kapalıysa
/// no-op. Aynı adımda başlayan bütün notalar birlikte değişir.
[[nodiscard]] model::Pattern cycleStepVelocity (model::Pattern, int row, int bar, int step,
                                                double beatsPerBar,
                                  const StepRows& rows = stepGridPitches);

} // namespace phree::m3
