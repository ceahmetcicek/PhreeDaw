# 0099 — Gürültü temizleme ve tıklama onarımı

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Clip menüsündeki Normalize ve
Reverse'in yanına, sample editörüne iki çevrimdışı onarım geldi: **Denoise**
(seçili aralığı gürültü profili olarak kullanır) ve **Declick** (kısa, izole
tıklamaları onarır). İkisi de clip'in çaldığı buffer'ı yeni bir 32-bit float WAV
olarak yazar ve clip'i tek undo adımında o dosyaya çevirir.

## Sorun

Checklist'in “Gürültü temizleme / ses onarımı” maddesi boştu. Sample editörü
kesme, loop, warp, dilimleme ve MIDI'ye dönüştürme yapıyordu; kayıttan gelen
sabit hiss, hum veya plak/kayıt tıklamalarını temizlemenin yolu yoktu. Mevcut
`Gate` cihazı canlı bir kapıdır: sinyali kapatır, gürültü profilini öğrenmez ve
clip'in içeriğini onarmaz.

## Karar

### Denoise — seçili aralık gürültü profili

- Kullanıcı dalga formunda **yalnız gürültü** içeren bir aralık seçer; Denoise o
  aralığı profilin kaynağı olarak kullanır. Seçim en az **20 ms** ve en az bir
  analiz penceresi (1024 örnek) olmalıdır; 48 kHz'de yaklaşık 21 ms, 44.1 kHz'de
  yaklaşık 23 ms eder. Daha kısası reddedilir.
- Analiz: 1024 örnek Hann penceresi, 256 örnek hop (%75 örtüşme), kayan FFT.
  Profil, seçimdeki her çerçevenin genlik spektrumunun ortalamasıdır; ardından
  üç komşulu hafif bir frekans yumuşatması uygulanır.
- Her çerçevede bant başına `gain = max(0.02, (mag - noise) / mag)` hesaplanır;
  kazançlar üç bant üzerinden yumuşatılır, iki yan bant simetrik güncellenir.
  Taban kazanç −34 dB kadardır; tamamen sıfır kazanç, müzikal gürültüyü
  artıracağı için kullanılmaz.
- Sentez Hann penceresiyle overlap-add'dir; her örneğe `Σ w²` bölünür. Böylece
  buffer'ın uzunluğu ve genliği korunur.
- Stereo dosyada iki kanal ayrı ayrı işlenir; her kanalın kendi profil
  ortalaması vardır. Mono dosyada `right` boş kalır ve dosya mono yazılır.

### Declick — izole tıklamalar

- Her örnek için 5 örneklik medyan kestirimi ile gerçek örnek arasındaki fark
  (artık) hesaplanır. Eşik, seçimdeki ortalama mutlak artığın sekiz katı ile
  0.02'nin büyüğüdür.
- Eşiği aşan **1–4 örneklik** bitişik gruplar onarılır. Daha uzun gruplar
  gerçek transient (vuruş, konsonant) kabul edilir ve dokunulmaz.
- Kısa bir grubun iki dış komşusu birbirinden grubun tepe artığının %10'undan
  fazla farklıysa o da transient kenarıdır; onarılmaz. Böylece bir davul atağının
  ilk örneği yuvarlanmaz.
- Onarım, grubun iki yanındaki iyi örnekler arasında doğrusal doldurmadır.
  Grubun dışındaki hiçbir örneğe dokunulmaz.

### Dosya ve undo

- Sample editörüne yeni bir **Cleanup** satırı eklendi: `Denoise` ve `Declick`.
  Seçim varken Denoise etkin; Declick seçim varsa yalnız seçimi, yoksa tüm
  clip'i işler. Satırdaki etiket seçimin süresini “Noise print 0,25 s” olarak
  gösterir.
- Onarım her zaman **yeni bir dosya** yazar: kaynak dosyanın yanında
  `<ad> (denoised).wav` veya `<ad> (declicked).wav`; klasör yazılamıyorsa
  `Documents\PhreeDaw Recordings` ve geçici klasör denenir. Aynı ad varsa
  numaralı yeni ad alınır; önceki onarımın dosyası ezilmez.
