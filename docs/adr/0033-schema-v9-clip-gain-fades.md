# 0033 — Şema v9: clip gain ve fade'ler, browser araması

Durum: **Kabul edildi**

## Karar

- **`model::ClipMix { gainDb, fadeIn, fadeOut }`** her clip'te (`Clip::mix`).
  Gain −60..+12 dB, fade'ler sample cinsinden ≥ 0. Model fade'leri clip
  uzunluğuna bağlamaz: trim bir clip'i asla geçersiz yapmaz; çalma sırasında
  fade'ler uzunluğa sıkıştırılır (toplam uzunluğu aşarsa her biri yarıya).
- Değişiklik yalnız **`SetClipMix`** komutuyla (tek undo adımı).
- **Şema v9:** her clip'te zorunlu `"mix": { "gainDb", "fadeIn", "fadeOut" }`.
  v1–v8 clip'ler nötr mix ile açılır; geçersiz değer dosyayı reddeder.
- **Motor:** `AudioClipNode` segmenti doğrusal gain ve fade uygular; fade
  hiçbir zaman 32 sample'lık tık önleyiciden kısa değildir. Bu dilimde
  **yalnız audio clip'ler**; pattern clip'ler mix'i yok sayar.
- **UI:** audio clip'in üst kenarında, her fade'in bittiği yerde bir tutamaç;
  sürüklemek fade uzunluğunu ayarlar (snap yok), bırakınca `SetClipMix`.
  Fade'ler gölge + eğim çizgisiyle çizilir, 0'dan farklı gain sağ altta
  yazar. Clip'e **sağ tık** menüsü: gain ön ayarları (+6…−12 dB), "Reset
  fades", pattern clip'te "Edit notes", her clip'te "Delete clip".
- **Browser araması:** panel başlığında arama kutusu (250 ms gecikmeli).
  Eşleşen enstrümanlar ve PLACES altında **özyinelemeli** eşleşen ses/MIDI
  dosyaları düz bir sonuç listesinde gösterilir; tarama arka plan iş
  parçacığında, en fazla 300 sonuç / 50 000 ziyaret; yeni arama eskisini
  iptal eder. Tüm kelimeler (büyük/küçük harf duyarsız) eşleşmeli. ESC aramayı
  temizler, normal ağaç açık/kapalı durumuyla geri gelir. Sonuçlar normal
  öğeler gibi sürüklenir/önizlenir.

## Bilinçli sınırlar

- Fade eğrisi yalnız doğrusal; eğri şekli seçimi yok.
- Gain serbest değil, menüden ön ayar (sürüklemeyle gain sonraki iş);
  dalga formu gain'e göre ölçeklenmiyor.
- Pattern clip'lere gain/fade uygulanmıyor.
- Arama sonuçları dosya adına göre; etiket/meta veri yok.

## Sonuçları

- Model: `ClipMix`, `isValid (ClipMix)`, `Project::setClipMix`,
  `SetClipMix`, `Persistence` v9 (+ "1 to 9" mesajları). Test: v9 round-trip,
  geçersiz gain/fade/bilinmeyen clip reddi, undo, negatif fade'li belge reddi.
- M3: `AudioClipNode` (gain/fade), `ArrangementPlayer` (mix → segment),
  `ArrangementView` (fade tutamaçları, `onClipMixEdited`, `onClipMenu`),
  `MainComponent` (`applyClipMix`, `showClipMenu`), `BrowserPanel` (arama).
  Test: −6 dB gain, fade ortası değerleri, fade-out sonu.
