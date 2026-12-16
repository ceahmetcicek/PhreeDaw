# 0013 — M3 Session View: tek clip modelinden tetikleme

Durum: **Kaldırıldı** (ADR 0110, 31 Ekim 2026). Tarihsel kayıt.

## Karar

Session View'un ilk dilimi, mevcut `model::Clip` tipini olduğu gibi kullanır.
İkinci bir "session clip" tipi yoktur.

- **Slot tanımı:** bir track üzerindeki `clip.launch.scene >= 0` olan clip o
  slotun içeriğidir. `(track, scene)` çifti başına en fazla bir clip olabilir;
  `ClipLauncher::build()` bunu ve track içindeki tüm session clip'lerinin aynı
  sample'ı kullanmasını doğrular.
- **Yerleşim:** session clip'in `placement` alanı modelin pozitif ve
  çakışmasız yerleşim kuralını karşılamak için doludur, fakat launcher
  tarafından **okunmaz**. Tetikleme zamanı yalnızca `launch.quantize` ve
  transport pozisyonundan gelir. (M3 demo projesi dört sahneyi timeline'da
  sırayla yerleştirir; M4 bunları gerçek arrangement yerleşimi yapacaktır.)
- **Döngü:** bir session clip, `ClipContent::lengthBeats` uzunluğundaki
  içeriğini süresiz tekrarlar. `Clip::loop` etkinse içeriğin seçili dilimi
  tekrarlanır (ADR 0016); legato `LaunchProps::legato` ile uygulanır
  (ADR 0017).
- **Kuantizasyon:** `Off`, `1/4`, `1/2`, `Bar`, `2 Bars`, `4 Bars`.
  Bar uzunluğu proje metresinden gelir (`numerator * 4 / denominator`).
  Hedef, istek işlendiği andaki transport pozisyonundan sonraki ilk sınırdır;
  tam sınırdaki istek hemen başlar. `Off` bir sonraki blok başında başlar.
- **Scene:** sahnedeki tüm dolu slotlar birlikte başlar. Sahne, clip'lerin en
  kaba kuantizasyonunu kullanır (ör. bir `Bar`, bir `2 Bars` varsa sahne
  `2 Bars` sınırını bekler), böylece lane'ler ayrı ayrı kaymaz. Tüm clip'ler
  `Off` ise sahne hemen başlar.
- **Değiştirme / durdurma:** yeni bir slot veya sahne, o track'in çalan
  clip'ini hedef sınırda değiştirir. Track `STOP` bir sonraki bar sınırında
  susturur; `STOP ALL` transportu durdurur ve çalan/bekleyen tüm slotları
  temizler. `STOP ALL` bekleyen tetikleme isteklerini de atar.
- **Legato ve follow action** bu ilk dilimde yoktu; sonradan aynı
  `LaunchProps` üzerinden eklendi (legato ADR 0017, follow action ADR 0018).
- **Boş slotlar:** bir session clip'i silinince (`RemoveClip`) o
  `(track, scene)` slotu boş kalır; launcher boş slotu çalmaz, scene launch
  yalnız dolu slotları başlatır ve follow action boş slotları atlar. Boş slota
  tıklamak yalnız seçer, transportu başlatmaz; boş bir sahne tetiklemek de
  sessizce çalışmaz. Boş slot seçilip `ENTER` / `INSERT` ile o track'in ilk
  clip'inin içeriğinden yeni bir
  clip eklenir; yerleşim, track'in son clip'inin bitişinden sonraki ilk bar
  olur (modelin çakışmasız yerleşim kuralı korunur). Session clip'i aynı
  `model::Clip` olduğu için arrangement'ta da görünür. Ekleme/silme transport
  dururken yapılır; iki motor yeniden kurulur ve oturum otomatik kaydedilir.

## Neden

`Clip` zaten `contentRef`, `placement`, `loop` ve `launchProps` alanlarını
taşıyor (AGENTS.md kural 5, ROADMAP §3.1). Session View için ayrı bir tip
eklemek, iki görünümün zamanla ayrışmasına yol açar. Kuantizasyon da modelde
zaten `LaunchProps::quantize` olarak var; onu UI'da ikinci bir ayar olarak
tutmak yerine modelden okumak tek kaynak ilkesini korur.

## Sonuçları

- `model::SetLaunch` komutu eklendi: quantize/legato/scene değişikliği
  undo/redo'ya girer, `Project` alanları doğrudan yazılmaz.
- `isValid(LaunchProps)` artık geçersiz enum değerini de reddeder.
- `ClipLauncher` launch prop'larını build anında snapshot'lar, fakat çalarken
  `requestLaunchProps()` ile bunları canlı günceller (ADR 0019); quantize,
  legato ve follow artık transport durdurmadan değişebilir. Slot ekleme/silme
  ve loop değişikliği launcher'ı yeniden kurar; boş slot `slotClip_` içinde -1
  olarak kalır ve mevcut çalma mantığı değişmez.
- M3 launcher metresi (`beatsPerBar`) build anında sabittir; tempo ise canlı
  değişebilir: istek atomik taşınır, bir sonraki bar sınırında uygulanır ve
  beat↔sample anchor'ı fazı korur (ADR 0020). İlk dilimde pencere 124 BPM ve
  4/4 kullanır; metre değişimi hâlâ rebuild gerektirir.
- Dosyalar: `apps/m3/src/ClipLauncher.*`, `apps/m3/src/SessionContent.*`,
  `apps/m3/src/MainComponent.*`, `model` içindeki `SetLaunch`.
- Değiştirilmesi M3 testlerini ve davranışını etkiler; özellikle scene'in en
  kaba kuantizasyonu ve `STOP ALL`'ın kuyruğu atması bilinçlidir.
