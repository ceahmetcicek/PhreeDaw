# 0061 — Piano roll MIDI araçları

Durum: **Kabul edildi**

- Piano roll başlığında **TOOLS**: seçili notalara (seçim yoksa hepsine)
  - Transpose ±1 yarım ton / ±1 oktav (ayrıca ↑ / ↓, SHIFT ile oktav),
  - Humanize hafif / orta / güçlü (zamanlama 1/64–1/16, velocity %10–35; tohumlu,
    tekrarlanabilir),
  - Chord: majör/minör üçlü, maj7/min7, power chord, oktav,
  - Arpeggiate up / down / up-down: aynı vuruştaki notaları (akor) ızgara adımında diziye çevirir,
  - Legato: her notayı bir sonraki notanın başına kadar uzatır.
- Hepsi `PatternEdit`'te saf fonksiyon (testli), tek `SetPattern` = tek undo adımı.
- Sınırlar: canlı (gerçek zamanlı) MIDI efektleri / arpeggiator cihazı yok; ölçek
  kilidi ve akor önerisi yok.
