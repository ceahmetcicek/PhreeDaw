# 0066 — EQ8 eğri ekranı

Durum: **Kabul edildi**

## Karar

- **EQ8** insert'i Device view'da iki yerde görünür: kartın gövdesinde canlı
  bir mini eğri (ADR 0043 kartı) ve **EDIT** ile açılan büyük, uygulama içi
  eğri penceresi (`Eq8Editor`, ADR 0060 penceresi).
- Kart, 41 parametrelik knob ızgarasını **çizmez**. O ızgara 2.500 px'ten
  geniş olur ve tek satırda okunamazdı; EQ8'in sürücüsü büyük penceredir.
  Kart 460 px: başlık (güç, ad, zincir okları, X, EDIT) + eğri.
- Büyük pencerede 20 Hz – 20 kHz logaritmik frekans ekseni, ±18 dB dikey
  eksen, 1/3 oktav ızgara ve **numaralı bant tutamaçları** vardır. Üstte
  seçili bandın okuması (numara, tip, frekans, kazanç · Q, OFF), altta
  8 hücreli bant şeridi (numara, tip, ON/OFF, frekans, kazanç · Q) durur;
  seçili hücre vurgulanır.
  - Sürükle: frekans; kazancı olan bantlarda dikey hareket kazanç. Kapalı
    bantta sürükleme önce bandı açar.
  - Tekerlek (tutamaç ya da şerit hücresi üzerinde): Q; bir tık ≈ 1.25×,
    yukarı Q'yu büyütür. Kapalı bantta tekerlek de bandı açar.
  - Çift tık: bandı aç/kapa. Kapalı bantlar içi boş halka olarak kalır.
  - Sağ tık (tutamaç ya da hücre): tip menüsü — Low Cut / Low Shelf / Bell /
    Notch / High Shelf / High Cut; geçerli tip işaretlidir. Tip değişimi
    bandı açmaz.
  - Cut ve notch kazançsızdır: tutamaçları saklanan kazancı yok sayıp 0 dB
    çizgisinde durur (hem pencerede hem kartta).
- Eğri, ses yolunun **aynı katsayı matematiğiyle** çizilir
  (`phly::eq_dsp::makeCascade` / `magnitudeAt`, `Eq8Module::shapeFor`,
  `slopeParamIndex`). Gösterim 48 kHz varsayar: 20 kHz altında şekil
  örnekleme oranları arasında gözle görülür değişmez ve bileşenin kendi
  cihaz oranı yoktur.
- **Görünüm sahibi değildir.** `Eq8Editor` yalnızca
  `onParam (param, value, gestureEnd)` bildirir; komutu `MainComponent`
  uygular (`setInsertParam`), model geri `setValues()` ile itilir
  (AGENTS.md kural 6). Sürükleme sırasında gelen model güncellemesi tutamacı
  geri sıçratmasın diye `setValues` yok sayılır.
- **Canlı okuma.** `setInsertParam` her harekette modülün taban değerlerini
  okuyup karta (`DetailPanel::setInsertValues`) ve açık pencereye
  (`Eq8Editor::setValues`) iter. Model metni yalnızca jest bitince yazılır;
  bu itme olmadan kart ve pencere bir jest geriden gelirdi. Oturum kaydı
  başarısız olsa bile ekran doğru kalır.
- Düzenleme **kimlikle** adreslenir: `trackId` + `insertId`. Pencere seçim
  değişse, zincir yeniden sıralansa da doğru insert'i düzenler; insert
  silinirse pencere kendini gizler.
- Bir sürükleme = bir undo adımı: hareket boyunca `gestureEnd=false`,
  bırakınca frekans parametresi son hâliyle `gestureEnd=true` gönderilir.

## Sınırlar

- Bant eğimi (slope) ve stereo modu pencerede yok; kartta da knob ızgarası
  olmadığı için bu iki parametre v0.1'de arayüzden erişilemez (varsayılan
  kalır). Tip menüsü altı temel tipi sunar.
- Eğri 48 kHz'de çizilir; 96/192 kHz'de 18 kHz üstü küçük sapmalar gösterimde
  görünmez, seste duyulmaz.
- Stereo modu (Mid/Side/L/R) eğride gösterilmez; eğri her iki kanalın
  işlendiği varsayımıyla çizilir.

## Doğrulama

- `m3_devices` → `eq8_audio_response_matches_the_curve_maths`: 1 kHz'de
  +12 dB çan, 1 kHz sinüsün ölçülen kazancı ile katsayı formülünün öngördüğü
  kazanç %2 içinde aynı.
- Pencerede GUI ile denendi: bant 3 Bell → High Shelf ve bant 5 Bell →
  High Cut (sağ tık menüsü), tekerlek yukarı Q 0.71 → 0.88, çift tık bandı
  kapattı (eğri düzleşti, tutamaç içi boşaldı). Sürükleme sırasında kartın
  mini eğrisi ve pencerenin okuması canlı güncellendi; sürüklenen kapalı
  bant kendiliğinden açıldı.
