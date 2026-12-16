# 0024 — Şema v6: pattern'ler model verisi, track enstrümanı, piano roll

Durum: **Kabul edildi** (M4, arrangement odaklı yeniden önceliklendirme)

## Bağlam

Kullanıcı önceliği değişti (Ekim 2026): Session View arka plana alındı; önemli
olan arrangement/timeline, MIDI nota yazmak, VST3 ve dosya/plugin
sürükle-bırak. Nota yazmanın önünde iki engel vardı:

1. Notalar proje verisi değildi. M3, `.phd`'ye yalnız clip'leri yazıyor,
   notaları açılışta deterministik demo bankasından (`ContentBank`) yeniden
   üretiyordu. Düzenlenen bir nota kaydedilemezdi.
2. `ContentRef` enstrümanı ve notaları birlikte taşıyordu; bir clip'in sesi
   track'ten değil içerikten geliyordu. Bu, track'ler arası taşımayı ve
   ileride track başına VST3 enstrümanını engelliyordu.

## Karar

- **`model::Pattern { id, lengthBeats, notes }`** ve
  **`model::Note { beat, length, pitch, velocity }`** proje verisidir
  (`model/include/phree/model/Pattern.h`). Clip'ler pattern'e
  `ContentRef { Pattern, id }` ile bağlanır (ikinci clip tipi yok, kural 5).
  Pozisyonlar **beat** cinsindendir (tempo değişince notalar yerinde kalır).
  `length` gate süresidir; dahili one-shot sampler yok sayar, plugin
  enstrümanları note-off için kullanacak.
- Notalar kanonik sırada tutulur (beat, pitch, length, velocity); aynı proje
  her zaman aynı byte'lara serialise olur.
- **`Track::instrument`**: şimdilik dahili enstrüman anahtarı (`kick`,
  `snare`, `hat`, `bass`); boş = enstrüman yok (sessiz). Ses track'ten gelir,
  pattern yalnız nota taşır. VST3 geldiğinde bu alan genişletilecek.
- **Komutlar** (kural 6): `AddPattern`, `RemovePattern` (kullanımdaysa
  reddedilir), `SetPattern` (bir piano roll jesti = bir komut, tam pattern
  değiştirilir), `SetTrackInstrument`, ve genel **`CommandGroup`**
  (birden çok komut tek undo adımı, hata olursa tam geri alma; örn.
  "yeni pattern + yeni clip" = `NewClip`).
- **Şema v6:** track'te zorunlu `instrument` string'i, kökte zorunlu
  `patterns` dizisi. Notalar kompakt `[beat, length, pitch, velocity]`
  dizileri olarak yazılır. v1–v5 dosyaları pattern'siz ve enstrümansız açılır.
  Model, clip'in referans verdiği pattern'in var olmasını **zorunlu kılmaz**:
  v6 öncesi dosyalar eski bank id'lerine işaret eder; çözümleme uygulamanın
  işidir.
- **Motorlar değişmedi.** `ArrangementPlayer` ve `ClipLauncher` hâlâ
  `m1::ContentBank` okuyor; M3 bu bankı her motor yeniden kurulumundan önce
  modelden türetir (`contentFromProject`: pattern notaları + clip'in
  track'inin enstrümanı). Bir pattern farklı enstrümanlı track'lerde
  kullanılırsa türetme hata verir (bir bank girdisi tek sample taşır).
- **Eski M3 dosyaları** (`upgradeLegacyDemo`): yüklenirken enstrümansız ilk
  dört track demo enstrümanını, demo içerik id'sine işaret eden pattern'siz
  clip'ler o demo pattern'ini alır (komutlarla, atılan bir geçmişte). İlk
  kayıtta dosya v6 olur.
- **M2 çakışması:** M2 kendi pattern bankasını kök JSON'a `"patterns"`
  string'i olarak gömüyordu (ADR 0008). v6'da bu ad modelin. M2 artık
  `"m2Patterns"` yazar; eski dosyalardaki string `"patterns"` okunmaya devam
  eder.
- **Piano roll (M3, Arrangement View):** clip'e çift tık → timeline'ın altında
  editör açılır. Boş hücreye tık nota ekler (ızgaraya aşağı snap, son
  kullanılan uzunluk), sürükleme taşır (zaman + pitch), sağ kenarı sürüklemek
  uzunluğu değiştirir, sağ tık veya `DELETE` siler, tekerlek pitch kaydırır,
  başlıkta ızgara (1/4–1/32), pattern uzunluğu (bar ±) ve kapatma (`ESC`)
  vardır. Editör pattern'in bir **kopyasını** düzenler; jest bitince
  `SetPattern` uygulanır, iki motor yeniden kurulur, oturum kaydedilir.
  Arrangement çalarken clip içindeyse playhead editörde görünür.
- Boş lane'e çift tıkla oluşturulan clip artık **kendi boş pattern'ini** alır
  (`NewClip` = `AddPattern` + `AddClip`) ve doğrudan piano roll'da açılır;
  böylece yeni clip'e nota yazmak başka clip'i değiştirmez. Session take'leri
  ve session slot'ları kaynak pattern'i paylaşır (FL tarzı bağlı clip);
  editör başlığı "SHARED BY N CLIPS" der.

## Bilinçli sınırlar

- Paylaşılan pattern'i ayırma ("make unique") yok.
- Çoklu seçim, kopyala/yapıştır, velocity düzenleme, nota önizleme sesi,
  yatay zoom/kaydırma yok (editör pattern'i genişliğe sığdırır; uzun
  pattern'lerde notalar daralır).
- Pattern uzunluğu yalnız bar katlarıyla değişir (1–64 bar); kısaltmak
  sondaki notaları siler (undo geri getirir).
- Dahili sampler note-off kullanmaz; `length` yalnız saklanır ve çizilir.
- Track enstrümanı UI'dan değiştirilemez (komut var, UI yok).
- Her nota düzenlemesi motoru yeniden kurar; çalarken kısa bir kesinti
  olabilir (ADR 0014'teki edit yolu ile aynı).

## Sonuçları

- Model: `Pattern.h/.cpp`, `Project` (pattern deposu, `instrument`),
  `Commands` (dört komut + `CommandGroup`), `Persistence` (v6). Testler:
  v6 round-trip, v5'in açılması, geçersiz nota/pattern reddi, komutların
  undo/redo'su, `CommandGroup` geri alması.
- M3: `SessionContent` (`InstrumentBank`, `contentFromProject`,
  `upgradeLegacyDemo`, `nextPatternId`), `PatternEdit.*` (JUCE'siz düzenleme
  kuralları), `PianoRoll.*`, `MainComponent` (türetilmiş bank, undo
  snapshot'ında pattern/enstrüman, `NewClip`, editör paneli).
- M2: `"m2Patterns"` alanı ve eski alanın okunması.
- Golden render değişmedi (M1 yolu etkilenmedi).
