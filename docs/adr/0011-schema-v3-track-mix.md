# 0011 — Şema v3: track gain / pan / mute / solo

Durum: **Kabul edildi** (M2 kapanışı)

## Karar

- `Track` artık dört miks alanı taşır:

  ```cpp
  double gainDb = 0.0;   // -60 .. +6 dB
  double pan = 0.0;      // -1 .. +1
  bool mute = false;
  bool solo = false;
  ```

- Her alanın kendi komutu vardır: `SetTrackGain`, `SetTrackPan`,
  `SetTrackMute`, `SetTrackSolo`. UI doğrudan alan yazmaz; komutlar
  `UndoStack` üzerinden çalışır ve reddedilen değer (NaN, aralık dışı,
  bilinmeyen track) projeyi değiştirmeden komutu düşürür.
- **Solo semantiği:** herhangi bir track solo ise yalnızca solo track'ler
  duyulur. `mute` her zaman kazanır: mute+solo bir track sessizdir. Mute
  `-inf dB` diye özel bir sayıyla değil, ayrı bir boolean ile temsil edilir.
- Efektif kazanç tek yerde hesaplanır: `m1::Session::applyTrackGains()`.
  Canlı oturum, export ve (seçili kanal üzerinden) MIDI izleme aynı kuralı
  kullanır. `GainNode` 5 ms rampası sayesinde mute/solo/level değişimi
  tıklamaz; graph yeniden kurulmaz.
- `.phd` **schemaVersion 3** olur. Track nesnesine `gainDb`, `pan`, `mute`,
  `solo` eklenir. Okuyucu 1, 2 ve 3'ü kabul eder: v1 → 4/4 + varsayılan miks,
  v2 → metre var + varsayılan miks. v3'te alanlar zorunludur ve doğrulanır.
- Golden fixture v2 olarak kalır; v2 okuma yolu varsayılan miksle açtığı için
  golden render hash'i değişmez (`d3ba07cd1e41de87`).

## Neden

- Miks, pattern'in veya oturumun değil **projenin** parçasıdır: kaydedilip
  yeniden açıldığında aynı gelmeli ve undo edilebilmelidir. UI'ya özel bir
  yan alan (patterns gibi) bu iki şartı da karşılamaz.
- Şema sürümünü artırmak, eski binary'lerin v3 dosyayı sessizce yanlış
  okumasını engeller; v2 dosyaların varsayımla açılması ise additive ve
  geri dönüşü pahalı olmayan bir geçiştir.
- Mute/solo'yu gain'e UI'da çevirmek, aynı bilgiyi iki yerde tutmak olurdu;
  model doğru kaynak, Session efektif değeri türetir.

## Sonuçları

- `model/include/phree/model/Project.h`, `Commands.h`, `src/Project.cpp`,
  `src/Commands.cpp`, `src/Persistence.cpp`, `tests/*`.
- `apps/m1` — `Session::build()` projedeki miksi alır; `setTrackGainDb`,
  `setTrackPan`, `setTrackMuted`, `setTrackSoloed` canlı güncelleme sağlar.
- `apps/m2` — kanal satırında level/pan slider'ları ve M/S düğmeleri; bir
  sürükleme tek undo adımıdır (drag sırasında ses canlı, komut bırakınca).
- Export ve canlı MIDI izleme aynı miks değerlerini uygular.
- Sınır: kanal ekleme/silme ve sampler seçimi hâlâ yok; rack dört sabit
  kanaldır. Bu ADR yalnızca var olan kanalların miksini kapsar.
