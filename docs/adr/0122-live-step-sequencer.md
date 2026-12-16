# 0122 — Canlı adım sekanslayıcı

Durum: **Kabul edildi ve uygulandı** (9 Kasım 2026). ADR 0113'ün canlı MIDI
efekt zincirine sekizinci cihaz olarak eklenir. ADR 0089'daki piano roll **STEPS** düzenleme aracından farklıdır:
o araç pattern clip'ine nota yazar, bu cihaz çalarken kendi desenini üretir.

## Bağlam

Canlı MIDI efekt zincirinde yedi Ableton cihazı vardı (Chord, Pitch, Scale,
Velocity, Note Length, Random, Note Echo) ve zincirin bir yuvası da canlı
arpeggiator'a aitti. Elde nota yokken ya da transport çalarken kendi 16 adımlık
desenini çalan bir cihaz yoktu.

Cihaz, track enstrümanını saran `NoteInstrument` zincirinin bir halkası olacak;
sampler, dahili ses, PhlySynth, Drum Rack ve VST3 enstrüman aynı davranacak
(ADR 0106'nın arpeggiator için kurduğu desen).

## Karar

### Cihaz ve değerler

- `MidiFxKind::sequencer`, metin kimliği `seq`, cihaz türü `midifx-seq`.
  Zincirdeki sekizinci cihazdır; `midiFxMaxDevices` 8 kalır.
- Bir cihaz **37 değer** taşır: beş ayar, sonra her adım için bir nota ve bir
  açık/kapalı değeri.

  | Değer | Aralık | Varsayılan |
  |---|---|---|
  | `mode` | 0 Key, 1 Free | 0 (Key) |
  | `rate` | 0 1/4, 1 1/8, 2 1/16, 3 1/32 | 2 (1/16) |
  | `length` (Steps) | 1–16 | 16 |
  | `gate` | %5–100 | %50 |
  | `root` | MIDI 24–96 | 60 (C3) |
  | her adım notası | −24…+24 yarım ton | 0 |
  | her adım `on` | 0 / 1 | 1 |

- `midiFxParamCount` 37'dir; `midiFxKnobCount` 5 olarak kalır. Böylece knob
  cihazları eskisi gibi tam beş değer yazar ve kayıtlı zincir metinleri bayt bayt
  aynı kalır. Yalnız sekanslayıcı 37 değer yazar.

### Kayıt

- `midiFx` proje alanı zaten base64 kodlu zincir metnidir; biçim
  `tür|bypass|değerler` olarak değişmedi. Sekanslayıcı satırı 37 virgüllü değer
  taşır.
- `decodeMidiFx` eksik değerleri varsayılanla doldurur, aralık dışındakileri
  kırpar; kısa ya da eski bir satır projeyi açılmaz yapmaz.
- Şema değişmedi (**v27**). Sekanslayıcı içermeyen projeler önceki derlemelerle
  aynı dosyayı üretir; eski projeler yeni derlemede aynı çalar.

### Zamanlama

- Adımlar şarkı ızgarasına, timeline'ın sıfırından sayılarak oturur:
  `stepSamples = rateBeats × 60 / BPM × sampleRate` ve
  `stepSample(n) = llround(n × stepSamples)`. Adım örneği bir öncekine eklenerek
  değil, adım numarasından hesaplanır; kesirli örnekte kayma birikmez.
- `process` bloğu release, olay ve adım sınırlarında bölünür. Aynı örnekte sıra
  **release → gelen olay → adım**'dır; adım kendi örneğine tam düşer (AGENTS.md
  kural 3). Bir loop ya da export aynı notaları aynı örneklerde yeniden üretir.
- **Key modu:** ilk tuş basıldığında desen, o andan sonraki ilk ızgara adımında
  1. adımdan başlar. Taban, tutulan en düşük notadır ve o notanın velocity'si
  kullanılır. Tüm tuşlar bırakılınca desen durur; seslenen nota gate'i kadar
  sürer. Yeniden basmak deseni yeniden başlatır.
- **Free modu:** yalnız transport çalarken çalar; taban `root` (velocity 100) ve
  desen indeksi mutlak ızgara adımının uzunluğa modülüdür, böylece desen barlarla
  hizalı kalır. Gelen notalar değiştirilmeden enstrümana geçer.
- Aynı anda tek nota seslenir; notanın kapanışı
  `at + max(1, llround(gate × stepSamples))` örneğidir. Gate %100'de bir sonraki
  adım aynı örnekte önce notayı kapatır.
- `allNotesOff`, `reset` ve `prepare` tutulan tuşları, sıradaki olayları ve
  seslenen notayı temizler. `setPosition` (seek) yalnızca bekleyen olayları atar
  ve ızgarayı yeni konuma hizalar; `NoteInstrument` sözleşmesinde notaları
  susturan çağrı `allNotesOff`'tur. Çalma sırasındaki seek ve loop sarma yolu
  (`ArrangementPlayer::applySeek`) önce `allNotesOff` çağırır, böylece desen
  sonraki ızgara adımından yeniden başlar. Stop/start devrinde clip'leri
  değişmeyen çalınan enstrüman bilerek seek edilmez; tutulan tuşlar korunur.
