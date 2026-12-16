# 0040 — Piano roll velocity şeridi ve quantize

Durum: **Kabul edildi**

## Karar

- Piano roll'un altında 56 px **velocity şeridi**: her nota için başlangıcında
  bir sap. Sapı yukarı/aşağı sürüklemek velocity'yi (0.01–1) değiştirir; tıklanan
  nota seçimdeyse tüm seçili notalar aynı miktar kayar (oranlar korunur,
  sınırda kırpılır). Bir sürükleme = bir `SetPattern` = bir undo adımı.
- **Quantize:** başlıkta **Q** düğmesi → %100 / 75 / 50 / 25 güç; CTRL+U son
  gücü tekrarlar. Seçili notalar (seçim yoksa hepsi) piano roll ızgarasına
  çekilir; uzunluk korunur, döngü sonuna düşecek nota son ızgara çizgisine
  alınır. `quantizeNotes` saf fonksiyon, nota sırasını değiştirmez (seçim
  korunur), testli.
- Audio quantize yok (warp gerektirir, Faz 8).
