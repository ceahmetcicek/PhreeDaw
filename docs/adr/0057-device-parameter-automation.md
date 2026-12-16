# 0057 — Cihaz parametre otomasyonu

Durum: **Kabul edildi**

- Otomasyon şeridi parametre adları genişledi (şema değişmedi): `insert:<id>:<param>`
  (PhreeDaw cihazı) ve `sampler:<param>` (track'in sampler'ı); değerler **0..1
  normalize** (model bunu doğrular). volume/pan eskisi gibi.
- Track menüsü → Automation → cihaz adı → parametre: şerit açılır; nokta ekleme/
  taşıma/silme volume/pan ile aynı (tek undo adımı). Şerit adı "FILTER CUTOFF" gibi;
  otomasyon yokken cihazın mevcut değeri soluk çizgi olarak görünür.
- Motor: `ArrangementPlayer::addParamLane` — otomasyon varken graph en çok
  **64 örneklik** adımlarla işlenir; her adım başında zarf değeri bir fonksiyon
  işaretçisiyle hedefe yazılır (Phly `Module::setParam`, sampler atomiği). İkisi de
  atomik; ayırma/kilit yok. Phly modülleri değişimi 20 ms yumuşatır.
- Export aynı şeritleri kullanır. Bypass'taki insert'in şeridi sürülmez.

## Sınırlar
- **VST3 parametreleri yok** (parametre listesi host sürecinden alınmalı; ayrı iş).
- Otomasyon varken knob'u elle çevirmek bir sonraki adımda zarfla ezilir (Live'daki
  "otomasyonu geçersiz kıl" yok). Eğri şekli yok (step/linear).
