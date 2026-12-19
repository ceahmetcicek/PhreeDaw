# PhreeDaw — durum raporu

Tarih: **19 Aralık 2026**. Bu belge "şu an ne var, ne doğrulandı, ne açık"
sorusunun tek cevabıdır; checklist bu belge üzerinden yürütülür. Geçmiş git
tarihçesinde, kararlar `docs/adr/` (0001–0125).

Sürüm: **0.2.0**. Numara kök `CMakeLists.txt`'teki `project(VERSION)`; exe dosya
sürümü, `getApplicationVersion()` ve FILE → About aynı değeri okur. Sürüm
notları `CHANGELOG.md`.

**18 Aralık 2026:** Sürüm 0.2.0 (CHANGELOG). Belgeler yayına göre
toparlandı; kod değişmedi.

**19 Aralık 2026:** Master otomasyonu (ADR 0124, şema v29): MASTER başlığına
sağ tık → Automation; master fader'ı ve master cihaz parametreleri MASTER
satırında şerit olarak çizilir. Device view'da knob'a sağ tık o parametrenin
şeridini gösterir (track'lerde de). Başsız testler: model (komutlar, kısıtlar,
dosya turu, v28 okuma, undo) ve motor (volume şeridi örnek örnek, cihaz
şeridi 64 örneklik adımda, şeritsiz graf bit bit aynı); `m3_unit` **356/356**
kurulu klasörden, golden `b15e37645ee81929` değişmedi. `--export-mix` ile
şeritli bir kopya render edildi: Mix şeridi 1 s'de 0 → 1 (−22,9 → −27,0 dB
RMS), volume şeridi 2 s'de −20 dB (−47,1 dB RMS). **Pencerede tıklanarak
denenmedi** (şerit çizimi, menü, knob sağ tığı).

