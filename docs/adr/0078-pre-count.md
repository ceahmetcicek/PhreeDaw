# 0078 — Pre-count (kayıttan önce sayma)

Durum: **Kabul edildi** — model/motor testi var, pencerede denenmedi.

## Sorun

Metronom var (ADR 0050) ama kayda girerken saymıyor: `REC`'e basıldığı anda take
başlıyor, ilk vuruş çalınmadan yazılmış oluyor. Kullanıcı ya boş bir bar bırakıp
sonra kırpmak zorunda ya da ilk vuruşu kaçırıyor.

## Karar

- **Pre-count, kayıt noktasının *önündeki* barlardır.** Playback `N` bar erken
  başlar, metronom o barları çalar, take ise kayıt noktasında açılır. Yani
  sayılan barlar duyulur ama **yazılmaz**.
- **Take'in kapısı punch'ınkiyle aynı mekanizmadır** (ADR 0076): ses thread'i
  bloğu `gateStart`'ta örnek hassasiyetinde keser, `gateEnd` yoktur (take açık
  kalır). Yeni bir zaman kavramı, ikinci bir işaretçi ya da ayrı bir sayaç yok.
- **Sayılan barlar take'e girmez** çünkü yazıcılar gate'e kadar hiç yazmaz;
  take'in yerleşimi de `gateStart - latency` olduğu için tam kayıt noktasına
  oturur.
- **Kapı açık uçlu olabilir.** `sliceTakeBlock` eskiden `gateEnd <= gateStart`
  durumunu "pencere bitti" sayıyordu; pre-count take'inin bitiş noktası yok,
  bu yüzden `gateEnd < 0` artık "kapanmayan pencere" demek: take başlar ve
  kullanıcı durdurana kadar yazar. Punch her zaman bir çıkış noktası taşır,
  davranışı değişmedi.
- **Zaman çizgisinin başında yer yoksa kayıt noktası kayar, pre-count kısalmaz.**
  `planCountIn` yerleşimi hesaplar: `seek = max(0, record - countIn)`,
  `gate = seek + countIn`. Playhead 0'da 1 bar pre-count → çalma 0'dan başlar,
  take 1. barın başında açılır. Aksi hâlde (pre-count'u kırpmak) en çok
  ihtiyaç duyulan yerde, projenin başında, özellik sessizce kaybolurdu.
- **Punch'ta kayıt noktası oynamaz**: bölge kullanıcının işaretlediği yerdir, o
  yüzden orada kısalan pre-count'tur ve durum satırı bunu söyler.
- **Yalnız dururken başlayan kayıtta sayılır.** Transport zaten çalıyorsa take
  playhead'de başlar; geriye sarma kullanıcının duyduğu müziği tekrarlatırdı.
- **Arayüz:** ayrı bir çip yok (transport satırı dolu). `CLICK` düğmesine **sağ
  tık** → `Count-in: off / 1 bar / 2 bars`. Seçim `click=` gibi ayar dosyasına
  yazılır (`count-in=`), projeye değil: bu bir tercih, proje verisi değil.
  `MenuTextButton` bunun için var: `TextButton` yalnız sol tık bildirir.
- Bar uzunluğu metreden gelir (`numerator * 4 / denominator` çeyrek nota,
  `Project.h`), tempo projeden; 6/8'de bir bar üç çeyrek notadır.

## Doğrulama

Model/motor testi: `count_in_plays_before_the_record_point_and_is_never_recorded`
(yer varken seek/gate, yer yokken kayma, yarım yer, pre-count kapalı) ve
`count_in_gate_opens_at_the_record_point_and_never_closes` (açık uçlu kapı).

Derleme temiz (yalnız bilinen `C4324`); `ctest` 11/11, model 61/61, M3 126/126;
golden hash değişmedi.

**Pencere: denenmedi.** Ses girişi gerektiren bir akış olduğu için bu turda
kullanıcıya bırakıldı; `CLICK`'e sağ tık → 1 bar → `REC` ile denenmeli
(beklenen: metronom bir bar sayar, take o barın sonunda başlar, `Ctrl+Z` tek
adımda geri alır).

## Sınırlar

- Yalnız **ses** take'lerinde geçerli (punch dâhil). MIDI take hâlâ `PLAY` ile
  başlar: MIDI'de "kayıt noktası" diye ayrı bir an yok, take seçili clip'in
  çevrimine yazılıyor (ADR 0050); pre-count orada ayrı bir karar ister.
- En fazla 2 bar; daha uzunu istenirse `preCountBars_` sınırı ve menü büyütülür.
- Pre-count sırasında timeline playhead'i geri kayar ve çalmaya başlar: sayılan
  barlarda projedeki mevcut sesler duyulur (bir DAW'da beklenen davranış).
