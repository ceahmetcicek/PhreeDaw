# 0090 — MIDI efektleri: ölçek sabitleme, nota tekrarı ve gecikme

Durum: **Kabul edildi, uygulandı ve pencerede doğrulandı (29 Ekim).** Saf
düzenleme fonksiyonları başsız testlerle doğrulandı; TOOLS menüsü kurulu
Release'de denendi (aşağıda). Pencerede bulunan çakışan kopya hatası bu turda
düzeltildi.

## Sorun

Piano roll'da nota ekleme, taşıma, transpoze, humanize, akor, arpej ve legato
vardı (ADR 0040, 0061), fakat Checklist 4.7'nin istediği **ölçek sabitleme,
nota tekrarı ve gecikme** yoktu. Kullanıcı bir pattern'i bir gamın içine
çekmek, bir notayı döngü boyunca tekrarlamak veya notaların başlangıcını
kaydırmak için her notayı elle taşımak zorundaydı.

## Karar

### Gam bilgisi tek yerde

Gam tabloları `GenerateEdit.cpp` içindeki anonim namespace'te durur (ADR 0087).
Onları ikinci kez yazmamak için aynı dosyaya genel bir fonksiyon eklendi:

```cpp
int snapPitchToScale (int pitch, int rootPitchClass, MelodyScale scale) noexcept;
```

- Mevcut `stepsFor()` ve `normalisePitchClass()` yardımcılarını kullanır; kök
  `0…11` (C…B) ve gam tabloları jeneratörlerle birebir aynıdır.
- Perde, ait olduğu oktavdaki alt ve üst gam perdesi arasında seçilir. **Eşit
  uzaklıkta aşağı yuvarlanır** (aynı davranış `snapNotesToScale` testlerinde
  sabitlenmiştir).
- Sonuç her zaman geçerli bir MIDI perdesidir. 0/127 sınırında seçilen taraf
  aralık dışına taşarsa diğer taraf kullanılır.
- Jeneratörlerin çıktısı değişmez; `generateNotes` bu fonksiyonu çağırmaz.

### Saf düzenleme fonksiyonları

`apps/m3/src/PatternEdit.cpp` içindeki "MIDI tools" bölümünün altına üç saf
fonksiyon eklendi. Üçü de `model::Pattern` kopyasını alır, notaları düzenler ve
döndürür; projeye, undo yığınına veya ses thread'ine dokunmaz.

```cpp
model::Pattern snapNotesToScale (Pattern, selection, rootPitchClass, scale);
model::Pattern repeatNotes      (Pattern, selection, stepBeats);
model::Pattern delayNotes       (Pattern, selection, delayBeats);
```

Ortak kurallar:

- **Seçim boşsa tüm notalar** düzenlenir (ADR 0061 araçlarıyla aynı kural).
  İndeksler mevcut nota sırasına göredir; orijinal notaların sırası korunur,
  eklenen kopyalar sona eklenir. Kanonik sıralamayı çağıran `commit()` yapar.
- Sonuç `model::isValid` olur: perde `0…127`, başlangıç `[0, lengthBeats)`,
  uzunluk `> 0`, velocity `(0, 1]`.
- Negatif, sıfır, sonsuz veya NaN adım/gecikme değerlerinde fonksiyon pattern'i
  aynen döndürür.
- `model::maxPatternNotes` dolduysa yeni kopya eklenmez; var olan notalar
  bozulmaz.

`repeatNotes`:

- Her seçili notayı `stepBeats` aralıklarla döngü sonuna kadar tekrarlar.
  Orijinal kalır; kopyalar `+1, +2, …` adımlara eklenir. Kopyanın uzunluğu ve
  velocity'si kaynağınkiyle aynıdır.
- Başlangıcı döngü sonuna eşit veya ondan büyük olan kopya eklenmez. Nota
  uzunluğu döngü sonunu aşabilir; `model::isValid` yalnız başlangıcı sınırlar.
