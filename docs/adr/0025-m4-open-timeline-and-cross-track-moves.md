# 0025 — Açık timeline, zoom/kaydırma ve track'ler arası taşıma

Durum: **Kabul edildi** (M4, arrangement öncelikli)

## Karar

- **Tuval ≠ arrangement uzunluğu.** `ArrangementView` artık son clip'te
  bitmiyor: düzenlenebilir tuval `max(uzunluk + 16 bar, 32 bar)`. Son clip'ten
  sonrası hafif gölgeli çizilir. Clip'ler bu boş alana taşınabilir, sağ
  kenardan uzatılabilir, boş lane'e çift tıkla oluşturulabilir. Çalma uzunluğu
  (`ArrangementPlayer::lengthSamples`) değişmedi: son clip'in sonu.
- **Görünüm penceresi:** `viewStart_` (sol kenardaki sample) +
  `samplesPerPixel_` (zoom). İlk yerleşimde arrangement + 2 bar (en az 8 bar)
  genişliğe sığdırılır; sonraki rebuild'lerde kullanıcının zoom'u korunur.
  - `CTRL + tekerlek`: farenin altındaki sample sabit kalarak zoom.
  - Tekerlek / yatay tekerlek / alt kaydırma çubuğu: zamanda kaydırma.
  - Uzaklaştıkça beat çizgileri ve bar numaraları seyreltilir.
  - Çalarken playhead pencereden çıkınca görünüm sayfa sayfa ilerler
    (sürükleme ve scrub sırasında değil).
- **Çift tıkla oluşturma** tıklanan barın başına yerleşir (en yakın bar
  çizgisine değil). Seek eskisi gibi en yakın bara snap eder.
- **Track'ler arası taşıma:** clip gövdesi dikey sürüklenince hedef lane
  takip edilir; önizleme hedef track'te çizilir, çakışma orada kontrol edilir.
  Bırakınca `makeMoveClipToTrack` tek bir `CommandGroup`
  ("MoveClipToTrack") kurar: `RemoveClip` + (gerekirse `AddPattern`) +
  `AddClip`. Kurallar:
  - Ses track'ten gelir (ADR 0024). Pattern, farklı enstrümanlı track'te
    kalan başka clip'lerle **paylaşılıyorsa** taşınan clip pattern'in bir
    kopyasını alır; bir pattern asla iki sample gerektirmez.
  - Taşınan session clip'inin slotu hedef track'te doluysa clip
    arrangement-only olur (`scene = -1`); launcher'da bir slota tek clip
    kuralı korunur.
  - Hedefte yer yoksa grup tümden reddedilir.
  Sonra iki motor da yeniden kurulur (slot tablosu track'e bağlı).
- **UTF-8 metin:** M3 arayüzündeki `·`/`×` içeren literal'ler artık `_u`
  literal'iyle (`juce::String::fromUTF8`) oluşturuluyor; `Â·` görüntüsü
  düzeldi. `juce::String (const char*)` baytları ASCII/Latin-1 okuyor.

## Bilinçli sınırlar

- Dikey kaydırma yok; track'ler yüksekliğe sığdırılır (en fazla 8).
- Sürüklerken kenara yaklaşınca otomatik kaydırma yok.
- Ruler'a arrangement sonunun ötesinde tıklamak playhead'i sona götürür
  (oyuncu seek'i uzunluğa clamp eder).
- Transport loop bölgesi çalınabilir arrangement içinde kalır.
- Çoklu seçim, kopyala/yapıştır, clip çoğaltma (ALT+sürükle) yok.

## Sonuçları

- `ArrangementView` (görünüm penceresi, `ScrollBar`, tekerlek, hedef track'li
  sürükleme; `onClipEdited (clip, track, placement)`), `MainComponent`
  (`moveClipToTrack`, takip bayrağı), `SessionContent::makeMoveClipToTrack`,
  `M3Theme.h` (`_u` literal'i).
- Test: paylaşılan pattern'in kopyalanması ve yeni enstrümanla türetilmesi,
  slot çakışmasında `scene = -1` ve launcher build'inin geçmesi, hedefte
  çakışmanın tüm grubu reddetmesi, iki undo ile byte-identical geri dönüş.
