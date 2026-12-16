# 0086 — Multiband kompresör

Durum: **Kabul edildi ve uygulandı (29 Ekim).** Cihaz, modül kaydı ve DSP
başsız testlerle doğrulandı. Birleştirmeden sonra pencerede: cihaz kartı
eklendi, 17 parametre göründü, undo tek adımda geri aldı; GR metresi ses
çalarken **gözlenmedi** (HANDOFF §74).

## Sorun

Checklist 6.12 mastering araçlarını istiyor. LIMIT, WIDTH ve METER vardı; üç
bantlı kompresör yoktu. Mastering zincirinde low/mid/high bantlarını ayrı
sıkıştırmak, tek bantlı COMP ile mümkün değil.

## Karar

Yeni dahili cihaz: **`phly:multiband`**, `typeId = "multiband"`, kart adı
**Multiband**. PhlyAudio modül kontratına uyar (`getStaticType`, `prepare`,
`reset`, `process`, `getGainReductionDb`); `allModuleTypes()` ve
`createModule()` içine kaydedilir, böylece `PhlyDevices.cpp` ve DeviceCard onu
otomatik görür; ayrı bir UI kaydı gerekmez.

### Crossover: sabit, LR4

- Bantlar: **low < 200 Hz**, **mid 200 Hz – 2 kHz**, **high > 2 kHz**.
- Crossover **sabittir**; kullanıcı frekansı değiştirmez. Gerekçe: bu cihaz bir
  mastering aracıdır, iki crossover frekansı daha eklemek kartı ve durum
  metnini büyütür, kullanıcıyı "hangi bant nerede" kararıyla yükler. Frekans
  parametreleri sonradan eklenebilir; durum metni eksik alanları varsayılana
  düşürdüğü için şema kırılmaz. (ADR 0043 cihazlarında da parametre listesi
  zamanla büyüdü.)
- Her crossover **Linkwitz-Riley 4. derecedir**: iki adet 2. derece Butterworth
  kesiti (Q = 1/√2) seri. Ağaç topolojisi:
  ```
  low  = LP4(200)
  mid  = HP4(200) · LP4(2k)
  high = HP4(200) · HP4(2k)
  ```
  Bu, LR4'ün standart 3 yollu ağaç eşdeğeridir. Sıkıştırma yokken bantların
  toplamı büyüklükçe düzdür; 200–500 Hz arasında ölçülen sapma yaklaşık
  **0.11 dB**'dir (faz değişir, toplu örnek gecikmesi yoktur).

### Bant kompresörü

Her bantta bağımsız, ileri beslemeli (feed-forward) kompresör:

| Parametre | Aralık | Varsayılan |
|---|---|---|
| Threshold | −60 … 0 dB | −18 dB |
| Ratio | 1:1 … 20:1 | 4:1 |
| Attack | 0.1 … 100 ms | 10 ms |
| Release | 10 … 1000 ms | 100 ms |
| Makeup (bant kazancı) | 0 … +24 dB | 0 dB |

- Detektör **kanallar bağlıdır**: her bantta `max(|L|, |R|)` tepe algılanır,
  iki kanala **aynı** kazanç uygulanır; stereo görüntü kaymaz.
- **6 dB yumuşak diz**; COMP ile aynı statik eğri formülü
  (`computeGainDb`, Giannoulis/Massberg/Reiss).
- Azaltım dB alanında yumuşatılır: artarken attack, azalırken release.
  Threshold/ratio/makeup değişimleri 20 ms yumuşatılır (marka standardı).
- Makeup, kompresörden sonra bant kazancı olarak uygulanır.

### Global mix ve bypass

- **Mix 0 … 100 %** (varsayılan 100): kuru giriş ile işlenmiş (bantlanmış +
  sıkıştırılmış) çıkış arasında kuru/ıslak harman. 20 ms yumuşatılır.
  Kısmi mix'te kuru yol ile crossover'ın fazı farklı olduğu için tarak
  girişimi olabilir; bu, kuru/ıslak harmanın doğasıdır ve varsayılan %100'de
  görünmez. (Bkz. Sınırlar.)
- **Bypass** bir cihaz parametresidir (graph bypass'ı değil). Açıkken
  `process()` girişe hiç dokunmaz; çıkış girişle **bit-birebir** aynıdır ve
  gain reduction 0 yayınlanır. Bu, cihazın null testidir.

### RT güvenliği ve denormaller

- `process()` tahsis etmez, kilitlemez, dosya okumaz, loglamaz; parametreler
  atomik okunur. Tüm tamponlar ve katsayılar `prepare()` zamanında hazırdır.
- Her blokta `juce::ScopedNoDenormals` (FTZ/DAZ) ve ayrıca biquad durumları ile
  çıkışta `1e-25` altı sıfırlama (AGENTS kural 7).
- Biquad'lar nedensel ve gecikmesizdir; **latency 0**, PDC'ye ek yük yoktur.
  Crossover'ın faz/group delay eğrisi vardır ama toplu örnek gecikmesi yoktur,
  bu yüzden `latencySamples()` 0 kalır.

## Testler

`phree_devices_tests` / `m3_devices` (8 yeni test):

- `multiband_type_registers_and_params_are_valid` — tür kaydı, 17 parametre,
  aralıklar/varsayılanlar, bypass'ın toggle olması.
- `multiband_bypass_is_bit_identical` — rastgele stereo bloklarda bit-birebir
  null.
- `multiband_low_band_compresses_low_sine` — 100 Hz'de low azaltımı > 10 dB;
  5 kHz'de low azaltımı ≈ 0.
- `multiband_high_band_compresses_high_sine` — simetrik.
- `multiband_stereo_link_uses_the_louder_channel` — sol yüksekken sağ kanalın
  aynı azaltımı aldığı; sağ sessizken de azaltımın sol kanaldan geldiği.
- `multiband_makeup_and_mix_are_applied` — +12 dB makeup ≈ ×4; mix %0 kuru,
  %50 ara, %100 ıslak.
- `multiband_has_no_nan_and_flushes_denormals` — subnormal giriş ve tam
  ölçek sürüşte NaN/inf yok, subnormal çıkış yok.
- `multiband_zero_latency_or_reported_pdc` — `latencySamples() == 0`; sample
  0'daki impuls sample 0'da çıkar, 128'deki impuls öncesi sessizdir.

Ayrıca mevcut `every_device_processes_noise_to_finite_output` cihaz sayısı
21'den 22'ye güncellendi ve multiband'ı da kapsıyor.

## Sınırlar

- Crossover frekansları sabittir; kullanıcı 200 Hz / 2 kHz'i değiştiremez.
- Bant solo/dinleme (listen) düğmesi yok; her bandın gain reduction'ı modül
  API'sinden okunabilir (`getBandGainReductionDb`), kart yalnız en büyük
  azaltımı gösterir.
- Sidechain girişi yoktur (SIDECHAIN ayrı cihaz, ADR 0058).
- Kısmi mix'te kuru/ıslak faz farkı tarak girişimi yapabilir; mastering'de
  varsayılan %100 kullanılır.
- Oversampling yoktur; cihaz 48 kHz'de çalışır, aliasing bu turda ölçülmedi.
- Bypass/mix düğmelerinin canlı ses üzerindeki davranışı ve GR metresi
  pencerede gözlenmedi.
