# 0091 — Export örnekleme oranı seçimi

Durum: **Kabul edildi, uygulandı ve pencerede doğrulandı (29 Ekim).** Saf
resample ve oran eşlemesi başsız testlerle doğrulandı (`phree_m3_tests`
157/157); menü ve gerçek WAV çıktısı kurulu Release'de ölçüldü (aşağıda).

## Sorun

Checklist 10.4 "`◐ Örnekleme oranı ve bit derinliği seçimi`" maddesinin bit
derinliği tarafı vardı (16/24/32f, TPDF dither; ADR 0063), fakat export her
zaman cihaz örnekleme oranında yazılıyordu. Kullanıcı 48 kHz cihazda 44.1 kHz
teslim dosyası veya 96 kHz arşiv dosyası üretemiyordu.

## Karar

### Saf modül — `apps/m3/src/ExportFormat.h/.cpp`

`phree_m3_core` içinde, JUCE'siz ve offline. Render yoluna girmez; yalnız
dosya yazılırken çalışır.

```cpp
enum class ExportRate { device, hz44100, hz48000, hz88200, hz96000, hz192000 };

int exportRateHz (ExportRate, int deviceRate) noexcept;
ExportRate exportRateFromHz (int hz) noexcept;

void resampleStereo (const std::vector<float>& left,
                     const std::vector<float>& right,
                     double fromRate, double toRate,
                     std::vector<float>& outLeft,
                     std::vector<float>& outRight);
```

### Resampler

- **Cihaz oranı seçiliyken dönüşüm yoktur.** `fromRate == toRate` ise çıkışlar
  girişin bayt-birebir kopyasıdır; bu yol dither ve golden karşılaştırmalarını
  etkilemez.
- Aksi hâlde çıkış kare sayısı `llround(inFrames * toRate / fromRate)` olur.
  İki kanal bağımsız işlenir; sağ kanal boşsa (mono) sağ çıkış boş kalır.
- Her çıkış örneği için **32 tap** (16 sol, 16 sağ) Blackman pencereli sinc
  çekirdeği hesaplanır. Kesme frekansı
  `0.5 × min(1, toRate / fromRate)` (normalize Nyquist) seçilir; böylece
  downsample'da alias önlenir.
- Girişin dışı sıfır kabul edilir; kenarlarda zayıflama normaldir. Çekirdek
  toplamı 1'e normalize edilir, böylece DC kazancı korunur.
- Boş giriş, sonlu olmayan (NaN/sonsuz) veya sıfır/negatif oran → iki çıkış
  da boş döner.
- Deterministik ve tek geçişlidir: çıkışlar `assign` ile ayrılır ve doldurulur;
  tablo/önbellek veya harici kütüphane yoktur (spekülatif optimizasyon
  yapılmadı).

### MainComponent

- Yeni üye: `int exportRate_ = 0;` — `0` cihaz oranı, değilse hedef Hz.
  `exportBits_` / `exportDither_` yanında durur; **proje verisi değildir**,
  `.phd`'ye yazılmaz.
- FILE → **Export Format** alt menüsüne ayırıcı ve oran seçenekleri eklendi:

  | Kimlik | Etiket |
  |---|---|
  | 24 | `Device rate (<cihaz Hz> Hz)` |
  | 25 | `44.1 kHz` |
  | 26 | `48 kHz` |
  | 27 | `88.2 kHz` |
  | 28 | `96 kHz` |
  | 29 | `192 kHz` |

  Seçili öğe işaretlenir; cihaz oranı etiketi `sampleRate_`'den canlı yazılır.
- Menü durum satırı oranı da içerir:
  `export format: 24-bit, 48 kHz, dither on 16-bit`; cihaz oranında
  `device rate` yazar.
- `saveSettings` `exportRate=` satırını (0 veya Hz), `loadSettings` aynı satırı
  `exportRateFromHz` üzerinden okur. Satır yoksa veya değer tanınmıyorsa cihaz
  oranı kalır; eski ayar dosyaları geriye dönük uyumludur.
