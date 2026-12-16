# 0094 — Elle zaman germe oranı ve warp çapaları

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Saf eşlemeler ve parçalı render
altı testle, oran + çapa düzenleme kurulu Release'de gerçek pencerede
doğrulandı (aşağıda).

## Sorun

Checklist 3.4 "`◐ Zaman germe (tempo değiştirmeden hız)`" maddesinde oran
yalnız `originalBpm / projeTemposu` idi (ADR 0046). Sonuçları:

- Bir clip'i proje temposundan **bağımsız** olarak yavaşlatmak/hızlandırmak
  imkânsızdı; kullanıcı ya proje temposunu değiştirmek ya da `originalBpm`
  alanına yalan söylemek zorundaydı.
- Belirli bir transient'ı (atak, vokal başlangıcı) ızgaraya çakmak için
  **çapa** yoktu: dosyanın tamamı tek oranla geriliyordu, içindeki bir vuruş
  diğerlerinden bağımsız kaydırılamıyordu.

## Karar

### Model — `ClipWarp` (şema v22)

```cpp
struct WarpMarker { std::int64_t source; std::int64_t content; };

struct ClipWarp
{
    bool enabled = false;
    double originalBpm = 120.0;
    double transpose = 0.0;
    double stretch = 1.0;                 // yeni: 0.25 .. 4
    std::vector<WarpMarker> markers;      // yeni: en fazla 32
};
```

- **`stretch`** bir *çarpan*dır: etkin oran `originalBpm / tempo * stretch`.
  Böylece tempo değiştiğinde clip tempoyu izlemeye devam eder; çarpan yalnız
  kullanıcı trimidir. 1 = yalnız tempo, 0.5 = yarı hız, 2 = iki kat.
- **Çapalar** `source` (dosya örneği) → `content` (gerilmiş içerik örneği)
  eşlemesidir. İkisi de **kesin artan** olmalı, negatif olamaz, en fazla 32
  tane. Artan olmayan çapa model doğrulamasında reddedilir; okuyucu da
  düzeltmez, dosyayı reddeder.
- Şema v22: eski dosyalar `stretch = 1`, `markers = []` ile okunur; yeni
  alanlar yalnız v22+ yazılır. `.phd` geriye dönük uyumlu.

### Eşleme ve içerik uzunluğu — `apps/m3/src/Warp.*`

- `warpContentForSource` / `warpSourceForContent`: çapalar arasında doğrusal,
  ilk çapadan önce ve son çapadan sonra taban oran. Editör çapa yerleştirirken
  bu eşlemeyi kullanır.
- `warpedContentLength`: son çapanın `content`'i + kuyruk × taban oran; çapa
  yoksa `round(n × ratio)`.
- `WarpKey` artık `milliStretch` ve çapaların FNV-1a özetini taşır: aynı dosya
  + tempo + oran ama farklı çapalar farklı render'dır. Çapa yokken özet 0'dır,
  böylece eski anahtar şekli korunur.

### Render — parçalı, çapa doğru

`warpBuffer(input, ratio, sr, transpose, markers)`:

- Her çapa için segment, `content` farkı **tam** çıktı örnek sayısı olacak
  şekilde render edilir; böylece çapalar arasında yuvarlama kayması olmaz.
- Kuyruk taban oranla render edilir. Çapa yoksa tek geçiş (ADR 0046 ile aynı).
- Her segment kendi `SignalsmithStretch` örneğini kullanır (sabit seed →
  bit-deterministik). Segment çok kısaysa render **başarısız** olur; çağıran
  düz dosyaya düşer. Bunu kullanıcıya göstermeden önce `markersRenderable`
  her segmentin yeterince uzun olduğunu doğrular ve `applyClipWarp` modeli
  yeniden ölçeklemeden **reddeder** ("clip or anchor segment is too short").
- Çapalar yalnız warp **açıkken** etkilidir; kapalı clip dosyayı olduğu gibi
  çalar (AudioPool çapaları yalnız etkinken geçirir).

