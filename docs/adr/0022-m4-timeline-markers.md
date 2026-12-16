# 0022 — Timeline marker'ları: şema v5 ve ruler navigasyonu

Durum: **Kabul edildi** (M4 dilimi)

## Karar

- `model::Marker { id, sample, name }` birinci sınıf **proje verisidir**;
  `.phd` şeması **v5** oldu. Kök nesneye `markers` dizisi eklendi; v5'te alan
  zorunludur (boş olsa bile yazılır), v1–v4 dosyaları marker'sız açılır.
- Marker'lar `Project::markers()` ile **sample'a göre sıralı** döner (eşit
  sample'da id'ye göre). Sıralama `addMarker()` içinde `lower_bound` ile
  korunur; deserialise de aynı yolu kullanır, böylece dosya sırası ile model
  sırası ayrışmaz.
- Doğrulama modelde tek yerde: id 0 ve yinelenen id reddedilir, negatif sample
  reddedilir, 120 byte'tan uzun ad reddedilir. Parser bunları okurken aynı
  kuralları uygular ve geçersiz dosyayı tümüyle reddeder (kısmi yükleme yok).
- Tüm mutasyonlar komuttur: `AddMarker`, `RemoveMarker`; undo/redo ve otomatik
  kayıt diğer model komutlarıyla aynı yoldan gider.
- Ses etkisi yoktur: marker'lar ne scheduling'e ne PDC'ye girer. Bu yüzden
  undo/redo yalnız `ArrangementView::repaint()` yapar, hiçbir motor yeniden
  kurulmaz (`EditSnapshot` yine de marker listesini taşır ki durum satırı
  `· markers` diyebilsin).
- UI (Arrangement View):
  - `M` → playhead konumunda marker ekler (`Marker <id>` adıyla),
  - `SHIFT+M` → playhead'e **bir bar** içindeki en yakın marker'ı siler,
  - ruler'daki marker bayrağına tıklamak playhead'i marker'ın **tam sample**'ına
    taşır; ruler'ın geri kalanı eskisi gibi en yakın bara snap eder.
  - Marker'lar yalnız ruler'da çizilir (bayrak + ikinci satırda ad); lane'ler
    boyanmaz, çünkü marker bir ses olayı değil, navigasyon işaretidir.

## Neden

M4'ün çıkış koşulu "Session'da jam'lediğini arrangement'a kaydedip
düzenleyebilmek". Marker, uzun bir timeline'da gezinmenin en küçük ve en
görünür adımı; loop bölgesinden (ADR 0021) farkı, oturumlar arasında anlamlı
olması — bu yüzden transport durumu değil, proje verisi.

Şema sürümünü artırmak bilinçli: v5 dosyayı eski bir binary reddeder, yeni
binary eski dosyaları varsayılanla açar. Bu, kullanıcıya "dosya bozuldu" yerine
"build eski" der.

## Bilinçli sınırlar

- Marker adı UI'da düzenlenemez; ad `<id>`'den üretilir. Yeniden adlandırma ve
  renk M6 ürünleşme işi.
- Marker'lar bar'a snap edilmez; playhead nerede ise oraya konur. Bu yüzden
  tempo değişimi marker'ın müzikal konumunu değil, sample konumunu korur.
- Marker'a tıklamak yalnız playhead'i taşır; transport durmuyorsa çalmaya devam
  eder (seek kesintisiz değildir, `applySeek` kuralı geçerli).
- Silme, playhead'e bir bar içindeki en yakın marker'ı hedefler; uzaktaki bir
  marker'ı silmek için playhead önce oraya taşınır.
- Marker'lar arrangement uzunluğundan bağımsızdır; son clip'ten sonraki bir
  sample'a konursa ruler'da görünmez, modelde durur.
- Automation, tempo/metre haritası ve marker adlandırma hâlâ yoktur.

## Sonuçları

- `model/` — `Marker`, `Project::addMarker/removeMarker/markers()`,
  `AddMarker`/`RemoveMarker` komutları, şema v5 yazımı/okuması, v1–v4 geçişi.
- `apps/m3` — `nextMarkerId`, `nearestMarker`, ruler çizimi ve tıklama,
  `M` / `SHIFT+M`, otomatik kayıt, undo durum satırı.
- `model_unit` — v5 round-trip/sıralama, v4 varsayılanı, geçersiz marker
  reddi, `AddMarker`/`RemoveMarker` undo/redo.
- `m3_unit` — id seçimi (boşluk dahil), en yakın marker (eşitlikte erken olan),
  kaydet/yükle sonrası marker'ların korunması.
- Golden render hash'i değişmedi: marker'lar ses yoluna girmez.
