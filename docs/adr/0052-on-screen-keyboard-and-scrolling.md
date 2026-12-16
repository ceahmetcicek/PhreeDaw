# 0052 — Ekran klavyesi, kaydırma ve ızgaraya oturan tıklama

Durum: **Kabul edildi**

- **KEYS** düğmesi altta bir `juce::MidiKeyboardComponent` açar (C1–C8). Fareyle
  ya da bilgisayar klavyesiyle (A W S E D F T G Y H U J K…, Z / X oktav) çalınır.
  Notalar donanım MIDI'siyle aynı yoldan gider (`handleIncomingMidiMessage`):
  hedef track'te duyulur, REC açıkken take'e yazılır (ADR 0050).
- **Z / X oktavı uygulamanın kendi işi (28 Ekim düzeltmesi).** JUCE'nin
  `MidiKeyboardComponent`'i oktav tuşu içermez: `keyPressed` yalnız "bu tuş bir
  notaya eşlendi mi" der, `setKeyPressBaseOctave` sadece taban sayıyı yazar.
  Tuşlar oraya yönlendirildiği için Z / X **hiçbir şey yapmıyordu**. Artık
  `MainComponent::shiftKeyOctave` tabanı ±1 oynatır (0..9; eşlenen her tuş
  0..119 içinde kalır), durum satırı yeni eşlemeyi söyler (`keys: A = C2`).
  Bir tuş basılıyken değişiklik **reddedilir** ("release the keys to
  change octave"): JUCE basılan notayı oktavla hatırladığı için tabanı
  kaydırmak note-off'suz asılı nota bırakırdı.
- **Katman sınırı:** `MidiKeyboardComponent::resetAnyKeysInUse` private'tır ve
  bu yüzden çağrılamaz; çözüm tuşları bırakmayı beklemektir.
- İki üretici (donanım MIDI thread'i + mesaj thread'i) aynı SPSC kuyruklara
  yazabildiği için üretici tarafı bir `SpinLock` ile sıralanır; ses thread'i
  bu kilide dokunmaz (AGENTS kural 1–2 korunur).
- Klavye açıkken klavye odağı ona geçer; eşlenmemiş tuşlar (SPACE, CTRL+Z…)
  pencereye düşer.
- **Kaydırma:** dikey tekerlek artık zamanı kaydırmaz; iki parmakla sağa/sola
  (yatay tekerlek) hareketle orantılı kaydırır; SHIFT+tekerlek de zamanı kaydırır.
- **Tıklama/seek** bar yerine CTRL+1 / CTRL+2 ızgarasına oturur.
