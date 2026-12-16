# 0082 — Kanal şeridi: sabit EQ ve dinamik

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Model, komut, kalıcılık (v19),
iki motor (arrangement + launcher), PDC ve arayüz başsız testlerle ve pencerede
doğrulandı. Şeridin **kulağa etkisi** canlı ölçülmedi: motor testleri düğümün
zincire girdiğini ve gecikmenin telafi edildiğini, cihaz testleri EQ3/COMP
davranışını kanıtlıyor; pencere koşumunda düğme → model → undo zinciri
doğrulandı, ses seviyesi A/B ölçümü bu oturumda güvenilir çıkmadı (aşağıdaki
"Sınırlar"). Ayrıntı `docs/STATUS.md`.

## Sorun

Mikserde kanal başına fader, pan, send ve **insert zinciri** vardı; ama kanalın
kendi EQ'su ve kompresörü yoktu. Kullanıcı her kanala EQ3 ve COMP'i insert
olarak eklemek zorundaydı. Bu, cihazı insert listesinin bir üyesi yapar:
sıralanabilir, silinebilir, bypass edilebilir, başka bir cihazla değiştirilebilir
— yani "kanal şeridi" değil, "iki insert". Checklist 7.1 tam olarak bunu
istiyor: her kanalda **sabit** EQ ve dinamik.

## Karar

### Model

Her track'te sabit iki cihaz vardır:

```
Track::strip : ChannelStrip { StripDevice eq, comp }
StripDevice  { bool on; std::string state; }
StripSlot    { eq = 0, comp = 1 }
```

