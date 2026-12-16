# 0088 — Sample'dan MIDI'ye: işaretlerden ritim çıkarma

Durum: **Kabul edildi, uygulandı ve pencerede doğrulandı (29 Ekim).**
Dönüşüm, tek undo'lu komut ve undo/redo davranışı başsız testlerle doğrulandı
(`phree_m3_tests` 155/155); kurulu Release'de işaretli bir ses take'i gerçekten
62 notaya çevrildi (aşağıda).

## Sorun

Sample editor'de transient algılama ve işaret koyma var (ADR 0084), ama bu
işaretler yalnız clip'i bölmek için kullanılıyordu. Checklist 3.4
"Sample'dan MIDI'ye dönüştürme (melodi veya ritim çıkarma)" ritim tarafını
istiyor: bir sample'ın vuruşlarını nota başlangıcı olarak duymak, örneğin
davul döngüsünü başka bir enstrümanla çalmak. Yeni bir clip türü eklemek
yasak (AGENTS kural 5) ve model şeması değişmemeli.

## Karar

### Saf modül — `apps/m3/src/AudioToMidi.h/.cpp`

`phree_m3_core` içinde, JUCE'siz; testler pencere açmadan çalışır:

```cpp
std::vector<model::Note> notesFromOnsets (
    onsets, contentOffset, contentLength, sampleRate, tempo, lengthBeats,
    pitch = 60, velocity = 0.9f);

std::unique_ptr<model::Command> makeSampleToMidiCommand (
    project, audioClip, notes, instrumentKey, trackName);
```

**Dönüşüm.**

- Yalnız `[contentOffset, contentOffset + contentLength)` aralığındaki
  işaretler sayılır; tam kenarlar dışarıdadır.
- `beat = (onset - contentOffset) * tempo / (60 * sampleRate)`.
- `beat >= lengthBeats` olan işaret düşer; zaman imzası değişse de formül
  proje temposuna ve örnek hızına bağlıdır.
- Gate `min(0.25 beat, 0.9 * sonraki onset'e uzaklık)`, en az `0.05 beat`.
  Son nota 0.25 beat alır. Böylece hızlı vuruşlarda notalar üst üste binmez.
- Pitch sabit **60** (sampler kökü; dosya kendi perdesinde çalar), velocity
  **0.9**. Sonuç kanonik sırada (`model::sortNotes`) ve `maxPatternNotes`
  sınırındadır.

**Komut.** Yeni track normal türde eklenir (`makeAddTrack`). Track id'si
`makeAddTrack` ile aynı kuraldan hesaplanır: mevcut track'lerde
`max (id + 1)`, taban 1; `AddPattern` ve `AddClip` bu id'yi kullanır.
`makeAddTrack` değiştirilmedi, kural iki yerde aynı tutuldu.

- Pattern uzunluğu `patternFromNotes` ile tam barlara yuvarlanır.
- Clip, audio clip'in **görünen aralığına** oturur: `start` ve `length`
  audio clip'inkiyle aynı, `offset = 0`, `launch.scene = -1`. Notalar görünen
  clip başına göre üretildiği için pattern'in 0. beat'i audio clip'in
  görünen başlangıcına denk gelir.
- Yeni track'in enstrümanı: dosya projede ve diskte varsa
  `sampleInstrumentKey(path)` (aynı sample, pitch 60 = dosyanın kendi
  perdesi). Yoksa anahtar boş bırakılır ve track sessiz kalır; komut yine
  kurulur, durum satırı bunu söyler.
- AddTrack + AddPattern + AddClip tek `CommandGroup ("SampleToMidi")`
  içindedir: **tek undo, tek redo**. Boş nota listesi, ses olmayan clip veya
  track sınırı komut üretmez; proje ve undo geçmişi değişmez.

### Arayüz

