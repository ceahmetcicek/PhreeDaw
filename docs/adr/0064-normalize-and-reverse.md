# 0064 — Audio clip: normalize ve reverse

Durum: **Kabul edildi**

- Audio clip sağ tık → **Normalize (peak to 0 dB)**: clip'in çaldığı aralığın
  (offset..offset+length) tepe seviyesini bulur, clip gain'i 0 dB tepe olacak şekilde
  ayarlar (−60…+12 dB'ye kırpılır). Tahribatsız, tek `SetClipMix` adımı.
  Pencerede doğrulandı (tepe −1.5 dB → gain +1.5 dB).
- **Reverse**: Live gibi ters çevrilmiş bir kopya yazar
  (`<ad> (reversed).wav`, kaynağın yanına; olmazsa Belgeler/geçici klasör,
  32-bit float, cihaz hızı), havuza ekler ve clip'i aynı id ile ona çevirir: çalınan
  pencere aynalanır (`offset' = uzunluk − offset − length`), fade-in/out yer değiştirir.
  Tek undo adımı (AddAudioFile + RemoveClip + AddClip). Bu ortamda dosya yazılamadığı
  için pencerede **doğrulanmadı**.
- Sınır: warp'lı clip'te ters çevirme ham (warp'sız) sesi kullanır.
