# 0009 — M2 arayüzü: Carbon & Ember teması

Durum: **Kabul edildi** (M2 UI shell)

## Karar

- `apps/m2` penceresi PhlyAudio'nun **Carbon & Ember** tasarım dilini kullanır:
  koyu sıcak-gri zemin (`#1B1D22` → `#101115` dikey gradyan), tek Ember vurgu
  (`#FF8A3C`, aktif `#FFB066`), `#E9EAEE` metin ve %50 saydam ikincil metin,
  `#2B2E35` panel/iz çizgileri.
- Tipografi **Manrope** (SIL OFL 1.1), 400/700 statik dosyaları ikiliye
  gömülüdür (`apps/m2/assets/fonts`, `juce_add_binary_data`). Arayüz sistem
  fontuna bağlı değildir; marka tabanı 10.5 pt'nin altına inmez.
- Kanal başına ayrı renk kaldırıldı. Carbon & Ember tek vurgu kullanır; kanal
  kimliği satır numarası ve adıyla verilir, aktif pad/nota/patern hep Ember'dır.
  Böylece arayüz "çok renkli" görünmez.
- Başlık `PHREEDAW` geniş harf aralığıyla, gövde metni Manrope ile çizilir;
  düğmeler yumuşak köşeli (5 px), ince `%10 beyaz` çerçeveli düz yüzeylerdir.

## Neden

- PhreeDaw ile PhlyAudio aynı ürün ailesi gibi görünmeli; kullanıcı iki ayrı
  estetikle karşılaşmamalı.
- M2 paleti zaten Ember'a yakındı (`#111318` / `#FF8A3D`); fark esas olarak
  tipografi, gradyan ve tek-vurgu disipliniydi.

## Lisans sınırı (önemli)

- PhlyAudio AGPLv3, PhreeDaw GPLv3. Bu değişiklikte **PhlyAudio kaynak kodu
  kopyalanmadı**; yalnızca yayımlanmış renk değerleri yeniden yazıldı ve
  Manrope (OFL) ikili olarak paketlendi. PhreeDaw GPLv3'te kalır.
- İleride `modules/phly_ui` veya `phly_core` doğrudan bağlanacaksa türev eser
  AGPLv3 olur; bu ayrı bir ADR ve insan kararı gerektirir. PhlyAudio
  plugin'lerini yalnızca host etmek lisansı değiştirmez.

## Sonuçları

- `apps/m2/src/M2Theme.h` — tokenlar ve gömülü font erişimi.
- `apps/m2/src/MainComponent.*` — gradyan zemin, Manrope etiketler, yuvarlak
  düğmeler için küçük `LookAndFeel`, tek Ember vurgu.
- `apps/m2/src/PianoRoll.*` — Carbon klavye/grid renkleri, Ember notalar,
  Manrope nota adları.
- `apps/m2/src/main.cpp` — pencere zemini Carbon üst tonu.
- Grain/glow, özel knob ve ortak bileşen kütüphanesi bilinçli olarak
  eklenmedi; M2'nin ihtiyacı olan yüzeyler bunlar değil.