- Mod değişimi yeni bir kaynaktır: iç enstrüman susturulur, tuşlar ve desen
  durumu sıfırlanır. Böylece Free modda geçirilen bir nota asılı kalmaz ve mod
  değişirken tutulan tuş bayat bir desen başlatmaz. Rate değişimi yeni ızgaraya
  hizalar.

### Gerçek zamanlılık ve PDC

- Durum sabit boyutludur: 256 olaylık kuyruk ve 128 notalık tutulan tuş tablosu.
  `process` içinde allocation, kilit, syscall, dosya ya da log yoktur; kontrol
  değerleri blok başına bir kez atomik olarak okunur. Kuyruk dolarsa olay
  düşürülür, bellek ayrılmaz.
- `latencySamples()` her zaman iç düğümün değeridir; cihaz zincire eklenince
  PDC gecikmesi değişmez.

### Arayüz

- Browser → **MIDI effects** → **Step Sequencer** (`midifx:seq`). Fabrika
  presetleri diğer MIDI cihazlarıyla aynı bankadan gelir.
- Kart 37 hücre taşır: beş ayar hücresi ve 16 nota/on çifti. `DeviceCard`'ın iki
  sayfa mekanizması kullanılır: başlıktaki **STEPS** çipi ayarlar sayfası ile
  adım sayfasını değiştirir. Sekanslayıcı kartı adım sayfasında açılır; iki sayfa
  aynı genişlikte olduğu için zincir zıplamaz.
- Adım sayfasında her sütun bir adım numarası, yarım ton nota knob'u ve on/off
  anahtarı taşır. Preset çipi 8 fabrika desenini açar; karttaki `<` `>` okları
  desenler arasında geçer, `SHIFT`+ok kartı zincirde taşır. `juce::Button` bir
  basışta değiştirici geri çağrısından sonra düz `onClick`'i de çalıştırdığı için
  okların düz `onClick`'i boştur; yoksa tek tıklama deseni de değiştirip kartı da
  taşıyordu (gerçek pencerede görüldü; `sequencer_card_arrows_do_not_also_move_the_chain`
  sabitliyor). **Random** çipi
  tohumlu bir desen üretir: mod ve kök kullanıcının bıraktığı gibi kalır,
  rate/uzunluk/gate ile her adımın notası ve anahtarı çekilir, ilk adım her
  zaman çalar. Her ikisi de tek undo adımıdır. Bypass, kaldırma ve undo diğer
  cihazlarla aynı yoldan çalışır.
- "Step Sequencer" ve "Show or hide the 4x16 step sequencer" metinleri Almanca
  ve Türkçe çeviri dosyalarındadır.

### Fabrika presetleri

Straight 16ths, Octave Bounce, Minor Run, Major Arp, Pulse Bass, Offbeat Stabs,
Free Groove, Free Pulse. Key modundaki desenler çalınan notayı izler; Free
modundakiler C3'ten başlar.

## Sınırlar

- Swing, adım başına velocity, ratchet/olasılık ve adım başına ayrı uzunluk
  yoktur.
- Desen 16 adımdır; **Steps** yalnız kaç adımın döneceğini belirler, daha uzun
  desen yazılamaz.
- Aynı anda tek nota seslenir. Akor için cihazın arkasına Chord konabilir.
- Tempo motor kurulurken okunur; tempo değişimi motoru yeniden kurar
  (arpeggiator ile aynı).
- Key modunda gelen notalar duyulmaz; deseni başlatır ve kontrol eder. Free
  modunda desenin yanında olduğu gibi geçer.
- Zincir en fazla sekiz cihaz taşır; sekanslayıcı bunlardan biridir.

## Doğrulama

- `apps/m3/tests/midi_fx.cpp`, 10 sekanslayıcı testi:
  `midi_fx_sequencer_plays_its_steps_on_the_song_grid`,
  `midi_fx_sequencer_starts_after_the_first_key_and_follows_the_lowest_held_note`,
  `midi_fx_sequencer_off_steps_and_gate_leave_exact_gaps`,
  `midi_fx_sequencer_free_mode_follows_the_transport_and_passes_notes`,
  `midi_fx_sequencer_seek_starts_on_the_next_grid_step`,
  `midi_fx_sequencer_all_notes_off_clears_held_and_queued_notes`,
  `midi_fx_sequencer_longer_rate_and_shorter_length_wrap`,
  `midi_fx_sequencer_repress_starts_the_pattern_again`,
  `midi_fx_sequencer_mode_switch_releases_everything`,
  `midi_fx_sequencer_stores_all_thirty_seven_values`,
  `midi_fx_sequencer_random_pattern_is_seeded_and_stays_inside_the_knobs`,
  `midi_fx_sequencer_random_pattern_plays_its_on_steps_on_the_grid`.
- `apps/m3/tests/devices.cpp`: sekanslayıcı PhlySynth önünde ses üretir ve
  release'ten sonra susar; proje dosyası turunda 37 değer (bypass dâhil) korunur.
- Golden render hash'i değişmedi.
- Başsız `--ui-snapshot` ile adım sayfası görüldü: 16 nota/on sütunu, STEPS ve
  Preset çipleri, oklar, bypass ve kaldırma. **Gerçek pencerede tıklama, gerçek
  MIDI klavyeyle çalma ve kulak testi yapılmadı.**
