# 0079 — Fabrika sample paketi (paketle gelen one-shot'lar)

Durum: **Kabul edildi ve uygulandı (28 Ekim).** 520 WAV repoda; derleme exe'nin
yanına kopyalıyor; browser ayrı bir başlıkta gösteriyor. Pencere doğrulaması
kullanıcıda.

## Sorun

PhreeDaw'ın kendi ses içeriği yoktu: yeni bir proje açan kişi ya kendi
dosyalarını getirmek ya da dahili dört parçalı kit ve PhlySynth ile yetinmek
zorundaydı. "Factory" içerik, DAW'ın ilk açılışta çalınabilir bir şey sunması
için gerekli; ayrıca browser'ın dosya tarafı gerçek bir içerikle sınanmalı.

Elimizdeki paket: 520 one-shot WAV, 19 tür klasörü, 24-bit / 44.1 kHz, 265 MB.
Lisansı DAW içinde paketlemeye izin veriyor, tek başına yeniden satışı
yasaklıyor (`LICENSE.txt`).

## Karar

- **Paket repoda, `apps/m3/assets/factory-samples/` altında durur.** Tek
  kaynak burasıdır; build ondan kopyalar. `.gitignore`'daki genel `*.wav`
  kuralı bu klasör için açıkça delinir: bunlar kullanıcı kaydı değil, ürün
  içeriğidir.
- **Exe'nin yanına kopyalanır, exe'ye gömülmez.** 265 MB'ı binary data olarak
  gömmek exe'yi şişirir ve her açılışta bellek/IO maliyeti getirir; dosyalar
  zaten JUCE'nin dosya okuyucusuyla, diğer WAV'lar gibi açılıyor.
  `POST_BUILD`, `copy_directory_if_different` ile
  `<exe dizini>/Factory Samples` hedefine kopyalar. Kurulu kopya aynı düzeni
  `%LOCALAPPDATA%\Programs\PhreeDaw\Factory Samples` altında taşır.
- **Browser'da ayrı bölüm.** `Factory samples` başlığı altında tür klasörleri
  (House, Techno, ...) listelenir; bunlar `Places`'e karışmaz, kullanıcı
  klasörü gibi silinemez. Arama, yerlerle birlikte fabrika klasörlerini de
  tarar; bir dosyaya tıklamak önizler, sürüklemek diğer WAV'larla aynı yolu
  kullanır.
- **Klasör adı `Factory Samples`** (exe yanında) ile kaynak klasör
  `factory-samples` ayrımı bilinçlidir: kaynak adı depo kuralına (küçük harf,
  tire), görünen ad kullanıcıya (boşluklu, büyük harf) uyar.
- **Lisans ayrı tutulur.** `LICENSE.txt` ve `README.txt` paketle birlikte
  kopyalanır; README'nin üçüncü taraf tablosunda paketin kendi lisansı yazar.
  Paket AGPLv3 kapsamına alınmaz; AGPL yalnız uygulama koduna uygulanır.
- **İçerik testi.** `factory_sample_pack_ships_complete` 19 tür klasörünü,
  520 dosyayı ve her dosyanın 24-bit / 44.1 kHz olarak açılabildiğini
  doğrular. Böylece eksik/bozuk bir dosya derleme sonrası testte yakalanır.

## Sınırlar

- Paket salt okunurdur: uygulama `Factory Samples` altına yazmaz, oradan
  silmez. Kullanıcı dosyayı sürükleyip projeye koyduğunda proje kendi
  kopyasını/referansını normal audio pool kuralıyla tutar.
- Paket klasörü silinirse browser'da bölüm görünmez; uygulama çökmez.
- Henüz bir installer yok; `build/ui-test/install-local.ps1` robocopy ile
  aynı klasörü kurulu kopyaya taşır. Gerçek bir installer bu düzeni korumalı.
- 265 MB repoya girer; bu bilinçli bir boyut/kolaylık değişimidir. Paket
  büyürse ayrı bir dağıtım artefaktına taşınması yeniden değerlendirilmelidir.

## Testler

- `factory_sample_pack_ships_complete` (m3_unit): 19 tür, 520 WAV, her biri
  44.1 kHz / 24-bit ve okunabilir; LICENSE/README var.
- Derleme: `copy_directory_if_different` çıktısı; kurulu klasörde 520 WAV.
- `ctest` 11/11, golden hash değişmedi (içerik ses motoruna girmiyor).
