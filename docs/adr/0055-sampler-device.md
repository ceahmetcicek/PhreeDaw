# 0055 — Sampler cihazı (Device view kartı)

Durum: **Kabul edildi**

- `sample:` track'leri artık `SampleInstrumentNode` ile çalar (NoteInstrument):
  16 ses, önceden ayrılmış; olaylar tam örneğinde uygulanır (kural 3);
  start/end penceresi, kök nota, ADSR, **one-shot / gate**, gain; doğrusal
  interpolasyonla perde.
- Ayarlar `Track::pluginState` içinde `id=value` metni (şema değişmedi,
  `SetTrackPluginState` ile undo'lu; bir knob hareketi = bir adım). Canlı kopya
  `SamplerControls` atomikleri: düğüm her blokta okur, motor yeniden kurulmaz.
  Undo/redo atomikleri modelden yeniler.
- Device view'da zincirin önünde **SAMPLER** kartı: dalga formu (start/end
  gölgeli) + Start, End, Root (C3 = MIDI 60), Attack, Decay, Sustain, Release,
  Gate, Gain.
- Pencerede: kart göründü, Start %24'e çevrildi (pencere kaydı), Gate açıldı.
  Ses kulakla dinlenmedi. Test: gate/release, one-shot, start penceresi, state turu.

## Sınırlar
- Loop modu, warp, filtre, multisampling yok. Session View hâlâ basit sampler'ı çalar
  (ayarlar orada uygulanmaz). Dalga formunda start/end sürükleme yok (knob'la).
