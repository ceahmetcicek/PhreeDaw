# 0072 — VST3 efekt parametresi otomasyonu

Durum: **Kabul edildi**

- Kapsam: track insert zincirindeki **VST3 efektleri** (checklist 9.1 / 12.6).
  VST3 enstrüman parametreleri kapsam dışı: onlar için ayrı bir şerit öneki ve
  model doğrulaması gerekir; bu iş yalnız efekt zincirini kapsar. MIDI CC de
  değil.
- Şerit anahtarı `insert:<id>:<index>`: `index` plugin'in kendi parametre sırası,
  değer **0..1 normalize**. Model ve şema değişmedi — `AutomationLane::parameter`
  zaten serbest metin ve `isValid` `insert:*` kabul ediyor (ADR 0057). Yeni alan
  olmadığı için şema sürümü artmadı; eski `.phd` dosyaları aynen açılır.
- Köprü **v3** (`SandboxBridge.h`): `Shared` içine `paramCount`,
  `paramWrite/paramRead`, `ParamInfo params[512]` ve
  `ParamEvent paramEvents[4096]` eklendi. Host, parametre listesini
  `helperReady`'den **önce** yayınlar; DAW fazladan bir tur beklemeden menüyü
  kurabilir. Ad 64, birim 24 baytlık NUL sonlu sabit alanlar.
- Parametreler notalardan **ayrı** bir SPSC halkada: `Event` 16 bayt ve 8-bit
  alanlar taşır; 32-bit indeks + float değer sığmaz. Ayrı kuyruk notaların
  biçimini ve zamanlamasını değiştirmeden genişler. Taşma politikası aynı: host
  gerideyse olay düşer, ses thread'i beklemez.
- Zamanlama: `applySandboxParam` (ses thread'i) yalnız
  `queueParameter (index, value)` çağırır; düğüm değeri bir sonraki `process()`
  çağrısında **kendi stream saatinden** damgalar. Efekt transport'tan koptuğu
  için (seek/loop sonrası) transport sample'ı yanlış olurdu; `ParamApply`
  imzası bu yüzden değişmedi (ADR 0057).
- Host `processBlock`'u her parametre olayında böler ve olayın sample'ında
  `setValueNotifyingHost` uygular; notalar segment içindeki offset'ini korur.
  Böylece 512 örneklik host bloğunun içinde de değer doğru örnekte başlar
  (AGENTS.md kural 3). Otomasyon çözünürlüğü ADR 0057'deki 64 örneklik adımdır.
- Nesil (generation): her sandbox düğümü `freshGeneration()` alır. Yeniden
  kurulan düğümün eski olayları generation filtresiyle düşer. Kuyruk boşaltma
  (drain) yok — yarışta yeni geçidin ilk olaylarını kaybederdi. Bunun yerine
  host, **başka neslin** olaylarını sample'ı gelecekte olsa bile tüketip atar;
  yoksa eski bir olay yeni geçidi kilitler. Bu düzeltme notalar için de geçerli.
- Menü/etiket: `PluginRack::hostIfPresent` kullanılır; menü **asla host
  yaratmaz** (çalan graph'ın altından çekmemek için). Host yoksa
  "(loads when the track plays)" pasif maddesi görünür. Etiket
  "Plugin Adı Parametre Adı"; otomasyon yokken değer host'un
  `defaultValue`'sudur. Export aynı düğümleri ve şeritleri kullanır.
- Testler: `sandbox_bridge_applies_parameters_at_their_sample` (liste +
  aynı indekse iki yazmanın son değere çökmesi + örnekte uygulama),
  `sandbox_effect_parameter_uses_its_own_clock` (transport değil stream saati),
  `sandbox_bridge_skips_events_from_a_replaced_node` (eski nesil engellemez).
  Mevcut nota/gecikme/çökme testleri değişmeden geçiyor.

## Sınırlar

- En fazla 512 parametre yayınlanır; bir `process()` çağrısında düğüm başına en
  fazla 16 farklı parametre kuyruğa alınır (fazlası düşer).
- Parametre indeksi plugin yaşamı boyunca sabittir. Plugin güncellemesi veya
  yeniden başlatma sırası değiştirirse şerit başka bir parametreye bakabilir;
  etiket yeni adı gösterir. Kalıcı kimlik (VST3 parametre ID'si) köprüde
  taşınmıyor.
- VST3 enstrüman parametreleri, MIDI CC ve eğri şekilleri yok. Editördeki elle
  değişiklik bir sonraki zarf adımında ezilir (ADR 0057 ile aynı).
- Gerçek bir VST3 efektle pencerede denenmedi; protokol fake host ile örnek
  doğru test edildi.
