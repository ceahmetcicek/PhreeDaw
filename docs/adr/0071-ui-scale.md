# 0071 — Arayüz pencereyle sabit oranda büyür

Durum: **Kabul edildi**

- `main.cpp`'de `ScaledContent`: `MainComponent` 1760 × 990 tasarım boyutuna göre
  yerleşir ve tek bir `AffineTransform::scale` ile büyütülür. Ölçek = min(genişlik /
  1760, yükseklik / 990), 1.0 … 2.5 arası. Pencere büyüdükçe kontroller
  birbirinden uzaklaşmaz, aynı düzen büyür; en-boy oranı yine uyum sağlar.
- Pencere en-boy oranı 1760:990 sabit (`setFixedAspectRatio`), ölçek 0.6 … 2.5: büyütürken
  de küçültürken de düğmeler yerinde kalır, yalnız boyut değişir. Ekranı kaplayan
  (maximize) pencere tam 16:9 değilse küçük bir fark düzenle karşılanır.
- Klavye olayları sarıcıdan `MainComponent`'e iletilir; popup menüler ve fare
  koordinatları JUCE'nin transform desteğiyle doğru çalışır.
- P: 1920 × 1040 pencerede ölçek ≈ 1.05; track menüsü ve alt menüler doğru yerde,
  tıklamalar doğru öğeye gidiyor.
- Sınır: ölçek kullanıcı ayarı değil; VST3 editör pencereleri ölçeklenmez.

## Düzeltme (27 Ekim)

En-boy kilidi yetmedi: maximize / restore / ekran kenarına yaslama kilidi yok
sayıyor ve düzen yine değişiyordu. Artık `MainComponent` **her zaman** 1760 × 990'da
yerleşir; pencere hangi boyutta olursa olsun tek resim gibi ölçeklenip ortalanır,
artan kenar arka plan rengidir. P: maximize ve restore'da düzen birebir aynı.

Cihaz kartları: hücre 62×66 → 54×58, ızgara kartta iki yönde ortalı, seçici /
anahtar knob merkez çizgisinde, uzun etiketler kesilmez sıkışır.
