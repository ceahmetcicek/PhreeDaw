# 0056 — Sampler: loop modu ve filtre

Durum: **Kabul edildi**

- **Loop:** Loop ON iken ses `[Loop In, Loop Out)` aralığını tekrarlar (start–end
  penceresinin içine kırpılır). Nota bırakılınca Release ile söner — one-shot'ta da
  (yoksa loop hiç bitmezdi). Dalga formunda yeşil çizgiyle gösterilir.
- **Filtre:** ses başına TPT state-variable filtre (Off / LP / HP / BP), Cutoff
  20 Hz–20 kHz (1 kHz merkezli), Reso 0–100 %. Katsayılar blok başına, durum ses başına;
  ayırma yok.
- Yeni anahtarlar `pluginState` metnine eklendi (`loop, loopStart, loopEnd, filter,
  cutoff, resonance`); eski metinler varsayılanlarla açılır. Şema değişmedi.
- Test: loop dosya sonundan sonra da çalıyor; HP 200 Hz sabit (DC) sinyali susturuyor.

## Warp
Sampler'da perdeden bağımsız tempo (ya da tersi) ses başına gerçek zamanlı
time-stretch ister; ağır ve ayrı bir iş, ertelendi.
