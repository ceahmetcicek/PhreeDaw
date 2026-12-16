# 0019 — Canlı launch props: rebuild'siz quantize / legato / follow

Durum: **Kaldırıldı** (ADR 0110, 31 Ekim 2026). Tarihsel kayıt.

## Karar

- `ClipLauncher`, build anında snapshot'ladığı launch prop'larını artık
  çalarken de güncelleyebiliyor. Message thread'den audio thread'e var olan
  SPSC ring üzerinden bir `LaunchProps` isteği gider; audio thread bir sonraki
  blokta o slotun runtime clip'ine şunları yazar:
  - `quantize` → sonraki launch'ın sınırı,
  - `legato` → sonraki clip değişiminin faz devri,
  - `followAction` / `followAfterBeats` → aktif clip'in sonraki due kontrolü.
- Rebuild ve transport durdurma yok. Ring doluysa istek düşer (mevcut
  "blocking yok" politikası).
- UI'daki `LAUNCH QUANTIZE`, `LEGATO`, `FOLLOW ACTION` / `AFTER` değişiklikleri
  artık transport çalarken de yapılabilir: `SetLaunch` komutu modele yazılır,
  aynı değerler `requestLaunchProps()` ile launcher'a itilir, oturum kaydedilir.
- Yapısal değişiklikler hâlâ rebuild ister: slot ekleme/silme (slot tablosu
  değişir) ve clip loop değişikliği (zamanlama penceresi değişir). Bunlar
  transport dururken yapılır.
- Undo/redo: yalnız launch prop'ları değişmişse (placement/loop sabit) tüm
  slotların prop'ları canlı itilir, session çalmaya devam eder. Clip kümesi
  veya loop değişmişse launcher yeniden kurulur.

## Neden

M3'ün ilk diliminde launcher prop'ları build anında snapshot'lıyordu; quantize
veya legato değiştirmek için transportu durdurup launcher'ı yeniden kurmak
gerekiyordu. Bu, jam sırasında kabul edilemez bir kesinti ve "canlı quantize"
maddesinin önündeki tek engeldi. Ring zaten lock-free ve message thread'den
audio thread'e veri taşıyor; payload'ı küçük bir `LaunchProps` kopyası yapmak
yeni bir threading modeli gerektirmiyor.

Rebuild'i yalnız gerçekten yapısal değişikliklere (slot tablosu, loop
zamanlaması) bırakmak, hem ses kesintisini hem de playhead sıfırlama riskini
azaltır.

## Bilinçli sınırlar

- Quantize değişikliği **zaten kuyrukta bekleyen** bir launch'ın hedef
  sample'ını değiştirmez; o launch istek anındaki quantize ile planlanmıştır.
  Yeni değer sonraki isteklerde geçerlidir.
- Follow timing'i aktif clip'te değiştirilirse due anı yeniden hesaplanır;
  yeni süre geçmişse follow bir sonraki blokta hemen tetiklenebilir.
- Legato yalnız sonraki switch'i etkiler; çalan clip'in fazını değiştirmez.
- Tempo canlı değişimi ayrı bir ADR'de (0020) ve ayrı bir atomik hand-off ile
  yapılır; launch prop ringi kullanılmaz.
- Loop ve slot ekle/sil hâlâ rebuild + transport durdurma gerektirir.
- Ring 64 istek tutar; toplu undo gibi durumlarda fazlası sessizce düşer.

## Sonuçları

- `ClipLauncher` — `Request::Kind::LaunchProps`, `requestLaunchProps()`,
  drain'de runtime prop güncellemesi; `Request` payload'ı `LaunchProps`.
- `MainComponent` — `changeQuantize`, `toggleSelectedLegato`,
  `changeFollowAction`, `changeFollowAfter` artık rebuild etmiyor;
  `pushLaunchPropsToLauncher()` undo için tüm slotları canlı güncelliyor.
- `m3_unit` — launcher Bar ile kurulup çalarken Off'a çevrilen slotun bir
  sonraki blokta başlaması (rebuild olmadan), transport pozisyonunun
  korunması.
- Metre canlı olursa `beatsPerBar` ve bar kuantizasyonu yeniden hesaplanmalıdır;
  bu ADR onu kapsamaz.
