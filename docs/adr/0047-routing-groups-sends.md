# 0047 — Yönlendirme: grup / bus, return ve send'ler

Durum: **Kabul edildi** (kullanıcı: "Routing muhabbetlerini yapalım şimdi de.
Bus send group vs abletondaki gibi yine.")

## Karar

- **Model (şema v15):** track artık bir tür taşır —
  `TrackKind { normal, group, returnTrack }`. `Track::output` (0 = master,
  aksi hâlde bir grup track'inin id'si) ve `Track::sends` (hedefe göre sıralı
  `Send { target, gain }` listesi) yönlendirmeyi tutar. `gain` doğrusaldır,
  `(0, maxSendGain]` aralığında; `maxSendGain = 2.0` (+6 dB). Sıfır gain
  "send yok" demektir ve hiç saklanmaz. v1–v14 dosyalar `kind = normal`,
  `output = 0`, `sends = {}` olarak açılır — eski projeler bit-identical
  render eder (golden hash değişmedi).
- **Sıra değişmezi:** `Project::tracks()` içinde normal track'ler, sonra
  gruplar, sonra return'ler gelir. Timeline ve launcher lane'i proje track
  indeksiyle eşleştiği için bu, lane indeksinin track indeksine eşit
  kalmasını sağlar; `addTrack` yeni track'i türüne göre doğru yere sokar.
- **Grup ve return birer toplama noktasıdır:** clip, enstrüman ve plugin
  durumu taşımazlar (`routingIsValid` bunu zorlar). Insert zinciri, fader,
  pan, mute/solo, automation ve adlandırma normal track'lerle aynıdır.
  Return'ler her zaman master'a çıkar ve send taşımaz; solo'yu yok sayar.
- **Doğrulama:** `output` yalnız 0 veya bir **grup** track'i olabilir; kendi
  kendine çıkış reddedilir. Döngü yoktur: her track'ten yukarı yürüyüş en
  fazla `tracks().size()` adımda master'a varmalı. Send yalnız bir **return**
  hedefleyebilir ve return'ler send taşımaz. Çocuğu olan bir grup silinemez;
  return silinirse ona giden send'ler düşer (`RemoveTrack` bunları saklar ve
  `revert()` aynı miksi geri kurar).
- **Komutlar:** `SetTrackOutput` ve `SetTrackSend` undo/redo ve otomatik kayıt
  kapsamındadır; ikisi de geçersiz istekte hiçbir şey değiştirmez
  (`succeeded() == false`, undo derinliği artmaz).

## Solo / duyulabilirlik

`Project::trackAudible(id)` tek doğruluk kaynağıdır; iki motor da fader'ı buna
göre sürer:

- Return: solo'yu yok sayar, yalnız mute'una bakar.
- Normal/grup: çıkış zincirindeki hiçbir track mute değilse **ve** ya hiçbir
  yerde solo yoksa, ya kendisi/atası solo ise, ya da (grup için) solo bir
  torunu varsa duyulur.
- Mute, solo'dan önce gelir: mute'lu track solo'lu olsa da sessizdir.

Sessizleştirme fader'ı **tam 0** yapar; böylece post-fader send de ölür. Bu
yüzden mute/solo bir yeniden kurma gerektirmez: `setTrackSilenced` iki motorda
da canlı çalışır, çalma (ve kayıt) durmaz. Açılırken fader son model değerine
döner; volume automation varsa statik değer sızmaz, 0 dB'ye döner (automation
ilk blokta kendi değerini yazar). Aynı yol undo/redo'da da kullanılır: mute
veya solo geri alınınca motor yeniden kurulmaz, yalnız fader'lar güncellenir.

## Motor