Sample editor'ün SLICE satırında, **Split**'in yanında **To MIDI** düğmesi.
Yalnız işaret varken etkindir; işaretler (elle veya Detect ile) olduğu gibi
gönderilir. `MainComponent::sampleToMidi` yalnız Arrangement görünümünde ve
seçili clip audio ise çalışır; `notesFromOnsets` + `makeSampleToMidiCommand`
sonrası tek `undo_.execute`, ardından `rebuildArrangement()` ve yeni clip'in
seçilmesi gelir. Durum satırı `to midi: N notes on <track adı>` ya da
`to midi: no onsets in range` olur.

## Kapsam ve sınırlar

- **Perde/melodi çıkarma yok.** Yalnız onset zamanlaması alınır; pitch her
  zaman 60'tır. Tempo tespiti, quantize ve eşik/hassasiyet ayarı yoktur;
  işaretler neyi gösteriyorsa o nota olur.
- **Audio clip değişmez.** Kısaltma, bölme, loop, fade ve warp olduğu gibi
  kalır; audio pool'a yeni dosya eklenmez.
- **Drum rack eşlemesi yok.** Tüm notalar aynı pitch'tedir; sesi yeni track'in
  enstrümanı belirler.
- **Yeni model alanı ve şema sürümü yok.** Yeni track, mevcut `Track`;
  pattern mevcut `Pattern`; clip mevcut `Clip`'tir.
- **İşaretler kalıcı değil.** Dilimlemede olduğu gibi view state'tir; proje
  dosyasına yazılmaz.
- **Dosya diskte yoksa track sessizdir.** Komut yine kurulur ve durum satırı
  `(sample missing, silent)` ekler; bu bir hata değil, bilinçli davranıştır.
- Yeni panel/pencere yok; düğme mevcut SLICE araç çubuğundadır.

## Testler

`phree_m3_tests` (m3_unit, 155/155; 5 yeni):

- `sample_to_midi_maps_onsets_to_beats` — 48 kHz, 120 BPM, offset 0, 96000
  örnek; onset {0, 24000, 48000} → beat {0, 1, 2}; pitch 60, velocity 0.9,
  gate 0.25.
- `sample_to_midi_ignores_onsets_outside_the_clip` — offset 1000, length
  5000; onset {0, 1000, 3000, 7000} → yalnız {1000, 3000}.
- `sample_to_midi_clamps_gate_to_next_onset` — iki onset 0.1 beat arayla →
  ilk notanın gate'i 0.09; çok yakın onset'lerde bile 0.05'in altına inmez.
- `sample_to_midi_is_one_undo` — bir audio clip varken yeni track + pattern +
  clip gelir; audio clip ve pool değişmez; undo sonrası `serialise` bayt-birebir
  eski hâl; redo aynı üçlüyü geri getirir. Clip'in `start`/`length` değerleri
  audio clip'inkiyle aynı, `offset` 0, `scene` -1'dir.
- `sample_to_midi_with_no_notes_makes_no_command` — boş nota listesi `nullptr`
  döndürür; proje ve undo geçmişi değişmez.

Tam paket: `ctest` 11/11. Golden render
`golden render: 192000 samples, hash d3ba07cd1e41de87` — değişmedi (dönüşüm
render yoluna girmiyor).

## Pencere doğrulaması

**29 Ekim, kurulu Release (kopya proje `build/window-check/verify-window.phd`).**
Arrangement'ta Kick track'indeki 7,7 s'lik take seçildi → CLIP → Slice →
Detect (**62 markers**) → **To MIDI**: yeni track ve pattern clip oluştu;
başlık `PIANO ROLL · Take … · 5 BARS · 62 NOTES`, durum satırı
`to midi: 62 notes on Take 2026-10-28 11-50-30`; track sayısı 7 → 8 oldu.
CTRL+Z tek adımda 7 track'e döndü (`undo: SampleToMidi`). İşaret yokken
`To MIDI` düğmesi soluktu (`no markers`).

## Sıradaki ADR numarası

**0092**
