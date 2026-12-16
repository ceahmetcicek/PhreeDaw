# 0002 — Denormal: FTZ/DAZ host tarafında, iş parçacığı başına bir kez

Durum: **Kabul edildi**

## Karar

AGENTS.md kural 7 (flush-to-zero) iki katmanda uygulanır:

1. **DSP düğümleri** (GainNode, SamplerNode) çıktılarını örnek örnek temizler —
   zaten yapıldı (stream 3).
2. **Host** (uygulama, offline render döngüsü, ses callback'i) iş parçacığına
   girerken MXCSR FTZ+DAZ bitlerini bir kez set eder:
   `_mm_setcsr(_mm_getcsr() | 0x8040)`.

## Neden graph'a konmadı

MXCSR process/iş parçacığı durumudur, düğüm durumu değil. `AudioGraph::process()`
içine her blokta MTGU kaydet/geri-uygulamak, gerçek-zamanlı koddaki o klasik
"makul görünen ama yanlış" numarasıdır (komşu iş parçacıklarına sızma, maliyet,
kural ihlali). Graph sadece toplar; FTZ iş parçacığı düzeyindedir.

## Sonuçları

- `apps/m1/include/phree/m1/DenormalFlush.h` — `enableDenormalFlush()`
- Her host girişi (app main, test main) başlangıçta çağırır.
- Gerçek zamanlı callback (`apps/m1/src/main.cpp`) aynı çağrıyı her blok
  girişinde idempotent olarak yapar: iki MXCSR komutu, kaydet/geri-yükleme yok,
  allocation yok. Offline render döngüsü de iş parçacığı başında çağırır.
