# 0023 — Session → Arrangement kaydı (jam capture)

Durum: **Kaldırıldı** (ADR 0110, 31 Ekim 2026). Tarihsel kayıt.

## Karar

- Session View'da `ARR REC` düğmesi (veya `R`) kaydı **arm** eder. Arm
  açıkken her transport koşusu (PLAY → STOP ALL) **bir take**'tir; take,
  arrangement'a sıradan clip'ler olarak yazılır. İkinci bir clip tipi yoktur:
  take clip'leri `launch.scene = -1` olan aynı `model::Clip`'tir.
- **Yakalama audio thread'de, karar message thread'de.** `ClipLauncher`
  sabit boyutlu (1024) audio→UI SPSC ring'e üç olay yazar:
  - `Start(track, scene, beat)` — slot sesi bu beat'te başladı (önceki
    clip'i örtük olarak kapatır),
  - `End(track, beat)` — track sustu (stop, follow `Stop`, transport stop),
  - `TakeEnd(beat)` — take bitti; tüm End'ler bundan önce gelir.
  Olaylar yalnız arm açıkken yazılır; ring doluysa audio thread bloklamaz,
  overflow bayrağı kalkar ve UI o take'i atar. Allocation, kilit, I/O yoktur
  (AGENTS.md kural 1–2).
- **Zaman beat cinsinden.** Launcher canlı tempo değişiminde beat↔sample
  anchor'ını yeniden kurar (ADR 0020); beat, tempo değişse de müzikal konumu
  korur. Commit anında beat'ler projenin o anki tempo ve metresiyle sample'a
  çevrilir — arrangement'ın çaldığı ızgara budur.
- **Yerleşim: append, asla overwrite.** Take, herhangi bir track'teki son
  clip'in bitişinden sonraki ilk bar'a yazılır; tüm track'ler aynı origin'i
  paylaşır, jam'in track'ler arası hizası korunur. Baştaki boş bar'lar
  kırpılır (take'in ilk bar'ı en erken başlangıcın bar'ıdır). Böylece modelin
  çakışmasız yerleşim kuralı (Project invariant 2) hiçbir zaman devreye
  girmez ve mevcut hiçbir clip silinmez/kesilmez.
- Her segment kaynak session clip'inin `content` ve `loop` alanlarını alır;
  `launch` varsayılandır (`scene = -1`). Bitişik segment kenarları aynı beat
  değerinden yuvarlanır, sample düzeyinde tam bitişik kalır.
- **Tek undo adımı.** Yeni `model::AddClips` komutu take'in tüm clip'lerini
  atomik ekler (biri reddedilirse eklenenler geri alınır, komut başarısız
  olur). `CTRL+Z` tüm take'i kaldırır, `CTRL+SHIFT+Z` geri getirir.
- **Arm, clip çalarken açılabilir.** O an çalan clip'ler take'e kendi launch
  beat'lerinden katılır (düğmeye basılan andan değil); böylece faz korunur.
  Çalarken arm kapatmak take'i o beat'te bitirir, transport durmaz.
- **Take'in UI tarafından kapatılması.** Audio callback launcher'dan
  ayrıldığında (sekme değişimi, launcher yeniden kurulumu) launcher stop'unu
  raporlayamaz. Bu durumlarda message thread take'i launcher'ın son
  yayımladığı beat'te kapatıp commit eder. Undo da önce açık take'i commit
  eder; yani take sırasında `CTRL+Z` o take'i geri alır.
- Session çalarken commit edilen take arrangement motorunu **hemen** yeniden
  kurmaz (yeniden kurulum audio callback'i söker ve çalan session'da tık
  yapar); arrangement sekmesi açıldığında kurulur. Launcher etkilenmez
  (`scene = -1` clip'leri slot değildir).

## Neden

M4'ün çıkış koşulu: "Session'da jam'lediğini arrangement'a kaydedip
düzenleyebiliyorsun." Kayıt UI timer'ında `activeScene()` yoklanarak da
yapılabilirdi, fakat timer çözünürlüğü (~30 ms) launch'ları sample-accurate
yakalayamaz (AGENTS.md kural 3). Launch zaten audio thread'de sample sınırında
uygulandığı için olayı orada, o sample'ın beat'iyle yazmak tek doğru kaynaktır.

Overwrite (Ableton tarzı mevcut arrangement'ın üstüne yazma) bu dilimde
reddedildi: session clip'lerinin kendisi de timeline'da `placement` taşıyor
(ADR 0013/0014). Overwrite onları kesmek veya silmek demek — bu da session
slotlarını yok eder. Append her zaman güvenli ve geri alınabilir.

## Bilinçli sınırlar

- **Legato fazı kaybolur.** Legato ile başlayan clip session'da önceki clip'in
  fazından devam eder; arrangement clip'i ise içeriğini `placement.start`'tan
  faz 0 ile çalar. Modelde içerik ofseti (`Placement` start offset) yoktur;
  eklemek şema değişikliği ve ayrı bir karardır. Take, clip'in **duyulduğu**
  sample'ı kaydeder, faz kayar.
- Overwrite / punch-in yok; take her zaman arrangement sonuna eklenir.
- Track mix değişiklikleri (gain/pan/mute/solo) ve tempo değişimleri take'e
  otomasyon olarak yazılmaz (automation M4'ün kalanı). Take içindeki tempo
  değişimi beat ızgarasında doğru, fakat arrangement tek tempoyla çalar.
- Uygulama take sırasında kapatılırsa açık take yazılmaz.
- Ring 1024 olay; dolması için bir timer aralığında yüzlerce launch gerekir.
  Dolarsa take sessizce kısmi yazılmaz, tamamen atılır ve durum satırı söyler.

## Sonuçları

- `model::AddClips` (model/, testli: atomik ekleme, batch içi overlap'ta tam
  geri alma, boş batch reddi, undo/redo byte-identical).
- `ClipLauncher`: `CaptureEvent`, `setCapturing()`, `popCaptureEvent()`,
  `takeCaptureOverflow()`, `positionBeats()`.
- `apps/m3/src/SessionCapture.*` (JUCE'siz): segment defteri ve
  `layoutTake()`.
- `MainComponent`: `ARR REC` düğmesi, `R` kısayolu, timer'da drain, commit.
- Golden render ve `.phd` şeması değişmedi.
