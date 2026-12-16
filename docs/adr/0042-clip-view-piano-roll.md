# 0042 — Clip View: piano roll detay şeridinin içinde

Durum: **Kabul edildi** (kullanıcı: "clip view'ın içine piano roll")

## Karar

- Piano roll artık ayrı bir panel değil; alttaki detay şeridinin **CLIP**
  sekmesinde yaşar (Ableton Clip View). Solda 212 px özellik sütunu (ad, tür,
  track, aralık, loop, nota sayısı, OPEN / LOOP / DUPLICATE / DELETE), sağda
  editör.
- **Seçim yönetir:** arrangement'ta bir clip'e tıklamak CLIP sekmesine geçer;
  pattern clip'i ise piano roll o clip'i gösterir, audio clip'te editör kapanır
  ve önizleme (dalga formu) kalır. Çift tık / OPEN aynı görünümü açar ve
  klavye odağını piano roll'a verir (kısayollar orada çalışır).
- Editör açıkken şerit yüksekliği gövdenin yaklaşık yarısı (en az 260 px);
  kapalıyken eski 200–280 px.
- Piano roll'un CLOSE düğmesi / ESC (seçim yokken) DEVICE sekmesine döner;
  seçim aynı kaldığı için editörü "kapatmak" anlamsız olurdu.
- `DetailPanel::setClipEditor` editörü yalnız ebeveynler ve yerleştirir;
  sahibi ve model işlemleri MainComponent'te kalır (panel hâlâ yalnız görünüm).

## Sınırlar

- Audio clip için sample editörü (warp, gain zarfı) yok; yalnız önizleme.
- Şerit yüksekliği sürüklenerek değiştirilemiyor (13.5 yeniden boyutlanır
  paneller ayrı iş).
