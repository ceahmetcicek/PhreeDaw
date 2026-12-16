# 0110 — Session View kaldırıldı

Durum: **Kabul edildi ve uygulandı (31 Ekim).** Şema v25.

## Karar

Sahip Session View'ü ürünün parçası olarak istemiyor. Clip launcher, scene, launch quantize, legato,
follow action, canlı launch props, Session → Arrangement kaydı ve bunların arayüzü silindi. Yerine
yeni bir özellik gelmedi.

- `Clip`, `launch` alanını kaybetti: `Clip { contentRef, placement, loop }`. `SetLaunch` komutu yok.
- Şema v25 `launch` yazmaz. v24 ve öncesi açılır, anahtar yok sayılır, ilk kayıtta dosyadan düşer.
  Geçersiz bir `launch` değeri artık dosyayı reddettirmez.
- Tek motor `ArrangementPlayer`. Mixer eskiden launcher'dan çalıyordu; artık arrangement'ı çalar ve
  sekme değiştirmek transportu durdurmaz.

## Sonuç

ADR 0013, 0017, 0018, 0019 ve 0023 tarihsel kayıttır. Kod içindeki `SessionProject` ve `session_`
"açık proje" anlamındadır, Session View ile ilgisi yoktur; tek başına yeniden adlandırma değeri
taşımadığı için bırakıldı.

Sıradaki ADR numarası: 0112.
