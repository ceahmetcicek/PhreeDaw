# 0063 — Export bit derinliği ve dithering

Durum: **Kabul edildi**

- FILE → *Export Format*: 16-bit, 24-bit (varsayılan), 32-bit float (WAV / AIFF;
  FLAC en çok 24-bit). Seçim ayarlarda saklanır; mixdown, loop bölgesi ve stem'ler
  aynı biçimi kullanır.
- *Dither when exporting 16-bit* (varsayılan açık): yazmadan önce TPDF dither
  (iki düzgün dağılımın toplamı, ±1 LSB tepe, DC yok, tohumlu). 24/32-bit'te
  uygulanmaz. Durum satırı biçimi ve dither'ı söyler; 32-bit float'ta clip uyarısı yok.
- Sınır: örnekleme oranı cihaz oranıdır (export'a özel yeniden örnekleme yok); MP3 yok.
