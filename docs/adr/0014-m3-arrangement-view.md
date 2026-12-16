# 0014 — M3 Arrangement View: placement-driven timeline

Durum: **Kabul edildi** (M4'ün ilk dilimi, M3 penceresinde)

## Karar

Aynı `model::Clip` listesi artık iki görünümde sunuluyor:

- **Session View** `launch.scene` ve `launch.quantize` alanlarını kullanır;
  `placement` alanını yok sayar.
- **Arrangement View** `placement.start` / `placement.length` alanlarını
  kullanır; `launch` alanları bu görünümde sesin *zamanını* belirlemez.

İkinci bir clip tipi, kopyalanmış bir "arrangement clip" listesi veya ayrı bir
model yok. Arrangement, projedeki `Track::clipOrder` listesini doğrudan
okuyan bir görünüm ve bir playback motorudur.

### Görünüm ve geçiş

- Pencere iki sekme taşır: `SESSION` ve `ARRANGEMENT`. Açılışta Arrangement
  görünür; Session arka planda kurulu kalır.
- İki motor da build edilir, ancak aynı anda yalnızca biri audio callback'e
  bağlanır. Sekme değişiminde önce eski motorun transportu durdurulur, sonra
  `audioView_` atomik olarak yeni görünüme çevrilir.
- Session'dan Arrangement'a geçerken Session'ın çalan slotları durur; model,
  seçili slot ve launcher nesnesi korunur. Arrangement'tan dönerken playhead
  ve aktif clip korunur.
- İki görünümün ortak transportu yoktur. Bu bilinçli bir ilk-dilim sınırıdır;
  ortak bir timeline/session clock'u sonraki adımdır.

### Playback

- `ArrangementPlayer`, her track için bir `SamplerNode` + `GainNode` kurar.
  Track üzerindeki tüm clip'ler aynı sample'ı kullanmalıdır; bir track tek
  enstrüman taşır.
- Bir clip, transport

      [placement.start, placement.start + placement.length)

  aralığındayken duyulur. `ClipContent::lengthBeats` bir nota döngüsüdür ve
  placement boyunca tekrarlanır; böylece bir bar'lık pattern dört bar boyunca
  çalabilir.
- Arrangement uzunluğu son clip'in bitişidir. Süre bitince transport durur;
  sonraki PLAY baştan başlar.
- Ruler veya lane'e tıklamak playhead'i **en yakın bara** taşır ve
  `ArrangementPlayer::requestSeek` üzerinden audio thread'e iletilir. Seek
  dururken de çalışır. Bar hedefi tam sample'a yuvarlandığı için pozisyon
  etiketi küçük bir beat toleransıyla gösterilir.
- Transport blokları clip sınırlarında bölünmez; `SamplerNode` zaten her nota
  başlangıcında bloğu böler. Böylece sample-accurate scheduling korunur ve
  ek bir event kuyruğu gerekmez.

### Düzenleme

- Timeline'da clip gövdesini sürüklemek taşır; sol/sağ kenardan sürüklemek o
  kenarı trim eder. Her ikisi de **beat** ızgarasına snap eder; trim sırasında
  clip en az bir beat kalır.
- Sürükleme sırasında yalnızca view'ın preview'ı güncellenir. Fare bırakılınca
  `model::SetPlacement` tek bir komut olarak uygulanır; model overlap kuralını
  ihlal ediyorsa komut reddedilir ve clip eski yerinde kalır. View modele asla
  doğrudan yazmaz.
- `SetPlacement` undo/redo'ya girer. Komut start ve length'i birlikte taşır;
  track'in `clipOrder` listesi yeni start'a göre yeniden sıralanır.
- Beat sınırları 124 BPM'de tam sample değildir. Bir bar'ın iki beat'i ile
  komşu bar'ın başlangıcı bir sample farklı yuvarlanabilir; taşıma sırasında
  en fazla 2 sample'lık hizalama düzeltmesi yapılır, böylece görsel olarak
  bitişik bir bırakış gereksiz yere overlap sayılmaz. Modelin katı
  no-overlap kuralı değişmez.
- Düzenleme çalarken de yapılabilir: callback sökülür, model komutu uygulanır,
  `ArrangementPlayer` yeniden build edilir, `setPositionImmediately` ile
  pozisyon geri konur ve `setPlaying(true)` ile devam edilir. Bu kısa rebuild
  aralığında ses kesilebilir; realtime thread'e allocation veya kilit girmez.
- `CTRL+Z` son model komutunu geri alır; `CTRL+SHIFT+Z` (veya `CTRL+Y`)
  yineler. Geri alma öncesi ve sonrası clip `placement`/`launch` alanları
  karşılaştırılır; yalnızca değişen alanı kullanan motor yeniden build edilir.
  Böylece session'da bir quantize geri alınırken çalan arrangement bozulmaz.
  Arrangement çalıyorsa playhead korunur; launcher yeniden kurulursa session
  transportu durur (SetLaunch zaten yalnız dururken düzenlenebiliyor).
- Boş lane'e çift tıklamak o track için bir barlık yeni bir clip ekler
  (`AddClip`, başlangıç bar'a snap). Yeni clip, track'in ilk clip'inin içerik
  referansını kullanır — bir track tek enstrüman taşır — ve `launch.scene = -1`
  olduğu için Session View'da slot değildir. `DELETE` / `Backspace` seçili
  clip'i `RemoveClip` ile siler. İkisi de undo/redo'ya girer ve motoru
  pozisyonu koruyarak yeniden kurar.

## Neden

Roadmap §3.1 tek clip modelini ve üç görünümü şart koşuyor. Mevcut demo
projesinde clip'ler zaten `scene * bar` konumlarına yerleştirilmişti; Session
View bunları yalnızca slot olarak kullanıyordu. Arrangement View'u aynı
`placement` alanından çalıştırmak, modeli değiştirmeden anlamlı bir timeline
elde eder ve M4'ün geri kalanına temiz bir taban bırakır.

Ayrı bir `ArrangementClip` tipi veya playlist kopyası, iki görünümün zamanla
ayrışmasına yol açardı; bu ADR bunu reddeder.

## Bilinçli sınırlar

- Track'ler arası taşıma ve drag-drop yoktur. `ContentRef` enstrümanı ve
  notaları birlikte taşıdığı için bir clip'i başka track'e taşımak, o track'in
  enstrümanıyla çalması bekleniyorsa ayrı bir model kararı gerektirir; bu
  dilimde eklenmedi.
- Yeni clip her zaman bir bar uzunluğundadır ve track'in ilk clip'inin
  içeriğini kopyalar; içerik seçimi/browser yoktur.
- Sol kenar trim'i yalnızca içeri doğru kısaltır; boşluğa doğru sola uzatma ve
  sağ kenarı arrangement sonunun ötesine uzatma yoktur.
- Automation, marker ve tempo/metre haritası yoktur. Transport loop bölgesi
  sonradan eklendi (ADR 0021); model verisi değildir, `.phd`'ye yazılmaz.
- Session'dan arrangement'a kayıt (jam capture) yoktur.
- Sekme değişimi iki motoru birbirine senkronlamaz; aktif transport durur.
- Arrangement tempo/metreyi build anında sabitler; değişiklik yeniden build
  gerektirir.
- Proje `.phd` şeması değişmedi. Yeni bir alan eklenmedi; `placement` zaten
  vardı.

## Sonuçları

- Yeni `ArrangementPlayer` (JUCE'siz, headless test edilebilir) ve
  `ArrangementView` (JUCE timeline çizimi).
- `MainComponent` iki motoru ve iki görünümü yönetir; audio callback tek bir
  atomik görünüm bayrağı okur.
- M3 testleri 19'a çıktı: placement başlangıcı, içerik döngüsü, seek, süre
  sonunda durma, dört sahnelik demo uzunluğu, track başına tek sample reddi,
  edit sonrası rebuild'in pozisyonu ve yeni span'i koruması.
- Model tarafında `SetPlacement` komutu ve `Project::setPlacement`;
  `SetPlacement` testi start/length/order değişimini, overlap reddini ve
  undo/redo'yu kapsar.
- Dosyalar: `apps/m3/src/ArrangementPlayer.*`, `ArrangementView.*`,
  `MainComponent.*`, `apps/m3/tests/main.cpp`, `apps/m3/CMakeLists.txt`,
  `model/src/Project.cpp`, `model/include/phree/model/Commands.h`,
  `model/src/Commands.cpp`, `model/tests/UndoTests.cpp`.
- İleride ortak transport veya yeni bir arrangement edit türü eklenirse bu
  ADR'nin "bilinçli sınırlar" bölümü güncellenmelidir.
