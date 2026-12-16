#pragma once

#include <vector>

namespace phree::m3
{

/// Export hedef örnekleme oranı (ADR 0091). Render her zaman cihaz oranında
/// yapılır; bu yalnız dosya yazılırken uygulanan dönüşümü seçer.
enum class ExportRate
{
    device,        // cihaz oranı: dönüştürme yok
    hz44100,
    hz48000,
    hz88200,
    hz96000,
    hz192000
};

/// Seçilen oranın Hz karşılığı. `device` için `deviceRate` döner.
[[nodiscard]] int exportRateHz (ExportRate, int deviceRate) noexcept;

/// Settings dosyasından okunan Hz'i seçime çevirir; tanınmayan değer
/// `device` olur (0 dahil).
[[nodiscard]] ExportRate exportRateFromHz (int hz) noexcept;

/**
    Stereo windowed-sinc resample. `fromRate == toRate` ise çıktı girişin
    **bayt-birebir kopyasıdır** (dither ve golden karşılaştırmaları
    etkilenmesin). Aksi hâlde:

    - Çıkış kare sayısı = llround(inFrames * toRate / fromRate).
    - 32 tap (16 sağ, 16 sol), Blackman pencereli sinc.
    - Kesme frekansı = min(1, toRate / fromRate) × Nyquist; böylece
      downsample'da alias önlenir.
    - Girişin dışı sıfır kabul edilir (kenarlarda zayıflama normaldir).
    - Kanal başına bağımsız çalışır; kanal sayısı 1 ise sağ boş döner.
    - Boş giriş, sıfır/negatif oran veya NaN oran → iki çıkış da boş.
*/
void resampleStereo (const std::vector<float>& left,
                     const std::vector<float>& right,
                     double fromRate, double toRate,
                     std::vector<float>& outLeft,
                     std::vector<float>& outRight);

} // namespace phree::m3
