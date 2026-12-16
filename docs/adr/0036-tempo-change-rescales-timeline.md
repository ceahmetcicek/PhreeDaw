# 0036 — Tempo değişimi timeline'ı yeniden ölçekler

Durum: **Kabul edildi**

## Karar

- Model konumları sample cinsinden kalır (kural: placement sample'dır). Tempo
  değişince `makeTempoChange` tek bir `CommandGroup "SetTempo"` kurar:
  `SetTempo` + her konumun eski/yeni tempo oranıyla ölçeklenmesi — clip
  başlangıçları, pattern clip uzunlukları ve loop'ları, marker'lar, automation
  noktaları. Müzik bar'larında kalır; tek undo adımı.
- Audio clip'ler time-stretch edilmez: uzunluk ve offset korunur, yalnız
  başlangıç kayar; sonraki clip'e taşacaksa kısaltılır.
- Ara durumda çakışma olmaması için küçülmede soldan sağa, büyümede sağdan
  sola uygulanır.
- Tempo kaydırıcısı artık Arrangement View'da da açık; bırakınca uygulanır ve
  arrangement hemen yeniden kurulur. Session View canlı tempo davranışını
  korur (ADR 0020), arrangement yeniden kurulumu sekme değişimine kalır.

## Sınırlar

- Tempo haritası (şarkı içinde tempo değişimi) yok; tek proje tempusu.
- Audio clip'ler tempoya uymaz (warp yok).
