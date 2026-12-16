# 0073 — VST3 enstrüman parametresi otomasyonu

Durum: **Kabul edildi**

- Kapsam: track'in **kendi VST3 enstrümanı** (checklist 9.1 / 12.6). ADR 0072
  efekt zincirini kapsıyordu ve enstrümanları açıkça dışarıda bırakmıştı
  ("ayrı şerit öneki ve model doğrulaması gerekir") — bu ADR o işi yapar.
- **Şerit anahtarı `plugin:<index>`**: `index` plugin'in kendi parametre sırası,
  değer **0..1 normalize**. `insert:<id>:<index>` efekt zinciri, `sampler:<param>`
  track sampler'ı, `plugin:<index>` track enstrümanı. Şema değişmedi (v17):
  `AutomationLane::parameter` serbest metin, `isValid` artık bu aileyi de kabul
  ediyor (0..1 kontrolü ve nokta sırası aynı).
- **Enstrüman, değeri playhead ile damgalar.** `SandboxInstrumentNode::queueParameter`
  değeri `pending_` içine alır; `process()` bloğu yayınlamadan hemen önce
  (`pushPendingParameters()`) `position_` — yani bloğun ilk timeline örneği —
  ile `pushParameter` çağrılır. Efekt düğümü kendi stream saatini kullanır
  (ADR 0072), çünkü efekt seek'ten sonra transport'tan kopar; **enstrüman
  transport'u izler** (`setPosition`/`reset` onu seek eder), bu yüzden
  playhead doğru zamandır ve notalarla aynı saatte başlar (AGENTS.md kural 3).
  Aynı indekse iki yazma, bir sonraki `process()`'ten önce son değere çökerek
  tekilleşir; `prepare()`/`reset()` staged değerleri temizler, böylece bir
  seek'ten sonra eski geçidin değeri yeni geçide taşınmaz.
- **Köprü değişmedi.** Host süreci parametre listesini `helperReady`'den önce
  zaten yayınlıyor (paylaşılan `PluginHostEngine`, köprü v3): liste
  efekt/enstrüman ayrımı yapmaz. `processBlock` parametre olayında bölünür ve
  olayın örneğinde `setValueNotifyingHost` çağrılır; bu davranış aynen geçerli.
- **Oyuncu hedefleri:** `SandboxParamTargets` artık track başına enstrüman
  düğümünü de taşır (`instruments`); hem canlı oyuncu kurulumu hem de export
  kurulumu düğümü kaydeder. Şerit bağlama `plugin:` ailesini `sampler:`dan önce
  çözer ve yalnız `isPluginInstrumentKey (track.instrument)` iken bağlar.
- **Etiket artık track'e göre çözülüyor:** `MainComponent::automationLabelFor`
  track kimliğini alır (`ArrangementView` şeridi çizerken kendi track'ini
  geçirir). Parametre indeksi yalnız önündeki plugin için anlamlı olduğundan,
  iki track aynı VST3 enstrümanı taşısa da etiketler karışmaz. Host yoksa
  "Plugin adı param <n>", statik değer plugin'in `defaultValue`'su (yoksa 0.5).
- **Menü:** track menüsü → `Automation` → plugin adı alt menüsü; maddeler host
  sürecinden gelen adlarla, anahtar `plugin:<index>`. Efekt alt menülerindeki
  kural aynen: **menü asla host yaratmaz** (`hostIfPresent`); host yoksa
  "(loads when the track plays)" pasif maddesi görünür.

## Neden

Otomasyon tek taraflıydı: bir efektin cutoff'ı şeritten sürülebiliyor, ama
parçanın sesini belirleyen enstrümanın (filtre, unison, decay) hiçbir değeri
sürülemiyordu. Kullanıcı için "parametre otomasyonu var" cümlesi bunu kapsar.
Makine zaten vardı — eksik olan, enstrüman düğümünün değeri kuyruğa alması ve
modelin yeni anahtar ailesini tanımasıydı.

Şerit anahtarını ikinci bir "enstrüman kimliği" ile değil, track'in kendi
enstrümanıyla ilişkilendirdik: bir track'in en fazla bir enstrümanı olur
(`Track::instrument`), yani `plugin:<index>` tek anlamlıdır ve yeni bir model
alanı gerektirmez.

## Bilinçli sınırlar

- Yalnız **VST3 enstrümanlar**. Dahili sampler kendi `sampler:<id>` ailesini
  kullanır; **PhlySynth knob'ları** için şerit ailesi yok (kart + preset ile
  çalışıyorlar) — ayrı bir iş.
- MIDI CC otomasyonu ve eğri şekilleri (bezier, serbest çizim) hâlâ yok.
- ADR 0072'nin sınırları aynen geçerli: en fazla 512 parametre yayınlanır, bir
  `process()` çağrısında düğüm başına en fazla 16 farklı parametre kuyruğa
  alınır, parametre indeksi plugin yaşamı boyunca sabittir (kalıcı VST3
  parametre ID'si köprüde taşınmıyor), editörde elle yapılan bir değişiklik bir
  sonraki zarf adımında ezilir, otomasyon çözünürlüğü 64 örnektir.
- Şeritler yalnız **Arrangement** motorunda (ADR 0072 ile aynı): Session View
  parametre şeridi çalmaz.
- Gerçek bir VST3 enstrümanla pencerede denenmedi; protokol ve örnek zamanlaması
  sahte host'la test edildi.

## Sonuçları

- `model`: `isValid (AutomationLane)` `plugin:<index>` ailesini kabul eder;
  şema sabit (v17).
- `apps/m3`: `SandboxInstrumentNode::queueParameter` /
  `pushPendingParameters`, `SandboxParamTargets::instruments`,
  `applySandboxInstrumentParam`, `parseInstrumentLane`,
  `attachParamLanes` + `automationLabelFor` (track parametreli) ve
  `automationStaticFor` dalları, track menüsü enstrüman alt menüsü.
- Testler: `sandbox_instrument_parameters_land_on_the_playhead` (liste
  yayınlanıyor; değer playhead'de, blok [1536, 2048)'de duyuluyor; iki yazma
  tekilleşiyor; 0 underrun), `instrument_parameter_lanes_are_normalised_and_persist`
  (0..1 dışı ve çıplak `plugin:` reddedilir, dosya turu birebir).
- Doğrulama notu (28 Ekim 2026): Release derlemesi çıkış 0; `ctest` **11/11**
  (golden hash `d3ba07cd1e41de87` değişmedi), model **52/52**, M3 **110/110**.
