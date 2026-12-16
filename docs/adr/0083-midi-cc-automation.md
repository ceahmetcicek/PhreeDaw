# 0083 — MIDI CC otomasyonu: öğrenme, canlı kontrol ve tek undo'lu kayıt

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Model, komut, kalıcılık (v20),
CC kuyruğu, eşleme birimleri ve kayıt birleştirmesi başsız testlerle doğrulandı.
Arayüz (menü, durum satırı, write aç/kapa, learn bekleme) kurulu Release'te
pencerede denendi. **Gerçek CC girişi denenemedi:** bu makinede bağlı MIDI
klavye/denetleyici yok, `MIDI IN` listesi yalnız `MIDI OFF` gösteriyor; bağlama,
canlı hareket ve kayıt akışı yalnız testlerle ve kodla kanıtlandı (aşağıdaki
"Sınırlar"). Ayrıntı `docs/STATUS.md`.

## Sorun

Otomasyon lane'leri (ADR 0034, 0057, 0072, 0073) fareyle nokta ekleyip taşımaya
dayanıyordu. Checklist 9.2 "MIDI otomasyonu (kontrol değişiklikleri)" istiyor:
kullanıcının elindeki denetleyiciyi bir lane'e bağlayıp hem canlı oynatması hem
de çalarken yaptığı hareketi otomasyon olarak yazması. Bugün bir CC mesajı
geldiğinde onu hiçbir lane'e bağlayacak yol yok; `MidiTake` yalnız nota alıyor
ve pitch bend/CC'yi bilinçli olarak atıyor.

## Karar

### Model

Her track'te en fazla **16** eşleme vardır:

```
Track::midiCCBindings : std::vector<MidiCCBinding>
MidiCCBinding { int controller; std::string parameter; }   // controller 0..127
```

- `parameter` **automation lane adlarının aynısıdır**: `volume`, `pan`,
  `insert:<id>:<param>`, `sampler:<param>`, `plugin:<index>`. Yeni bir ad
  alanı icat edilmedi; CC hedefi ile lane hedefi aynı şeydir, böylece kayıt
  doğrudan mevcut lane'lere yazar (tek clip/tek otomasyon modeli).
- Değişmezler (`isValid (vector<MidiCCBinding>)`): liste `controller`'a göre
  **sıralı**, `controller` ve `parameter` **tek**, ad
  `isValidAutomationParameter` ile geçerli, boyut ≤ 16. Sırasız/çift/geçersiz
  liste ne modele ne geçmişe girer.
- Kanal (MIDI channel) saklanmaz: eşleme cihazın hangi kanaldan geldiğine
  bakmaz; tek klavye/tek denetleyici varsayımı yeterli (aşağıdaki "Sınırlar").

### Şema v20

- Her track'te `"midiCC": [ { "cc": int, "parameter": string }, ... ]`.
- **v1–v19:** anahtar yok → liste boş okunur; eski proje aynı sesi verir.
- **v20'de eksik `midiCC` hata sayılır:** sürüm anahtarı vaat ettiyse sessiz
  varsayılan kabul edilmez (insert/şerit kuralı).
- Okuyucu modelin tüm değişmezlerini uygular; sırasız liste, çift controller,
  çift parametre, bilinmeyen ad ve 0..127 dışı değer belgeyi reddeder.
- `"midiCC"` yazımı her track'te sabittir; boş liste de yazılır, böylece v20
  belgesi kendi şemasını eksiksiz taşır.

### Komut ve undo

- Tek komut: `SetTrackMidiCCBindings (TrackId, vector<MidiCCBinding>)`.
  Track yoksa veya liste geçersizse **hiç uygulanmaz**, undo geçmişine girmez.
- Undo, listeyi **bayt-birebir** geri getirir (`serialise` eşitliği testte).
- **Learn tek adımdır:** sıradaki CC geldiğinde eşleme bir komutla yazılır
  (`midi cc: CC 74 -> ...`), yani öğrenme de undo'lanabilir.
- **Kayıt tek adımdır:** bir CC pass'i (write açıkken yapılan hareket)
  durunca / write kapanınca / görünümden çıkınca **tek `CommandGroup`
  ("MIDI CC")** olarak yazılır. Pass sırasında modele hiçbir şey yazılmaz;
  fader binlerce kez oynasa da tek undo adımı oluşur.

### CC → lane birimi

Kontrol değeri (0..127) doğrusal olarak lane'in kendi birimine çevrilir
(`ccLaneValue`):

| Lane | Aralık |
|---|---|
| `volume` | `-60..+6 dB` (`minTrackGainDb..maxTrackGainDb`) |
| `pan` | `-1..+1` |
| cihaz (`insert:`, `sampler:`, `plugin:`) | `0..1` normalise (ADR 0057) |

Böylece CC ile çizilen eğri, lane editöründe elle çizilecek eğrinin aynısıdır;
ayrı bir "CC eğrisi" türü yoktur.

### Canlı kontrol

Eşleme yalnız kayıt için değil, çalmak için de var. Mesaj thread'de çözülür ve
o an çalan motora uygulanır:

| Hedef | Canlı yol |
|---|---|
| `volume` | `ArrangementPlayer::setTrackGainDb` / `ClipLauncher::setTrackGainDb` |
| `pan` | `ArrangementPlayer::setTrackPan` / `ClipLauncher::setTrackPan` |
| Phly insert | `Module::setParam` (atomik, ADR 0043) |
| sampler | `SamplerControls::set` (atomik, ADR 0057) |
| `plugin:<index>` (VST3 enstrüman) | **canlı değil** — yalnız kaydedilir ve çalarken lane olarak uygulanır |

