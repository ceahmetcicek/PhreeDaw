# PhreeDaw Kullanım Kılavuzu

Bu kılavuz PhreeDaw ile müzik yapan biri için yazıldı. Kısa cümleler, adım adım.
Uygulamadayken **F1** bütün kısayolları tek sayfada gösterir.

---

## 1. Beş dakikada ilk parça

1. Masaüstündeki **PhreeDaw** kısayolunu aç. Yeni proje iki kanalla gelir: **MIDI** ve **Audio**.
2. Soldaki tarayıcıda **Instruments → PhlySynth** satırını aç, bir sesi **MIDI** kanalının
   başlığına sürükle.
3. MIDI kanalının boş şeridine **çift tıkla**. Bir klip oluşur, altta piyano rulosu açılır.
4. Piyano rulosunda **çift tıkla**: nota yazılır. **Sağ tık** notayı siler.
5. **Space** ile çal, yine **Space** ile durdur. Çalma Stop'a kadar sürer.
6. Klibi seçip **Ctrl+D** ile yanına çoğalt.
7. Tarayıcıda **Audio effects** altından bir efekti kanal başlığına sürükle.
8. **Ctrl+S** ile kaydet: projene ad verirsin, kendi klasörü oluşur.
9. **File → Export Audio...** ile dosyaya çıkar. Biçimi dosya uzantısı belirler:
   `.wav`, `.aiff`, `.flac`, `.mp3`.

Ses gelmiyorsa **File → Audio Settings...** menüsünden çıkış aygıtını seç.

**Klavye çalmak için:** `M` ekran klavyesini açar, bilgisayar klavyesiyle (`A W S E D F T G Y H U J K`)
ya da fareyle çalarsın. `Z` / `X` oktavı değiştirir. MIDI klavyen varsa üstteki **MIDI OFF** kutusundan seç.

---

## 2. Ekran

- **Üst sıra:** File, Edit ve Settings menüleri; sağda Arrangement ve Mixer sekmeleri (`Tab` geçiş yapar).
- **Taşıma çubuğu:** Play, Stop, Loop, Punch, ölçü (`4/4`), tempo, konum, Mon, Click, Rec, MIDI girişi, Keys.
- **Sol:** tarayıcı (enstrümanlar, efektler, dosyaların).
- **Orta:** zaman çizelgesi. Kanal başlıkları solda, klipler sağda, en altta sabit **MASTER** satırı.
- **Alt:** ayrıntı paneli. **Device** kanalın enstrüman ve efektlerini, **Clip** seçili klibi gösterir
  (`Shift+Tab` arasında geçer; sağ alttaki yuvarlak düğme paneli kapatır).
- **En alt satır:** ne olduğunu söyleyen durum satırı. Bir şey beklediğin gibi gitmezse önce buraya bak.

**Edit** menüsü en sık işleri kısayollarıyla birlikte listeler; Undo satırı neyi geri alacağını yazar.

---

## 3. Proje ve dosyalar

Proje bir **klasördür**: `<ad>/<ad>.phd` ve yanında `<ad> Media/`. Seslerin bu klasörde toplanır, klasörü
taşıyınca proje bozulmaz.

- **New:** yeni proje. **Open...:** `.phd` dosyasını ya da proje klasörünü açar.
  **Open Last Project:** son açtığın projeye döner.
- **Save** (`Ctrl+S`): kaydeder. Proje henüz adsızsa ad sorar.
- **Save As...:** başka bir ad ve klasörle kaydeder.
- **Collect All and Save:** projenin kullandığı bütün sesleri proje klasörüne kopyalar. Projeyi başka
  makineye götürmeden önce yap.
- **New from Template / Save as Template:** beğendiğin başlangıç düzenini şablon olarak sakla.
- **Snapshots:** miksin o anki hâlini (fader, pan, efekt ayarları) kaydet, sonra geri çağır.

Yaptığın her şey anında yedek olarak diske yazılır; çökmede kaybolmaz. Başlıktaki `*` son kaydından sonra
değişiklik olduğunu gösterir. Kapatırken sorulan **Don't Save** son kaydettiğin hâle döner.

