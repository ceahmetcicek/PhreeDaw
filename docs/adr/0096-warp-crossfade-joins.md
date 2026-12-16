# 0096 — Warp segment sınırlarında çapraz geçiş

Durum: **Kabul edildi ve uygulandı (30 Ekim).** `warpBuffer` parçalı render'ı
her çapadan sonra **4 ms** örtüşme bırakıyor. Örtüşme uzunluğu tahminle değil
ölçümle seçildi (aşağıdaki tablo); varsayılan başlangıçta 2 ms idi, ölçüm
4 ms'in sınır tıkını 5–19 dB daha düşürdüğünü ve atağı bozmadığını gösterince
4 ms'e çekildi. Pencere/kulak doğrulaması yapılmadı.

## Sorun

ADR 0094 çapaları **ayrı stretcher geçişleri** olarak render ediyordu: her
segment `[önceki çapa, çapa)` kendi oranıyla, sıfırdan başlayan bağımsız bir
`SignalsmithStretch::exact` çağrısı. İki geçişin grain/faz durumu birbirinden
bağımsız olduğu için sınırda dalga formu sürekliliği garanti değildi; geçişler
kendi kenar yumuşatmalarıyla bitip başladığından özellikle ataklı ve tonal
materyalde duyulabilir bir tık/dip oluşuyordu.

## Karar

### Örtüşme — `apps/m3/src/Warp.cpp`

- Segmentler önce bir listeye çıkarılır (`from`, `to`, `outPos`, `outLen`);
  render sırası ve çapa konumları değişmez.
- Son segment dışındaki her segment, kendi içerik uzunluğunun **ötesine**
  `nextFade` örnek render edilir. Uzayan kısım, **aynı oranla** bir sonraki
  segmentin kaynak aralığından okunur: `extra = round(span × fade / outLen)`
  kaynak örneği. Böylece segmentin kendi eşlemesi kaymaz; `outPos` hâlâ tam
  çapanın içerik örneğidir.
- Sonraki segment normal yerinden render edilir; ilk `fade` örneği, önceki
  segmentin uzantısıyla **doğrusal** çapraz geçişe sokulur
  (`wIn = (k+1)/fade`).
- `fade` varsayılanı `4 ms` (48 kHz'de 192 örnek, alt sınır 8) ve şunlarla
  kısaltılır: iki segmentin de uzunluğunun 1/8'i, dosyanın sınırda kalan
  kaynak örneği sayısı. Kısaltma sonrası `extra` 0'a düşerse geçiş yapılmaz.
- **Doğrusal**, eşit güç değil: iki taraf da sınırın hemen öncesindeki aynı
  kaynak materyali taşıdığı için korelasyonludur; doğrusal rampa toplamı
  birde tutar, eşit güç +3 dB'ye kadar şişirirdi.
- Son segmentin uzantısı yoktur (dosya bittiği yerde render biter).
- `warpBuffer`'a `crossfadeSamples` eklendi: `-1` varsayılan 4 ms, `0`
  örtüşmesiz, `N` açık uzunluk. Üretimde yalnız varsayılan kullanılıyor;
  parametre ölçüm testinin uzunlukları karşılaştırması için var.

### Neden faz hizalaması değil de örtüşme

`exact()` çıktıyı kaynak konumuna eşler; iki geçişin fazını ayrıca hizalamak
için stretcher'ın iç durumuna erişmek gerekir (kütüphane bunu vermiyor).
Örtüşme, sürekliliği geometrik olarak sağlar: sınırda çıktı hâlâ önceki
geçişin (uzantısının) değeridir, `fade` örnek sonra yeni geçişin kendi
değerine ulaşır. Böylece sıçrama tek örnekte değil, 4 ms'ye yayılır.

### Ölçüm — `warp_join_measurement_sizes_the_crossfade`

- Malzeme: 1 s, 220 Hz, 0.5 genlik; çapalar `{12000,6000}`, `{36000,54000}`
  → iki bitişimde de yerel oranlar 0.5, 2.0, 1.0.
- Metrik: 4. derece Butterworth yüksek geçiren (2 kHz, iki RBJ biquad,
  Q=0.707) sonrası, bitişim çevresindeki ±96 örneğin RMS'i; hem dBFS (tam
  skala 1.0) hem de aynı segmentin 4000 örnek öncesindeki temiz pencereye
  oranı. Tık geniş bantlıdır, 110–440 Hz malzeme değildir.
