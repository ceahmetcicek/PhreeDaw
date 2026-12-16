# 0016 — Clip loop: modeldeki dilimi iki görünümde de çalmak

Durum: **Kabul edildi** (M3)

## Karar

- `Clip::loop` artık yorumlanıyor. Etkin ve geçerli bir loop, içeriğin
  `[loop.start, loop.end)` dilimini seçer; clip bu dilimi tekrar eder.
  - Session View'da dilim süresiz tekrarlanır.
  - Arrangement'ta dilim, `placement` boyunca tekrarlanır.
- `Loop` alanları **proje örnek hızında sample** cinsindendir; içerik ise
  **beat** cinsindendir. Dönüşüm her motorda `build()` sırasında bir kez
  yapılır (`loopWindowFor`, `apps/m3/src/ClipLoop.h`):
  `startBeat = loop.start / samplesPerBeat`, aynısı end için; sonuç
  `[0, lengthBeats]` aralığına clamp edilir.
- Etkin olmayan, boş, ters veya içerik dışına taşan loop **tüm içeriği**
  çalar. Bu, loop desteğinden önceki davranıştır; bozuk bir loop projeyi
  sessizleştirmez.
- Zamanlama: yalnız `[startBeat, endBeat)` içindeki notalar çalınır ve
  `startBeat` dilimin başına kaydırılır. Döngü uzunluğu
  `(endBeat - startBeat) * samplesPerBeat`'tir. Nota başlangıçları yine
  sample-accurate; blok bölme `SamplerNode` tarafından yapılır.
- UI (Arrangement View): seçili clip için
  - `[` loop başlangıcını playhead'in clip içindeki konumuna çeker,
  - `]` loop bitişini aynı şekilde ayarlar,
  - `L` loop'u açar/kapatır.
  Kenar tuşları loop'u otomatik açar. Değişiklik `model::SetLoop` komutuyla
  yapılır; undo/redo'ya girer, oturum kaydedilir ve iki motor da yeniden
  kurulur (loop zamanlamayı iki görünümde de değiştirir).
- Playhead clip dışındaysa veya içerik bir beat'ten kısaysa düzenleme
  reddedilir; loop en az bir beat uzunluğundadır.

## Neden

`Loop` alanı M1'den beri modelde ve `.phd` şemasında vardı, fakat iki motor da
yalnız `ClipContent::lengthBeats` kadarını çalıyordu. Loop'u modelde ikinci bir
"kısaltılmış clip" olarak temsil etmek (placement'ı değiştirmek) clip'in
görünen uzunluğunu ve arrangement yerleşimini bozardı; loop, placement'tan
bağımsız bir içerik penceresi olarak kalmalı.

Dönüşümü her motorda `build()` anında yapmak, çalma sırasında sample↔beat
bölmesi yapmamayı ve iki görünümün aynı pencereyi görmesini sağlar. Tempo
motor ömrü boyunca sabit olduğu için pencere de sabittir.

## Bilinçli sınırlar

- Loop noktaları sample cinsindendir; tempo değişirse aynı sample aralığı
  farklı bir beat dilimine denk gelir. M3'te tempo canlı değişebilir (ADR 0020),
  metre değişmez.
- Session View'da loop düzenleme UI'u yoktur; aynı clip Arrangement'ta
  seçilip düzenlenir (tek clip modeli sayesinde).
- Legato ve follow action hâlâ yoktur; `LaunchProps::legato` yalnız saklanır.
- Loop, clip'in placement'ını kısaltmaz; trim ile loop bağımsızdır.
- Loop noktaları içerik sınırlarına clamp edilir; içerik dışına taşan kayıtlı
  değerler sessizliğe değil tam içeriğe düşer.

## Sonuçları

- `apps/m3/src/ClipLoop.h` — `LoopWindow` ve `loopWindowFor()`.
- `ClipLauncher` / `ArrangementPlayer` — build'de pencere, çalmada dilim
  tekrarı; `loopWindow.active` değilse eski davranış birebir korunur.
- `MainComponent` — `[` / `]` / `L`, `SetLoop` komutu, iki motor rebuild'i,
  `EditSnapshot`'a `loop` alanı (undo yalnız loop değiştiğinde de motorları
  yeniler).
- `m3_unit` — launcher'da loop diliminin yalnız içindeki notayı çalması,
  loop kapalıyken tam içerik; arrangement'ta dilimin placement içinde
  tekrarı.
- Değiştirilmesi loop testlerini ve çalınan materyali etkiler.
