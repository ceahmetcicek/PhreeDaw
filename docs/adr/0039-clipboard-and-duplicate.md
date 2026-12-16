# 0039 — Kes / kopyala / yapıştır / çoğalt (clip ve nota)

Durum: **Kabul edildi** (kullanıcı: kopya bağımsız, CTRL+D duplicate, notalarda da)

## Karar

**Arrangement (clip):**
- CTRL+C / CTRL+X: seçili clip'i panoya alır; pattern içeriği o anki haliyle
  kopyalanır (sonraki düzenlemeler panoya sızmaz).
- CTRL+V: seçili clip'in track'ine (yoksa kopyalandığı track'e), playhead'e.
- CTRL+D: seçili clip'in hemen arkasına.
- `makeClipCopy`: pattern clip'ine **yeni, bağımsız** bir pattern (AddPattern +
  AddClip, tek undo adımı); audio clip aynı havuz dosyasını kullanır. Kopyanın
  session slot'u yok. Yer doluysa reddedilir (track'te clip'ler çakışmaz) —
  Ableton gibi üzerine yazma yok.

**Piano roll (nota):**
- Çoklu seçim: SHIFT+tık ekle/çıkar, boş alanda SHIFT+sürükle kutu seçimi,
  CTRL+A hepsi; seçili bir notayı sürüklemek tüm seçimi taşır / uzatır;
  DELETE seçimi siler; ESC önce seçimi bırakır, sonra kapatır.
- CTRL+C / X / V: tüm piano roll'lar için tek nota panosu. Yapıştırma:
  playhead pattern'deyse oraya (ızgaraya), değilse kopyalanan bloğun hemen
  arkasına; art arda yapıştırmalar uç uca dizilir.
- CTRL+D: seçim bloğunu (ilk başlangıçtan son bitişe, ızgaraya yukarı
  yuvarlanmış) hemen arkasına kopyalar; kopya seçili olur.
- Pattern sığmayan notalar için tam bar olarak uzar (en çok 64 bar); yine de
  sığmayanlar düşer. `insertNotes` / `noteBlock` saf fonksiyonlar, testli.

## Sınırlar

- Clip için çoklu seçim yok (tek clip).
- Yapıştırma/çoğaltma dolu yere yapılamaz.
