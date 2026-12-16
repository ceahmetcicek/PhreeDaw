# 0085 — Mix snapshot'ları: yakalama, tek undo'lu geri çağırma, şema v21

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Model, dört komut, kalıcılık
(v21), menü ve adlandırma paneli başsız testlerle doğrulandı. Birleştirmeden
sonra kurulu Release'de pencerede doğrulandı: Capture "Mix", Recall, Update,
Delete, CTRL+Z / CTRL+SHIFT+Z tek adım (HANDOFF §75). Aşağıdaki "Arayüz:
yalnız derleme denetimi" notu görev worktree'sindeki durumdur.

## Sorun

Checklist 9.4 "snapshot / durum kaydetme" istiyor. Bugün yalnız plugin durumu
`.phd` içinde saklanıyor; bir mix'in tamamını adlandırıp geri çağıracak yol
yok. Kullanıcı fader, pan, mute/solo, yönlendirme, send, insert zinciri ve
kanal şeridini tek tek kurmak zorunda; her biri ayrı undo adımı üretir. Amaç:
o anki mix'i adıyla saklamak ve **tek adımda** geri getirmek — clip'lere,
yerleşimlere ve otomasyona dokunmadan.

## Karar

### Model

```
TrackSnapshot {
    TrackId track; double gainDb, pan; bool mute, solo;
    TrackId output;                 // 0 = master
    std::vector<Send> sends;        // hedefe göre sıralı, tekil
    std::vector<Insert> inserts;    // id, key, bypass, state
    ChannelStrip strip;             // eq/comp: on + state
}
Snapshot {
    SnapshotId id; std::string name; double masterGainDb;
    std::vector<TrackSnapshot> tracks;   // track id'ye göre sıralı
}
```

- Projede en fazla **32** snapshot (`maxSnapshots`). Id'ler 1'den başlar,
  liste id'ye göre sıralıdır; `Project::addSnapshot` / `replaceSnapshot` /
  `removeSnapshot` sıralamayı korur.
- Ad **1..64 UTF-8 baytı** (`maxSnapshotNameBytes`, track adıyla aynı kural) ve
  projede **tekil**. Tekillik tam dizgi eşitliğidir; büyük/küçük harf ayrı
  adlardır. Ad bir karakter sayısı değil bayt sınırıdır: 33 × U+015F = 66 bayt
  reddedilir (test).
- `isValid (Snapshot)` tüm değişmezleri uygular: id ≠ 0, ad sınırı, geçerli
  master gain, track id'leri kesin artan ve track ≠ 0, gain/pan aralıkları,
  `output != track`, send'ler geçerli ve hedefe göre kesin artan, insert
  sayısı `maxTrackInserts` içinde, insert id ≠ 0 / key ve state sınırları,
  insert id'leri **tüm snapshot'ta** tekil, strip state'leri
  `maxStripStateBytes` içinde.
- Snapshot **otomatik üretilmez**: yükleme/kaydetme snapshot yazmaz; yalnız
  Capture komutu ekler.

### Kapsam — ne saklanır, ne saklanmaz

**Saklanır:** her track için `gainDb`, `pan`, `mute`, `solo`, `output`,
send'ler (hedef + gain), insert zinciri (id, key, bypass, state), kanal şeridi
(EQ ve comp: on + state); ayrıca master fader.

**Saklanmaz:** enstrüman anahtarı ve `pluginState`, clip'ler (placement,
launch, loop, warp, take'ler), otomasyon lane'leri, pattern'ler ve ses havuzu,
tempo / zaman imzası / örnekleme oranı, marker'lar ve transport loop bölgesi,
track adı / türü / sırası.

Gerekçeler:

- **Enstrüman ve plugin state'i bilinçli olarak dışarıda.** Snapshot bir mix'i
  geri getirir, bir patch'i değil. Enstrüman değiştirmek plugin state'ini
  anlamsız kılabilir; snapshot geri çağrıldığında enstrümanı da değiştirmek
  "mix recall"ı beklenmedik bir proje yüklemesine çevirirdi. Enstrümanın kendi
  durumu bugünkü gibi `.phd` içinde kalır.
- **Clip'lere dokunulmaz.** Recall hiçbir clip'i taşımaz, kısaltmaz, loop'unu
  veya launch ayarını değiştirmez. Bu, "tek clip modeli" kuralının doğal
  sonucudur; snapshot bir görünüm değil, mix alanlarının kopyasıdır.
- **Otomasyon lane'leri saklanmaz.** Lane'ler `insert:<id>` gibi adlarla
  cihazlara bağlıdır; insert zincirini geri getirmek lane'lerin hedefini
  korur. Lane'leri de kopyalamak aynı bilgiyi iki yerde tutardı.
- **Track adı/türü/sırası saklanmaz.** Snapshot track'i **id** ile eşler;
  arada yeniden adlandırma veya sıralama recall'ı bozmaz.

