# 0054 — Sampler: ses dosyasını track'e enstrüman yap (Simpler gibi)

Durum: **Kabul edildi** (kullanıcı: "sample'ı sürükle bırak, C3'e basınca çalsın, Ableton gibi")

- Enstrüman anahtarı `sample:<mutlak yol>`; şema değişmedi (enstrüman zaten metin).
  `maxInstrumentKeyBytes` 128 → 4200 (yol sığsın).
- Bir ses dosyasını (browser'dan ya da Explorer'dan) **track başlığına** bırakmak
  track'i o sample'ın sampler'ı yapar (lane'e bırakmak eskisi gibi audio clip).
  Tek undo adımı; track adı otomatiksa sample'ın adını alır.
- Kök nota **MIDI 60 = C3** (Ableton adlandırması): C3 orijinal perde, diğer
  notalar `2^((n-60)/12)` hızında. Mevcut `SamplerNode` kullanılır; piano roll,
  ekran klavyesi ve MIDI klavye aynı yoldan çalar.
- Dosya cihaz hızında bir kez çözülür (en çok 2 dk); dosya yoksa track sessiz
  kalır, proje yine açılır.
- Piano roll ve ekran klavyesi artık Ableton gibi adlandırır: MIDI 60 = **C3**.

## Sınırlar
- One-shot: nota bırakılınca kesilmez (Simpler'ın "classic/gate" modu, ADSR,
  start/end, loop, kök nota seçimi yok). Çoklu sample (multisampling) yok.
- Session View sampler'ı çalar (aynı bank) ama plugin'ler gibi sınırlar geçerli.
