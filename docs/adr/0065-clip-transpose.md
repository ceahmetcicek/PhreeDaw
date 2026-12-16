# 0065 — Audio clip transpoze (pitch shift)

Durum: **Kabul edildi**

- `ClipWarp::transpose` (yarım ton, −48…+48), şema **v16** (`warp` nesnesinde
  `"transpose"`; v14–v15 dosyalar 0 ile açılır). Warp'tan bağımsız: clip uzunluğu
  ve konumları değişmez, yalnız perde.
- Render: warp ile aynı offline yol (Signalsmith Stretch, `setTransposeSemitones`);
  warp kapalıysa oran 1, anahtar tempoya bağlı değil (tempo değişince yeniden render yok).
- Arayüz: audio clip sağ tık → *Transpose* (±1 yarım ton, ±1 oktav, Original pitch);
  tek `SetClipWarp` undo adımı. Test: 440 Hz → +12 st ≈ 880 Hz, uzunluk aynı.
- Ayrıca: "this build reads versions 1 to 14" hata metni düzeltildi.
- Sınır: ince ayar (cent) ve formant koruma yok; değişince offline render kısa bir donma yapabilir.
