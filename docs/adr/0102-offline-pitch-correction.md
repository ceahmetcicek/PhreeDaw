# 0102 — Çevrimdışı monofonik perde düzeltme

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Sample editörüne **Pitch**
düğmesi geldi: seçili aralıktaki (seçim yoksa tüm clip'teki) her durağan notayı
kromatik olarak en yakın yarım tona ya da seçilen anahtarın major, natural /
harmonic / melodic minor, pentatonik veya kilise modu dizisine oturtur; güç
(%0–100) uygulanan düzeltmeyi ölçekler, yeni bir 32-bit float WAV yazar ve
clip'i tek undo adımında o dosyaya çevirir.

## Sorun

Checklist'teki “Perde düzeltme (pitch correction)” boştu. Mevcut
`warp.transpose` tüm clip'i sabit bir oranla kaydırıyordu; bir vokal veya tek
sesli enstrümanın notalarını tek tek ölçüp düzeltmenin yolu yoktu. Clip menüsü
de yalnız ±1/±12 yarım ton sunuyordu. Yeni bir clip türü gerekmiyor: sample
editörünün dosya değiştiren onarım yolu (ADR 0099) bunun için yeterli.

## Karar

### Analiz

- Aralık **content sample** cinsindendir; boş seçim tüm clip demektir. En az
  2048 örnek (48 kHz'de ~43 ms) gerekir; daha kısası “select at least … ms”
  ile reddedilir.
- 2048 örnek çerçeve, 512 örnek hop. Çerçeve **dikdörtgen** pencerelenir,
  yalnız DC ortalaması çıkarılır. Hann penceresi otokorelasyonu kendi düşen
  üçgen penceresiyle çarptığı için tepeyi birkaç sent tiz gösteriyordu;
  dikdörtgen pencere bu sapmayı kaldırdı.
- Normalize otokorelasyonun **ilk güçlü yerel tepesi** periyot kabul edilir;
  global maksimum alınsaydı bir oktav aşağı (ikinci periyot) seçilirdi. Tepe
  parabolik olarak alt-örnek çözünürlüğe taşınır. 40–1500 Hz dışı ve RMS'i
  `1e-4`'ün altındaki çerçeveler sessiz sayılır.
- Ölçülen MIDI değeri beş çerçevelik medyanla yumuşatılır; vibrato ve tek
  hatalı çerçeve hedefi her 10 ms'de değiştirmez.
- Hedef, kromatik modda en yakın yarım tondur (`round(midi)`). Bir ölçek
  seçildiğinde ölçülen notanın bir oktav altı ve üstü arasındaki izinli
  notalardan en yakını seçilir; böylece ölçek sınırındaki bir nota köke değil,
  gerçekten en yakın izinli notaya gider.
- Aynı tablo her ölçeği tanımlar: major `0 2 4 5 7 9 11`, natural minor
  `0 2 3 5 7 8 10`, harmonic minor `0 2 3 5 7 8 11`, melodic minor (çıkıcı)
  `0 2 3 5 7 9 11`, pentatonik major `0 2 4 7 9`, pentatonik minor
  `0 3 5 7 10`, Dorian `0 2 3 5 7 9 10`, Phrygian `0 1 3 5 7 8 10`,
  Lydian `0 2 4 6 7 9 11`, Mixolydian `0 2 4 5 7 9 10`, Locrian
  `0 1 3 5 6 8 10`. Eşit uzaklıkta (ör. doğal minörde B, Bb ve C'ye eşit)
  alt aday kazanır.
- Hedef ile ölçüm arasındaki fark **10 sentin altındaysa düzeltme yapılmaz**:
  tahmincinin birkaç sentlik hatası akortlu bir notayı yeniden yazmamalıdır.
  Yarım tondan fazla fark (oktav hatası) güvenilmez sayılır ve o çerçeve
  düzeltilmez.

### Segmentler ve render

- Hedefin değiştiği çerçevede yeni segment başlar; segment sınırları çerçeve
  başlangıçlarıdır. **50 ms'den kısa** segmentler (konsonant, geçiş, tek hatalı
  çerçeve) düzeltilmez.
- Her segmentin düzeltmesi, segmentteki ölçümlerin medyanı ile hedef arasındaki
  farkın **güç** ile çarpımıdır; ±12 yarım tonla sınırlanır. %50 güç, notayı
  hedefe yarı yolda bırakır; %0 hiçbir şey yazmaz.
- Segment, `SignalsmithStretch::exact` ile aynı uzunlukta transpoze edilir:
  perde değişir, süre değişmez. Segmentin iki yanına **10 ms bağlam** eklenir;
  komşu segmentlerin pencereleri 20 ms'lik bölgede örtüşür ve ağırlıkları
  toplamı 1'dir. Düzeltilmeyen segmentler de aynı pencereye katılır; aksi hâlde
  düzeltilmiş komşu, ağırlığı sıfıra inerken kısılıp kesilirdi.
- Stereo dosyada iki kanal aynı segment ve aynı oranla işlenir. Mono dosyada
  sağ kanal analiz için solun kopyasıdır; çıktı yine mono yazılır.
- Tüm örnekler sonlu değilse sıfıra çekilir.

### Dosya, undo ve arayüz

- Sample editörünün **Cleanup** satırına `Pitch` düğmesi ve **Strength**
  kaydırıcısı eklendi (%0–100, varsayılan %100). Düğme bir
  menü açar: `Nearest semitone (chromatic)` ya da 12 kökün her biri için
  `Major` / `Minor` alt menüsü. Seçim varsa yalnız o aralık, yoksa tüm clip
  işlenir; düğme geçerli/çözülmüş bir clip varken etkindir.
- Dosya adı `<ad> (pitched).wav`; diğer onarımlarla aynı klasör sırası
  (kaynak klasör → `Documents\PhreeDaw Recordings` → geçici klasör) ve aynı
  benzersiz ad kuralı kullanılır.
- Tek `CommandGroup`: `AddAudioFile` → `SetClipContent` → (warp açıksa)
  `SetClipWarp`. Warp açıksa yazılan buffer render edilmiş içeriktir; warp aynı
  grupta kapatılır ve çapaları temizlenir, böylece dosya ikinci kez gerilmez.
- Durum satırı `pitch: 3 note(s) · median 24 cents · C major` biçimindedir;
  kromatikte son alan `chromatic` olur. Düzeltme yoksa nedeni yazılır (“no
  steady pitch to correct” gibi).
- İşlem message thread'inde, bellekteki buffer üzerinde çalışır; audio thread'e
  iş, kilit veya ayırma eklenmez.

## Sınırlar

- **Monofoniktir.** Akor, çok sesli kaynak ve güçlü inharmonikler tek ve
  kararsız bir perde olarak okunur; bu durumda ya hiç düzeltme yapılmaz ya da
  yalnız baskın ses oturtulur. Vokal armonileri ve enstrüman akorları için
  uygun değildir.
- **On bir dizi ve %0–100 güç vardır.** 12 kök ve major,
  natural/harmonic/melodic minor, pentatonik major/minor, Dorian, Phrygian,
  Lydian, Mixolydian, Locrian seçilebilir. Kromatik modda hedef her zaman en
  yakın yarım tondur. Ölçek seçimi bir notayı yarım tondan fazla kaydırabilir;
  bu da formant kaymasını büyütür.
- **Formant koruması yoktur.** Büyük düzeltmelerde (özellikle ±5 yarım tondan
  fazla) vokal tınısı “chipmunk” tarafına kayabilir. Cihaz yalnız perdeyi
  döndürür; formant kaydırma veya rezonans telafisi yapmaz.
- Segment içinde perde sabittir: segment boyunca süren glissando/vibrato tek
  oranla düzeltilir; perde eğrisi izlenmez. Segment sınırlarındaki çapraz
  geçiş 20 ms'dir; çok hızlı notalarda segment 50 ms'den kısa kalıp
  düzeltilmeden geçebilir.
- **Gerçek zamanlı insert değildir.** Canlı izleme, otomasyon ve plugin
  gecikmesi yoktur; işlem bitene kadar arayüz kısa süre donabilir. Yeni dosya
  her düzeltmede yazılır, eski dosyalar diskte kalır.
- Session View bu clip'i bankadaki ses üzerinden çaldığı için perde düzeltmesi
  orada duyulmaz; düzeltme audio clip'in dosyasını değiştirdiği için yalnız
  arrangement ve export yolu etkilenir.

## Doğrulama

- `pitch_correction_pulls_a_flat_note_to_the_semitone`: 1 s, 48 kHz, 230 Hz
  sinüs (A#3'ün 23 sent altı) → çıkış **233,08 Hz ±3 Hz**; tüm örnekler sonlu.
- `pitch_correction_leaves_an_in_tune_note_alone`: tam 220 Hz sinüs → rapor
  `applied=false`, buffer birebir aynı.
- `pitch_correction_corrects_both_stereo_sides`: iki kanal da 230 Hz → sol
  kanal 233,08 Hz'e çıkar, uzunluklar aynı, iki taraf −60 dB'nin altında
  farkla kalır.
- `pitch_correction_tracks_a_note_change`: 1,2 s içinde 230 Hz → 290 Hz;
  iki notadan **iki düzeltilmiş segment** çıkar, ilk yarı 233,08 Hz ve ikinci
  yarı 293,66 Hz ölçülür.
- `pitch_correction_snaps_to_a_major_scale`: 235 Hz (A#3 ile B3 arası) C majör
  seçilince **246,94 Hz (B3) ±3 Hz**'e oturur; A#3 dizide olmadığı için
  kromatik sonuçtan farklıdır.
- `pitch_correction_scale_targets_match_the_mode`: C kökünde hedef tablosu
  ölçekleri ayırır — harmonic minörde B4→71, natural minörde B4→70;
  melodic minörde A4→69, natural minörde A4→68; pentatonik major F→64,
  pentatonik minor E→63, Dorian E→63, Phrygian D→61, Lydian F→64,
  Mixolydian B→70, Locrian D→61. Adlar (`harmonic minor`,
  `Pentatonic minor`) da doğrulanır.
- `pitch_correction_snaps_to_harmonic_minor`: 500 Hz (B4'ün 21 sent tizi)
  C harmonic minor seçilince **493,88 Hz (B4) ±3 Hz**'e iner; natural minör
  aynı notayı Bb veya C'ye çekerdi.
- `pitch_correction_half_strength_moves_halfway`: 230 Hz (A#3'ün 23 sent
  altı) %50 güçle **231,53 Hz ±2 Hz**'e, yani yarı yola gelir; tam güçteki
  233,08 Hz'den farklıdır.
- `pitch_correction_zero_strength_leaves_the_clip_alone`: %0 güç raporu
  `applied=false`, neden `strength is zero`, buffer birebir aynı.
- `pitch_correction_refuses_a_selection_too_short_to_analyse`: 1000 örneklik
  seçim reddedilir, buffer değişmez.
- m3 **230/230**, model **71/71**, `ctest` **11/11**; golden
  `d3ba07cd1e41de87` değişmedi. Release app derlendi ve kurulum adımı çalıştı.
- **Pencere turu yapılmadı:** kullanıcı bilgisayarı kullandığı için `Pitch`
  düğmesinin yeri, gerçek bir WAV üzerinde dosya yazımı, undo ve dinleme
  denenmedi.
