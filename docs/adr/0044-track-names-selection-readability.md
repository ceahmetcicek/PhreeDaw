# 0044 — Track adları, track seçimi, okunabilirlik ve ızgara

Durum: **Kabul edildi** (kullanıcı geri bildirimi, 26 Ekim 2026)

## Karar

- **Yeniden adlandırma:** `model::SetTrackName` (1–64 bayt, undo'lu; şema
  değişmedi — ad zaten kayıtlı). Track başlığına çift tık ya da sağ tık →
  "Rename" satır içi bir editör açar; ENTER/odak kaybı kaydeder, ESC vazgeçer.
  Ad motor girdisi değil: yeniden kurulum yok.
- **Otomatik ad:** yeni track enstrümanının *görünen* adını alır (VST3'te
  plugin adı; önceden anahtardan türetilip "Vst3:{…}" oluyordu). Enstrüman
  değişince ad hâlâ otomatikse ("Track N" ya da eski enstrümanın adı / "ad N")
  yeni enstrümanın adını alır, aynı undo adımında; kullanıcının yazdığı ad
  korunur. Adlar tekil tutulur ("Bass 2").
- **Track başlığı (Ableton alışkanlığı):** sol tık track'i seçer (başlık
  vurgulanır, Device view o track'i gösterir), sağ tık menüyü açar, çift tık
  adı değiştirir. Clip seçmek de o clip'in track'ini seçili yapar. Adlar
  büyük harfe çevrilmeden, yazıldığı gibi gösterilir.
- **Okunabilirlik:** `theme::font` tüm boyutları ×1.15 büyütür (en az 11.5 px);
  ikincil metin `textMuted` metnin %50'si yerine %70'i. Menü/düğme/combo
  aynı yazı yüzünü (Manrope) kullanır.
- **Izgara:** çizgiler yalnız track şeritlerinin içinde; hiyerarşi alt adım
  (%3.5) < beat (%7) < bar (%13) < 4 bar (%22). Her track'in altında belirgin
  bir ayırıcı çizgi, başlık sütunu da aynı çizgiyi paylaşır; şeritler artık
  yuvarlak kutu değil satır.
- **Browser:** AUDIO EFFECTS (PhreeDaw cihazları) ve PLUGIN EFFECTS (VST3
  efektleri) bölümleri; `effect:<key>` sürükle-bırak bir track'e bırakılınca
  zincirin sonuna eklenir ve Device view o track'e geçer; çift tık seçili
  track'e ekler. Arama efektleri de bulur. Uzun plugin listeleri kapalı başlar.

## Sınırlar

- Pek çok başlık hâlâ BÜYÜK HARF (ör. "INSTRUMENT", "INSERT CHAIN").
- Track sıralama (sürükleyerek) yok.
