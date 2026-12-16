# 0043 — PhlyAudio efektleri dahili cihaz olarak (Device view)

Durum: **Kabul edildi** (kullanıcı: "PhlyAudio'daki plugin'leri implement edelim,
Nest ve Synth hariç, Device view alanına sığacak şekilde Ableton gibi")

## Karar

- **Kaynak:** PhlyAudio `modules/phly_core` (commit `b6bb290`, aynı yazar,
  AGPLv3 — ADR 0035 ile uyumlu) `third_party/phly_core/`'a kopyalandı:
  `PhlyModule` sözleşmesi + 21 efekt çekirdeği (GAIN, WIDTH, FILTER, EQ3,
  EQ8, COMP, DRIVE, DELAY, VERB, LIMIT, CRUSH, CHORUS, PHASER, FLANGER, GATE,
  TRANSIENT, DE-ESSER, TAPE, PITCH, CONVOLVE, METER). Synth, Nest rack,
  preset yöneticisi, randomizer ve phly_ui alınmadı. Kod değiştirilmedi;
  güncelleme = dosyaları yeniden kopyalamak.
- **Derleme:** `phree_phly_core` bir CMake INTERFACE kütüphanesi; kaynaklar
  uygulamayla derlenir (JUCE modül kodu bir exe'ye iki kez girmesin).
- **Model:** yeni şema yok. Bir insert `key = "phly:<typeId>"`, `state` =
  parametre değerleri metin olarak (`id=value` satırları; eksik id varsayılan,
  bilinmeyen id yok sayılır, boş = varsayılan patch).
- **Motor:** `PhlyModuleNode` (AudioNode) modülü sarar; kanal işaretçilerini
  sahiplenmeyen bir `AudioBuffer` ile verir (tahsis yok) ve blok başına
  denormal'leri kapatır. Modül örnekleri **`PhlyRack`**'te yaşar (insert id
  başına), graph'ta değil — plugin host'larıyla aynı desen. Böylece knob
  çevirmek motoru yeniden kurmadan sesi değiştirir (`Module::setParam`
  atomik, modül 20 ms yumuşatır). Export aynı modülleri kullanır.
- **Undo:** bir knob hareketi bitince tek `SetTrackInserts` (yalnız state
  değişir). Undo snapshot'ı Phly state'ini yok sayar → yeniden kurulum yok;
  undo/redo sonrası `PhlyRack::syncStates` modele göre modülleri günceller.
- **UI (Device view):** üstte enstrüman + ADD EFFECT (alt menüler: PhreeDaw
  devices / VST3 effects); altında soldan sağa yatay kaydırılan **cihaz
  kartları**: başlık (açma/kapama = bypass, ad, ◀ ▶ sırala, × sil), gövdede
  parametre tanımlarından üretilen knob / ON-OFF / seçici hücreleri, şerit
  yüksekliğine göre satırlara dizilir. VST3 efekt kartında EDIT. Track
  menüsünde de "Add PhreeDaw device".

## Neden

PhlyAudio'nun modül sözleşmesi (parametre tanımları = tek doğruluk kaynağı,
atomik parametreler, kendi içinde yumuşatma) PhreeDaw insert zincirine
doğrudan oturuyor; ayrı süreç ve köprü gecikmesi olmadan, tam PDC'siz
(0 gecikme) çalışan dahili efektler Faz 5'i (EQ, kompresör, reverb, …) tek
adımda kapatıyor. PhlyAudio'nun rack kartı 340 px yüksek ve Nest'e bağlı
olduğu için Device şeridine sığmıyor; kompakt kartlar yeniden yazıldı.

## Sınırlar

- **Gecikme raporu yok:** `phly::core::Module` gecikme bildirmiyor; DRIVE ve
  TAPE'in 4x IIR oversampling'i (birkaç örnek) ve PITCH'in içsel gecikmesi
  PDC'ye girmiyor.
- ~~**CONVOLVE özel IR yükleme yok.**~~ ADR 0103 ile CONVOLVE özel IR
  yükleyebiliyor; dosya yolu insert state'inde `ir=...` satırında tutuluyor.
  Bunun için `ConvolveModule`'a yalnız okunan `getIrPath()` erişimcisi ve
  `prepare()` sonunda bekleyen IR isteğini temizleyen bir blok eklendi;
  dosyaları yeniden kopyalarken ikisi de korunmalı.
- **EQ8 / METER özel panelleri yok:** EQ8 ~45 parametresiyle genel ızgarada
  gösteriliyor (eğri ekranı yok); METER'ın görsel göstergesi yok, GR
  göstergeleri yok.
- **Parametre otomasyonu yok** (9.1 ayrı iş). Preset / randomizer yok.
- Rebuild (ör. başka bir edit) modülleri yeniden `prepare` eder: o anda
  reverb/delay kuyruğu sıfırlanır.
- Session View insert çalmaz (ADR 0041 ile aynı).

## Doğrulama

- `phree_devices_tests` (ctest `m3_devices`): 21 cihazın hepsi gürültüyü
  sonlu çıkışa işliyor; state metni gidiş-dönüş, varsayılanlar ve
  `syncStates`; varsayılan GAIN bit-exact geçiş (null test).
- Pencerede: Kick'e COMP ve EQ8 eklendi, kartlar Device alanında; THRESHOLD
  knob'u sürüklendi (−18 → 0 dB), değer ve uygulama doğru. Ses kulakla
  dinlenmedi.
