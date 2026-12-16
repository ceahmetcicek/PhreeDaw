# 0070 — PhlySynth dahili enstrüman

Durum: **Kabul edildi**

- PhlyAudio'nun `SynthEngine`'i (AGPLv3, aynı yazar) `third_party/phly_core`'a
  kopyalandı: `SynthEngine`, `SynthVoice`, `SynthArp`, `SynthRandomizer`,
  `SynthFilterDsp.h`, `PhlySynthOsc.h`, `AnalogEnvelope.h`, `SpectrumTap.h`.
  ADR 0043'teki "Synth hariç" kararı kullanıcı isteğiyle kaldırıldı (Nest hâlâ yok).
- Anahtar `phlysynth`; `InstrumentBank::keys()` listesinde (tarayıcı, track menüsü,
  yeni track menüsü). Bank girdisi sessizlik; sesi `SynthInstrumentNode` üretir.
- `SynthInstrumentNode`: nota olayları örnek numarasıyla sıralı kuyrukta,
  her blokta `prepare`'da ayrılmış `MidiBuffer`'a tam ofsetleriyle yazılır
  (kural 3). Yama `SynthControls` atomiklerinden blok başına, yalnız değişen
  değerler motora kopyalanır. `ScopedNoDenormals` motorun `render`'ında.
- Yama `Track::pluginState` içinde "id=değer" satırları, yalnız varsayılandan
  farklı olanlar. Şema değişmedi.
- Cihaz kartı: 24 parametrelik alt küme (dalgalar, seviyeler, filtre + zarf, amp
  ADSR, unison, glide, output), sampler kartıyla aynı yuvada. Knob tek undo adımı.
- Presetler: PhlySynth fabrika listesi (Init, Analog Core, klasikler, Bass, Lead,
  Pad, Keys, Pluck, Brass, FX, Sequence, Surprise Me) track sağ tık →
  *PhlySynth preset*. Değerler `apps/m3/src/SynthPresets.cpp`'ye taşındı.
- Kart başlığında **< >** presetler arasında gezer (dokunulmamış preset metniyle tanınır,
  düzenlenmişse son seçilenden devam eder); başlık preset adını gösterir, düzenlenince " *".
- **FX**: PhlySynth'in FX sekmesinin karşılığı track'in insert zinciri; düğme aynı
  "Add to the chain" menüsünü açar (PhreeDaw cihazları + VST3), efekt synth'ten sonra gelir.
- Kart başlığında **Preset** (aynı menü) ve **Random** (yeni rastgele ses) düğmeleri.
- RANDOM: preset menüsünün altında *Random preset*, *Randomize sound*, *Vary sound
  (small/more)* — PhlySynth'in `SynthRandomizer`'ı; çıkış seviyesi korunur, tek undo adımı.
  P: Randomize sound kartın değerlerini değiştirdi.
- Test: `phlysynth_starts_on_the_note_sample_and_presets_load` (300. örnekteki
  nota öncesi tam sessizlik, sonrası ses; her preset 8 blok sonlu; yama metni
  turu). P: tarayıcıda PhlySynth, MIDI track'e çift tık → kart göründü.
- Sınır: kulakla dinlenmedi; kartta olmayan parametreler (LFO, mod matrisi,
  arp/seq) yalnız presetle gelir; PhlySynth parametre otomasyon şeridi yok;
  motor 8 ses; arp/seq transport'a bağlı değil (motor varsayılan 120 BPM).