### Silinmiş track, output ve send

- **Silinmiş track:** snapshot'taki kaydı atlanır. Snapshot geçersiz olmaz;
  kalan track'ler ve master fader geri gelir. Hiç track kalmadıysa recall
  yalnız master fader'ı uygular.
- **Silinmiş output hedefi** (veya artık grup olmayan hedef): o track **mevcut
  yönlendirmesinde bırakılır**, zorla master'a çekilmez. Sessizce başka bir
  yere yönlendirmek duyulan sesi kullanıcının istemediği biçimde değiştirirdi.
- **Silinmiş return'e send:** hedef yoksa veya artık return değilse send
  atlanır. Mevcut bir send snapshot'ta yoksa `SetTrackSend (..., 0)` ile
  kaldırılır; snapshot send listesi bu yüzden "mevcut + yakalanan" hedeflerin
  birleşimi üzerinden yürür.
- **Return track'ler:** output ve send'leri geri getirilmez; return zaten
  master'a gider.
- **Insert id çakışması:** id'ler silme sonrası yeniden kullanılabildiği için
  snapshot'taki bir insert id'si, snapshot'ın kapsamadığı bir track'te hâlâ
  kullanılıyor olabilir. Böyle bir durumda recall **hiçbir şeyi değiştirmeden
  tümüyle reddedilir**. Id'leri sessizce yeniden numaralandırmak
  `insert:<id>` otomasyonunu bozardı. Snapshot'ın kapsadığı track'te ise zincir
  yakalandığı gibi değiştirilir.

### Tek undo'lu recall

- **CaptureSnapshot (id, ad):** durumu `apply()` sırasında okur; undo snapshot'ı
  kaldırır. Geçersiz id/ad, çift id/ad veya 32 sınırı komutu reddeder; ret
  geçmişe girmez.
- **UpdateSnapshot (id):** yakalanan mix'i bugünkü mix ile değiştirir; id ve ad
  kalır. Undo önceki yakalamayı geri getirir.
- **DeleteSnapshot (id):** undo tüm yakalamayı geri getirir.
- **RecallSnapshot (id):** `apply()` içinde
  `CommandGroup ("RecallSnapshot")` kurar ve sahiplenir. Grup her zaman
  `SetMasterGain` ile başlar (boş grup olamaz), sonra yaşayan her track için
  `SetTrackGain` / `Pan` / `Mute` / `Solo` / `Send`'ler / `Inserts` / `Strip`
  ekler. History'de **tek adım** görünür; undo bayt-birebir eski mix'i
  döndürür (`serialise` eşitliği testte).
- **İki fazlı yönlendirme:** önce recall edilen tüm track'ler master'a alınır,
  sonra yakalanan output'lar kurulur. Böylece ara adımda A→B, B→A gibi geçici
  bir döngü oluşamaz. Yedek mevcut yönlendirme yine de döngü yaratırsa grup
  başarısız olur ve uygulanan adımlar geri alınır; recall geçmişe girmez.
- Recall komutu clip, otomasyon ve enstrümana **hiç** dokunmaz.

### Şema v21

Kök düzeyde, `markers` ile `patterns` arasında:

```json
"snapshots": [
  { "id": 1, "name": "Mix A", "masterGainDb": 0,
    "tracks": [
      { "track": 1, "gainDb": -6, "pan": 0.25, "mute": false, "solo": false,
        "output": 2,
        "sends": [ { "target": 3, "gain": 0.5 } ],
        "inserts": [ { "id": 7, "key": "vst3:eq", "bypass": false,
                       "state": "<base64>" } ],
        "strip": { "eq": { "on": true, "state": "<base64>" },
                   "comp": { "on": false, "state": "" } } } ] } ]
```

- **v1–v20:** anahtar yok → boş liste okunur; eski proje aynı sesi verir ve
  bir sonraki kaydetmede v21 yazar.
- **v21'de eksik `snapshots` hata sayılır:** sürüm anahtarı vaat ettiyse sessiz
  varsayılan kabul edilmez (insert / şerit / `midiCC` kuralı).
- Yazar anahtarı **her zaman** yazar; boş liste `"snapshots": []` olarak
  çıkar. Snapshot'lar id sırasıyla yazılır.
- Okuyucu modelin tüm değişmezlerini uygular; base64 state'ler çözülürken
  insert ve strip boyut sınırları ayrıca kontrol edilir. Eksik alan, yanlış
  tip, sırasız/çift id, sırasız track, çift ad, 32'den fazla snapshot veya
  geçersiz state belgeyi reddeder; hata mesajı `snapshot[i]` konumunu söyler.
  Bozuk kayıt sessizce atılmaz.

### Arayüz

FILE → **Snapshots** alt menüsü:

