# PhreeDaw — Checklist

**Benim listem.** Son güncelleme: 31 Ekim 2026 (zaman germeye elle oran,
warp çapaları, transient'tan çapa ve segment sınırı çapraz geçişi,
MIDI dönüşümlerine nota bağlama/ayırma, sınırsız track/insert,
arrangement master kanalı, gürültü temizleme/tıklama onarımı, Pluck
fiziksel modelleme, granüler sampler, perde düzeltmede ölçek/modlar ve güç,
hazır vokal zinciri eklendi; Session View kaldırıldı; kutu işaretleri ve
sayım koddan tazelendi).

- Kutu: `◐` kısmi · `☑` var · `—` iptal/kapsam dışı.
- Agent yalnız söylenen maddeyi yapar; kendi sırasını dayatmaz.
- Madde bitince: doğrula → `docs/STATUS.md` güncelle → kutuyu `☑` yap.
- Her madde bitip doğrulanınca commit edilir (push yok).

**Sayım: 86 madde → ☑ 79 var · ◐ 5 kısmi · — 2 kapsam dışı.**
1 Kasım 2026: sahip kararıyla yapılmamış 14 madde listeden silindi (surround, Atmos, orkestral kütüphane,
kontrol yüzeyi, MIDI clock/Link, SMPTE, ekran okuyucu, dokunmatik ekran, yapay zeka bölümü). Geçmişi git'te.
MP3 export tamamlandı (Windows Media Foundation, ADR 0114). Kalan açıklar sahibin testlerinden geldikçe kapanır.

---

1. 🎛️ Ses Motoru ve Altyapı
   ☑ Örnekleme oranı seçimi (44.1 / 48 / 88.2 / 96 / 192 kHz) — FILE → Audio Settings; proje kendi oranını saklar, oran değişince her şey saniyesinde kalır (ADR 0037, v11)
   ☑ Bit derinliği (16 / 24 / 32-bit float) — motor float32; export 16/24/32f (ADR 0063)
   ☑ Tampon boyutu (buffer size) ayarı (düşük gecikme için) — FILE → Audio Settings; seçim hatırlanır
   ☑ Çok kanallı kayıt (multitrack) — arm'lı her track kendi girişinden yazar (ADR 0075); ayrıntı "Ses kaydı" maddesinde
   ☑ Sınırsız ses ve MIDI kanalı — track/grup/return/insert sayısı sabit değil: motor tabloları projeden boyutlanır, `AudioGraph` havuzları 1024 node / 4096 edge'ten büyür; arrangement'ın altında track'lerle aynı yükseklikte sabit **master kanalı satırı** (MASTER başlığı, fader, L/R metre + sağda lane), her track başlığının en sağında tam yükseklik **post-fader L/R metre**; satırlar ve mikser kayar; CTRL+T / CTRL+SHIFT+T (ADR 0067, 0097). T: 184 track build, 160 track'li proje, graph büyümesi; P: master satırı 7 track'te 64 px, 6 adım tekerlek kaydırmada track'ler kayarken yerinde kaldı; etiket/lane 0 dB'yi değiştirmedi, fader −36.3 dB, çift tık 0; çalarken L/R çubukları ayrı hareket etti (pan −1/0 ve +1/−12 dB), peak-hold 1.5 s tuttu; Left sol / Right sağ track metresi doldu
   ☑ Bus / Aux / Grup kanalları oluşturma — MIXER sekmesinde `+ GROUP` / `+ RETURN`; grup çıkışı, return'e post-fader send, OUT seçicisi (mixer şeridi ve arrangement başlığı), silme kuralları (ADR 0047, şema v15); CTRL+G ile seçili track'leri grupla, iç içe gruplar, katlama, CTRL+SHIFT+G çöz (ADR 0067)
   ☑ Yan kanal (sidechain) yönlendirmesi — SIDECHAIN cihazı: kaynak track → kompresör (ADR 0058)
   ☑ Gecikme telafisi (delay compensation) — plugin gecikmesi PDC'ye raporlanıyor, golden + null test
