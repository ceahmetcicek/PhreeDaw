# 0048 — Kanal ekleme sürükle-bırakla, detail view köşe düğmesiyle

Durum: **Kabul edildi** (kullanıcı: "kanal eklemek için artıyı kaldırıp drag
and drop mantığı gelse de çok güzel olur gibi. alttaki detail view'ü de
saklayıp geri açmak için sağ alta üçgen tarzı bişi yapalım ableton gibi."
ve ardından "drag and drop files here tarzı yazsın da görsün insanlar.
üçgeni de bi tık büyüt ve çember içine al".)

## Karar

- **Arrangement'ta `+` düğmesi yok.** Son track'in altındaki boşluk, bir
  track'in doğacağı yer: browser'dan enstrüman bırakmak o enstrümanı çalan
  track açar, dosya bırakmak audio track açıp dosyayı bırakılan bar'a koyar.
  Boşluk bunu her zaman kesikli çerçeveyle söyler
  (`DRAG AND DROP FILES OR AN INSTRUMENT HERE`, yazı yuvanın ortasında);
  sürükleme üzerine gelince çerçeve accent olur ve yazı
  `DROP TO ADD A TRACK` olur.
- **Tek hesap, iki kullanım:** çizim ve hit-test aynı
  `ArrangementView::newTrackDropZone()` dikdörtgenini kullanır; tıklanamayan
  bir hedef çizilmez.
- **Keşfedilebilirlik:** aynı boşluğa **tıklamak** (sol ya da sağ düğme)
  eski `NEW TRACK` menüsünü (Audio/empty, dahili enstrümanlar, VST3) açar.
  Sol tık da açılır, çünkü sürüklemeyi hiç denemeyen kullanıcının timeline'da
  tıklayacağı bir şey yoktu; boşluk yuva metninde bunu söyler
  (`OR CLICK HERE TO OPEN THE NEW-TRACK MENU`). Tıklama playhead kaydırmaz.
  MIXER'daki `+ TRACK` durur.
- **Çizilen yuva bir lane yüksekliğinde**, drop hedefi şeridin tamamı: uzun
  timeline'da koca boş bir dikdörtgen, altında kayan yazı olmaz; yuva son
  track'in hemen altında "sıradaki track" gibi durur. Kesikli çizgi
  `textMuted` üzerinden çizilir (`panelBorder` lane zemininde görünmüyordu).
- **Model üzerinden:** yeni track `makeAddTrack` + `SetTrack…` komutlarıyla
  eklenir; eklenen track **id ile** bulunur, çünkü gruplar/return'ler normal
  track'lerden sonra sıralanır (ADR 0047). Dosyalar aynı track'e
  `importFilesAt` ile girer. Tek undo adımı.
- **Efekt bırakılırsa track açılmaz:** insert'in oturacağı bir track yok;
  durum satırı bunu söyler.
- **Detail view köşe düğmesi:** sağ alt köşede daire içinde bir üçgen
  (`MainComponent::DetailToggleButton`, 28×28). Şerit açıkken aşağı,
  kapalıyken yukarı bakar, tıklama `toggleDetail()`. Şerit açıkken de kapanıkken
  de aynı yerde durur ve şeridin önizleme alanının üstünde kalır
  (`toFront`), yoksa çizilmiyor ve tıklanamıyordu. Renkleri temadan gelir;
  temada değişince `refreshThemeColours()` yeniler.
- Başlıktaki `DETAIL` ve şeritteki `HIDE` düğmeleri **kaldırılmadı**: üçgen
  onların yerine geçmez, aynı işi yapan üçüncü bir yol olarak durur.

## Sınırlar

Bu etkileşimler GUI kodu olduğu için başsız testle kapsanmıyor; gerçek
pencerede denendi (STATUS "Arrangement / timeline" satırları, HANDOFF §43).
