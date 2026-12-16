# 0031 — Şema v8: audio clip'ler ve audio havuzu

Durum: **Kabul edildi** (M4, arrangement öncelikli)

## Karar

- **Tek clip modeli korunur** (kural 5): audio clip, `ContentRef { Audio, id }`
  olan sıradan `model::Clip`'tir.
- **Audio havuzu:** `model::AudioFile { id, path, lengthSamples, sampleRate,
  channels }`, `Project::audioFiles()` (id'ye göre sıralı). Komutlar
  `AddAudioFile`, `RemoveAudioFile` (kullanımdayken reddedilir).
- **Dosya kopyalanmaz** (kullanıcıya sorulan karar, varsayılan öneriyle):
  proje yalnız mutlak yolu saklar. Dosya taşınır/silinirse clip sessiz kalır
  ve durum satırı "audio: missing ..." der. Proje klasörüne toplama
  (collect & save) ileride.
- **`Placement::offset`:** `placement.start`'ta içeriğin kaçıncı sample'ından
  çalınacağı (≥ 0). Audio clip soldan trim edilince offset aynı miktarda
  artar, ses yerinde kalır; sol kenar dosyanın başına kadar dışarı da
  uzatılabilir. Pattern clip'ler offset'i şimdilik yok sayar (legato fazı
  ADR 0023'teki eksik alan da artık modelde var, kullanılmıyor).
- **Şema v8:** kökte zorunlu `audioFiles` dizisi; her placement'ta zorunlu
  `offset`. v1–v7 dosyalar boş havuz ve offset 0 ile açılır. Model, clip'in
  havuz girdisini çözebilmesini zorunlu kılmaz (pattern'lerdeki gibi).
- **Motor:** `AudioClipNode` (JUCE'siz): track'in audio segmentlerini
  `[start, start+length)` aralığında, `offset`'ten okuyarak sample-accurate
  kopyalar; kenarlarda 32 sample'lık doğrusal fade. Bir track hem pattern
  hem audio clip taşıyabilir: audio düğümü aynı track gain'ine bağlanır,
  graph toplar ve PDC hizalar. `ArrangementPlayer::build` isteğe bağlı bir
  `AudioBank` (havuz id → çözülmüş tampon) alır; tamponu olmayan clip sessiz,
  build başarısız olmaz. Clip loop audio clip'lerde yok sayılır.
- **Uygulama (`AudioPool`, JUCE):** dosyalar mesaj thread'inde **bütünüyle
  belleğe** çözülür ve bir kez cihaz örnek hızına çevrilir (Lagrange); ses
  thread'i yalnız hazır, değişmez tamponları okur. Her girdi için dalga formu
  özeti (256 sample'da bir tepe) tutulur. `rebuildArrangement` öncesi
  `sync()` yeni girdileri çözer, havuzdan çıkanları atar.
- **İçe aktarma:** `.wav/.aif/.aiff/.flac/.ogg/.mp3` bırakma ya da track
  menüsü → "Import MIDI or audio file..." → tek undo adımı `ImportAudio`
  (`AddAudioFile` gerekirse + `AddClip`). Aynı yol zaten havuzdaysa girdi
  paylaşılır. Clip tüm dosyayı kaplar.
- **Çizim:** audio clip'te dosya adı ve dalga formu (offset'e göre kaydırılmış).

## Bilinçli sınırlar

- Bütün dosya belleğe çözülür (uzun kayıtlarda bellek); disk akışı yok.
- Çözme ve dalga formu hesabı mesaj thread'inde, senkron (büyük dosyada
  kısa donma).
- Time-stretch / warp yok: audio clip tempo değişince hızlanmaz; uzunluğu
  sample cinsindendir.
- Clip başına gain/fade düzenleme, ters çevirme, normalize yok.
- Track'te audio clip varken enstrüman değişimi audio'yu etkilemez (doğru),
  ama Session View audio clip çalmaz.
- Silinen track'in yalnız kendi kullandığı havuz girdileri havuzda kalır
  (zararsız; temizleme komutu sonra).

## Sonuçları

- Model: `AudioFile.{h,cpp}`, `Project` havuzu, `Placement::offset`,
  `AddAudioFile`/`RemoveAudioFile`, `Persistence` v8. Testler: v8 round-trip
  (Türkçe karakterli/tırnaklı yol dahil), v7'nin boş havuzla açılması,
  6 geçersiz havuz belgesi + negatif offset reddi, komutların undo'su ve
  kullanımdayken silme reddi.
- M3: `AudioClipNode.*` (çekirdek), `AudioPool.*` (JUCE),
  `ArrangementPlayer` (audio segmentleri), `SessionContent` (audio clip'ler
  banka/oynatılabilirlik kontrolünü atlar), `ArrangementView` (dalga formu,
  audio sol trim), `MainComponent` (`importAudioAt`, havuz senkronu).
  Test: offset'li audio clip'in tam sample'ları, aynı track'te pattern,
  çözülmemiş dosyada sessizlik.
