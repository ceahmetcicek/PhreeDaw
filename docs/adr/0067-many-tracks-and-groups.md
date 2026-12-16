# 0067 — Çok track, iç içe gruplar, CTRL+G / CTRL+T

Durum: **Kabul edildi**

## Sınırlar

- 64 normal + 32 grup + 8 return = 104 miks track'i (`maxProjectTracks`,
  `maxGroupTracks`, `maxReturnTracks`, `maxMixTracks`). Eskiden 8 + 8 + 4.
- `ArrangementPlayer::maxTracks` ve `ClipLauncher::maxMixTracks` 104, session
  tarafı 64. `AudioGraph` havuzları 1024 düğüm / 4096 kenar; diziler artık yığında
  değil heap'te (`std::vector`, kurulumda bir kez ayrılır — ses thread'i
  ayırmaz). Döngü/sıralama yardımcılarının yerel dizileri de vector (yalnız
  mesaj thread'i).
- Şema değişmedi: grup zaten `Track::output` ile ifade ediliyordu.

## Gruplar

- **CTRL+G**: `makeGroupTracks` tek "GroupTracks" adımı — grup ekler, seçili
  track'leri ona yönlendirir. Yeni grup en üstteki seçili track'in çıktığı yere
  gider, böylece gruplar iç içe girer. Atası da seçili olan track atasıyla
  birlikte taşınır (döngü yok). Return'ler yok sayılır.
- **CTRL+SHIFT+G**: `makeUngroup` — grubun çocukları grubun kendi çıkışına
  döner, grup silinir. Tek undo adımı.
- Satır düzeni `trackRows`: grup ağacı sırası (grup, altında çocukları girintili),
  katlanmış grubun altı gizli, return'ler en sonda. Katlama görünüm durumudur
  (lane yüksekliği gibi), modele yazılmaz.

## Arrangement görünümü

- Satır haritası (`rows_`, `rowOfTrack_`): lane indeksi artık track indeksi
  değil; tüm geometri (`rowTop`, `trackAtY`, `clipBounds`, `laneRect`,
  `headerBounds`) haritadan geçer.
- Dikey kaydırma: tekerlek / iki parmak yukarı-aşağı satırları kaydırır, yatay
  kaydırma veya SHIFT+tekerlek zamanı. Sağda dikey kaydırma çubuğu. Seçilen
  track görünür alana kaydırılır (CTRL+T ile eklenen track dahil). Satırların
  altındaki "track ekle" şeridi her zaman erişilebilir kalır.
- Başlık Live gibi: lane ile aynı hizada düz başlık, solda renk şeridi, track
  renginde isim çubuğu, sağda **aktivatör** (track numarası, çalarken yanar,
  tık = mute), **S** (solo, mavi), **arm** (daire, kırmızı). Bunlar artık
  component değil, çiziliyor ve `headerRouting` ile vuruluyor (104 track × 3
  düğme yerine). Grup başlığında katlama üçgeni; çocuklar seviye başına 12 px
  girintili.
- Grup lane'i çocuklarının clip'lerini ince bantlar halinde özetler (tutulamaz);
  grup/return lane'ine clip çizilemez ve sürüklenemez.
- Çoklu seçim: CTRL+tık ekle/çıkar, SHIFT+tık aralık (görünen satırlar).
  `selectedTracks()` CTRL+G'nin girdisi.
- Clip'ler lane'i doldurur (1 px boşluk), lane arası 1 px dikiş.

## Mikser

- Sığmayan şeritler sağa sabitlenmiş MASTER'ın altında yatay kayar (tekerlek /
  yatay kaydırma); seçilen şerit görünür alana gelir; altta ince konum çubuğu.
  Elle verilen şerit genişliği artık "sığan" ile sınırlı değil.

## Kısayollar

- **CTRL+T** yeni audio track ("Audio", "Audio 2"…), **CTRL+SHIFT+T** yeni MIDI
  track ("MIDI"…); ikisi de enstrümansız, yeni track seçili olur.

## Doğrulama

- T: `ctrl_g_groups_nest_and_rows_follow_the_tree` (iç içe gruplama, satır
  sırası/derinlik, katlama, ata+çocuk seçimi, ungroup, player kurulumu, tam undo),
  `sixty_four_tracks_build` (64 normal track + player).
- P (pencerede, 26 Ekim): CTRL+T ×10 → 14 track, görünüm yeni track'e kaydı;
  tekerlekle yukarı kaydırma; tık + CTRL+tık ×2 → üç başlık seçili; CTRL+G →
  "Group" + girintili Kick/Snare/Hat + özet bantlar; Group + CTRL+tık Bass +
  CTRL+G → "Group 2" içinde iç içe; üçgen katladı; CTRL+SHIFT+G çözdü;
  aktivatör tıkı mute; 38 track'te mikser kaydı ve geri kaydırma.
- Sınır: katlama durumu kaydedilmez; grup başlığında giriş/çıkış seçici yok
  (OUT var); otomatik kaydırma (clip sürüklerken kenara gelince) yok.
