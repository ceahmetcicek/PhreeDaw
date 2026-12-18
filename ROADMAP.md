# PhreeDaw — Roadmap

Arrangement timeline, mikser, MIDI ve audio kanalları üzerine kurulu, Windows için açık
kaynak DAW. Tek geliştirici, AI destekli.

**Durum:** `apps/m3` tek uygulama. M0–M2 milestone uygulamaları ve CLAP host
31 Ekim 2026'da kaldırıldı (ADR 0111). 16 Aralık 2026'dan beri kaynak GitHub'da
açık (`ceahmetcicek/PhreeDaw`); güncel sürüm 0.2.0, durum `docs/STATUS.md`.
**Hedef v0.1:** ~9–12 ay

---

## 1. Vizyon

Tek bir cümle: *Klavyeden elini kaldırmadan pattern kurup arrangement'ta
düzenleyebildiğin, hafif ve hızlı bir DAW.*

### v0.1'de olacak
- Sınırsız track, FL tarzı step sequencer + piano roll
- Lineer arrangement + automation
- VST3 plugin hosting (crash isolation ile)
- WASAPI exclusive audio, düşük gecikme
- Kaydet / yükle / export
- Undo/redo

### v0.1'de olmayacak (bilinçli)
Video, notasyon, surround, ARA, Max/MSP tarzı patching, ağ üzerinden collab,
macOS, 32-bit plugin, VST2, CLAP, MPE (v0.2).

Kapsam disiplini bu projede 1 numaralı ölüm sebebi. Bu listeye ekleme yapmadan önce
iki kez düşün.

---

## 2. Lisans ve yığın

| Konu | Karar | Not |
|---|---|---|
| Lisans | **AGPLv3** | JUCE 8 AGPLv3; GPLv3/MIT bağımlılıklarla uyumlu, kod açık kalır (ADR 0035) |
| Dil | C++20 | |
| Framework | JUCE 8 (CMake + MSVC) | Audio device, MIDI, plugin hosting hazır geliyor |
| Plugin | **VST3** (GPLv3 yolu) | VST2 ve CLAP yok |
| Audio API | **WASAPI exclusive** (birincil) | Aşağıdaki nota bak |
| MIDI | Windows MIDI Services, WinMM legacy fallback | |
| Time-stretch | Signalsmith Stretch (MIT) | Vendor'lı, offline clip warp (ADR 0046) |
| Proje formatı | Klasör + sürümlenmiş JSON + binary medya | `<proje> Media/` (ADR 0103, 0104, 0112) |

### ⚠️ ASIO düzeltmesi
İlk planda ASIO'yu birincil yapmıştım. **Açık kaynak + GPL olunca ASIO SDK lisansı sürtünme yaratıyor** (GPL ile uyumlu değil, ayrı Steinberg anlaşması istiyor).

Karar: **v0.1'de ASIO yok.** WASAPI exclusive mode 48kHz/128 buffer'da ~10ms'e iniyor, çoğu kullanıcı için yeterli ve lisans temiz. ASIO daha sonra, isteğe bağlı, dinamik yüklenen ayrı bir modül olarak eklenir. Bu, "ASIO yok" diye eleştiri alacak — kabul et, README'de gerekçesini yaz.

---

## 3. Değişmez mimari kararlar

Bunlar pahalı ve geri dönüşü zor.

### 3.1 Tek `Clip` modeli
```
Clip = { contentRef (pattern|audio|midi), placement, loop }
```
- Pattern clip = `pattern` içeriğine referans veren clip
- Arrangement = mutlak `start` zamanlı clip

Tek model üzerinde arrangement, piano roll ve mikser. Ayrı modeller kurarsan
2. yılda geri dönüş yok.

### 3.2 Sample-accurate scheduler
Process blokları event sınırlarında bölünür. "Sonra eklerim" yok — sonradan eklenmiyor.

### 3.3 Audio thread sözleşmesi
Allocation yok, lock yok, syscall yok, exception yok. Lock-free SPSC queue ile mesaj thread'ine bağlanır. Denormaller flush edilir.

### 3.4 PDC (plugin delay compensation)
Plugin hosting ile aynı anda gelir, sonra değil. Latency graph üzerinde propagate edilir.

### 3.5 Undo/redo
Command pattern, transaction bazlı. Sonradan eklenmez.

---

## 4. Kilometre taşları

Her kilometre taşının çıkış koşulu: **çalışan, ses çıkaran bir uygulama.**
"Motor bitti, UI yok" diye bir ara durum yok.