- `writeAudioFile` sırası:
  1. Hedef oran `exportRate_ > 0 ? exportRate_ : (int) sampleRate_`.
  2. Oran farklıysa `resampleStereo`; değilse `l = left; r = right;`
     (bayt-birebir yol).
  3. **Sonra** dither (hedef oran ve hedef bit derinliğinde).
  4. Writer `withSampleRate(rate)` ile açılır.
  5. Süre `l.size() / rate`, durum satırı da hedef oranı yazar.
- `exportMixdown` ve `exportStems` render'ı **değişmez**: `renderOffline`
  hâlâ cihaz oranında ve aynı blok boyuyla çalışır. Dönüşüm yalnız yazma
  aşamasındadır; stem ve bölge export'u aynı oranı otomatik kullanır.
- FLAC için ayrı bir sınır yoktur; JUCE'nin desteklediği 192 kHz'e kadar
  yazılabilir.

### Kapsam ve bilinçli sınırlar

- **Canlı çalma oranı değişmez.** Bu yalnız export ayarıdır; Audio Settings'teki
  cihaz oranı ayrı kalır.
- Render sırasında hedef oranda render etme veya oranı değiştirme yoktur;
  render cihaz oranında, dönüşüm yazarken.
- Harici resampling kütüphanesi (libsamplerate, SoX) ve JUCE resampler sınıfları
  kullanılmadı.
- Proje dosyasına oran yazılmaz; `.phd` şeması değişmez.
- İlerleme çubuğu / iptal düğmesi ve MP3 çıktısı yoktur (mevcut sınırlar).
- Ses thread'ine, SPSC kuyruklarına, PDC'ye ve render yoluna dokunulmadı.

## Testler

`apps/m3/tests/export_rate.cpp` (`m3_unit`, 157/157; 7 yeni test):

- `export_rate_identity_is_bit_identical` — 48k → 48k, 1000 kare; `memcmp` ile
  bayt-birebir, boyut aynı.
- `export_rate_doubles_frames_from_48k_to_96k` — 1000 → 2000 kare; DC 0.5 ve
  −0.25, kenarlar hariç ±1e-3.
- `export_rate_44100_from_48000_keeps_duration` — 48000 → 44100 kare (1.0 s).
- `export_rate_keeps_sine_frequency_and_amplitude` — 48k'da 1 kHz, 4800 → 9600
  kare; 200 ± 2 sıfır geçişi, tepe 1.0 ± 0.02.
- `export_rate_silence_stays_silent` — sıfır giriş → tam sıfır çıkış.
- `export_rate_empty_or_bad_arguments_return_empty` — boş giriş, 0/negatif/NaN
  oran → iki çıkış boş.
- `export_rate_maps_menu_values` — altı seçenek için Hz eşlemesi; bilinmeyen
  değerde `device`; açık oranlarda gidiş-dönüş tutarlı.

`ctest -C Release` **11/11** geçti (`model_unit` 69/69, `m3_devices` 13/13).
Golden render **`golden render: 192000 samples, hash d3ba07cd1e41de87`** —
değişmedi (resampler render yoluna girmiyor). `phree_m3` Release hedefi
derlendi; yeni kaynaklarda uyarı yok.

## Pencere doğrulaması

**29 Ekim, kurulu Release (kopya proje, 48 kHz cihaz).** FILE → Export
Format → **96 kHz** seçildi; durum satırı `export format: 24-bit, 96 kHz,
dither on 16-bit`, `settings.txt` `exportRate=96000`. Export Audio ile
yazılan `rate-96k.wav`: RIFF/WAVE, **96000 Hz**, 24-bit, stereo,
17,222667 s (9.920.256 kare). Sonra **Device rate (48000 Hz)** seçilip aynı
proje yazıldı: `rate-48k.wav` **48000 Hz**, 24-bit, stereo, **17,222667 s**
(4.960.128 kare). Süre birebir aynı; kare sayısı tam iki katı. `settings.txt`
yeniden `exportRate=0` oldu.

Denenmeyen: 88.2/192 kHz ve 16-bit + dither kombinasyonu; oran eşlemesi ve
resampler başsız testlerde kapsanıyor.

## Sıradaki

Sıradaki ADR numarası: **0092**.
