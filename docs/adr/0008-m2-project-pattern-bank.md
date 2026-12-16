# 0008 — Pattern bankasını proje dosyasına gömmek

Durum: **Kabul edildi** (M2 UI shell)

## Karar

- M2 pattern bankası artık global `%APPDATA%\PhreeDaw\patterns.txt` yerine
  geçerli `.phd` proje dosyasında yaşar.
- `.phd` belgesi model projesinin JSON'udur; kök nesneye bir de `"patterns"`
  string alanı eklenir. Alanın içeriği mevcut `phreedaw-patterns 1` metin
  formatıdır; böylece `PatternStore` doğrulaması ve testleri aynen kullanılır.
- Model parser bilinmeyen kök alanları yok saydığı için M1 aynı dosyayı açıp
  render edebilir. `"patterns"` alanı olmayan eski `.phd` dosyaları varsayılan
  dört slotlu bankayla açılır.
- M2 varsayılan projeyi `%APPDATA%\PhreeDaw\Untitled.phd` olarak otomatik
  kaydeder. `OPEN FILE` / `SAVE AS` başka bir proje seçer; otomatik kayıt
  seçili proje dosyasına devam eder.
- Proje yüklenirken dört track ve yalnızca pattern clip'leri kabul edilir;
  track başına birden fazla content id reddedilir. Bu, M2'nin dört kanallı
  editörüne uymayan bir modelin sessizce yanlış çalmasını engeller.
- Eski `patterns.txt` varsa ve varsayılan proje yoksa bir kez okunur, yeni
  proje dosyasına yazılır. Eski dosya silinmez.

## Neden

- Pattern'lerin proje başına olması gerekir: aynı makinede iki farklı proje
  açıldığında global banka birbirine karışmamalı.
- `model::Project` şemasını hemen büyütmek yerine proje belgesine uygulamaya
  özel bir alan eklemek, M1 modelini ve onun golden/render testlerini
  değiştirmeden M2'yi ilerletir.
- Pattern metnini tek bir string olarak gömmek, mevcut katı parser'ı yeniden
  kullanır; yeni bir JSON şeması ve ikinci bir parser doğurmaz.

## Sonuçları

- `apps/m2/src/M2ProjectFile.*` — model JSON'una `patterns` alanını ekleyen
  ve eksik alanı varsayılan bankayla karşılayan belge katmanı.
- `apps/m2/src/MainComponent.*` — varsayılan proje, otomatik kayıt,
  `OPEN FILE` / `SAVE AS`, proje doğrulama ve eski dosya migrasyonu.
- M1 `.phd` dosyaları hâlâ geçerli; M2'nin yazdığı dosyalar da M1'de model
  olarak açılır (pattern bankası M1 tarafından kullanılmaz).
- Bu geçici bir sınır: pattern'ler ileride birinci sınıf model nesnesi
  olduğunda `"patterns"` alanı şema sürümüyle taşınmalı ve M1/M2 aynı
  doğrulamayı paylaşmalıdır.