- **`ArrangementPlayer`:** `maxTracks = 20` (8 normal + 8 grup + 4 return).
  İki geçişli kurulum: önce her track'in kaynağı (sampler/plugin), fader'ı
  (`GainNode`, pan dahil) ve toplama noktası; sonra çıkışlar ve send'ler.
  Çıkışlar grubun toplama noktasına, send'ler kendi `GainNode`'u üzerinden
  return'ün toplama noktasına bağlanır. Grafik DAG'dır: fan-in toplanır,
  fan-out serbesttir, PDC her kenarda ayrı hesaplanır, böylece grup/return
  üzerinden geçen yol da hizalanır.
- **`ClipLauncher`:** aynı yapı, `maxMixTracks = 20`; lane sayısı
  `normalTrackCount()`tur (`maxTracks = 8`). Session lane'leri normal
  track'lerdir, grupları ve return'leri dinleyiciden gizlemeden çalarlar.
- **Canlı değerler:** fader/pan/send sürüklemesi `setTrackGainDb`,
  `setTrackPan`, `setTrackSendGain` ile atomik `GainNode` hedeflerine yazılır
  (5 ms rampa, merkez pan tam birlik). Bırakıldığında model komutu çalışır ve
  iki motor yeniden kurulur — çünkü send/gain düğümünün varlığı modele bağlı.
  Gain/pan commit'i yeniden kurma gerektirmez; yine de tek yol bırakmak için
  rebuild yapılır.

## Arayüz

- Üstte üçüncü sekme: **MIXER** (SESSION / ARRANGEMENT / MIXER). Mixer,
  session'ın ikinci bakışıdır: SESSION ↔ MIXER geçişi launcher'ı (ve kaydı)
  durdurmaz; yalnız ARRANGEMENT'a girmek take'i kapatır. Konum etiketi
  mixer'de de launcher'ı okur.
- Her track için bir şerit: ad (çift tık / sağ tık → Rename ile satır içi
  düzenleme), `OUT` seçicisi (Master / gruplar / "New group for this track…",
  döngü oluşturacak gruplar listede yok), her return için bir send satırı
  (sürükle = seviye, ad + dB), pan, dikey fader, dB etiketi, M / S. Sağ tık
  track menüsünü açar; grup/return'de enstrüman maddeleri gizlenir.
- Üstte `+ TRACK` / `+ GROUP` / `+ RETURN`; sağda yalnız ölçekli master şeridi
  (fader yok, master zaten ses aygıtının çıkışı).
- Şerit genişliği track sayısıyla 48–96 px arasında daralır; ad ve send
  etiketi yarıyı paylaşıp taşarsa kısaltılır, böylece 20 şeritte de kontrol
  aynı yerde kalır.

## Sınırlar

| Tür | Sınır | Sabit |
|---|---|---|
| Normal track | 8 | `maxProjectTracks` |
| Grup | 8 | `maxGroupTracks` |
| Return | 4 | `maxReturnTracks` |
| Toplam miks track'i | 20 | `maxMixTracks` |

## Test ve doğrulama

- Model: 48 test (`SetTrackOutput`/`SetTrackSend` doğrulama, döngü reddi,
  silme kuralları, send geri yükleme, `trackAudible`, şema v15 okuma/yazma ve
  eski sürüm fixture'ları).
- Motor: 6 test — grup mute'u çocukları susturur, solo'lu çocuk bus'ı açık
  tutar, send post-fader'dır ve canlı hareket eder, launcher lane'leri normal
  track'lerdir ve grup üzerinden çalar, sessizleştirme canlıdır ve fader'ı
  geri getirir, otomatik fader 0 dB'ye döner.
- `ctest` 11/11; `m1_golden` ve `render_smoke` hash'i değişmedi.
- Pencerede: sekmeler, +GROUP / +RETURN, OUT → grup, send sürükleme (uçta
  +6.0 dB = `maxSendGain`), fader, canlı mute/solo (çalma sürer), çocuk solo,
  CTRL+Z ile geri alma, satır içi ad değiştirme (Enter kaydeder, Escape
  vazgeçer), sağ tık menüsü, + TRACK, mixer'de konum etiketi.
