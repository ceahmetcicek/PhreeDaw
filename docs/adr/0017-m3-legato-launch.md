# 0017 — Legato launch: clip değişiminde fazı taşımak

Durum: **Kaldırıldı** (ADR 0110, 31 Ekim 2026). Tarihsel kayıt.

## Karar

- `LaunchProps::legato` artık launcher tarafından yorumlanıyor. Yeni clip'in
  legato bayrağı açıksa ve o track'te **zaten çalan** bir clip varsa, yeni clip
  sıfırdan başlamaz: eski clip'in başlangıcından bu yana geçen sürenin, yeni
  clip'in döngü uzunluğuna göre fazı devralınır.

      phase        = (launchBoundary - oldStart) mod newCycle
      newStart     = launchBoundary - phase

  Böylece nota ızgarası kesintisiz devam eder; "groove" clip değişiminde
  sıfırlanmaz.
- `newCycle`, yeni clip'in **loop penceresi** etkinse
  `(loopEnd - loopStart) * samplesPerBeat`, değilse
  `ClipContent::lengthBeats * samplesPerBeat`'tir (ADR 0016).
- Track sessizse (`active == -1`), eski clip yoksa veya legato kapalıysa
  davranış değişmez: yeni clip kendi başından başlar.
- Legato yalnız **slot ve scene launch**'larında uygulanır; aynı kural her
  track için ayrı ayrı işler. Arrangement playback'i placement tabanlıdır ve
  legato kavramı orada yoktur.
- UI: Session View'da seçili slot için `LEGATO` düğmesi. Değişiklik
  `model::SetLaunch` komutuyla yapılır; undo/redo'ya girer, oturum kaydedilir
  ve launcher yeniden kurulur. Launcher launch prop'larını build anında
  snapshot'ladığı için düğme transport **dururken** çalışır (quantize ile aynı
  sınır).
- Faz hesabı `applyDue()` içinde, tam launch sınırında yapılır; blok o sınırda
  bölünmüş olduğu için sample-accurate kalır.

## Neden

`LaunchProps::legato` M1'den beri modelde ve `.phd` şemasında vardı; launcher
yalnız quantize ve scene'i okuyordu. Legato'yu UI'da ayrı bir "legato modu"
olarak tutmak, modeldeki tek kaynak ilkesini bozardı. Alanı yorumlamak ek
şema değişikliği gerektirmez.

Fazı taşımak, örnek tabanlı tek-atış sampler'da "notayı kesme" gerektirmez:
yeni clip'in zaman çizelgesi geriye kaydırılır, geçmiş notalar zaten
çalınmaz, sonraki notalar aynı ızgaraya düşer. Bu, motorun mevcut
sample-accurate zamanlayıcısıyla uyumludur.

## Bilinçli sınırlar

- Legato yalnız Session View'dadır; arrangement'ta clip'ler placement'tan
  başlar.
- Legato bayrağı **yeni** clip'e aittir; eski clip'in bayrağı sonucu etkilemez.
- Faz, eski clip'in başlangıcından ölçülür; eski clip'in kendi loop'u faz
  hesabında ayrıca modüle edilmez (elapsed zaten yeni cycle'a göre sarılır).
- Legato değişikliği çalarken de yapılabilir (ADR 0019) ve sonraki switch'i
  etkiler; çalan clip'in fazını değiştirmez.
- Not-off yoktur (tek atış sample'lar); legato "nota sürdürme" değil, faz
  sürekliliğidir.
- Follow action hâlâ yoktur.

## Sonuçları

- `ClipLauncher` — runtime `Clip::legato`, `applyDue()` içinde faz devri;
  mevcut `startSample`/`scheduleSegment` mekanizması değişmeden kullanılır.
- `MainComponent` — `LEGATO` düğmesi, `toggleSelectedLegato()`,
  `refreshLegatoButton()`; `SetLaunch` + rebuild + otomatik kayıt.
- `m3_unit` — legato açık/kapalı iki senaryoda yeni clip'in notasının launch
  sınırına göre bir beat erken/geç çalması.
- Değiştirilmesi M3 launch testlerini ve duyulan groove'u etkiler.
