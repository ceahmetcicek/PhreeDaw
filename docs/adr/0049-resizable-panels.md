# 0049 — Panel kenarları sürüklenebilir (browser, detail, lane yüksekliği, mixer şeridi)

Durum: **Kabul edildi** (kullanıcı: "bazı şeyler de resizable olmalı sanki", ardından
kapsam sorusuna "Hepsi + mixer şerit genişliği").

## Sorun

Her ölçü sabitti: browser 210 px, detail şeridi pencerenin üçte biri (piano roll
açıkken yarısı), arrangement lane yüksekliği ızgarayı eşit bölen formül (24–86),
mixer şeridi sığdıran formül (48–96). Uzun track adları, kalabalık insert zinciri
ya da 4 kanallı bir projede boş ekranla çalışmak mümkün değildi.

## Karar

Dört ayırıcı (seam) sürüklenebilir. Hepsi aynı davranışı paylaşır: **görünen çizgi
1 px, tutulabilir alan geniş** (12 px; mixer'da boşluk + iki yana 2 px), üzerine
gelince accent renge döner ve imleç yön oku olur.

| Kenar | Sürükleme | Sınır |
|---|---|---|
| Browser'ın sağ kenarı | yatay | 140–460 px (pencere darsa timeline'a 320 px kalacak şekilde) |
| Detail şeridinin üst kenarı | dikey (yukarı = daha uzun) | 140 px – (gövde − 150 px) |
| Track header'ları arasındaki dikiş | dikey | lane yüksekliği 24–200 px, `0` = sığdır; ayrıca altındaki drop şeridine 30 px kalacak şekilde sınırlı |
| Mixer'da şeritler arası boşluk | yatay | 48–160 px, ama master'ı ekrandan itmeyecek kadar (`fits`) |

- **Ayrı bileşen, tek kullanım yeri değil:** `MainComponent::SplitHandle` iki eksen
  için tek sınıf; ekran koordinatıyla delta bildirir, çünkü tutamaç sürükleme
  sırasında kendisi hareket eder — kendi yerel koordinatı deltayı bozar.
- **Ölçüler `settings.txt`'ye yazılır** (tema ile aynı dosya, aynı yedek yol):
  `browserWidth`, `detailHeight`, `laneHeight`, `stripWidth`. Ayar dosyası yoksa
  eski otomatik davranış aynen sürer; `0` "otomatik" demektir.
- **Lane sürüklemesi yalnız header sütununda**: lane içinde sürükleme clip taşımak
  / trim etmek demek, ikisi çakışamaz. Dikiş bandı ±5 px: chip'ler 5 px içeride
  olduğu için oraya başka bir şey denk gelmiyor.
- **Mixer'da şerit genişliği tek değer**: boşluk sürüklemek bütün şeritleri
  büyütür/küçültür (Ableton'da da öyle). Genişlik `fits` ile sınırlanır, yoksa
  master panelin dışına düşerdi.
- **Çift tıklama = varsayılana dönüş**: dört dikiş de çift tıklamada o paneli
  düzenin seçtiği boyuta döndürür (browser 210 px, detail `0` = otomatik,
  lane `0` = ızgaraya sığdır, mixer şeridi `0` = sığdıran genişlik). Sürükleyip
  kötü bir boyuta getiren kullanıcı için tek çıkış yolu bu; yeni bir düğme yok,
  çünkü tutamak zaten orada. Değişiklik olmadıysa hiçbir şey yazılmaz.

## Reddedilenler

- **Settings ekranına sayı alanları koymak:** doğrudan manipülasyon daha hızlı ve
  keşfedilebilir; sayı alanı ekstra bir gezinme katmanı olurdu.
- **Her yere sürükleme:** lane içinde clip gesture'ları var, çakışma kaçınılmaz.
- **Pencere içi sabit çarpan (zoom slider):** hangi paneli büyüttüğünü söylemez.

## Sınırlar

Bu etkileşimler GUI kodu olduğu için başsız testle kapsanmıyor; gerçek pencerede
denendi (HANDOFF §44). Yazma tarafı bu ortamda doğrulanamadı: uygulama profile
(`%APPDATA%/PhreeDaw`) yazamıyor — proje kaydıyla aynı, belgelenmiş sınır; bu yüzden
durum satırı "layout: not remembered (no writable settings folder)" der. Okuma
tarafı elle yazılmış bir `settings.txt` ile doğrulandı (300 px browser, 70 px lane,
300 px detail, 70 px şerit uygulandı).
