# 0038 — Pattern clip offset, split / join

Durum: **Kabul edildi**

## Karar

- `Placement::offset` artık pattern clip'lerde de geçerli: içerik döngüsü
  `start - offset`'ten başlar (ArrangementPlayer `Clip::origin`). Şema değişmedi
  (offset v8'den beri kayıtlı; eski dosyalarda pattern offset'i 0).
- Pattern clip'i soldan kırpmak artık notaları yerinde tutar (audio gibi) ve
  içeriğin başına kadar geri uzatılabilir.
- Tempo değişimi pattern offset'ini de ölçekler (içerik beat cinsinden).
- `makeClipSplit(project, clip, at, newId)`: sol parça id'yi, fade-in'i ve
  session slot'unu korur; sağ parça yeni id, `offset += sol uzunluk`, fade-out,
  slot yok (scene −1). Çalma birebir aynı kalır (test: render karşılaştırması).
- `makeClipJoin`: yalnız bir split'in bıraktığı durumu birleştirir (aynı içerik,
  bitişik, sürekli offset, aynı loop ve gain).
- UI: CTRL+E playhead'te böl, CTRL+J sonrakiyle birleştir; clip sağ tık menüsü.

## Sınırlar

- Bölünen pattern parçaları aynı pattern'i paylaşır: piano roll'da nota
  düzenlemek iki parçayı birden değiştirir.
- Session View (ClipLauncher) offset'i yok sayar (arka planda, ADR yok).
- Plugin enstrümanında bölme noktasını geçen nota sol parçanın sonunda kesilir.
