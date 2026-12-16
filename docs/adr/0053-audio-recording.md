# 0053 — Ses kaydı (armed track'e)

Durum: **Kabul edildi** — pencerede uçtan uca **doğrulanmadı** (test ortamı dosya yazamıyor).

- Cihaz artık 2 giriş + 2 çıkışla açılır (kayıtlı Audio Settings kendi seçimini korur).
- Bir track R ile hazırlanır, REC: armed track'te seçili bir MIDI clip varsa MIDI take
  (ADR 0050), yoksa **ses kaydı**. Çalma durmuşsa REC onu başlatır.
- Ses thread'i girişi `juce::AudioFormatWriter::ThreadedWriter`'ın kilitsiz FIFO'suna
  yazar (yalnız atomik işaretçi + `write`); dosyayı `recordThread_` yazar. Kayıt
  bitince işaretçi kaldırılır, iki callback beklenir, sonra yazıcı kapatılır.
- Dosya: `<proje> Recordings/Take <tarih>.wav` (24-bit, cihaz hızı); yazılamazsa
  Belgeler/PhreeDaw Recordings, sonra geçici klasör. Mono giriş iki kanala kopyalanır.
- **Gecikme telafisi (AGENTS kural 4, kayıt yolu):** graph gecikmesi + cihaz çıkış +
  giriş gecikmesi; take `offset` ile o kadar kaydırılır, çalındığı yere oturur.
- Take, ADR 0051 kuralıyla yerleşir: altında kalanları kırpar/böler. REC ya da Stop
  kaydı bitirir. Undo: **tek** adım (ADR 0075'ten beri; önce iki adımdı).

## Sınırlar
- Kayıtta izleme **artık var**: arm'lı track girişi kendi zincirinden duyar
  (ADR 0074). Çok kanallı kayıt ve loop kaydı da **var** (ADR 0075), punch
  in/out de **var** (ADR 0076: yalnız işaretli loop aralığı yazılır, out
  noktasında take kendiliğinden kapanır). Take comping hâlâ yok. Giriş kanalı
  artık track başına seçilir (arm çipine sağ tık, ADR 0075).