2. 🎤 Kayıt
   ☑ Ses kaydı (mono / stereo / çok kanallı) — R + REC arm'lı **her** track'e kendi girişinden WAV take, gecikme telafili (ADR 0053, 0075); giriş kanalı arm çipine sağ tıkla (Input 1 / 2 / stereo). Pencerede gerçek girişle tek take yazıldı (7.7 s, 24-bit, tepe −12.4 dBFS); çok kanallı geçiş model/motor testinde, pencerede denenmedi
   ☑ MIDI kaydı (klavye, pad, kontrolör) — MIDI giriş + ekran klavyesi (KEYS), REC ile clip'e (ADR 0050, 0052)
   ☑ Döngüsel kayıt (loop recording) — loop açıkken her tur ayrı bir clip; turlar kaydın başından itibaren timeline'a sırayla yerleşir (take lane yok, hiçbir tur atılmaz), hepsi tek undo adımı (ADR 0075)
   ☑ Katmanlı kayıt / take comping — alımlar `Clip::takes` içinde, timeline'da yalnız aktif alım; CLIP sekmesindeki `TAKES` satırından seçiliyor, punch aynı aralığı kaplayan clip'e alım olarak düşüyor; tek `SwitchClipTake`/`AddClipTake` komutu + tek undo, şema v18, havuz koruması (ADR 0077; model 61/61, M3 124/124, pencerede gerçek punch ile denendi). Bölge bölge comping ve take lane'i Faz 2
   ☑ Punch-in / punch-out (belirli bölgede kayıt) — bölge işaretli loop aralığı; giriş/çıkış örnek hassasiyetinde kesilir, take bölgeye oturur, out noktasında kendiliğinden kapanır, tek undo (ADR 0076); PUNCH çipi + SHIFT+P, loop açıkken reddeder. Yalnız ses kaydı; pencerede denenmedi
   ☑ Metronom ve pre-count — CLICK metronomu (ADR 0050); ses kaydında pre-count: `CLICK`'e sağ tık → `Count-in: off / 1 bar / 2 bars`, sayılan barlar duyulur ama take'e yazılmaz, kayıt noktası playhead'dir (ADR 0078). Punch'ta bölge oynamaz. MIDI take'te yok; pencerede denenmedi
   ◐ Gecikmesiz izleme (low-latency monitoring) — arm'lı track girişi kendi insert zinciri + fader + send'lerden geçerek duyar, transport dururken de; `MON` düğmesi kapatır (ADR 0074). Pencerede doğrulandı: düğme durumu çeviriyor, arm'lı track'te master metre sinyal gösteriyor, kapalıyken sıfır. Gecikme cihaz tamponu + zincir kadardır ve ölçülmedi; zincir dışı "direct monitoring" yok, yalnız Arrangement görünümünde
