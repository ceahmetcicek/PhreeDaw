# 0074 — Giriş izleme (arm'lı track'in kendi zincirinden)

Durum: **Kabul edildi**

- Kapsam: `2.7` izleme. Giriş, cihazdan gelir ve **arm'lı track'in kendi
  grafiğine bir kaynak** olarak girer: insert zinciri (sırayla), fader, pan,
  post-fader send'ler ve master'dan geçer. Böylece çalan kişi, kaydın duyacağı
  yolu duyar; grafiğin PDC'si girdiyi de diğer kaynaklar gibi hizalar.
- **`MonitorNode`** (`apps/m3/src/MonitorNode.*`): cihaz tamponunu kopyalamaz.
  `setInput()` yalnız işaretçi saklar, `process()` bloğu kanala **ekler**
  (grafik düğüm tamponunu sıfırlayıp gelen kenarları topladığı için "ekle"
  doğru işlemdir). Girdi **tek blokluktur**: her blok yeni bir `setInput`
  ister, gelmezse sessizliktir — geciken bir blok bir önceki sinyali tekrar
  etmez. Sağ kanal null ise mono kabul edilir, sol kanal iki tarafa gider.
- **Track başına bir kaynak, build'de kurulur.** Yalnız `normal` track'ler
  monitor düğümü alır (grup/return kayıt hedefi değildir). Arm değişimi
  topoloji değiştirmez: `setMonitorTrack(TrackId)` atomik bir hedeftir, `0`
  izlemeyi kapatır. Düğüm her zaman grafikte durur ve yalnız o track'e blok
  yönlendirildiğinde ses üretir, bu yüzden arm etmek/çözmek rebuild istemez.
- **Ses thread'i:** callback, `process()` çağrısından hemen önce
  `setMonitorInput(l, r, samples)` ile cihaz tamponunun işaretçilerini verir;
  işaretçiler o callback boyunca geçerlidir, kopya yoktur, tahsis yoktur.
  İzleme açık değilse hiçbir şey verilmez ve düğüm sessiz kalır (null test).
- **Blok bölünürse dilim dilim:** oyuncu bloğu otomasyon adımı veya loop wrap
  yüzünden parçalara ayırabilir; `routeMonitor(offset, chunk)` her parçaya
  kendi dilimini verir, böylece girdinin başı her parçada yeniden çalmaz
  (AGENTS.md kural 3).
- **Transport dururken de duyulur:** canlı MIDI izlemesiyle aynı yol — girdi
  varken oyuncu grafiği render eder, transport ilerlemez, `playing` ve pozisyon
  yayını değişmez. Yani çalmaya başlamadan seviye kontrol edilebilir.
- **Stop, çalmayı bitirir — izlemeyi değil (28 Ekim düzeltmesi).** Grafik
  durunca da açık kaldığı için, Stop anında sesi açık olan bir enstrüman
  `allNotesOff()` almazsa playhead durur ama nota çalmaya devam eder
  (pencerede görüldü: bar durdu, synth susmadı). Nota kapanışları yalnız
  çalma yolundan üretildiği için durdurma artık `clearNotes()` ile birlikte
  basılı canlı notayı da (`liveHeld_`) kapatır. Sonuç: Stop'tan sonra yalnız
  giriş izlemesi duyulur; ekran/MIDI klavyesinden basılı bir tuş sessizleşir ve
  bir sonraki basışta yeniden başlar. Başsız test:
  `stopping_the_transport_silences_a_voice_the_playing_path_left_on`.
- **UI:** transport satırında `Mon` düğmesi, varsayılan **açık** (kayıt için
  gereken bu). Kapatmak arm'ı bozmaz, yani take'i kaybettirmez; dahili
  mikrofonla feedback riskini kesmenin yolu budur. Arm değişince, düğme
  değişince ve oyuncu yeniden kurulunca yönlendirme tazelenir.
- **Sınırlar:**
  - yalnız Arrangement görünümü (ses kaydı orada); Session View'da giriş
    izlemesi yok;
  - arm tekil olduğu için aynı anda tek track izler (`2.7`'nin "arm'lı track"
    tanımı); çok kanallı izleme `1.4` ile birlikte gelir;
  - giriş kanalı seçimi Audio Settings'te (0–2 giriş), izlenen kanal için ayrı
    seçici yok;
  - izleme gecikmesi zincirin latency'si kadardır ve **telafi edilmez**: canlı
    dinlemede doğru olan budur, kayıt yolu ise ADR 0053'teki gibi telafi edilir;
  - grafik düğüm bütçesi: her normal track bir düğüm daha alır. Aşırı uç
    (64 normal track × 8 insert + 40 bus) zaten `maxNodes` sınırına dayanıyordu;
    bu ADR o sınırı değiştirmez.
- **Doğrulama (başsız):** `monitor_node_writes_only_the_block_it_was_given`
  (blok-semantiği, mono eşleme, girdi tüketimi),
  `armed_track_monitors_the_device_input_through_its_inserts_and_fader`
  (insert'ten yarım kazançla çıkış, durmuş transport, mute, arm çözme) ve
  `monitoring_sums_with_playback_and_is_never_played_alone` (çalarken örnek
  örnek toplama). Pencerede gerçek bir mikrofon sinyaliyle denenmedi; bu
  yüzden "kulakla doğrulandı" denmiyor.
