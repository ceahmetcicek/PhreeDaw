# 0030 — Dosya sürükle-bırak: MIDI içe aktarma ve VST3 paketi

Durum: **Kabul edildi** (sürükle-bırakın ilk dilimi; audio clip'ler sonraki)

## Karar

- `ArrangementView` bir `juce::FileDragAndDropTarget`. Explorer'dan sürüklenen
  `.mid/.midi/.vst3/.wav/.aif/.aiff/.flac` dosyaları kabul edilir; sürükleme
  sırasında farenin altındaki lane'de, tıklanan barın başından bir barlık bir
  "DROP" kutusu çizilir. Bırakınca `onFilesDropped (files, track, barStart,
  onLabel)` çağrılır; view modele dokunmaz.
- **MIDI → pattern clip:** `readMidiNotes` (JUCE `MidiFile`, tüm track ve
  kanallar birleşik) notaları **beat** olarak okur (ticks / ticks-per-quarter);
  dosyanın tempo haritası yok sayılır, hızı proje tempusu belirler. SMPTE
  zamanlı dosya reddedilir; eşleşmeyen note-on bir onaltılık alır.
  `patternFromNotes` (JUCE'siz, testli) zamanlamayı 0'dan korur, döngüyü tam
  bara yuvarlar (en az bir bar), geçersizleri atar/clamp'ler. Clip uzunluğu
  pattern uzunluğu kadardır. Her dosya tek undo adımı:
  `CommandGroup "ImportMidi"` = `AddPattern` + `AddClip`.
  - Lane'e bırakılırsa bırakılan bardan, birden çok dosya peş peşe.
  - Track başlığına bırakılırsa track'in son clip'inden sonraki ilk bara.
  - Yer yoksa (çakışma) dosya atlanır, durum satırı söyler.
- **VST3 paketi → track enstrümanı:** paket listeye eklenir, içindeki ilk
  enstrüman o track'e konur (`usePluginBundle`, menüdeki "Add VST3 file..."
  ile aynı yol).
- **Audio dosyaları** şimdilik kabul edilip "audio clips are not supported
  yet" diye raporlanır (bkz. sınırlar).
- Sürüklemeyen kullanıcı için track menüsüne **"Import MIDI file..."**
  eklendi; başlığa bırakmakla aynı yerleşimi kullanır.

## Bilinçli sınırlar

- **Audio clip yok.** WAV/AIFF/FLAC için `ContentKind::Audio`, bir audio pool
  (dosya yolu + örnek hızı), arrangement'ta audio clip oynatma (gerekirse
  yeniden örnekleme), `.phd` şeması ve dalga formu çizimi gerekiyor; ayrı
  ADR ile sonraki dilim.
- MIDI'nin tempo/metre değişimleri, program change, CC ve pitch bend
  alınmaz; birden çok MIDI track'i tek pattern'e birleşir (track'lere
  dağıtma yok).
- Uygulama içinden sürükleme (plugin tarayıcısı → track) yok; plugin
  tarayıcı paneli henüz yok.

## Sonuçları

- Yeni: `apps/m3/src/MidiImport.{h,cpp}`; `PatternEdit::patternFromNotes`.
- `ArrangementView` (drop hedefi + vurgu, `barAtXFloor`),
  `MainComponent` (`importFilesAt`, `usePluginBundle`, `chooseMidiFile`),
  `apps/m3/CMakeLists.txt`.
- Test: `patternFromNotes` (sıralama, geçersiz beat, sıfır uzunluk,
  clamp, bar yuvarlama, 3/4'te boş pattern).
