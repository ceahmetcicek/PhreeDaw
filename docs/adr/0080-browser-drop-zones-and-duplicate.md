# 0080 — Browser bırakma bölgeleri ve Duplicate'in yeri

Durum: **Kabul edildi ve uygulandı (28 Ekim).** Model/komut testleri yeşil;
Duplicate ve örnek → sampler bırakması pencerede doğrulandı. Ayrıntı
`docs/STATUS.md`.

## Sorun

Browser'dan bir WAV sürüklemenin tek bir anlamı vardı: timeline'a audio clip.
Aynı dosyayı bir track'in sampler'ına yüklemek için dosyayı **track başlığına**
bırakmak gerekiyordu (ADR 0054). Bu, "cihaza bırak" diye okunmuyordu: alt
detay şeridinin DEVICE sekmesi sampler'ı gösterirken oraya bırakma hiçbir şey
yapmıyordu, başlığa bırakma ise kazara track'i sampler'a çeviriyordu.

Ayrıca **Duplicate** çoğu zaman hiçbir şey yapmıyordu. Kopya kaynağın hemen
ardına konuyor, orada bir clip varsa `AddClip` reddediliyor ve durum satırı
"no room there" diyordu. Bir arrangement'ta clip'ler zaten uç uca durduğu için
bu, CTRL+D'nin (ve CLIP sekmesindeki DUPLICATE'in) çoğu clip'te sessiz
kalması demekti (28 Ekim'de pencerede görüldü).

## Karar

### Bırakma bölgesi neyi belirler

- **Timeline lane'i = audio clip.** Değişmedi: dosya, bırakıldığı barda bir
  audio clip olur; altındaki komşular yer verir (ADR 0051).
- **Alt detay şeridi = sampler.** Browser'dan gelen bir **ses dosyası**
  şeridin herhangi bir yerine (DEVICE kartları ya da CLIP sekmesi) bırakılınca
  seçili track'in enstrümanı `sample:<yol>` olur: `SetTrackInstrument` +
  otomatik ad (ADR 0054'teki başlığa bırakma ile aynı komut). Track adı hâlâ
  otomatikse yeni sample'ın adını alır; tek undo adımı; projeye kaydedilir ve
  dosya yolu üzerinden yeniden açılır.
- **Track başlığına bırakma korunur** (ADR 0054). Aynı sonucu verir; başlık
  "bu track'in sesi" demenin kısa yolu olarak kalır.
- Şerit, sürükleme üzerindeyken çerçevesini accent ile çizer ve hedef track'in
  adını yazar (`Drop to load <track>'s sampler · dosya.wav`). Hangi track'e
  düşeceği bırakmadan önce görünür.
- Yalnız **normal** track kabul eder; grup/return track'e bırakma durum
  satırında reddedilir. Yalnız ses uzantıları (`.wav .aif .aiff .flac .ogg
  .mp3`) kabul edilir: `.mid`/`.vst3` bir sample değildir, şerit onlara ilgi
  göstermez. Yalnız **browser** sürüklemesi: Explorer'dan OLE bırakma bu
  ADR'nin kapsamı dışında.
- Yükleme bir **enstrüman değişikliğidir**, yeni bir audio clip değil: notalar
  piano roll'dan (boş lane'e çift tık → pattern clip) ya da canlı MIDI/KEYS
  ile yazılır ve sampler onları çalar. Böylece tek clip modeli bozulmaz.

### Duplicate yerini devralır

Duplicate, kopyayı kaynağın **hemen ardına** koyar ve orada ne varsa yer verir:
`spanClearingSteps` + `makeClipCopy`, tek `CopyClip` grubu, tek undo. Bu,
sürüklemenin ve kaydın zaten uyduğu "bırakılan kazanır" kuralıdır (ADR 0051);
"boş yer yoksa hiçbir şey yapma" davranışı bırakıldı. Kopya ile bölünen
komşunun kuyruğu aynı id sayacını paylaşır, böylece id çakışması olmaz.

`makeClipCopy` komutu kendi başına hâlâ dolu yeri reddeder (ADR 0039 sözleşmesi
değişmedi); uygulama artık önce yeri boşaltıp sonra kopyayı ekliyor.

## Testler

- `a_duplicated_clip_lands_after_its_source_and_wins_the_span` (m3_unit):
  uç uca iki clip, duplicate sırası (tek id sayacı, önce temizleme, sonra
  kopya) → kopya hedefte, komşu silinmiş, tek undo eski projeyi birebir
  döndürüyor (`serialise` eşit).
- Mevcut `clip_copies_are_independent_and_need_room` komutun kendi sözleşmesini
  (dolu yer reddi, bağımsız pattern) koruyor.
- Pencere (28 Ekim): uç uca duran Snare S1 seçilip CTRL+D → durum
  `clip: duplicated`, S2'nin yerini kopya aldı; CTRL+Z ile proje birebir eski
  hâline döndü (dosya karşılaştırıldı). "MIDI" track'i seçilip
  `Factory samples → AfroHouse → AfroHouse_Clap.wav` alt detay şeridine
  sürüklendi → `sampler: AfroHouse_Clap.wav on MIDI - write notes in the piano
  roll or play KEYS`, DEVICE sekmesinde `Sampler · AfroHouse_Clap (root C3)`;
  CTRL+Z ile track adı/enstrümanı geri geldi. Aynı dosya timeline'a bırakılınca
  audio clip oldu (bölge ayrımı doğrulandı).

## Sınırlar

- Sample, ADR 0054'teki gibi **yol** olarak referanslanır; dosya taşınırsa
  track sessiz kalır ("Collect & save" yok).
- Şerit bırakması yalnız seçili track'i hedefler; kartın üzerine bırakıp "şu
  insert'e" demek gibi bir hedefleme yok.
- Notaların sample'ı gerçekten çaldığı **kulakla** doğrulanmadı; zincir
  (SetTrackInstrument → bank → sampler node) ADR 0054 testlerinin aynısıdır.
- Duplicate'in timeline'daki görsel adı `CLIP` olur: kopya bir sahne yuvasında
  değildir (`launch.scene = -1`), ad kuralı böyle (ADR 0016/0039).
