# 0084 — Sample dilimleme: transient algılama, işaretçiler ve tek undo'lu bölme

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Algılama, dilim planı, komut
zinciri ve undo başsız testlerle doğrulandı (`phree_m3_tests` 146/146).
Birleştirmeden sonra kurulu Release'de pencerede doğrulandı: Slice açıldı,
Detect 62 işaret, Split 63 clip, tek undo (HANDOFF §73).

## Sorun

Bir audio clip'i davul vuruşlarından veya kullanıcının seçtiği noktalardan
bölmek için yalnız CTRL+E vardı: playhead'i tek tek taşıyıp bölmek gerekiyordu.
Checklist 3.3 "Sample dilimleme (slice) (transient veya manuel)" istiyor.
Yeni bir clip türü eklemek yasak (AGENTS kural 5); bölme zaten
`makeClipSplit` ile tek clip modeli üzerinden yapılıyor.

## Karar

### Model değişmez

Yeni clip türü, yeni model alanı ve şema sürümü **yok**. Dilimleme, mevcut
`Clip` üzerinde bir dizi `makeClipSplit`tir:

- Sol parça özgün kimliği, fade-in'i ve session slotunu korur.
- Sağ parça yeni kimlik alır; içerik `Placement::offset` ile devam eder.
- İç kenarların fade'leri sıfırlanır, dış fade'ler kenarda kalır.
- Parçaların birleşimi özgün placement'ı tam kaplar: başlangıçlar bitişik,
  uzunluklar toplamı `length`, offset'ler içerikte kesintisiz.

Dilim işaretçileri **view state**'tir: proje dosyasına yazılmaz, undo'ya
girmez. Clip değişince veya render edilmiş içerik uzunluğu değişince (warp
aç/kapa) temizlenir; uygulamadan sonra da temizlenir.

### `SliceEdit` — saf, UI'sız

`apps/m3/src/SliceEdit.h/.cpp`, `phree_m3_core` içinde, JUCE'siz:

```
detectTransients (mono, numSamples, sampleRate, sensitivity) -> vector<int64>
planSlices (clipStart, clipOffset, clipLength, markers)      -> vector<SliceSegment>
SliceSegment { start, length, offset }
```

**Algılama.** Mono mixdown üzerinde 1 ms'lik enerji çerçeveleri; işaret,
pozitif enerji farkının (flux) yerel maksimumu ve eşiği aşmasıdır:

- Hassasiyet 0..1 eşiği ölçekler: `peakFlux * (0.05 + 0.45 * (1 - sensitivity))`.
  Yüksek hassasiyet daha sessiz vuruşları bulur.
- Bir çerçeve -80 dBFS'in altındaysa sessizliktir ve asla işaret olmaz.
- İşaretler en az 1 ms aralıklıdır (bir çerçeve); saldırı rampasının her
  çerçevesi değil, flux'un yerel tepesi işaretlenir.
- 1 s sessizlik zarfı sıfırlar; uzun aradan sonraki ilk vuruş, önceki seviye
  ne olursa olsun tam adım sayılır.
- Çerçeve konumu döndürülür; 1 kHz örneklemede 1 ms çözünürlük yeterlidir.

**Plan.** İşaretçiler sıralanır, tekrarlar atılır. `(offset, offset + length)`
aralığının dışındaki işaretçiler — tam kenarlar dahil — yok sayılır: orada
bölmek sıfır uzunluklu clip üretirdi. Geçerli işaret yoksa plan **boştur**;
"tek parçalı plan" değildir, böylece boş plan komut üretmez.

### Komut ve undo

`SessionContent`'e `makeClipSlice (project, clipId, points, firstNewId)`
eklendi. İki tasarım noktası:

1. **Sağdan sola.** Her bölmede sol parça özgün kimliği korur; sağdan sola
   gidince kalan tüm erken noktalar hâlâ o parçanın içindedir. Soldan sağa
   gitmek, ilk kesimden sonra clip'in geri kalanını yeni bir kimliğe taşır ve
   ikinci nokta artık o kimlikte aranmalıdır.
2. **Kopya üzerinde inşa.** `makeClipSplit` projenin o anki hâlini okur.
   Komutlar gerçek projeye ancak grup çalışırken uygulanacağı için her bölme
   `Project` kopyasına sırayla uygulanır; `SetPlacement` eski değerini
   `apply()` içinde yakaladığından kopyada çalıştırmak gerçek projenin undo
   değerini kaybetmez.

