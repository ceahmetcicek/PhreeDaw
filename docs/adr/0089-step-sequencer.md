# 0089 — Adım sekanslayıcı: piano roll içinde 4×16 ızgara

Durum: **Kabul edildi, uygulandı ve pencerede doğrulandı (29 Ekim).** Saf
mantık ve tek undo yolu başsız testlerle doğrulandı (`phree_m3_tests`
155/155); ızgara kurulu Release'de de çalıştı (aşağıda).

## Sorun

Piano roll'da nota çizmek, taşımak, quantize etmek ve MIDI jeneratörleri
çalıştırmak mümkün (ADR 0040, 0061, 0087), fakat davul/ritim programlamak için
M2'deki gibi hızlı bir adım ızgarası yoktu. Checklist 4.10
"`◐ Adım sekanslayıcı (step sequencer) – davul ve desen programlama`"
maddesi, pattern'in sabit uzunlukta bir nota döngüsü olduğu model üzerinde
4×16'lık bir ızgara istiyor.

## Karar

### Saf mantık — `apps/m3/src/StepGrid.h/.cpp`

`phree_m3_core` içinde, JUCE'siz. Projeye ve dosya sistemine dokunmaz; her
fonksiyon bir `model::Pattern` alır ve gerekirse yeni bir kopya döndürür.

```cpp
inline constexpr double stepGridBeats = 0.25;              // 16'lık
inline constexpr std::array<int, 4> stepGridPitches { 60, 62, 64, 65 };

int   stepsInBar (double beatsPerBar) noexcept;            // 1..32
int   barsInPattern (const model::Pattern&, double beatsPerBar) noexcept;
double stepBeat (int bar, int step, double beatsPerBar) noexcept;

bool  stepIsOn (const model::Pattern&, int row, int bar, int step,
                double beatsPerBar) noexcept;
float stepVelocity (const model::Pattern&, int row, int bar, int step,
                    double beatsPerBar) noexcept;

model::Pattern toggleStep (model::Pattern, int row, int bar, int step,
                           double beatsPerBar);
model::Pattern cycleStepVelocity (model::Pattern, int row, int bar, int step,
                                  double beatsPerBar);
```

- `stepsInBar` = `round(beatsPerBar / 0.25)`, 1…32'ye sıkıştırılır. 4/4 → 16,
  3/4 → 12. Geçersiz/negatif ölçüde 4/4 varsayılır.
- `stepBeat` = `bar * beatsPerBar + step * 0.25`. İkinci ölçünün ilk adımı
  4/4'te 4.0, 3/4'te 3.0 beat'tir.
- Bir adım "açık" ise o pitch'te ve o beat'te başlayan nota vardır; eşleştirme
  1e-6 beat toleransıyla yapılır. Uzun bir nota da adımı açık gösterir.
- `toggleStep` açık adımda aynı pitch/başlangıçtaki **bütün** notaları siler.
  Kapalı adımda 0.25 beat'lik, döngü sonunu aşmıyorsa kırpılan bir nota ekler
  (velocity 0.8). Döngü sonunu aşan adımda değişiklik yapmaz.
- `cycleStepVelocity` yalnız açık adımda çalışır: 0.4 → 0.7 → 1.0 → 0.4.
  Aynı adımda başlayan bütün notalar birlikte değişir; 0.8 gibi ara bir değer
  döngünün başına (0.4) döner.
- Her iki düzenleme de `id` ve `lengthBeats` alanlarını korur, sonucu
  `model::sortNotes` ile kanonik sıraya koyar ve `maxPatternNotes` sınırını
  aşmaz.

### Bileşen — `apps/m3/src/StepGridComponent.h/.cpp`

`phree_m3` hedefinde, JUCE ile çizilen tek bir `Component`:

- `setPattern (const model::Pattern&, double beatsPerBar)` görünümü tazeler.
- `std::function<void (model::Pattern)> onEdited` her tıklamada düzenlenmiş
  pattern'i sahibine verir; bileşen projeyi değiştirmez.
- 4 satır (`C4 D4 E4 F4`), `stepsInBar` sütun; hücreler panel genişliğine
  yayılır, yatay kaydırma yoktur. Yükseklik `stepGridHeight = 88` px.
- Üstte `BAR n/m` etiketi ve `<` / `>` düğmeleri; bar sayısı
  `barsInPattern`'dan gelir ve pattern kısalınca seçili bar kırpılır.
