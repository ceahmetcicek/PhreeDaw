# 0093 — Nota bağlama ve ızgarada ayırma

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Saf yardımcılar yedi testle,
menü yolu kurulu Release'de gerçek pencerede doğrulandı (aşağıda).

## Sorun

Checklist 4.5 "`◐ MIDI dönüşümleri (notaları şekillendirme, bağlama, ayırma)`"
maddesinde şekillendirme tarafı vardı — legato, quantize, humanize, transpose,
chord, arpeggiate (ADR 0061) — ama **bağlama ve ayırma yoktu**. İki uç uca
notayı tek notaya indirmek için kullanıcı ikisini silip yeniden çizmek
zorundaydı; uzun bir notayı ızgaradan bölmek için de aynı notayı elle yeniden
yazmak gerekiyordu. Arrangement'ta clip için CTRL+E/CTRL+J vardı (ADR 0038);
nota için yoktu.

## Karar

### Saf yardımcılar — `apps/m3/src/PatternEdit.h/.cpp`

İkisi de `model::Pattern` alır, düzenlenmiş kopya döner; projeye, komuta veya
JUCE'ye dokunmaz. Mevcut araçlarla aynı seçim kuralı: **seçim boşsa tüm
notalar**.

```cpp
[[nodiscard]] model::Pattern joinNotes (model::Pattern, const std::vector<std::size_t>& selection);
[[nodiscard]] model::Pattern splitNotesAtGrid (model::Pattern, const std::vector<std::size_t>& selection,
                                               double grid);
```

**Bağlama (`joinNotes`).**

- Notalar `(pitch, beat)` sırasına dizilir, aynı perdede yürünen zincir tek
  notada toplanır: sonraki notanın başlangıcı öncekinin bitişine
  `1e-6 beat` içinde değiyor ya da ondan önce başlıyorsa birleşir.
- Birleşen notanın **başlangıcı ilkinin**, **uzunluğu en son bitenin** (yani
  `max(bitiş) − başlangıç`), **velocity'si ilkinin** olur. Böylece zincir
  boyunca tek bir "ilk vuruş" karakteri korunur.
- **Seçili olmayan nota zinciri keser**: seçili iki nota, aralarında seçili
  olmayan aynı perdeli bir nota varsa birleşmez.
- Farklı perdeler ve aralık bırakan notalar birleşmez; sonuç döngü içinde
  kalır (birleşme yalnız bitişleri büyüttüğü için taşma olmaz).
- Yutulan notalar çıkarılır; kalanların sırası korunur. Piano roll yazmadan
  önce `model::sortNotes` çağırdığı için ekrandaki sıra ayrıca düzeltilir.

**Ayırma (`splitNotesAtGrid`).**

- Kesim noktaları yalnız **ızgara çizgileridir**: ilk aday
  `ceil((beat + grid) / grid − ε) · grid`, sonraki adaylar `+ grid`. Böylece
  ızgara dışı başlayan bir notada bile **ilk parça en az bir ızgara adımı**
  olur.
- Son kesim yalnızca **kuyruk en az bir adım** kalıyorsa yapılır; 1/16'lık bir
  notada veya 1/16 ızgarada 0.3 beat'lik notada hiç bölünmez, kırıntı
  üretilmez.
- Parçalar aynı perde ve velocity'yi taşır. İlk parça notanın **yerinde**
  kalır, kalanlar dizinin **sonuna** eklenir (mevcut araçların "eklenen
  notalar sona" kuralı).
- Toplam parça sayısı `maxPatternNotes` sınırını aşacaksa o notaya hiç
  dokunulmaz: sessizce bir parça kaybetmek yerine işlem no-op olur.
- Geçersiz ızgara (`≤ 0`, NaN, sonsuz) pattern'i olduğu gibi döndürür.

### Arayüz — `PianoRoll` TOOLS menüsü

- `Join  (same-pitch ties)` ve `Split at grid  (1/16)` maddeleri eklendi;
  ayırma maddesi **o anki ızgarayı** etiketinde gösterir (`gridBox_.getText()`).
- İkisi de `applyTool(..., keepSelection = false)` kullanır: bağlama indeksleri
  kaydırır, ayırma diziye parça ekler; seçim değerle taşınsa bile eski
  indeksler artık aynı notaları göstermez. Bu yüzden seçim temizlenir.
- Her eylem tek `SetPattern` komutudur: **tek undo**. Yeni komut yolu veya
  model alanı açılmadı; `.phd` şeması değişmedi.

### Sınırlar (bilinçli)

- Bağlama yalnız **değen/üst üste binen** notaları birleştirir; aralık
  bırakan aynı perdeli notaları "hepsini tek notaya çevir" diye birleştirmez.
- Cross-pitch bağlama, glide/portamento anlamı yok: sonuç yalnız notadır.
- Ayırma playhead'de veya seçim kenarında değil, **ızgarada** bölünür; üçleme
  ızgaraları ve serbest kesim yok.
- Bölünen parçalar otomatik seçilmez; bağlama sonrası seçim temizlenir.
- Nota kimliği (id) yok; velocity eğrisi bölmede kopyalanır, bağlamada
  ilkininki geçerlidir — iki farklı velocity tek notada birleşemez.

## Doğrulama

- Yedi test (`apps/m3/tests/note_transform.cpp`): değen notaların birleşmesi
  (velocity ilkinin), üst üste binme + üçlü zincir, aralık/farklı perde
  dokunulmaması, seçim (kısmi birleşme ve seçili olmayan nota bariyeri),
  1/4'te bir beat'lik notanın dört parçaya bölünmesi, kısa notanın/ızgara dışı
  kuyruğun korunması, seçimli ayırma. `model::isValid` her sonuçta tutuyor.
- `phree_m3_tests` **191/191**, `ctest` **11/11**, golden hash
  `d3ba07cd1e41de87` değişmedi.
- **Pencere (kurulu Release, kopya proje `build/window-check/join-split.phd`):**
  beş notalı pattern (iki değen C4, aralıklı iki E4, 1 beat'lik G4) açıldı;
  TOOLS → **Join**: dosyada **4 nota**, ilk nota `[0, 0.5, 60, 0.8]` (velocity
  ilkinin), E4 çifti ve G4 dokunulmadı; tek `CTRL+Z` beş notayı aynen geri
  getirdi. TOOLS → **Split at grid (1/16)**: **8 nota** — 1 beat'lik G4 dört
  0.25'lik parçaya bölündü, 0.25'lik notalar bölünmedi; tek `CTRL+Z` beş
  notaya döndü.
