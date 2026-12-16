# 0107 — Multisample enstrümanı ve fabrika kitleri

Durum: **Kabul edildi ve uygulandı (30 Ekim).** Motor, kök adı okuma ve kit metni başsız
testlerle doğrulandı (`multisample_*` 5 test). **Pencere denenmedi**, ses dinlenmedi.

## Sorun

Sampler tek dosya çalıyordu; farklı notalarda kaydedilmiş bir enstrüman kurulamıyordu.
Drum Rack boş başlıyordu; kullanıcı önce 16 dosya aramak zorundaydı.

## Karar

- Yeni anahtar `multisample`, 16 bölge (`zone3.path/root/level/release`, `pluginState` içinde;
  şema değişmedi). Sampler'a dokunulmadı, çalışan projeler etkilenmez.
- Çalınan nota **en yakın köke** sahip bölgeyi kullanır (eşitlikte alttaki) ve hıza çevrilir.
  Elle aralık yok. Kök, dosya adından okunur (`Piano_C#3`, `C3 = 60`); yoksa C3; knob'la değişir.
- Note-off üstel release uygular. Motor Drum Rack ile aynı kurallarda: 32 ses, ayırma/kilit yok.
- Arayüz Drum Rack ızgarasını kullanır: bırak = sıradaki boş bölge veya üstüne bırakılan bölge.
- **Fabrika kiti:** Drum Rack ızgarasında sağ tık → Load factory kit; tüm pad'ler boşken sol tık
  da aynı menüyü açar. Fabrika paketinin her türünden kick, rim/perc, snare, clap, hat, open hat
  dosyaları ad eşleştirmeyle ilk altı pad'e konur. Fabrika dosyaları mutlak yolda kalır (ADR 0104).

## Sınırlar

Velocity katmanı, round-robin, loop ve attack yoktur. Hazır enstrüman kütüphanesi yoktur.

Sıradaki ADR numarası: 0108.
