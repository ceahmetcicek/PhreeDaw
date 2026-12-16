# 0051 — Timeline: her yere seek, bırakınca üstüne yaz

Durum: **Kabul edildi** (kullanıcı: "timeline da bir yer niye seçilmiyor ve
midiler üst üste gelince niye blocked oluyor. düzeltelim onları." → sorulan iki
soruda da önerilen seçenek: "her yere tıklansın, çalma oradan başlasın" ve
"Ableton gibi: sürüklenen klip altta kalanı kırpsın/bölsün").

## Sorun

1. **Seek içerik sonuna kenetliydi.** `ArrangementPlayer::seekLimit()`
   `lengthSamples_` (son klipin bitişi) döndürüyordu; 4 barlık projede 5. bardan
   sağa tıklamak playhead'i 5. bara geri çekiyordu. Zaman çizgisinin boş kuyruğu
   tıklanamıyor, oraya klip bırakma niyeti de boşa gidiyordu.
2. **Aynı track'te çakışma reddediliyordu.** `Project` invariantı gereği
   (bkz. `Project.h` §2) `SetPlacement` komşusuyla çakışan bir yerleşimi
   reddediyor, UI de "edit blocked (clip would overlap)" yazıyordu. Bir klibi
   komşusunun üstüne sürüklemek DAW'larda normal bir düzenleme; burada hiçbir
   şey olmuyordu.

## Karar

### 1. Playhead her yere gider

- `requestSeek`/`applySeek` yalnız alt sınırı (0) uygular; üst sınır yok.
  `seekLimit()` kaldırıldı.
- **Çalma oradan başlar.** Play'e basıldığında playhead içeriğin *ötesinde* ise
  transport "freewheel" moduna girer (`freewheel_`): sona gelince durmaz,
  kullanıcı Stop'a basana kadar ilerler. Sebep: kullanıcı bir yeri tıkladıysa
  oradan duymak ister; playhead'i sessizce 0'a sarmak tıklamayı yalanlar.
- Playhead tam içerik sonundaysa eski davranış korunur: baştan çalar
  (`position >= playEnd` → `applySeek(0)`).
- Seek, freewheel'i temizler: içeriğin içine dönüldüğünde düzenleme yine kendi
  sonunda durur.
- UI'daki ikinci rewind kaldırıldı (`MainComponent::setPlaying` playhead'i
  `lengthSamples` ile karşılaştırıp 0'a çekiyordu). Karar artık tek yerde:
  motorda.

### 2. Bırakılan klip kazanır (üstüne yazar)

Yeni komut üreticisi `makePlacementReplacing(project, clipId, track, placement)`
(`SessionContent`), tek `CommandGroup` ("PlaceClip"):

1. Hedef track'te yeni aralıkla kesişen her klip için:
   - tamamen kapsanıyorsa → `RemoveClip`,
   - başı kalıyorsa → `SetPlacement` (kısalt) + gerekirse `SetClipMix` (fade
     yeni uzunluğa sığsın),
   - kuyruğu kalıyorsa → `SetPlacement` (start = aralık sonu, `offset` içerik
     yerinde kalsın diye kaydırılır),
   - ortadan kapsanıyorsa → **bölünür**: sol parça id'yi korur, sağ parça yeni
     id ile `AddClip`.
2. En son klibin kendisi yerleştirilir: aynı track'te `SetPlacement`, başka
   track'e geçiyorsa `makeMoveClipToTrack` (enstrüman/pattern kopyası ve session
   slot kuralları orada).

`Project`'in **çakışma yok** invariantı kaldırılmadı: komut, yerleştirmeden
*önce* yer açtığı için invariant hiç bozulmuyor. Eski komutlar (`SetPlacement`,
`MoveClip`, `AddClip`) katı kalıyor; reddetme davranışı programatik yollar ve
persistence doğrulaması için aynı.

UI: `applyArrangementEdit` (aynı track) ve `moveClipToTrack` (lane geçişi) bu
üreticiyi kullanır.

**Sürükleme önizlemesi kesimi gösterir.** Hangi komşunun ne kadarını
kaybedeceğini `clipsCutByPlacement` söyler; `makePlacementReplacing` de aynı
fonksiyonu dolaştığı için önizleme ile bırakma sonucu ayrışamaz. Sürüklerken
altta kalacak aralık karartılır (tamamen silinecek klip daha koyu, sadece kenarı
kırpılacak klip daha açık) ve yeni kesim kenarına kesikli çizgi konur.

**İçe aktarma da aynı kuralı izler.** Dosya bırakma (Explorer ya da tarayıcı)
ve MIDI içe aktarma hâlâ `canPlace` ile reddediyordu: dolu bir bar'a `.wav` /
`.mid` bırakmak "no room at that bar" yazıyor, hiçbir şey olmuyordu. Temizleme
adımları `spanClearingSteps` olarak `makePlacementReplacing`'ten çıkarıldı;
içe aktarma da önce yeri açar, sonra dosyayı ekler — tek undo (`ImportAudio` /
`ImportMidi`). Yeni içerik için `placed` = 0'dır: track'te hiçbir klip muaf
tutulmaz.

## Sonuçlar

- Zaman çizgisinin boş kuyruğu tıklanabilir, oraya klip bırakılabilir.
- Üst üste sürükleme veri kaybı değil, tek undo adımlık kırpma/bölme üretir.
- Sürüklenen klip *komşusunun içine* bırakılırsa komşu ikiye bölünür (Ableton
  davranışı).
- Kırpılan komşunun fade'leri yeni kenara çekilir (bir sonraki yüklemede
  doğrulamadan geçmesi için); gain ve diğer alanları korunur.

## Doğrulama

- `placing_a_clip_clears_what_it_lands_on` (kırpma + bölme + undo),
- `placing_a_clip_on_another_track_clears_that_lane` (lane geçişi + undo),
- `an_imported_clip_lands_the_way_a_dropped_one_does` (içe aktarma dolu lane'e
  iner, komşuyu kırpar, tek undo ile geri gelir),
- `seek_past_the_end_lands_there_and_play_starts_from_it` (seek, freewheel,
  içeriğe dönünce sona gelince durma),
- `what_a_drop_cuts_is_reported_before_it_happens` (komşunun kaybettiği aralık,
  tamamen silinecek klip, sürüklenen klibin kendini kesmemesi),
- pencerede: boş lane'e tık → `BAR 011`, `BAR 008`; Play → `BAR 009` (0'a
  sarmıyor); Stop.
- pencerede sürükleme: S1'i S2'nin sonu ile S3'ün başına bırakırken önizleme
  S2'nin kuyruğunu ve S3'ün başını kararttı; bırakınca S2 kısalıp S3'ün kuyruğu
  kaldı, yani önizleme ile sonuç birebir aynı.
