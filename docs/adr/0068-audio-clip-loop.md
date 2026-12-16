# 0068 — Audio clip loop: örnek dilimini placement boyunca tekrarlamak

Durum: **Kabul edildi**

## Karar

- Audio clip'lerde `Clip::loop` artık **çalınıyor**. `AudioClipNode::Segment`
  bir loop dilimi taşır (`loopStart`, `loopEnd`, içerik sample'ı);
  `ArrangementPlayer::build()` bunu clip'ten doldurur.
- Davranış: segment `offset`'ten başlar, `loopEnd`'e ulaştığında `loopStart`'a
  sarar ve placement boyunca `[loopStart, loopEnd)` dilimini çevirir.
  `offset >= loopEnd` ise dilime hiç ulaşılmaz, o clip eskisi gibi baştan sona
  çalar (Live'daki aynı kural: başlangıç loop sonundan sonraysa döngü yok).
- **Dikiş çapraz geçişle yumuşatılır.** Her turun son `fadeSamples` (32)
  sample'ı, loop sonrasındaki sesi (`loopEnd .. loopEnd+32`) söndürürken dilim
  başını (`loopStart ..`) açar. Dosya `loopEnd`'de bitiyorsa kuyruk tarafı
  sessizdir — sert kesme yerine kısa bir fade olur. Dilim iki fade'den kısaysa
  (`loopEnd - loopStart <= 2 * fadeSamples`) çapraz geçiş yapılmaz, sert sarar.
- Loop değerleri **çalınan buffer'a** göredir: warped clip'te warp render'ı,
  düz clip'te dosya. Sample editörü (ADR 0046) zaten aynı buffer'ın
  sample'larında çalışıp LOOP'u o aralıktan yazıyor, yani ekranda işaretlenen
  bölge ne ise duyulan o.
- Audio thread'de tahsis/kilit yok (AGENTS.md kural 1): faz, **blok başına bir
  modulo** ile hesaplanır (sample başına değil), sonra her sample'da bir artar.
  Segment `start/offset/gain/fade` davranışı değişmedi; loop kapalıyken yol
  birebir eski kod.

## Neden

`Clip::loop` M1'den beri modelde, ve notalı (pattern/MIDI) clip'lerde ADR 0016
ile çalınıyordu; audio clip'lerde ise sample editörünün **LOOP** düğmesi
değeri yazıyor, CLIP sekmesi bölgeyi çiziyor ama motor onu okumuyordu. Yani
arayüzün vaat ettiği, duyulmayan bir kontrol vardı (STATUS §5'te açık madde).
Sesi olmayan bir düğme, eksik bir özellikten daha kötüdür: kullanıcı
"çalışmıyor" diye düşünür.

Warp ile aynı yolu kullanmak (segment kurulurken bir kez, çalarken hiç
bölmesiz) loop'u bedava yapıyor; `AudioClipNode` zaten sample-accurate segment
okuyor, loop onun örnek indekslemesinin bir kuralı.

## Bilinçli sınırlar

- **Session View** audio clip çalmıyor (kullanıcı kararıyla arka planda), bu
  yüzden launcher'da audio loop yok; aynı clip Arrangement'ta çalınır (tek
  clip modeli).
- `offset` loop sonunun ötesindeyse sarma **olmaz** (yukarıdaki kural). Loop'u
  duymak için clip'in başlangıcı loop sonundan önce olmalı.
- Warp render'ı yoksa (dosya çok kısa ya da warp kapalı) loop indeksleri ham
  dosyaya göre kayabilir; bu `offset`/`length` için zaten var olan durumdur.
- Clip `gain`/`fade`'leri placement kenarlarına uygulanır, **her tura değil**:
  loop içi yumuşatma yalnız dikiş çapraz geçişidir.
- Loop noktaları tempo değişiminde warp'lı clip'te ölçeklenir (ADR 0045
  yolu), düz audio'da yerinde kalır — saniye cinsinden kaldığı için doğru
  olan budur.

## Sonuçları

- `apps/m3/src/AudioClipNode.h` / `.cpp` — `Segment::loopStart/loopEnd`, faz
  yürütücüsü ve dikiş çapraz geçişi.
- `apps/m3/src/ArrangementPlayer.cpp` — audio segmentine clip loop'unun
  geçirilmesi (warped/düz buffer seçiminden sonra).
- `m3_unit` — `audio_clip_loop_repeats_its_slice_inside_placement` (sarma,
  ikinci tur, dilim başının temiz başlaması, dikişin karışım olması),
  `audio_clip_loop_only_wraps_when_the_offset_reaches_the_loop_end`
  (`offset` sonrası sarma yok, iki fade'den kısa dilim de sarar).
- Davranışı değiştirmek bu iki testi ve `ctest` 11/11'i etkiler.
