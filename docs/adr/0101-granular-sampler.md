# 0101 — Granüler sampler (`grain:`)

> **Kaldırıldı (9 Kasım 2026):** bu enstrüman ADR 0121 ile silindi; aşağısı tarihçedir.


Durum: **Kabul edildi ve uygulandı (30 Ekim).** Bir `sample:<yol>` track'i
artık track menüsünden **Granular sampler** moduna çevrilebiliyor. Dosya aynı
kalıyor; ses, dosyadan tahıl (grain) bulutları okuyan yeni bir
`GranularInstrumentNode` tarafından üretiliyor. İkinci bir örnek havuzu veya
ikinci bir clip türü yok.

## Sorun

Checklist'in “Granüler sentez” maddesi boştu. Sampler dosyayı kromatik
çalıyor, PhlySynth osilatör tabanlı; bir dosyayı kısa pencerelere bölüp
üst üste bindirerek doku üreten bir araç yoktu. Kullanıcı zaten Explorer'dan
veya browser'dan track'e dosya bırakabiliyor; bu yolu yeniden kullanmak,
ayrı bir dosya seçici ve kaynak yönetimi eklemekten daha az yeni yüzey
gerektiriyor.

## Karar

### Anahtar ve dosya paylaşımı

- Granular mod `grain:<mutlak yol>` anahtarıdır. `sample:` ve `grain:` aynı
  dosyayı işaret eder; `InstrumentBank` dosyayı yalnız `sample:` anahtarıyla
  tutar. `contentFromProject`, `grain:` anahtarını `sample:` anahtarına
  normalize eder (ADR 0024'teki banka tek örnek taşır).
- Track menüsünde, `sample:` veya `grain:` track için **Granular sampler** /
  **Chromatic sampler** satırı modu çevirir. Dosya yolu korunur; mod
  değişikliği `SetTrackInstrument` ile tek undo adımıdır. Enstrüman
  değişimi `pluginState`'i sıfırladığı için sampler ayarları granüler moda,
  granüler ayarlar da geri dönerken taşınmaz; dosya yolu korunur.
- Track'e yeni bir dosya bırakmak da mevcut modu korur: granular track'te
  yeni dosya `grain:` olarak yüklenir. Browser'dan ilk kez bırakılan dosya
  varsayılan olarak `sample:` başlar; granüler mod track menüsünden açılır.

### Motor

- `GranularInstrumentNode`: 8 nota akışı, 128 önceden ayrılmış tahıl.
  Nota akışı `density` kadar tahıl doğurur; nota bırakılınca yeni tahıl
  doğurmaz, yaşayan tahıllar pencerelerini tamamlar.
- Tahıl kaynağı: `position` (dosyada 0..1 okuma noktası), `size` (5..500 ms
  Hann penceresi), `density` (1..40 tahıl/sn), `pitch` (-24..+24 yarım ton,
  notanın üstüne), `spray` (konum rastgeleliği 0..1), `spread` (stereo
  genişlik 0..1) ve `level` (-24..+6 dB).
- Tahıl okuma konumu `spray` ile rastgele dağıtılır; dosya sonunda başa
  sarar. Tahıllar Hann penceresiyle çarpılır, eşit güçlü pan uygulanır.
  Okuma lineer interpolasyonludur; dosyanın kendi örnekleme oranı motor
  oranından farklıysa oran `sampleRate / engineRate` olarak uygulanır.
- 16 değil 8 nota akışı bilinçli: granular bulut tek notada bile yoğun;
  128 tahıl havuzu dolduğunda en yaşlı tahıl biter, yenisi onun yerine
  başlar. Taşma ayırma yapmaz.
- `noteOn`/`noteOff` olayları örnek numarasına göre sıralıdır ve blok içinde
  tam örnekte işlenir (AGENTS.md kural 3). `process()` içinde ayırma, kilit,
  dosya I/O yoktur; her blokta FTZ açılır (kural 7).
- `setPosition` (transport seek) olayları, akışları ve tahılları temizler;
  `allNotesOff` aynı şeyi yapar. Bu, mevcut sampler'ın sert reset
  davranışıyla aynıdır.

### Model ve UI

- Ayarlar `Track::pluginState` içinde `position=…`, `size=…` gibi satırlarla
  saklanır; şema değişmedi (v22). Eksik satırlar varsayılanı alır, bilinmeyen
  satırlar yok sayılır.
- Cihaz kartı sampler/PhlySynth/Pluck ile aynı instrument yuvasındadır:
  yedi knob, başlıkta dosya adı. Knob sürüklerken `GrainControls` atomikleri
  canlı güncellenir; jest bitince tek `SetTrackPluginState` yazılır (tek
  undo).
- Preset, randomize, dosya değiştirme düğmesi ve granüler parametre
  otomasyonu yoktur; kart yalnız canlı kontrol sunar.

## Sınırlar

- Granular mod yalnız `sample:` track'lerden açılır; dahili kick/snare/hat/
  bass, Pluck ve PhlySynth enstrümanlarına uygulanmaz. Ayrı bir granüler
  enstrüman anahtarı ve kendi dosya seçicisi yoktur.
- Kaynak her zaman tek dosyadır; çoklu sample, canlı giriş, granular delay
  veya tanecik bulutunu dondurma (freeze) yoktur.
- Tahıl başına pitch/pan rastgeleliği ayrı parametreler değildir; `spray`
  konumu, `spread` stereo genişliği kontrol eder. Tahıl ters çalma, tahıl
  başına zarf seçimi ve modülasyon yoktur.
- 8 eşzamanlı nota akışı ve 128 tahıl sabittir; daha yoğun ayarlarda en
  yaşlı tahıl kesilir. Parametreler otomasyon şeridine bağlanmaz.
- Session View'ın clip launcher'ı banka örnekleriyle çaldığı için granular
  mod orada duyulmaz; ses Arrangement ve export yolundan gelir.
- Ses kulakla dinlenmedi; track menüsü, kart ve gerçek dosya pencerede
  denenmedi.

## Doğrulama

- `grain_cloud_makes_sound_and_releases`: 220 Hz kaynakla bulut ses üretiyor;
  nota bırakıldıktan sonra tahıllar bitince son blok RMS'i baştaki değerin
  %10'unun altına iniyor.
- `grain_note_starts_on_its_sample`: 300. örneğe konan nota ilk 300 örnekte
  tam sessiz, sonrasında duyuluyor.
- `grain_settings_round_trip_and_clamp`: yedi ayarın `encode`/`decode` turu
  birebir; değerler aralığa kırpılıyor; eksik satır varsayılanı alıyor.
- `grain_track_uses_the_sample_entry`: `grain:` anahtarı `sample:` anahtarına
  normalize ediliyor ve bankadaki tek örnek `contentFromProject` tarafından
  bulunuyor.
- `ctest` **11/11**, m3 **219/219**, golden `d3ba07cd1e41de87` değişmedi.
- Release `phree_m3` derlendi ve kurulum adımı çalıştı. **Pencere turu
  yapılmadı.**
