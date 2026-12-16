# 0106 — Canlı arpeggiator

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Adım zamanlaması, modlar, gate,
gecikme, kalıcılık ve undo başsız testlerle doğrulandı. **Pencere denenmedi**, ses
kulakla dinlenmedi.

## Sorun

TOOLS → Arpeggiate notaları bir kez yazıyordu. Tutulan akoru canlı çalan bir araç
yoktu (checklist 4).

## Karar

- `ArpInstrument`, track'in `NoteInstrument`'ını sarar; ayrı MIDI grafiği veya
  soyutlama yok. Sampler, Pluck, Grain, Drum Rack, PhlySynth ve VST3'te aynı çalışır.
- Arp kapalıysa sarmalayıcı kurulmaz; o track'in sesi birebir aynı kalır.
- Adımlar timeline sıfırından sayılır ve adım numarasından hesaplanır, kesirli adım
  uzunluğu birikmez. Izgaradaki nota kendi adımında, ızgara dışındaki canlı nota
  sonraki adımda başlar.
- Modlar Up, Down, Up+Down, Random. Random sabit tohumla başlar. Oktav 1–4, hız
  1/4–1/32, gate %5–100. Nota bırakılınca son adım gate'ini bitirir.
- Gecikme enstrümanınkidir, PDC değişmez.
- Ayarlar `Track::arp` metni (şema v23), komut `SetTrackArp`, tek undo, motor yeniden
  kurulur. Boş metin kapalı demektir.

## Sınırlar

Yerleşik kick/snare/hat/bass `SamplerNode` kullanır, arp yoktur. Tempo motor kurulurken
okunur. Latch, swing, adım deseni, otomasyon yoktur. En fazla 16 tutulan nota. Random
sırası yeniden konumlanınca baştan başlamaz, yani döngüde aynı sıra tekrarlanmaz.

Sıradaki ADR numarası: 0107.
