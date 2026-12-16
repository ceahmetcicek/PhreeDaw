# 0021 — Arrangement loop bölgesi: callback içinde kesintisiz sarım

Durum: **Kabul edildi** (M4 ilk dilimi)

## Karar

- `ArrangementPlayer::setLoopRegion(enabled, start, end)` eklendi. Bölge
  sample cinsindendir ve atomik alanlarla message thread'den audio thread'e
  geçer; çalarken değiştirilebilir.
- Çalma sırasında `position >= end` olduğunda transport `start`'a sarılır ve
  **aynı callback içinde** kalan örnekler oradan render edilir. Blok, loop
  out noktasında bölünür; dolayısıyla sarım blok kenarına yuvarlanmaz ve blok
  sonunda sessizlik oluşmaz.
- Sarım `applySeek()` kullanır: sampler'lar susturulur, transport ve aktif
  clip yayını güncellenir. Bu, loop dışına taşan tek-atış sample kuyruklarının
  kesilmesi anlamına gelir (bilinçli; voice taşıma yok).
- Etkin ama geçersiz/boş bölge (end <= start) sarım yapmaz. Bölge
  arrangement uzunluğunun ötesine taşarsa `end` uzunluğa clamp edilir.
  Loop etkinken playhead out noktasının ötesindeyse blok başında in noktasına
  çekilir.
- UI (Arrangement View):
  - `I` → loop in = playhead,
  - `O` → loop out = playhead,
  - `SHIFT+L` → transport loop aç/kapat.
  In/out tuşları bölgeyi otomatik açar; geçersiz nokta bir bar uzunluğunda
  tamamlanır. Bölge timeline'da vurgu rengiyle ve ruler'daki `LOOP` çizgisiyle
  gösterilir.
- Bölge **model verisi değildir**: `.phd` şeması değişmedi, undo/redo
  kapsamında değil, yeniden açılışta kapalı başlar. Arrangement yeniden
  kurulduğunda (clip düzenlemesi, tempo) bölge clamp edilerek yeniden uygulanır.

## Neden

Loop bölgesi M4'ün ilk görünür transport özelliği. Bölgeyi hemen `Project`
şemasına eklemek; komut, şema sürümü, undo ve migration işi gerektirirdi.
M4'ün çıkış koşulu düzenleme ve jam capture olduğu için bölgeyi önce transport
durumu olarak tutmak, doğru çalma davranışını (sample-accurate, boşluksuz
sarım) küçük ve test edilebilir bir adımda verir.

## Bilinçli sınırlar

- Bölge `.phd`'ye yazılmaz; oturumlar arasında taşınmaz ve undo edilmez.
- Loop yalnız Arrangement'tadır; Session'da clip başına `Clip::loop` vardır.
- Sarım, çalan sample tail'lerini keser (`applySeek` → `allNotesOff`).
- Bölge bar'a snap edilmez; playhead'in bulunduğu sample kullanılır.
- Marker, automation ve tempo/metre haritası yoktur.
- Arrangement uzunluğu son clip'in bitişidir; loop bölgesi bunun ötesine
  uzatılamaz.

## Sonuçları

- `ArrangementPlayer` — `setLoopRegion`, atomik `loopEnabled/loopStart/loopEnd`,
  process içinde loop-aware blok döngüsü.
- `ArrangementView` — `setLoopRegion`, bölge boyama ve ruler işareti.
- `MainComponent` — `I` / `O` / `SHIFT+L`, bölge clamp'i, yeniden kurulumda
  yeniden uygulama, durum satırı.
- `m3_unit` — `[bar, 2 bar)` bölgesinde 2 bar + 1000 örnek çalındığında
  playhead'in `bar + 1000` olması, sesin sarım sonrası sessiz olmaması ve
  transportun çalmaya devam etmesi.
- Bölge kalıcı olacaksa ayrı bir ADR ile `Project` şemasına taşınmalıdır.
