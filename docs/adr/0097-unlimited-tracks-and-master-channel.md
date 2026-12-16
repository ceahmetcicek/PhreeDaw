# 0097 — Sınırsız track ve arrangement'ta sabit master kanalı

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Track/grup/return/insert
sayısındaki 64 + 32 + 8 = 104 sınırı kaldırıldı; arrangement'ın altına,
track'ler kayarken yerinde kalan bir **master kanalı satırı** ve her track
başlığının en sağına stereo bir metre eklendi. Birim testleri geçiyor;
master satırı ve track metreleri kurulu Release'te pencerede görüldü.

## Sorun

- ADR 0067 track sayısını 64 normal + 32 grup + 8 return'e çıkarmış, motorları
  bu sayıya göre sabit dizilerle boyutlandırmıştı
  (`ArrangementPlayer::maxTracks`, `ClipLauncher::maxMixTracks`,
  `ArrangementView::maxTracks`, `SessionCapture::maxTracks`). Yeni track
  eklemek bu sayılarda sessizce reddediliyordu ve `AudioGraph` 1024 node /
  4096 edge ile sabitlendiği için insert yoğun projelerde build başarısız
  olabiliyordu.
- Arrangement görünümünde master seviyesi yoktu: kullanıcı miks seviyesini
  görmek için MIXER sekmesine geçmek zorundaydı.

## Karar

### Track sayısı

- `SessionContent.h`'den `maxProjectTracks`, `maxGroupTracks`,
  `maxReturnTracks`, `maxMixTracks` kaldırıldı. `makeAddTrack` ve
  `makeAddBus` artık sayı kontrolü yapmıyor; tek koşul geçerli proje şekli
  (en az bir normal track).
- `ArrangementPlayer::activeClip_` ve `ClipLauncher`'ın
  `activeScene_`/`pendingScene_` dizileri `std::vector<std::atomic<...>>`
  oldu; `build()` projedeki track sayısına göre boyutluyor. Audio thread
  yalnız `built_` kurulduktan sonra bu vektörlere erişiyor, dolayısıyla
  gerçek-zamanlı yolda ayırma yok.
- `ArrangementView::activeClips_` de vektör; `setProject` projedeki track
  sayısına göre `assign` ediyor. Satırlar (grup ağacı, katlama, kaydırma)
  zaten dinamikti.
- `SessionCapture::open_` vektör; `start()` track indeksi büyüdükçe büyür.
  Bu sınıf yalnız message thread'de çalışır.
- `ClipLauncher`'ın istek ve capture olaylarındaki `track`/`scene` alanları
  `std::uint8_t` idi; 255 track'te taşacaktı. `int` yapıldı. 255'ten fazla
  session clip'ini reddeden `clipIndex` kontrolü de kaldırıldı.
- Track başına insert zinciri de artık sabit değil: `maxTrackInserts = 8`
  kaldırıldı; `Project::setTrackInserts` ve okuyucu yalnız kimlik/anahtar
  geçerliliğini kontrol ediyor. DetailPanel kartları zaten yatay kaydığı
  için 8'den uzun zincirler aynı şeritte gösteriliyor; menülerdeki
  "dolu" pasifleştirmeleri kaldırıldı.
- `AudioGraph` başlangıçta 1024 node / 4096 edge ayırıyor, ama `addNode()`
  ve `connect()` havuz dolduğunda ikiye katlıyor. İkisi de message-thread
  çağrısı; sınıfın sözleşmesi zaten `process()` ile eşzamanlı
  çalıştırılmamalarını gerektiriyor. `process()` hâlâ ayırma yapmıyor.
  `maxNodes`/`maxEdges` artık başlangıç kapasitesi, üst sınır değil;
  `nodeCapacity()`/`edgeCapacity()` test için açıldı.

### Master kanalı

- Arrangement'ın en altı, başlığı ve lane'i olan normal bir track satırı
  gibi davranır. `tracksArea()` track satırlarını ve scroll bar'ı verir;
  `gridArea()` altından `masterRowHeight()` kadarını ayırır, `masterArea()`
  aynı yüksekliği döndürür. Track'ler üstteki alanda kayar, master **son
  satır** olarak sabit kalır.
