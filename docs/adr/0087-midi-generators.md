# 0087 — MIDI jeneratörleri: melodi, ritim ve akor üretme

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Üretici kuralları, seed
determinizmi ve tek undo'lu yazma başsız testlerle doğrulandı
(`phree_m3_tests` 150/150); pencere kurulu Release kopyasında denendi.

## Sorun

Piano roll'da nota ekleme, taşıma, transpose, humanize, akor ve arpej var
(ADR 0040, 0061), fakat **sıfırdan malzeme üreten** bir araç yoktu. Checklist
4.4 "MIDI jeneratörleri (melodi, ritim, akor üretme)" istiyor: boş veya eski
bir pattern'in yerine hızlıca dinlenebilir bir melodi, davul ritmi ya da akor
dizisi koymak.

## Karar

Yeni saf mantık modülü: **`apps/m3/src/GenerateEdit.h/.cpp`**, `phree_m3_core`
içinde, JUCE'siz (testler UI olmadan çalışır).

```
GeneratorKind   { melody, rhythm, chords }
MelodyScale     { major, minor, pentatonic }
RhythmStyle     { fourOnTheFloor, breakbeat, halfTime }
ChordProgression{ majorPop, majorTwoFiveOne, minorPop }
GenerateSettings{ kind, rootPitchClass, scale, rhythm, progression, density, seed }
generateNotes (const model::Pattern&, const GenerateSettings&) -> model::Pattern
```

### Ortak davranış

- Üretici **notları değiştirir**: `pattern.notes` temizlenir, yenisi yazılır.
  `id` ve `lengthBeats` korunur; başka alan yoktur.
- Sonuç kanonik sırada (`model::sortNotes`) ve en fazla
  `model::maxPatternNotes` notadır. Geçersiz/boş döngüde pattern notsuz kalır.
- Yazma tek `model::SetPattern`'dir: **tek undo, tek redo**. `MainComponent`
  mevcut `applyPatternEdit` yolunu kullanır.
- **Seed determinizmi:** xorshift32 (humanize ile aynı stil, ADR 0061).
  Aynı seed + aynı ayarlar + aynı döngü uzunluğu her zaman aynı notaları
  üretir; seed 0 sabit `0x9e3779b9`'a eşlenir. Redo, üretimi tekrarlamaz —
  undo yığınındaki `SetPattern` aynı notaları geri getirir.
- Üretim çalma sırasında değil, yalnız panelden basılınca çalışır; ses
  thread'ine, SPSC kuyruklarına ve render yoluna dokunmaz.

### Melodi

- 16'lık adım ızgarası (0.25 beat). Adım 0 her zaman onset'tir; diğer
  adımların olasılığı `density` ile ölçeklenir: ölçü vurgusu ×1.6, zayıf
  (tek) adım ×0.55, diğer ×1.0; sonuç 0…0.95'e sıkıştırılır.
- Perde: kök C4'ten başlayan gam dereceleri; iki oktavlık aralıkta
  (0…2×gam boyutu) rastgele yürüyüş, adım başına −2…+2 derece. Başlangıç
  bir oktav yukarıdadır (C5), böylece melodi basın üstünde kalır.
- Nota uzunluğu bir sonraki onset'e kadardır; en çok 1 beat, en az 0.1 beat.
- Hız: 0.7…1.0; döngü başındaki nota +0.15 vurgu alır.
- Gamlar: majör `{0,2,4,5,7,9,11}`, doğal minör `{0,2,3,5,7,8,10}`,
  pentatonik `{0,2,4,7,9}`. Kök 0…11 (C…B).

### Ritim

- Tek pitch **60** (sampler kökü, `SampleInstrument::root`); track'in
  enstrümanı hangisiyse onunla çalar. Davul rack eşlemesi yoktur.
- 16 adımlık bir ölçü maskesi döngü boyunca tekrarlanır:
  - four on the floor: `{0,4,8,12}`
  - breakbeat: `{0,3,6,10,12,14}`
  - half-time: `{0,6,8,14}`
