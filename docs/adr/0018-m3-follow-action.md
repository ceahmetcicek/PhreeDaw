# 0018 — Follow action: clip süresi dolunca otomatik geçiş

Durum: **Kaldırıldı** (ADR 0110, 31 Ekim 2026). Tarihsel kayıt.

## Karar

- `LaunchProps` iki alan kazandı:

  ```cpp
  FollowAction followAction = FollowAction::None;  // None/Next/Previous/Random/Stop
  double followAfterBeats = 4.0;                   // clip aktif olduğundan itibaren
  ```

  Süre **beat** cinsindendir (tempo/metreden bağımsız müzik zamanı), clip'in
  loop uzunluğundan bağımsızdır ve clip'in aktif olduğu sample'dan ölçülür.
- `.phd` **schemaVersion 4** oldu. `launch` nesnesine `followAction` (string) ve
  `followAfterBeats` (sayı) eklendi. v1–v3 dosyaları `None` / 4 beat varsayımıyla
  okunur; v4'te alanlar zorunludur ve doğrulanır (bilinmeyen eylem, sonsuz/≤0/
  >4096 beat reddedilir). Golden fixture v2 kaldığı için ses hash'i değişmedi.
- Launcher davranışı:
  - `followDue = activeStartSample + round(followAfterBeats * samplesPerBeat)`.
  - Next/Previous aynı track'teki **dolu** slotlar arasında sararak ilerler.
  - Random, track'in dolu slotlarından birini seçer; RNG audio-thread içinde
    xorshift ve sabit tohumludur (deterministik, allocation yok).
  - Stop track'i susturur (`allNotesOff`, `active = -1`).
  - Geçiş, due sample'ında yeni clip'i **başından** başlatır; legato bir launch
    jestidir, follow kuralı değildir.
- Sample-accurate: process döngüsü pending launch sınırlarında olduğu gibi
  follow due sınırında da bloğu böler; `applyDue` sonrası `applyFollows` o
  segmentin başında çalışır. Geçiş sample'ı blok kenarına yuvarlanmaz.
- UI: Session View'da seçili slot için `FOLLOW ACTION` (Off/Next/Previous/
  Random/Stop) ve `AFTER` (1/2, 1, 2, 4, 8 bar) combo'ları. Değişiklik
  `model::SetLaunch` komutuyla yapılır; undo/redo, otomatik kayıt ve launcher
  rebuild'i vardır. Launcher launch prop'larını build anında snapshot'ladığı
  için düzenleme transport dururken yapılır.

## Neden

Follow action, M3'ün roadmap'te kalan son çalma davranışıydı. Ayrı bir
"ileri seviye launcher" katmanı kurmak yerine var olan `LaunchProps`'a
eklemek, tek clip modelini ve "her model mutasyonu komuttan geçer" kuralını
korur. Süreyi beat cinsinden tutmak, tempo/metre değişiminde müzik zamanının
doğru kalmasını sağlar; sample cinsinden tutmak tempo değişince anlamını
yitirirdi.

Şema sürümünü artırmak, eski binary'lerin v4 dosyayı sessizce yanlış
okumasını engeller; v1–v3'ün varsayımla açılması ise additive ve geri dönüşü
pahalı olmayan bir geçiştir (v3 track miksiyle aynı desen, ADR 0011).

## Bilinçli sınırlar

- Follow action yalnız Session View'da; arrangement placement tabanlıdır.
- Eylemler track içi slotlarla sınırlı: "belirli bir sahneye atla", "başka
  track'e geç" veya "scene tetikle" yoktur.
- Random tohumu sabittir; kullanıcı tarafından seçilemez ve oturumlar arası
  aynı deseni üretir. Gerçek rastgelelik M6/M7 işi.
- Follow süresi loop uzunluğundan bağımsızdır; kısa loop'lu bir clip follow
  süresi dolana kadar birkaç kez döner.
- Legato follow geçişine uygulanmaz (yeni clip baştan başlar).
- Follow değişikliği çalarken de yapılabilir (ADR 0019); yeni süre geçmişse
  follow bir sonraki blokta hemen tetiklenebilir.
- Next/Previous yalnız dolu slotları atlar; boş slot oluşturma hâlâ yoktur.
- `.phd` v4'ü okuyamayan eski bir binary dosyayı reddeder.

## Sonuçları

- `model/include/phree/model/Clip.h` — `FollowAction`, alanlar, doğrulama.
- `model/src/Persistence.cpp` — v4 yazım/okuma, v1–v3 varsayılanları, hata
  mesajları; `Persistence.h` sürüm açıklaması.
- `ClipLauncher` — `followDue`, `applyFollows`, `nextFollowSlot`,
  `randomFollowSlot`, blok bölme; `Clip` runtime alanları.
- `MainComponent` — `FOLLOW ACTION` / `AFTER` combo'ları, `refreshFollowControls`,
  `changeFollowAction`, `changeFollowAfter`; transport paneli 170 px'e çıktı.
- Testler: v3→varsayılan ve v4 round-trip/red (model); Next→Stop zincirinin
  tam due sample'ında geçmesi (M3).
- Değiştirilmesi M3 launch testlerini, `.phd` v4 yazımını ve duyulan geçişleri
  etkiler.