- Sol tık `toggleStep`, sağ tık `cycleStepVelocity`. Sürükleyerek boyama
  yoktur. Değişiklik yoksa `onEdited` çağrılmaz.
- Renkler yalnız `M3Theme.h` üzerinden okunur; yeni tema değişkeni yoktur.

### Piano roll bağlantısı

- Header'a `STEPS` düğmesi eklendi; varsayılan gizli, pattern yokken kapalı.
- Izgara görünürken `gridArea()` ve `keyboardArea()` alttan 88 px ayırır;
  ızgara nota ızgarası ile velocity şeridinin arasına girer. Velocity şeridi
  en altta kalır.
- `PianoRoll::setPattern()` ve `commit()` ızgaraya da pattern'i iletir;
  undo/redo sonrası `MainComponent` piano roll'u yeniden beslediğinde ızgara
  doğru durumu gösterir.
- `onEdited` → `pattern_ = ...; commit();`. `commit()` mevcut
  `onPatternEdited` yolunu kullanır; `MainComponent` bunu tek
  `model::SetPattern` olarak yazar. Yeni komut yolu, yeni kalıcılık anahtarı
  veya model alanı yoktur.

### Kapsam ve bilinçli sınırlar

- **Davul rack eşlemesi yok.** Satırlar sabit pitch'lerdir (60/62/64/65);
  sesi track'in enstrümanı belirler. Sample ataması veya nota→sample tablosu
  eklenmedi.
- **Swing, olasılık, step uzunluğu ve adım başına pitch seçimi yok.**
  Izgara yalnız 16'lık adımlar ve dört sabit satır bilir.
- **Yeni pencere/panel yok**: ızgara piano roll'un içinde, açılır-kapanır bir
  alt bölümdür.
- **Model değişmedi**: yeni clip türü, yeni model alanı veya yeni kalıcılık
  anahtarı yok. Mevcut `Pattern`/`Clip` modeli kullanılır.
- Ses thread'ine, SPSC kuyruklarına, render yoluna ve PDC'ye dokunulmadı.
- Yeni bağımlılık yok.

## Testler

`apps/m3/tests/step_grid.cpp` (`m3_unit`, 155/155; 5 yeni):

- `step_grid_toggles_notes_on_and_off` — satır 0 adım 0: ekle → 60 pitch'te
  0.0 beat'te 0.25 beat'lik nota, velocity 0.8; tekrar toggle → nota yok;
  `id` ve `lengthBeats` değişmez.
- `step_grid_maps_bars_and_time_signatures` — 3/4'te `stepsInBar == 12`;
  bar 1 adım 0 → 3.0 beat, bar 1 adım 11 → 5.75 beat; 6 beat'lik pattern
  3/4 ve 4/4'te 2 bar.
- `step_grid_velocity_cycles_and_only_when_on` — kapalı adımda no-op; açık
  adımda 0.8 → 0.4 → 0.7 → 1.0 → 0.4.
- `step_grid_toggle_off_removes_longer_notes` — 0.0'da 1 beat'lik 60 notası
  varken adımı kapatınca nota silinir.
- `step_grid_keeps_pattern_valid` — karışık ekleme/velocity döngüsünden sonra
  `model::isValid` ve kanonik sıra korunur.

`ctest -C Release` **11/11** geçti. Golden render
**`golden render: 192000 samples, hash d3ba07cd1e41de87`** — değişmedi
(ızgara render yoluna girmiyor). `phree_m3` Release hedefi derlendi; yeni
kaynaklarda uyarı yok.

## Pencere doğrulaması

**29 Ekim, kurulu Release (kopya proje).** Snare `S1` seçildi → CLIP →
`STEPS`: ızgara `BAR 1/1` ile açıldı; varsayılan olarak kapalıydı. C4
satırının 2. adımına sol tık: nota sayısı 2 → 3 (`piano roll: 3 notes`); aynı
hücreye tekrar tık: 3 → 2. Sağ tık aynı hücrede velocity'yi
0.8 → 0.4 → 0.7 → 1.0 döndürdü; hücre rengi sırasıyla `(185,130,69)` →
`(139,99,56)` → `(173,122,66)` → `(209,146,76)` ölçüldü. Eklemeden sonra
CTRL+Z tek adımda 2 notaya döndü (`undo: SetPattern`).

Denenmeyenler: `BAR 2` gezinmesi (çok barlı pattern), 3/4'te 12 sütun ve
CTRL+SHIFT+Z; bunlar başsız testlerde kapsanıyor.

## Sıradaki

Sıradaki ADR numarası: **0092**.
