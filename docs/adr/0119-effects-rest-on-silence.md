# 0119 — Sessizlikte duran efektler

Durum: **Kabul edildi** (5 Kasım 2026, sahip: "deviceler dışında da yap optimizasyonu.
kanal ve efektler sınırsız değil mi")

## Sorun

Kanal ve insert sayısı sınırsız (ADR 0097), ama her stok efekt girişi sessizken de
her blokta çalışıyordu. Kuyruğu bitmiş bir efektin 512 örneklik blok başına maliyeti:
Convolve 158 µs, Drive 113, Phaser 99, Reverb 85, Flanger 67, Chorus 64, Multiband 32,
Delay 15, Eq3 11 µs. 64 kanalın her birinde Eq3 → Comp → Chorus → Delay → Reverb
zinciri olunca, 4'ü çalarken blok 12,9 ms sürüyordu (bütçe 10,67 ms).

## Karar

- `phly::core::Module` iki sanal fonksiyon kazanır:
  - `atRest()`: daha fazla sessizlik işlemek yalnızca sıfır üretir ve
    `skipSilence()`'ın ilerlettiği dışında hiçbir durumu değiştirmez. Varsayılan
    `false`, yani modül hiç durmaz.
  - `skipSilence (numChannels, numSamples)`: sessiz bir bloğu işlemek yerine, işlemenin
    ilerleteceği saatleri (yazma konumları, LFO fazları) **aynı adımlarla** ilerletir.
- `PhlyModuleNode` girişi tamamen sıfır olan bir bloktan sonra, çıkış da sıfırsa
  modüle `atRest()` diye sorar (iki katına çıkan aralıklarla, en çok 64 blokta bir:
  soru hatları tarar). Evet derse o bloğun parametrelerini saklar ve girişi sessiz
  kaldığı, parametreleri değişmediği sürece `process()` yerine `skipSilence()` çağırır.
  Buffer zaten modülün vereceği sessizliği taşır. Ses gelince ya da bir parametre
  (otomasyon, PhlyMotion ofseti) değişince aynı blokta uyanır.
- Ölçüt **çıkışın aynı kalması**: duran ve hiç durmayan iki kopya örnek örnek aynı
  çıkışı vermeli. Karar modülün kendi durumunu okuyarak verilir: kuyruk FTZ ile tam
  sıfıra inene kadar modül çalışır. Okunamayan tek durum JUCE'un oversampler'ıdır; onun
  için aşağıdaki sayım kullanılır.

## Kapsam

Duranlar: Chorus, Comp, Delay, Drive, Eq3, Eq8, Flanger, Multiband, Phaser, Reverb,
Tape. Durmayanlardan Convolve dışındakiler boştayken zaten ucuzdur (2–9 µs).

**Filter durmaz.** Durum değişkenli filtresi sıfıra kırpılmıyor ve sesten sonra FTZ
altında 1e-38 civarında takılıyor (testte hiçbir ayarda durmadı). Bunu düzeltmek
çıkışı değiştirir; 9 µs için yapılmadı.

**Comp'un** azaltması sıfıra kendiliğinden, FTZ ile iner: 150 ms release ve birkaç
dB azaltmada bu yaklaşık 13 s sürer. Sessiz kalan kanalda durur, kısa aralarda durmaz.

**Convolve durmaz.** JUCE'un konvolüsyon motoru blok içi konumunu (`inputDataPos`,
kuyruk motorunun bölümü) özel tutar. Atlanan örneklerde bu sayaç ilerlemez, uyanınca
FFT çerçevesi sinyale göre başka yere düşer: sonuç matematiksel olarak aynı, bitleri
farklı olur.

**Drive ve Tape'in oversampler'ı** JUCE'undur ve okunamaz. Ama konum sayacı yoktur;
allpass durumları sıfır girişte her örnekte 1'den küçük bir katsayıyla küçülür ve JUCE
her blok sonunda 1e-8'in altını sıfıra çeker. Modül, her iki aşamanın girişinin en az
bir saniye sessiz kaldığını kendisi sayar (Drive'da aşağı örnekleme girişi, modülün DC
ve ton filtrelerinin kuyruğunu taşıdığı için ayrıca sayılır).

## Bilerek değişen çıkış

Drive ve Tape'in ton filtresi `low += k * (x - low)` biçimindedir. `k * low` en küçük
float'ın altına düşünce FTZ adımı siler ve durum 1e-38 civarında **sonsuza kadar**
kalır: efektin ve arkasındaki her şeyin çıkışı bir daha tam sıfır olmaz (ölçüldü:
2,5e-38). Bu kırıntı artık blok sonunda 1e-30'un (yaklaşık −600 dBFS) altındaysa
sıfırlanır. Değişen tek şey, sesten sonraki sessizliğin kırıntı yerine sıfır olması.
Golden hash `b15e37645ee81929` ve efekt kimlik hash'leri değişmedi.

## Doğrulama

`resting_effects_match_their_continuous_render` (`apps/m3/tests/effects_rest.cpp`):
19 stok tipin her biri; varsayılan, kısa kuyruklu ayar ve üç fabrika preset'i. Ses,
sessizlikte bir parametrenin değişip geri gelmesi, ses, sessizlik, ses; 1–512 örnek
arası tek sayılı bloklar. Bir kopya düğümden (durabilir), ikizi doğrudan işlenir; her
örnek eşit olmalı, duran on bir tip en az bir kez durmalı, diğerleri hiç durmamalı.

## Sonuç

`phree_bench --only Mixer` (4 kanal çalıyor, diğerleri bir saniye çalıp susmuş; zincir
Eq3 → Comp → Chorus → Delay → Reverb): 64 kanal 13,3 → 1,27 ms; 128 kanal 27 → 1,9–2,1 ms.
Boşta kalan bir efekt artık blok başına 1,4–3,9 µs tutar (sessizlik denetimi ve
parametre karşılaştırması; Chorus, Flanger ve Phaser LFO'larını da adımlar).