3. ✂️ Ses Düzenleme ve Sample İşleme
   ☑ Proje medyası (ADR 0104, 0112): içe aktarılan ses dosyaları `<proje> Media/Audio/` altına kopyalanır, pool ve sampler yolu proje klasörüne göre göreli saklanır; ters/onarım/kayıt türevleri aynı yoldan geçer; fabrika sample'ları mutlak kalır. T: `audio_pool_resolves_paths_beside_the_project`, `project_media_collects_and_resolves_relative_paths`, `collect_all_copies_every_referenced_file`; P: pencere turu yapılmadı
   ☑ Dalga formu görüntüleme ve yakınlaştırma — dolu tepe zarfı (başlığın altında, konturlu; stereo L/R ayrı, mono tek merkez; ADR 0098); sample editöründe tekerlek zoom + SHIFT+tekerlek kaydırma, timeline'da CTRL+tekerlek (ADR 0046)
   ☑ Kırpma (trim), kesme, kopyalama, yapıştırma — clip ve nota: CTRL+C / X / V, CTRL+D çoğalt (kopya kaynağın ardına konar, oradaki clip yer verir — ADR 0080); piano roll çoklu seçim (ADR 0039)
   ☑ Fade in / fade out (otomatik ve manuel) — audio clip tutamaçları, doğrusal (ADR 0033); tutamaçlar yalnız fare clip üzerindeyken görünür
   ☑ Normalize ve gain (ses seviyesi) ayarı — clip menüsü Normalize + gain ön ayarları (ADR 0064)
   ☑ Zaman germe (time-stretch) (tempo değiştirmeden hız) — audio clip WARP: oran `originalBpm / proje temposu × stretch`, perde korunur, offline render (ADR 0046, v14); **elle hız çarpanı** (0.25–4.00, ör. x2 = yarı hız) ve **warp çapaları** (kaynak→içerik, en fazla 32; MARK: tık ekle, sürükle taşı, sağ tık sil); **ANCHORS** DETECT'in bulduğu atakları ızgaraya (1/16, gerekirse 1/8–1/4) çakar — şema v22, tek `SetClipWarp` = tek undo (ADR 0094, 0095); segment sınırlarında **4 ms çapraz geçiş** (ADR 0096). T: 11 m3 + 1 model test, m3 202/202; P: Stretch 2.00 → `x1.875`, çapa eklendi/sürüklendi/silindi, ANCHORS bir atak → `content 11250`, tek CTRL+Z; çapraz geçiş yalnız birim testte (pencere turu yok)
   ☑ Perde değiştirme (pitch-shift) (hız değiştirmeden ton) — clip menüsü Transpose (ADR 0065)
   ☑ Sample dilimleme (slice) (transient veya manuel) — Sample editor'de Slice modu, Detect + Sens, Split; mevcut `Clip` üzerinde tek undo'lu bölme (ADR 0084). T: 5 test, `m3_unit` 146/146; P: pencere denenmedi
   ☑ Sample’dan MIDI’ye dönüştürme (melodi veya ritim çıkarma) — ritim tarafı: Sample editor'ün Slice satırında **To MIDI**, işaretler yeni MIDI track'inde pitch 60 notalar olur, tek undo (ADR 0088). T: 5 test; P: 62 işaret → 62 notalı yeni track/clip, CTRL+Z tek adım (melodi/perde çıkarma yok)
   ☑ Gürültü temizleme / ses onarımı — sample editöründeki **Cleanup** satırı: **Denoise** seçili gürültü aralığını (en az 20 ms) profil alıp spektral çıkarmayla tüm clip'ten düşürür, stereo kanallar ayrı; **Declick** seçimi ya da tüm clip'i 1–4 örneklik izole tıklardan temizler, gerçek transient'e dokunmaz. Her ikisi yeni 32-bit WAV yazar, clip'i tek `CommandGroup` + `SetClipContent` ile çevirir; warp açıksa render edilmiş buffer yazılıp warp kapanır (ADR 0099). T: 5 m3 + 1 model, m3 210/210, model 71/71; P: pencere turu yapılmadı
   ☑ Ters çevirme (reverse) ve çalma hızı (playback rate) değiştirme — Reverse (ADR 0064); hız: warp ve elle clip germe (ADR 0046, 0094)