**Sesler ve kütüphane**
- `Documents\PhreeDaw\User Library` senin kütüphanendir (`Samples`, `Kits`). Tarayıcıda **User Library**
  altında görünür; **Open folder** klasörü açar, **Refresh** yeniler.
- Fabrika sample paketi ayrı bir indirmedir. Arşivi `User Library\Factory Samples` altına aç, **Refresh** de.
  Paket olmadan da her şey çalışır.

---

## 4. Düzenleme ve klipler

Bir klibin üst bandı onun tutamacıdır.

- **Üst banda tıkla:** klibi seçer, altta açar. **Sürükle:** taşır, başka kanala da.
- **Sol ya da sağ kenardan sürükle:** kırpar ya da uzatır.
- **Klibin gövdesini ya da boş şeridi sürükle:** zaman seçer. Seçimi bandın içinden taşır, kenarlarından
  büyütürsün. Yalnız sürüklediğin kanalları kapsar.
- **Bıraktığın klip altındakine üstün gelir:** komşu klip kırpılır, bölünür ya da silinir. `Ctrl+Z` geri getirir.
- **Boş şeride çift tık:** yeni klip (MIDI kanallarında).
- **Dosya sürükle:** ses dosyası zaman çizelgesine klip olur. Kanal başlığına bırakılan ses dosyası o kanalı
  sampler yapar. `.mid` dosyası notalarıyla gelir. Son kanalın altındaki boşluğa bırakmak yeni kanal açar.

| Tuş | İş |
|---|---|
| `Ctrl+X` / `C` / `V` / `D` | Kes / kopyala / yapıştır / çoğalt |
| `Delete` | Seçili notaları, sonra zaman seçimini, sonra klibi, sonra kanalları siler |
| `Ctrl+E` | Çalma imlecinde böl (zaman seçimi varsa iki ucunda) |
| `Ctrl+J` | Sonraki klip ile birleştir |
| `L` | Seçili klibin döngüsü |
| `Ctrl+1` / `Ctrl+2` | Izgara daha ince / daha kaba |

**Gezinme**

| Tuş | İş |
|---|---|
| `Home` / `End` | Parçanın başı / sonu |
| `Sol` / `Sağ` | Çalma imleci bir ızgara adımı (`Shift` ile bir ölçü) |
| `Yukarı` / `Aşağı` | Üstteki / alttaki kanalı seç |
| `+` / `-` | Yakınlaştır / uzaklaştır |
| `Ctrl` + tekerlek | Farenin olduğu yerde yakınlaştır |
| `Shift` + tekerlek | Zamanda kaydır |

Çalma imlecini **cetvele tıklayarak** taşırsın. `Space` hep o noktadan başlar; durunca oraya döner.

**Döngü:** cetvelin alt şeridinde sürükleyerek çiz, kenarlarından uzat, tıklayarak aç/kapat. `Shift+L` açar/kapatır,
`Ctrl+L` seçimi (yoksa klibi) döngüye alır, `I` / `O` başını ve sonunu, `[` / `]` yakın kenarını çalma imlecine koyar.

**İşaretçiler:** cetvelin orta satırında boş yere çift tıkla: yeni işaretçi. Bayrağa çift tık: yeniden adlandır.
Sürükleyerek taşı. `Ctrl+Sol` / `Ctrl+Sağ` önceki/sonraki işaretçiye atlar, `Shift+M` en yakınını siler.

**Tempo ve ölçü:** tempoyu kaydırıcıdan ya da kutudan ayarla; klipler ölçülerinde kalır. Taşıma çubuğundaki
`4/4` düğmesi ölçüyü değiştirir; klipler zamanda yerinde kalır, ızgara ve ölçü numaraları onların çevresinde yeniden çizilir.

**Audio klip:** üst köşelerindeki tutamaçlar fade içindir. Sağ tık menüsünde kazanç, Normalize, Reverse ve Transpose
bulunur. Alttaki **Clip** panelinde dalga formu, Trim, Loop, Warp (tempoya uydurma), Slice, To MIDI, Pitch, Denoise ve Declick vardır.

---

## 5. Piyano rulosu ve MIDI araçları

Klibin üst bandına tıkla, altta açılır.

