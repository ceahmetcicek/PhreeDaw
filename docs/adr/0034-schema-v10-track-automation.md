# 0034 — Şema v10: track automation (volume / pan)

Durum: **Kabul edildi**

## Karar

- `model::AutomationLane { id, parameter, points }`, `AutomationPoint
  { sample, value, interpolation (Step | Linear) }`. Parametreler: `"volume"`
  (dB, −60…+6) ve `"pan"` (−1…+1); track başına parametre başına bir lane,
  lane id'leri proje genelinde tekil. Noktalar sample'a göre kesin artan.
- Komutlar: `AddAutomationLane`, `RemoveAutomationLane`, `SetAutomationLane`
  (lane'in tamamını değiştirir; bir düzenleme hareketi = bir undo adımı).
  Başka bir oturumun bıraktığı nokta düzeyi taslak fonksiyonlar (komutları
  yoktu) kaldırıldı.
- Şema v10: track'te zorunlu `"automation"` dizisi, noktalar
  `[sample, value, 0=step|1=linear]`. v1–v9 dosyalar automation'sız açılır.
- Motor: `AutomationNode` track fader'ından sonra; zarfı sample sample
  uygular (pan ADR 0001 yasası). Lane varken fader o parametrede nötr; mute ve
  solo fader'da kalır. Seek/loop zarf imlecini yeniden konumlar.
- UI: track menüsü → Automation → Show volume / Show pan / Hide / Clear.
  Gösterilen lane'de boş yere tık nokta ekler, sürükleme taşır, sağ/çift tık
  siler; o lane'de clip düzenleme kapalı. Tempo değişimi noktaları ölçekler
  (ADR 0036).

## Sınırlar

- Plugin parametreleri, mute/solo ve clip automation'ı yok.
- Eğri şekli yok (yalnız step/linear; UI şimdilik hep linear ekler).
- Nokta seçimi/çoklu düzenleme, kopyala/yapıştır yok.
