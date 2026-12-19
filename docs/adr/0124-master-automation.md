# 0124 — Master otomasyonu

Durum: **Kabul edildi ve uygulandı** (19 Aralık 2026). ADR 0123'ün "Bilerek
dışarıda kalanlar" maddesindeki otomasyon sınırını kaldırır; ADR 0034 / 0057 /
0072'deki track otomasyonunu master'a genişletir.

## Bağlam

Master kanalı ADR 0123 ile cihaz zinciri aldı, ama ne master fader'ı ne de
master cihazlarının parametreleri zamanla değişebiliyordu. Şarkı sonunda
master'ı kısmak ya da bir köprüde master reverb'ünü açmak için tek yol yine bir
grup track'ti.

## Karar

- **Yeni sistem yok.** Otomasyon şeritleri ADR 0123'teki gizli master track'te
  (`model::masterTrackId`) yaşar. `AddAutomationLane`, `RemoveAutomationLane`,
  `SetAutomationLane` master'ı da kabul eder; undo aynı yoldan geçer.
- Master'da izinli parametreler: `"volume"` (master fader'ı, −60…+6 dB, track
  volume aralığıyla aynı) ve master insert'lerinin `"insert:<id>:<param>"`
  şeritleri (Phly cihazları 0..1, VST3 efekt parametre indeksi). `pan`,
  `sampler:` ve `plugin:` master'da reddedilir (master'da yoklar).
  `isValidMasterAutomationParameter` bunu söyler.
- Şerit id'leri master dahil projede tektir; aynı parametreye ikinci şerit
  yoktur.
- Motor: volume şeridi varken master fader'ı birlikte (0 dB) durur ve ardından
  bir `AutomationNode` seviyeyi **örnek örnek** taşır — track volume şeridinin
  (ADR 0034) aynısı. Canlı master fader'ı sürüklemek bu sırada sesi değiştirmez.
  Cihaz şeritleri track'lerinkiyle aynı `addParamLane` yolundan gider: değer en
  çok **64 örneklik** adımların başında yazılır (ADR 0057). Şerit yoksa graf
  eskisiyle bit bit aynıdır (golden `b15e37645ee81929` değişmedi).
- Tempo ve örnekleme hızı değişimi master şeritlerinin noktalarını da ölçekler.
- Arayüz: MASTER başlığına sağ tık → **Automation** → Show volume / cihaz
  alt menüleri / Hide / Clear. Gösterilen şerit MASTER satırının şerit
  alanına çizilir; nokta ekleme, taşıma, sağ/çift tıkla silme ve SHIFT+sürükle
  serbest çizim track şeritleriyle aynıdır. Device view'da bir cihaz
  knob'una sağ tık o parametrenin şeridini gösterir — track cihazlarında da
  (yeni, track'lerde de yoktu).
- Dosya: şema **v29**. Kökteki `"master"` nesnesine isteğe bağlı
  `"automation"` dizisi (track'teki biçim: `{ id, parameter, points }`).
  Master'da şerit yoksa anahtar yazılmaz; master'da ne cihaz ne şerit varsa
  `"master"` hiç yazılmaz. v1–v28 dosyalar değişmeden açılır.

## Bilerek dışarıda kalanlar

- **Mix snapshot'ları** (ADR 0085) master şeritlerini kaydetmez / geri
  yüklemez; ADR 0123'teki gibi yalnız master fader'ını saklar. Snapshot
  zaten track şeritlerini saklıyor; master'ı eklemek snapshot biçimini
  değiştirirdi, bu ADR'nin konusu değil.
- Master kanal şeridinin (EQ/COMP) parametreleri otomasyona bağlanmaz: track
  şeritlerinde de yok.
- MIDI CC öğrenme (ADR 0083) master şeritlerine bağlanmaz.

## Sonuçlar

- Testler: `master_automation_is_schema_v29_undoable_and_restricted` (model:
  komutlar, kısıtlar, id tekliği, dosya turu, v28 okuma, undo) ve
  `master_volume_and_device_lanes_follow_their_envelopes` (motor: volume
  şeridi her örnekte zarfı izler ve fader'ı ezer, master cihaz şeridi 64
  örneklik adımda tam yerinde, şeritler kalkınca graf bit bit eski hâli).
