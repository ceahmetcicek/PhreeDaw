# 0100 — Fiziksel modelleme: Pluck (Karplus-Strong)

> **Kaldırıldı (9 Kasım 2026):** bu enstrüman ADR 0121 ile silindi; aşağısı tarihçedir.


Durum: **Kabul edildi ve uygulandı (30 Ekim).** Dahili enstrüman listesine
`pluck` anahtarıyla telli bir fiziksel model eklendi. Ses örnek tabanlı değil,
çalma anında bir gecikme hattının geri beslemesiyle üretiliyor; notalar yine
örnek doğru başlıyor ve enstrüman kartı sampler/PhlySynth ile aynı yuvada.

## Sorun

Checklist'in “Fiziksel modelleme enstrümanları” maddesi boştu. Track'ler ya
sample tabanlı sampler'ı ya da PhlySynth'in osilatörlerini çalıyordu; vuruşlu
bir telin gövde/akort davranışını, notayı bırakınca sönümlenmesini ve Decay /
Tone ile canlı değişen tınıyı üreten bir model yoktu. Yeni bir clip türü veya
ikinci bir enstrüman yolu eklemek gerekmiyordu: `Track::instrument` anahtarı ve
`NoteInstrument` arayüzü bunu zaten taşıyor.

## Karar

### Model

- Karplus-Strong: bir periyot uzunluğunda gecikme hattı, başlangıçta
  deterministik beyaz gürültüyle uyarılır, her turda tek kutuplu alçak geçiren
  süzgeçten geçirilir. Gürültünün ortalaması çıkarılır; DC ofsetli bir tel
  geri beslemede kayar ve akort bozulur.
- Tel uzunluğu `round(sampleRate / f0)` ve `[8, maxDelay - 2]` aralığında
  sınırlıdır. `maxDelay = 16384` örnek, 192 kHz'de ~11.7 Hz'lik en düşük notayı
  kapsar.
- **Decay** tur geri beslemesidir: `0.90 + 0.0999 * decay`. Üst uç 1'in
  altında kalır, böylece tel her zaman söner (self-oscillation yok).
- **Tone** süzgecin katsayısıdır: `0.02 + 0.96 * tone`. Düşük değerde tel hızlı
  koyulaşır, yüksek değerde parlak kalır.
- **Level** çıkış trimi: `-24…+6 dB`, örnek başına değil blok başına uygulanır.
- Nota bırakılınca tel hemen kesilmez: 80 ms'lik üstel bir release zarfı
  (-1/(0.08·fs)) uygulanır; zarf 1e-4'ün altına inince ses kapanır.
- Çıkış mono üretilip iki kanala aynı yazılır; henüz gövde, mikrofon konumu,
  stereo yayılım veya perde başına damping yok.

### Gerçek zamanlı yol

- 16 ses önceden ayrılır (`std::vector<Voice>` yalnız kurulumda, message
  thread'inde). Her ses kendi 16384 örneklik hattını taşır; toplam ~1 MB.
  Çalma sırasında ne tel ne olay kuyruğu için ayırma yapılır.
- Olaylar 256 girişlik sabit dizide örnek numarasına göre sıralı tutulur;
  blok içinde tam örnekte işlenir (AGENTS.md kural 3). Kuyruk dolarsa yeni olay
  düşürülür, ayırma yapılmaz.
- Ses yoksa sıfır sessiz ses seçilir; ses çalarken yeni nota gelirse en düşük
  kazançlı ses çalınır (voice stealing), böylece 16 seslik sınırda yeni nota
  sessiz kalmaz.
- `process()` her blokta `enableDenormalFlush()` çağırır (kural 7); parametreler
  blok başında atomiklerden bir kez okunur.

### Model ve UI bağlantısı

- Anahtar `pluck`; `InstrumentBank::keys()` listesinde olduğu için browser,
  track menüsü ve yeni track menüsünde görünür. Bankadaki ses girdisi
  sessizliktir (PhlySynth gibi); sesi `PluckInstrumentNode` üretir.
- Ayarlar `Track::pluginState` içinde `decay=…`, `tone=…`, `level=…` satırları
  olarak saklanır. Şema değişmedi (v22); bilinmeyen satırlar yok sayılır,
  eksikler varsayılanı alır.
- Cihaz kartı sampler/PhlySynth ile aynı yuvada üç knob gösterir; sürükleme
  sırasında `PluckControls` atomikleri canlı güncellenir, jest bitince tek
  `SetTrackPluginState` komutu yazılır (tek undo). Preset/random/FX düğmeleri
  Pluck kartında yoktur.
- Canlı çalma ve `FILE → Export Audio` aynı fabrikadan geçer; export da canlı
  grafikle aynı sesi üretir.

## Sınırlar

- Tek bir model ve tek tını ailesi vardır: gövde rezonansı, mikrofon/piezo
  seçimi, çift tel, perde başına sönüm, fret buzz ve gerçek akort edilebilir
  köprü yoktur. Decay/Tone/Level yalnız kaba tını kontrolüdür.
- 16 seslik sabit polifoni; aynı anda 16'dan fazla nota çalınırsa en eski/en
  zayıf ses çalınır. Bu bir hata değil, önceden ayrılmış bellek sınırıdır.
- Nota bırakma bir damper değil, 80 ms'lik genel bir release zarfıdır; tuş
  bırakma hızı, sustain pedalı ve yarım pedal yoktur.
- Enstrüman parametreleri otomasyon şeridine bağlanmaz; yalnız karttan canlı
  değişir. Preset, randomize ve FX düğmeleri yoktur.
- Çıkış monodur (iki kanala kopyalanır); stereo genişletme, pan ve perde
  başına ses konumu yoktur.
- Session View'ın clip launcher'ı bankadaki örnekleri çaldığı için Pluck orada
  sessizdir; ses, canlı çalma ve export'un kullandığı `NoteInstrument`
  fabrikasından gelir. Session View zaten arka planda tutuluyor (ADR 0013).
- Ses kulakla dinlenmedi; “gerçek gitar gibi” değerlendirmesi yapılmadı.

## Doğrulama

- `pluck_string_rings_and_decays`: 60 notası ses üretiyor ve 40 blok sonra
  RMS ilk bloğun yarısının altına iniyor.
- `pluck_note_starts_on_its_sample`: 300. örneğe konan nota ilk 300 örnekte
  tam sessiz, 300'den sonra duyuluyor (blok başına yuvarlama yok).
- `pluck_note_off_releases_the_string`: nota bırakıldıktan 20 blok sonra RMS
  ilk değerin %5'inin altında.
- `pluck_is_a_registered_builtin_instrument`: anahtar `InstrumentBank`'te
  kayıtlı ve banka sessiz bir girdi döndürüyor.
- `pluck_settings_round_trip_and_clamp`: `encode`/`decode` turu birebir;
  değerler aralığa kırpılıyor; eksik satırlar varsayılanı, bilinmeyenler yok
  sayılıyor.
- `ctest` **11/11**, m3 **215/215**, golden `d3ba07cd1e41de87` değişmedi.
- **Pencere doğrulaması yapılmadı.** Kullanıcı bilgisayarı kullandığı için
  track menüsünde Pluck seçimi, kartın yerleşimi ve gerçek bir pattern'de ses
  henüz pencerede denenmedi; `PhreeDaw M3.exe` Release olarak derlendi ve
  kurulum adımı çalıştı.
