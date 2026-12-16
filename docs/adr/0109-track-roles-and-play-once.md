# 0109 — MIDI ve audio track ayrımı, MIDI clip'te tek çalma

Durum: **Kabul edildi ve uygulandı (31 Ekim).** Şema v24. Model, motor ve araç mantığı testli;
akışlar kurulu Release'de pencerede denendi (ayrıntı STATUS). Ses kulakla dinlenmedi.

## Sorun

Sahip ilk gerçek kullanımında bir kanala hem enstrüman hem ses dosyası ekleyebildi. İstediği yapı:
MIDI kanalı, audio kanalı, bus / send / return ve master; başka bir şey yok. Ayrıca MIDI clip içinde
loop aç/kapa istendi; "loop off" clip'te notalar yine de tekrar ediyordu.

## Karar

- `Track::audioTrack`: normal track ya MIDI (nota, tek enstrüman) ya audio (ses clip'leri, enstrüman
  yok). Grup ve return ayrı kalır. Yeni proje bir MIDI ve bir audio track ile başlar.
- Kural uygulamada: ait olmayan içerik karışmaz. Ses dosyası MIDI lane'ine bırakılırsa o noktada boş
  olan ilk audio track'e, yoksa yeni audio track'e gider. Enstrüman audio track'e bırakılırsa yeni MIDI
  track açılır. MIDI track'in başlığına bırakılan ses dosyası sampler olur ve eski enstrümanın yerini
  alır. Clip türü uymayan lane'e taşınmaz. Audio kaydı yalnız audio track'lere yapılır.
- Motorlar değişmedi, ikisini de toplar: eski projelerdeki karışık track'ler çalmaya devam eder.
- v23 ve öncesi yüklenirken: enstrümanı olmayan ve ses clip'i taşıyan ya da adı `Audio` ile başlayan
  track audio sayılır.
- Enstrüman seçimi browser'dan yapılır; track menüsünde liste yoktur, yalnız "Remove instrument".
- `Loop::once` (yalnız pattern clip): açıkken pattern bir kez çalar, clip'in kalanı sessiz kalır.
  Varsayılan tekrar etmektir, mevcut projelerin sesi değişmez. Piano roll'da `LOOP` / `ONCE` düğmesi.
  Session View bunu dikkate almaz.

## Sınırlar

Yapıştırma, track türünü denetlemez. Tek çalma Session View'da geçerli değildir.

Sıradaki ADR numarası: 0110.