4. 🎼 MIDI Düzenleme ve Üretim
   ☑ Piyano rulosu (piano roll) – nota ekleme, silme, taşıma, boyutlandırma
   ☑ Nota hızı (velocity) ve süre düzenleme — piano roll altında velocity şeridi, seçimle toplu (ADR 0040)
   ☑ Quantize (zamanlama düzeltme) – ızgara ve güç ayarı — piano roll Q düğmesi: ızgara + %100/75/50/25, CTRL+U tekrar (ADR 0040); audio quantize yok
   ☑ İnsanlaştırma (humanize) – zamanlama ve hız rastgeleliği — piano roll TOOLS (ADR 0061)
   ☑ Akor (chord) aracı – akor oluşturma, öneri, ilerleme — TOOLS → Chord; ilerleme TOOLS → Generate → Chords (I–V–vi–IV, ii–V–I–vi, i–VI–III–VII, ADR 0087); öneri yapay zekâ bölümüyle bekliyor
   ☑ Arpeggiatör (desenli nota dizileri) — TOOLS → Arpeggiate (düzenleme) + track menüsünde canlı **Arpeggiator**: Up / Down / Up+Down / Random, 1/4–1/32, 1–4 oktav, gate; şarkı ızgarasına oturur, arrangement'ta, canlı girişte ve export'ta çalışır, şema v23 (ADR 0106). T: `arp_*` 6 test; P: pencere **denenmedi**
   ☑ MIDI efektleri (transpoze, ölçek, nota tekrarı, gecikme) — TOOLS: Transpose (↑/↓), Key + Scale Snap (12 kök; major/minor/pentatonik), Note Repeat (1/4–1/32), Delay (1/4–1/16); her düzenleme tek undo (ADR 0090). T: 12 test; P: dört alt menü de çalıştı (Repeat 2→6 nota, Delay +0.25 beat, Key E 38→37, Snap Minor 37→36); çakışan kopya hatası düzeltildi
   ☑ MIDI dönüşümleri (notaları şekillendirme, bağlama, ayırma) — legato, quantize, humanize, transpose; **Join** aynı perdede değen/üst üste binen notaları tek notada toplar (velocity ilkinin), **Split at grid** notayı içinden geçen ızgara çizgilerinde böler (her parça en az bir adım); seçim boşsa tüm notalar, tek `SetPattern` = tek undo (ADR 0093). T: 7 test, m3 191/191; P: 5 nota → Join 4 → CTRL+Z 5, Split 1/16 → 8 → CTRL+Z 5
   ☑ MIDI jeneratörleri (melodi, ritim, akor üretme) — TOOLS → Generate...: melodi (majör/minör/pentatonik, iki oktav yürüyüş), ritim (four-on-floor/breakbeat/half-time, tek pitch), akor (3 ilerleme, triad); seed deterministik, tek undo (ADR 0087). T: 3 test, `m3_unit` 150/150; P: üç tür de pencerede üretildi, undo/redo aynı
   ☑ Adım sekanslayıcı (step sequencer) – davul ve desen programlama — piano roll **STEPS**: 4×16 ızgara (C4 D4 E4 F4), sol tık nota ekler/siler, sağ tık velocity (0.4/0.7/1.0), `BAR n/m`; her tıklama tek `SetPattern` (ADR 0089). T: 5 test; P: ekle/sil 2↔3 nota, velocity renk döngüsü 0.8→0.4→0.7→1.0, CTRL+Z tek adım, 3/4'te 12 sütun ve `BAR 2` → beat 3.0
   ☑ Canlı adım sekanslayıcı (live step sequencer) — track MIDI efekt zincirinde **Step Sequencer** (ADR 0122): 16 adım, Key/Free, 1/4–1/32, 1–16 adım, gate, kök; adım başına nota (−24…+24) ve on/off; şarkı ızgarasına örnek-doğru oturur, 37 değer, 8 fabrika deseni, iki sayfalı kart (**STEPS**), **Random** çipi ve `<` `>` desen okları (SHIFT+ok zincirde taşır), bypass/undo. T: 12 `midi_fx_sequencer_*` testi + PhlySynth/proje turu; P: başsız arayüz görüntüsünde adım sayfası görüldü, gerçek pencere ve kulak testi **denenmedi**
