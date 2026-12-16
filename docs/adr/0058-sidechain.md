# 0058 — Sidechain kompresör

Durum: **Kabul edildi**

- Yeni dahili cihaz **SIDECHAIN** (`phree:sidechain`): ileri beslemeli kompresör
  (stereo bağlı tepe, 6 dB yumuşak diz); detektörü seçilen **kaynak track**'in
  fader sonrası sesini dinler, işlediği ses kendi track'inin sinyalidir.
  Parametreler: Source (Off / T1…T20 = track sırası), Threshold, Ratio, Attack,
  Release, Makeup. Ayarlar `Insert::state` metninde (şema değişmedi).
- **AudioNode değişmedi:** player, kaynağın `postId`'sinden bir `SidechainTapNode`'a
  dallanır; tap sesi player'ın önceden ayırdığı tampona kopyalar ve sessizlik
  çıkarır; tap → kompresör kenarı yalnız sıralamayı garanti eder (sıfır toplanır).
  Kaynak kompresörün track'inden besleniyorsa (çevrim) bağlantı reddedilir ve
  kompresör ses geçirir. Gecikme hizalaması graph PDC'sine bırakılır.
- Knob'lar atomiklerle canlı; Source değişimi graph'ı yeniden kurar (kablolama).
- Browser AUDIO EFFECTS, ADD EFFECT ve track menüsünde.
- Test: Kick kaynaklı, Bass üzerinde kompresör miksin enerjisini düşürüyor.

## Sınırlar
- Phly COMP'un kendisi sidechain almaz (ayrı cihaz). VST3 efektlerine sidechain yok.
- Kaynak track'i sıra numarasıyla seçilir; track silinince/taşınınca kayabilir.
- Gain reduction göstergesi yok.