- **Capture...** — yeni ad ister; 32 doluysa pasif.
- Her snapshot için alt menü: **Recall**, **Update with Current Mix**,
  **Delete**. Liste her menü açılışında modelden kurulur, bayatlamaz.
- Snapshot yoksa `(no snapshots yet)` satırı görünür.

Capture, diğer paneller gibi **uygulama içi** bir `SnapshotNamePanel` açar
(ADR 0060; native pencere yok): Enter kabul eder, Escape kapatır, boş/çok uzun/
çift ad panelde hata olarak kalır ve panel kapanmaz. Ad alanı 64 karakterle
sınırlanır, kabul sırasında gerçek **bayt** sınırı yeniden kontrol edilir.
Yeniden adlandırma yoktur: ad yakalama anında verilir, Update adı korur.

Recall sonrası:

- `rebuildArrangement()` ve `rebuildLauncher()` — routing, send, insert ve
  şerit motorun kurulum girdisidir; PDC yeniden hesaplanır.
- `phlyRack_.syncStates (project)`, `syncStripEditor()`, `refreshMixer()`,
  oturum etiketleri ve detay paneli tazelenir; proje kaydedilir.
- Undo yolu da güncellendi: `EditSnapshot` artık gain/pan/output/send taşır.
  Routing veya send değiştiyse iki motor da yeniden kurulur; yalnız fader/pan
  değiştiyse canlı `setTrackGainDb` / `setTrackPan` yeterlidir (rebuild yok).
  Böylece recall undo'su mixer'ı ve motoru doğru gösterir.

## Testler

- **Model (`phree_model_tests` 69/69):**
  - `snapshot_is_schema_v21_and_validated` — v20 `snapshots` olmadan yüklenir
    ve boş gelir, v21 yazar; v21 round-trip bayt-birebir; eksik `snapshots`
    hata; id 0, sırasız/çift track id, boş/uzun/çift ad, sırasız snapshot id,
    aşırı strip/insert state ve insert id 0 reddedilir.
  - `snapshot_capture_recall_is_one_undo` — capture/update/delete/recall;
    recall tek adım (`RecallSnapshot`), alanlar geri gelir, clip yerinde
    kalır, undo bayt-birebir, redo geri getirir.
  - `snapshot_recall_skips_deleted_tracks` — silinmiş track atlanır, output
    mevcut yönlendirmeye düşer, insert id çakışması tüm recall'ı reddeder.
  - `snapshot_names_are_unique_and_bounded` — 64 bayt sınırı (66 baytlık çok
    baytlı ad dahil), çift ad/id, 32 sınırı; update ve delete undo.
- **Motor (`phree_m3_tests` 142/142):**
  `snapshot_recall_rebuilds_the_engine_and_keeps_render` — EQ/gain/pan/master
  ile mix yakalanır, mix değiştirilir, recall tek undo'dur ve yeniden kurulan
  `ArrangementPlayer` referans render'ı **bit-birebir** verir; undo değişmiş
  mix'i geri getirir.
- **Golden render:** `tests/projects/golden.phd` hash'i
  `d3ba07cd1e41de87` (192000 örnek) **değişmedi**.
- **Arayüz:** yalnız derleme denetimi (`/t:ClCompile`). Tam uygulama hedefi
  bağlanmadı; pencere açılmadı, menü/panel etkileşimi denenmedi.

## Sınırlar

- **Pencere denenmedi.** Menü öğeleri, adlandırma paneli, Enter/Escape,
  Recall/Update/Delete tıklamaları ve undo sonrası mixer görünümü yalnız
  kodla ve derlemeyle kanıtlandı; çalışan pencerede doğrulanmadı.
- **Yeniden adlandırma yok.** Ad yalnız Capture'ta verilir; Update adı korur.
- **Enstrüman/patch taşınmaz.** Snapshot yalnız mix alanlarını taşır; plugin
  state'i ve enstrüman anahtarı kapsam dışıdır (yukarıdaki gerekçe).
- **Otomasyon taşınmaz.** Lane'ler recall'da değişmez. Recall insert zincirini
  değiştirdiğinde, snapshot'ta bulunmayan bir insert'in lane'i modelde kalır
  (hedefsiz); bu durum ayrıca test edilmedi.
- **Recall iki motoru da yeniden kurar.** Çalarken kısa bir kesinti olabilir;
  recall bir real-time olay değil, mesaj thread'i komutudur.
- **Ad bayt sınırıdır, karakter değil.** 64 bayta sığan çok baytlı adlar
  kabul, sığmayanlar reddedilir.
- **En fazla 32 snapshot.** Daha fazlası için eskisini silmek veya güncellemek
  gerekir.
- **Tempo, time signature, loop bölgesi ve marker'lar snapshot'a girmez.**
  Bunlar mix değil, proje/transport durumudur.