- `masterRowHeight()`, bir lane'in payını hesaplar:
  `laneHeightFor(tracksArea().getHeight(), rows + 1)`, 44..200 px arasında.
  Böylece master, üstündeki track satırlarıyla aynı yüksekliktedir ve
  dikey zoom'u izler. Ölçüm: 7 track'li pencerede track satırı ve master
  satırı ikisi de 64 px.
- Satır iki parçalı: solda `masterHeaderBounds()` (track başlığı sütunu,
  track'lerle aynı 2 px boşluk), sağda `masterLaneBounds()` (zaman lane'i).
  Lane, track lane'leriyle aynı zemin, seam ve dikey grid çizgilerini alır;
  playhead master'ın altına kadar uzanır. Başlık bir track başlığı gibi
  çizilir: solda renk şeridi, üstte **MASTER** ad çubuğu, altında fader.
- İçerik: **MASTER** etiketi, `-60..+6 dB` aralığında yatay fader, dB
  değeri, **L / R ayrı iki peak metre** ve her kanal için **peak-hold**
  işareti. Fader, mixer'ın master fader'ı ile aynı `SetMasterGain` yolunu
  kullanır: sürüklerken canlı (motorun atomik master kazancı), bırakınca
  tek `SetMasterGain` ve tek undo; çift tık 0 dB'ye döndürür.
- Metre, ses callback'inin kanal başına yazdığı `peakLeft_` / `peakRight_`
  atomiklerini okur. Timer iki değeri ayrı ayrı 0.84 ile söndürür
  (`meterLevelLeft_` / `meterLevelRight_`); transport çubuğu ve mixer eski
  tek çubuğu için bunların maksimumunu (`meterLevel_`) kullanmaya devam eder.
  Değerlerden biri değişince arrangement yeniden çizilir. Mono çıkışta iki
  kanal aynı peak'i gösterir.
- Peak-hold, canlı seviyeden yüksek olduğu sürece ince bir çizgi olarak
  çizilir. Yeni bir tepe 1.5 s tutulur, sonra saniyede 0.45 hızla bırakılır;
  süre timer tik sayısına değil `juce::Time::getMillisecondCounterHiRes()`
  duvar saatine bağlı, böylece timer gecikse de kısalmaz. Yalnız UI
  thread'inde güncellenir.
- Fader eşlemesi doğrusal: `db = -60 + clamp(x, 0, 1) × 66`. Mixer'ın
  master aralığıyla aynı. Yalnız fader'ın kendi alanı sürükleme başlatır;
  MASTER etiketine, metreye veya lane'e tıklamak kazancı değiştirmez ve
  zaman seçimi başlatmaz. Başlıkta çift tık 0 dB'ye döndürür.

### Track metreleri

- `ArrangementPlayer::build`, her track'in fader/otomasyon çıkışından sonra
  (send'lerden önce) bir `TrackMeterNode` ekler. Node pass-through'dur ve
  sıfır gecikme bildirir, dolayısıyla miks ve PDC değişmez. Blok tepe
  değerlerini L/R ayrı atomiklerde yayınlar; UI timer'ı her track için bir
  kez `takeTrackPeak()` ile okur.
- `ArrangementView::headerRouting`, başlığın **tüm yüksekliğini** kullanan
  10 px'lik metre alanını en sağdan ayırır; isim çubuğu ve S / O / arm
  çipleri kalan genişliği paylaşır. Böylece metre, Ableton'daki kanal
  metreleri gibi satır boyunca uzanır, yalnız başlık satırında kalmaz.
- Metre iki 4 px çubuk (L solda, R sağda) ve aralarında 2 px boşluk çizer.
  Canlı çubuk accent renginde, 0 dB'yi aşan tepe kırmızıdır; peak-hold
  çizgisi master kanalıyla aynı 1.5 s / 0.45 bırakma kuralını kullanır.
- Track metreleri post-fader'dır: mute/solo ile susturulan track sıfıra
  iner, master fader'ı track metrelerini değiştirmez. Değer yalnız
  değiştiğinde arrangement yeniden çizilir.
- Metreler `paint` ile çizilir; UI Automation ağacında görünmez.

## Sınırlar

- Insert zinciri sayıca sınırsız ama her insert bir graph node'u ve kendi
  plugin sürecini açabilir; pratik sınır bellek/CPU. DetailPanel kartları
  yatay kayar, dikey büyümez.
- Session View ızgarası hâlâ ilk 4 lane'i gösterir (`numSessionTracks`);
  bu bir görünüm kararı, model/motor sınırı değil. Sahne sayısı 16'da
  kalıyor (`maxScenes`).
- Track sayısı arttıkça `build()` maliyeti artar: graph her node
  eklemesinde topolojiyi yeniden sıraladığı için O(n²) eğilimlidir. Pratik
  sınır bellek ve build süresidir; üst sınır yok.
- Master kanalı ve track metreleri `paint` ile çizilir, ayrı bir
  `Component` değil; UI Automation ağacında görünmez. L/R çubukları gerçek
  kanal peak'leridir; peak-hold 1.5 s / 0.45-per-second sabit, kullanıcı
  ayarı veya RMS yok.
- Fader doğrusal; mixer'daki eğriyle birebir aynı his garanti edilmez.

## Doğrulama

- `many_tracks_build_without_a_cap`: 128 normal + 40 grup + 16 return =
  **184 track** ile `ArrangementPlayer::build` başarılı; 160 track'li
  projede de track ekleme reddedilmiyor.
- `case12_nodePoolGrows` (`phree_tests`): 1024 node dolduktan sonra
  `addNode` büyümeye devam ediyor, kapasite artıyor, `nullptr` reddediliyor.
- Model: 20 insert'lik zincir yazılıp yeniden okunuyor (`PersistenceTests`,
  şema değişmedi).
