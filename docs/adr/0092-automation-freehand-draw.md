# 0092 — Serbest otomasyon eğrisi çizimi

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Saf aralık-değiştirme yardımcısı
beş testle, Shift+sürükle çizimi kurulu Release'de gerçek pencerede doğrulandı
(aşağıda). 3/4 ızgara ve bar gezinmesi pencere turunda denenemedi; sınırlar
bölümüne bakın.

## Sorun

Checklist 9.2 "`◐ Otomasyon eğrileri (çizim, düzenleme, silme)`" maddesinin
düzenleme ve silme tarafı vardı (nokta ekle / taşı / sağ tık sil, ADR 0034),
fakat **serbest çizim yoktu**: kullanıcı bir fader hareketini ancak tek tek
nokta koyarak taklit edebiliyordu. Bir osilasyon, giriş rampası veya
"nefes alan" pad seviyesi onlarca nokta demekti.

## Karar

### Saf modül — `apps/m3/src/AutomationDraw.h/.cpp`

`phree_m3_core` içinde, JUCE'siz. Model tipiyle konuşur, komut üretmez:

```cpp
[[nodiscard]] std::vector<model::AutomationPoint> replaceAutomationSpan (
    const std::vector<model::AutomationPoint>& points,
    std::int64_t start, std::int64_t end,
    const std::vector<model::AutomationPoint>& stroke);
```

- `start`/`end` ters verilebilir; normalize edilir.
- Aralık **dışındaki** noktalar aynen korunur — çizim yalnız fırçanın
  geçtiği yeri değiştirir, eğrinin geri kalanına dokunmaz.
- Fırça noktaları örnek numarasına göre birleştirilir; **aynı örnekte son
  değer kazanır** (fırça geri dönerse son konum geçerlidir). Bu, modelin
  "samples strictly increasing" kuralını girdi ne olursa olsun korur.
- Negatif fırça örnekleri 0'a çekilir.

### UI — `ArrangementView`

- **SHIFT + sürükle** bir otomasyon lane'inde fırça başlatır. Jest, nokta
  isabet testinden **önce** gelir: mevcut bir noktanın üstünden de çizim
  başlatılabilir.
- Fırça her **piksel** için bir nokta üretir (y, olaylar arasında doğrusal
  enterpole edilir). Böylece eğri her yakınlaştırmada ekran çözünürlüğünde
  kalır ve bir vuruşun uzunluğuyla değil, lane genişliğiyle sınırlıdır.
- Her fare hareketinde tüm fırça, sürükleme öncesi lane'in üzerine yeniden
  birleştirilir (`replaceAutomationSpan(before, ...)`), bu yüzden canlı
  önizleme her zaman tutarlıdır ve aralık dışı noktalar titremez.
- Bırakınca mevcut `onAutomationEdited` yolu çağrılır: `AddAutomationLane` /
  `SetAutomationLane` / `RemoveAutomationLane` komutlarından biri, **tek
  undo** adımı. Yeni komut yolu açılmadı.
- Çizim sırasında ve nokta sayısı 256'yı geçen eğrilerde tutamaç daireleri
  çizilmez (piksel başına bir daire dolu bir bant gibi görünürdü); eğri
  çizgisi her zaman çizilir.

### Sınırlar (bilinçli)

- Yumuşatma / azaltma (simplify) yok: çizim ham piksel noktalarıdır.
- Izgaraya oturtma yok — çizim serbesttir, `sampleAtX`'in vuruş snap'i
  kullanılmaz (`freeSampleAtX`).
- Kalem/fırça kalınlığı, basınç, eğri türü (bezier) yok.
- Lane `maxAutomationPoints` (65536) sınırına yakınsa çizim komutu model
  tarafından reddedilir ve durum satırı bunu söyler; nokta seyreltme yok.
- Fırça yalnız görünen lane üzerinde çalışır; lane kapalıyken çizim yok.

## Doğrulama

- `automation_draw_*` (5 test): aralık değişimi, aralık dışının korunması,
  ters aralık, aynı örnekte son değer, boş fırça, negatif örnek kırpma.
- `phree_m3_tests` 184/184, `ctest` 11/11, golden hash değişmedi.
- Pencere (kurulu Release, kopya proje `build/window-check/`): Audio track'te
  "Show volume" → SHIFT+sürükle ile yay çizildi; dosyaya **320 nokta**
  yazıldı, örnekler kesin artan, değerler `-60..+6 dB` aralığında. Tek
  CTRL+Z lane'i tümüyle kaldırdı. Save As ile yazılan dosya yeniden açıldı,
  eğri aynı 320 noktayla geri geldi.
- **3/4 ve bar gezinmesi (pencere):** 3/4 projede adım ızgarası `BAR 1/2`
  ve **12 sütun** gösterdi; `>` ile `BAR 2/2`'ye geçildi, C4 sütun 0'a tıklama
  dosyada beat **3.0**'da nota oluşturdu (3/4'te doğru eşleme), tekrar tıklama
  sildi. İlk denemedeki "panel tıklama almıyor" izlenimi ölçüm hatasıydı:
  `STEPS` düğmesi istemci (1557..1614)×(617..643) aralığında, ilk tıklamalar
  ise 613'teydi; düğme merkezine tıklanınca ızgara açıldı. Uygulama tarafında
  bir kusur bulunmadı.
