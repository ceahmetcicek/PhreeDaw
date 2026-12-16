# 0108 — WaveFM: wavetable + FM enstrümanı

> **Kaldırıldı (9 Kasım 2026):** bu enstrüman ADR 0121 ile silindi; aşağısı tarihçedir.


Durum: **Kabul edildi ve uygulandı (30 Ekim).** Perde, tablo/FM etkisi, zarf, örnek doğruluğu ve
kalıcılık başsız testlerle doğrulandı (`wavefm_*` 6 test). **Pencere denenmedi**, ses dinlenmedi.

## Sorun

PhlySynth analog modelleme yapıyor; checklist'in FM ve wavetable tarafı boştu.

## Karar

PhlySynth'in motoruna ve fabrika preset'lerine dokunulmadı: hazır preset'lerin sesi değişmesin diye
ayrı bir enstrüman (`wavefm`) eklendi, Pluck ile aynı yoldan bağlandı. Ayarlar `pluginState` metninde,
şema değişmedi.

- Taşıyıcı dört tablo arasında morph eder (sine, triangle, saw, square); tablolar oktav başına
  band-limited, ses nota başında perdesine uyan seviyeyi seçer.
- Sinüs modülatör taşıyıcının fazını modüle eder (2 operatör): Ratio 0.25–16, Index 0–20 radyan.
- ADSR, 16 ses, dolunca en eski ses çalınır. Notalar örneğine tam düşer. `process()` ayırma, kilit,
  G/Ç yapmaz; tablolar kurucuda (message thread) yapılır.

## Sınırlar

Mono çıkış, kullanıcı wavetable'ı yükleme, preset, LFO ve filtre yoktur. Yüksek FM Index'te yan bantlar
Nyquist'i aşabilir (aliasing ölçülmedi). Parametreler otomasyon lane'i değildir.

Sıradaki ADR numarası: 0109.
