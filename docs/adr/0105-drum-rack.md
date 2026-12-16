# 0105 — Drum rack

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Motor, kit metni ve şablon yolu
başsız testlerle doğrulandı (`drum_rack_*` 6 test). **Pencere denenmedi:** pad
ızgarası, bırakma ve dinleme tıklaması yalnız derlendi; ses kulakla dinlenmedi.

## Sorun

Checklist'in "Davul makinesi / drum rack" maddesi kısmiydi: sabit dahili sesler
ve fabrika one-shot'ları vardı, ama tek track'te birden çok sample çalmanın yolu
yoktu. Sampler bir dosyayı kromatik çalıyor.

## Karar

- Enstrüman anahtarı `drumrack`. Track menüsündeki enstrüman listesinden seçilir.
- 16 pad, notalar **36–51** (C1'den kromatik). Notalar normal pattern'de yazılır;
  yeni clip türü yok (AGENTS kural 5).
- Pad'ler `Track::pluginState` içinde metin: `pad3.path=...`, `pad3.level=...`,
  `pad3.tune=...`, `pad3.pan=...`. Şema değişmedi. Varsayılandaki değer yazılmaz.
- Dosyalar ADR 0104 yolundan proje medyasına toplanır; çözülen ses `InstrumentBank`
  içinde `sample:` anahtarıyla durur, sampler ile aynı dosya iki kez çözülmez.
- `DrumRackNode`: 32 sabit ses, olaylar örneğine tam düşer, one-shot (note-off yok
  sayılır), dolunca en eski ses çalınır. `process()` ayırma, kilit, G/Ç yapmaz.
- Level / tune / pan vuruş başında okunur; çalan ses değişmez.
- Pad dosyası değişince motor yeniden kurulur; knob değişince kurulmaz. Undo aynı
  ayrımı `captureEditSnapshot` üzerinden yapar.
- Arayüz: 4×4 ızgara (alt sıra ilk pad), yanında seçili pad'in kartı. Sol tık seçer
  ve dinletir, sağ tık temizler, pad üstüne bırakma o pad'e, şeridin başka yerine
  bırakma seçili pad'e yükler. Seçili pad view state'tir.

## Sınırlar

Choke grubu, pad başına ADSR/filtre/insert, velocity katmanı, multisample ve hazır
kit yoktur. Yeni rack boş başlar. Pad parametreleri otomasyon lane'i değildir.
Sample başına en fazla 120 s çözülür (sampler ile aynı sınır).

Sıradaki ADR numarası: 0106.