- Aynı pitch'te başka bir notanın tam başlangıcına düşen kopya **eklenmez**
  (1e-6 beat toleransı). Aksi hâlde iki kaynak notanın kopyaları aynı yere
  gelince nota iki kez çalardı; bu pencere turunda görüldü ve düzeltildi.

`delayNotes`:

- Seçili notaların başlangıcını `delayBeats` kadar ileri kaydırır. Yeni başlangıç
  döngü sonunu geçerse `start = fmod(start + delayBeats, lengthBeats)` ile döngü
  başına sarılır.
- Uzunluk ve velocity değişmez. Gecikme önce döngü uzunluğuna göre sarıldığı
  için çok büyük ama sonlu girdilerde toplama taşmaz.

### Piano roll

TOOLS menüsünün sırası: Transpose, Humanize, Chord, Arpeggiate, Legato,
**Key**, **Scale Snap**, **Note Repeat**, **Delay**, ayırıcı, Generate…

| Menü | Kimlikler | Öğeler |
|---|---|---|
| Key (alt menü) | 60–71 | C, C#, D, D#, E, F, F#, G, G#, A, A#, B |
| Scale Snap (alt menü) | 80–82 | Major, Minor, Pentatonic |
| Note Repeat (alt menü) | 90–93 | 1/4, 1/8, 1/16, 1/32 |
| Delay (alt menü) | 100–102 | 1/4, 1/8, 1/16 |

- Ölçek sabitleme: **Key** kökü seçer ve seçili notaları hemen o kökle geçerli
  gama çeker; **Scale Snap** gamı seçip aynı düzenlemeyi uygular. Böylece iki
  menü de tek başına kullanılabilir. Kök varsayılanı C (0), gam varsayılanı
  Major'dır.
- Seçilen kök ve gam `PianoRoll::scaleRoot_` / `PianoRoll::scale_` üyelerinde
  tutulur. Bunlar yalnız UI tercihidir: projeye yazılmaz, undo'ya girmez,
  `.phd` şemasını değiştirmez. Menüdeki işaret yalnız son tercihi gösterir.
- Note Repeat adımları beat cinsindendir: 1/4 = 1.0, 1/8 = 0.5, 1/16 = 0.25,
  1/32 = 0.125. Delay: 1/4 = 1.0, 1/8 = 0.5, 1/16 = 0.25.
- Her düzenleme `applyTool (..., true)` ile çağrılır: seçim korunur, böylece
  araçlar art arda uygulanabilir. `applyTool` sonuç pattern'e eşitse erken
  döner; aynı araç ikinci kez değişiklik üretmiyorsa yeni undo adımı açılmaz.
- Yazma mevcut `onPatternEdited` → `applyPatternEdit` → `model::SetPattern`
  yolundan geçer: **tek eylem = tek undo**.

### Görev metnindeki örneklerden ayrım

Görev metninin test örneklerinde iki değer, kendi tanımladığı "eşit uzaklıkta
aşağı yuvarlanır" kuralıyla çelişiyor; uygulama kuralı izler:

- D major'da 63 (D#), D (62) ve E (64) arasında eşit uzaklıktadır; kural gereği
  **62**'ye iner (metindeki 64 değil).