- **Sıra sabittir:** `inserts → EQ3 → COMP → fader` (ve pan). İki motor da aynı
  yeri kullanır (`ArrangementPlayer::build`, `ClipLauncher::build`). Session
  View'da normal track'te sampler ile fader arasına girer; grup/return'de ise
  toplama noktası olur (çocuklar ve send'ler şerit girişine bağlanır). Böylece
  iki görünümde de aynı şerit duyulur.
- **Varsayılan kapalıdır.** Kapalı cihaz grafikte **hiç yoktur**: düğüm
  kurulmaz, gecikme bildirmez, örnek bile dokunmaz. Bu yüzden eski projeler ve
  golden render **bit-birebir** aynı kalır.
- `state`, insert'in taşıdığı biçimin aynısıdır: cihazın kendi `"id=value"`
  metni, model için opak. Üst sınır `maxStripStateBytes` = **64 KiB**; JSON'da
  base64 tek string olarak yazılır.
- **Açık/kapalı ile state bağımsızdır:** cihaz kapalıyken de yaması saklanır
  (yeniden açınca kaldığı yerden devam eder), insert'te olduğu gibi.

### Neden insert değil, sabit alan

Insert listesi kullanıcıya sıralama, silme ve "hangi cihaz" seçimi yükü verir;
kanal şeridinin anlamı bunların **sabit** olmasıdır (Ableton'da da kanalın EQ'si
ve kompresörü yer değiştirmez). ADR 0043 cihazları (EQ3, COMP) zaten var;
şerit onları yeniden kullanır, yeni DSP yazılmaz. A.5 gereği: yeni model alanı
`Track::strip`, doğrulama + komut + şema +1 + eski sürüm testi + bu ADR ile
geliyor.

### Kalıcılık

- Şema **v19** (`"strip": { "eq": { "on": bool, "state": base64 },
  "comp": { ... } }`), her track'te.
- **v1–v18:** `strip` yok → iki cihaz da kapalı okunur; eski proje aynı sesi
  verir.
- **v19'da eksik `strip`/`eq`/`comp` hata sayılır:** sürüm anahtarı vaat
  ettiyse sessiz varsayılan kabul edilmez (insert'lerle aynı kural).
- Okuyucu 64 KiB sınırını da uygular; aşan belge yüklenmez.

### Komut ve undo

- Tek komut: `SetTrackStrip (TrackId, ChannelStrip)`. Track yoksa veya state
  sınırı aşarsa **hiç uygulanmaz**, yani undo geçmişine hiç girmez.
- Undo, şeridi **bayt-birebir** geri getirir (`serialise` eşitliği testte).
- Arayüzde **bir jest = bir undo adımı**: aç/kapa tek adım; düğme sürüklemesi
  bırakıldığında tek adım (canlı değerler sürükleme boyunca modüle yazılır,
  modele yalnız jest sonunda işlenir).
- **Aç/kapa motoru yeniden kurar** (düğüm grafiğe girer/çıkar). **Düğme
  hareketi yeniden kurmaz:** değer doğrudan modülün atomik parametresine gider
  (`Module::setParam`), undo yalnız durum metnini geri yükler
  (`PhlyRack::syncStates`).

### Arayüz

- Mixer'da her şeritte (grup/return dâhil) **EQ** ve **DYN** düğmeleri.
  - **Sol tık:** açar/kapatır → model komutu + motor yeniden kurulumu + durum
    satırı (`strip: EQ on` / `strip: dynamics on`).
  - **Sağ tık:** cihaz kartını açar (`Kick · EQ3`, `Kick · Comp`); kart
    uygulama içi penceredir, motoru yeniden kurmaz.
- Kart açıkken panel tıklamaları karta gider; kartın × düğmesi ve **ESC**
  kapatır (ESC listesine `stripWindow_` eklendi).
- Kart **canlı modülü** gösterir: sürüklerken değerler modülden okunur, undo
  sonrası kart da güncellenir. Bu son adım pencerede bulundu: Mixer'da detay
  paneli yok (`refreshDetailPanel` erken dönüyordu), bu yüzden undo kartı bayat
  bırakıyordu; `undoLastEdit` artık `syncStripEditor()` çağırıyor.
- `PhlyRack` şerit yuvalarını `(TrackId, StripSlot)` anahtarıyla tutar:
  `moduleFor` ilk ihtiyaçta kurar, `retain` track'lerin slotlarını korur,
  `syncStates` undo/redo sonrası durumu uygular.

### PDC

Şerit cihazı gecikme bildirirse gecikme **grafikte yayılır ve her toplama
noktasında telafi edilir** (AGENTS kural 4). İki test bunu ölçüyor: arrangement
render'ı 96 örneklik şerit gecikmesiyle **kuru ile aynı** çıkar (motor
`latencySamples()` = 96, çıkışta telafi); launcher'da clip'in ilk örneği tam
96 örnek kayar ve `latencySamples()` 96 bildirir.

## Testler

- **Model** (`phree_model_tests` 63/63):
  `channel_strip_is_schema_v19_and_validated` — v18 şeritsiz yüklenir ve
  kapalı gelir, v19 round-trip bayt-birebir, eksik `eq` belgesi reddedilir,
  64 KiB üstü state reddedilir;
  `channel_strip_is_undoable_and_validated` — bilinmeyen track ve aşırı state
  geçmişe girmez, undo bayt-birebir, redo geri getirir.
- **Motor** (`phree_m3_tests` 138/138):
  `channel_strip_is_off_by_default_and_pdc_compensates` — iki cihaz kapalıyken
  düğüm yok ve mix bit-birebir; EQ+COMP açıkken 96 örnek gecikme bildirilir ve
  render kuru ile aynı; fabrika `nullptr` dönerse kanal susmaz, kuru kalır;
  `channel_strip_latency_shifts_the_session_onset` — launcher'da onset 96
  örnek kayar, fabrika yokken kaymaz.
- **Pencere** (kurulu Release, 29 Ekim): Mixer'da Kick'in EQ düğmesi →
  `strip: EQ on`; sağ tık → `Kick · EQ3` kartı; Low sürükle → `+4.3 dB` ve
  `EQ3 Low +4.3 dB`; CTRL+Z → kart `+0.0 dB`; ikinci CTRL+Z → düğme söner,
  kartın güç düğmesi söner, `undo: SetTrackStrip · strip`; DYN → `strip:
  dynamics on`, `Kick · Comp`, Threshold `-18.0 → -7.3 dB`, undo `-18.0 dB`,
  ikinci undo → şerit kapalı ve proje dosyasında `"on": true` kalmıyor.
  Kart ESC ile kapandı. (Ayrıntılı döküm `docs/STATUS.md`.)

## Sınırlar

- **Yalnız iki sabit cihaz.** Kanalın EQ'su EQ3, kompresörü COMP'tir; başka
  cihaz isteyen insert zincirini kullanır. Şerit cihazı **değiştirilemez,
  sırası değiştirilemez**.
- **Şerit parametreleri otomasyona bağlı değil** (insert'ler gibi): automation
  lane'leri yalnız fader/pan/send için var (ADR 0034). Şerit düğmeleri
  otomasyon hedefi listesinde görünmez.
- **Master şeritte yok:** master'da fader ve metre var, sabit EQ/COMP yok.
- **Canlı dinleme ölçülmedi:** şeridin sesi nasıl değiştirdiği kulakla/ölçümle
  A/B karşılaştırılmadı. Bu oturumdaki projede master metre çok düşük
  seviyelerde gezindiği için +12 dB / −12 dB EQ farkı güvenilir okunamadı;
  test uydurmak yerine yukarıdaki motor ve cihaz testlerine dayanılıyor.
- **Eski projede şerit kapalıdır**, yani v18'den açılan projelerde yeni bir ses
  rengi beklenmemeli; şerit kullanıcı açtığında devreye girer.
