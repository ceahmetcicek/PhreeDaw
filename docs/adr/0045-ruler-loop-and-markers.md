# 0045 — Cetvel: kayıtlı loop bölgesi ve fareyle marker düzenleme

Durum: **Kabul edildi**

## Karar

- **Model (şema v13):** `Project::loopRegion()` = `LoopRegion { enabled, start,
  end }`, kökte zorunlu `"loop"`; `SetLoopRegion` komutu (undo'lu). Marker
  taşıma/ad değiştirme için `SetMarker` (id ile değiştirir). v1–v12 dosyalar
  loop'suz açılır. Tempo ve örnekleme oranı değişimi loop'u da ölçekler.
- **Player:** loop son clip'in ötesine uzanabilir. Çalma sonu = son clip ya da
  (loop açıksa) loop sonu, hangisi büyükse; boş kısım sessiz çalar. Seek de bu
  sınıra kadar izinli. Loop kapalıyken davranış eskisi gibi.
- **Cetvel üç satır (48 px):**
  1. bar numaraları — tık/sürükle = bar'a oturan seek (değişmedi);
  2. marker'lar — bayrağa tık = oraya atla, sürükle = taşı (ızgaraya oturur),
     çift tık = satır içi ad değiştir, sağ tık = Rename / Delete; boş yere çift
     tık ya da sağ tık → "Add marker here";
  3. loop şeridi — boş yerde sürükle = yeni loop çiz (en az bir ızgara adımı),
     gövdeyi sürükle = taşı, kenarlar = başlangıç/bitiş, gövdeye tık = aç/kapa,
     sağ tık = Loop on/off / Clear loop. Sürüklerken çalma canlı izler; bırakınca
     tek undo adımı.
- Loop kapalıyken de bölge gri olarak görünür (tekrar açılabilsin diye).
- **Transport:** LOOP düğmesi (= SHIFT+L). Bölge yoksa playhead'in bar'ından
  4 bar açılır. **CTRL+L** seçili clip'in aralığını loop yapar. I / O playhead'e
  giriş/çıkış koyar (artık kayıtlı ve undo'lu). **CTRL+← / CTRL+→** önceki /
  sonraki marker.
- **Export:** FILE → *Export Loop Region...* tam loop uzunluğunda (kuyruksuz,
  döngüye dikişsiz oturur) yazar.

## Sınırlar

- Punch in/out yok (kayıt gelince loop şeridi bunu da taşıyabilir).
- Marker'lara renk yok; marker'lar ses çalmayı etkilemez (yalnız gezinme).
- Session View transport loop'u kullanmaz.
