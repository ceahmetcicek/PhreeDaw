# 0037 — Proje örnekleme oranı (şema v11) ve ses ayarları

Durum: **Kabul edildi** (kullanıcı kararı, 25 Ekim 2026: "kendi oranını saklasın")

## Bağlam

Modeldeki tüm konumlar (clip start/length/offset, loop, fade, marker,
automation) sample cinsinden. Cihaz 48 kHz'e sabitti; oran seçilebilir olunca
aynı sayı farklı bir süre demek olur.

## Karar

- `Project::sampleRate` (8 000 – 384 000 Hz, varsayılan 48 000), yalnız
  `SetSampleRate` komutuyla değişir; komut tek başına hiçbir şeyi taşımaz.
- Şema **v11**: kökte zorunlu `"sampleRate"`. v1–v10 dosyalar 48 kHz sayılır.
- `makeSampleRateChange(project, hz)`: tek bir `CommandGroup` — oranı yazar ve
  her konumu yeni/eski oranla ölçekler; her şey **saniye** cinsinden yerinde
  kalır (tempo değişiminden farkı: audio clip'lerin length/offset'i de ölçeklenir).
- Uygulama kuralı: **proje oranı = cihaz oranı**. Proje açılırken ya da cihaz
  oranı değişince dönüşüm *transient* uygulanır (undo'ya girmez) ve kaydedilir.
  Audio havuzu dosyaları yeni orana yeniden çözer; dahili sesler yeniden üretilir;
  plugin host'ları durumları alındıktan sonra yeni ayarla yeniden açılır.
- FILE → Audio Settings: JUCE `AudioDeviceSelectorComponent` (cihaz türü, çıkış,
  0–2 giriş, oran, tampon). Seçim `%APPDATA%\PhreeDaw\audio-settings.xml`'de.

## Sonuçlar

- Oranlar arası gidip gelmek yuvarlama nedeniyle ±1 sample kaydırabilir.
- Export cihaz oranında yazar; ayrı export oranı (10.4) sonraki iş.
