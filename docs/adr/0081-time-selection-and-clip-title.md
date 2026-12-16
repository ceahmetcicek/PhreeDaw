# 0081 — Timeline seçimi ve clip başlığı (tıklama yönlendirmesi)

Durum: **Kabul edildi ve uygulandı (28 Ekim).** Aralığın işlemleri (sil, böl,
loop, export) ve aralığı taşıma / kenarlarından büyütme model/komut testleriyle
ve pencerede doğrulandı; **tıklama yönlendirmesinin** otomatik testi yok —
başsız M3 testleri bir `ArrangementView` kurmuyor (aşağıdaki "Testler").
Ayrıntı `docs/STATUS.md`.

## Sorun

Arrangement'ta **playhead her tıklamada oynuyordu**: clip gövdesine basmak clip
sürüklemesi başlatıyor, boş lane'e basmak scrub ediyordu. Yani timeline'ı
*seçmek* mümkün değildi — kullanıcı nereye dokunsa playhead taşınıyordu
(28 Ekim'de pencerede görüldü).

Ableton'da aynı yerde iki ayrı hedef var: clip'in adının yazdığı **başlık
bandı** clip'i seçer (ALT panelde Clip View), altındaki **gövde** ve boş lane
ise zamanı seçer (ALT panelde timeline). PhreeDaw'da bu ayrım yoktu.

## Karar

### Tıklama neyi seçer

| Bölge | Seçilen | Detay şeridi |
|---|---|---|
| Track başlığı (isim sütunu) | o track | `DEVICE` |
| Clip'in başlık bandı (boyalı 14 px şerit, kısa clip'te yüksekliğin en çok %42'si) | o clip | `CLIP` |
| Clip gövdesi | zaman aralığı (clip seçimi düşer) | değişmez |
| Boş lane | zaman aralığı | değişmez |
| Cetvel (bar numaraları, scrub şeridi) | playhead | — |

- **Yalnız cetvel seek eder.** Lane'e yapılan hiçbir tıklama playhead'i
  kımıldatmaz; böylece "seçmek" ile "konumlanmak" ayrıldı. Clip taşıma, trim
  ve fade tutamaçları başlık bandında ve kenarlarda kaldığı için sürükleme
  davranışı değişmedi.
- **Zaman aralığı view durumudur.** Modelde karşılığı yok, projeye yazılmaz,
  undo adımı üretmez: aralık yalnız durum satırında
  (`selection: BAR 001 - 002 · 1.875 s`) ve lane'lerin üzerindeki accent
  tonunda görünür. Sürüklemeden bırakılan tek tık aralık bırakmaz
  (start == end → temizlenir).
- **Durum satırı iki şeyi söyler:** aralığın nerede olduğunu **bar** olarak ve
  ne kadar sürdüğünü **saniye** olarak. Bar, cetvelle aynı sayımı kullanır
  (`samplesPerBar`); süre cihaz örnekleme oranıyla bölünür ve 10 s'nin altında üç
  ondalık, üstünde bir ondalık gösterilir. Export ve loop uzunluğu bu iki
  sayıdan okunur.
- **Tek seçim.** Clip seçmek aralığı, aralık seçmek clip seçimini bırakır;
  ALT şerit her zaman tek şeyi anlatır.
- Aralık düşünce durum satırı yalnız **`selection:` ile başlıyorsa** temizlenir.
  Böylece bir take/undo mesajı ("`clip: duplicated`", "`undo: ...`") clip'e
  tıklanınca silinmez.

### Neden ayrı bir "aralık" modeli yok

Tek clip modeli (AGENTS kural 5) bozulmuyor: aralık bir clip değil, bir
seçimdir. Aralığı bir işleme bağlamak (sil, kopyala, loop'a al, böl)
gerektiğinde komutlar zaten `Placement` aralığıyla çalışıyor; seçim `Command`
üreten yola bağlanır (aşağıdaki "Aralık ne yapar") ve her işlem tek undo
adımıdır. **Taşıma/büyütme ise model üretmez** — yalnız `TimeRange` değişir;
bu yüzden undo'ya da girmez (aşağıdaki tutamaç bölümü).

### Aralığı taşımak ve büyütmek (tutamaçlar)

Aralık seçildikten sonra **kaybolmaz**: Ableton'daki gibi bandın kendisi bir
tutamaçtır. Basış noktasının aralığa göre yeri, hangi jestin başlayacağını
belirler (`ArrangementView::rangeKindAt`):

| Basılan yer | Jest | Kural |
|---|---|---|
| Bandın içi (kenarlar hariç) | **Taşı** | Tutulan örnek fare altında kalır; uzunluk değişmez, aralık 0'ın altına inmez (orada durur) |
| Başlangıç kenarı (±4 px) | **Baştan büyüt/küçült** | Yalnız başlangıç oynar; bitişin bir örnek önünde durur, 0'ın altına inmez |
| Bitiş kenarı (±4 px) | **Sondan büyüt/küçült** | Yalnız bitiş oynar; başlangıcın bir örnek ardında durur |
| Bandın dışı | Yeni seçim | Sürükleme yeni aralık kurar (eski aralık düşer) |
| Bandın içinde, sürüklemeden bırakma | Aralığı düşür | Tek tık seçim bırakmaz (aynı kural clip'te de geçerli) |

- **Tutamaçlar görünür.** Aralığın iki kenarına, lane'in üstüne ve altına
  3×9 px'lik accent düğmeler çizilir; fare kenara gelince
  `LeftRightResizeCursor`, bandın içinde `DraggingHandCursor` olur. Jest,
  imleç şekline bırakılmaz.
- **Clip başlık bandı aralığa verilmez:** `rangeKindAt` önce clip'in başlık
  bandında olup olmadığına bakar; orada basmak clip'i seçer (yukarıdaki
  tablo), aralık jestini başlatmaz.
- **Taşıma/büyütme model üretmez.** Yalnız `TimeRange` view durumu değişir;
  undo adımı yoktur, proje kirlenmez (`dirty` değişmez). Sürükleme bittiğinde
  durum satırı bir kez güncellenir.
- **Matematik test edilebilir yerde:** taşıma ve kenar kuralları GUI'siz saf
  fonksiyonlardır (`movedRange`, `resizedRange`) — `RangeEdit.{h,cpp}`.

### Aralık ne yapar

| İşlem | Kısayol / yol | Sonuç |
|---|---|---|
| Aralığı sil | DELETE / BACKSPACE | Her track'te aralığın kapsadığı zaman silinir: içindeki clip gider, taşanı kırpılır, iki kenarı aşan clip baş + yeni kuyruk olur (`DeleteTime` grubu) |
| Aralığın kenarlarında böl | CTRL+E | Aralığın iki kenarından geçen her clip o kenarda kesilir, ses yerinde kalır (`SplitRange` grubu) |
| Aralıktan loop kur | CTRL+L | Transport loop'u tam aralık olur ve açılır (`SetLoopRegion`, ADR 0045 ile aynı komut) |
| Aralığı export et | FILE → Export Selection... | Offline mixdown yalnız aralık kadar; `exportMixdown` artık bölge parametresi alıyor (loop export'u da aynı yolu kullanıyor) |

Hepsi **tek undo adımı**: silme ve bölme `CommandGroup`, loop zaten tek
`SetLoopRegion`. Üçü de aralık boşken çalışmaz; DELETE aralık yokken eskisi
gibi seçili clip'i siler, CTRL+E playhead'te böler, CTRL+L seçili clip'in
aralığını loop yapar.

Bölme/silme mantığı `apps/m3/src/RangeEdit.{h,cpp}` içinde saf fonksiyonlar
olarak durur (GUI yok), böylece başsız test edilebiliyor: `rangeDeleteSteps`
aralığı temizlemek için zaten var olan `spanClearingSteps`'i (ADR 0051'in
"bırakılan kazanır" cerrahisi) track track çalıştırır; `rangeSplitSteps` her
clip'in aralık uçlarındaki parçalarını tek geçişte üretir (`SetPlacement` +
`AddClip`), böylece adımlar uygulanmadan önce de doğru id'lerle kurulur.

## Testler

- **Tıklama yönlendirmesinin otomatik testi yok.** `apps/m3/tests` başsız
  (GUI'siz) çalışıyor: M3 testleri `ArrangementView` gibi bir
  `juce::Component` kurmuyor, JUCE GUI başlatmıyor. Bu kısım bu koşumda
  ölçülemez; test uydurmak yerine pencere koşumu yapıldı. Aralığın işlemleri
  GUI'siz saf fonksiyonlara (`RangeEdit`) ayrıldığı için test edilebiliyor
  (aşağıdaki üç test).
- Pencere (28 Ekim, kurulu Release, tek örnek):
  - track başlığına tık → `Track MIDI`, `DEVICE` sekmesi (`none - right-click
    the track header to choose one`), clip seçimi düştü;
  - Snare S2'nin **başlık bandına** tık → `S2 · Half`, `CLIP` sekmesi, piyano
    rulosu; eski `selection:` satırı temizlendi;
  - Snare gövdesinden 1 bar sürükleme → `selection: BAR 001 - 002`, playhead
    `BAR 001 BEAT 1.1`'de kaldı;
  - cetvele tık → `BAR 003 BEAT 4.1` (yalnız cetvel seek ediyor).
- Pencere (işlemler, 28 Ekim, projenin bir **kopyası** üzerinde): Snare
  gövdesinden `BAR 001 - 002` seçildi → CTRL+L `loop: from BAR 001 - 002`,
  CTRL+E `selection: split at the edges of BAR 001 - 002`, DELETE
  `selection: deleted BAR 001 - 002`; üç CTRL+Z sonrası proje dosyası
  başlangıçtakiyle **bayt bayt aynı** (`diff` boş). Ayrıca aralık seçiliyken
  FILE → Export Selection... ile `range-export.wav` yazıldı: 48 kHz, 24-bit,
  stereo, **89 999 frame** (bir bar: 1.875 s) ve durum satırı
  `export: wrote range-export.wav · 1.9 s · ... 24-bit`.
- Yeni otomatik testler (`m3_unit`): `deleting_a_time_range_trims_splits_and_removes_in_one_undo`
  (dört track: aralığı iki kenardan aşan clip baş+kuyruk olur, tamamen içindeki
  silinir, yalnız başını aşan kırpılır, dışarıdaki dokunulmaz; tek undo
  `serialise` eşitliği), `splitting_a_time_range_cuts_clips_at_both_edges`
  (aralığı boydan boya geçen clip üç parça, offset'ler zincirleme, kenar içinde
  kalmayan clip'e dokunulmaz, undo eşit), `a_range_with_nothing_under_it_has_nothing_to_do`
  (boş/o aralıkta adım üretilmez → undo adımı açılmaz),
  `a_dragged_time_range_keeps_its_length_and_its_edges` (taşıma uzunluğu
  korur ve 0'da durur; iki kenar tutamacı yalnız kendi kenarını oynatır, aralığı
  boşaltmaz, boş aralıkta hiçbir şey yapmaz).
- Pencere (tutamaçlar, 28 Ekim, kurulu Release): boş lane'de 280 px'lik
  sürükleme → `selection: BAR 010 - 013 · 6.094 s`. **Gövde** 200 px sola →
  `selection: BAR 011 - 014 · 6.094 s` (süre **birebir** aynı, iki kenar birlikte
  kaydı). **Sol kenar** 100 px sola → `selection: BAR 010 - 014 · 8.438 s`
  (bitiş aynı, süre 2.344 s arttı). **Sağ kenar** 100 px sağa →
  `selection: BAR 013 - 017 · 6.094 s` (başlangıç 13'te kaldı, süre 3.750 s'den
  6.094 s'ye çıktı). Üç jest de durum satırının bar ve saniye değerleriyle
  doğrulandı. Yanlışlıkla kenarın 8 px uzağına basıldığında yeni seçim başladı —
  ±4 px isabet alanı beklendiği gibi çalışıyor.
- `ctest` **11/11**, derleme çıkış 0; M3 **132/132** (4 yeni test).

## Sınırlar

- Kenar tutamaçları **±4 px**'lik bir isabet alanıdır; çok yakınlaştırılmış
  görünümde iki tutamaç çakışabilir (önce başlangıç kazanır). Kenar, çizilen
  çizgiye birkaç piksel uzak basılırsa yeni seçim başlar — pencerede 8 px
  uzakta basıldığında tam olarak bu oldu.
- Taşıma/büyütme **undo'ya girmez**: aralık view durumudur, geri alınacak bir
  model değişikliği yoktur (CTRL+Z son işlemi geri alır, aralığı değil).
- Aralık clip sınırlarına snap edilmez; ızgara adımı (`CTRL+1 / CTRL+2`) neyse
  seçim uçları ona yuvarlanır (diğer sürüklemeler gibi).
- "Seçili aralığı çal" / döngüde çalma / aralığa yapıştırma yok; aralık loop'a
  alınınca (CTRL+L) çalma yine transport'un loop kuralına uyar.
- Export aralığı **kuyruk eklemez**: dosya tam olarak aralık kadar (`end - start`
  frame), loop region export'uyla aynı kural.
- Başlık bandı **piksel** ölçüsüdür (14 px, en çok %42): çok kısa clip'te gövde
  birkaç piksele iner, o zaman gövdeye tıklamak zorlaşır; yakınlaştırma
  (CTRL+tekerlek) çözüm olarak kalır.
- Zaman aralığı yalnız Arrangement görünümünde var; Session View ve Mikser'de
  karşılığı yok.
