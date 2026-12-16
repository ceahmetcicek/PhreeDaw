# 0059 — Stem export

Durum: **Kabul edildi**

- FILE → *Export Stems (one file per track)...* bir klasör sorar; her normal track
  için projenin bir kopyasında yalnız o track solo yapılır ve tam miks yoluyla
  (insert'ler, otomasyon, send'ler, PDC) offline render edilir:
  `<proje> - NN <track adı>.wav`, 24-bit, cihaz hızı, 2 s kuyruk.
- Solo yalnız kopyada; projeye ve undo'ya dokunmaz. Track'in beslediği return/bus
  sesi o stem'e dahildir, böylece stem'lerin toplamı miksi verir (test: toplam = miks).
- Sınır: bus/return'lar ayrı stem olarak yazılmaz; bit derinliği/oran seçimi yok.
