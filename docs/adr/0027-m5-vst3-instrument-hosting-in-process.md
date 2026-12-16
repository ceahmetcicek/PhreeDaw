# 0027 — VST3 enstrüman hosting (süreç içi, ilk dilim)

Durum: **Kabul edildi** (M5'in ilk dilimi; arrangement öncelikli sıra)

## Karar

- **Anahtar:** bir track'in enstrümanı `vst3:<PluginDescription::createIdentifierString()>`
  olabilir. Şema değişmedi (`Track::instrument` string'i, ADR 0024).
- **Çekirdek (JUCE'siz):** `NoteInstrument` (bir `engine::AudioNode`):
  `noteOn / noteOff / allNotesOff / setPosition`. `ArrangementPlayer::build`
  isteğe bağlı bir `InstrumentFactory` alır; fabrika bir düğüm döndürürse o
  track'in kaynağı sampler yerine o düğümdür. Player her blok için
  note-off'ları önce, note-on'ları sonra, **sample-accurate** iletir; nota
  bitişi `Note::length`'ten gelir ve clip sonunda kesilir. Seek/durma/loop
  sarımı `allNotesOff` çağırır. `contentFromProject` plugin track'lerine sessiz
  sample verir (Session View bu track'lerde sessizdir).
- **Host (JUCE, `PluginHost.*`):**
  - `PluginInstrumentNode` plugin örneğine **sahip olmayan** bir düğümdür;
    MIDI tamponu, olay kuyruğu (2048) ve ara ses tamponu `prepare()`'da
    ayrılır. `process()` gelen olayları blok içi offset'li `MidiBuffer`'a
    çevirir, `processBlock` çağırır, stereo'yu kopyalar. Çalan notaları sayar;
    `allNotesOff` sonrası ilk blokta hepsine note-off + CC123 gönderir.
    Gecikme `latencySamples()` ile graph'a (PDC) raporlanır.
  - `PluginRack` plugin listesi ve **track başına bir örnek** tutar. Örnekler
    player rebuild'lerinden etkilenmez (bir nota düzenlemesi plugin'i yeniden
    yüklemez, durumunu kaybettirmez). `retain()` rebuild sonrası artık
    kullanılmayan örnekleri (ve editör pencerelerini) atar. Rack,
    `MainComponent`'te motorlardan önce bildirilir, böylece onlardan sonra
    yok edilir.
- **Tarama ayrı süreçte:** her `.vst3` paketi, uygulamanın kendisi
  `--scan-vst3 <paket>` ile alt süreçte çalıştırılarak taranır; sonuç XML
  olarak stdout'tan okunur (geçici dosya yok). 20 sn içinde bitmeyen süreç
  öldürülür ve "timeout" olarak raporlanır. Tarama arka plan iş parçacığında
  yürür, durum satırında `scanning i/N` görünür, liste
  `%APPDATA%\PhreeDaw\vst3-plugins.xml`'e kaydedilir. Bazı plugin'ler kendi
  tanı çıktısını stdout'a yazar (Arturia: `## ExtendedFilename : 0`); `ScanJob`
  XML'i `<PLUGINS>…</PLUGINS>` aralığından ayıklar, yoksa paket taranamaz
  sayılıyordu (24 Ekim gerçek taramada 11 Arturia paketi bu yüzden kayboldu).
  Gerekçe: ilk deneme süreç içi `PluginDirectoryScanner` idi; Waves
  WaveShell'leri tarama sırasında kabuk içindeki her plugin için modal hata
  penceresi açıp taramayı süresiz kilitledi.
- **UI:** track menüsünde "VST3 instrument" alt menüsü (taranmış
  enstrümanlar, "Scan VST3 folders", "Add VST3 file..."), "Open plugin
  editor". Etiket plugin adını gösterir.
- **Smoke test:** `PhreeDaw M3.exe --render-plugin <paket>` ilk enstrümanı
  yükler, bir barlık arpeji gerçek player + düğüm üzerinden render eder,
  peak/RMS/ilk ses/gecikme yazar; çıkış kodu 0 = ses var, 1 = sessiz,
  2 = yüklenemedi, 3 = state turu bozuk, 4 = beklenmeyen çökme, 5 = host
  takıldı. M5 plugin matrisinin temeli. ADR 0029 sonrası aynı gövde
  `--plugin-matrix` ile taranmış listenin tamamını tek tek dolaşır.

## Bilinçli sınırlar (sıradaki işler)

- ~~Crash isolation yok~~ — **ADR 0029 ile çözüldü:** plugin örnekleri artık
  ayrı süreçte çalışır; çöken plugin yalnızca o track'i susturur. Bu ADR'deki
  süreç içi `PluginInstrumentNode` kaldırıldı, yerini `SandboxInstrumentNode`
  aldı.
- ~~Plugin durumu kaydedilmiyor~~ — **ADR 0028 ile çözüldü:** chunk şema
  v7'de track başına saklanıyor (ADR 0029 köprüsünden yakalanıyor).
- Transport dururken graph işlenmez: plugin release kuyrukları kesilir;
  bekleyen note-off'lar bir sonraki çalmada gider.
- Yalnız enstrüman; efekt (insert) zinciri yok. Session View plugin
  track'lerinde sessiz. Shell plugin'ler (WaveShell) taramada zaman aşımına
  düşer.
- Tarama alt süreçleri `PhreeDaw M3.exe` adıyla çalışır; ağa erişen bir
  plugin Windows Güvenlik Duvarı izni sorabilir (bu oturumda oldu; karar
  kullanıcıya bırakıldı).
- **Lisans:** `.deps/juce-src/LICENSE.md` JUCE 8 modüllerinin AGPLv3 /
  ticari çift lisanslı olduğunu söylüyor. PhreeDaw GPLv3 olarak tanımlı;
  JUCE'ye bağlanan ikili AGPLv3 koşullarını taşır. HANDOFF §10'daki lisans
  kararı buna göre verilmeli (insan kararı).

## Sonuçları

- Yeni: `apps/m3/src/NoteInstrument.h`, `PluginHost.{h,cpp}`.
- Değişen: `ArrangementPlayer` (fabrika, `scheduleInstrument`, nota
  uzunlukları), `SessionContent` (`isPluginInstrumentKey`), `MainComponent`
  (rack, menü, tarama, editör), `ArrangementView` (enstrüman adı),
  `main.cpp` (`--scan-vst3`, `--render-plugin`), `apps/m3/CMakeLists.txt`
  (`juce_audio_processors`, `JUCE_PLUGINHOST_VST3=1`).
- Test: sahte `NoteInstrument` ile note-on/off sample'ları, arka arkaya aynı
  pitch'te önce-off sırası, clip sonunda kesme, durmada `allNotesOff`.