- **Çift tık:** nota yazar. **Sağ tık:** notayı siler. **Sürükle:** taşır, kenarından uzatır.
- Boş yerde sürüklemek alan seçer; `Shift` seçime ekler. `Ctrl+A` hepsini seçer.
- Alttaki **VEL** şeridi notanın gücünü ayarlar.

| Tuş | İş |
|---|---|
| `Ctrl+X` / `C` / `V` / `D` | Kes / kopyala / yapıştır / çoğalt |
| `Yukarı` / `Aşağı` | Yarım ton (`Shift` ile oktav) |
| `Ctrl+U` | Nicemle (quantize) |
| `Ctrl+1` / `Ctrl+2` | Izgara daha ince / daha kaba |
| `Delete` | Seçili notaları sil |
| `Esc` | Seçimi kaldır, sonra kapat |

**Sol paneldeki araçlar:** transpose, humanize, Chord, Arp, Legato, Join, Split, Key, Scale, Repeat, Delay ve
Generate (melodi, ritim ya da akor üretir). Her biri tek `Ctrl+Z` ile geri alınır.

**STEPS:** adım ızgarasını açar. Sol tık nota ekler ya da siler, sağ tık gücünü değiştirir.

---

## 6. Enstrümanlar

Enstrümanı tarayıcıdan kanala sürükle ya da çift tıkla. Enstrüman değiştirince kanalın notaları korunur.

- **PhlySynth:** analog tarzı sentezleyici. Bass, Lead, Pad, Keys, Pluck, Brass, FX gibi gruplarda yüzlerce hazır ses.
- **Drum Rack:** 16 ped, her biri kendi sesi, seviyesi, akordu ve panı.
- **Multisample:** dosya adından kök notayı okuyan çok bölgeli sampler.
- **Sampler:** ses dosyasını kanal başlığına bırak ya da tarayıcıda çift tıkla, C3'te olduğu gibi çalar. Başlangıç, bitiş, ADSR, döngü, filtre; 24 hazır ses ve `<` `>` okları.
- **VST3:** taranan eklentiler ayrı süreçte çalışır; eklenti çökerse uygulama ayakta kalır.

**Hazır sesler:** tarayıcıda enstrüman satırını aç, sesi kanala sürükle ya da çift tıkla. Karttaki **Preset** düğmesi
aynı listeyi açar, `<` `>` okları gezinir. Her seçim tek `Ctrl+Z` ile geri alınır. Düğme çevirdiysen sesi yeniden seçmek
düğmeleri geri getirir.

---

## 7. Ses efektleri

Tarayıcıda **Audio effects** altından kanala sürükle ya da **Add effect** düğmesini kullan. Efektin altındaki 6 hazır
sesten birini de sürükleyebilirsin; karttaki **Preset** düğmesi aynı listeyi açar. Düğme çevirmek sesi kesmez.

| Efekt | Düğmeler |
|---|---|
| Chorus | Rate, Depth, Voices, Spread, Mix, Output |
| Comp | Threshold, Ratio, Attack, Release, Makeup |
| Crush | Drive, Bits, Rate, Tone, Mix, Output |
| De-esser | Frequency, Threshold, Range, Attack, Release, Output, Listen |
| Delay | Time, Feedback, Mix, Low Cut, High Cut, Ping Pong |
| Drive | Drive, Character (Tube/Tape/Hard), Tone, Mix, Output |
| EQ3 | Low/Mid/High kazanç ve frekans |
| EQ8 | 8 bant, büyük eğri penceresi (**Edit**) |
| Filter | Cutoff, Resonance, Mode |
| Flanger | Rate, Depth, Delay, Feedback, Spread, Mix, Output |
| Gate | Threshold, Range, Attack, Hold, Release, SC HP, Output |
| Limit | Input, Ceiling, Release, Character |
| Multiband | Üç bant için Threshold, Ratio, Attack, Release, Makeup; Mix |
| Phaser | Rate, Depth, Centre, Feedback, Stages, Spread, Mix, Output |
| Pitch | Semitones, Cents, Window, Tone, Mix, Output |
| Verb | Size, Decay, Pre-Delay, Damping, Low Cut, Width, Mix |
| Tape | Drive, Tone, Wow, Flutter, Mix, Output |
| Transient | Attack, Sustain, Sensitivity, Output |
| Width | Width, Mono, Swap |
| Convolve | Özel salon sesi: **Load IR** ile bir dosya yükle |
| Sidechain | Başka bir kanalın sesiyle bastırır: Source, Threshold, Ratio, Attack, Release, Makeup |

