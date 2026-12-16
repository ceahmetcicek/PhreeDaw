# 0069 — Track sıralama (sürükle) ve master fader

Durum: **Kabul edildi**

## Karar

- **Track sırası = `Project::tracks()` sırası** ve artık değiştirilebilir: yeni
  `model::MoveTrack { track, index }` komutu, undo'lu. Sıra proje dosyasında
  zaten **liste sırası** olarak yazıldığı için **şema değişmedi**.
- **Tür bloğu korunur**: normal track'ler, sonra gruplar, sonra return'ler
  (ADR 0047 invariantı: lane indeksi = proje track indeksi). `MoveTrack`
  indeksi kendi bloğuna **clamp eder**: bir grubu normal track'lerin üstüne
  sürüklemek reddedilmez, en üstteki grup yuvasına oturur. Sessizce hiçbir şey
  yapmamak yerine "en yakın geçerli yer" davranışı seçildi.
- **Arrangement:** track başlığında dikey sürükleme. Tıklamanın bugüne kadar
  yaptığı her şey (seçim, çift tık ad değiştirme, R/S/arm, OUT ve send
  hücreleri) aynen duruyor; sürükleme ancak **6 px dikey** hareketten sonra
  başlar, yani titreyen bir tık hareket sayılmaz. Bırakılacak yer pencere
  boyunca uzanan accent bir çizgiyle, sürüklenen başlık vurgu rengiyle
  gösterilir (Live'daki gibi).
- **Mixer:** şeridin **adından yatay sürükleme**. Şerit sırası track sırası
  olduğu için ikisi de aynı komutu kullanır; bırakılacak boşluk accent çizgiyle
  işaretlenir ve sürüklenen şerit vurgulanır. Şerit adı bugüne kadar sürüklenemiyordu
  (tık seçer, çift tık yeniden adlandırır), o yüzden jest bedava geldi.
- **Eklemeli konum → hedef indeks dönüşümü görünümde yapılır:** kaldırılan
  track kendi yuvasını bir kaydırdığı için "arkasına bırak" hedefi bir azalır.
  Kendi satırına bırakmak **hiçbir şey yapmaz** (boşuna undo adımı olmaz).
- **Master artık bir metre değil, bir kanal:** `Project::masterGainDb`
  (varsayılan 0 dB; aralık track fader'ıyla aynı: −60 … +6 dB), `SetMasterGain`
  komutu, **şema v17** (`"masterGainDb"`; eski dosyalar 0 dB okur). Mixer'daki
  master şeridinde metre ile fader yan yana durur; sürükleme canlıdır
  (`ArrangementPlayer::setMasterGainDb`, `ClipLauncher::setMasterGainDb` —
  atomik GainNode hedefi, rebuild yok), bırakınca tek undo adımı ve otomatik
  kayıt gelir. Şerit başlığı artık `Tracks → Groups → Returns → Master` yazar:
  master, Ableton'daki gibi **send'lerin ardından, en sonda** ve sabit durur.
- Export Audio ve Export Stems master gain'i uygular: ikisi de aynı
  `ArrangementPlayer` üzerinden render eder.

## Neden

Sıralama bir DAW'da miks kararıdır (davul üstte, bas altta) ve kullanıcı
istedi. Sırayı ikinci bir "görünüm sırası" alanında tutmak iki gerçeği
doğururdu — her görünüm kendi sırasını saklamak zorunda kalırdı ve biri diğeriyle
çelişebilirdi. Tek gerçek `tracks_` vektörü: kayıt zaten o sırayı yazıyor, undo
da hazır.

Master fader aynı sınırdandı: mikserde master vardı ama yalnız metre vardı ve
kod bunu açıkça yazıyordu ("the model has no master gain yet, and a dead fader
would promise one"). "Master kanalı olsun" demek, üzerinde miks kararı
verilebilen bir fader demek.

## Bilinçli sınırlar

- Türler arası taşıma yok: sıralama kendi bloğunun içinde.
- Sidechain kaynağı sıraya göre seçiliyor (ADR 0058); sıralama değişince kaynak
  da değişebilir. Bu bilinen bir sonuç, gizlenmedi.
- Master için mute/solo yok, yalnız gain; master'a otomasyon yazılamaz
  (volume/pan lane'leri track verisi).
- Katlanmış gruplar, seçim ve arm id tabanlı taşındığı için sıralamadan
  etkilenmez; lane yüksekliği gibi düzen ayarları da değişmez.
- Sürükleme jestlerinin (başlık/şerit) başsız testi yok: `ArrangementView` ve
  `MixerPanel` GUI. Model tarafı (`MoveTrack` sırası, clamp, undo, kayıt turu)
  ve motor tarafı (master gain) testlerle kapsanıyor.

## Sonuçları

- `model`: `Project::moveTrack`, `Project::masterGainDb` / `setMasterGainDb`,
  `MoveTrack`, `SetMasterGain`, şema v17, `operator==` master gain'i de
  karşılaştırır (undo testleri tam durum eşitliği ister).
- `apps/m3`: `ArrangementView::onMoveTrack` + başlık sürüklemesi,
  `MixerPanel::onMoveTrack` + şerit sürüklemesi + master fader,
  `MainComponent::moveTrackTo` / `setMasterGain`, iki motorun rebuild'i.
- Testler: `move_track_reorders_inside_its_kind_and_undoes` (model sırası,
  clamp, dosya turu, undo), `master_fader_scales_the_mix_and_moves_without_a_rebuild`
  (canlı fader ve komut aynı sonucu verir; undo geri alır), sürüm pinleri v17.
- Doğrulama notu (28 Ekim 2026): Release derlemesi başarılı; `ctest` 11/11,
  model testleri 51/51, M3 testleri 109/109, Phly cihaz testleri 5/5 geçti.
  Golden render hash'i `d3ba07cd1e41de87` olarak korundu. Bu turda eklenen
  uygulama Undo/Redo snapshot karşılaştırması track sırasını ve master gain'i
  de izliyor; track sırası değişince arrangement/launcher tekrar kuruluyor,
  görünüm ve mixer eşitleniyor; master gain yeni değeri iki motora canlı iletiyor.
  `MoveTrack` ve master motor davranışı ayrı unit testleriyle kapsanıyor.
  Başlık/şerit drag jestleri GUI seviyesinde otomatik test edilmiyor ve bu
  turda pencerede tekrar denenmedi.
