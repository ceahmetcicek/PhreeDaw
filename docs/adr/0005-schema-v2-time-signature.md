# 0005 — .phd şema v2: `timeSignature` ve v1 geçişi

Durum: **Kabul edildi** (M1 entegrasyonu) — şema v3 ile genişletildi,
ADR 0011'e bakın; bu dosya v2 kararının kaydıdır.

## Karar

- Proje formatı **schemaVersion 2**'dir. Yeni alan:

  ```json
  "timeSignature": { "numerator": 4, "denominator": 4 }
  ```

- Okuyucu **1 ve 2**'yi kabul eder. v1 dosyalarında alan yoktur; v1'in tek
  metresi 4/4 olduğu için 4/4 varsayılır. v2 dosyalarında alan **zorunludur**.
  Alan hangi sürümde olursa olsun doğrulanır: numerator 1..32, denominator
  1/2/4/8/16/32.
- Metre `Project`'in private durumudur; mutasyon `SetTimeSignature` komutuyla
  yapılır (AGENTS.md kural 6). `Project::timeSignature()` okuma sağlar,
  yazma yoktur.
- `Project` eşitliği ve deterministik serileştirme metre dahildir. Golden
  fixture `tests/projects/golden.phd` v2 olarak yeniden üretildi; sabit tempolu
  render'ın ses hash'i değişmedi (`d3ba07cd1e41de87`).
- Daha yeni sürümler yine reddedilir; v1 dosyalar sessizce yanlış
  yorumlanmaz, 4/4 olarak açılır.

## Neden

- Metre proje verisidir; yalnızca oturum ayarı olarak kalmak save/load
  döngüsünde kaybolur. M1'de `Session::build()` artık proje metresini alır.
- Katmalı bir alan + açık sürüm artışı, eski dosyaları varsayımla okumayı ve
  yeni dosyaları eski binary'de reddetmeyi sağlar. Eski binary v2'yi
  "unsupported schemaVersion" diye reddeder; sessizce 4/4 çalmaz.
- Şema sürümü M6'daki migration işini beklemeden dürüst tutulur; bu karar
  additive olduğu için geri dönüşü pahalı değildir.

## Sonuçları

- `model/include/phree/model/Project.h` — `TimeSignature`, proje metresi,
  `SetTimeSignature` komutu.
- `model/src/Persistence.cpp` — v2 yazar; v1'i 4/4 varsayarak okur; v2'de
  eksik/geçersiz metre reddedilir.
- `model/tests/PersistenceTests.cpp`, `model/tests/UndoTests.cpp` — v1→4/4
  geçişi, v2 round-trip, sınır doğrulaması ve komutun undo/redo'su.
- `apps/m1` — `Session::build()` proje metresini kullanır; `write-project
  --time-sig` projeyi metreyle yazar; `play --time-sig` dosyaya yazmadan
  yalnızca oturumu geçersiz kılar.
- Zaman çizgisi içinde metre değişikliği hâlâ yoktur; tempo/meter map işi
  M4'tür. v1'in örnek tabanlı yerleşim şeması da değişmedi.
