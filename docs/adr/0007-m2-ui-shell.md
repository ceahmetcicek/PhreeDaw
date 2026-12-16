# 0007 — M2 UI shell: pattern editörü ve piano roll

Durum: **Kabul edildi** (M2 UI shell)

## Karar

- İlk kullanıcı arayüzü `apps/m2` içinde native bir JUCE penceresidir:
  transport (PLAY/STOP, tempo, bar/beat), dört kanallı channel rack ve 4×16
  step grid, A–D pattern slot'ları ve piano roll (başta iki oktav; ADR 0010
  ile canlı MIDI için C2–C5'e genişletildi). Ayrı bir model
  veya ikinci bir clip türü yoktur; pencere mevcut `m1::Session` üzerinde
  çalışır.
- `Pattern`, kanal başına `PatternNote` listesidir ve sesin tek kaynağıdır.
  Step pad'leri o kanalın kök perdesindeki notayı 16'lık adımda açar/kapatır;
  piano roll aynı listeye herhangi bir perdeden nota ekler/siler. İki görünüm
  aynı nota listesini düzenler, ikinci bir kopya tutmaz.
- `makePatternContent()` bu listeyi `ContentBank`'e çevirir: notalar beat
  tabanlıdır, `lengthBeats = 4`, `rootNote` kanalın sample perdesidir. Model
  tarafında her kanal 16 bar uzunluğunda bir clip'e bağlanır.
- `m1::Session` event listesini `build()` sırasında önceden hesapladığı için
  içerik değişikliği Session'ı yeniden kurar. UI audio callback'ini önce
  ayırır, yeni Session'ı message thread'de hazırlar, önceki pozisyonu ve
  çalma durumunu taşır. Tıklama/drag serisi 30 Hz timer'da ~100 ms
  debounce edilir; audio thread allocation veya kilit görmez.
- Dört pattern slot'u geçerli `.phd` proje dosyasına gömülür. Varsayılan proje
  `%APPDATA%\PhreeDaw\Untitled.phd` olarak otomatik kaydedilir; `OPEN FILE`
  ve `SAVE AS` başka bir proje seçer. A–D seçimi mevcut slotu kaydedip hedef
  slotu yükler; SAVE/LOAD açık commit/revert, CLEAR çalışma pattern'ini
  boşaltır. Yazma düzenlemeden ~200 ms sonra debounce edilir; kapanışta
  bekleyen yazma varsa hemen tamamlanır. Açılışta proje doğrulanarak geri
  yüklenir. Bozuk proje kabul edilmez, varsayılanlarla açılır ve durum
  satırında uyarı gösterilir.
- UI seek'i `Session::requestPosition()` üzerinden atomik bir istektir. Audio
  thread isteği bir sonraki blokta tüketir ve sampler'ları/beat çapasını
  yeniden senkronlar. PLAY, M1'in dururken de ilerleyen saatinden bağımsız
  olarak bar 1'den başlar.
- Tempo düzenlemesi `SetTempo` komutuyla proje modeline yazılır ve
  `requestTempo()` ile bar sınırına kuantize edilerek sese gider. UI doğrudan
  `Transport::setTempo()` çağırmaz. Pattern düzenlemeleri model komutlarından
  değil, UI'ya ait içerik bankasından geçer; `Project` üzerinde değişiklik
  yapılmaz.
- İlk sürümde kullanılan 4×16 atomik step kapıları artık M2 tarafından
  kullanılmıyor; API M1 uyumluluğu ve mevcut testler için `Session` içinde
  kalıyor.

## Neden

- M1'in sample-accurate scheduler'ı ve bar kuantizasyonu zaten test edilmiş
  durumda; yeni bir UI motoru yazmak bunları ikinci kez ve daha kötü
  uygulamak olurdu.
- Pattern'i tek kaynak yapmak, step grid ile piano roll'un birbirinden
  kopmasını engeller. Pad'e basınca piano roll'da nota görünür; piano roll'da
  silinen nota pad'i kapatır.
- `m1::Session` değişmez event listesi kullandığı için içerik değişimini
  Session yeniden kurarak uygulamak, scheduler'ı çalışırken değiştirmekten
  daha küçük ve doğrulanabilir bir adımdır. Callback'in önce ayrılması audio
  thread'in yarım kalmış bir grafiğe girmesini engeller.
- Tempo değişiminin yeniden kurulum gerektirmemesi, çalma sırasında tempo
  slider'ının akıcı kalmasını sağlar.

## Sonuçları

- `apps/m2/src/StepContent.*` — `Pattern`, varsayılan pattern, step
  yardımcıları, `ContentBank` ve `Project` üretimi.
- `apps/m2/src/PianoRoll.*` — üç oktavlık (C2–C5) editör; tıklama ile nota
  ekle/sil.
- `apps/m2/src/PatternStore.*` — dört slotu deterministik metin olarak
  serileştiren ve katı doğrulamayla geri okuyan yardımcı.
- `apps/m2/src/M2ProjectFile.*` — model JSON'una `patterns` alanı ekleyen ve
  geri okuyan proje belgesi; M1 model parser'ı alanı yok sayar.
- `apps/m2/src/MainComponent.*` — pattern slot'ları, step pad'leri, piano
  roll ve debounce'lu Session yeniden kurulumu.
- `apps/m2/tests/main.cpp` — headless içerik testi: notalar ses üretir,
  pattern clip boyunca tekrar eder, boş pattern sessizdir; pattern bankası
  round-trip, proje belgesi round-trip ve bozuk/eksik dosya reddi de test
  edilir.
- `apps/m1` — `requestPosition()` ve UI pozisyon aynası; step kapıları M1
  uyumluluğu için duruyor.
- Kapsam: export ve per-track kontroller hâlâ M2/M6 işi. Bu ADR yalnızca
  açılabilir, çalınabilir, düzenlenebilir ve pattern'leri proje dosyasında
  kalıcı olan M2 kabuğunu tanımlar.
