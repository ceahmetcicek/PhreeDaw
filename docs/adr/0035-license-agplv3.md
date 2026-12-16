# 0035 — Lisans: GPLv3 → AGPLv3

Durum: **Kabul edildi** (kullanıcı kararı devretti: "sen seç, açık kaynak ve
ücretsiz bir proje", 25 Ekim 2026)

## Karar

PhreeDaw **GNU AGPLv3** altındadır (`LICENSE`, metin PhlyAudio reposundaki
resmi AGPLv3 metninden kopyalandı).

## Neden

- JUCE 8 modülleri AGPLv3 / ticari çift lisanslı
  (`.deps/juce-src/LICENSE.md`). Uygulama ikilileri JUCE'ye bağlandığı için
  dağıtılan program zaten AGPLv3 koşullarını taşıyor; GPLv3 yazmak yanıltıcıydı.
- AGPLv3, GPLv3 ile uyumlu (GPLv3 §13); GPLv3 bağımlılıklar (VST3 SDK'nın GPL
  yolu) ve MIT bağımlılıklar (CLAP) kullanılabilir.
- PhlyAudio da AGPLv3; ileride `phly_core` / `phly_ui` kodu paylaşılırsa
  lisans engeli kalmaz (HANDOFF §9–10'daki bekleyen karar kapanır).
- Proje ücretsiz ve açık kalır; ticari JUCE lisansı gerekmez.

## Sonuçları

- `LICENSE` AGPLv3 metni. README/ROADMAP/AGENTS'taki "GPLv3" ifadeleri
  "AGPLv3" oldu.
- Ağ üzerinden sunulan değiştirilmiş sürümler kaynak vermek zorundadır
  (AGPL §13); masaüstü DAW için pratik etkisi yok.
- Yeni bağımlılık kuralı: AGPLv3 ile uyumsuz lisanslar (ör. ASIO SDK'nın
  ayrı anlaşması) ana derlemeye girmez — AGENTS.md'deki kural aynen geçerli.
