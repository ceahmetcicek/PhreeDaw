# 0123 — Master kanalında cihaz zinciri

Durum: **Kabul edildi ve uygulandı** (11 Kasım 2026). ADR 0069'daki master
fader'ını ve ADR 0041 / 0082'deki insert zinciri ile kanal şeridini master'a
genişletir.

## Bağlam

Master kanalında yalnız fader vardı. Mix'in tamamına limiter, EQ ya da
kompresör koymanın tek yolu bir grup track açıp bütün track'leri ona
yönlendirmekti ("Master Bus"). Bu hem gereksiz bir kanal hem de yanlış bir
zihinsel model: her track zaten master'a gidiyor.

## Karar

- Projede listede görünmeyen bir **master track** var: `model::masterTrackId`
  (2^53 − 1), tür `group`, ad `Master`. `Project::tracks()` onu içermez,
  timeline ve mikser şeritleri değişmez.
- `Project::findTrack (masterTrackId)` onu döndürür. Bu yüzden mevcut cihaz
  komutları — `SetTrackInserts`, `SetTrackInsertChain`, `SetTrackStrip` —
  master'ı da düzenler; yeni komut yok, undo aynı yoldan geçer. Diğer setter'lar
  (gain, pan, ad, routing, klip) master'ı reddeder; master'ın seviyesi
  `masterGainDb` olarak kalır.
- Insert id'leri master dahil projede tektir. Hiçbir track master'ın id'sini
  alamaz.
- Ses yolu: tüm track'ler → master insert'leri → master EQ → master COMP →
  master fader. Zincirin ilk düğümü toplama noktasıdır, PDC orada hizalar.
  Bypass edilmiş ya da boş bir zincir yolda hiç yoktur: master'ında cihaz
  olmayan proje eskisiyle bit bit aynı çalar (golden hash değişmedi).
- Arayüz: arrangement'taki MASTER satırına (fader dışında) ya da mikserdeki
  master şeridine tıklamak master'ı seçer; Device view master'ın zincirini ve
  şeridini gösterir. Bir track ya da klip seçmek seçimi geri alır.
- Dosya: şema **v28**, köke isteğe bağlı `"master"` nesnesi (`inserts`,
  `insertGroups`, `strip`, track'tekiyle aynı biçim). Master'da cihaz yoksa
  anahtar yazılmaz.

## Bilerek dışarıda kalanlar

- ~~Master cihaz parametrelerinin **otomasyonu** yok.~~ ADR 0124 ile geldi
  (19 Aralık 2026): master fader'ı ve master cihaz parametreleri MASTER
  satırında şerit olarak otomasyona bağlanır.
- Mix snapshot'ları (ADR 0085) master zincirini kaydetmez/geri yüklemez;
  yalnız master fader'ını.

## Sonuçlar

- "Master Bus" grubu gerekmez; eski projelerdeki böyle bir grup elle
  kaldırılıp cihazları master'a taşınabilir.
- Testler: `master_devices_are_schema_v28_undoable_and_unique` (model, dosya,
  undo, id tekliği) ve `master_insert_chain_processes_the_mix_and_bypass_is_bit_exact`
  (motor: sıra, PDC, bypass null testi).
