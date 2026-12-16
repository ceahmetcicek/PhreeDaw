# 0060 — Uygulama içi pencereler

Durum: **Kabul edildi**

- **Settings** ve **Audio Settings** artık ayrı bir `DialogWindow` değil:
  ana pencerenin çocuğu olan yüzen bir `InAppWindow`. Başlık şeridi sürükler,
  `X` ve Escape kapatır. Görev çubuğunda ve Alt+Tab'da ikinci bir pencere
  görünmez; panel ana pencereyle birlikte küçülür/kapanır.
- Paneller temayı, DPI'yı ve klavye odağını ana pencereden alır. Yeniden
  açılışta yeni pencere kurulmaz; panel bir kez kurulur, gösterilir (firewall
  işçisinin `SafePointer`'ı da böylece geçerli kalır).
- **VST3 editörleri** ayrı bir sandbox sürecinde çalıştığı için (ADR 0029) ana
  pencerenin çocuğu olamaz. Host, editör penceresini `WS_EX_TOOLWINDOW` yapar:
  pencere uygulamanın üstünde yüzer ama görev çubuğunda ve Alt+Tab'da görünmez.
  Gerçek gömme (süreçler arası `SetParent`) DPI, odak ve plugin popup'ları
  yüzünden yapılmadı.
- Yeni kalıcı paneller bu yolu izler: önce uygulama içi panel; native pencere
  yalnız zorunluysa (dosya seçici, plugin editörü).

## Sınırlar

- Panel ana pencerenin dışına taşınmaz; sürüklerken başlık şeridi görünür
  kalacak şekilde kenarda tutulur.
- VST3 editörü ayrı bir pencere olarak kalır; yalnız Alt+Tab/görev çubuğu
  dışında tutulur, ana pencereye gömülmez.
- Panel modal değil: açıkken ana penceredeki kısayollar çalışmaya devam eder.
