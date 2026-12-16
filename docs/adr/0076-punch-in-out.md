# 0076 — Punch in/out (bölgede kayıt)

Durum: **Kabul edildi** — motor/model testleri var, pencerede denenmedi.

## Karar

- **Bölge yeni bir çift işaretçi değil, işaretli loop aralığıdır** (ADR 0045).
  İkinci bir "kayıt bölgesi" eklemek modele ikinci bir zaman kavramı sokardı;
  şerit zaten var, sürükleniyor ve projede saklanıyor.
- Punch açıkken ses kaydı yalnız `[start, end)` aralığına yazar. Ses thread'i her
  process bloğunu pencereye **örnek hassasiyetinde** keser (`sliceTakeBlock`,
  `TakePlan.*`): blok sınırına yuvarlama yok (AGENTS.md kural 3). Bloğun başı ve
  sonu ayrı ayrı kırpılır.
- **Pencere playhead zamanındadır ve bir gecikme kaydırılmıştır.** Playhead `p`'de
  gelen giriş, `p - latency` anında çalınan sesti; bölge bu yüzden
  `[start + latency, end + latency)` aralığında yakalanır ve take bölge
  başlangıcına **`offset 0`** ile yerleşir. Loop'suz bir take'in aksine
  atılacak lead-in yoktur: kırpma zaten yakalama anında yapıldı.
- **Out noktasında take kendiliğinden kapanır.** Ses thread'i `punchDone_`
  atomiğini işaretler (dosya kapatmaz, modele dokunmaz); mesaj thread'i
  `finishAudioRecording()` çağırır. Çalma devam eder — punch yalnız kaydı bitirir.
- **Loop açıkken punch reddedilir.** Loop kaydı zaten tur başına bir clip veriyor
  (ADR 0075) ve transport sarınca bir turun son `latency` örnekleri sarımdan
  *sonra* yakalanır: dosyada turun kuyruğu bir sonraki turun başından sonra
  düşerdi. Bu yüzden `REC` açıkça "punch needs loop off" der, sessizce yanlış
  sırada bir take üretmez.
- **Tek komut:** take'in kapladığı aralık boşaltılır (ADR 0051), dosya ve clip
  tek `CommandGroup` ("RecordAudio") içinde girer; `Ctrl+Z` bütün punch'ı geri
  alır (test: `punch_take_lands_on_the_region_and_undoes_once`).
- Take düzeni take **başlarken** sabitlenir (`recordLoopLength_`), böylece kayıt
  sürerken bölge değiştirilse bile take kendi düzenini korur.
- **Take'in clip id'si, bölme ile aynı sayaçtan gelir.** Bölge mevcut bir
  clip'in ortasına denk gelince aralık temizleme kuyruğu ayırıp ona bir id
  veriyor; take ayrı bir `nextClipId()`'den aldığında aynı numarayı alıp
  `AddClip`'te sessizce reddediliyordu (28 Ekim'de pencerede görüldü). Bu yüzden
  `spanClearingSteps` sayaç referansı alan biçimiyle kullanılır; aynı düzeltme
  ses/MIDI import yollarına da uygulandı.
- Arayüz: transport satırında `PUNCH` çipi (loop'un yanında, kırmızı çünkü işi
  kayıt), kısayol `SHIFT+P`. Satır 978 px'in altına inince çip gizlenir (tempo,
  pozisyon ve sağdaki blok sığmıyor); `SHIFT+P` ve durum satırı çalışmaya devam
  eder, hiçbir kontrol sıfır genişliğe sıkıştırılmaz.

## Doğrulama

Motor/model testleri: `punch_cuts_blocks_at_the_window_edges`,
`punch_take_lands_on_the_region_and_undoes_once`,
`take_over_the_middle_of_a_clip_splits_it_and_lands`.

Pencere (kurulu kopya, gerçek mikrofon, 28 Ekim): çip çalışıyor; playhead 0'da
iken bölge BAR 6–10'da take bar 6'da başladı (öncesi yazılmadı); bölge
BAR 5–5.4'te clip tam `418064` başlangıcı, `23226` uzunluğu ve `off 0` ile
oturdu; kayıt out noktasında kendiliğinden bitti, çalma sürdü; loop açıkken
`REC` reddetti ve nedenini söyledi. Kullanıcının oturumu sonra geri yüklendi.

## Sınırlar

- Ayrı in/out işaretçileri yok: punch loop şeridini paylaşır. Bölge işaretli
  değilse `REC` "mark a region first" der; loop açıksa "turn loop off" der.
- Punch yalnız **ses** kaydına uygulanır. MIDI take seçili clip'in pattern'ine
  yazmaya devam eder (ADR 0050); notaları bölgeye göre süzmek ayrı bir karar.
- Playhead bölgenin içindeyken `REC`'e basılırsa kayıt playhead'den başlar
  (in noktası geriye dönük doldurulmaz — take, çalınmayan sesi uydurmaz).
- Punch durumu projeye kaydedilmez: arm, giriş seçimi ve `MON` gibi UI durumu.
- Loop kaydı + punch birlikte kullanılamaz; comping (ADR 0075 sınırı) hâlâ yok.
