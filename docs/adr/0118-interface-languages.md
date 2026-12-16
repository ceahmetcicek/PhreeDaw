# 0118 — Arayüz dilleri: İngilizce, Türkçe, Almanca

Durum: **Kabul edildi** (4 Kasım 2026, sahip: "düz Türkiye Türkçesi, İngilizce, Almanca yeter şimdilik")

## Karar

- Kaynak dil İngilizce: koddaki yazılar İngilizce kalır ve JUCE'un `TRANS()` /
  `juce::translate()` çağrısından geçer. Çeviri yoksa İngilizce görünür, yani eksik
  bir satır hiçbir şeyi bozmaz.
- Çeviriler JUCE'un `LocalisedStrings` biçimindeki iki dosyada durur:
  `apps/m3/assets/lang/tr.txt` ve `apps/m3/assets/lang/de.txt`
  (`"Play" = "Çal"` satırları). Dosyalar exe'ye gömülür (`phree_m3_assets`), kurulumda
  ayrı dosya yoktur.
- Dil **Settings** penceresinden seçilir: English / Deutsch / Türkçe. Seçim uygulama
  ayarlarında saklanır, **yeniden başlatınca** geçerli olur. Canlı geçiş her bileşenin
  yazısını yeniden kurmayı gerektirir; bunun bedeli bu aşamada karşılanmaz.
- Değişken içeren yazılar birleştirilerek değil, yer tutucuyla yazılır:
  `TRANS ("{count} key(s) of your own")` ve sonra `.replace ("{count}", ...)`. Dillerde
  kelime sırası farklıdır, parçalı birleştirme çevrilemez.

## Çevrilmeyenler

- Kimlik görevi gören adlar: preset adları (ada göre çözülüyor, ADR 0115), parametre
  kimlikleri, dosya biçimleri, proje dosyasındaki her şey.
- Cihaz ve marka adları: PhlySynth, PhlyWave, Pluck, VST3, WASAPI.
- Komut satırı çıktıları, günlükler, test çıktıları.
- `shortcuts.txt` içindeki JUCE tuş adları (ADR 0062): dosya dil değişince bozulmamalı.

## Sınırlar

- Yazı tipi Manrope; Latin alfabesini tam karşılıyor (ç, ğ, ı, İ, ö, ş, ü, ä, ß dâhil).
  Başka alfabe (CJK, Arapça) bu aşamada yok: yeni yazı tipi, Arapça için sağdan sola
  yerleşim gerekir.
- Almanca yazılar İngilizceden uzundur; dar düğme ve çiplerde kesilme `--ui-snapshot`
  ile kontrol edilir, gerekirse kısa karşılık seçilir.
- Türkçe büyük/küçük harf: `toUpperCase()` dile bakmaz (i → I, İ değil). Büyük harfle
  gösterilen başlıklar çeviri dosyasında hazır büyük yazılır, kodda çevrilmez.

## Doğrulama

- Bir test, kaynaktaki her `TRANS ("...")` yazısının iki dosyada da bir karşılığı
  olduğunu, dosyalarda kaynakta artık olmayan satır kalmadığını ve her çevirinin
  kaynağındaki yer tutucuları (`{count}` gibi) aynen taşıdığını denetler.
- Türkçe çeviri sahip tarafından okunur; Almanca çeviri yayın öncesi bir Almanca
  konuşana gösterilir.
