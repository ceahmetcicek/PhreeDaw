# 0020 — Canlı tempo: bar sınırında faz koruyan değişim

Durum: **Kabul edildi** (M3)

## Karar

- `ClipLauncher::requestTempo(bpm)` eklendi. İstek SPSC ring yerine
  `std::atomic<double>` ile taşınır: transport dururken ring temizlendiği
  (`clearTracks`) için tempo isteği orada kaybolurdu; atomik son değer
  yarışmasız ve allocation'sızdır.
- Değişim **bir sonraki bar sınırında** uygulanır; blok o sample'da bölünür.
  Bar hedefi müzik zamanından hesaplanır:
  `beat = anchorBeat + (sample - anchorSample) / samplesPerBeat`.
- Uygulama anında:
  - yeni `samplesPerBeat` hesaplanır,
  - her çalan track'in `startSample`'ı, o ana kadarki **elapsed beat** korunacak
    şekilde yeniden ifade edilir (`newStart = S - elapsedBeats * newSPB`),
  - `anchorSample/anchorBeat` o sample ve beat'e taşınır.
  Böylece yeni notalar yeni tempoyu izler, faz sıçraması olmaz.
- Quantize/bar hedefleri artık sample-0'a göre değil, anchor üzerinden müzik
  zamanında hesaplanır (`nextBoundaryForBeats` → `beatAt`/`sampleAtBeat`).
  Sabit tempoda davranış eskisiyle aynıdır; tempo değişince ızgara kaymaz.
- UI: transportta `LinearBar` tempo slider'ı (60–200 BPM). Sürükleme sırasında
  her değer canlı `requestTempo` ile gönderilir; bırakınca `SetTempo` komutu
  bir kez çalışır (undo + `.phd`) ve oturum kaydedilir. Arrangement motoru beat
  grid'ini build anında sabitlediği için "tempo kirli" işaretlenir ve bir
  sonraki Arrangement görünümüne geçişte yeniden kurulur; canlı session
  sırasında callback sökülmez. Slider yalnız Session View'da etkindir.
- Undo/redo: `EditSnapshot` tempo içerir. Tempo geri alınırsa yeni değer canlı
  istenir, arrangement yeniden kurulur ve slider senkronlanır.

## Neden

M3'ün son eksiği "canlı tempo"ydu. M1'deki çözümün (bar sınırı + beat↔sample
anchor, ADR 0004) aynısını launcher'a taşımak, yeni bir zaman modeli icat
etmeden doğru davranışı verir: notalar sample-accurate kalır, tempo değişimi
duyulur biçimde bara oturur ve desen fazı korunur.

Tempo isteğini atomik tek değer olarak taşımak, durmuş transportta da çalışmasını
sağlar ve ring kapasitesini launch istekleri için boş tutar.

## Bilinçli sınırlar

- Değişim anında **kuyrukta bekleyen** launch/stop isteklerinin
  `pendingSample`'ı mutlak sample olarak kalır; yeni ızgaraya taşınmaz. Tipik
  kullanımda tempo isteği bir sonraki barla aynı sınıra düşer.
- Metre değişimi yoktur; `beatsPerBar` build anında sabittir.
- Arrangement playback canlı tempo almaz: tempo değişince kirli işaretlenir ve
  görünüme geçişte yeniden kurulur; bu kısa rebuild aralığında ses kesilebilir.
  Slider arrangement görünümünde kapalıdır.
- Tempo değişimi bar sınırına kuantize edilir; "hemen" uygulanmaz.
- Tempo otomasyonu/haritası, tempo değişiminde proje sample konumlarının
  yeniden ölçeklenmesi yoktur (şemada sample rate yok).
- Undo edilen tempo da bir sonraki barda duyulur (model hemen değişir).

## Sonuçları

- `ClipLauncher` — `requestTempo`, `beatAt`, `sampleAtBeat`, `nextBarSample`,
  `applyTempoAt`; `nextBoundaryForBeats` anchor tabanlı; process'te tempo
  sınırında blok bölme.
- `MainComponent` — tempo slider'ı, `commitTempo`, `syncTempoControl`,
  `EditSnapshot::tempo`, undo yolu; slider Session View'da etkin.
- `m3_unit` — 120 BPM'de çalan clip 60 BPM'e alınınca değişimin bar 96000'de
  uygulanması ve sonraki onset'lerin 97024 / 289024 olması (faz korunur,
  eski ızgaradaki 96512 çalmaz).
- Değiştirilmesi launcher zamanlama testlerini ve duyulan tempoyu etkiler.
