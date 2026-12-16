# 0041 — Track insert zinciri ve sandbox efektleri

Durum: **Kabul edildi** (M5; ADR 0029'u efektlere genişletir, şema v12)

## Karar

- **Model:** `Track::inserts` sıralı bir listedir; her kayıt
  `{ id, key, bypass, state }` taşır (şema v12 model commit'i `b6dbce5`).
  `key` şimdilik `vst3:<identifier>`; `state` plugin'in opak chunk'ıdır ve
  proje JSON'unda base64 olarak durur. Track başına en fazla **8** insert,
  id'ler proje genelinde benzersiz. Zincir yalnızca **`SetTrackInserts`** ile,
  yani tamamı birden değişir; her düzenleme tek undo adımıdır.
- **Sinyal yolu:** `enstrüman + audio clip kaynakları → insert 1 → … →
  insert N → fader (GainNode) → automation → master`. İlk insert aynı zamanda
  track'in toplama noktasıdır; graph kaynakları oraya PDC ile hizalar. Her
  insert bir `AudioNode`'dur ve gecikmesini raporlar.
- **Bypass graph'a hiç girmez:** bypass'taki insert düğümü oluşturulmaz, yol
  doğrudan bir sonrakine bağlanır. Bu yüzden bypass zinciri çıkışı girişe
  **bit-identical**'dır (AGENTS test protokolü 3) ve bypass'taki plugin host'u
  boşuna çalışmaz.
- **Sandbox:** ADR 0029'un paylaşımlı köprüsü `kVersion = 2`'ye çıkar ve
  `input[2][kRingSamples]` halkasını ekler. Ana süreç, efektin girişini aynı
  timeline konumuna yazar, sonra `inputHead`'i yayınlar; çocuk süreç ana giriş
  bus'ını bu halkadan okur. Nota event'leri efektlere de gider (çoğu yok
  sayar, MIDI efektleri kullanabilir).
- **`SandboxEffectNode`:** girişi köprüye yazar, `bridgeDelay` örnek önce
  render edilmiş çıkışı okur; `latency = bridgeDelay + pluginLatency` raporlar
  ve `bridgeDelay = clamp(maxBlock + 512, 1024, 16384)` kuralı enstrüman
  düğümüyle aynıdır. Ses thread'i çocuğu beklemez: geç/ölü host o bloğu
  sessiz yapar ve `underruns` artar. Efektler transport seek'ini izlemez;
  kendi sürekli zaman çizgisinde çalışır.
- **Adresleme:** insert host'ları `PluginRack::insertSlot(id) = id | (1<<63)`
  ile track id uzayından ayrılır. Track id'leri üst bit'e çıkmaz; `hostFor`,
  `captureState`, `showEditor`, `restart` ve `retain` bu kodlanmış kimliği
  normal `TrackId` gibi kullanır.
- **Durum:** kaydetme/kapanış anında her insert'in canlı chunk'ı
  `captureState(insertSlot(id))` ile alınır, değişenler `SetTrackInserts`
  ile **transient** (undo'suz) yazılır. Yeni host açılırken chunk uygulanır;
  plugin değişimi/eski insert'in silinmesi eski host'u `retain` ile düşürür.
- **UI:** track menüsü → **Inserts** alt menüsü: zincirdeki her efekt için
  editör, bypass/enable, yukarı/aşağı taşı, sil; "Add effect" taranmış
  efektlerden ekler; tarama hem enstrüman hem efekt sayısını bildirir. Track
  başlığında zincir varsa `nFX` rozeti görünür.
- **Tanılama:** `--render-effect <paket>` bass pattern'ini gerçek köprü +
  `SandboxEffectNode` üzerinden render eder; peak/RMS/gecikme/underrun/state
  turu yazar. `--plugin-matrix` artık enstrümanların yanında efektleri de
  kendi sürecinde gezer (`instrument` / `effect` etiketiyle).

## Neden

Insert zinciri, Faz 4'ün (mikser) ve Faz 5'in (dahili efektler) önkoşulu.
Efektleri de ayrı süreçte tutmak ADR 0029'un çökme yalıtımını track
enstrümanlarıyla sınırlı bırakmaz: bozuk bir reverb/limiter yalnızca o
insert'i (ve dolayısıyla o track'i) susturur, DAW'ı düşürmez.

Zinciri tam liste komutuyla değiştirmek, ekle/sil/taşı/bypass için dört ayrı
komut ve dört ayrı doğrulama yolu yerine tek bir doğrulama noktası bırakır;
undo/redo ve state yakalama da aynı yoldan geçer. Bypass'ı graph'tan tamamen
çıkarmak, "bypass = null test" garantisini bedava verir.

## Bilinçli sınırlar

- **Yalnız VST3 efektleri.** Dahili efektler (EQ, kompresör, …) Faz 5'te aynı
  zincire `builtin:` anahtarıyla girecek; o zamana kadar `builtin:` anahtarı
  reddedilir ve track kuru çalar.
- **Sidechain / ikinci giriş yok.** Efekt yalnızca track'in stereo ana
  girişini görür (Faz 4.3 ayrı ADR ister).
- **Parametre otomasyonu ve parametre UI senkronu yok.** Yalnızca chunk
  durumu saklanır (ADR 0028 ile aynı sınır).
- **Session View insert çalmaz.** Zincir yalnızca `ArrangementPlayer`'da
  kurulur; plugin enstrümanlarının Session View'da sessiz olmasıyla aynı
  sınır.
- **Browser'dan efekt sürükle-bırak yok.** Ekleme track menüsünden yapılır;
  browser yalnızca enstrümanları listeler.
- **Efekt gecikmesi çalarken sabit kabul edilir.** `AudioNode` sözleşmesi
  gereği `prepare()` sonrası değişen gecikme PDC'yi bozar.
- **Matris verdict'i efektler için de ses tabanlıdır.** Gate, görselleştirici
  veya yalnızca yan kanal işleyen bir efekt `SILENT` görünebilir; bu bir
  yükleme hatası değildir.
- **UI otomatik test edilmiyor.** Menü/rozet yolu kod incelemesiyle; ses yolu
  `--render-effect` ve birim testleriyle doğrulanıyor.

## Sonuçları

- Yeni: `docs/adr/0041-...` (bu dosya), `SandboxEffectNode` ve köprü giriş
  halkası ([SandboxBridge.h](../../apps/m3/src/SandboxBridge.h)),
  `runRenderEffect` / `--render-effect`
  ([PluginHost.cpp](../../apps/m3/src/PluginHost.cpp),
  [main.cpp](../../apps/m3/src/main.cpp)).
- Değişen: `ArrangementPlayer` insert zinciri ve `InsertFactory`;
  `PluginRack::effects()` / `insertSlot` / insert `retain`; `MainComponent`
  insert host üretimi, kayıt/kapanış state yakalama, undo snapshot'ı ve track
  menüsü; `ArrangementView` `nFX` rozeti; matris efektleri de geziyor.
- Testler: sahte host ile efekt düğümü (giriş, sabit gecikme, 0 underrun),
  insert sırası, bypass null testi, PDC hizası ve eksik fabrika davranışı;
  `phree_m3_tests` **64/64**, tam `ctest` **10/10**.
- Gerçek efekt (Serum 2 FX): `--render-effect` → peak **0.2405**, RMS
  **0.03474**, ilk ses 1026, gecikme **1024**, **0 underrun**, state 3007
  bayt ve belge turu birebir. Chroma (Xynth) → peak 0.2193, gecikme 1024,
  state 1592 bayt. Arturia Bus PEAK → peak 0.2054, gecikme **1072**
  (1024 + 48 plugin), state 16013 bayt.
- Köprü v2 enstrüman yolunu bozmadı: Serum 2 `--render-plugin` → peak
  0.2837, 0 underrun, 3026 bayt, state birebir; `--render-plugin-crash` →
  host gone, sonrası sessiz, sağlık raporu var, çıkış 0.
- **11 efektlik gerçek matris** (Arturia, iZotope, Waves, AnalogObsession,
  Mastering the Mix, Xynth, Xfer): **11/11 OK**, 0 SILENT / LOAD / CRASH /
  STALL / STATE. Gecikmeler 1024–1774 (Waves Retro Fi 1774 = 1024 + 750),
  state 299–16013 bayt; farklı üretici bus düzenleri ve plugin gecikmeleri
  PDC'ye doğru raporlandı.
- Küçük karışık matris (LABS + Chroma + Serum 2 FX): 2 OK, 1 SILENT
  (LABS; varsayılan sample/preset yok), 0 çökme/takılma; efektler kendi
  süreçlerinde gezildi.