Sonuç tek `CommandGroup ("SliceClip")`'tir: tek undo, tek redo. Boş plan,
clip dışı nokta, dolu kimlik veya reddedilen bölme komut üretmez; proje ve
undo geçmişi değişmez.

### Arayüz

Sample editor'ün ikinci satırı (ADR 0046'nın penceresinde):

- **Slice** (aç/kapa): waveform'a tıklamak işaret ekler/kaldırır. Yalnız clip
  placement'ı içinde çalışır; 3 piksel yakınındaki işareti siler.
- **Detect** + **Sens** kaydırıcısı: algılanan transient'leri işaret olarak
  gösterir. Algılama `MainComponent`'te yapılır çünkü çözülmüş buffer orada
  (`AudioPool::bank` / `warpBank`); editor yalnız peak özetini taşır.
- **Split**: işaretleri tek undo'lu bölmeye gönderir.
- İşaret sayısı satırda görünür (`3 markers` / `no markers`).

İşaretler waveform üzerinde dikey çizgi ve küçük tutamaçla çizilir; zoom ve
kaydırmada içerik örneklerine bağlı kaldıkları için doğru yerde dururlar.

### Sınırlar ve bilinçli kararlar

- **Loop açıkken dilimleme reddedilir** ("slice: turn the loop off first").
  Her parça loop bölgesini devralır ve kendi placement'ı içinde tekrar eder;
  bu, "sesi bölmek" değildir. Kullanıcı önce loop'u kapatır.
- **Yeni kenarlarda 32 örneklik anti-click fade** vardır (`AudioClipNode`'un
  her segment kenarına uyguladığı fade). Bu yüzden dilimlenmiş render, dikiş
  noktalarının ±32 örneğinde özgün render'dan farklıdır; dışında
  **örnek-birebir aynıdır**. Test bunu bu şekilde doğrular; duyulabilir bir
  kayıp yoktur (48 kHz'de 0.67 ms).
- **İşaretçiler kalıcı değil.** Proje kapanınca kaybolur; bu bilinçli bir
  view-state kararıdır. Kalıcı olması istenirse şema sürümü ve yeni bir
  model alanı gerekir.
- **Otomatik dilimleme yok.** Bir dosya sürüklenince kendiliğinden
  bölünmez; kullanıcı Detect/Split'e basar.
- **Yalnız hassasiyet ayarı var.** Minimum aralık (1 ms) ve eşik formülü
  sabittir; ADR'deki değerler değişirse testler güncellenir.
- **Session slotu:** sağ parçalar `launch.scene = -1` alır (mevcut CTRL+E
  davranışı). Sol parça sahnede kalır.
- **Take listesi:** bölme mevcut `makeClipSplit`'i kullandığı için take
  listesi her parçaya kopyalanır; bu, ADR 0077'nin bölme davranışıdır,
  dilimlemeye özel yeni bir kural değildir.

## Testler

`phree_m3_tests` (m3_unit, 146/146):

- `transient_detector_finds_known_onsets` — 2 s mono: düşük gürültü + 0.3 /
  0.7 / 1.1 s'de üç darbe → tam üç onset, her biri ±2 ms içinde. Daha yüksek
  hassasiyet daha az işaret üretmez.
- `slice_plan_maps_content_markers_to_offsets` — bilinen start/offset/length
  ve iki işaret → üç parça; başlangıçlar bitişik, uzunluklar toplamı clip
  uzunluğu, offset'ler içerikte kesintisiz.
- `slice_plan_ignores_out_of_range_and_duplicate_markers` — tam kenarlar,
  dışarıdakiler ve tekrarlar yok sayılır; boş plan boştur.
- `slice_is_one_undo_and_preserves_audio` — 5000 örneklik clip üçe bölünür;
  undo derinliği +1; undo sonrası `serialise` bayt-birebir eski hâl; render
  dikişlerin ±32 örneği dışında örnek-birebir aynı.
- `slice_with_no_markers_is_a_no_op` — boş/kenar noktaları komut üretmez,
  proje ve undo değişmez.

Golden render: `d3ba07cd1e41de87` değişmedi (`m1_golden`).

## Pencere doğrulaması

Bu turda **yapılmadı**. `phree_m3` uygulama hedefi kurulu kopyayı ezen
POST_BUILD adımı olmadan derlendi ve bağlandı (kaynaklar + link temiz), ancak
pencere açılmadı. İlk fırsatta: bir audio clip seç → CLIP sekmesi → Slice
modunda iki işaret koy → Split → üç clip ve tek undo; Detect + Sens ile
otomatik işaretler; loop açıkken red mesajı.