5. 🎹 Enstrümanlar ve Sentezleyiciler
   ◐ Dahili synthesizer (analog modelleme, FM, wavetable) — PhlySynth (analog, ADR 0070). WaveFM ve PhlyWave 9 Kasım'da kaldırıldı (ADR 0121); wavetable için PhlyAudio'nun yeni synth'i bekleniyor
   ☑ Dahili sampler (çoklu örnekleme / multisampling) — tek dosya: kromatik sampler (ADR 0054–0056); **Multisample** enstrümanı: 16 bölge, kök dosya adından, en yakın kök çalar, release (ADR 0107). Velocity katmanı yok. T: `multisample_*` 5 test; P: pencere **denenmedi**
   ☑ Davul makinesi / drum rack — enstrüman listesinde **Drum Rack**: 16 pad (nota 36–51), pad başına sample / level / tune / pan, one-shot; bırak, tıkla-dinlet, sağ tık temizle (ADR 0105), 19 türden fabrika kiti (ADR 0107); STEPS satırları pad yazar. T: `drum_rack_*` 7 test; P: kurulu Release, kopya proje: ekle, Trap kiti, clip, STEPS ile 14 nota, kaydet + yeniden aç, solo metre clipte dolu / sonrasında boş; kulakla dinlenmedi
   ☐ Fiziksel modelleme enstrümanları — Pluck 9 Kasım'da kaldırıldı (ADR 0121)
   ☐ Granüler sentez — Granular sampler 9 Kasım'da kaldırıldı (ADR 0121); eski `grain:` kanalları Sampler olarak açılır
   ◐ Bas ve lead enstrümanları — PhlySynth fabrika presetleri (bass/lead) + dahili bass sample'ı (ADR 0070); hazır bas/lead kütüphanesi yok