---

## 8. Canlı MIDI efektleri

Notaları ses üretmeden önce değiştirirler. Tarayıcıda **MIDI effects** altından MIDI kanalına sürükle. Kartlar soldan sağa
işler; sol/sağ oklarıyla sırasını değiştirirsin. Her efektin hazır sesleri vardır.

| Efekt | Ne yapar |
|---|---|
| Chord | Notayı akora açar |
| Pitch | Notayı sabit aralıkla kaydırır |
| Scale | Notayı seçtiğin gamın en yakın sesine çeker |
| Velocity | Notanın gücünü ölçekler, kaydırır, rastgele dağıtır |
| Note Length | Nota uzunluğunu sabitler |
| Random | Belirli olasılıkla notayı rastgele kaydırır |
| Note Echo | Notayı gecikmeli tekrarlar |
| Arpeggiator | Tuttuğun notaları ızgarada sırayla çalar |

Arpejatörden **sonra** duran efekt arpejin çaldığı notaları değiştirir, **önce** duran yalnız arpejatöre giren notayı.

---

## 9. Mikser

`Tab` ile açılır. Her kanalda fader, pan, M (mute), S (solo), kanal metresi, EQ ve DYN düğmeleri vardır.

- **Metre** faderin ölçeğini kullanır: üst ucu 0 dB işaretini geçerse kırmızıya döner. İnce çizgi son tepeyi 1,5 saniye tutar.
- **EQ** / **DYN:** her kanaldaki hazır EQ ve kompresör. Sol tık aç/kapat, sağ tık ayarlar.
- **+ Track / + Group / + Return:** yeni kanal. `Ctrl+G` seçili kanalları gruplar, `Ctrl+Shift+G` çözer.
- **Send:** return kanalına gönderme. Şeritte ya da kanal başlığındaki hücrede sürükle.
- Şerit adından sürükleyerek sırayı değiştir, kenarından sürükleyerek genişliği ayarla.

---

## 10. Otomasyon

Kanal başlığına sağ tıkla, otomasyon için bir parametre seç (volume, pan, cihaz düğmeleri). Şeritte:

- **Tık:** nokta ekler. **Sürükle:** taşır. **Sağ tık:** siler.
- **Shift + sürükle:** serbest çizim.

MIDI denetleyicin varsa aynı menüden bir düğmeyi parametreye öğretebilirsin; çalarken hareketi kaydedilir.

---

## 11. Kayıt

**Önce kanalı hazırla:** kanal başlığındaki **daireye** tıkla (arm). Sağ tık, ses kanalında hangi girişten kaydedeceğini seçer.
Sonra **Rec** düğmesine bas: çalma kendiliğinden başlar. **Rec** ya da **Stop** kaydı bitirir.

- **MIDI kanalı:** çaldığın notalar **yeni bir klip** olur, başladığın ölçüden son notanın bittiği ölçüye kadar. Çalma imleci
  seçili bir klibin içindeyse notalar o klibe eklenir. Kayıt tek `Ctrl+Z` ile tamamen geri alınır.
- **Ses kanalı:** giriş bir ses dosyasına yazılır, proje klasöründe `<ad> Recordings` altında durur.
- **Mon:** kayıt kanalındaki girişi duymanı sağlar. Mikrofon ve hoparlör birlikteyse geri besleme yapmaması için kapat.
- **Click:** metronom; yalnız duyulur, kayda ve dışa aktarmaya girmez. Sağ tık **Count-in** (0/1/2 ölçü) seçer; ses kaydında geçerlidir.
- **Punch** (`Shift+P`): ses kaydını yalnız işaretli döngü bölgesine yazar. Döngü kapalı olmalı.
- **Döngüde ses kaydı:** her tur ayrı take olur. Alt paneldeki **Clip** sekmesinden istediğin take'i seçersin.

---

