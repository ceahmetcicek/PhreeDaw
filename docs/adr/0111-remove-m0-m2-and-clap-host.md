# 0111 — M0–M2 uygulamaları ve CLAP host kaldırıldı

Durum: **Kabul edildi ve uygulandı (31 Ekim).** Şema v25.

## Sorun

Depo üç ayrı uygulama (`apps/m0`, `apps/m1`, `apps/m2`) ve ayrı bir CLAP host
(`plugins/`) taşıyordu. Ürün `apps/m3`; eski uygulamalar aynı motorun eski
kopyalarını, kendi testlerini ve kendi derleme hedeflerini koruyordu. Her motor
değişikliği onlarda da derlenmeliydi, oysa hiçbiri sevk edilmiyordu. CLAP host
hiçbir ürün akışında kullanılmıyordu; plugin yolu VST3.

## Karar

- `apps/m0`, `apps/m1`, `apps/m2`, `plugins/` (CLAP host, test plugin'i ve
  `clap` başlıkları), `demo/` betikleri ve `scripts/bootstrap-streams.ps1`
  silindi. Kök `CMakeLists.txt` yalnız `apps/m3`'ü ekler.
- M1'den yalnız M3'ün gerçekten kullandığı dosyalar `apps/m3/src`'e taşındı:
  `ContentBank.h/.cpp`, `DenormalFlush.h`, `RenderHash.h`. Namespace
  `phree::m1` → `phree::m3`. Başka kod taşınmadı; M0/M2 kodu kopyalanmadı.
- Golden render testi `apps/m3/tests/main.cpp` içine taşındı; `ctest` adı
  `m3_unit`. Fixture `tests/projects/golden.phd`, M3 demo projesinin şema v25
  kaydıyla değiştirildi: eski M1 fixture'ı `patterns` taşımadığı için M3'ün
  içerik bankası onu çözemiyordu. Hash bu yüzden **bilerek** yeniden sabitlendi:
  `d3ba07cd1e41de87` → `b15e37645ee81929` (384000 örnek, 4 track × 4 clip).
- Şema değişmedi (v25); proje biçimi ve ADR 0110'un kararları aynı kaldı.
  Eski projeler açılmaya devam eder.

## Sonuç

- Tek uygulama `apps/m3`. README, ROADMAP, AGENTS, STATUS, PARALLEL ve HANDOFF
  M3-only dili kullanır; `plugins/` ve CLAP bağımlılığı dokümandan düştü.
- Plugin desteği VST3 (JUCE) olarak kalır. ADR 0035 (AGPLv3) değişmez.
- `ctest` altı testtir: `graph_unit`, `dsp_unit`, `model_unit`, `m3_unit`,
  `m3_devices`, `phree_unit`. Eski `m1_golden` ve `render_smoke` hedefleri yok.
- M0–M2 ve CLAP ile ilgili ADR'ler tarihsel kayıttır.

Sıradaki ADR numarası: 0112.
