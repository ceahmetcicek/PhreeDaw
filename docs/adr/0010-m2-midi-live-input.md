# 0010 — M2 MIDI klavye girişi ve pattern'e kayıt

Durum: **Kabul edildi** (M2 UI shell)

## Karar

- M2 tek bir MIDI giriş cihazı açar (transporttaki `MIDI IN` kutusu; açılışta
  ilk bulunan cihaz seçilir, `MIDI OFF` ile kapatılır). Cihaz değişimi
  message thread'de eski `MidiInput`'u kapatıp yenisini açar.
- **Canlı dinleme zaman çizelgesinin dışındadır.** MIDI note-on'ları kilit
  içermeyen bir SPSC kuyruğundan audio thread'e gider; orada seçili kanalın
  sample'ını çalan, `prepare()` sırasında ayrılmış ayrı bir `SamplerNode`'a
  verilir. Bu sampler'ın çıkışı `Session::process()` sonrası mikslenir.
  Böylece transport dururken de çalar ve `Session`'ın önceden hesaplanmış
  event listesine dokunmak gerekmez.
- Ses seviyesi `2^((pitch - kanal kökü)/12)` oranıyla çalınır; seçili kanal
  piano roll'un kanal kutusudur.
- **Kayıt:** MIDI thread'i ayrıca bir UI kuyruğuna `{pitch, velocity,
  timestamp, track}` bırakır. 30 Hz timer onu boşaltır; transport çalıyorsa
  ve `REC` açıksa olayın sample konumu zaman damgasından geri hesaplanır,
  dört beat'lik pattern içine katlanır ve 16'lık ızgaraya **aşağı** yuvarlanır
  (`quantiseRecordedBeat`). Aynı pitch aynı adımda zaten varsa yinelenmez.
- Kayıt sırasında pattern'e eklenen notalar Session'ı hemen yeniden kurmaz;
  aksi halde her nota canlı sesi keserdi. Notalar `REC` kapanınca veya
  transport durunca tek seferde timeline oturumuna alınır.
- Piano roll C2–C5 aralığına genişletildi (37 perde); tipik bir klavyenin
  orta C'si artık görünür ve düzenlenebilir.
- Not-off işlenmez: M1 kanal sample'ları tek atıştır (one-shot), voice buffer
  sonuna kadar çalar. Velocity note-on'dan alınır.

## Neden

- `m1::Session` event listesini `build()` sırasında hesaplar ve canlı nota
  sokmak için arayüzü yok. Motoru (`engine/`) veya M1 oturumunu canlı nota
  için büyütmek, donmuş real-time sözleşmelerini riske atardı. Ayrı izleme
  sampler'ı, kural 1–4'e dokunmadan aynı `dsp::SamplerNode`'ı kullanır.
- Tek cihaz, kuyrukların SPSC kalmasını sağlar; "tüm girişler" seçeneği
  birden çok producer thread'i getirirdi.
- Kaydı 16'lık ızgaraya yuvarlamak, mevcut step/piano-roll modeliyle
  (notanın süresi yok, sadece başlangıç beat'i var) tutarlıdır.

## Sonuçları

- `MainComponent` — canlı `SamplerNode`, iki `juce::AbstractFifo` kuyruğu,
  `MIDI IN` kutusu, `REC` düğmesi, mix ve kayıt drain'i.
- `StepContent` — `quantiseRecordedBeat()` ve `addRecordedNote()`; ikisi de
  headless test edilir.
- `apps/m2/tests/main.cpp` — quantisation, yinelenen nota reddi, geçersiz
  pitch/beat ve canlı sampler'ın ses ürettiği doğrulanır.
- Sınırlar: tek giriş, hotplug yenileme yok, not-off yok, kayıt yalnız
  transport çalarken. Canlı izleme artık seçili kanalın gain/pan/mute/solo
  değerlerini uygular (ADR 0011), ama ayrı bir `GainNode` üzerinden gider;
  track PDC'si yoktur (M2'de latency bildiren düğüm yok). MIDI clock/learn/CC
  yok. C2–C5 dışındaki notalar kaydedilir
  ve çalar ama editörde görünmez; piano roll kaydırması gelene kadar bu
  aralıkta çalmak gerekir.
