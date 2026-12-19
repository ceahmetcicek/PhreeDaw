# 0125 — Track freeze

Durum: **Kabul edildi ve uygulandı** (19 Aralık 2026).

## Bağlam

Ağır bir enstrüman (VST3 ya da PhlySynth) ve uzun bir insert zinciri olan
track, şarkı ilerledikçe CPU'yu bitirir. Kullanıcının o track'i dinlemeye
devam edip zincirini bir süre çalıştırmaması gerekir; zincir kaybolmadan
geri gelebilmelidir.

## Karar

- **Ne render edilir:** track'in enstrümanı + MIDI efektleri + insert zinciri +
  kanal şeridi (EQ/COMP), **fader'dan ve send'lerden önce**. Cihaz parametre
  şeritleri (`insert:`, `plugin:`, `sampler:`) dosyaya pişer.
- **Ne canlı kalır:** fader, pan, mute/solo, send'ler, çıkış yönlendirmesi ve
  volume/pan şeritleri. Track sidechain kaynağı olmaya devam eder (tap
  fader'dan sonra).
- **Render projesi:** `makeFreezeRenderProject` projenin bir kopyasını yapar:
  yalnız o track kalır, master'a gider, fader 0 dB / pan merkez / mute ve solo
  kapalı, send yok, volume/pan şeridi yok; master'da cihaz, şerit ve şerit
  yok, master fader 0 dB. `GainNode` 0 dB ve merkezde bit bit birdir, bu yüzden
  bu kopyanın miksi track'in fader öncesi sinyalinin kendisidir.
- **Render:** `renderFreeze` zaman çizelgesinin 0'ından son clip'e kadar, sonra
  kuyruk: sinyal 0,25 s boyunca 1e-6'nın altında kalana dek, en çok 30 s.
  Grafın gecikmesi (PDC) fazladan render edilip baştan atılır, böylece dosyanın
  i. örneği zaman çizelgesinde `start + i`'dir. Baştaki ve sondaki **tam sıfır**
  örnekler kesilir (başka hiçbir şey), `start` ilk sesli örnektir. Dosya
  `<proje> Media/Freeze/<track> freeze.wav`, motor hızında **32-bit float**:
  havuz onu örnek örnek geri okur.
- **İş parçacığı:** render kendi `juce::Thread`'inde koşar; mesaj thread'i
  durum satırında yüzdeyi gösterir ve tıklanabilir kalır. Render sürerken canlı
  player yoktur (export'taki gibi): paylaşılan rack modülleri ve sandbox
  host'ları aynı anda tek player tarafından sürülür; `rebuildArrangement`
  render bitene dek bekler. Sıradaki track'ler (çoklu seçim) birbiri ardına
  render edilir. Ses thread'inde yeni ayırma yok: render ses thread'i değil.
- **Çalma:** donmuş track'in (`Track::freeze`) dosyası havuzda çözülmüşse
  `ArrangementPlayer` enstrüman, sampler, MIDI efekti, insert, şerit ve input
  monitor kurmaz; dosya tek bir `AudioClipNode` segmenti olarak (kenar
  fade'i olmadan: `exactEdges`) doğrudan fader'a girer. Dosya bankada yoksa
  canlı zincir çalar.
- **Model:** `Track::freeze` = `std::optional<TrackFreeze { audio, start }>`;
  `audio` bir havuz kaydıdır (`AudioFile`), bu yüzden havuz senkronu, Collect
  All ve kayıp dosya bildirimi ses clip'leriyle aynı yoldan gider.
  `audioFileUseCount` freeze'i de sayar. Komut: `SetTrackFreeze` (yalnız normal
  track'ler). Freeze = `CommandGroup ("FreezeTrack", AddAudioFile +
  SetTrackFreeze)`; Unfreeze = `SetTrackFreeze (none)` (+ son kullanıcıysa
  `RemoveAudioFile`). İkisi de tek undo adımı; dosya diskte kalır, undo
  freeze'i hemen geri getirir.
- **Salt okunur:** `UndoStack::execute` ve `executeTransient`, donmuş bir
  track'in dosyasının temsil ettiği şeyi (clip'ler, notalar/pattern'ler,
  enstrüman, plugin durumu, MIDI efektleri, insert'ler, gruplar, şerit, cihaz
  şeritleri) değiştiren komutu geri alır ve kaydetmez. Ad, mikser, yönlendirme,
  CC bağları ve volume/pan şeritleri serbesttir; track'i silen ya da freeze'ini
  değiştiren komut serbesttir; örnekleme hızı değişimi her şeyi (freeze
  başlangıcı dahil) birlikte ölçeklediği için serbesttir. Reddedilen komut
  `onFrozenEdit`'i çağırır; arayüz durum satırında söyler ve editörleri modele
  geri senkronlar.
- **Tempo:** tempo değişimi donmuş track'in notalarını dosyanın altından
  kaydırırdı; reddedilir ("önce donmuş track'leri çözün").
- **Arayüz:** track başlığına sağ tık → **Freeze Track / Unfreeze Track**;
  Edit menüsünde seçili track(ler) için aynısı. Başlıkta mavi **FROZEN**
  etiketi; device view'da soğuk bir örtü ve "Unfreeze Track to edit its
  devices" satırı; INSERT ekleme ve enstrüman editörü kapalı.
- **Hata:** cihazı yüklenemeyen (plugin hatası), host'u çöken ya da yanıt
  vermeyen, dosyası yazılamayan, sessiz çıkan ya da render sürerken içeriği
  değişen track donmadan kalır ve durum satırı nedenini söyler.
- **Kayıp dosya:** proje açılırken freeze dosyası yoksa track donmadan açılır
  (undo adımı değil, `executeTransient`) ve durum satırı dosyayı ve track'i
  söyler. Dosya diskteki freeze'i saklamaya devam eder.
- **Dosya:** şema **v30**, track'te isteğe bağlı
  `"freeze": { "audio": <id>, "start": <sample> }`; yoksa donmamış. Havuzda
  olmayan bir kaydı gösteren freeze reddedilir. v1–v29 dosyalar değişmeden
  açılır.
- **Reddedilen freeze:** grup / dönüş track'i, zaten donmuş, clip'siz, ya da
  başka bir track'i dinleyen sidechain kompresörü olan track (render o track'i
  yalnız çalar).

## Doğruluk

`frozen_track_plays_its_render_bit_identically_with_pdc`: demo projede donan
track'te 300 örneklik, başka bir track'te 77 örneklik gecikmeli insert, track
fader'ı −4,5 dB, pan 0,35, master −2 dB. Donmuş miks canlı miksle **bit bit
aynı**; zincir ve enstrüman kurulmaz; undo/redo iki hâl arasında bit bit gidip
gelir.

**Bilinen fark (önceden vardı):** track'in volume/pan şeridini taşıyan
`AutomationNode` insert'lerden sonra durur ve transport'u okur; canlı zincir
şeridi zincirin kendi gecikmesi kadar **erken** uygular (300 örnek gecikmede
300 örnek). Donmuş track'te önünde gecikme yoktur, şerit zaman çizelgesine
oturur. Test bunu sabitler: donmuş miks, şeridi 300 örnek kaydırılmış canlı
miksle bit bit aynıdır. Bu, gecikmeli zincirli her track'in volume/pan
şeridinde canlı motorun bir PDC eksiğidir; freeze'in değil. Ayrı bir düzeltme
konusudur.

Denormal sınırı: fader her blokta FTZ uygular; dosya FTZ'den geçmiş sinyaldir.
Bir denormalı normal aralığa taşıyacak fader kazancında (≤ +6 dB) fark
1e-38'in altındadır.

Deterministik olmayan cihazlar (rastgele LFO fazı, serbest koşan VST3 iç
saatleri) render'dan render'a zaten farklı çalar; freeze o anki render'ı
saklar.

## Bilerek dışarıda kalanlar

- Seçili bir aralığı freeze etmek, "Flatten" (freeze'i kalıcı ses clip'ine
  çevirmek) ve donmuş track'in clip'lerini taşımak (ses dosyasıyla birlikte).
- Collect All freeze dosyalarını başka bir hedefe kopyalarken onları `Audio/`
  altına koyar (havuzun tek alt klasörü); hedefin medya klasöründe zaten
  duranlar yerinde kalır.
- Export ve stem export donmuş track'leri dosyalarından çalar. (Mixdown
  render'ı kanal şeritlerini hâlâ kurmuyor — ADR 0082'den beri böyle;
  freeze render'ı şeritleri kurar. Ayrı bir düzeltme konusu.)
