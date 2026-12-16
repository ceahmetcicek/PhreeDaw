# 0001 — Pan yasası: sabit güç, birim merkez (cos/sin × √2)

Durum: **Kabul edildi** (stream 3 önerisi, entegrasyon sırasında onaylandı)

## Karar

GainNode pan yasası: çeyrek dönüş üzerinde cos/sin, √2 ile ölçekli.

- pan 0 (merkez) → (1.0, 1.0) — birim kazanç, TASK.md test 1'inin şartı
- pan -1 → (√2, 0), pan +1 → (0, √2) — hard pan, TASK.md test 2'nin şartı
- her pan pozisyonunda lg² + rg² = 2 — sabit enerji

## Neden

TASK.md "çeyrek dönüş cos/sin" diyordu ama kendi testi (gain 0.5 → merkezde 0.5)
ham çeyrek-dönüş yasasıyla (merkezde 0.707) çelişiyordu. İki testi de karşılayan
tek yasa √2 ölçekli. Ableton/FL da merkezi birim kabul eder.

## Sonuçları

- `dsp/src/GainNode.cpp` — `panGains()`
- Değiştirilmesi kazanç rampası testlerini ve golden render hash'ini kırar;
  bilinçli değişiklik gerekiyorsa bu ADR güncellenmeli.
