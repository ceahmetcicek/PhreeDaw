# 0046 — Audio clip sample editörü ve tempo warp

Durum: **Kabul edildi** (kullanıcı: "Audio clip için sample editörü / warp.")

## Karar

- **Model (şema v14):** her clip'e `warp: { enabled, originalBpm }`;
  `originalBpm` sonlu ve 20–999 aralığında (`minWarpBpm` / `maxWarpBpm`),
  `isValid(ClipWarp)` bunu denetler. `SetClipWarp` komutu undo/redo ve otomatik
  kayıt kapsamındadır. v1–v13 dosyalar warp'sız açılır (kapalı, 120 BPM).
- **Oran:** `ratio = originalBpm / projeTemposu`. İçerik bu oranda gerilir,
  perde korunur: 140 BPM'lik loop 120 BPM projede 1.167× uzar, 120 BPM'de
  0.857× kısalır. Oran 1'e 1e-6'dan yakınsa düz buffer kullanılır (bit-identical;
  stretcher hiç çalışmaz).
- **Offline render:** germe message thread'de, `AudioPool::syncWarps` içinde
  yapılır; audio thread yalnız `WarpBank`'teki değişmez
  `shared_ptr<const SampleBuffer>`'ı okur. Kütüphane Signalsmith Stretch (MIT),
  `third_party/` içinde vendor'landı (configure anında indirme yok). Tohum sabit
  (`0x50485245`), böylece aynı proje her açılışta bit-identical render eder.
- **Anahtar:** `{fileId, round(originalBpm*1000), round(projeTemposu*1000)}`.
  Tempo anahtarda çünkü oran tempoya bağlı; tempo değişince yeni girdi üretilir.
  Banka yalnız o an projede gereken girdileri tutar (bellek sınırsız büyümesin);
  tempo geri alınırsa buffer yeniden render edilir. Her girdi buffer + tepe
  (peaks) özetini taşır; sample editörü germe sonrası dalga formunu gösterir.
- **Konum alanları:** placement offset/length, loop ve fade'ler **render edilmiş**
  buffer'ın sample'larıdır. `makeWarpChange` ve `makeTempoChange` bu alanları
  oranla ölçekler; böylece clip aynı içerik dilimini çalmaya devam eder.
  Warp açılırken/kapanırken de aynı kural geçerlidir.
- **Tempo değişimi:** warped audio pattern gibi tam ölçeklenir (uzunluk, offset,
  loop, fade); düz audio saniyesinde kalır, yalnız başlangıcı taşınır. Bu ayrım
  `makeTempoChange` içinde `followsTempo = ! audio || clip->warp.enabled`.
- **Sample editörü:** piano roll'un CLIP sekmesindeki slotunu paylaşır
  (ADR 0042). Solda TRIM / LOOP / WARP / ORIGINAL BPM, sağda dalga formu;
  tekerlek zoom, SHIFT+tekerlek kaydırma, sürükle seçim, çift tık tümünü seçer.
  Audio clip'e çift tık / OPEN artık piano roll yerine bu editörü açar ve klavye
  odağını verir. TRIM `SetPlacement`, LOOP `SetLoop`, WARP `SetClipWarp`
  komutlarını çalıştırır (hepsi tek undo adımı, otomatik kayıt).
- **Id çakışması:** audio dosya id'leri ile pattern id'leri ayrı ad alanlarıdır.
  `clipPattern(project, clip)` yalnız `ContentKind::Pattern` için pattern arar;
  aynı numarayı taşıyan bir audio clip hiçbir yerde nota olarak yorumlanmaz.
- **Kısa içerik:** stretcher çok kısa girdide (yaklaşık < 0.1 s) `exact`
  döndürmez; `warpBuffer` null döner ve çalar düz buffer'a düşer (sessizlik yok).
  Editör bu eşiğin altında warp'ı açmayı reddeder ("clip is too short to
  stretch"), çünkü model ölçeklenip çalma düz buffer'da kalırsa ikisi tutarsız
  olur. `inputSamples > INT_MAX` de reddedilir.

## Sınırlar

- Warp gerçek zamanlı değil: uzun dosyada ilk render kısa bir donma yaratabilir;
  tempo her değiştiğinde yeni buffer üretilir (bankada önbelleklenir).
- Warp marker'ı / elle germe oranı yok; oran yalnız proje temposundan gelir.
  Perde kaydırma ayrı bir denetim değildir (stretch perdeyi korur).
- Audio clip'in loop'u modelde ve editörde tutulur, ama `ArrangementPlayer`
  audio için henüz loop penceresini çalmıyor; yalnız pattern clip'ler loop'lar.
- Gain zarfı, normalize, reverse, slice yok.
