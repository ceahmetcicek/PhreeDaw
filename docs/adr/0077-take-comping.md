# 0077 — Take comping: alım seçimi

Durum: **Kabul edildi ve uygulandı (28 Ekim).** Faz 1'in altı maddesi de var:
`ClipTake`, `Clip::takes`, `SwitchClipTake`, `AddClipTake`, şema v18, ses havuzu
kuralı, `DetailPanel` `TAKES` satırı, kayıt üreticisi ve testler. Pencerede uçtan
uca denendi (üç alımlı proje + gerçek punch kaydı).

`docs/CHECKLIST-ROADMAP.md` `2.4` maddesini "model kararı çıkmadan
yapılmayacak" diye bırakıyordu; bu ADR o kararı veriyor. `ROADMAP.md` §1'in
"v0.1'de olmayacak" listesinde comping yok, yani kapsam dışı değil.

## Sorun

Punch (ADR 0076) ve loop kaydı (ADR 0075) her geçişi **yeni clip** olarak
bırakıyor. Aynı bölgeyi üç kez çalınca üç clip oluyor ve hiçbiri "ilk denemem
daha iyiydi" demenin yolunu vermiyor: clip'ler timeline'da yan yana/üst üste
gelemediği için (Project'in çakışmama kuralı) eski geçiş ya silinir ya da başka
bir yere taşınır.

## Karar

**Alımlar clip'in içinde, clip'in kendi alanları `ClipTake` kopyalarıdır;
zaman çizelgesinde yalnızca biri durur.** Take lane yok, ikinci clip türü yok.

```cpp
struct ClipTake                 // kimlik ve yayın davranışı yok: bu bir clip değil
{
    ContentRef content;         // hangi dosya / pattern
    Placement placement;        // kendi başlangıç, uzunluk, offset'i
    Loop loop;
    ClipMix mix;
    ClipWarp warp;
};

struct Clip
{
    ClipId id; ContentRef content; Placement placement; Loop loop;
    LaunchProps launch; ClipMix mix; ClipWarp warp;
    std::vector<ClipTake> takes;   // <-- tek ekleme; aktif alım bunların dışında
};
```

- **Aktif alım = clip'in kendisi.** `takes` yalnız *dinlenmeyen* alternatifleri
  tutar. Seçim yapmak = aktif alımı listeye, seçileni clip'e taşımak.
- Bu bir kopyalama, yeniden yerleştirme ya da ses işleme değil: dosya yerinde
  kalır, `Placement` / `Loop` / `Mix` birlikte taşınır, yani take kendi
  kırpmasını, fade'ini ve warp'ını korur.
- **Tek komut:** `SwitchClipTake { ClipId, int index }`, `Ctrl+Z` ile alım geri
  döner (aktif olan listeye, seçilen clip'e).
- **Sınır:** `maxClipTakes = 16`. Dolu listede yeni alım reddedilir
  (`succeeded() == false`), sessizce en eskisi atılmaz.

### Neden take lane değil

Ayrı bir lane; `Track`'e lane listesi, `Clip`'e lane alanı, çakışmama kuralının
lane başına yeniden tanımı, `ArrangementView`'da katmanlı çizim, ses motorunda
"duyulmayan lane" işi ve her birinin undo/persist karşılığı demek. Bir seçim
özelliği için modelin zaman kavramını ikiye çıkarmak, kazandırdığından fazlasını
bozar. Tek clip modeli (AGENTS kural 5) tam da bunu yasaklıyor.

### Neden clip dışında bir yan tablo değil

`std::map<ClipId, std::vector<ClipTake>>` `Clip`'i hiç değiştirmeden aynı şeyi
yapabilirdi, ama bedeli her yerde ödenirdi: `RemoveClip` komutu take'leri de
saklamak zorunda kalır (undo tek adım olmaktan çıkar), ses havuzunun "kullanımda
mı" kontrolü ikinci bir yere bakar, persistence iki yerde aynı klip kimliğini
kovalar. Take'ler clip'in parçasıysa kopyalama/geri alma/silme bedava gelir.

`Clip`'in kendi alanlarını geçmişte de ADR ile büyüttük (`mix` ADR 0033, `warp`
ADR 0046, `transpose` ADR 0065); `takes` aynı çizgide, çekirdek dörtlü
(`contentRef`, `placement`, `loop`, `launch`) dokunulmadan kalıyor.

## Faz 1 — bu ADR'nin kapsamı

1. ✅ Model: `ClipTake`, `Clip::takes`, `isValid` kuralları, `maxClipTakes`.
2. ✅ Komut: `SwitchClipTake` (swap kendi tersi olduğu için `revert` aynı
   çağrıdır). Ayrı bir "take ekle" komutu/UI'sı henüz yok.
3. ✅ Persistence: **şema v18** — clip JSON'una isteğe bağlı `"takes": [...]`.
   Boş liste yazılmaz; v17 dosya `takes` olmadan yüklenir ve v18 olarak yazılır.
   Geçersiz take reddedilir (sessizce atılmaz); 16'dan fazlası reddedilir.
4. ✅ Ses havuzu: bir dosya **yalnız take'lerde** geçiyorsa `RemoveAudioFile`
   reddeder; aynı kural pattern'ler için de geçerli (`RemovePattern`).
5. ✅ Üretici: punch geçişi, **tam olarak aynı aralığı kaplayan** mevcut bir ses
   clip'inin üstüne gelirse yeni clip açmak yerine o clip'e alım ekler
   (aktif alım listeye, yeni geçiş aktif olur). Aralık birebir aynı değilse
   davranış bugünkü gibi: temizle + yeni clip (ADR 0051/0076). Tek
   `RecordAudio` komutu, tek undo.

   - **Ölçü, çerçeve değil bölge.** İlk pencere denemesinde 1 barlık punch
     clip'in üstüne geldi ama comp olmadı: ses thread'inin kapısı blok
     sınırında kapandığı için take 96000 yerine **95232** örnek geldi ve
     hiçbir clip'e eşit olmadı. Artık karşılaştırma take başlarken sabitlenen
     işaretli bölgeyle yapılıyor (`TakePlan` → `takeCompSpan`), take de
     hedef clip'in kendi aralığını alıyor — böylece performansı değiştiriyor,
     clip'i yeniden boyutlandırmıyor.
   - **Tek segment şartı:** loop kaydı tur başına bir segment üretir; yalnız
     tek segmente sahip bir take (punch ya da tek geçiş) comp olabilir.
   - Loop kaydı tur tur yeni clip açar (ADR 0075) ve bu değişmedi: turlar
     zaman çizelgesinde ardışık yer alır, biri diğerinin alımı olmaz.
   - **`AddClipTake`** komutu: aktif alım listeye (sona), yeni take aktif;
     `AddAudioFile` ile tek `CommandGroup`. Liste doluysa ya da komşuyla
     çakışacaksa reddedilir ve durum satırı take'i bildirmez.
6. ✅ Arayüz: `DetailPanel` → CLIP sekmesinin altında, `takes` boş değilse
   `TAKES` satırı; aktif alım işaretli (dolu çip), tıklama `SwitchClipTake`
   çağırır. Yeni kısayol yok.

   - **Çipler pozisyonla değil içerikle adlanır** (`P10`, `P11`, ses
     alımında dosya adının ilk 8 karakteri). Slota göre `T1/T2` yanıltıcı
     olurdu: `SwitchClipTake` bir *takas*tır, yani `T2` her tıklamadan sonra
     başka bir performansı gösterir. İçerik adı sabit kalır, işaret o an
     çalanı gösterir.
   - **Satır 0 = clip'in kendisi** (aktif alım), `Clip::takes` sırayla
     ardından gelir; bu yüzden `row N` → `SwitchClipTake(N - 1)`.
   - Tek alımlı clip'te satır görünmez (seçilecek bir şey yok). Satır
     yatay olarak şeridin altını kaplar: 17 çip yan sütuna sığmaz; çip
     genişliği sığacak şekilde 26–62 px arasında ölçeklenir.
   - Araç ipucu her çip için içeriği ve bar aralığını söyler; başlık
     (`Takes 3 · playing P10`) o an çalanı yazar, durum satırı da seçimden
     sonra `takes: now playing P11 · 3 takes` der.
   - Panel yine modelden bağımsız: adları, ipuçlarını ve özeti `MainComponent`
     üretir (panel model aritmetiği yapmaz, AGENTS kural 5).

## Faz 2 — bilinçli olarak dışarıda

Bölge bölge comping ("take A'nın 1. barı + take B'nin 2. barı") bu modelle
yapılamaz: tek clip tek `ContentRef` taşır. O, clip'in içeriğini **segment
listesine** çevirmek demek — ses motorunun da değişeceği ayrı bir ADR. Bu ADR
onun ön koşulunu (alımların kaybolmadan saklanması) kurar, kendisini vaat etmez.

## Sınırlar

- Aktif alım clip'in kendisi olduğu için "hiçbiri" durumu yoktur: bir clip her
  zaman bir alım çalar.
- Take'ler clip kimliğine bağlı: clip bölünürse alımlar baştaki parçada kalır,
  kuyruk alımsız doğar (bölme yeni kimlik üretir). Belgeye yazılır.
- Take'ler timeline'da görünmez; yalnız detay panelinde listelenir. Görsel
  katman Faz 2'nin işi.
- 16 alım sınırı bilinçli: her take undo/persist boyutunu büyütür.

## Testler (Faz 1) — hepsi var ve geçiyor

`model/tests/TakeTests.cpp`: `switch_take_swaps_content_and_undoes_once`,
`switch_take_moves_the_clip_when_the_take_sits_elsewhere`,
`take_that_would_overlap_a_neighbour_is_refused`,
`take_list_round_trips_and_bad_takes_are_rejected`,
`audio_file_used_only_by_a_take_is_not_removed`,
`removing_a_clip_takes_its_takes_with_it`, `take_limit_refuses_the_seventeenth`,
`add_take_replaces_the_performance_and_undoes_once`,
`add_take_refuses_a_full_list_and_a_take_without_content`.
Motor: `apps/m3/tests/main.cpp` → `arrangement_plays_the_active_take`
(aktif alım sessizse çıkış sessiz, seçim değişince 0.5 DC, undo ile eski hâle
döner), `recorded_take_matching_a_clip_becomes_its_take` (eşleşme kuralı, tek
clip, eski performans listede, tek undo) ve
`punch_take_is_measured_by_the_marked_region_not_the_capture` (bölge/çerçeve
farkı).

Sonuç (28 Ekim): model **61/61**, M3 **124/124**, `ctest` **11/11**, golden
hash değişmedi.

### Pencerede (28 Ekim, `TAKES` satırı)

Kurulu kopya (`%LOCALAPPDATA%\Programs\PhreeDaw`) ile, üç alımlı bir test
projesi (`build/ui-test/takes-ui.phd`, clip `P10` + takes `P11`, `P12`):

- Clip seçilince CLIP sekmesinde satır çıktı: `Takes 3 · playing P10`, `P10`
  dolu çip, `P11`/`P12` düz çip (`build/ui-shots/takes-03-row.png`).
- `P11`'e tıklandı: piyano rulosu 3 notadan 2 notaya geçti, başlık
  `playing P11` oldu, işaret `P11`'e kaydı ve eski alım `P10` olarak ikinci
  çipe düştü (`build/ui-shots/takes-04-row.png`); durum satırı
  `takes: now playing P11 · 3 takes`.
- **Tek `Ctrl+Z`** eski alımı geri getirdi: `undo: SwitchClipTake · notes`,
  başlık yeniden `playing P10`, dosyada da clip `P10` / takes `[11, 12]`.
- Take'ler uygulamanın kendi kaydından sonra da yerinde: `"takes"` dizisi
  aynı biçimde yazıldı (v18 round-trip, gerçek uygulamada).
- Test sonrası kullanıcının oturumu geri yüklendi (`last-project.txt` →
  `Masaüstü\M3.phd`), uygulama kapatıldı.

### Pencerede (28 Ekim, kayıt üreticisi)

Gerçek punch kaydı, kurulu kopya, işaretli bölge = clip aralığı
(`build/ui-test/comp-ui.phd`: 1 barlık ses clip'i, loop bölgesi `[0, 96000)`,
loop çalma kapalı):

- Vox arm edildi, `SHIFT+P` → `punch: on - audio records BAR 1 - BAR 2`,
  `REC` → 2 s sonra out noktasında kendiliğinden kapandı.
- Durum satırı: `record: 1 take into the clip (2 takes)  ·  punch region  ·
  latency 1024 samples compensated`. Yeni clip **açılmadı**; TAKES satırı
  `Takes 2 · playing Take 202` ile iki çip gösterdi
  (`build/ui-shots/comp-04-takes.png`).
- Kaydedilen dosyada tek clip: `[0, 96000)`, aktif içerik yeni kayıt, eski
  performans `takes` dizisinde, `offset 0`.
- **Tek `Ctrl+Z`** bütün kaydı geri aldı (`undo: RecordAudio`): clip yeniden
  eski dosyayı çalıyor, `takes` boş (TAKES satırı kayboldu), havuzda tek dosya
  kaldı.
- Bu turdan önce aynı deneme **comp olmadan** bitmişti (95232 örneklik take →
  eski clip 768 örneğe kırpıldı). Fark, `recordPunchSpan_`'in bölgeyi take
  başlarken saklaması; yukarıdaki `takeCompSpan` notu o hatadan çıktı.

## Uygulama sırası

Model + komut + persistence (1–4) → ses havuzu kuralı → `TAKES` satırı (6) →
kayıt üreticisi (5). Hepsi tamam.