- `phree_m3_tests` **203/203**, `phree_model_tests` **70/70**, `ctest`
  **11/11**, golden `d3ba07cd1e41de87` değişmedi.
  `track_meter_publishes_block_peaks_and_take_resets_them` meter'in
  pass-through kaldığını, blok tepesini, take sonrası sıfırlandığını, mono
  bloğu iki kanala kopyaladığını ve reset'i sınıyor.
- **Pencere doğrulaması (30 Ekim, kurulu Release, 1920×1080, 7 track):**
  MASTER satırı track'lerin altında, onlarla aynı yükseklikte göründü.
  Tekerlekle 6 adım aşağı kaydırılınca üstteki track'ler kaydı, MASTER
  satırı ve lane'i yerinde kaldı; geri kaydırınca görünüm döndü. Fader'a
  x=330 tıklaması **−36.3 dB**, çift tık **0 dB**, status satırı
  `master: ...` oldu. Etikete/lane'e tıklamak kazancı değiştirmedi.
- **Stereo metre (30 Ekim, aynı kurulum):** kopya projede iki normal track
  aynı 7.7 s'lik kaydı çaldı; biri pan **−1 / 0 dB**, diğeri pan **+1 /
  −12 dB**. Transport çalarken (BAR 001 BEAT 4.2) çekilen ekranda **L çubuğu
  R'den belirgin uzun** çıktı; yani iki kanal ayrı ölçülüyor, tek peak
  kopyalanmıyor.
- **Peak-hold (30 Ekim):** 440 Hz / 0.5 genlikli test tonu, sol pan −1 /
  0 dB, sağ pan +1 / −12 dB. Timer günlüğü tepeyi **0.662** olarak
  kaydetti ve **1.5 s** boyunca sabit tuttu, sonra bırakma başladı;
  durdurulduktan sonra alınan ekranda L işareti **%73**, R işareti **%20**
  konumundaydı, 2.4 s sonra ikisi de yoktu. Canlı çubuklar sıfıra inerken
  işaretlerin kalması peak-hold'un çalıştığını gösteriyor.
- **Track metreleri (30 Ekim, aynı kurulum):** 7 track'li projede "Left"
  track'i pan −1 / 0 dB, "Right" track'i pan +1 / −12 dB ile çaldı.
  Track başlıklarının en sağındaki tam yükseklik metrede Left'in **sol**
  çubuğu, Right'ın **sağ** çubuğu doldu; master satırının en sağındaki L/R
  metre de aynı anda hareket etti. Master fader'ı −3.9 dB'ye sürüklemek
  track metrelerini değiştirmedi (post-fader, master öncesi). Çalma
  durdurulduktan 200 ms sonra alınan ekranda canlı çubuklar inmişken ince
  hold çizgisi hâlâ görünüyordu; 2.4 s sonra çizgi de yoktu.