- Uzunluk 0.25 beat (döngü sonunda kırpılır). Hız: ilk vuruş 1.0, ölçü
  vurguları 0.9, diğerleri 0.70…0.75 (seed'e bağlı küçük jitter).

### Akorlar

- Döngü dört slota bölünür (`slot = lengthBeats / 4`); her slotta bir triad
  (kök + 3'lü + 5'li, gam dereceleri üzerinden, kök pozisyonunda).
- İlerlemeler (derece numaraları):
  - `majorPop` I–V–vi–IV → `{0,4,5,3}`
  - `majorTwoFiveOne` ii–V–I–vi → `{1,4,0,5}`
  - `minorPop` i–VI–III–VII → `{0,5,2,6}`, doğal minör gamıyla
- Nota uzunluğu slotun %90'ı (en az 0.1 beat). Hız 0.85.
- 1 beat'ten kısa döngüde dört akor üst üste binmesin diye **tek akor**
  (kök derece) yazılır.

### Arayüz

- Piano roll **TOOLS → Generate...** (menü kimliği 50) `PianoRoll::onGenerate`
  çağırır; `MainComponent::showGeneratePanel` paneli açar.
- Tek, yeniden kullanılan `GeneratePanel`, `InAppWindow` + scrim içinde
  (ADR 0060): Type (Melody / Rhythm / Chords), Key, Scale / Pattern /
  Progression, Density (Sparse / Medium / Busy), Seed + **New**, **Generate**,
  **Close**. Panel kapanınca seed ve son seçimler korunur.
- Density yalnız melodide etkindir; Key ritimde devre dışıdır. Ritim ve akor
  stilleri Type değişince ilgili listeyle yenilenir.
- Generate, `applyPatternEdit` üzerinden yazar; durum satırı
  `generate: melody in C major · 7 notes` biçimindedir.

### Kapsam ve bilinçli sınırlar

- **Canlı/otomatik üretim yok**: panel açıkken sürekli çalan bir jeneratör
  değil, basınca bir kez yazan bir araçtır.
- **Motif tekrarı yok**: melodi her seferinde bağımsız bir rastgele
  yürüyüştür; A/B cümle yapısı, ritmik motif klonlama veya ölçek kilidi
  (var olan notaları koruma) yoktur.
- **Ritim tek pitch**: davul rack'i / nota→sample eşlemesi olmadığı için
  kick/snare/hat ayrımı üretmez; kullanıcı track enstrümanını seçer.
- **Akorlar yalnız triad ve kök pozisyonunda**: 7'li, sus, inversiyon,
  voice-leading ve akor önerisi yoktur. İlerleme seçimi sabit üç tanedir.
- **Density yalnız melodiye uygulanır**; ritim maskeleri ve akor sayısı sabittir.
- **Seed ritimde yalnız hız jitter'ını etkiler**; vuruşlar sabittir.
- Üretim mevcut notaları **siler**; geri almak için tek undo vardır, ayrı bir
  "birleştir" seçeneği yoktur.

## Testler

`phree_m3_tests` (m3_unit, 150/150; 3 yeni):

- `midi_generator_melody_is_deterministic_and_in_scale` — aynı seed aynı
  notaları verir; notalar döngü içinde, hız (0,1], tüm pitch'ler C majör
  gamında; farklı seed farklı nota listesi üretir; `id` ve `lengthBeats`
  korunur.
- `midi_generator_rhythm_styles_have_their_onsets` — four-on-floor 0/1/2/3,
  breakbeat 0/0.75/…, half-time 0/1.5/2/3.5 beat'lerde 60 pitch'iyle vurur.
- `midi_generator_chords_follow_the_progression` — C majör I–V–vi–IV tam
  olarak `{60,64,67} {67,71,74} {69,72,76} {65,69,72}`; A minör i = A–C–E;
  0.5 beat'lik döngüde üç notalı tek akor.

`ctest` 11/11, model 69/69 ve Phly cihazları 13/13 değişmedi; golden render
hash'i **`d3ba07cd1e41de87`** aynı kaldı (üreticiler render yoluna girmiyor).

## Pencere doğrulaması

Kurulu Release (`%LOCALAPPDATA%\Programs\PhreeDaw`) ile:

- Snare track'indeki S1 pattern'i açıldı (2 nota) → TOOLS → **Generate...**
  paneli göründü (Type/Key/Scale/Density/Seed + New/Generate/Close).
- Melody, C major, Medium → **Generate** → piano roll **7 NOTES**, durum
  `generate: melody in C major · 7 notes`; CTRL+Z → **2 NOTES**,
  `undo: SetPattern · notes`.
- Type → Rhythm (etiket **Pattern**, Four on the floor) → Generate →
  **4 NOTES**, `generate: four on the floor · 4 notes`.
- Type → Chords (etiket **Progression**, I - V - vi - IV) → Generate →
  **12 NOTES**, `generate: chords I-V-vi-IV in C · 12 notes`.
- İki CTRL+Z → **2 NOTES** (özgün hâl); iki CTRL+SHIFT+Z → yeniden **4** ve
  **12 NOTES** (`redo: SetPattern · notes`): aynı seed aynı notaları verdi.
- **Close** paneli kapattı. Proje kaydedilmedi; uygulama kapatıldı.

## Sıradaki

Sıradaki ADR numarası: **0088**.
