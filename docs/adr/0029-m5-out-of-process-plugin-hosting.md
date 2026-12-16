# 0029 — Plugin'ler ayrı süreçte: sandbox köprüsü

Durum: **Kabul edildi** (M5'in üçüncü dilimi; ADR 0027'nin süreç içi
`PluginInstrumentNode`'unu değiştirir). **Ek:** efekt/insert zinciri
ADR 0041 ile eklendi; aşağıdaki "yalnız enstrüman" sınırı o kararla
geçersizdir.

## Karar

- **Her plugin örneği kendi sürecinde.** Ana uygulama, enstrüman yüklerken
  kendi ikilisini `--plugin-host "<paylaşımlı bellek adı>"` ile başlatır.
  Çocuk süreç yalnızca bir VST3 örneği, onun editör penceresini ve ses
  döngüsünü taşır; DAW'ın modeline, audio device'ına, UI'ına erişmez.
  Çöken plugin yalnızca o track'i susturur.
- **Taşıma: tek isimli paylaşımlı bölüm** (`Local\PhreeDawSandbox-<pid>-<n>`),
  `Shared` düz struct'ı. Tüm alanlar `std::atomic_ref` ile erişilir; çocuk
  tarafta C++ nesnesi kurulumu varsayılmaz (dosya eşlemesi gibi düşünülür).
  - Ana → çocuk: `inputHead` (event'leri tamamlanmış timeline örnekleri),
    event kuyruğu, `generation`, state isteği, editör isteği.
  - Çocuk → ana: `outputHead` (ringe yazılmış örnekler), `helperGeneration`,
    plugin gecikmesi, state yanıtı, hazır/hata bayrakları, `heartbeat`.
- **Ses:** iki kanallı `float` ring, 65536 örnek (power-of-two). Köprü bloğu
  512 örnek; `AudioNode::process()` gelen bloğu 512'lik parçalara böler, yani
  büyük cihaz blokları da çalışır ve notalar blok başında kuantize edilmez.
  Event başına 16 baytlık kayıt (sample konumu, generation, tür, pitch,
  velocity); kapasite 4096, doluysa **event düşürülür**, ses thread'i beklemez.
- **Gecikme:** köprü `bridgeDelay = clamp(maxBlock + 512, 1024, 16384)` örnek
  geciktirir; düğüm `bridgeDelay + pluginLatency` raporlar. Graph bunu PDC ile
  diğer track'lere uygular, yani plugin track'i diğerleriyle hizalı kalır.
  Ana thread hiçbir zaman çocuğu beklemez: okuma `outputHead`'in gerisinde
  kalırsa o blok sessizdir ve `underruns` sayacı artar.
- **Güvenlik/yaşam döngüsü:**
  - Çocuk ölürse `outputHead` ilerlemez; ana thread'in okumaları ıskalar,
    track sessizleşir. `process()` içinde **süreç canlılığı kontrolü yoktur**
    (syscall yasağı); ölüm yalnızca mesaj thread'inde `isAlive()` /
    `pollHealth()` ile görülür ve durum satırında raporlanır.
  - Köprü gecikmesi kadar (en az 1024 örnek) çalınmış ses, çocuk öldükten
    sonra da ring'de durur; bu kuyruk duyulur, sonrası sessizdir.
  - Track menüsü → *Restart plugin*: host yeniden doğar, kayıtlı chunk
    uygulanır. Yeniden başlatma **eski player yok edildikten sonra** yapılır;
    aksi hâlde ses thread'i silinmiş `HostProcess`'e erişirdi.
  - Tüm host'lar tek bir Windows job nesnesinde
    (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`); DAW çöker ya da zorla kapanırsa
    çocuklar da ölür. Job atanamazsa ortak `quit` bayrağı tek temizlik yolu
    olarak kalır.
  - Çocuğun render iş parçacığı `THREAD_PRIORITY_HIGHEST` ile çalışır ve
    yakaladığında 1 ms uyur. Ana audio callback'i onu beklemez.
- **Durum ve editör:** `getStateInformation` isteği paylaşımlı 4 MiB'lık
  tampon üzerinden, mesaj thread'inde yanıtlanır (ADR 0028'in chunk'ı).
  Editör çocuk süreçte ayrı bir üst düzey pencere olarak açılır; ana pencereye
  gömülmez, çünkü plugin'in UI'si başka bir süreçte yaşıyor.
- **Test kancası:** `Shared::testCrashAfterBlocks` yalnızca testte doludur.
  Sahte host (birim testleri) ve gerçek host aynı alanı okur; gerçek host
  belirtilen bloktan sonra `ExitProcess(3)` ile ölür.

## Neden

ADR 0027/0028'in bilinçli sınırıydı: süreç içi plugin, DAW'ı düşürebiliyordu.
Out-of-process, M5'in çıkış koşulunun ("50 plugin'lik matriste çökme yok")
önkoşulu. Paylaşımlı bellek + atomik ring, IPC kütüphanesi eklemeden
Windows'ta yeterli: ses thread'i kilitlenmez, notalar sample-accurate kalır ve
çöken süreç ana süreçten yalıtılır. JUCE'nin `AudioProcessor` nesnesi yalnızca
çocukta yaşar; ana tarafta plugin'e ait hiçbir kod çalışmaz.

## Bilinçli sınırlar

- **Yalnız enstrüman (ADR 0041 ile genişletildi):** o tarihte efekt/insert
  zinciri, bypass, parametre otomasyonu ve parametre UI senkronu köprüden
  geçmiyordu. Artık efektler de köprüden ses alıp veriyor; parametre
  otomasyonu/UI senkronu hâlâ yok. Editör açıkken yapılan değişiklikler sese
  yansır (aynı süreç), ama DAW parametre değerlerini bilmez.
- **Session View:** plugin track'leri orada hâlâ sessiz (ADR 0027).
- **State yakalama** mesaj thread'inde `getStateInformation` çağırır; büyük
  sampler'larda kısa takılma olabilir. Chunk yalnızca kayıt/kapanış anında
  alınır.
- **Editör penceresi** ayrı bir pencere; DAW'ın track'ine gömülü değil ve
  ana pencerenin modal/always-on-top davranışına katılmaz.
- **Tarama** ayrı süreçte kalıyor (ADR 0027); taranan liste hâlâ ana süreçte
  `KnownPluginList` olarak tutulur.
- **Gecikme sabit:** `pluginLatency` `prepare()` sonrası sabit kabul edilir
  (AudioNode sözleşmesi). Plugin çalarken gecikme değiştirirse PDC yanlış
  kalır; böyle plugin'ler bu dilimde desteklenmiyor.
- **Aynı anda tek örnek/track:** bir track'in bir enstrümanı var (mevcut model
  sınırı). Çoklu instance aynı plugin için ayrı süreç açar.
- **32-bit / sandbox (AppContainer) yok:** çocuk normal kullanıcı süreci;
  plugin'in dosya/ağ erişimi kısıtlanmıyor.

## Sonuçları

- Yeni: `apps/m3/src/SandboxBridge.{h,cpp}` (JUCE'siz köprü, `HostProcess`,
  `SandboxInstrumentNode`), ADR.
- Değişen: `PluginHost.{h,cpp}` (`PluginRack` artık `HostProcess` tutar,
  `--plugin-host` modu, editör penceresi çocukta, state köprüden), `main.cpp`
  (`--plugin-host`, `--render-plugin-crash`), `MainComponent` (fabrika,
  yeniden başlatmanın ertelenmesi, sağlık raporu), `apps/m3/CMakeLists.txt`
  (`SandboxBridge.cpp` çekirdeğe).
- Testler: sahte host ile ses/nota/gecikme, state turu, çökme sonrası sessizlik
  ve yeniden başlatma; toplam `phree_m3_tests` **49/49**.
- Gerçek plugin (Serum 2): `--render-plugin` → peak 0.2837, RMS 0.10669,
  ilk ses 1027, gecikme 1024, **0 underrun**, state 3026 bayt ve belge turu
  birebir. `--render-plugin-crash` → host 16 blok sonra öldü, DAW çıkış kodu
  0, kuyruk sonrası sessizlik ve sağlık raporu doğrulandı.
- Tam `ctest` **10/10** (golden dahil).
- `--plugin-matrix [liste.xml]`, aynı tanılama gövdesini taranmış listenin
  tamamı için döndürür: her plugin kendi sürecinde, `OK / SILENT / LOAD /
  CRASH / STALL / STATE` verdict'i ve sonda problem listesi; çökme/takılma
  varsa çıkış 1. Tarama listesi yoksa çıkış 2.
- **Gerçek koşu (24 Ekim 2026):** 64 enstrüman → 48 OK, 15 SILENT (varsayılan
  yaması/sample'ı boş veya sequencer), 1 LOAD (VOCALOID VSTi; host örnek
  oluştururken `0xC0000409`), 0 CRASH, 0 STALL. O koşuda 125 efekt atlandı;
  ADR 0041 sonrası matris efektleri de geziyor. İlk taramada
  27 tekil paket hata verdi; 11 Arturia paketi stdout ayıklamasıyla kurtarıldı,
  kalanlarda Kontakt 7 (`0xC0000005`), iZotope, bazı WaveShell'ler, Antares ve
  UAD var.