Model bu sırada **yazılmaz**: canlı hareket undo üretmez, proje dosyasını
kirletmez. Kalıcı olan tek şey, pass bitince yazılan otomasyon noktalarıdır.

### Thread modeli

- MIDI callback'i yalnız `CCQueue::push` çağırır: sabit halka (512), SPSC,
  ayırma/kilit yok; doluysa **olay düşer**, callback durmaz (AGENTS kural 1–2).
  Olay, o andaki arrangement playhead'ini `sample` olarak taşır.
- Mesaj thread'i 30 Hz timer'da `drainCCQueue()` ile boşaltır; eşlemeyi bulur,
  canlı uygular ve write açıksa `CCTake::record` ile nokta biriktirir.
- Aynı örnekte iki olay gelirse **son değer** kazanır (kullanıcının duyduğu).
- Pass'in bittiği üç yer: arrangement durduğunda (timer `isPlaying()` geçişini
  görür), `Write CC automation` kapanınca, Arrangement dışına çıkılınca.
  Üçünde de önce kuyruk boşaltılır, sonra tek komut yazılır.

### Kayıt aralığı ve birleştirme

`CCTake::merge`, pass'in **ilk ve son örneği arasındaki** eski noktaları atar,
dışındakileri korur; kaydedilen noktalar `Linear` olarak eklenir. Yani ikinci
bir pass aynı barları **yeniden yazar**, üst üste iki zarf bindirmez. Var olan
lane kimliğini korur (`SetAutomationLane`); lane yoksa bir sonraki boş
`AutomationId` ile eklenir (`AddAutomationLane`). `maxAutomationPoints`
aşılırsa pass **tümüyle düşer** ve durum satırı bunu söyler; yarım zarf yazılmaz.

### Arayüz

Track menüsü → **Automation → MIDI CC**:

- Mevcut eşlemeler salt-okunur satırlar: `CC 74 -> Cutoff`.
- **Learn volume**, **Learn pan**, **Learn shown lane** (gösterilen lane varsa):
  sıradaki CC mesajını bekler; durum satırı `midi cc: move a controller to
  learn <ad>` yazar. Yeni eşleme aynı CC'yi veya aynı parametreyi tutan eski
  eşlemeyi değiştirir (tek sürücü kuralı).
- **Write CC automation** (işaretli): pass'i açar/kapatır; durum satırı
  `midi cc: write on - ride a bound controller while the arrangement plays`.
- **Clear CC bindings**: tüm eşlemeleri tek komutla siler.
- 16 sınırına gelince yeni öğrenme reddedilir ve durum satırı sınırı söyler.

## Testler

- **Model** (`phree_model_tests` 65/65):
  `midi_cc_bindings_are_schema_v20_and_validated` — v19 `midiCC` olmadan
  yüklenir ve boş gelir, v20 round-trip bayt-birebir, sırasız/çift/geçersiz/
  0..127 dışı liste reddedilir, eksik `midiCC` hata verir;
  `midi_cc_bindings_are_undoable_and_validated` — bilinmeyen track ve geçersiz
  liste geçmişe girmez, undo bayt-birebir, redo geri getirir.
- **Motor** (`phree_m3_tests` 141/141):
  `midi_cc_maps_controller_values_to_lane_units` — volume/pan/cihaz aralıkları
  ve uçların kırpılması;
  `midi_cc_queue_is_spsc_and_drops_when_full` — halka sırayı korur, değer ve
  örnek kırpılır, dolu halka en yeni olayları düşürür, callback durmaz;
  `midi_cc_take_merges_the_span_and_is_one_undo` — aynı örnekte son değer,
  pass aralığındaki eski noktalar değişir, dışındakiler korunur, ikinci pass
  tek undo ile geri alınır, cihaz lane'i bir sonraki kimlikle eklenir.
- **Pencere** (kurulu Release, 29 Ekim): Kick → sağ tık → Automation → MIDI CC
  alt menüsünde `Learn volume`, `Learn pan`, `Write CC automation` göründü;
  write aç → durum metni, kapat → `midi cc: write off`; `Learn volume` →
  `midi cc: move a controller to learn volume`. (Gerçek CC girişi yok.)

## Sınırlar

- **Gerçek CC girişi denenmedi.** Bu makinede MIDI cihazı yok; öğrenme, canlı
  hareket ve kayıt akışı yalnız başsız testlerle doğrulandı. Bir denetleyici
  bağlanınca ilk iş bu akışı pencerede tekrarlamak olmalı.
- **MIDI kanalı ayırt edilmez:** aynı CC numarası hangi kanaldan gelirse
  gelsin aynı eşlemeye gider.
- **Yalnız CC:** pitch bend, aftertouch, program change ve NRPN bağlanamaz;
  `MidiTake` hâlâ yalnız nota kaydeder.
- **Kayıt yalnız Arrangement'ta ve transport çalarken.** Session View'da çalan
  clip'lere CC noktası yazılmaz (lane'ler timeline'a aittir).
- **VST3 parametreleri canlı hareket etmez:** parametre başka süreçteki host'a
  ait; CC yalnız kaydeder, çalarken lane değeri otomasyon yolundan uygulanır.
- **Eğri şekli yok:** kaydedilen noktalar `Linear`'dır; bezier/step seçimi
  lane editöründeki gibi sonradan yapılır.
- **16 eşleme sınırı** track başına; daha fazlası için ikinci track veya
  `insert:` lane'i kullanılmalı.