- Dosya 32-bit float WAV'dır ve engine örnekleme oranındadır. Clip'in kimliği,
  yeri, loop'u ve fade'leri değişmez; yalnız `content.id` yeni pool girdisine
  döner.
- Warp açıksa yazılan buffer **render edilmiş** içeriktir. Clip'in warp'ı aynı
  komut grubunda kapatılır ve çapaları temizlenir; aksi hâlde yeni dosya bir kez
  daha gerilirdi. Yerleşim/loop/fade zaten render edilmiş içerik uzayında
  olduğu için yeniden ölçeklenmez.
- Tek `CommandGroup`: `AddAudioFile` → `SetClipContent` → (gerekiyorsa)
  `SetClipWarp`. Tek undo dosya referansını, warp'ı ve pool girdisini geri
  alır. Dosya diskte kalır; aynı içerik başka bir clip tarafından kullanılıyorsa
  etkilenmez.

## Sınırlar

- Denoise durağan gürültü içindir: profil seçim boyunca değişmeyen bir hiss/hum
  varsayar. Zamanla değişen gürültü, konuşma veya enstrüman artıkları tam
  temizlenmez. Güçlü ayarda spektral çıkarmanın bilinen “müzikal gürültü”
  artefaktı kalabilir; taban kazanç bunu sınırlar ama yok etmez.
- Tek profil vardır; birden çok gürültü bölgesinden öğrenme, adaptif izleme ve
  gerçek zamanlı önizleme yoktur. “Amount” kullanıcı ayarı yoktur (DSP 1.0 ile
  çağrılır).
- `Declick` yalnız 1–4 örneklik izole tıklar içindir; daha uzun çatlaklar,
  dropout'lar ve patlamalar onarılmaz. Komşu farkı kuralı çok yüksek frekanslı
  malzemedeki bazı gerçek tıklamaları da transient sayıp bırakabilir.
- De-hum, de-esser,clip/restoration, gürültü profili kaydetme, A/B önizleme ve
  toplu dosya işleme yoktur.
- İşlem message thread'inde ve bellekteki tüm buffer üzerinde çalışır; uzun
  dosyada kısa bir donma olabilir. Audio thread'e yeni iş, kilit veya ayırma
  eklenmez.

## Doğrulama

- `audio_repair_denoise_removes_the_print_and_keeps_the_tone`: 96.000 örnek
  (2 s, 48 kHz), ilk 0,25 s gürültü profili, 0,5–1,5 s arası 440 Hz / 0.3 ton.
  Profil bölgesinin RMS'i en az **6 dB** düşüyor; ton RMS'i **±2 dB** içinde
  kalıyor; tüm örnekler sonlu.
- `audio_repair_denoise_refuses_a_short_print`: 200 örneklik seçim reddediliyor
  ve buffer hiç değişmiyor.
- `audio_repair_declick_rebuilds_isolated_spikes`: 220 Hz sinüs üzerine dört
  ayrı +0.8 tık; dört koşu da onarılıyor, tık örnekleri beklenen sinüse
  **0.08** içinde dönüyor.
- `audio_repair_declick_leaves_a_clean_sine_alone`: temiz sinüste **0** koşu,
  buffer birebir aynı.
- `audio_repair_declick_keeps_a_real_transient`: 60 örneklik 900 Hz burst'un
  hiçbir örneği onarılmıyor.
- `clip_content_can_be_repointed_and_undone`: yeni `SetClipContent` komutu
  bilinmeyen clip'i ve sıfır id'yi reddediyor; bir undo eski içeriği, redo yeni
  içeriği getiriyor.
- `ctest` **11/11**, model **71/71**, m3 **210/210**; golden
  `d3ba07cd1e41de87` değişmedi.
- **Pencere doğrulaması yapılmadı.** Bu turda kullanıcı bilgisayarı kullandığı
  için düğmeler, dosya yazımı ve undo yalnız derleme ve başsız testlerle
  doğrulandı. Özellikle `Denoise`/`Declick` düğmelerinin yerleşimi ve gerçek bir
  WAV üzerinde durum satırı henüz pencerede görülmedi.