**19 Aralık 2026:** Track freeze (ADR 0125, şema v30): track başlığına sağ tık
ya da Edit menüsü → Freeze Track / Unfreeze Track. Enstrüman + MIDI efektleri
+ insert'ler + kanal şeridi fader öncesinden `<proje> Media/Freeze/` altına
32-bit float WAV olarak kendi thread'inde render edilir (PDC kırpılır, kuyruk
sessizliğe ya da 30 s'ye dek) ve zincirin yerine çalar; fader, pan, mute/solo,
send, çıkış ve volume/pan şeritleri canlı kalır. Donmuş track'in clip, nota ve
cihaz düzenlemeleri modelde reddedilir (durum satırı söyler), tempo değişimi
de. Başsız testler: model (komut, dosya turu, v29 okuma, salt okunur koruma,
örnekleme hızı, undo) ve motor (300/77 örnek gecikmeli insert'lerle donmuş
miks canlı miksle **bit bit aynı**, undo/redo). `m3_unit` **357/357** kurulu
klasörden, model **78/78**, golden `b15e37645ee81929` değişmedi. Bulunan iki
eski sorun (ADR 0125'te): gecikmeli zincirli track'in volume/pan şeridi canlı
motorda zincir gecikmesi kadar erken uygulanıyor; mixdown export kanal
şeritlerini (EQ/COMP) kurmuyor. **Pencerede tıklanarak denenmedi** (menüler,
render ilerlemesi, FROZEN görünümü, VST3 track'i freeze etme).

**18 Aralık 2026:** Proje açılışı düzeltildi (CHANGELOG, Unreleased). Açılış
artık boş `UntitledN` klasörü bırakmıyor (pencerede ve başsız modlarda): yazma
denetimi klasörü yaratmıyor, dokunulmamış yeni proje otomatik kaydedilmiyor;
klasör ilk yazımda açılıyor. FILE → Open Last Project, ilk otomatik kayıttan
sonra da açılışta bulunan projeyi gösteriyor. Dokunulmamış yeni proje `*`
almıyor ve kapanışta sormuyor. Üç yeni test (`m3_unit` **355/355**, kurulu
klasörden; golden `b15e37645ee81929` değişmedi). Kurulu uygulama iki kez
dokunmadan açılıp kapatıldı: yeni klasör yok, soru yok, `last-project.txt`
değişmedi; `--export-mix` ve `--ui-snapshot` da klasör bırakmadı. Menünün
etkin göründüğü pencerede tıklanarak denenmedi (testle ve dosya durumuyla
doğrulandı).

**18 Aralık 2026:** Master zinciri ve adım sekanslayıcı gerçek pencerede, kurulu
0.2.0 ile tıklanarak denendi (kulakla değil, metrelerle).

- Sekanslayıcı: eklendi, enstrüman kartının önünde açıldı; Free modunda klipsiz
  ses üretti; **Random** deseni çizdi; `<` `>` deseni değiştirdi, kart yerinde
  kaldı. Fabrika deseni seçmek Mode'u Key'e çeviriyor (Free'de çalarken ses
  kesiliyor).
- Master: MASTER satırı ve mikser şeridi master'ı seçti; Add effect → Verb
  master'a eklendi; bypass ve Ctrl+Z / Ctrl+Shift+Z çalıştı; Save As + yeniden
  açınca Verb ve sekanslayıcı geri geldi (şema 28, `master.inserts`).
- `--export-mix` ile Verb'lü / Verb'süz render: −25,1 / −22,9 dB RMS, ikisi de
  sesli.

**16 Aralık 2026:** Kaynak GitHub'da açık: `github.com/ceahmetcicek/PhreeDaw`,
tek commit'lik `main` ("initial public release"). Eski tam geçmiş yerel
`master` dalında duruyor.

**11 Kasım 2026:** PhlySynth'in filtreleri dört şeritli SSE'de çalışıyor: ses
başına maliyet %12–34 düştü. Chorus %40, Flanger %31, Reverb %28, Tape %9 hızlandı.
Hepsinde çıkış bit bit aynı (ayrıntı §Performance). Motor: `SamplerNode` ve `GainNode`
döngüleri, 64 kanallı çalma 1,49 → 1,24 ms (%16), yine bit bit aynı.

**11 Kasım 2026:** Master kanalına cihaz zinciri geldi (ADR 0123, şema v28):
MASTER satırına ya da mikserdeki master şeridine tıklayınca Device view master'ın
insert zincirini ve EQ/COMP şeridini gösterir; zincir tüm mix'i master
fader'ından önce işler. Master'da cihaz yoksa render bit bit aynı (golden
`b15e37645ee81929` değişmedi).

**9 Kasım 2026:** Pluck, WaveFM, PhlyWave ve Granular kaldırıldı (ADR 0121).
Aşağıda onları anan satırlar tarihçedir; eski projelerde bu kanallar boş
enstrümanla (Granular: Sampler ile) açılır.

**9 Kasım 2026:** Canlı adım sekanslayıcı eklendi (ADR 0122): canlı MIDI efekt
zincirinin sekizinci cihazı, 16 adım, Key/Free, şarkı ızgarasına örnek-doğru
oturur, 37 değer taşır. Şema değişmedi (v27).

---

## 1. Çalıştırma

- Kısayol: Masaüstündeki **`PhreeDaw.lnk`** →
  `%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe`. Release derlemesi
  (`cmake --build build --config Release`) POST_BUILD adımında bu kopyayı
  günceller ve kısayolu aynı exe'ye bağlar.
- Derleme: `cmake --build build --config Release`
- Testler: `ctest --test-dir build -C Release`
- Başsız plugin testleri:
  `"PhreeDaw M3.exe" --render-plugin <paket.vst3>`,
  `--render-effect <paket.vst3>`, `--render-plugin-crash <paket.vst3>`,
  `--plugin-matrix [liste.xml]` (enstrüman + efekt).
- Proje bir **klasördür** (ADR 0112): `<ad>/<ad>.phd` ve yanında
  `<ad> Media/`. Her düzenleme açık `.phd` dosyasına kaydedilir; FILE →
  **Save As...** seçilen adı klasör yapar, FILE → **Collect All and Save**
  projedeki bütün ses dosyalarını o klasöre kopyalar. Varsayılan oturum
  `Documents\PhreeDaw\M3\M3.phd`; açılıştaki yeni proje
  `Documents\PhreeDaw\Projects\Untitled\Untitled.phd`. Son proje yolu
  (`last-project.txt`), plugin listesi (`vst3-plugins.xml`) ve browser
  klasörleri (`browser-places.txt`) `%APPDATA%\PhreeDaw` altındadır.
- **Kullanıcı Kütüphanesi (User Library)** (ADR 0116):
  `Documents\PhreeDaw\User Library\` altında `Samples` ve `Kits` klasörleri;
  tarayıcıda **Open folder** ve **Refresh** ile listelenir.
- Fabrika sample paketi repodan çıkarılmış olup ayrı bir CC0 indirmesidir;
  kullanıcı tarafından `Documents\PhreeDaw\User Library\Factory Samples`
  altına açılır; tarayıcı bunu algılar (ADR 0116).
- Açılıştaki "Windows kişisel bilgisayarınızı korudu" penceresi Microsoft
  Defender **SmartScreen**'in imzasız exe reputasyon denetimidir (imzalamak
  çözmez). Bu makinede politika anahtarıyla kapalı:
  `HKLM\SOFTWARE\Policies\Microsoft\Windows\System\EnableSmartScreen = 0` ve
  `HKLM\...\CurrentVersion\Explorer\SmartScreenEnabled = Off`.

## 2. Bu kontrolün sonuçları (güncel tekrar 1 Kasım)

| Kontrol | Sonuç |
|---|---|
| Release derlemesi (`cmake --build build --config Release`) | ✅ çıkış 0 (1 Kasım) |
| `ctest` | ⚠️ **6/7** (9 Kasım). Yalnız `m3_unit` düşüyor ve yalnızca test ikilisi `build/` içinden (Desktop kaynak ağacından) çalıştırıldığında: 4 MP3 testi `0x80070005` veriyor. Aynı ikili `%LOCALAPPDATA%\Programs\PhreeDaw` altından, aynı çalışma diziniyle **357/357** geçiyor (19 Aralık). Golden `b15e37645ee81929` `m3_unit` içinde ve geçti |
| Model testleri | ✅ **78/78** (19 Aralık) |
| M3 testleri | ✅ **357/357** (19 Aralık; ikili `%LOCALAPPDATA%\Programs\PhreeDaw` altından çalıştırıldığında, sekanslayıcı testleri dâhil). `ctest` ikiliyi `build/` içinden çalıştırdığı için 4 MP3 testinde `0x80070005` görüyor |
| Arayüz çizim testleri (`m3_ui`) | ✅ **24/24** (9 Kasım; timeline, mikser ve piano roll çizimi eski kodla piksel piksel aynı; kısmi çizim, tam çizimle aynı resmi veriyor; kanal metresi ve boş şerit ipucu dâhil) |
| Kullanıcı akışı, uygulamanın içinde, pencere açmadan (`MainComponent` gerçek ses cihazıyla, geçici sürücü, commit edilmedi) | ✅ 2 Kasım: boş projede Space çaldı (0,7 s'de konum 34080) ve başlangıca döndü; Sağ ok 24000, Shift+Sağ 96000, Home 0; Aşağı/Yukarı kanal seçti; Tab mikser/arrangement; F1 panel, Esc kapattı; 3/4 ve `Ctrl+Z` düğmeyle birlikte 4/4'e döndü; arm + Rec transport'u başlattı, 2 nota yeni klip oldu, tek `Ctrl+Z` sildi, tek redo getirdi. **Gerçek pencerede tıklanarak, gerçek MIDI klavyeyle ve kulakla denenmedi** |
| Phly cihaz testleri | ✅ **66/66** (11 Kasım; sekanslayıcı oklarının düz tıklamada kartı taşımadığını sabitleyen test ve dört şeritli filtre testi dâhil) |
| Canlı MIDI efekt zinciri (ADR 0113) | ✅ Başsız testler: 8 cihaz (Chord, Pitch, Scale, Velocity, Note Length, Random, Note Echo, Step Sequencer), zamanlama, bypass, kontroller, undo. **Pencere turu ve kulak testi yapılmadı** |
| Canlı adım sekanslayıcı (ADR 0122) | ✅ Başsız testler: 12 `midi_fx_sequencer_*` testi (ızgara, Key/Free, gate, seek, allNotesOff, mod değişimi, 37 değer turu, tohumlu Random deseni) ve PhlySynth/proje turu. Başsız `--ui-snapshot` ile adım sayfası görüldü. Gerçek pencerede (9 Kasım, kurulu Release, büyütülmüş): **Random** çipi yeni bir desen çizdi (mod Key ve kök C3 korundu, ilk adım çaldı), `<` `>` Straight 16ths ↔ Octave Bounce arasında gezdi ve kart yer değiştirmedi, **SHIFT+`<`** kartı zincirde taşıdı (durum satırı `midi effect: reordered`); her adımda kaydedilen `midiFx` metni okundu. 18 Aralık pencere turu (kurulu 0.2.0): eklendi, Free modunda klipsiz ses üretti, Random ve `<` `>` çalıştı, Save As + yeniden açınca geri geldi. **Kulak testi yapılmadı** |
| MP3 export (ADR 0114) | ✅ Başsız testler: Windows Media Foundation, 128/192/256/320 kbps, 44.1/48 kHz resample eşleme, hata durumları. **Pencere turu yapılmadı** |
| Hazır ses kütüphanesi ve tarayıcı ağaçları (ADR 0115) | ✅ Başsız testler: PhlySynth 32 bas/lead hazır sesi, 19 efekt × 6 hazır ses, tarayıcı ağaçları ve Preset çipi. **Pencere turu yapılmadı** |
| Kayıtlı baseline ve kapanış uyarıları (ADR 0116) | ✅ Model/oturum baseline ve dirty takibi; Save / Don't Save / Cancel diyalog akışı. **Pencere turu yapılmadı** |
| Kullanıcı Kütüphanesi (User Library) (ADR 0116) | ✅ `Documents\PhreeDaw\User Library` (`Samples`, `Kits`), Open folder / Refresh, harici CC0 fabrika paketi. **Pencere turu yapılmadı** |
| Pencere doğrulaması — dört yeni araç | ✅ Kurulu Release, kopya proje: sample→MIDI (62 nota), STEPS (ekle/sil/velocity/undo), MIDI efektleri (Repeat/Delay/Key/Scale Snap + 4 undo), export oranı (96 kHz ve 48 kHz WAV ölçüldü). Ayrıntı aşağıda; **pencere turunda bulunan Note Repeat çakışması düzeltildi** |
| Pencere doğrulaması — serbest otomasyon çizimi | ✅ Kurulu Release, kopya proje: SHIFT+sürükle ile yay çizildi → dosyada **320 nokta**, örnekler kesin artan, değerler aralıkta; tek `CTRL+Z` lane'i kaldırdı; Save As + yeniden açma eğriyi aynı 320 noktayla geri getirdi |
| Pencere doğrulaması — Save As + yeniden açma | ✅ `save-as-test.phd` yazıldı (33.973 B, 7 track, 1 lane/320 nokta) ve yeniden açıldı (açılış durumu görüldü, 9 bar 7 track, eğri yerinde) |
| Pencere doğrulaması — 192 kHz export | ✅ 192.000 Hz / 24-bit / stereo, **3.306.752 kare = 17,222667 s**; aynı proje cihaz oranında 826.688 kare = aynı süre (tam 4×) |
| Pencere doğrulaması — fade tutamaçları | ✅ Kurulu Release, uzun Kick audio clip'i: fare üzerindeyken iki üst köşede tutamaçlar göründü; boş alana geçince kayboldu (fade değerleri 0 olduğu için yalnız tutamaçlar vardı) |
| Birim doğrulama — Pluck fiziksel modelleme (ADR 0100) | ✅ 16 sesli Karplus-Strong: 60 notası ses üretti ve 40 blokta RMS ilk bloğun yarısının altına indi; 300. örneğe konan nota ilk 300 örnekte tam sessiz kaldı; nota bırakılınca 20 blokta RMS ilk değerin %5'inin altına indi; anahtar bankada kayıtlı, ayar metni turu birebir ve değerler kırpılıyor. **Pencere turu yapılmadı** (kullanıcı makineyi kullanıyor): track menüsünde Pluck seçimi, kart yerleşimi ve gerçek pattern sesi denenmedi |
| Birim doğrulama — granüler sampler (ADR 0101) | ✅ 220 Hz dosya üzerinde 8 akışlı tahıl bulutu ses üretti; 300. örneğe konan nota ilk 300 örnekte tam sessiz kaldı; nota bırakılınca tahıllar bitince son blok RMS'i baştaki değerin %10'unun altına indi; yedi ayarın metin turu birebir ve kırpma çalıştı; `grain:` anahtarı bankadaki `sample:` girdisini buldu. **Pencere turu yapılmadı**: track menüsü, kart ve gerçek dosya denenmedi |
| Birim doğrulama — perde düzeltme (ADR 0102) | ✅ 1 s 230 Hz sinüs (A#3'ün 23 sent altı) **233,08 Hz ±3 Hz**'e oturdu; tam 220 Hz sinüs `applied=false` ve birebir aynı kaldı; iki kanalı da 230 Hz olan stereo dosyada sol kanal 233,08 Hz oldu, uzunluklar korundu ve iki taraf −60 dB'nin altında farkla kaldı; 230→290 Hz nota değişiminde iki segment çıktı ve 233,08/293,66 Hz ölçüldü; 235 Hz C major seçilince 246,94 Hz (B3) oldu; 260 Hz D major seçilince 246,94 Hz (B3) oldu; 1000 örneklik seçim reddedildi. **Pencere turu yapılmadı** (kullanıcı makineyi kullanıyor): `Pitch` düğmesi, gerçek WAV yazımı, undo ve dinleme denenmedi |
| Birim doğrulama — gürültü temizleme / ses onarımı (ADR 0099) | ✅ 0,25 s gürültü profili: profil bölgesinin RMS'i en az **6 dB** düştü, 440 Hz ton **±2 dB** içinde kaldı; 220 Hz sinüsteki 4 izole tık onarıldı, temiz sinüs ve 60 örneklik burst değişmedi; 200 örneklik kısa profil reddedildi. `SetClipContent` undo/redo testi geçti. **Pencere turu yapılmadı** (kullanıcı makineyi kullanıyor); düğmeler ve gerçek WAV üzerinde dosya yazımı görülmedi |
| Birim doğrulama — warp sınırı çapraz geçişi | ✅ 4 ms örtüşme: 6000 birleşiminde en büyük örnek-farkı **0.018** (örtüşmesiz **0.041**); >2 kHz bandı 220 Hz tonda **−65.2 / −74.9 dBFS** (2 ms'de −59.9 / −55.6), gürültüde oran 0.94/0.61; atağa çakılı burst tepesi 0.637 (+5) / örtüşmesiz 0.528 (+118). Ölçüm sentetik malzemede; pencere/kulak turu **yapılmadı** |
| Pencere doğrulaması — transient'tan warp çapası | ✅ Kick one-shot + ANCHORS → `.phd`'de `{source 6042, content 11250}`; 11250 = 2×5625, yani 1/8 çizgisi (1/16 segmentleri kısaydı, düğme düştü); durum `x0.938 · 1 anchors`, tek CTRL+Z çapaları kaldırdı |
| Pencere doğrulaması — elle warp oranı ve çapalar | ✅ Kurulu Release, 220 Hz ton: Stretch **2.00** → oran `x1.875`, durum satırı `warp: on at 120.0 BPM · x1.875`, `.phd`'de `stretch: 2`; MARK + tık → çapa `{source 24261, content 45489}`, 200 px sürükleme → `content 58976` (kaynak sabit), sağ tık sildi, tek CTRL+Z geri getirdi |
| Pencere doğrulaması — nota bağlama / ayırma | ✅ Kurulu Release, kopya proje: 5 notalı pattern → TOOLS → **Join** dosyada **4 nota** (`[0, 0.5, 60, 0.8]`; velocity ilkinin), tek `CTRL+Z` 5 notayı geri getirdi; TOOLS → **Split at grid (1/16)** **8 nota** (1 beat'lik G4 → dört 0.25'lik parça, kısa notalar dokunulmadı), tek `CTRL+Z` 5 notaya döndü |
| Pencere doğrulaması — 3/4 ızgara ve `BAR 2` gezinmesi | ✅ 3/4 projede `BAR 1/2` + **12 sütun** (sütun 110 px = (1351−28)/12); `>` ile `BAR 2/2`; C4 sütun 0'a tıklama dosyada beat **3.0** notası oluşturdu, tekrar tıklama sildi. İlk turdaki "panel tıklama almıyor" izlenimi ölçüm hatasıydı (düğme merkezi 1585,630; tıklamalar 1551,613) — uygulama kusuru yok |
| Golden render hash (`tests/projects/golden.phd`) | ✅ `b15e37645ee81929` (`m3_unit` içindeki `golden_project_renders_to_the_pinned_hash`; 384000 örnek). 9 Kasım'da da aynı. Fixture M3 demo projesinden şema v25 olarak yazıldı; eski M1 fixture'ı `patterns` taşımadığı için M3 içerik bankasıyla çözülemiyordu (ADR 0111). Hash bu yüzden eski `d3ba07cd1e41de87` değerinden **bilerek** değişti. Çalan enstrüman devri eklendikten sonra da değişmedi |
| Çalarken motor yeniden kurma — çalan enstrüman devri | ✅ Başsız, `apps/m3/tests/carry_voices.cpp` (9 test): bir veya beş ardışık devirde çıkış, hiç kurulmamış çalmayla **örnek örnek aynı** (0 farklı örnek); MIDI efektleri + arpeggiator zinciri de aynı; devirsiz kontrol >1000 farklı örnek veriyor; MIDI efektin tuttuğu nota devirden sonra kapanıyor; klibi silinen nota asılı kalmıyor; durmuş oyuncu hiçbir şey devretmiyor; devreden oyuncu sessiz. `graph_unit` 14: `releaseNode` düğümü geri veriyor ve graf susuyor. **Pencere turu ve kulak testi yapılmadı.** `MainComponent`'in hangi kanalı devredeceğini seçen anahtar (enstrüman/MIDI zinciri/tempo kapsamı) doğrudan birim testiyle kapsanmıyor; oyuncu düzeyindeki devir kapsanıyor |
| Fabrika sample paketi | ✅ Harici indirme: 19 tür, **520 WAV** (24-bit/44.1 kHz); `User Library\Factory Samples` altına açılır (ADR 0079, 0116) |
| Gerçek plugin, eski rapor (Serum 2) | Önceki doğrulama: ses var (peak 0.284), 0 underrun, gecikme 1024, state 3026 B; güncel tam matris aşağıda |
| Gerçek VST3 tam matrisi (`build/vst3-plugins.xml`) | ✅ 30 Ekim, IR ve şablon düzeltmesinden sonra: 189 sonuç, **171 OK, 17 sessiz, 1 zamanında yüklenmedi (VOCALOID VSTi), 0 çökme**; 0 takılma, 0 state mismatch. Bu koşu 20 s yükleme sınırıyla yapıldı; sınır sonra 60 s oldu (LABS'ın yüklenmesi ~20 s, sınırın tam üstünde). Sessizler elle preset ile denenmedi, host hatası olup olmadıkları bu matristen anlaşılmaz. Ayrıntı `build/matrix-verify-20261030c.log`. 2 Kasım tekrarı (bu derleme): **171 OK, 17 sessiz, 1 yüklenmedi, 0 çökme**; ilk koşuda BBC Symphony Orchestra ve Mellotron V geç yüklenip sessiz sayıldı, ikinci koşuda OK |
| Gerçek VST3 efekt matrisi (`build/matrix-effects.xml`) | ✅ Yeniden koştu (çıkış 0): 11/11 ses üretti ve state round-trip yaptı; ayrıntı `build/matrix-effects-20261028-current.log` |
| `--render-plugin-crash` | Bu turda tekrar çalıştırılmadı; önceki doğrulama kaydı geçerliliğini koruyor |
| Kurulum/kısayol | POST_BUILD adımı çalıştı; Masaüstü kısayolu `%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe`'yi gösteriyor ve kurulu exe SHA-256'sı Release çıktısıyla aynı. Kurulu exe normal kullanıcı bütünlüğünde (Medium/RID 8192) başlatıldı; pencere açıldı, proje açıldı durumu görüldü ve Mixer sekmesi ile `+ Track/Group/Return` kontrolleri açıldı. Kısayolun kendisine çift tıklama ve track sıralama/fader jestleri ayrıca denenmedi; Save As + yeniden açma 29 Ekim'de ayrı bir turda doğrulandı |
| Plugin manifest'i / eklenti paketleri | Depoda plugin manifest'i yok. Yerel, build altındaki tarama XML'iyle gerçek VST3 matrisi çalıştırıldı |

### Tur kayıtları

Her turun ayrıntılı geçmişi git geçmişinde ve `docs/adr/` (0001–0116) içindedir.
Özelliklerin kısa hâli §3 envanterinde, sınırları §5'te.

---

## 3. Özellik envanteri

Doğrulama: **T** = otomatik test, **P** = pencerede denendi, **—** = yalnız kod incelemesi.

### Arrangement / timeline
| Özellik | Durum | Doğrulama |
|---|---|---|
| Timeline, sonda boş alan, zoom (CTRL+tekerlek), kaydırma, playhead takibi | ✅ | T, P |
| Clip taşıma / trim / track'ler arası taşıma | ✅ | T, P |
| Tıklama yönlendirmesi (Ableton): track başlığı → track + `DEVICE`; clipin **başlık bandı** → clip + `CLIP`; clip gövdesi / boş lane → zaman aralığı (playhead kımıldamaz); **yalnız cetvel** seek eder; aralık: DELETE sil / CTRL+E kenarlarda böl / CTRL+L loop / FILE → Export Selection — ADR 0081 | ✅ | T (silme, bölme, boş aralık — 3 test); P (tıklama yönlendirmesi + dört işlem pencerede) |
| Izgara: CTRL+1 sıklaştır / CTRL+2 seyrelt — arrangement snap 1/64 … 1 bar (varsayılan 1/4, çizgiler gösterilir), piano roll ızgara kutusu 1/4 … 1/32 | ✅ | derleme + ctest; pencerede **denenmedi** |
| Split (CTRL+E, playhead'te) / join (CTRL+J), clip menüsü; pattern clip offset (sol trim notaları yerinde tutar) — ADR 0038 | ✅ | T (render bit-identical, undo); pencerede **denenmedi** |
| Clip kes / kopyala / yapıştır (playhead'e) / çoğalt (CTRL+X/C/V/D, clip menüsü); kopya pattern bağımsız; çoğaltılan clip kaynağın hemen ardına konar ve oradaki clip yer verir (tek undo) — ADR 0039/0080 | ✅ | T (bağımsızlık, dolu yer reddi (komut), çoğaltmanın yeri + tek undo); P (CTRL+D uç uca clip'te → `clip: duplicated`, CTRL+Z eski hâli döndürdü) |
| Boş lane'e çift tık → yeni pattern clip | ✅ | T, P |
| Transport loop: projeye kayıtlı, undo'lu; cetvelin loop şeridinde fareyle çiz / taşı / uzat, tık = aç/kapa; LOOP düğmesi, SHIFT+L, CTRL+L (seçili clip), I / O; son clip'in ötesine uzanabilir; *Export Loop Region* (ADR 0045, şema v13) | ✅ | T (model, player loop ötesi, ölçekleme), P (çiz, uzat) |
| Marker'lar: çift tık ekle / ad değiştir, sürükle taşı, sağ tık menü, tık atla, CTRL+← / → önceki/sonraki; M / SHIFT+M (ADR 0045) | ✅ | T (SetMarker), P (ekle, "Drop" adı, taşı) |
| Tempo (iki görünümde de), değişince her şey bar'ında kalır | ✅ | T, P |
| Track ekle / sil / enstrüman seç — `+` düğmesi kaldırıldı: son track'in altındaki boşluğa enstrüman ya da dosya bırakmak yeni track açar (enstrümanı çalar / audio track'e dosyayı koyar), o boşluğa tıklamak (sol ya da sağ) eski `NEW TRACK` menüsünü açar; boşluk bir lane yüksekliğinde kesikli bir yuva olarak `DRAG AND DROP FILES OR AN INSTRUMENT HERE` + `OR CLICK HERE TO OPEN THE NEW-TRACK MENU` der, sürüklerken `DROP TO ADD A TRACK` olur; başlık(lar) seçiliyken DELETE / Backspace seçili track'leri (grup ise alt ağacıyla) tek undo'da siler, seçili clip ya da zaman aralığı varsa önce onlar silinir; son normal track silinemez — ADR 0048 | ✅ | T (`multiple_selected_tracks_delete_as_one_undo`: iki track tek undo, grup + çocukları, tüm normal track'ler reddedilir); P (tek başlık DELETE → `track: Left deleted`, 6 track; CTRL seçim + DELETE → `tracks: 3 deleted`, 3 track; CTRL+Z ikisini de geri getirdi) |
| Detail view aç/kapa: sağ alt köşede daire içinde üçgen (24×24, Ableton'daki gibi, şerit açıkken de kapalıyken de aynı yerde; açıkken aşağı, kapalıyken yukarı bakar, üzerine gelince accent çerçeve + ipucu); başlıktaki `DETAIL` / şeritteki `HIDE` düğmeleri duruyor | ✅ | P (tıklama → şerit kapandı/uzun timeline, tekrar → geri geldi; imleçle vurgu) |
| Track adı: çift tık / sağ tık → Rename (undo'lu); ad enstrümanı izler (VST3'te plugin adı) ta ki elle değiştirilene kadar; başlığa sol tık track'i seçer, sağ tık menü (ADR 0044) | ✅ | T (adlandırma kuralları, SetTrackName), P (çift tık → "Clap") |
| Okunabilirlik (yazılar ×1.15, ikincil metin %70) ve şerit içi hiyerarşik ızgara + track ayırıcıları (ADR 0044) | ✅ | P (ekran görüntüsü) |
| Browser: AUDIO EFFECTS / PLUGIN EFFECTS; efekti track'e sürükle → zincire eklenir (ADR 0044) | ✅ | P (COMP → Snare sürüklendi) |
| Track başlığı Live gibi (ADR 0067): renk şeridi, track renginde isim çubuğu, aktivatör (numara, yanarken çalar, tık = mute) / S (solo, mavi) / arm (daire); çizilen tuşlar, ipucu metinli | ✅ | P (aktivatör tıkı mute/unmute, seçili başlık açık renk) |
| Track sayısı sınırsız (ADR 0097): normal/grup/return ayrımı yok, motor tabloları ve `AudioGraph` havuzları projeden büyür; arrangement satırları dikey kayar (tekerlek), seçilen/yeni track görünür alana gelir; mikser şeritleri MASTER sabitken yatay kayar (ADR 0067, 0097) | ✅ | T (`many_tracks_build_without_a_cap`: 128 normal + 40 grup + 16 return = 184 track build; 160 track'li proje); P (14/38 track'te kaydırma, eski build) |
| Arrangement'ın altında sabit **master kanalı satırı** (ADR 0097): track'lerle aynı yükseklikte, solda MASTER başlığı (ad çubuğu, -60..+6 dB yatay fader, dB, **L / R ayrı iki peak metre** + 1.5 s **peak-hold**), sağda zaman lane'i; track'ler kayarken sabit, fader mixer'ın master fader'ı ile aynı `SetMasterGain` yolu | ✅ | T (geometri/eşleme ayrı test edilmedi); P (kurulu Release, 1920×1080, 7 track: satır track'lerle aynı 64 px; 6 adım tekerlek kaydırmada track'ler kaydı, master yerinde kaldı; etiket/lane tıklaması 0 dB'yi değiştirmedi, fader tıklaması **−36.3 dB**, çift tık **0**; çalarken pan −1/0 dB ve +1/−12 dB iki track ile **L çubuğu R'den uzun**; 440 Hz tonda tepe **1.5 s** tutuldu) |
| Her track başlığının en sağında **post-fader stereo L/R metre** (ADR 0097): başlığın tam yüksekliği, 4 px çubuklar, 1.5 s peak-hold; master fader'ından önce ölçer, mute/solo sıfıra indirir | ✅ | T (geometri/eşleme ayrı test edilmedi); P (kurulu Release, 7 track: Left pan −1/0 dB → sol çubuk, Right pan +1/−12 dB → sağ çubuk doldu; master fader −3.9 dB track metrelerini değiştirmedi; durdurunca hold çizgisi kaldı, 2.4 s sonra yoktu) |
| Gruplar: CTRL+tık / SHIFT+tık çoklu başlık seçimi, CTRL+G grupla (iç içe), CTRL+SHIFT+G çöz; grup üçgeniyle katla, çocuklar girintili, grup lane'i çocuk clip'lerini özetler (ADR 0067) | ✅ | T (`ctrl_g_groups_nest_and_rows_follow_the_tree`); P (gruplama, iç içe, katlama, çözme) |
| CTRL+T yeni audio track, CTRL+SHIFT+T yeni MIDI track (ADR 0067) | ✅ | P (CTRL+T ×10, yeni track seçili ve görünür) |
| PhlySynth dahili enstrüman: tarayıcıda / track menüsünde, 24 knob kart, fabrika presetleri sağ tık menüsünde ve tarayıcıda (ADR 0070, 0115) | ✅ | T (örnek-doğru başlangıç, tüm presetler sonlu, 32 bas/lead preset'i); P (kart göründü); kulakla **dinlenmedi** |
| Automation: volume / pan, PhreeDaw cihazları, sampler, VST3 insert efekt **ve** track'in VST3 enstrüman parametreleri; nokta ekle-taşı-sil, undo; MIDI CC öğrenme + canlı kontrol + arrangement'a tek undo'lu kayıt (ADR 0083) | ✅ | T, P (volume/pan; CC menüsü ve durum metni); VST3 parametreleri ve gerçek CC girişi T, pencerede denenmedi |
| Otomasyonu serbest çizme: lane üzerinde **SHIFT+sürükle** eğri çizer, aralıktaki noktaların yerini alır, tek undo (ADR 0092) | ✅ | T (`automation_draw_*` 5 test), P (320 nokta, tek CTRL+Z, Save As + yeniden açma) |
| Undo / redo (CTRL+Z / CTRL+SHIFT+Z) | ✅ | T, P |
| FILE menüsü: New / Open... / Save As... / Save / Collect All and Save; son proje açılışta yeniden açılır (`last-project.txt`); kapanışta ve geçişte **Save / Don't Save / Cancel** onayı (ADR 0116); bozuk dosya açılmaz, mevcut proje korunur | ✅ | T (proje yönetimi, dirty takibi), P (kısmi pencere denemesi) |
| Kayıt atomik (geçici dosya → yer değiştirme) | ✅ | derleme; çökme senaryosu denenmedi |
| FILE → Export Audio: offline stereo mixdown (tüm arrangement + 2 s kuyruk), 24-bit WAV / AIFF / FLAC / MP3; render cihaz hızında, dosya Device / 44.1–192 kHz hedef orana resample edilir (ADR 0091, 0114); PDC gecikmesi baştan kırpılır; plugin host'ları her blokta beklenir (çökerse/takılırsa iptal) | ✅ | T (canlı çalmayla bit-identical, blok boyundan bağımsız, iptal; resample ve MP3 testleri); pencerede ve plugin'li projede **denenmedi** |
| FILE → Audio Settings (cihaz, oran, tampon, 0–2 giriş), `audio-settings.xml`'de hatırlanır; proje oranı saklanır ve cihaz oranına dönüştürülür (ADR 0037, şema v11) | ✅ | T (model + dönüşüm); uygulama açılıyor; diyalog ve oran değişimi pencerede **denenmedi** |
| Arayüz ölçeği: `MainComponent` 1760×990'da yerleşir, pencereyle tek resim gibi ölçeklenir; maximize/restore'da düzen aynı kalır — ADR 0071 | ✅ | P (1920×1040'ta ölçek ≈ 1.05, menüler doğru yerde) |

### Notalar, sesler ve cihazlar
| Özellik | Durum | Doğrulama |
|---|---|---|
| Piano roll (ekle / taşı / uzunluk / sil, ızgara, pattern uzunluğu) | ✅ | T, P |
| Clip View: piano roll alttaki detay şeridinin CLIP sekmesinde; clip'e tıklamak o sekmeye geçer ve pattern'i açar (ADR 0042) | ✅ | P (tık → CLIP sekmesi + piano roll) |
| Audio clip sample editörü: CLIP sekmesinde dalga formu, zoom/kaydırma, seçim, TRIM / LOOP / WARP / ORIGINAL BPM; çift tık / OPEN editörü açar (ADR 0046) | ✅ | T (trim/loop/warp komutları), P (TRIM 0.82 s, LOOP ON) |
| Audio clip loop çalınıyor: `[loopStart, loopEnd)` dilimi placement boyunca döner, dikiş 32 sample çapraz geçişle yumuşatılır; `offset` loop sonundan sonraysa sarma yok (ADR 0068) | ✅ | T (2 test); pencere ve kulakla **denenmedi** |
| Tempo warp (audio): `warp { enabled, originalBpm, transpose, stretch, markers }`, oran `originalBpm / tempo × stretch`, perde korunur, offline render + `WarpBank` (ADR 0046, şema v14; elle oran ve çapalar ADR 0094, şema v22); **ANCHORS** atakları 1/16 (gerekirse 1/8–1/4) ızgaraya çakar (ADR 0095); segment sınırlarında 4 ms doğrusal çapraz geçiş (ADR 0096) | ✅ | T (determinizm, uzunluk, perde, çalar; çapa eşlemesi ve parçalı render; transient→çapa; birleşim sıçraması 0.041→0.018; >2 kHz tık ölçümü ve atak koruması), P (120→140 BPM `x1.167`; Stretch 2.00 → `x1.875`; çapa ekle/sürükle/sil + undo; Kick'te ANCHORS → 1 çapa, tek CTRL+Z) |
| PhreeDaw cihazları: PhlyAudio'nun 22 efekti (Nest/Synth hariç) insert olarak; Device view'da Ableton tarzı kartlar (knob/ON-OFF/seçici), knob canlı + tek undo adımı (ADR 0043); Multiband 3 bantlı kompresör (ADR 0086); kartlarda **Preset çipi** (ADR 0115) | ✅ | T (22 cihaz, state, GAIN null testi, efekt presetleri), P (COMP/EQ8 eklendi, knob sürüklendi); ses kulakla dinlenmedi |
| EQ8 grafik eğrisi: kartta canlı mini eğri + EDIT ile büyük eğri penceresi; numaralı bant tutamaçları + 8 hücreli şerit, sürükle frekans/kazanç (kapalı bandı açar), tekerlek Q, çift tık aç/kapa, sağ tık tip menüsü; eğri ses yolunun katsayı matematiğiyle çizilir, her harekette karta/pencereye canlı itilir (ADR 0066) | ✅ | T (`eq8_audio_response_matches_the_curve_maths`: 1 kHz +12 dB çan, ölçülen/katsayı oranı %2 içinde); P (pencere açıldı; Bell→High Shelf, Bell→High Cut, tekerlek Q 0.71→0.88, çift tık kapattı, sürüklemede kart eğrisi canlı izledi) |
| Piano roll çoklu seçim (SHIFT+tık, SHIFT+sürükle kutu, CTRL+A), grup taşıma/uzatma, nota kes/kopyala/yapıştır/çoğalt (CTRL+X/C/V/D), pattern tam bar uzar | ✅ | T (blok, ekleme, uzama); pencerede **denenmedi** |
| Piano roll velocity şeridi (sap sürükle, seçimle toplu) ve quantize (Q: ızgara + güç, CTRL+U) — ADR 0040 | ✅ | T (quantize); pencerede **denenmedi** |
| MIDI dosyası içe aktarma (menü ve sürükle-bırak) | ✅ | T, P (menü) |
| Audio clip (WAV/AIFF/FLAC/OGG/MP3), dolu dalga formu zarfı (başlığın altında, konturlu; ADR 0098), sesi koruyan sol trim | ✅ | T (`audio_pool_keeps_stereo_channels_apart`: stereo 0.8/0.2 ayrı, mono 0.5 sağ boş); P (7 track'li projede stereo dosyada üst L zarfı alt R'den yüksek, mono dosyada tek merkez zarfı; sample editöründe mono merkezli ve dikişsiz) |
| Proje medyası — ses (ADR 0104): kullanıcı dosyaları `<proje> Media/Audio/` altına kopyalanır, `AudioFile::path` proje klasörüne göre göreli saklanır; sampler `sample:` / `grain:` anahtarları, ters/onarım ve kayıt türevleri aynı yoldan geçer; fabrika sample'ları mutlak kalır | ✅ | T (`project_media_collects_and_resolves_relative_paths`, `audio_pool_resolves_paths_beside_the_project`: göreli dosya çözüldü, eksik dosya adıyla bildirildi); pencere turu **yapılmadı** |
| **Proje klasörü + Collect All and Save** (ADR 0112): Save As seçilen adı `<ad>/<ad>.phd` klasörü yapar; Open dosya ya da klasör kabul eder; Collect All and Save pool, `sample:` / `grain:`, drum rack/multisample `.path=` ve CONVOLVE `ir=` dosyalarını hedef klasöre kopyalayıp yolları göreli yazar; fabrika sample'ları mutlak kalır, eksik/kopyalanamayan dosya mutlak yolla korunur ve bildirilir; açılışta medya **açılan dosyaya** göre çözülür | ✅ | T (`project_bundle_paths_are_folders`, `collect_all_copies_every_referenced_file`: 5 dosya kopyalandı, aynı dosya iki kez sayılmadı, fabrika dışarıda kaldı, eksik dosya bildirildi; `template_copy_makes_media_paths_absolute`); pencerede **denenmedi** |
| **Canlı MIDI efekt zinciri** (ADR 0113, şema v26): 8 cihaz (Chord, Pitch, Scale, Velocity, Note Length, Random, Note Echo, Step Sequencer); arpeggiator'ın önünde çalışır; kartlar, canlı knob'lar, bypass, remove, undo | ✅ | T (`midi_fx.cpp` testleri: 8 cihaz, zamanlama, bypass, zincir sıralaması, undo); pencere ve kulakla **denenmedi** |
| **Canlı adım sekanslayıcı** (ADR 0122): 16 adım, Key/Free, 1/4–1/32, 1–16 adım, gate, kök; 37 değer; 8 fabrika deseni; iki sayfalı kart (**STEPS**); **Random** çipi ve `<` `>` desen okları (SHIFT+ok zincirde taşır) | ✅ | T (`midi_fx_sequencer_*` 12 test + PhlySynth/proje turu); P (başsız arayüz görüntüsü, gerçek pencerede Random/ok/SHIFT+ok turu; 18 Aralık pencere turu: Free modu, kaydet/aç; kulak **denenmedi**) |
| **Master cihaz zinciri** (ADR 0123, şema v28): MASTER satırı / mikser master şeridi seçilir, Device view master'ın insert'lerini ve EQ/COMP şeridini düzenler; tüm mix → insert'ler → EQ → COMP → master fader, PDC toplama noktasında; boş ya da bypass zincir yolda yok | ✅ | T (`master_devices_are_schema_v28_undoable_and_unique`, `master_insert_chain_processes_the_mix_and_bypass_is_bit_exact`); P (18 Aralık pencere turu, kurulu 0.2.0: MASTER satırı / mikser şeridi seçimi, Add effect → Verb, bypass, undo/redo, Save As + yeniden açma; `--export-mix` Verb'lü/Verb'süz sesli); kulakla **denenmedi** |
| **Canlı arpeggiator** (ADR 0106, şema v23): track menüsünden ve cihaz kartından; her nota enstrümanını sarar, adımlar şarkı ızgarasında örneğe tam düşer, PDC değişmez | ✅ | T (`arp_*` testleri); pencere ve kulakla **denenmedi** |
| **WaveFM** (ADR 0108): 4 tablolu morph wavetable + 2 operatör FM, ADSR, 16 ses; PhlySynth'e dokunulmadı | ✅ | T (`wavefm_*` 6 test); pencere ve kulak **denenmedi** |
| **Multisample** (ADR 0107): 16 bölge, kök dosya adından, en yakın kök çalar, release; Drum Rack ızgarasında 19 türden fabrika kiti | ✅ | T (`multisample_*` 5 test); pencere ve kulak **denenmedi** |
| **MIDI / audio track ayrımı** (ADR 0109, v24): içerik karışmaz, ait olmayan dosya uygun track'e gider; yeni proje MIDI + Audio ile başlar; enstrüman browser'dan | ✅ | T (model + player); P (ses dosyası MIDI lane'ine bırakıldı, audio track'e gitti) |
| **Açılışta yeni proje**: her başlatma `Documents\PhreeDaw\Projects\Untitled\Untitled.phd` klasöründe başlar, ilk düzenlemede yazılır; başlıkta proje adı; FILE → Open Last Project | ✅ | P (başlık, dosya ilk düzenlemeye kadar yok, Open ile B projesi açıldı) |
| **SPACE / Stop**: hep aynı başlangıç noktası: son cetvel tıklaması, seçim başı veya seçili clip | ✅ | P (cetvel, Space, Stop geri döndü, tekrar Space) |
| **Zaman seçimi kanal bazlı**: yalnız sürüklenen lane'ler; Delete ve bölme diğerlerine dokunmaz | ✅ | T (`range_edit_touches_only_the_chosen_tracks`), P (yalnız Hat kesildi) |
| **Kanal başlığında level fader** (−60…+6 dB, çift tık 0 dB, tek undo) | ✅ | P (−22,4 dB); kulakla dinlenmedi |
| Clip'e tek tık MIDI'yi açar, başlığa çift tık Device'ı, SHIFT+TAB ikisi arası, M ekran klavyesi; yeniden adlandırma track menüsünde | ✅ | P |
| **Piano roll**: boşlukta sürükleme alan seçer, SHIFT ekler, çift tık nota yazar; araçlar sol panelde; Humanize Time 0–30 ms + Vel 0–30 % (varsayılan 5 ms / 5 %); `LOOP` / `ONCE` | ✅ | T (tek çalma), P (alan seçimi, düğmeler); Humanize'ın sesi dinlenmedi |
| **Drum Rack** (ADR 0105): 16 pad, nota 36–51, pad başına sample / level / tune / pan, one-shot, 32 ses; dosyalar proje medyasına toplanır, şablonda mutlak yol alır | ✅ | T (`drum_rack_*` 7 test); P (kurulu Release, kopya proje: browser'dan ekle, Trap kiti, clip, STEPS ile 14 nota, kaydet + yeniden aç, solo'da track metresi clip boyunca dolu, sonra boş); kulakla dinlenmedi |
| **Save as Template** medya yollarını mutlak yazar: pool, `sample:` / `grain:`, CONVOLVE `ir=` ve snapshot insert'leri; canlı proje değişmez. Şablon medyayı kopyalamaz, özgün dosyalar silinirse eksik kalır | ✅ | T (`template_copy_makes_media_paths_absolute`); pencerede **denenmedi** |
| Clip gain (sağ tık menüsü) ve fade tutamaçları (audio) | ✅ | T, P |
| Dahili enstrümanlar (kick, snare, hat, bass) | ✅ | T |
| **Pluck** fiziksel modelleme enstrümanı (ADR 0100): `pluck` anahtarı, 16 sesli Karplus-Strong, Decay / Tone / Level kartı, örnek doğru notalar, tek undo; ses export'ta da aynı | ✅ | T (`pluck_*` 5 test); pencere ve kulakla **denenmedi** |
| **Granular sampler** (ADR 0101): `sample:` track'i track menüsünden `grain:` moduna geçer; 8 akış / 128 tahıl, Position / Size / Density / Pitch / Spray / Spread / Level kartı, örnek doğru notalar, tek undo; yeni dosya bırakınca mod korunur | ✅ | T (`grain_*` 4 test); pencere ve kulakla **denenmedi** |
| MIDI klavye (`MIDI IN` kutusu): transport dururken de dinleme, armed/seçili track'in enstrümanına `LiveMidi` SPSC kuyruğu; `REC` + arm ile seçili MIDI/pattern klip'e kayıt (`MidiTake` + `TakeQueue`, tek undo) — ADR 0050 | ✅ | T (7 test), P (armsız REC reddi, `R` → `armed: Kick`, kayıt döngüsü, "no notes captured") |
| Timeline playhead her yere: boş kuyruk da tıklanır, oradan çalma `freewheel` ile Stop'a kadar sürer — ADR 0051 | ✅ | T (`seek_past_the_end_...`), P (tık → `BAR 011`/`BAR 008`, Play → `BAR 009`) |
| Bırakılan klip üstüne yazar: komşu kırpılır/bölünür/silinir, tek undo (`PlaceClip`) — ADR 0051 | ✅ | T (2 test: kırpma+bölme, lane geçişi, undo); pencerede sürükleme otomasyonla tetiklenemedi |
| Metronom (`CLICK`): motorun dışında, blok başından hizalanan tık, yalnız dinleme (kayda/export'a girmez), durum `settings.txt`'de | ✅ | T (`metronome_lands_on_the_transport_grid`), P (aç/kapa + durum satırı); ses kulakla dinlenmedi |
| Sampler enstrümanı: ses dosyasını track başlığına bırak → `sample:<yol>`; piano roll, ekran klavyesi ve MIDI klavye aynı yoldan çalar, C3 = MIDI 60 (ADR 0054) | ✅ | P (başlığa bırakma, track adı sample'dan); ses kulakla dinlenmedi |
| Ekran klavyesinde **Z / X oktav** (ADR 0052 düzeltmesi): taban ±1, 0..9 arası, durum satırı `keys: A = C2`; tuş basılıyken değişiklik reddedilir (asılı nota olmasın) | ✅ | P (KEYS açıkken gerçek tuşlarla: `A = C3` → Z → `C2` → XX → `C4`); otomatik testi yok (GUI) |
| **SAMPLER** kartı: dalga formu (start/end gölgeli) + Start, End, Root, A/D/S/R, Gate, Gain, Loop, filtre (Off/LP/HP/BP, cutoff, reso); ayarlar `pluginState`'te, tek undo adımı (ADR 0055, 0056) | ✅ | T (gate/release, one-shot, start penceresi, loop, HP), P (kart, Start %24, Gate açıldı) |
| Ses kaydı: `R` ile arm + `REC` → armed track'te seçili MIDI clip yoksa girişten take; `<proje> Recordings/Take <tarih>.wav` (24-bit, cihaz hızı), kayıt gecikmesi telafisi, tek undo (ADR 0053) | ✅ | T; pencerede uçtan uca **denenmedi** |
| Giriş izleme: arm'lı track girişi kendi insert zinciri + fader/pan + post-fader send'ler + master üzerinden duyar, transport dururken de; `MON` düğmesi kapatır (ADR 0074) | ✅ | T (3 test); gerçek mikrofonla pencerede **denenmedi** |
| **Stop artık sesi de kesiyor:** durdurma, çalma yolundan açık kalmış notaları ve basılı canlı notayı `allNotesOff` ile kapatır (ADR 0074 düzeltmesi) | ✅ | T (`stopping_the_transport_silences_a_voice_the_playing_path_left_on`); P: transport metresi 0 → çalarken 147/119 → Stop'ta 0, playhead dondu (kulakla dinlenmedi) |
| Piano roll **TOOLS**: transpose (±1 yarım ton / oktav, ↑↓), humanize, chord, arpeggiate, legato (ADR 0061); Key + Scale Snap, Note Repeat, Delay (ADR 0090); **Join** ve **Split at grid** (ADR 0093); hepsi tek `SetPattern` = tek undo adımı | ✅ | T, P |
| Piano roll **STEPS**: 4×16 adım ızgarası (C4 D4 E4 F4), sol tık nota ekler/siler, sağ tık velocity, `BAR n/m` gezinme; her tıklama tek `SetPattern` (ADR 0089) | ✅ | T (`step_grid_*` 5 test), P (ekle/sil, velocity döngüsü, undo; 3/4'te 12 sütun ve `BAR 2/2`) |
| Sample editor → **To MIDI**: dilimleme işaretleri yeni MIDI track'inde pitch 60 notalar olur, tek `CommandGroup` = tek undo; audio clip ve pool değişmez (ADR 0088) | ✅ | T (`sample_to_midi_*` 5 test), P (Detect 62 işaret → To MIDI 62 nota, tek CTRL+Z) |
| Sample editor **Slice**: elle işaret veya **Detect** + **Sens** transient işaretleri, **Split** clip'i mevcut `Clip` + `makeClipSplit` ile böler, tek undo; işaretler view state (ADR 0084) | ✅ | T (`SliceEdit` 5 test), P (Detect 62 işaret, Split 63 clip, tek undo) |
| Piano roll **TOOLS → Generate...**: melodi / ritim / akor üretir; seed deterministik, tek `SetPattern` = tek undo (ADR 0087) | ✅ | T (3 test), P (üç tür de üretildi, undo/redo aynı nota sayıları) |
| Audio clip **Normalize** (peak → 0 dB, tahribatsız) ve **Reverse** (ters kopya yazar, clip onu çalar) — ADR 0064 | ✅ | P (normalize −1.5 → +1.5 dB); reverse pencerede **denenmedi** |
| Audio clip **Transpose** (±48 yarım ton, şema v16; warp'tan bağımsız, uzunluk değişmez) — ADR 0065 | ✅ | T (440 Hz → +12 st ≈ 880 Hz, uzunluk aynı) |
| Audio clip **Pitch** (ADR 0102): sample editöründe monofonik perde düzeltme; kromatik ya da 12 kökten modlar, %0–100 Strength, yeni 32-bit dosya + tek undo | ◐ | T (`pitch_correction_*` 11 test); pencere ve kulakla **denenmedi** |
| Proje **şablonları** (`%APPDATA%\PhreeDaw\Templates\<ad>.phd`) ve `shortcuts.txt` ile kısayol değiştirme — ADR 0062 | ✅ | kod; pencerede **denenmedi** |

### Mikser ve yönlendirme (ADR 0047)
| Özellik | Durum | Doğrulama |
|---|---|---|
| MIXER sekmesi: track başına şerit (ad, OUT, send, pan, fader, dB, M / S), master fader'lı şerit, `+ TRACK` / `+ GROUP` / `+ RETURN` | ✅ | P (sekme açıldı, 6 track'li mixer başlığı ve ekleme düğmeleri göründü); master ses etkisi T |
| Grup (bus) track'leri: çıkışlar gruba, grup fader/pan/insert/automation ile toplanır; grup içinde grup döngüsü reddedilir | ✅ | T (model + motor), P (KICK → GROUP) |
| Return track'leri + post-fader send'ler (0…+6 dB), send sürükleme, silinen return'ün send'leri geri alınabilir | ✅ | T (post-fader, geri yükleme), P (send sürükleme, uçta +6.0 dB) |
| Solo/mute canlı uygulanır (fader tam 0, çalma sürer); solo'lu çocuk grup'u açık tutar, return solo'yu yok sayar | ✅ | T (6 motor testi), P (mute/solo, çocuk solo, CTRL+Z ile geri alma; çalma sürdü) |
| Şerit adını satır içi değiştirme (çift tık / sağ tık → Rename) | ✅ | P ("KICK IN", Escape vazgeçti) |
| Sınırlar: track/grup/return/insert/device sayısı sabit değil; `AudioGraph` 1024 node/4096 edge ile başlayıp büyür (ADR 0097) | ✅ | T, P |
| Arrangement track başlığından yönlendirme: `OUT` seçicisi ve return başına send hücresi | ✅ | P |
| **Kanal şeridi** (ADR 0082): her şeritte sabit EQ3 + COMP, sıra `inserts → EQ3 → COMP → fader`, ikisi de varsayılan kapalı; `EQ` / `DYN` düğmeleri | ✅ | T (model + motor + PDC), P (düğmeler, kart, undo, ESC); ses canlı ölçülmedi |
| **Hazır vokal zinciri**: track menüsü → Inserts → Vocal chain, DE-ESSER → COMP → EQ hafif başlangıç ayarlarıyla tek undo | ✅ | T (cihaz testleri); pencere turu **yapılmadı** |
| **CONVOLVE özel IR** (ADR 0103): seçilen dosya `<proje> Media/Impulse Responses/` altına kopyalanır, göreli `ir=` yolu saklanır; Save As ve Collect All and Save hedef klasöre kopyalar (ADR 0112); Load IR / Clear IR | ✅ | T (model, insert state, kopya testleri); pencere turu **yapılmadı** |
| **Mix snapshot'ları** (ADR 0085, şema v21): FILE → Snapshots → Capture / Recall / Update / Delete; en fazla 32; recall tek undo | ✅ | T (model 4 + m3 1 test), P (Capture, Recall, Update, Delete, undo/redo) |
| **SIDECHAIN** dahili cihazı: kaynak track'in fader sonrası sesini dinleyen ileri beslemeli kompresör | ✅ | T (Kick kaynaklı miksin enerjisi düştü); kulakla dinlenmedi |

### Plugin'ler
| Özellik | Durum | Doğrulama |
|---|---|---|
| VST3 tarama (her paket ayrı süreçte, arka planda) | ✅ | P, gerçek koşu |
| VST3 enstrüman track'te, ayrı süreçte, çökme yalıtımı | ✅ | T, başsız gerçek plugin |
| Plugin preset durumu projede | ✅ | T, başsız gerçek plugin |
| Plugin editörünü açma, "Restart instrument" / "Restart effect" | ✅ | — |
| Plugin matrisi (64 enstrüman + 125 efekt) | ⚠️ | 30 Ekim: 171/189 OK, 17 sessiz, 1 zamanında yüklenmedi, 0 çökme |
| Insert zinciri: PhreeDaw yerleşik cihazları ve taranmış VST3 efektleri; sıralama/bypass/silme | ✅ | T (graph + köprü), başsız gerçek efekt; editör penceresi **denenmedi** |
| Gerçek VST3 efekt matrisi | ✅ | `build/matrix-effects.xml`: 11 efekt, 11/11 OK (gecikme 1024–1774) |

### Browser
| Özellik | Durum | Doğrulama |
|---|---|---|
| Instruments / Plugins / Places ağacı, klasör ekleme, HIDE | ✅ | P |
| **Kullanıcı Kütüphanesi (User Library)**: `Documents\PhreeDaw\User Library` (`Samples`, `Kits`), Open folder / Refresh (ADR 0116) | ✅ | T; pencerede **denenmedi** |
| **Preset ağaçları**: PhlySynth kategorileri ve efekt presetleri ağaçta (ADR 0115) | ✅ | T; pencerede **denenmedi** |
| Arama (enstrüman + alt klasörlerde dosya) | ✅ | P |
| Sürükle: enstrüman → track, dosya → timeline'da audio clip; alt detay şeridine ses dosyası → seçili track'in sampler'ı | ✅ | P |
| Tek tık ses önizleme | ✅ | P |
| Çift tık ile seçili track'e uygulama | ✅ | — |

---

## 4. Doğrulanamayanlar (bu ortamın sınırları)

- **Ses kulakla dinlenmedi** (dahili sesler, metronom, plugin, önizleme, fade,
  automation, audio clip loop dikişi, canlı MIDI efektleri, canlı adım
  sekanslayıcı, synth ve efekt presetleri).
- **Gerçek MIDI klavye yok**: bu makinede cihaz listesi `MIDI OFF` dışında boş,
  bu yüzden canlı çalma/kayıt gerçek tuşla denenmedi. Kuyruk → motor → ses ve
  kayıt matematiği başsız testlerle, REC/arm/metronom akışı pencerede doğrulandı.
- **Explorer'dan sürükle-bırak** bu ortamdan pencereye ulaşmadı (uygulama içi
  sürükleme çalışıyor).
- Plugin editör pencereleri, "Restart instrument" ve "Restart effect"
  pencerede denenmedi.
- VST3 efekt ve enstrüman parametresi otomasyonu gerçek bir pluginle pencerede
  denenmedi; başsız testlerle doğrulandı (ADR 0072, 0073).
- **Giriş izleme kulakla dinlenmedi.**
- Yeni eklenen özellikler (canlı MIDI efekt kartları, MP3 dosya kodlayıcısı, tarayıcı preset ağacı, kapanışta Save/Don't
  Save/Cancel prompt'u) başsız testlerle doğrulandı, pencere turunda elle
  sürülmedi.
- **MP3 testlerinin 4'ü, test ikilisi Desktop kaynak ağacından çalıştırıldığında
  düşüyor**: kodlayıcı `0x80070005` (erişim engellendi) döndürüyor. Media
  Foundation bu makinede kurulu (`mfplat.dll`, `mfreadwrite.dll`). Aynı ikili
  `%LOCALAPPDATA%\Programs\PhreeDaw` altından, aynı çalışma diziniyle
  **351/351** geçiyor; sorun kodlayıcıda değil, AGENTS.md'nin uyardığı Desktop
  ağacından çalıştırma yolunda.

---

## 5. Bilinen sınırlar (hata değil, henüz yapılmadı)

- **Canlı MIDI efektleri** (ADR 0113, 0122): track başına en fazla 8 cihaz;
  knob cihazı başına 5 parametre, sekanslayıcıda 37 değer. Sıralama kartlardaki
  oklarla yapılır; sürükleyerek sıralama yoktur. Tempo (BPM) motor kurulurken
  okunur; tempo değişimi motoru yeniden kurar.
- **Canlı adım sekanslayıcı** (ADR 0122): swing, adım başına velocity,
  ratchet/olasılık ve adım başına ayrı uzunluk yoktur; desen 16 adımı geçmez.
  Aynı anda tek nota seslenir (akor için arkasına Chord konabilir). Key modunda
  gelen notalar duyulmaz, deseni kontrol eder; Free modunda olduğu gibi geçer.
  Fabrika deseni seçmek Mode'u desenin moduna (Key) çevirir.
- **MP3 dışa aktarma** (ADR 0114): Windows Media Foundation kullanır; Media
  Feature Pack yüklü olmayan Windows N sürümlerinde hata verir ve dosya
  bırakmaz. Örnekleme oranı 44.1 veya 48 kHz'e resample edilir.
- **Kayıt ve Kütüphane** (ADR 0112, 0116): Save As ve Collect All and Save
  dosya kopyalamayı message thread'de yapar, ilerleme çubuğu yoktur. Medya
  kopyalayan Save As undo geçmişini sıfırlar. Fabrika sample'ları repodan
  ayrılmış olup harici CC0 indirmesidir (`User Library\Factory Samples`).
- **Canlı arpeggiator** (ADR 0106): tempo motor kurulurken okunur; latch,
  swing, adım deseni, otomasyon yoktur; en fazla 16 tutulan nota; random
  sırası yeniden konumlanınca baştan başlamaz.
- **Audio warp**: time-stretch clip WARP'ı ile (offline render); elle hız
  çarpanı ve en fazla 32 çapa (ADR 0094). 4 ms doğrusal çapraz geçiş (ADR 0096)
  yalnız geçiş tıkını azaltır. Tüm dosya belleğe yüklenir.
- **Gürültü temizleme / ses onarımı**: çevrimdışıdır; durağan profil arar.
- **Perde düzeltme**: çevrimdışı ve monofoniktir; formant koruması yoktur.
- **Zaman aralığı**: seçim taşınır ve kenardan büyütülür; clip sınırına değil
  ızgaraya oturur.
- **Sampler**: multisampling ve warp yok. Sample dosya yoluyla referanslanır.
- **Kanal şeridi**: sabit iki cihaz (EQ3 + COMP); değiştirilemez.
- **Master zinciri** (ADR 0123, 0124): mix snapshot'ları master zincirini ve
  master şeritlerini değil yalnız master fader'ını saklar. Master EQ/COMP
  şeridinin parametreleri otomasyona bağlanmaz (track şeritlerinde de yok);
  master şeritlerine MIDI CC öğrenilmez.
- **Track freeze** (ADR 0125): bütün track donar (aralık yok, "flatten" yok);
  donmuşken tempo değişmez; başka track'i dinleyen sidechain'li track donmaz.
  Render sürerken canlı çalma durur. Gecikmeli zincirli bir track'in volume/pan
  şeridi canlı motorda zincir gecikmesi kadar erken uygulanır (eski bir PDC
  eksiği); donmuş hâlde zamanında, bu yüzden o şeritte iki hâl arasında bu kadar
  fark duyulur.
- **Proje açılışı**: daha önce oluşmuş boş `UntitledN` klasörleri kendiliğinden
  silinmez. Bir düzenleme geri alınıp proje yeni hâline dönerse `*` kalkar,
  ama o düzenlemenin otomatik kaydı diskte kalır.
- **Snapshot'lar**: en fazla 32 tanedir; miks durumunu içerir, clip/enstrüman
  dokunulmaz.
- **Track sıralama**: Arrangement başlığı ve Mixer şerit adından sürüklenebilir;
  yalnız aynı tür bloğunda hareket eder.

---

## 6. Riskler

1. ~~Hiçbir şey commit edilmedi~~ — giderildi: geçmiş commit'ler depodadır.
2. Birden fazla ajanın aynı çalışma ağacında çalışması çakışma riski doğurabilir.
3. Proje dosyası şeması bu süreçte v5 → v28'e çıktı; yeni dosyalar eski
   derlemelerle açılmaz (eski dosyalar yenide açılır).

---

## 7. Kayıt formatı geçmişi (`.phd`)

| Sürüm | Ekleyen | ADR |
|---|---|---|
| v5 | marker'lar | 0022 |
| v6 | pattern'ler, track enstrümanı | 0024 |
| v7 | plugin durumu | 0028 |
| v8 | audio havuzu, placement offset | 0031 |
| v9 | clip gain/fade | 0033 |
| v10 | track automation | 0034 |
| v11 | proje örnekleme oranı | 0037 |
| v12 | track insert zinciri | 0041 |
| v13 | transport loop bölgesi | 0045 |
| v14 | clip warp (`enabled`, `originalBpm`) | 0046 |
| v15 | track türü (`kind`), çıkış (`output`), send'ler | 0047 |
| v16 | clip transpose | 0065 |
| v17 | master gain (`masterGainDb`) | 0069 |
| v18 | clip take'leri (`takes`: etkin olmayan alternatifler) | 0077 |
| v19 | kanal şeridi (`strip`: EQ + dinamik) | 0082 |
| v20 | track MIDI CC eşlemesi (`midiCC`: `cc` → lane parametresi) | 0083 |
| v21 | mix snapshot'ları (`snapshots`: adlandırılmış miks durumları) | 0085 |
| v22 | warp `stretch` ve `markers` (kaynak→içerik çapaları) | 0094 |
| v23 | track başına canlı arpeggiator metni (`arp`) | 0106 |
| v24 | `audioTrack` (MIDI / audio track ayrımı), pattern clip için `loop.once` | 0109 |
| v25 | clip `launch` alanı kaldırıldı; eski dosyalarda yok sayılır | 0110 |
| v26 | track MIDI efekt zinciri (`midiFx`: 7 canlı cihaz) | 0113 |
| v27 | insert `group` ve track `insertGroups` (cihaz grupları, makrolar) | 0120 |
| v28 | kökte isteğe bağlı `master` (master insert zinciri, cihaz grupları, şerit) | 0123 |
| v29 | `master` içinde isteğe bağlı `automation` (master fader'ı ve master cihaz şeritleri) | 0124 |
| v30 | track'te isteğe bağlı `freeze` (`audio` havuz kaydı, `start` örneği) | 0125 |

Sekanslayıcı (ADR 0122) şemayı değiştirmedi: v26'nın `midiFx` metnini cihaz
başına 37 değere genişletir, eski satırlar aynı kalır.

---

## 8. Lisans

AGPLv3 (ADR 0035; JUCE 8 de AGPLv3). `LICENSE` resmi metin.

---

## Performance

`phree_bench` (`apps/m3/tests/bench.cpp`) bir bloğun maliyetini 48 kHz / 512 örnekte
(10.67 ms bütçe) ölçer. Release derlemesinde elle çalıştırılır, ctest'e kayıtlı değildir:
blok süreleri makineye ve yüke bağlıdır.

```powershell
cmake --build build-app --config Release --target phree_bench
build-app/apps/m3/Release/phree_bench.exe              # hepsi
build-app/apps/m3/Release/phree_bench.exe --only Grain # tek kalem
```

Her kalem 3 kez ölçülür, medyanı yazılır; enstrümanlar sesi bütün koşu boyunca tutar
(nota alma tepesi değil, kararlı durum). Efektler tipin en ağır fabrika preset'iyle
çalışır; preset üç geçişli ölçümün medyanıyla seçilir, yine de tipler arası fark %5
mertebesinde olduğu için efekt satırları koşular arasında birkaç yüzde oynar.

Aşağıdaki tablo 1 Kasım 2026, Release, 3 koşunun medyanı:

| # | Kalem | ns/blok | Bütçe |
|---|---|---|---|
| 1 | PhlySynth 16 katman (8 nota × unison 2) | 2.938.452 | %27.55 |
| 2 | PhlySynth 8 ses (Dual Filter Pad) | 2.298.613 | %21.55 |
| 3 | PhlyWave 8 ses (Deep Drone, unison 4) | 1.656.830 | %15.53 |
| 4 | Granular 8 akış (yoğun) | 996.353 | %9.34 |
| 5 | WaveFm 16 ses (index 16) | 286.896 | %2.69 |
| 6 | Effect tape | 276.658 | %2.59 |
| 7 | Effect drive (en ağır preset) | 264.347 | %2.48 |
| 8 | Effect reverb | 183.958 | %1.72 |
| 9 | Effect chorus | 141.032 | %1.32 |
| 10 | Effect phaser | 133.800 | %1.25 |

Golden proje baştan sona 49–56 µs/blok (%0.46–0.53), sampler 16 ses 49 µs, pluck 16 ses
31 µs: bunlar bütçenin yüzde birinin altında, dokunulmadı. Açılışta preset tabloları
toplam 5 ms'nin altında (`synthPresets()` 3.9–5.2 ms, diğer bankalar < 1 ms), 50 ms
eşiğinin çok altında: burada yapılacak bir şey yok.

**Düzeltme (5 Kasım):** tablodaki iki PhlySynth satırının adı yanlıştı. `unisonCount`
0'dan sayar: "8 ses" satırı ses başına 2, "16 katman" satırı 3 katman çalıyordu.
Bench satırları artık katman sayısıyla adlandırılır (`8 notes x 1..4 layers`).

### PhlySynth filtreleri dört şeritte (11 Kasım)

Profil (aşağıdaki örnekleyici) sürenin üçte birini `synth_filter::process`'te gösterdi:
bir unison katmanı örnek başına dokuz filtre kademesi çalıştırır (A, seri B, paralel B;
her biri üç kademe) ve her kademenin durum güncellemesi bir bölme bekler. Birbirini
beslemeyen kademeler artık aynı SSE yazmacını paylaşıyor (`process4`,
`SynthFilterDsp.h`; durumlar `SynthVoice::FilterStates`): bir katman 9 yerine 4, dört
katman 36 yerine 9 filtre adımı öder. Her şerit skaler filtrenin işlemlerini aynı
sırayla yapar, o yüzden çıkış bit bit aynıdır.

Aynı makine (i7-7700HQ), eski/yeni ikili dönüşümlü 3+3 koşu, medyan, ns/blok:

| Kalem | Önce | Sonra | Kazanç |
|---|---|---|---|
| PhlySynth 8 nota × 1 katman (Init) | 718.159 | 532.677 | **%26** |
| PhlySynth 8 nota × 1 katman (Dual Filter Pad) | 1.445.075 | 1.269.761 | **%12** |
| PhlySynth 8 nota × 2 katman | 2.093.584 | 1.570.426 | **%25** |
| PhlySynth 8 nota × 3 katman | 2.794.247 | 1.908.479 | **%32** |
| PhlySynth 8 nota × 4 katman | 3.389.662 | 2.244.314 | **%34** |

- Doğrulama: `phree_bench --preset-hashes` eski ve yeni ikilide 232 preset için
  (düz ve parametreler oynarken) aynı satırları verdi; tek fark her koşuda değişen
  "Random Walk Arp". `phlysynth_renders_are_bit_identical` pinleri değişmedi.
  `synth_filter_four_lanes_match_the_scalar_filter_bit_for_bit` şeritleri skaler
  filtreyle çıkış ve durum olarak bit bit karşılaştırır (farklı katsayılar, kırpma
  sınırını aşan girişler, dört doğrusal olmama değeri, NaN). Golden `b15e37645ee81929` aynı.
- Bunun %5'i yalnızca osilatör ve filtre yardımcılarının zorla inline edilmesinden geldi.
- Kalan sürenin yaklaşık %30'u CRT'nin `tanhf` / `exp2f` / `tanf` / `sinf` çağrıları
  (drive, LFO'nun oynattığı kesim). Bunlar başka bir algoritmayla bit bit aynı
  üretilemez; dokunulmadı.
- Denendi, alınmadı: B filtresi kapalıyken iki B yolunu atlamak Init'i %32 hızlandırıyor
  ama B açıldığı anda sesi değiştirir (durum hazır olmaz); B yolları sürekli işlenmeye
  devam ediyor.

### Chorus, Flanger, Tape ve Reverb (11 Kasım)

Aynı örnekleyiciyle efektlere bakıldı. Aynı makine, eski/yeni ikili dönüşümlü 3+3
koşu, medyan, ns/blok (her koşu tipin en ağır preset'ini kendi seçer):

| Kalem | Önce | Sonra | Kazanç |
|---|---|---|---|
| Effect chorus | 122.737 | 73.568 | **%40** |
| Effect flanger | 68.670 | 47.180 | **%31** |
| Effect reverb | 87.111 | 62.986 | **%28** |
| Effect tape | 166.139 | 151.006 | **%9** |
| Mikser 64 kanal × 5 efekt, 4'ü çalıyor | 1.182.258 | 966.483 | **%18** |
| Mikser 128 kanal × 5 efekt, 4'ü çalıyor | 1.597.890 | 1.382.872 | **%13** |

- **Hermite okuyucusu (`FractionalDelay.h`)**: dört noktanın her biri için indeks
  `((i % length) + length) % length` ile sarılıyordu, yani nokta başına iki tamsayı
  bölmesi; chorus'ta ses başına dört nokta, örnek başına 32 bölme ve sürenin %70'i tek
  satırdaydı. Hattın uçlarından uzakta dört nokta yan yana okunuyor; dikişte indeks bir
  karşılaştırmayla sarılıyor. Modulo yalnızca hattın çok dışındaki bir indeks için
  duruyor. Aynı okuyucuyu Chorus, Flanger, Tape ve Convolve'un ön gecikmesi kullanır.
- **Reverb**: sekiz FDN hattının damping + low cut + sönüm kazancı zinciri SSE
  yazmacında dörder dörder işleniyor (aynı işlemler, aynı sıra); gecikme okuma/yazma ve
  difüzör `process()` içine inline. Low cut durumu alan başına iki diziye ayrıldı.
- Doğrulama: `effects_identity_*` her tipin bütün fabrika preset'lerinin hash'ini
  sabitler; hiçbiri değişmedi. `resting_effects_match_their_continuous_render` geçiyor,
  golden `b15e37645ee81929` aynı.
- Dokunulmadı: Tape ve Drive'ın süresi `tanhf` (%43 / %28) ve JUCE'un 2× oversampling'i;
  Phaser'da örnek başına `sin` + `powf` + `tanf` (%32) ve seri allpass zinciri; Convolve
  JUCE'un evrişimi. Hiçbiri bit bit aynı kalarak ucuzlatılamıyor.
- Motor (`phree_bench_engine`, 64 kanal, 1,63 ms): en büyük kalem test projesindeki
  sürekli otomasyon rampası (`pow` %16, `AutomationNode` %13). Rampadaki kanal başına
  ~8 µs; gerçek projede aynı anda birkaç kanal rampada olur, dokunulmadı.
- `phree_bench --only "(Init)"` artık tek bir PhlySynth satırını da seçebiliyor.

### Sessizlikte duran efektler, synth ve otomasyon (5 Kasım)

Ölçümler aynı makinede, aynı anda kullanıcı çalışırken alındı; oranlar dönüşümlü
eski/yeni ikili koşularından. Hiçbiri çıkışı değiştirmez; tek bilinçli istisna
aşağıda Drive/Tape satırında.

| Kalem | Önce | Sonra |
|---|---|---|
| Mikser 64 kanal × (Eq3 → Comp → Chorus → Delay → Reverb), 4'ü çalıyor | 12,9–13,6 ms (%120) | **1,24–1,28 ms** (%12) |
| Mikser 128 kanal, aynı zincir | 26,5–27,4 ms (%250) | **1,74–1,80 ms** (%17) |
| Boşta efekt (kuyruğu bitmiş): Reverb / Phaser / Drive / Chorus | 85 / 99 / 113 / 64 µs | 1,9 / 2,3 / 1,5 / 3,9 µs |
| PhlySynth Init, 8 nota | 1,12 ms | 0,70 ms (×1,6) |
| PhlySynth Dual Filter Pad (LFO kesimi her örnekte oynatıyor) | — | %5–8 |
| PhlyWave Init, 8 ses | ~0,60 ms | 0,43 ms |
| 64 kanallı proje (her otomasyon rampa hâlinde) | ~1,9 ms | ~1,8 ms |

- **Efektler sessizlikte durur (ADR 0119).** On bir stok efekt (Chorus, Comp, Delay,
  Drive, Eq3, Eq8, Flanger, Multiband, Phaser, Reverb, Tape) girişi sessiz ve kuyruğu
  FTZ ile tam sıfıra inmişken işlenmez; ses ya da parametre değişince aynı blokta
  uyanır. `resting_effects_match_their_continuous_render` duran ve hiç durmayan iki
  kopyanın her örneğini karşılaştırır. Durmayanlar: Convolve (JUCE'un çerçeve konumu
  özel), Filter (SVF durumu FTZ altında takılıyor), boştayken zaten ucuz olan diğerleri.
  Boşta bir düğümün kalan maliyeti grafın sil/topla adımı ve sessizlik denetimi:
  düğüm başına ~1,2 µs (`--only Overhead`).
- **Drive/Tape bilinçli değişiklik:** ton filtreleri FTZ altında 1e-38'de takılıyor,
  çıkış bir daha sıfır olmuyordu; 1e-30 altı sıfırlanıyor. Golden ve efekt kimlik
  hash'leri değişmedi.
- **Bulunan hatalar:** Pitch ve Delay okuma konumu sıfırın hemen altındayken hattın bir
  örnek dışından okuyordu (float yuvarlaması; test her 12 koşuda bir düşüyordu, sonda
  14 kez gördü). PhlySynth'in arp'ı ve sequencer'ı proje temposunu hiç almıyordu ve blok
  başına denk gelen adımı atlıyordu.
- **PhlySynth/PhlyWave:** kesim frekansı, filtre katsayıları ve drive `tanh`'ı girdisi
  değişince hesaplanır; hiçbir yere bağlı olmayan LFO ve seviyesi 0 olan osilatör /
  SUB yalnızca fazını ilerletir.
- **Otomasyon:** `pow`/`cos`/`sin` yalnızca şerit değeri değişince; rampada her örnekte
  yine hesaplanır (tam sonuç başka yolla alınamıyor).

Doğrulama araçları:

- `phree_bench --preset-hashes`: 292 PhlySynth ve 60 PhlyWave preset'i, düz ve nota
  çalarken filtre/drive/seviye/LFO/mod matrisi oynatılarak; iki ikilinin çıktısı `diff`
  edilir ("Random Walk Arp" rastgele arp modu yüzünden her koşuda farklıdır).
- `phree_bench --only Idle|Mixer|Overhead`: boştaki efekt ve enstrümanlar, ölçeklenme,
  düğüm başına boşta maliyet.
- `phree_bench_engine --play-seconds N`: yalnızca 64 kanallı çalma döngüsü (profil için).
- Profil: semboller için ayrı bir `build-prof` dizini (`/Zi`, `/DEBUG`, yerel kurulum
  kapalı) ve iş parçacığını ~1 ms'de bir durdurup yığını okuyan küçük bir örnekleyici;
  yönetici hakkı gerekmez. Repoda değil. `build-prof`'u PowerShell'den yapılandırın:
  Git Bash `/O2` gibi bayrakları dosya yoluna çevirir.

### Bu turda değişen iki kalem

Süre oranları makineden bağımsız (aynı ikili, aynı bench, dönüşümlü 3+3 koşu, medyan):

| Kalem | Önce | Sonra | Kazanç |
|---|---|---|---|
| Granular 8 akış (yoğun) | 841.499 ns | 539.327 ns | **%35.9** (×1.56) |
| WaveFm 16 ses | 406.126 ns | 264.640 ns | **%34.8** (×1.53) |

Diğer satırlar ölçüm gürültüsü içinde kaldı: PhlySynth, efektler, sampler ve pluck'ın kodu
değişmedi, farklar ±%5. Golden render satırı da değişmediği hâlde iki ikili arasında
49–59 µs aralığında oynadı (kod yerleşimi); bu yüzden kazanç olarak yazılmadı.

1. **Granular (ADR 0101)** — üç ayrı tekrar kaldırıldı:
   - Pencere indeksi `age * hannSize / length` her tahıl her örnek için bölünüyordu.
     `hannSize == step * length + remainder` olduğundan indeks artık `step`/`remainder`
     ile örnek başına bir toplama ve bir karşılaştırmayla taşınıyor; sonuç aynı tam sayı.
   - Sol ve sağ kanal aynı `position`'dan okunuyordu; kare indeksi ve interpolasyon
     kesri bir kez hesaplanıp iki kanalda kullanılıyor.
   - `(double) density / sampleRate` blok başına bir kez.
2. **WaveFm (ADR 0108)** — üç tekrar kaldırıldı:
   - Tablo morph'u (`table`, `shape`, `morph`) blok ayarından geliyor, ses başına
     yeniden hesaplanmıyor.
   - `carrierPhase`/`modPhase` sarma adımı yalnızca 1'i geçtiğinde `floor` çağırıyor
     (fazlar [0,1) aralığında kalır; taşma anında yine tam `floor`).
   - `readTable` kesri `floor(at)` yerine maskelenmemiş tam kısımdan alıyor
     (`phase` negatif olmadığı için ikisi aynı değer; `phase` yuvarlanıp tam 1,0 olduğunda da).

### Bit-identiklik

`apps/m3/tests/bit_identity.cpp` bu iki yolun çıkışını sabit bir girdiyle FNV-1a ile
hash'ler (`granular_render_is_bit_identical`, `wavefm_render_is_bit_identical`).
Hash'ler değişiklikten **önceki** koddan alındı; iki değişiklik de hash'i değiştirmedi.
Ayrıca `ctest` (6/6) ve golden render hash'i `b15e37645ee81929` aynı.

### Motor: SamplerNode ve GainNode (11 Kasım)

64 kanallı proje (`phree_bench_engine`) yığınlı örnekleyiciyle profillendi. Test
projesine ait `ScaleDelayNode` dışındaki dağılım: otomasyon rampası ~%35
(`pow`/`cos`/`sin` + döngü), `SamplerNode::render` %19, grafın temizleme/toplama
adımı ~%16, `GainNode` %9,5.

| Kalem | Önce | Sonra |
|---|---|---|
| `ArrangementPlayer::process`, 64 kanal | 1,49 ms (%14) | **1,24 ms** (%11,6) |

Aynı makine, eski/yeni ikili dönüşümlü 8 çift koşu, medyan; makine yüklüyken tek
koşular 1,38–1,84 ms arasında oynadı.

- **`SamplerNode::render`** her örnekte 16 sesin hepsini dolaşıyordu, çoğu boşta.
  Döngü artık ses ses gidiyor: boştaki ses segment başına bir test öder. Çıkış
  örnekleri koşan toplamdır: her biri 0.0f'tan başlar ve sesleri aynı indeks
  sırasıyla ekler, yani örnek başına toplamla aynı bitler.
- **`GainNode`** sabit kazanç döngüsü (çarp + `flushDenormal`) SSE'de dörder örnek;
  aynı çarpma, aynı karşılaştırmalar, NaN aynı şekilde geçer.
- Doğrulama: `dsp_unit`'e iki sabit hash testi eklendi
  (`sampler_render_identity`: 40 nota, ses çalma, perdeli oranlar, başka örnek
  hızında tampon, ±2 kırpma, tampon sonu, tek boyutlu bloklar;
  `gain_render_identity`: rampalar, yarıda değişen hedef, sabit kazançta flush
  eşiğinin altına inen örnekler). Hash'ler **değişiklikten önceki koddan** alındı.
  İki kasıtlı bozma (sesleri ters sırada toplamak, flush'ı kaldırmak) testleri
  düşürdü. Golden `b15e37645ee81929`, büyük proje `0xf557597f98fe0fcf` aynı.
- **Dokunulmadı — karar sahibin:** otomasyon rampasında örnek başına `pow(10, dB/20)`
  ve pan için `cos`/`sin`. Bit bit aynı kalarak ucuzlatılamıyor; örneğin 32 örnekte
  bir hesaplayıp aradaki çarpanı doğrusal yürütmek bu kalemin çoğunu kaldırır ama
  golden ve motor hash'lerini bilerek değiştirmeyi gerektirir.

### Motor ve mixer

`phree_bench_engine` 64 parçalı büyük bir projeyi ölçer (`apps/m3/tests/LargeProject.h`), ctest'e kayıtlı değildir. Hash'i `apps/m3/tests/engine_identity.cpp` sabitler ve eski kodda da geçer.

- Graf kurulumu 5,2 ms'den yaklaşık 3,1 ms'ye indi: `AudioGraph` her bağlantıda değil, `prepare()` içinde bir kez sıralar.
- Otomasyon şeridi olmayan parçada `AutomationNode` hesap yapmaz (çarpan tam 1,0).
- `GainNode`, `AudioClipNode` ve `TrackMeterNode` içinde döngü dışına alınan hesaplar var. Oynatma süresindeki toplam fark aynı anda süren derlemeler altında gürültü içinde kaldı (yaklaşık 2,0-2,3 ms/blok, bütçenin %21'i), kazanç iddia edilmiyor.
- Reddedildi: boştayken arayüz güncellemesini atlamak (durmuşken ilk klip eklenince Play kapalı kalır, tempo değişince konum yazısı eskir; `setPlayhead` zaten değişiklik yoksa çıkar), parça kimliği tablosu (düğmede kazanç yok), ilk kenarı kopyalamak (yaklaşık %3 ve -0,0 farkı).

### Arayüz çizimi (2 Kasım)

`phree_bench_ui` transport çalışırken bir pencere vuruşunun (30 Hz, 33,3 ms) çizim maliyetini ölçer; ctest'e kayıtlı değildir. 1400×620 görüntü, audio + MIDI klipler, grup, return, marker, otomasyon (`apps/m3/tests/ArrangementScene.h`). Pencere açmaz, görüntüye çizer.

| Vuruş | Önce | Sonra |
|---|---|---|
| Arrangement, 16 parça, yazılım çizici | 90,7 ms (vuruşun %279'u) | **2,0 ms** (%6) |
| Arrangement, 16 parça, Direct2D görüntü | 22,7 ms (%70) | **8,2 ms** (%25); 3,9 ms'si boş karenin kendi maliyeti |
| Piyano rulosu, 256 nota | 1,17 ms | **0,20 ms** |
| Mikser, 16 şerit, yalnız master metre hareketli | 0,44 ms | **0,16 ms** |
| Mikser, 16 şerit, kanal metreleri de hareketli (yeni özellik, 16 metre) | yoktu | **1,5 ms** (%4,5) |
| Mikser, sessizlik | 0,38 ms | **0** (çizim yok) |

- Her vuruş tüm görünümü boyuyordu. Artık yalnız oynatma çizgisinin iki sütunu ve hareket eden metreler boyanır; `paint()` hasar dışındaki şeyler için path kurmaz; çizgi aynı sütunda kaldıysa hiçbir şey boyanmaz.
- Doğrulama: `apps/m3/tests/ui_paint.cpp` son kare + hasar ile aynı durumun tam çizimini piksel piksel karşılaştırır (ölçek 1 ve kesirli ölçek). Tolerans 4 seviye: yazılım çizici alan kenarında alfa karışımını farklı yuvarlıyor. Hasar ve atlama kasıtlı bozulduğunda test kalıyor (dört ayrı bozma denendi).
- Direct2D, `phree_ui_tests.exe --direct2d` ile elle kontrol edilir (GPU'ya bağlı olduğu için ctest'te değil): kare başına en çok ~23 piksel, 38 seviye; hepsi oynatma üçgeninin kenar yumuşatması ve üçgen bir sonraki vuruşta yer değiştirir. Direct2D çok dikdörtgenli kırpmada path kenarını farklı yumuşatıyor. Ayrıca bir klip köşesinde 5 seviyelik tek piksel gördüm, lane yeniden boyanana kadar kalıyor. Seyrek görülen 8×4'lük bozuk blok iki **tam** çizim arasında da çıktığı için GPU geri okumasıdır, kısmi çizimle ilgisi yok.
- **Gerçek pencerede ölçülmedi ve görülmedi:** süreler görüntüye çizimden; ekranda kalıntı olup olmadığı gözle denenmedi.
- **Sürükleme (2 Kasım):** klip sürükleme adımı artık yalnız ilgili şeritleri çizer: yazılımda 93 ms → 5 ms, Direct2D görüntüde 26 ms → 9 ms; aynı konumda kalan fare hareketi hiç çizmez. Üzerine gelme yalnız ilgili klipleri, zaman seçimi yalnız hareket eden kenarı çizer.
- **Değişmedi:** tam çizim hâlâ yazılımda 89 ms, Direct2D'de 24 ms (zoom, kaydırma, sayfa değişimi). Yazılımda %88'i, Direct2D'de %58'i dalga formu. Kontur köşe stilini değiştirmek kazandırmıyor; önbellek gerekir, bu turda yapılmadı.

### Nota zamanlama (2 Kasım)

`scheduleBlock` / `scheduleInstrument` her blokta her klibin her olayını 3 döngü boyunca tarıyordu (enstrümanda iki geçiş, cihaz otomasyonunda 64 örnekte bir tekrar). Sıralı olaylarda ikili arama pencere verir; penceredeki her olay yine aynı kesin sınamadan aynı sırayla geçer.

| 16 parça, sessiz enstrüman, blok başına | Tarama | Arama |
|---|---|---|
| 4 nota | 50 µs | 44 µs |
| 64 nota | 158 µs (%1,5) | 54 µs (%0,5) |
| 512 nota | 870 µs (%8,2) | 87 µs (%0,8) |
| 2048 nota | 3,3 ms (%31) | 0,21 ms (%2,0) |

Aynı ikili, dönüşümlü 2+2 koşu. `apps/m3/tests/note_schedule.cpp` enstrüman çağrılarını ve sesi hash'ler (düz çalma, transport loop, otomasyon adımları, seek, sırasız içerik, sampler). Hash'ler **önce eski koddan** alındı ve değişmedi; golden `b15e37645ee81929` ve büyük proje `0xf557597f98fe0fcf` de aynı. Pencere kasıtlı daraltıldığında hash'ler kalıyor.

### Dokunulmayanlar

- **Düzenlemede ses kesintisi (2 Kasım)**: nota, pattern ve audio klip düzenlemeleri ile yalnız bunları değiştiren undo/redo motoru yeniden kurmaz (`ArrangementPlayer::updateClips`). T + uygulama içinde pencere açmadan sürüldü: klip, nota, silme, undo, redo boyunca motor nesnesi aynı, konum kesintisiz. Kulakla denenmedi. Hâlâ tam yeniden kurar: efekt/enstrüman ekleme, yönlendirme, tempo, kanal sırası, otomasyon şekli, bir kanaldaki ilk audio klip, sampler dosyası. Çalışan grafı değiştirmek paylaşılan cihaz durumu yüzünden ayrı bir mimari iştir. Bu kurulum artık kısa bir ses inişidir: dosya çözme eski motor çalarken yapılır, 5 ms fade tıkırtıyı önler, hazır cihazların reverb/delay kuyruğu sürer. Uygulama içinde 16 synth + 64 cihazda kopuk süre 13,9 ms → yaklaşık 2 ms (blok 10 ms). Bu kurulumda çalan enstrüman sesleri artık devredilir: enstrüman anahtarı, MIDI efekt zinciri ve arp yuvası aynı kalan kanal, sesini ve MIDI efektin tuttuğu notaları yeni grafa taşır (`releaseInstruments`/`resumePlaying`, `CarriedInstrument`); `carry_voices.cpp` devirsiz çalmayla **örnek örnek aynı** çıkışı doğrular. Devredilmeyenler: plugin enstrümanları (host sürecine bağlı), tempo/sample rate/blok boyu değişen kurulumlar ve enstrümanı ya da MIDI zinciri değişen kanallar — bunlarda ses kesilir. Pencere turu ve kulak testi yapılmadı.
- **LTO (2 Kasım)**: denendi, açılmadı. Dönüşümlü 2+2 koşuda 64 parça blok süresi 2,0-2,2 ms ile aynı, graf kurulumu daha iyi değil; golden hash aynı.
- **PhlySynth ve PhlyWave**: `third_party/phly_core` içindeki sıcak döngüler bu turda optimize edildi: blok başına sabit çarpan ve üsler (pitch/detune ratio exp2, cutoff log2, drive gain) önbelleklendi, dalga tablosu banka tekili osilatörde tutuldu, değişmeyen frekans ve darbe genişliği güncellemeleri erken dönüldü. PhlySynth %17–25, PhlyWave %44 hızlandı; süreler aynı anda süren derlemeler altında ölçüldü, oranlar yaklaşıktır. `apps/m3/tests/devices.cpp` birkaç preset'in hash'ini sabitler (`phlysynth_renders_are_bit_identical`, `phlywave_renders_are_bit_identical`). 1 Kasım'da ayrıca iki motorla da 292 preset'in tamamı render edilip karşılaştırıldı: 291'i bit bit aynı; "Random Walk Arp" rastgele arp modu yüzünden eski kodda da her render'da farklı çıkıyor. Golden render hash'i `b15e37645ee81929` korundu.
- Bütçenin %1'inin altındaki kalemler (sampler, pluck, golden render) için %10 barajını
  geçecek bir kazanç yok; ölçüldü, değiştirilmedi.

