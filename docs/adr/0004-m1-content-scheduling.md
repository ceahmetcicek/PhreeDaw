# 0004 — M1 içerik zamanlaması: müzikal beat, bar sınırında tempo

Durum: **Kabul edildi** (M1 entegrasyonu)

## Karar

`Session` (`apps/m1`), model clip'lerini ses grafına şu kurallarla bağlar:

- **Yerleşim build anında müzik zamanına çevrilir.** `Clip::placement.start`
  ve `length` modelde örnektir; `build()` bunları proje temposundaki beat'e
  çevirir ve clip'in müzikal çapası olarak saklar. Model şeması hâlâ örnek
  tabanlıdır (M4'e kadar değişmez), ama tempo değiştiğinde clip beat ızgarasıyla
  birlikte hareket eder; bu, bir DAW'ın arrangement davranışıdır.
- **İçerik müzikal zamandadır.** `ClipContent::notes[i].beat`, clip başlangıcına
  göre beat'tir. İçerik her `lengthBeats` beat'te bir tekrarlanır ve clip'in
  müzikal uzunluğu bitene kadar sürer. Bir döngüdeki nota `[0, lengthBeats)`
  dışındaysa yok sayılır (sarılmaz).
- **Beat↔örnek haritası tempo değişiminde yeniden çapalanır.** Ses thread'i
  `anchorSample_ / anchorBeat_` çiftini tutar; bir notanın örneği
  `anchorSample + (beat - anchorBeat) * samplesPerBeat` ile bulunur. Tempo
  değişimi tam o örnekte çapayı günceller, böylece desenin fazı korunur:
  değişimden sonraki vuruş, değişim anındaki beat'ten devam eder; ızgara
  sıfırdan yeniden hesaplanmaz. Bu, blok boyutundan bağımsızdır (çapa sabit,
  örnek konumları tamsayı farklardan gelir).
- **Canlı tempo isteği bar sınırına kuantize edilir.** `Session::requestTempo()`
  mesaj thread'inden kilit-siz SPSC halkasına yazar. Ses thread'i bloğun
  başında en son isteği alır, müzikal konumdan **bir sonraki barı** hesaplar ve
  o örnekte uygular. Bar uzunluğu session metresinden gelir:
  `numerator * 4 / denominator` quarter-note beat (4/4 → 4, 3/4 → 3,
  6/8 → 3, 7/8 → 3.5). Blok gerekirse tam bar örneğinde bölünür, böylece
  değişim blok kenarına değil bara düşer. Transport duruyorsa istek hemen
  uygulanır. Doğrudan `setTempo()` yalnızca `process()` çalışmıyorken
  kullanılır; o da çapayı korur. Metre proje verisidir (`.phd` v2
  `timeSignature`); `Session::build()` proje metresini alır. `--time-sig`
  yalnızca dinleme için session override'ıdır, dosyaya yazılmaz. Metre
  değişimi eski ızgaraya bekleyen tempoyu iptal eder.
- **Loop ve Launch M1'de yok sayılır.** `Loop` noktaları, `LaunchProps`
  (quantize/legato/scene) M3'ün işidir.
- **Liste sınırlıdır.** Olay listesi 65536 olayla sınırlıdır; aşan proje
  `build()` tarafından reddedilir. Ses iş parçacığında sınırsız tarama veya
  allocation yapılmaz.

Durmuş transport sessizdir ama saat ilerlemeye devam eder (M0 `Engine` ile
aynı davranış). Çalma→durma geçişinde tüm sampler'lara `allNotesOff()` gider ve
bekleyen bar değişikliği iptal edilir.

## Neden

- Bar sınırına kuantize etmek tek başına yetmez: notalar clip başlangıcından
  yeniden hesaplansaydı, değişimden sonraki downbeat kayardı. Faz koruyan
  beat↔örnek çapası, "tempo değişimi müzikal duyulur" koşulunun ön şartıdır.
- Örnek konumu blok anında çözülür; böylece henüz zamanlanmamış her nota yeni
  tempoyu izler ve sample-accurate kalır (kural 3).
- Çapa tabanlı harita, blok başına beat biriktirmediği için blok boyutu
  değişse de aynı örnekleri üretir; FP birikimi yoktur.
- Bar hedefi mutlak örnek olarak saklanır; blok bölme kararı hangi blok
  boyutunda olursa olsun aynı örneğe düşer.

## Sonuçları

- `apps/m1/src/Session.cpp` — `build()`, `process()`, `drainTempoRequests()`,
  `scheduleSegment()`.
- Golden hash block 512'de tanımlıdır ve sabit tempolu projede değişmedi;
  hash blok sırasına duyarlı olduğu için **block bağımsızlığı hash ile değil,
  örnek örnek karşılaştırmayla** test edilir (`apps/m1/tests/main.cpp`).
- Testler: faz sürekliliği (120→60 geçişinde vuruşlar 47488, 95488, ...),
  bar kuantizasyonu (istek bir beat sonra, değişim tam barda ve downbeat
  değişim örneğinde), SPSC kuyruğu ve thread'ler arası smoke test.
- Bilinen M1 sınırları: seek'te tempo haritası olmadığı için müzikal konum
  `sample / samplesPerBeat` ile yaklaşık hesaplanır; zaman çizgisi içinde metre
  değişikliği yoktur (tek metre, `.phd` v2'de saklanır); sample-accurate tempo
  otomasyonu ve metre değişiklikleri M4'ün işidir. Cihaz örnek hızı değişince
  proje örnek konumları yeniden ölçeklenmez (şemada sample rate yok).
