# 0026 — Track ekleme/silme ve enstrüman seçimi

Durum: **Kabul edildi** (M4, arrangement öncelikli)

## Karar

- M3 projesi artık **1–8 track** taşıyabilir (`maxProjectTracks`; iki motor
  da 8 track'e göre boyutlu). Session View ızgarası yalnız ilk 4 track'i
  gösterir (Session arka planda, ADR yok).
- **Model:** yeni `RemoveTrack` komutu; track'i clip'leriyle siler, undo'da
  track'i **eski sırasına** clip'leri, miks ve enstrümanıyla geri koyar. Bunun
  için `Project::insertTrackAt` eklendi (`addTrack` artık onun özel hâli).
- **Uygulama yardımcıları** (`SessionContent`, JUCE'siz, testli):
  - `makeAddTrack` — sona boş track; adı enstrümandan, gerekirse numaralı
    ("Bass 2"); 8'de durur.
  - `makeRemoveTrack` — `CommandGroup` "DeleteTrack": track + yalnız o
    track'in clip'lerinin kullandığı pattern'ler. Son track silinemez.
  - `makeSetTrackInstrument` — `CommandGroup` "SetInstrument". Ses track'ten
    geldiği için (ADR 0024) bu track'in başka track'lerle paylaştığı
    pattern'ler önce kopyalanır ve bu track'in clip'leri kopyaya bağlanır
    (`RemoveClip` + `AddClip`); diğer track'ler eskisi gibi çalar.
- **UI (Arrangement):** başlıkta `+ TRACK` (ilk dahili enstrümanla ekler).
  Track adına tıklamak menü açar: enstrüman seçimi (mevcut işaretli), "No
  instrument", "Delete track". Etiket ikinci satırda enstrümanı gösterir.
  Her işlem tek undo adımı; iki motor yeniden kurulur, piano roll ve başlık
  yenilenir, oturum kaydedilir.
- Palet 8 renge çıktı (`theme::trackColour (index)`).

## Bilinçli sınırlar

- Track yeniden adlandırma ve sıralama (sürükle) yok.
- Dikey kaydırma / track yüksekliği yok; 8 track + piano roll'da lane'ler
  dar kalır.
- Enstrüman listesi yalnız dört dahili sample; VST3 sıradaki adım.
- Session View 4'ten fazla track'i göstermez, 4'ten az track'te boş sütunlar
  kalır.

## Sonuçları

- Model: `RemoveTrack`, `insertTrackAt`; test: sıra/clip/miks geri yükleme.
- M3: `makeAddTrack` / `makeRemoveTrack` / `makeSetTrackInstrument`,
  `sessionProjectIsPlayable` 1–8 track kabul eder; `ArrangementView`
  `onTrackMenu`; `MainComponent` `+ TRACK`, menü, `applyTrackEdit`.
- Test: 8 track'e kadar ekleme ve iki motorun build'i, isimlendirme,
  paylaşılan pattern'in kopyalanarak yeniden enstrümanlama, silmede orphan
  pattern temizliği ve tek undo ile byte-identical dönüş, son track koruması.
