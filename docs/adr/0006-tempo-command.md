# 0006 — Tempo da komut denetimli proje alanı

Durum: **Kabul edildi** (M1 entegrasyonu) — şema v3 (ADR 0011) tempo
  alanını değiştirmedi; bu ADR tempo komutunun kaydıdır.

## Karar

- `Project::tempo` artık public bir alan değil; okuma `Project::tempo()`,
  yazma yalnızca `SetTempo` komutuyla yapılır. Private `setTempo()` yalnızca
  komut ve `deserialise()` tarafından çağrılabilir (AGENTS.md kural 6).
- Geçerlilik: sonlu ve `> 0`. Geçersiz istek komutu reddeder, proje
  değişmez ve `UndoStack` komutu yığına almaz. `serialise` yine de NaN/inf
  değerlerin dosyaya sızmasını engelleyen savunmacı bir kontrol tutar.
- `SetTempo` önceki değeri saklar; undo/redo bayt-identical proje durumu
  üretir. `Project` eşitliği `tempo_` alanını karşılaştırır.
- Proje şeması değişmez (`schemaVersion` 2, `"tempo"` alanı aynı). Bu yalnızca
  model API'sini sıkılaştıran bir değişikliktir; mevcut `.phd` dosyaları
  aynen okunur.

## Neden

- Metre (ADR 0005) komut denetimine alındıktan sonra tempo, doğrudan
  yazılabilen son proje alanıydı. Bu istisna, "her model mutasyonu komuttan
  geçer" kuralını deliyor ve tempo düzenlemesini undo geçmişinin dışında
  bırakıyordu.
- UI geldiğinde tempo alanı, diğer alanlarla aynı mekanizmayı kullanmalı;
  ayrı bir özel durum sonradan kaldırılması pahalı bir tutarsızlık olur.

## Sonuçları

- `model/include/phree/model/Project.h`, `model/src/Project.cpp` —
  `tempo()` getter'ı, private `setTempo()` ve `tempo_`.
- `model/include/phree/model/Commands.h`, `model/src/Commands.cpp` —
  `SetTempo`.
- `model/src/Persistence.cpp` — okuma/yazma getter ve friend erişimi üzerinden;
  dosya biçimi ve golden hash değişmedi.
- `apps/m1` — demo proje, dosyadan yüklenen projede `--tempo` override'ı ve
  `Session::build()` artık getter kullanır; override da `SetTempo` ile yapılır.
- Testler: `SetTempo` undo/redo, geçersiz değerlerin reddi ve temponun
  persistence round-trip'i; mevcut testler getter'a taşındı.
