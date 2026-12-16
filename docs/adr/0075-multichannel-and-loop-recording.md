# 0075 — Çok kanallı kayıt ve loop kaydı (her tur bir clip)

Durum: **Kabul edildi**

- Kapsam: `1.4` çok kanallı kayıt + `2.7`'nin loop tarafı. Arm artık **tekil
  değil**: birden çok track aynı anda arm'lı olabilir ve her biri **kendi
  girişinden** kaydeder. Loop açıkken yapılan kayıt, her turu ayrı bir clip
  olarak bırakır. Tek clip modeli korunur: yeni bir clip türü, take lane veya
  take listesi yok — hepsi `Clip { contentRef, placement, loopStart/End,
  launchProps }`.
- **Arm ve giriş seçimi UI durumudur**, proje verisi değil (arm zaten ADR
  0074'te öyleydi). Bu yüzden `.phd` şeması değişmedi, eski projeler aynen
  açılıyor. Bir proje yeniden açıldığında arm kapalı ve giriş `stereo` başlar.
- **Track başına giriş:** `TakeInput` üç değer taşır — `input1` (mono, iki
  tarafa), `input2` (mono, iki tarafa), `stereo` (1+2 olduğu gibi). Seçim
  Arrangement başlığındaki arm çipine **sağ tık** menüsünden yapılır;
  sol tık arm'ı çevirir (önceki davranış bozulmadı). Cihaz bir kanalı hiç
  açmadıysa istenen kanal yerine açık olan kanal kullanılır, hiç giriş yoksa
  take sessiz kalır — yani hiçbir durumda geçersiz işaretçi okunmaz
  (`pickTakeInput`, `RecordingInput.*`).
- **Ses thread'i:** sabit `std::array<TakeSlot, 16>` durur; slot başına
  yalnız dört atomik alan (`writer`, `mode`, `startSample`, `frames`). Her
  callback: `startSample`'ı transport pozisyonuyla CAS ile bir kez damgalar,
  kanalı seçer ve `ThreadedWriter::write` ile FIFO'ya bırakır. Tahsis, kilit,
  dosya G/Ç yok (AGENTS.md kural 1); yazma işini `recordThread_` yapar.
- **Hepsi ya da hiçbiri:** bütün take dosyaları açıldıktan *sonra* yazıcı
  işaretçileri yayınlanır. Bir dosya açılamazsa o track atlanır, diğerleri
  kaydeder; hiçbiri açılamazsa kayıt hiç başlamaz ve durum satırı nedenini
  söyler. Take klasörü de tek bir deneme dosyasıyla seçilir
  (`<proje> Recordings` → Belgeler → geçici klasör), böylece tek geçişin
  dosyaları iki ayrı yere düşmez.
- **Loop kaydı:** take tek bir sürekli dosyaya yazılır; bitince
  `splitTakeIntoSegments` (`TakePlan.*`, saf fonksiyon) dosyayı tur başına
  böler. Paylaşılan mantık: ilk duyulabilir dosya örneği `latency`dir, bir
  turun uzunluğu loop bölgesinin uzunluğudur, son tur yalnız gerçekten
  kaydedileni alır (sessizliği içerik saymaz).
- **Turlar timeline'a sırayla yerleşir** (kaydın başladığı noktadan itibaren
  birbiri ardına). Bu bilinçli: clip modelinde take lane yok, aynı zaman
  aralığına birden çok clip konamaz. Sıraya dizmek hiçbir turu sessizce
  çöpe atmaz; kullanıcı istemediği turları siler. Take comping ve loop
  bölgesine hizalama (kayıt playhead'den başlar) hâlâ yok — bunlar
  `ROADMAP.md`'nin v0.1 dışı listesinde. Punch in/out sonradan eklendi, ayrı
  ADR: 0076.
- **Yazma ve undo:** take'in kapladığı aralık önce boşaltılır (`ADR 0051`
  kuralı: düşen kazanır, altındaki clip kırpılır/bölünür/ silinir), sonra
  `AddAudioFile` ve tur başına `AddClip` gelir. Hepsi **tek** `CommandGroup`
  ("RecordAudio") içindedir: üç track arm'lı ve loop açıkken bile bir kez
  Ctrl+Z bütün geçişi geri alır (dosya havuzdan, clip'ler track'ten, eski
  clip'ler eski hâline döner).
- **İzleme:** kayıt çok kanallı olsa da izleme tek track'tedir — en son arm
  edilen track (`primaryArmedTrack`). `MonitorNode` track başına kurulu
  olduğundan çok kanallı izleme topoloji değişikliği ister; bu ADR onu
  yapmaz, `2.7`'nin "arm'lı track" tanımı korunur.
- **Sınırlar:** aynı anda en fazla 16 take; bir take en fazla 256 tura
  bölünür; loop uzunluğu kayıt biterken okunur (kayıt sırasında loop
  değiştirilirse bölme ona göre yapılır); take dosya adı
  `Take <tarih> <saat> <track>.wav`, 24-bit / cihaz örnekleme hızı.
- **Doğrulama (bu tur):**
  - `take_splits_once_without_loop`, `take_splits_one_clip_per_loop_turn`,
    `take_short_or_negative_produces_nothing` — bölme matematiği (latency
    telafisi, son turun kısa kalması, boş/sessiz take).
  - `take_input_picks_the_device_channels` — üç mod, mono cihazda geri
    düşme, girişsiz cihazda sessizlik.
  - `loop_take_lands_one_clip_per_turn_and_undoes_once` — üç turluk take'in
    tek komutla yerleşmesi, altındaki clip'in kırpılması, tek undo ile
    projenin bayt bayt eski hâline dönmesi ve dosya havuzunun boşalması.
  - `ctest` 11/11, M3 testleri 118/118, golden hash değişmedi.
  - **Pencerede denenmedi:** çok arm'lı gerçek kayıt, sağ tık giriş menüsü ve
    loop kaydı bu turda arayüzde çalıştırılamadı (masaüstü kullanımdaydı,
    koordinat tıklamaları güvenilir değildi). Yukarıdaki testler motor/model
    yolunu kanıtlar; "pencerede görüldü" denmiyor.