### Komutlar

- `SetClipWarp` aynı kaldı; model alanları büyüdü.
- `makeWarpChange`: oran değişince placement offset/length, loop, fade'ler ve
  **çapaların `content`'i** aynı faktörle ölçeklenir (müzikal yer korunur).
  Yuvarlama iki çapayı aynı örneğe düşürürse sonraki +1 kaydırılır.
- `makeTempoChange`: warped clip'lerde tempo ölçeklemesi çapaların
  `content`'ine de uygulanır (tek `SetClipWarp` adımı, grubun içinde).
- Sonuç: her düzenleme **tek undo**; yeni komut tipi yok.

### Arayüz — `SampleEditor`

- **Stretch** IncDec kutusu (0.25–4.00, adım 0.01) `WARP` düğmesinin yanında;
  oran etiketi `x1.875` ve çapa varsa `· N anchors` yazar.
- **MARK** düğmesi (yalnız warp açıkken etkin):
  - dalga formuna sol tık: o içerik örneğine çapa ekler; kaynak, mevcut
    eşlemenin tersiyle hesaplanır,
  - çapaya sol tık + sürükle: yalnız `content` tarafını taşır (komşuların
    arasında kalır), bırakınca tek komut,
  - çapaya sağ tık: siler.
- Çapalar ince çizgi + üstte küçük kare olarak çizilir; slice işaretleriyle
  karışmaması için farklı renk ve şekil.
- Her çapa düzenlemesi `onWarp` → `applyClipWarp` → tek `SetClipWarp`.

### Sınırlar (bilinçli)

- Çapalar **içerik uzayında** mutlak noktalardır, müzikal beat taşımazlar;
  oran/tempo değişiminde birlikte ölçeklenirler ama keyfi bir beat'e
  "kilitleme" yok.
- Parçalı render segment başına bağımsız gerer: segment sınırında faz sürekliliği
  garanti edilmez (ataklarda maskeleyici, sürekli tonlarda hafif tık olabilir).
- En fazla 32 çapa; çapa taşıma komşular arası 1 örnekle sınırlıdır ve
  otomatik transient algılama (DETECT) warp çapası üretmez.
- Çapa düzenlemesi yalnız SampleEditor'de; timeline üzerinde warp çizimi yok.
- `stretch` proje verisidir (`.phd`), export oranı gibi ayar dosyasında değil.

## Doğrulama

- `warp_markers_*` 5 test (m3): oran/anahtar, çapa eşlemesi ve ters eşleme,
  içerik uzunluğu, parçalı render'ın uzunluk + perde + determinizmi,
  `markersRenderable` reddi.
- Model: `warp_stretch_and_markers_are_schema_v22_and_round_trip` — doğrulama,
  JSON şekli, round-trip, bozuk çapa reddi.
- `phree_model_tests` **70/70**, `phree_m3_tests` **196/196**, `ctest`
  **11/11**, golden hash `d3ba07cd1e41de87` değişmedi.
- **Pencere (kurulu Release, `build/window-check/warp-check.phd`):** 220 Hz /
  2 s ton, warp açık, tempo 128. Stretch kutusuna **2.00** yazıldı: oran
  etiketi `x1.875` (120/128 × 2), durum satırı
  `warp: on at 120.0 BPM · x1.875`, `.phd`'de `"stretch": 2`.
  MARK açıldı, dalga formuna tıklandı → dosyada
  `{ "source": 24261, "content": 45489 }`; çapa 200 px sağa sürüklendi →
  `content` **58976** oldu (kaynak değişmedi, yerel oran ≈ 2.43); sağ tık
  sildi; tek `CTRL+Z` çapayı aynı değerle geri getirdi. Oturum sonunda
  uygulama kapatıldı, kullanıcının `Masaüstü\M3.phd` dosyası, `settings.txt`
  ve `last-project.txt` geri yüklendi.
