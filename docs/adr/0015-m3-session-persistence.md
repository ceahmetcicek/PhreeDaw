# 0015 — M3 session kalıcılığı: model JSON + deterministik içerik bankası

Durum: **Kabul edildi** (M3)

## Karar

- M3 oturumu tek bir dosyaya otomatik kaydedilir:
  `%APPDATA%\PhreeDaw\M3.phd`. Dosyada yalnız `model::serialise(Project)`
  çıktısı vardır; bugünkü şema v4'tür (ADR 0018 follow action alanlarını
  ekledi). İçerik bankası bu dosyaya yazılmaz.
- Kayıt, her başarılı model komutundan sonra yapılır: arrangement taşıma/trim,
  clip oluşturma/silme, launch quantize değişimi, undo ve redo. Ayrı bir
  SAVE/OPEN düğmesi yoktur; M3 tek bir demo projesi üzerinde çalışır.
- **İçerik bankası dosyaya yazılmaz.** Demo içeriği deterministiktir:
  `makeSessionBank(sampleRate)` her çağrıda aynı sample ve nota pattern'lerini
  üretir; içerik id'si `100 + track * 10 + scene` ile sabittir. Yüklemede bank
  yeniden üretilir ve modeldeki content id'leri bu bankaya çözülür.
- Yükleme doğrulanır: tam `numSessionTracks` track, her clip'in content id'si
  bankada var, `launch.scene` `[-1, numSessionScenes)` aralığında, her track'in
  tüm clip'leri aynı sample'ı kullanıyor ve placement'lar geçerli. Herhangi biri
  tutmazsa dosya **reddedilir**, demo proje açılır ve durum satırı nedeni
  gösterir. Geçersiz dosya ilk düzenlemeye kadar korunur, sonra üzerine yazılır.
- Kayıt `juce::File::replaceWithText` ile doğrudan yapılır; atomik temp+rename
  değildir (M2'deki proje yazımıyla aynı sınır). Yazma başarısızsa durum satırı
  hatayı gösterir, düzenleme modelde kalır.

## Neden

M3'te yapılan düzenlemeler (taşıma, trim, oluşturma, silme, quantize) kapanınca
kayboluyordu; bu, dilimin en görünür eksiğiydi. Model zaten tüm clip verisini
(`contentRef`, `placement`, `loop`, `launchProps`) ve track miksini JSON olarak
round-trip ediyor. İçeriği ayrıca yazmak, sample'ları ikili bir kaba gömmek ve
şemayı büyütmek gerekirdi; M3 demo içeriği ise koddan deterministik olarak
üretilebiliyor.

M2'nin `"patterns"` string alanı burada yeniden kullanılamaz: M2 dört kanallı
step pattern'ini düz metin olarak saklıyor, M3 ise 4×4 farklı içerik (sample +
nota listesi) kullanıyor ve bunların hiçbiri model şemasında birinci sınıf
nesne değil.

## Bilinçli sınırlar

- Tek oturum, tek dosya: `OPEN FILE` / `SAVE AS` yok. M2'nin seçtiği proje
  dosyasıyla karışmaz (`Untitled.phd` ayrı kalır).
- Dosyada sample rate yoktur; placement'lar sample cinsindendir. Aynı dosya
  farklı cihaz hızında açılırsa zamanlama kayar (proje genelinde bilinen sınır).
- Content id'leri demo üretecinin id'leridir. Gelecekte kullanıcı içeriği
  eklendiğinde içerik birinci sınıf model nesnesi olmalı ve şema sürümüyle
  taşınmalıdır; bu ADR o işi kapsamaz.
- `replaceWithText` atomik değildir; yazma sırasında çökme yarım dosya bırakır.
  Yükleme bunu reddedip demo açar, ama önceki oturum kaybolur.
- Kayıt otomatiktir; "kaydetmeden çık" veya geri dönüş yoktur.
- Undo geçmişi diske yazılmaz; yeniden açılışta boş başlar.

## Sonuçları

- `SessionContent` — `makeSessionBank()` (bank'ı projeden bağımsız üretir) ve
  `sessionProjectIsPlayable()` (yükleme doğrulaması).
- `makeSessionProject()` artık bank'ı `makeSessionBank()` üzerinden kurar; demo
  içeriği tek yerde üretilir.
- `MainComponent` — `sessionFile()`, `loadSessionOrDemo()`, `saveSession()`;
  açılışta geçerli dosya yüklenir, her düzenlemeden sonra kaydedilir.
- `m3_unit` — JSON round-trip + bank yeniden kurma, düzenlemelerin kayıt/yükleme
  sonrası korunması, bozuk content id / scene / track sayısının reddi.
- Gelecekte gerçek proje dosyası (içerik dahil) geldiğinde bu ADR ve demo id
  varsayımı güncellenmelidir.
