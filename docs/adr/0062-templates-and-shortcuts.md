# 0062 — Proje şablonları ve özelleştirilebilir kısayollar

Durum: **Kabul edildi**

- **Şablonlar:** FILE → *Save as Template...* projeyi `%APPDATA%\PhreeDaw\Templates\<ad>.phd`
  olarak yazar; FILE → *New from Template* listeden seçilen şablonla yeni proje açar
  (önce yeni dosyanın yeri sorulur). Şablon sıradan bir `.phd` dosyasıdır.
- **Kısayollar:** FILE → *Keyboard Shortcuts...* `%APPDATA%\PhreeDaw\shortcuts.txt`'yi
  açar (yoksa açıklamalı bir başlangıç dosyası yazar). Her satır
  `senin tuşun = yerleşik tuş` (JUCE tuş adları: `ctrl + B`, `F5`, `spacebar`).
  Ana pencere tuşu işlemeden önce eşlemeye bakar; dosya değişince yeniden okunur,
  yeniden başlatma gerekmez.
- Sınırlar: kısayol editörü bir metin dosyası (görsel liste yok); piano roll ve ekran
  klavyesi kendi tuşlarını kullanır, eşleme yalnız ana penceredeki kısayollara uygulanır.
