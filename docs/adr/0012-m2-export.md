# 0012 — M2 export: dört bar + kuyruk, 48 kHz / 24-bit WAV

Durum: **Kabul edildi** (M2 çıkış koşulu)

## Karar

- `EXPORT` düğmesi pattern'in **dört barını** 48 kHz / 24-bit stereo WAV
  olarak yazar. Dosya seçici varsayılan olarak proje adını `.wav` ile önerir.
- Süre projenin metresi ve temposundan hesaplanır; sonuna **1 saniye
  kuyruk** eklenir, böylece dört barın son vuruşundaki kick/bass kesilmez.
  Dosya adı ne olursa olsun uzunluk sample-exact'tır (testte doğrulanır).
- Render, canlı oturumdan **ayrı, taze bir `m1::Session`** üzerinde çalışır.
  Audio callback durmaz, transport/seek canlı sesi etkilemez; cihazın o anki
  örnekleme hızından da bağımsızdır.
- İçerik `makePatternContentForProject(48 kHz, pattern_, project_)` ile
  yeniden üretilir; proje track'lerinin gain/pan/mute/solo değerleri
  `Session::build()` üzerinden uygulanır.
- 24-bit PCM, 2 kanal; WAV yazımı JUCE `WavAudioFormat` ile yapılır. Hata
  durumunda yarım dosya silinir ve durum satırında hata gösterilir.

## Neden

- M2'nin çıkış koşulu "dört barlık bir beat kurup export edebiliyorsun".
  Dört bar, pattern'in 16 step'lik bir döngüsünün dört kez çalınmasıdır.
- Kuyruk, bir bounce'un dinlenebilir olması için gerekli; loop dosyası
  isteyen kullanıcı bunu bir sonraki export seçeneğinde alabilir.
- 48 kHz sabit, proje içeriğinin üretildiği hızdır ve cihaz seçiminden
  bağımsız deterministik bir bounce verir.

## Sonuçları

- `apps/m2/src/M2Export.*` — offline render + WAV yazımı.
- `MainComponent::chooseExportFile()` / `exportToFile()` — dosya seçici ve
  durum mesajı.
- `apps/m2/tests/main.cpp` — dosya gerçekten açılıyor mu, 48 kHz/24-bit
  stereo mu, uzunluk sample-exact mı, mute sessizlik mi, solo/duck ve gain
  bounce'a yansıyor mu.
- Canlı MIDI izleme export'a girmez; export yalnızca modeldeki pattern'i
  çalar. Daha uzun/kısa süre, loop export ve normalize seçenekleri M6'nın
  export işidir.
