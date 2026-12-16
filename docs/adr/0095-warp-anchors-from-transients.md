# 0095 — Transient'lardan warp çapası

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Saf yardımcı üç testle, düğme
kurulu Release'de gerçek pencerede doğrulandı (aşağıda).

## Sorun

ADR 0094 çapaları elle koyuyordu: dalga formunda **MARK** açıp her atağa tek
tek tıklamak gerekiyordu. Bir davul döngüsünde onlarca atak varsa bu,
dilimleme (ADR 0084) ve Sample→MIDI (ADR 0088) için zaten çalışan transient
algılayıcısını boşa bırakıyordu. Kullanıcının istediği şey açık: **ataklar
ızgaraya elle tıklamadan çakılsın.**

## Karar

### Saf yardımcı — `apps/m3/src/Warp.*`

```cpp
[[nodiscard]] std::vector<model::WarpMarker> anchorsFromTransients (
    const std::vector<std::int64_t>& contentPositions, double ratio,
    const std::vector<model::WarpMarker>& current, std::int64_t gridSamples,
    std::size_t maxAnchors = model::maxWarpMarkers);
```

- Girdi, **içerik uzayında** algılanmış atak örnekleridir (editörün gösterdiği
  gerilmiş buffer).
- Her atak için `content` = en yakın ızgara çizgisi
  (`((c + grid/2) / grid) * grid`, tam sayı aritmetiği); `source` = atağın
  **kaydırılmamış** konumunun mevcut eşlemedeki tersi
  (`warpSourceForContent`). Böylece çapa, atağı bulunduğu yere sabitler ve
  ızgaraya çeker.
- 0'a düşen, aynı ızgara hücresine çöken veya geriye giden (`source` ya da
  `content`) adaylar atılır; sonuç kesin artan kalır. En fazla `maxAnchors`
  (varsayılan 32) tutulur.
- Sonuç clip'in çapalarını **değiştirir**, mevcutlarla birleşmez: düğme
  "atakları ızgaraya çak" demektir, iki listeyi kaynaştırmak değil.

### Uygulama — `MainComponent::anchorsFromDetectedOnsets`

- Algılama, dilimleme ile aynı `detectSliceMarkers(sensitivity)` yolunu
  kullanır (gerilmiş buffer varsa ondan, yoksa dosyadan).
- Ataklar yalnız clip'in **çaldığı dilim** içindekilerle sınırlanır
  (`placement.offset … offset + length`); duyulmayan bir atak için çapa
  koymanın anlamı yok.
- Izgara proje temposundan hesaplanır. **1/16** ile başlanır; kısa bir
  one-shot'ta segmentler stretcher'ın analiz penceresinden kısa kalırsa
  sırasıyla **1/8** ve **1/4** denenir (`markersRenderable`). Hiçbiri
  geçmezse durum satırı bunu söyler ve model değişmez.
- Sonuç `clip->warp` kopyasına yazılıp `applyClipWarp`'a verilir: mevcut
  `SetClipWarp` yolu, **tek undo**, yeni komut yok.

### Arayüz — `SampleEditor`

- Slice satırına **ANCHORS** düğmesi eklendi (DETECT'in yanında, yalnız warp
  açıkken etkin). DETECT gibi `Sens` değerini kullanır; dilimleme
  işaretlerini değiştirmez.

### Sınırlar (bilinçli)

- Çapalar yine içerik uzayındadır, müzikal beat taşımaz; ızgaraya çekmek
  içerik örneklerini en yakın 1/16 (gerekirse 1/8, 1/4) çizgisine yuvarlar.
- Algılama gerilmiş buffer üzerinde çalıştığı için çok agresif bir orandan
  sonra atakların yeri değişebilir; düğme o anki render'ı esas alır.
- Elle konmuş çapalar korunmaz (değiştirilir); düğmeden önce kaydetmek /
  CTRL+Z kullanmak gerekir.
- Atak sayısı 32'yi aşarsa yalnız ilk 32 çapa tutulur; seyreltme yok.
- Yalnız SampleEditor'de; timeline'dan tek tıkla çapa üretme yok.

## Doğrulama

- `warp_anchors_from_transients_*` 3 test: ızgaraya yuvarlama + ters eşleme
  (oran 2), çakışma/0/geri gidişin atılması ve geçersiz ızgara, mevcut
  çapaların ters eşlemede kullanılması + üst sınır.
- `phree_m3_tests` **199/199**, `phree_model_tests` **70/70**, `ctest`
  **11/11**, golden hash `d3ba07cd1e41de87` değişmedi.
- **Pencere (kurulu Release, `build/window-check/warp-check.phd`):** Kick
  one-shot clip'i seçildi, WARP açıldı, **ANCHORS** basıldı → `.phd`'de
  `{ "source": 6042, "content": 11250 }`. `11250 = 2 × 5625`, yani 1/16
  çizgisi (128 BPM'de 5625 örnek); 1/16 segmentleri kısa kaldığı için
  düğme 1/8'e düşmüş, yine de çapa ızgarada. Durum satırı
  `warp: on at 120.0 BPM · x0.938 · 1 anchors`; tek `CTRL+Z` çapaları
  tümüyle kaldırdı. Oturum sonunda uygulama kapatıldı, kullanıcının
  `Masaüstü\M3.phd` dosyası, `settings.txt` ve `last-project.txt` geri
  yüklendi.