6. 🎚️ Efektler ve İşleme
   ☑ EQ (grafik ve parametrik) — EQ3 / EQ8 (parametrik); EQ8 kartında canlı eğri + büyük eğri penceresi: 8 hücreli bant şeridi, sürükle frekans/kazanç (kapalı bandı açar), tekerlek Q, çift tık aç/kapa, sağ tık tip menüsü (ADR 0043, 0066)
   ☑ Kompresör / limiter — COMP, LIMIT (+ GATE, TRANSIENT) cihazları (ADR 0043)
   ☑ Reverb (oda, salon, plaka, konvolüsyon) — VERB (FDN) + CONVOLVE: dahili "Studio Room" IR'i ya da insert menüsünden **Load IR... / Clear IR** ile seçilen kullanıcı dosyası; seçilen dosya projenin yanındaki `<proje> Media/Impulse Responses/` klasörüne kopyalanır ve state'te proje klasörüne göre göreli `ir=` yolu saklanır (aynı ad/farklı içerik ` (2)` alır; Save As ve Collect All and Save hedef klasöre kopyalar, ADR 0112); yükleme rebuild'in `prepare()` adımında yapılır, ikisi de tek undo; cihaz kartında **Load IR / Clear IR** düğmeleri ve başlıkta dosya adı, tam yol başlık ipucunda; seçici okunamayan dosyayı reddeder, eksik IR kartta `(missing)` ve durum çubuğunda `IR: missing ...` olur (ADR 0103). T: `convolve_custom_ir_is_part_of_insert_state`, `convolve_ir_state_resolves_relative_to_the_project`, `project_media_collects_and_resolves_relative_paths` (`m3_devices` 19/19, `m3_unit` 238/238); P: pencere turu yapılmadı (menü, kart düğmeleri, dosya seçici/doğrulama, kopyalama ve gerçek IR denenmedi)
   ☑ Delay (mono, stereo, ping-pong) — DELAY cihazı
   ☑ Distorsiyon / satürasyon — DRIVE, TAPE, CRUSH cihazları
   ☑ Modülasyon efektleri (chorus, flanger, phaser) — CHORUS, FLANGER, PHASER cihazları
   ☑ Filtreler (low-pass, high-pass, band-pass) — FILTER cihazı
   ◐ Perde düzeltme (pitch correction) – vokal ve enstrüman — sample editöründe **Pitch** menüsü: kromatik (en yakın yarım ton) ya da 12 kökten major, natural/harmonic/melodic minor, pentatonik major/minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian; **Strength** %0–100 uygulanan düzeltmeyi ölçekler; seçimdeki (yoksa tüm clip'teki) durağan notaları çerçeve çerçeve ölçüp hedefe oturtur, yeni 32-bit dosya + tek undo; 10 sent ölü bant, 20 ms segment çapraz geçişi (ADR 0102). Monofonik; formant koruması, gerçek zamanlı insert ve perde eğrisi izleme yok. T: `pitch_correction_*` 11 test, m3 232/232; P: düğme/menü, gerçek WAV/undo ve dinleme **denenmedi**
   ☑ Vokal işleme zinciri (de-esser, kompresör, EQ) — track menüsü → **Inserts** → **Vocal chain (De-esser, Comp, EQ)**: üç cihaz tek `SetTrackInserts` komutuyla eklenir, tek undo; sıra DE-ESSER → COMP → EQ, hafif başlangıç patch’i (de-esser 6.5 kHz / −30 dB / 10 dB, comp 3:1 / −18 dB / +2 dB makeup, EQ low −1.5, mid +1.5 @ 2.5 kHz, high +1 @ 10 kHz). T: cihazlar `m3_devices` 15/15; P: pencere turu yapılmadı (menü ve üç kart denenmedi)
   ☑ Mastering araçları (multiband kompresör, limiter, stereo genişletici) — LIMIT, WIDTH, METER + **Multiband** (`phly:multiband`): sabit LR4 200 Hz / 2 kHz crossover, bant başına threshold/ratio/attack/release/makeup, global mix + bypass, sıfır gecikme (ADR 0086). T: 8 cihaz testi, `m3_devices` 13/13; P: pencere denenmedi
7. 🎧 Miksleme ve Yönlendirme
   ☑ Kanal şeridi (channel strip) – her kanal için EQ, dinamik, gönderim — sabit EQ3 + COMP: `inserts → EQ3 → COMP → fader`, ikisi de varsayılan kapalı; Mixer'da `EQ` / `DYN` düğmeleri (sol tık aç/kapa, sağ tık cihaz kartı), state şema v19'da (ADR 0082; m3_unit 138/138, model 63/63, pencerede düğme + kart + undo denendi; şeridin sesi canlı ölçülmedi)
   ☑ Ses seviyesi (fader) ve pan kontrolü
   ☑ Solo / mute / arm (kayda hazırlama) — S / M modele bağlı (komut + undo + kayıt, canlı); arm (R) canlı ve `REC` ile kaydı başlatıyor (ADR 0047, 0050, 0053)
   ☑ Grup / bus miksleme — grup ve return şeritleri fader / pan / insert / automation / mute-solo ile mikslenir; solo'lu çocuk bus'ı açık tutar, return solo'yu yok sayar (ADR 0047)
   ☑ Yan kanal (sidechain) kompresyonu — SIDECHAIN cihazı (ADR 0058)
8. ⚡ İş Akışı ve Düzenleme
   ☑ Zaman çizelgesi (timeline) düzenleme — taşıma, trim, track'ler arası taşıma, boş alana çift tık; tıklama yönlendirmesi Ableton gibi: track başlığı track'i (`DEVICE`), clip'in başlık bandı clip'i (`CLIP`), gövde/boş lane zaman aralığını seçer ve **playhead yalnız cetvelde oynar**; zaman aralığı fareyle bandın içinden taşınır, iki kenarından büyütülür/küçültülür (görünen tutamaçlar) ve durum satırı bar aralığıyla süreyi birlikte yazar; DELETE ile silinir, CTRL+E ile kenarlarından bölünür, CTRL+L ile loop olur, FILE → Export Selection ile dosyaya yazılır — hepsi tek undo (ADR 0081; m3_unit 132/132, taşıma/büyütme ve dört işlem pencerede denendi)
   ☑ Döngü tabanlı düzenleme (clip / loop) — clip loop, piano roll `LOOP` / `ONCE`, transport loop
   ☑ Sürükle-bırak (sample, MIDI, efekt) — uygulama içi çalışıyor (browser → clip/track); bir ses dosyası timeline'da audio clip, alt detay şeridinde seçili track'in sampler'ı olur (ADR 0080); Explorer'dan OLE bırakma doğrulanmadı
   ☑ Bölümleme (split) ve birleştirme (join) — CTRL+E playhead'te böl, CTRL+J birleştir, clip menüsü; çalma değişmez (ADR 0038)
   ☑ İşaretleyiciler (marker) ve bölge (region) yönetimi — marker (M / SHIFT+M) + transport loop bölgesi (I / O / SHIFT+L)
   ☑ Geri alma / yineleme (undo / redo) — CTRL+Z / CTRL+SHIFT+Z, model komutları üzerinden
   ☑ Proje şablonları — FILE → Save as Template / New from Template (ADR 0062)
   ☑ Proje klasörü ve Collect All and Save (ADR 0112) — Save As seçilen adı `<ad>/<ad>.phd` klasörü yapar, Open dosya ya da klasör kabul eder; Collect All and Save pool, `sample:` / `grain:`, drum rack/multisample ve CONVOLVE `ir=` dosyalarını proje klasörüne kopyalar; eksik dosya mutlak yolla korunur ve bildirilir; medya kopyalayan Save As undo geçmişini temizler. T: `project_bundle_paths_are_folders`, `collect_all_copies_every_referenced_file` (m3 238/238); P: pencere turu yapılmadı
9. 🤖 Otomasyon
   ☑ Parametre otomasyonu (ses seviyesi, pan, efekt parametreleri) — volume / pan, PhreeDaw cihazları, sampler (ADR 0057), VST3 insert efektleri (ADR 0072, `insert:<id>:<index>`) ve track'in kendi VST3 enstrümanı (ADR 0073, `plugin:<index>`); MIDI CC otomasyonu ayrı maddede (ADR 0083)
   ☑ MIDI otomasyonu (kontrol değişiklikleri) — track menüsü → Automation → MIDI CC: `Learn volume` / `Learn pan` / `Learn shown lane` sıradaki CC'yi bağlar, canlı kontrol eder, `Write CC automation` arrangement çalarken hareketi tek undo'lu otomasyon pass'ine yazar (ADR 0083, şema v20; model 65/65, m3_unit 141/141, menü + write + learn pencerede denendi; gerçek CC girişi denenemedi — makinede MIDI cihazı yok)
   ☑ Otomasyon eğrileri (çizim, düzenleme, silme) — nokta ekle / taşı / sağ tık sil; **SHIFT+sürükle serbest çizim** (piksel başına bir nokta, aralık dışı korunur, tek undo); 256'dan çok noktalı eğride tutamaçlar çizilmez (ADR 0092, `automation_draw_*` 5 test, m3 184/184; P: yay çizildi 320 nokta, tek CTRL+Z, Save As sonrası yeniden açıldı)
   ☑ Snapshot / durum kaydetme — FILE → Snapshots: Capture / Recall / Update / Delete; en fazla 32 adlandırılmış mix snapshot'ı (track gain/pan/mute/solo/output/send/insert/strip + master), recall tek undo, clip/otomasyon/enstrüman dokunulmaz, şema v21 (ADR 0085). T: 4 model + 1 m3 testi, model 69/69, m3 147/147; P: pencere — Capture/Recall/Update/Delete ve tek undo/redo çalıştı
10. 📤 Dışa Aktarma (Export)
    ☑ Stereo mixdown (WAV, AIFF, MP3) — M3: FILE → Export Audio, tüm arrangement + 2 s kuyruk, 24-bit WAV / AIFF / FLAC ve Windows Media Foundation ile MP3 (128 / 192 / 256 / 320 kbps), cihaz hızında (ADR 0091, 0114). T: 10 test (MP3 resample ve encode testleri)
    ☑ Çok kanallı (multitrack) dışa aktarma — FILE → Export Stems: her normal track ayrı 24-bit WAV (ADR 0059); bus/return ayrı dosya değil
    ☑ Stem (kanal bazlı) dışa aktarma — FILE → Export Stems: her normal track için ayrı 24-bit WAV, solo'lanmış proje kopyasından offline render (ADR 0059)
    ☑ Örnekleme oranı ve bit derinliği seçimi — bit derinliği 16/24/32f (ADR 0063); FILE → Export Format → Sample Rate: Device / 44.1 / 48 / 88.2 / 96 / 192 kHz; render cihaz oranında kalır, dosya windowed-sinc ile dönüştürülür (ADR 0091). T: 7 test; P: 96 kHz WAV gerçekten 96000 Hz/24-bit ve 48 kHz çıktıyla aynı süre (17,222667 s); oran ayarlarda korunuyor
    ☑ Dithering (bit derinliği düşürürken) — 16-bit export'ta TPDF (ADR 0063)
    ☑ Gerçek zamanlı olmayan (offline) render — M3 `renderOffline`: PDC telafili, plugin host'larını bekler; canlı çalmayla bit-identical (test)
11. 🔌 Donanım ve Senkronizasyon
    ☑ MIDI klavye / pad / kontrolör desteği — MIDI giriş seçimi + ekran klavyesi
    ☑ Ses arayüzü (audio interface) tanıma — FILE → Audio Settings: cihaz türü / çıkış / giriş seçimi, hatırlanır (ASIO yok, lisans)
12. 🧩 Eklenti (Plugin) Yönetimi
    ☑ VST3 desteği — enstrüman ve efekt (insert zinciri), tarama, editör, preset durumu `.phd`'de (ADR 0027–0029, 0041); VST2 kapsam dışı (SDK lisansı, `ROADMAP.md` §2)
    — AU (Audio Unit) desteği (macOS) — Windows-only proje
    — AAX desteği (Pro Tools uyumu) — Avid SDK/lisans; kapsam dışı
    ☑ Eklenti tarayıcısı ve klasör yönetimi — her paket ayrı süreçte taranıyor; sonuç `vst3-plugins.xml`
    ◐ Eklenti zincirleme — track insert zinciri VST3 efektleriyle çalışıyor
      (ADR 0041); dahili efektler Faz 5, browser'dan efekt sürükle-bırak yok
    ☑ Eklenti parametre otomasyonu — VST3 efekt **ve** enstrüman parametreleri track otomasyon şeridiyle sürülüyor; parametre listesi host sürecinden, değerler örnek doğru (ADR 0072, 0073)
    ☑ Eklenti ön ayarları (preset) kaydetme / yükleme — plugin chunk'ı `.phd`'de, belge turu birebir
13. 🖥️ Kullanıcı Arayüzü ve Erişilebilirlik
    ◐ Özelleştirilebilir klavye kısayolları — shortcuts.txt ile yeniden eşleme (ADR 0062); görsel editör yok
    ☑ Renk temaları / karanlık mod — `SETTINGS`: 16 tema (2'si açık renk) + BACKGROUND / PANEL / ACCENT için özel renkler; seçim `settings.txt`'te hatırlanır
    ☑ Yeniden boyutlandırılabilir paneller — browser genişliği, detail yüksekliği, lane yüksekliği ve mikser şerit genişliği sürüklenir (ADR 0049); pencere düzeniyle birlikte ölçeklenir (ADR 0071)

---

## 25 Ekim'de çıkan 3 not — üçü de kapandı (28 Ekim)

1. **R / S / M düğmeleri çalışmıyordu** → artık modele bağlı: S / M
   `SetTrackSolo` / `SetTrackMute` komutlarını çağırıyor (undo + kayıt, canlı
   fader), R arm canlı ve `REC` kaydı başlatıyor (ADR 0047, 0050, 0053).
   `STATUS.md` bu satırı ✅ + P/T olarak listeliyor.
2. **Ses girişi hiç açılmıyordu** (`initialise (0, 2, …)`) → cihaz artık
   2 giriş + 2 çıkışla açılıyor (kayıtlı Audio Settings kendi seçimini korur)
   ve arm + `REC` ile ses kaydı var (ADR 0053); izleme (girişi duyma) da
   eklendi — arm'lı track girdiyi kendi zincirinden duyar, `MON` kapatır
   (ADR 0074), arm'lı her track kendi girişinden kaydeder (ADR 0075).
3. **Donanım ayarları koda gömülüydü** (48 kHz / 512) → `FILE` → Audio Settings:
   cihaz türü, çıkış, giriş (0–2), örnekleme oranı (proje kendi oranını saklar,
   şema v11) ve tampon boyutu; seçim `audio-settings.xml`'te hatırlanır
   (ADR 0037).
