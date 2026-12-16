# 0120 — Cihaz grupları ve makrolar

Durum: **Kabul edildi** (5 Kasım 2026, sahip: "devicelerı group etme özelliği de gelsin
ctrl g ile"; seçenek: seri grup + makrolar)

## Karar

- Bir kanalın insert zincirindeki cihazlar gruplanabilir. Grup **seridir**: ses,
  grupsuz zincirdeki gibi sırayla üyelerden geçer. Grup yalnızca düzen ve kontroldür;
  ses grafı değişmez.
- Model: her `Insert` bir `group` kimliği taşır (0 = grupsuz). Grubun kendisi kanalın
  `insertGroups` listesindedir: kimlik, ad (en çok 64 bayt), katlı/açık, 8 makro değeri
  (0…1) ve makro eşlemeleri. Bir eşleme `{ makro, insert, parametre kimliği, min, max }`
  demektir: makro 0'da parametre `min`'de, 1'de `max`'tadır (parametrenin kendi biriminde).
- Gruplama, çözme, ad, katlama, makro hareketi ve eşleme tek komutla değişir:
  `SetTrackInsertChain` (zincir + gruplar, tek undo adımı). Var olan `SetTrackInserts`
  grupları budar: ayrılan üyenin eşlemeleri ve üyesi kalmayan grup düşer; undo
  budanan grupları da geri getirir.
- Dosya: şema 27. Insert'te isteğe bağlı `"group"`, kanalda isteğe bağlı
  `"insertGroups"` (satır tabanlı metin, base64). Grubu olmayan proje v26 ile aynı
  baytları yazar, eski dosyalar değişmeden açılır.
- Arayüz: Ctrl+tık ile birden fazla kart seçilir, Ctrl+G seçilenleri bir grupta
  toplar (dağınıksa ilkinin yerinde yan yana gelir), Ctrl+Shift+G çözer. Grup
  üyelerini çevreleyen bir kutu, başlığında ad, katlama, açma/kapama (bütün üyelerin
  bypass'ı) ve 8 makro knob'u olur. Bir cihaz knob'una sağ tıklayıp bir makroya
  bağlanır.

## Sınırlar

- Paralel zincir yok (Ableton rack'inin chain listesi): ses seri kalır.
- Makrolar otomasyona henüz açık değil.
