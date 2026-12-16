# 0121 — Pluck, WaveFM, PhlyWave ve Granular kaldırıldı

Durum: **Kabul edildi ve uygulandı** (9 Kasım 2026, sahip: "şu enstrümanları da
kaldıralım ya kickmiş pluckmış ... plyhsynth dursun. sampler dursun ... iki tane wave
var onlar da gereksiz. ben phlyaudio için wavetable synth yapacam onu koyarız buraya";
seçenek: Drum Rack ve Multisample kalsın). ADR 0100, 0101, 0108 ve 0117'nin yerini alır.

## Karar

- Dahili enstrüman listesi artık yalnızca **PhlySynth**, **Drum Rack** ve
  **Multisample**. **Sampler** listede değildir; bir ses dosyasını kanala bırakmak
  (ya da tarayıcıda çift tıklamak) onu yapar.
- Kod ve testleriyle silindi: Pluck (`pluck`, ADR 0100), Granular (`grain:<yol>`,
  ADR 0101), WaveFM (`wavefm`, ADR 0108), PhlyWave (`phlywave`, ADR 0117; `phly_core`
  içindeki WaveEngine / WaveVoice / WaveTable dahil) ve tarayıcıdaki
  `instrumentpreset:` / `wavepreset:` satırları.
- Kick / Snare / Hat / Bass (`kick`, `snare`, `hat`, `bass`) bankada kalır ama hiçbir
  listede görünmez: golden render projesi (`tests/projects/golden.phd`) ve eski
  dosyalar onlarla çalar. Golden hash değişmedi.
- Wavetable yeri PhlyAudio için yazılacak yeni synth'e ayrıldı; o geldiğinde yeni bir
  ADR ile eklenir.

## Eski projeler

Yükleme sırasında `retireRemovedInstruments` (SessionContent) çalışır, `upgradeLegacyDemo`
gibi atılan bir geçmişte:

- `pluck`, `wavefm`, `phlywave` kanalları **boş enstrüman** olur (klipler kalır, ses yok);
- `grain:<yol>` kanalı **`sample:<yol>`** olur: aynı dosyayı Sampler çalar;
- ikisinde de eski `pluginState` silinir (yeni çalanın ayarı değildir).

Bilinmeyen bir anahtar projeyi açılmaz yapardı (`contentFromProject`); bu dönüşüm o
yüzden zorunludur. Test: `removed_instruments_load_as_sampler_or_nothing`.

## Sonuç

- Kanal sesi devralan testler (`carry_voices.cpp`) Pluck yerine uzun release'li
  Sampler'la ölçer; ölçtükleri şey (yeniden kurulumda seslerin kesilmemesi) aynı.
- `bit_identity.cpp` yalnızca Granular ve WaveFM'i sabitliyordu; dosya silindi.
  PhlySynth sabitleri `devices.cpp`'de kalır.
- Şema değişmedi (27).