- Malzeme gürültüsü kontrolü: aynı çapalarla deterministik beyaz gürültü
  (0.25); bitişim oranı 1'in altında kalmalı (tık eklenmemeli).

Ölçülen >2 kHz bandı (dBFS / temiz pencereye oran), 48 kHz:

| Örtüşme | bitişim 6000 | bitişim 54000 |
|---|---|---|
| 0 (yok) | −39.8 / 219× | −49.7 / 46× |
| 1 ms (48) | −52.3 / 52× | −48.8 / 71× |
| 2 ms (96) | −59.9 / 21.6× | −55.6 / 32× |
| **4 ms (192)** | **−65.2 / 11.8×** | **−74.9 / 3.5×** |
| 6 ms (288) | −68.8 / 7.8× | −75.0 / 3.6× |
| 8 ms (384) | −71.3 / 5.8× | −82.9 / 1.4× |
| 12 ms (576) | −76.7 / 3.2× | −83.7 / 1.2× |

Gürültüde 4 ms'de oranlar **0.94** ve **0.61** (tık yok).

Atak maliyeti (`warp_join_crossfade_keeps_the_attack`): kaynakta tam çapada
başlayan 1 kHz / 4 ms sönümlü burst; içerik 6000'den sonraki 2000 örnekte
tepe:

| Örtüşme | tepe | tepe yeri |
|---|---|---|
| 0 | 0.528 | +118 |
| 1 ms | 0.591 | +6 |
| 2 ms | 0.627 | +5 |
| **4 ms** | **0.637** | **+5** |
| 8 ms | 0.641 | +6 |
| 12 ms | 0.644 | +6 |

Yani örtüşme atağı **yumuşatmıyor**, aksine kesme olmadan gelen geçişin
kendi fade-in'i atağı 118 örnek geciktirip 0.528'e düşürüyordu; 4 ms'de tepe
+5 örnekte 0.637. 4 ms'den sonra tepe yalnız %1 artıyor, buna karşılık
örtüşme pencereyi uzatmaya devam ediyor. 54000 bitişimi 4 ms'de doyuyor
(−75 dBFS); 6000 bitişimi her iki katlamada ~6 dB daha düşüyor ama 8/12 ms
gibi uzun örtüşmeler atağın daha büyük bir bölümünü iki oranın karışımına
sokar. **4 ms** bu nedenle seçildi: ölçülen dizinin dirseği ve atakta
ölçülebilir bir kayıp yok.

## Sınırlar

- Spektrum yalnız bitişim çevresinde ve sentetik malzemede ölçüldü; gerçek
  davul/vokal döngülerinde ve kulakla dinlenmedi.
- Sınırda kaynak dosyada gerçek bir süreksizlik varsa (kesme, DC atlama) bu
  yöntem onu yumuşatmaz; yalnız stretcher geçişinin ürettiği tıkı azaltır.
  Ayrıca 4 ms'lik pencerede iki oranın faz farkı hafif bir girişim bırakır.
- `fade` kullanıcı ayarı değil; çok kısa segmentlerde 1/8 kuralı gereği
  4 ms'den kısa olabilir.
- Ölçüm testi, `crossfadeSamples` parametresini yalnız bu karşılaştırma için
  kullanır; çalma yolunda tek bir varsayılan vardır.

## Doğrulama

- `warp_segment_joins_are_crossfaded_not_stepped`: aynı üç segmentte
  ±300 örnekte en büyük örnek-farkı 6000 bitişiminde 4 ms ile **0.018**
  (54000 bitişiminde daha düşük); örtüşme kapalıyken **0.041**. Sinyalin
  kendi eğimi ≈0.015.
- `warp_join_measurement_sizes_the_crossfade`: yukarıdaki tablonun
  eşikleri — her iki katlama en az 1 dB düşürür, 4 ms iki bitişimde de
  −60 dBFS'nin altında, gürültü oranı < 1.1, `-1` ile 192 örnek birebir aynı
  çıktı.
- `warp_join_crossfade_keeps_the_attack`: örtüşmesiz tepe < 0.55; 4 ms'de
  tepe > 0.60 ve +10 örnek içinde.
- m3 **202/202**, model **70/70**, `ctest` **11/11**, golden
  `d3ba07cd1e41de87` değişmedi.
- **Pencere doğrulaması yapılmadı:** kurulu Release'de kulakla dinleme ve
  gerçek sample üzerinde ölçüm yapılmadı; yukarıdaki sayılar sentetik
  malzeme ve offline render yolundandır.