## 12. Dışa aktarma

**File → Export Audio...** Biçimi dosya uzantısı belirler: `.wav`, `.aiff`, `.flac`, `.mp3`. Aynı menüde **Export Loop Region...**,
**Export Selection...** ve **Export Stems...** (her kanal ayrı dosya) vardır.

**File → Export Format** altından bit derinliği (16, 24, 32-bit float), örnekleme oranı ve MP3 kalitesi seçilir. Parçanın
sonuna 2 saniyelik kuyruk eklenir, reverb kesilmez.

MP3 için Windows'un kendi kodlayıcısı kullanılır; Windows **N** sürümlerinde Media Feature Pack gerekir.

---

## 13. Bütün kısayollar

Uygulamada **F1** aynı listeyi gösterir. Oradaki **Change keys...** düğmesi kısayolları değiştirebileceğin dosyayı açar.

**Genel**
| Tuş | İş |
|---|---|
| `Space` | Çal / dur |
| `Tab` | Arrangement / Mixer |
| `Shift+Tab` | Device / Clip paneli |
| `F1` | Kısayol listesi |
| `Ctrl+S` | Kaydet |
| `Ctrl+Z` | Geri al |
| `Ctrl+Shift+Z`, `Ctrl+Y` | Yinele |
| `M` | Ekran klavyesi |
| `Z` / `X` | Ekran klavyesinde oktav aşağı / yukarı |
| `Esc` | Açık paneli kapat |

**Zaman çizelgesi**
| Tuş | İş |
|---|---|
| `Home` / `End` | Parçanın başı / sonu |
| `Sol` / `Sağ` | Bir ızgara adımı (`Shift`: bir ölçü) |
| `Yukarı` / `Aşağı` | Üstteki / alttaki kanal |
| `+` / `-` | Yakınlaştır / uzaklaştır |
| `Ctrl+Sol` / `Ctrl+Sağ` | Önceki / sonraki işaretçi |
| `Shift+M` | En yakın işaretçiyi sil |
| `Ctrl+X` / `C` / `V` / `D` | Klip kes / kopyala / yapıştır / çoğalt |
| `Delete` | Seçimi sil |
| `Ctrl+E` | Böl |
| `Ctrl+J` | Birleştir |
| `L` | Klip döngüsü |
| `Shift+L` | Döngü aç/kapat |
| `Ctrl+L` | Seçimi döngüye al |
| `I` / `O` | Döngü başı / sonu |
| `[` / `]` | Döngü kenarını çalma imlecine taşı |
| `Shift+P` | Punch |
| `Ctrl+1` / `Ctrl+2` | Izgara daha ince / daha kaba |
| `Ctrl+T` | Yeni ses kanalı |
| `Ctrl+Shift+T` | Yeni MIDI kanalı |
| `Ctrl+G` | Seçili kanalları grupla |
| `Ctrl+Shift+G` | Grubu çöz |

**Piyano rulosu**
| Tuş | İş |
|---|---|
| `Ctrl+A` | Tüm notaları seç |
| `Ctrl+X` / `C` / `V` / `D` | Kes / kopyala / yapıştır / çoğalt |
| `Yukarı` / `Aşağı` | Yarım ton (`Shift`: oktav) |
| `Ctrl+U` | Nicemle |
| `Delete` | Seçili notaları sil |
| `Esc` | Seçimi kaldır, sonra kapat |

---

## 14. Sorun olursa

- **Ses yok:** File → Audio Settings'te çıkış aygıtını kontrol et. Kanalın enstrümanı var mı? Başlıkta `No instrument` yazıyorsa
  tarayıcıdan bir tane sürükle. Kanal susturulmuş olabilir: numaralı düğme yanmıyorsa tıkla.
- **Kayıt başlamıyor:** durum satırına bak. Kanalın dairesi yanmıyorsa arm edilmemiştir. Ses kaydı için **Audio Settings**'te bir giriş seçili olmalı.
- **Proje kaydedilmiyor:** uygulamayı Masaüstü kısayolundan aç; durum satırı nedenini yazar.
- **Eksik ses dosyası:** durum satırı dosya adını söyler. Projeyi taşımadan önce **Collect All and Save** yap.
