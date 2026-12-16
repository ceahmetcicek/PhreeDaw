# 0050 — Canlı MIDI klavye, kayıt ve metronom

Durum: **Kabul edildi** (kullanıcı: "MIDI klavyeyle çalma/kayıt + metronom").

## Sorun

M3'te MIDI girişi yoktu: M2'de bir `MidiInput` yolu vardı ama M3'ün iki motoru
(`ArrangementPlayer`, `ClipLauncher`) yalnızca modeldeki notaları çalıyordu.
Metronom da yoktu (M0'ın `engine::ClickSource`'u M1/M2'de kaldı). Sonuç: klavyeyle
bir şey çalınamıyor, duyulan bir şey kaydedilemiyordu.

## Karar

### 1. Giriş: tek SPSC kuyruk

`m3::LiveMidi` (256 olay, sabit): üretici MIDI callback'i (message thread), tüketici
hangi motor duyuluyorsa onun `process()`'i (audio thread). İki motor aynı işaretçiyi
tutar; aynı anda yalnızca biri çalıştığı için SPSC kuralı bozulmaz. Kuyruk dolunca
olay **düşer**, callback bloklanmaz (AGENTS.md kural 1–2).

- Nota, hedef track'in **instrument** düğümüne (VST3 ise `noteOn/noteOff`, yerleşik
  sampler ise tek atış) gider. Pitch oranı, klip olaylarıyla aynı eşleme:
  `2^((pitch - rootNote)/12)`.
- Hedef track = **armed** track, yoksa seçili track. `REC`/arm bir UI durumudur;
  modelde `arm` alanı yok (şema değişikliği bu dilimin dışında).
- Transport **dururken de** duyulur: ses çıkacak bir şey varsa (kuyrukta olay, basılı
  tuş veya 128 blokluk kuyruk) motor grafiği çalıştırır ama transport'u ilerletmez.
  Bu "monitoring" playback değildir; transport konumu ve `isPlaying()` değişmez.
  Klip zamanlaması mutlak örnek tabanlı olduğu için, monitoring düğüm saatini
  ilerletir; play'e basınca düğümler `resetSamplers(transport.position())` ile
  yeniden hizalanır (yoksa ilk blok nota kaçırırdı).

### 2. Kayıt: seçili klip, tek komut

- `REC` + arm; transport çalarken MIDI callback'i notaları toplar. Konum
  `positionSamples()` (blok başı, ~5–10 ms jitter) üzerinden beat'e çevrilir ve
  klip döngüsüne sarılır (`MidiTake`: origin + cycle, taşan notalar döngü sonunda
  kesilir).
- Beat **callback thread'inde** damgalanır, sonra `m3::TakeQueue` (256 olay,
  sabit, SPSC) ile message thread'e geçer: `MidiTake`'in vektörünü yalnız timer
  büyütür. Böylece MIDI callback'i ayırma yapmaz ve commit ile nota gelişi
  arasında veri yarışı olmaz (AGENTS.md kural 1–2).
- Bitişte (REC kapat / transport dur) tek bir `model::SetPattern` komutu: kayıt
  tek undo adımıdır, proje dosyasına normal yolla yazılır.
- Hedef: **seçili MIDI/pattern klip** (arrangement'ta timeline seçimi, Session'da
  slot). Seçim yoksa ya da klip armed track'te değilse REC reddeder ve durum
  satırında ne yapılacağını söyler. Boş slot'a otomatik klip yaratmak bu dilimde
  yok — kayıt sessizce yanlış yere gitmesin.

### 3. Metronom: motorun dışında, yalnız dinleme

`engine::ClickSource` + yerel bir `engine::Transport` (tempo + playing) doğrudan
callback'te, motorun çıkışının **üstüne** karıştırılır:

- Blok başlangıcı motorun `process()`'inden **önce** okunur (`positionSamples()`).
  Sonra okunsaydı tık bir blok erken gelirdi — testte tam olarak bu yakalandı.
- Yalnız monitoring: hiçbir klibe yazılmaz, `exportMixdown` kendi motorunu
  kullandığı için dışa aktarmaya da girmez.
- Eğri transport'un mutlak örnek eksenidir: seek ve loop sarmalarında tık yine
  doğru beat'e düşer. Vurgu her 4 beatte (M0'ın sabit 4/4'ü).
- Durum `settings.txt`'ye yazılır (`click=1`) ve açılışta geri yüklenir.

## Reddedilenler

- **Monitoring'i ayrı bir sampler'la yapmak:** track'in insert zinciri, fader'ı ve
  pan'ı atlanırdı; duyduğun ses kaydedilen ses olmazdı.
- **Transport dururken klibi de çalmak:** "monitoring" playback'e dönüşür, kullanıcı
  durduğunu sanırken proje akar.
- **Kayıtta niceleme (quantize):** çalınanı olduğu gibi kaydetmek doğru varsayılan;
  piano roll'da niceleme zaten var (ADR 0040).
- **Tık'ı master'a kalıcı bir düğüm olarak eklemek:** export ve plugin gecikmesi
  hesaplarına girer, monitoring-only olmaktan çıkardı.

## Sınırlar

- Otomatik klip yaratma yok (yukarıda): boş slot'a kayıt için önce klip açılmalı.
- Session görünümünde canlı notalar yerleşik sampler'a gider (launcher'da plugin
  instrument yok); arrangement'ta VST3 instrument de çalar.
- Sample-accuracy: canlı girişte olay blok başına yuvarlanır (fiziksel sınır),
  klip zamanlaması ise örnek hassas kalır.
- Bu ortamda MIDI cihazı yok: kuyruk→motor→ses yolu başsız testlerle, kayıt
  matematiği `MidiTake` testleriyle, metronom ızgarası transport'lu render testiyle
  doğrulandı. Gerçek klavyeyle uçtan uca deneme kullanıcıda.
