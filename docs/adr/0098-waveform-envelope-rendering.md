# 0098 — Dalga formu zarfı

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Arrangement clip'leri ve sample
editörü artık piksel başına tek çizgi yerine dolu bir tepe zarfı çiziyor;
stereo dosyalar L/R ayrı, mono dosyalar tek merkez zarfı olarak görünüyor;
fade tutamaçları yalnız fare clip'in üzerindeyken çiziliyor.
Kullanıcı: "waveformlar neden bu kadar kötü ve ucuz görünüyor" ve ardından
"waveformda mono stereo muhabbeti yok mu?".

## Sorun

- `ArrangementView`, her görüntü pikseli için yalnız bir 1 px dikey çizgi
  çiziyordu. Çizgi rengi clip rengiyle düşük kontrastlıydı, clip başlık bandı
  dahil tüm gövdeye uzanıyordu ve yuvarlatılmış köşelerde taşabiliyordu.
- `SampleEditor` aynı tek-çizgi yöntemini kullanıyordu; yoğun dalga formları
  dikey çizgi tarlası gibi, sabit bir ton ise kesikli bir blok gibi görünüyordu.
- 1 px çizgiler fractional display scaling'de bazı sütunları 2 px, bazılarını
  1 px gösterdiği için dikişler oluşuyordu. `hold-tone` gibi sabit genlikli bir
  test tonunda bu, dolu bir bant yerine çizgili/ucuz bir doku üretiyordu.
- Peak özeti 256 sample'da bir **max |sample|** tutuyor; min/max veya RMS
  olmadığı için zarf zaten simetrik. Sorun veri değil, çizim yöntemiydi.
- Peak özeti ayrıca iki kanalın **tek max'ıydı**. Bu yüzden sert pan'lenmiş
  bir stereo dosya da mono dosya da aynı genişlikte tek zarf görünüyordu;
  waveform hangi kanalın ne yaptığını göstermiyordu.

## Karar

- **Kanal verisi:** `AudioPool` her dosya için `StereoPeaks { left, right }`
  tutuyor; mono dosyada `right` boş kalıyor. Birleşik max (`peaks`) küçük
  thumbnail'ler için korunuyor; `stereoPeaks` zarf çizimine kanalları veriyor.
  `WarpEntry` de aynı `leftPeaks` / `rightPeaks` alanlarını taşıyor. Çözme ve
  peak hesabı message thread'inde; audio thread'e yeni iş binmiyor.
- **Arrangement clip'i:** dalga formu clip gövdesinin **başlık bandının
  altında** kalan kısmına çizilir. Her sütunun peak'i mevcut 256-sample
  özetinden alınır; üst zarf soldan sağa, alt zarf sağdan sola gezilerek tek
  `juce::Path` kapatılır. Yol `ink` renginin %58'iyle doldurulur, %82 alfa ve
  0.8 px çizgiyle konturlanır. Mono dosyada tek zarf gövdenin ortasına
  yerleşir, merkezine %22 alfa ince bir çizgi eklenir. Stereo dosyada gövde
  en az 16 px ise üst yarı L, alt yarı R zarfı olur; arada 1 px boşluk ve
  seyrek bir ayırıcı çizgi kalır. Daha kısa clip'lerde tek (sol) zarf çizilir.
- **Fade katmanı:** audio clip'in fade gölgesi, eğimi ve köşe tutamaçları
  artık yalnız fare o clip'in üzerindeyken çizilir; fade sürüklenirken
  görünür kalır. Böylece zarf sürekli karartılmaz ve fade tutamaçları
  waveform'ın üstünde duran kalıcı bir katman olmaz. Hover durumu
  `ArrangementView::hoverClip_` içinde tutulur; `mouseMove` yalnız clip
  değişince repaint eder, `mouseExit` temizler.
- **Sample editörü:** aynı dolu zarf yöntemi; gövde clip renginin %62'siyle
  doldurulur, %90 alfa ve 0.8 px daha açık renk kontur çizilir. Stereo
  dosyada plot ikiye ayrılıp L üstte, R altta çizilir; mono dosyada tek
  merkez zarfı kalır. Seçim, loop ve warp işaretleri zarfın üstünde çizilmeye
  devam eder.
- Peak verisi, `AudioPool::samplesPerPeak`, audio buffer'ları ve çalma yolu
  değişmedi; yalnız peak özeti kanal başına ayrıldı. Yeni çizim message
  thread'deki `paint()` içinde; audio thread'de ayırma, kilit veya ek iş yok.
- `SAMPLER` cihaz kartındaki 56 px'lik küçük şerit bu turda eski çizgi
  yönteminde bırakıldı; ayrı bir kart ölçeği ve start/end dışı soluklaştırma
  düzeni var.

## Sınırlar

- Her kanalın zarfı simetrik max-abs'tir: gerçek min/max, RMS veya
  transient vurgusu yok. 256 sample çözünürlüğü zoom arttıkça aynı kalır.
- Warp açıkken arrangement clip'i kaynak dosyanın kanal peak'lerini kullanır;
  render edilmiş gerilmiş buffer'ın zarfı gösterilmez (ADR 0046'daki mevcut
  sınır). Sample editörü warp açıkken render edilmiş buffer'ın kanallarını
  gösterir.
- Detail paneldeki 240 sütunluk clip thumbnail'i birleşik max kullanır;
  stereo ayrımı yalnız arrangement ve sample editöründe görünür.
- Zarf her paint'te yeniden kurulur; ayrı bir path cache yok. Görünür clip
  sayısı arttıkça çizim maliyeti artar, fakat bu UI thread'inde kalır.
- Sample editöründeki zarf da 1 px sütun başına tek max peak'tir; alt örnek
  çözünürlüğünde waveform çizimi yok.
- Fade tutamaçları klavye ile erişilemez; hover olmadan konumları görünmez.
  Fade değerleri sıfırken yalnız köşe tutamaçları görünür, gölge alanı yoktur.

## Doğrulama

- Release derlemesi başarılı; `phree_m3` ve `phree_m3_tests` hedefleri geçti.
- `audio_pool_keeps_stereo_channels_apart`: 0.8 / 0.2 genlikli iki kanallı
  WAV ile `stereoPeaks` sol **0.8**, sağ **0.2**, birleşik **0.8**; 0.5
  genlikli mono WAV'da sağ dizi boş ve sol **0.5**. Bu, mono/stereo ayrımının
  çizimden önce veride doğru olduğunu gösteriyor.
- `phree_m3_tests` **205/205**, `ctest` **11/11**, golden
  `d3ba07cd1e41de87` değişmedi.
- Kurulu Release, 1920×1080, 7 track'li test projesi: 2 kanallı 0.8 / 0.2
  dosyasını çalan iki clip'te üst (L) zarf alt (R) zarftan belirgin yüksekti;
  aynı projedeki mono 0.5 dosyası tek merkez zarfı olarak çizildi. Sample
  editöründe mono clip dolu, merkez çizgili ve dikişsiz göründü.
- Fade hover: aynı Release'te uzun bir Kick audio clip'inin üzerine
  gelindiğinde iki üst köşede tutamaçlar çıktı; fare grid'in boş kısmına
  gidince ikisi de kayboldu. Fade değerleri sıfırdı, yani görünen tek şey
  tutamaçlardı; sürükleme yolu değişmedi.