> **Kapsam kararı (31 Ekim 2026, sahip):** Session View ve clip launcher
> ürünün parçası değildir, kaldırıldı (ADR 0110). M0–M2 milestone uygulamaları
> ve CLAP host da kaldırıldı; `apps/m3` hepsinin yerini alıyor (ADR 0111).
> Üçüncü parti VST3 işleri şimdilik bekliyor; öncelik native enstrümanlar ve
> PhlyAudio.

### M0–M2 — kaldırıldı (ADR 0111)
M0 spike, M1 iskelet ve M2 FL tarafı uygulamaları depodan çıkarıldı. Tarihçe
git'te duruyor. Yerlerine ayrı bir uygulama gelmedi:
`apps/m3` arrangement, mixer, MIDI/audio ve export'u tek pencerede taşıyor.

### M3 — DAW (güncel)
`apps/m3`: arrangement timeline, mixer/routing (grup, return, send, master),
insert cihazları (master dâhil, ADR 0123), sampler + PhlySynth + multisample
+ Drum Rack, VST3 enstrüman/efekt hosting (ayrı süreç, PDC), kayıt (punch,
loop take, comping, pre-count), automation ve MIDI CC, browser, şablonlar,
mixdown/stem export, proje medyası, canlı MIDI efektleri ve adım sekanslayıcı
(ADR 0113, 0122), MP3 export
(ADR 0114), hazır ses ağaçları (ADR 0115), kayıtlı baseline ve User Library
(ADR 0116). Ayrıntılı envanter ve doğrulama `docs/STATUS.md`'de.

### M4 — Arrangement (tamamlandı)
Timeline, clip yerleştirme, automation lane'leri, marker ve loop bölgesi;
sınırsız track, gruplar ve return'ler; master kanalı. Çıkış koşulu sağlandı:
bir parçayı timeline'da kurup düzenleyebiliyorsun.

### M5 — Plugin prod (VST3)
VST3 enstrüman ve efekt hosting, ayrı süreçte çökme yalıtımı, plugin durumu
projede, parametre otomasyonu ve PDC. CLAP yok. Kalan: sessiz plugin'ler için
preset/sample yükleme, taranamayan paketler ve gerçek plugin matrisinin
tamamlanması.

### M6 — Ürünleşme (büyük ölçüde hazır)
Save/load + şema migration (v1–v28), export/bounce (mixdown + stem + format + MP3),
template, keybinding, tema, undo tamamlandı; **track freeze yok**.
**Çıkış:** Bir projeyi kaydedip başka gün açabiliyorsun. v0.1 alpha.

### M7 — Cihazlar (sürekli)
22 dahili efekt (PhlyAudio portu, ADR 0043 — EQ8, COMP ve Multiband dâhil),
sampler (ADR 0054–0056), PhlySynth (ADR 0070), multisample (ADR 0107),
8 canlı MIDI efekti (ADR 0113, 0122) ve hazır ses kütüphaneleri (ADR 0115)
hazır. Pluck, granüler, WaveFM ve PhlyWave 9 Kasım'da kaldırıldı (ADR 0121);
kalan eksikler
`docs/STATUS.md` §5'te.
**Çıkış:** Kendi cihazlarınla plugin'siz bir parça yapabiliyorsun.

---

## 5. Riskler

| Risk | Etki | Karşılık |
|---|---|---|
| Audio thread correctness | Yüksek | Küçük, denetimli çekirdek, ağır test |
| WASAPI exclusive driver tuhaflıkları | Orta | Cihaz matrisi testi, shared mode fallback |
| Plugin uyumluluğu | Yüksek | Test listesi, crash isolation, dürüst README |
| Kapsam kayması | Ölümcül | Bu dosyadaki "olmayacak" listesi |
| Agent tutarsızlığı | Yüksek | AGENTS.md + küçük modüller + golden test |

---

## 6. Depo yapısı (hedef)

```
/engine      transport, scheduler, kaynaklar
/graph       audio graph, PDC, node havuzu
/dsp         sampler, gain/pan
/model       clip, pattern, project, undo, persistence
/apps/m3     tek uygulama: arrangement, mixer, cihazlar, plugin, export
/tests       motor testleri; tests/projects/golden.phd golden fixture
/third_party PhlyAudio cihaz çekirdekleri, Signalsmith Stretch
/docs        ADR'ler, STATUS, CHECKLIST
```

Her alt klasör kendi test hedefi ve kısa README'si ile. Agent'lar küçük, sınırlı,
testli modüllerde iyi çalışır; 50k satırlık monolitlerde çalışmaz.