- C pentatonikte (C D E G A) 66 (F#) en yakın gam perdesi **G (67)**'dir;
  metindeki 65 (F) ve 69 (A) en yakın değildir (65 gamda da yoktur).

Ayrıca üç fonksiyonun yorumlarında "seçim boşsa no-op" yazıyordu; görevin genel
kuralı ve 4. kabul ölçütü "seçim boşken tüm notalara uygulanır" dediği için
**boş seçim = tüm notalar** uygulandı.

## Kapsam ve sınırlar

- Yeni panel/pencere yok; her şey TOOLS menüsünde.
- Swing, olasılık, akor takibi ve kalıcı "scale lock" yok; ölçek sabitleme tek
  seferlik bir düzenlemedir.
- Note Repeat için ayrı "rate × count" ayarı yok; tek parametre adımdır.
- Delay'de geri besleme, kuru/ıslak ve stereo yok; yalnız zaman kaydırma vardır.
- Model şeması değişmez: yeni model alanı, yeni clip türü, yeni kalıcılık
  anahtarı yoktur. `.phd` sürümü artmaz.
- Yeni bağımlılık yoktur; ses thread'ine, SPSC kuyruklarına ve render yoluna
  dokunulmaz.

## Testler

`phree_m3_tests` (`m3_unit`) içine `apps/m3/tests/midi_effects.cpp` eklendi
(12 test):

- `midi_effects_scale_snap_moves_to_nearest_degree` — C major: 61→60, 63→62,
  66→65, 68→67.
- `midi_effects_scale_snap_leaves_scale_notes_alone` — C major gamındaki
  notalar değişmez; fonksiyon pattern'i aynen döndürür.
- `midi_effects_scale_snap_honours_root_and_scale` — D major'da 62 ve 61
  kalır, 63→62; C pentatonikte 66→67, 65→64.
- `midi_effects_scale_snap_only_selected` — seçim {0}; ikinci nota değişmez.
- `midi_effects_repeat_adds_copies_to_cycle_end` — 4 beat, 0'daki nota:
  1.0 adımda 0/1/2/3, 0.5 adımda 0…3.5 (8 nota); uzunluk ve velocity aynı.
- `midi_effects_repeat_skips_copies_past_the_end` — 3.5'teki nota 1.0 ve 0.5
  adımda yalnız orijinal kalır.
- `midi_effects_repeat_skips_copies_that_land_on_a_note` — 1 ve 3'teki iki
  notaya 0.5 adım: 6 nota (1, 1.5, 2, 2.5, 3, 3.5); aynı pitch/başlangıçta
  çift nota kalmaz.
- `midi_effects_delay_wraps_into_cycle` — 3.0 → 0.0, 0.5 → 1.5; uzunluk ve
  velocity değişmez.
- `midi_effects_delay_is_noop_for_zero` — 0, negatif, NaN ve sonsuz gecikme
  pattern'i aynen döndürür.
- `midi_effects_delay_only_selected` — seçim {1}; yalnız ikinci nota kayar.
- `midi_effects_repeat_rejects_bad_steps` — 0, negatif, NaN ve sonsuz adım
  no-op.
- `midi_effects_results_stay_valid` — üç fonksiyonun çıktısı `model::isValid`,
  `sortNotes` sonrası geçerli; `maxPatternNotes` sınırında kopya ekleme durur.

`ctest` 11/11, model 69/69 ve cihaz testleri değişmedi; golden render hash'i
**`d3ba07cd1e41de87`** aynı kaldı (bu araçlar render yoluna girmiyor).

## Pencere doğrulaması

**29 Ekim, kurulu Release (kopya proje).** TOOLS menüsünde dört alt menü de
göründü; her eylem tek undo üretti:

- Snare `S1` (notalar 1 ve 3. beat, pitch 38) üzerinde **Note Repeat → 1/8**:
  sonuç 8 nota oldu; ancak 3 ve 3.5'te çift notalar oluştu (iki kaynağın
  kopyaları çakıştı). Düzeltmeden sonra aynı eylem **6 nota** verdi:
  1, 1.5, 2, 2.5, 3, 3.5 — çakışma yok.
- **Delay → 1/16**: başlangıçlar +0.25 beat kaydı (1.25 … 3.75).
- **Key → E**: 38 (D) → 37 (C#) — E majörde D yok, eşit uzaklıkta aşağı.
- **Scale Snap → Minor** (kök E): 37 → 36 — E doğal minörde C# yok.
- Dört CTRL+Z tek tek geri aldı (`undo: SetPattern` ×4); sonuç ilk 2 notalık
  pattern oldu.

## Sıradaki

Sıradaki ADR numarası: **0092**.
