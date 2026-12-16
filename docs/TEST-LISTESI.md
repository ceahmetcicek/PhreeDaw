# PhreeDaw — son test listesi

Program Masaüstü kısayolundan açılmalı (build klasöründen açılırsa kayıt yapamaz).
Her maddede ✔ / ✘ işaretle; ✘ olanların yanına ne olduğunu yaz.

## 0. Yeni kullanıcı akışı (2 Kasım)
- [ ] Yeni projede Play yanıyor, Space çalıyor, Stop başa döndürüyor; metronom (Click) boş projede de duyuluyor
- [ ] Çalarken oynatma çizgisinin ve metrelerin arkasında iz kalmıyor; klip sürükleyince ekran düzgün
- [ ] Son klipten sonra çalma sürüyor, Stop'a kadar duruyor; sayfa çizgiyi takip ediyor
- [ ] MIDI kanalını arm et (daire), Rec: transport başlıyor; çal, Rec ya da Stop: notalar yeni klip oluyor; tek Ctrl+Z siliyor
- [ ] Seçili klibin içindeyken Rec: notalar o klibe ekleniyor
- [ ] Ses kaydı son klipten sonra kesilmiyor
- [ ] Boş şeritlerde ipucu yazısı görünüyor, ilk klipten sonra kayboluyor; MIDI klipleri kanal adıyla yazıyor
- [ ] Ctrl+Z sonrası durum satırı sade: `undo: move clip`
- [ ] Edit menüsü: kısayollar yazıyor, Undo satırı neyi geri alacağını söylüyor, her satır çalışıyor
- [ ] F1 kısayol paneli açılıyor, Esc kapatıyor, Change keys dosyayı açıyor
- [ ] Home, End, Sol/Sağ (Shift ile ölçü), Yukarı/Aşağı (kanal), + / - (yakınlaştır), Tab (mikser)
- [ ] Taşıma çubuğundaki 4/4 düğmesi: 3/4 seç, cetvel ve ızgara değişiyor, klipler yerinde, Ctrl+Z geri alıyor
- [ ] Mikserde kanal metreleri çalarken hareket ediyor, 0 dB'yi geçince kırmızı

## 1. Dosya ve proje
- [ ] File → New: boş proje açılır, yer sorar
- [ ] File → Save As / Open: kaydet, kapat, aç — klasör yapısı (`<ad>/<ad>.phd` ve `<ad> Media/`)
- [ ] File → Save ve Collect All and Save: medyanın klasöre toplanması
- [ ] Değişiklik varken kapatırken veya New/Open sırasında Save / Don't Save / Cancel penceresi
- [ ] Program kapanıp açılınca son proje geri gelir
- [ ] Templates klasöründen şablonla yeni proje
- [ ] Export Audio: WAV / AIFF / FLAC / MP3 (128 / 192 / 256 / 320 kbps), 16 / 24 / 32-bit float
- [ ] Export Stems: her track ayrı WAV
- [ ] Audio Settings: cihaz, oran, tampon değiştir; kapat-aç hatırlanıyor mu
- [ ] Settings: tema değiştir (koyu + açık temalar)

## 2. Track'ler ve gruplar
- [ ] CTRL+T yeni audio, CTRL+SHIFT+T yeni MIDI track
- [ ] 20+ track: tekerlekle aşağı/yukarı kayma, yeni track görünür alana gelir
- [ ] Başlıkta numara tuşu (mute), S (solo), daire (arm)
- [ ] Çift tık ile ad değiştirme; sağ tık menü
- [ ] CTRL+tık / SHIFT+tık çoklu seçim → CTRL+G grup; grup içinde grup
- [ ] Grup üçgeniyle katla/aç; CTRL+SHIFT+G çöz
- [ ] Başlığı yukarı/aşağı sürükle → sıra değişir, CTRL+Z geri alır
- [ ] Başlıklar arası çizgiden sürükle → lane yüksekliği; çift tık sıfırlar
- [ ] OUT seçici (Master / grup), send hücreleri (return varken)

## 3. Arrangement ve clip'ler
- [ ] Clip taşı / kırp / başka track'e taşı; üstüne bırakınca yer açar
- [ ] Boş yere çift tık yeni clip
- [ ] CTRL+E böl, CTRL+J birleştir
- [ ] CTRL+X / C / V / D kes-kopyala-yapıştır-çoğalt
- [ ] CTRL+1 / CTRL+2 ızgara sıklaştır/seyrelt
- [ ] Ruler: marker ekle / adlandır / taşı / sil; loop çubuğunu çiz ve taşı
- [ ] Zoom (CTRL+tekerlek), yatay kaydırma (SHIFT+tekerlek / iki parmak)
- [ ] Explorer'dan .wav / .mid sürükle-bırak (lane'e, başlığa, alttaki boş alana)
- [ ] Audio clip: fade tutamaçları, gain, normalize, reverse, transpose
- [ ] Sample editör: trim, LOOP (döngü duyuluyor mu), WARP + Original BPM

## 4. MIDI ve piano roll
- [ ] Nota ekle / taşı / uzat / sil; çoklu seçim, kutu seçim, CTRL+A
- [ ] Velocity şeridi, quantize (Q, CTRL+U)
- [ ] TOOLS: transpoze, humanize, akor, arpej, legato, join, split
- [ ] Canlı MIDI efekt zinciri: Chord, Pitch, Scale, Velocity, Note Length, Random, Note Echo kartları ve knob'ları
- [ ] MIDI efekt kartlarını sol/sağ oklarla kaydır: sıra değişir, tek CTRL+Z geri alır
- [ ] Arpeggiator'ı zincirde taşı: sonrasına Velocity/Chord koy → arpejin çaldığı notaları işler; öncesine koy → yalnız arpejatorün aldığı notayı değiştirir
- [ ] MIDI efekt kartları enstrüman kartının önünde kalır (enstrümanın arkasına taşınamaz)
- [ ] Taşıma sonrası kartın bypass'ı, silmesi ve knob'ları doğru cihazı sürmeye devam eder
- [ ] Canlı Arpeggiator: PhlySynth, Sampler ve dahili enstrümanlarda canlı çalma
- [ ] KEYS ekran klavyesi: fare ve klavye (A W S E…, Z/X oktav) ile çal
- [ ] Arm + REC ile MIDI kayıt (klavye veya MIDI cihazı)

## 5. Ses ve cihazlar (kulakla)
- [ ] Play / Stop / Loop, metronom (Click)
- [ ] 22 dahili efekt: ekle, knob çevir, bypass, sil, sıra değiştir
- [ ] Efekt hazır sesleri: efekt kartındaki Preset çipiyle hazır ses değiştirme
- [ ] EQ8 büyük eğri penceresi
- [ ] PhlySynth: 32 bas ve lead preset'i, tarayıcıdan MIDI track'e çift tık, KEYS ile çal, knob çevir, FX ile efekt ekle
- [ ] Sampler: ses dosyasını başlığa bırak, C3 çalıyor; ADSR, loop, filtre
- [ ] Sidechain: kaynak track seç, kompresör pompalıyor mu
- [ ] Cihaz parametresi otomasyonu (lane'de nokta çiz, SHIFT+sürükle serbest çizim)
- [ ] Volume / pan otomasyonu
- [ ] Audio kayıt: arm + REC → WAV take
- [ ] VST3 enstrüman ve efekt: tara, ekle, editör penceresi, kayıtta saklanıyor

## 6. Tarayıcı ve Kütüphane
- [ ] Tarayıcıda genişleyen hazır ses ağaçları: PhlySynth kategorileri, her efektin altındaki presetler
- [ ] Hazır sesi çift tıklama veya sürükle-bırak ile kanala yükleme (tek undo)
- [ ] User Library: `Documents\PhreeDaw\User Library` (`Samples` ve `Kits`), Open folder ve Refresh
- [ ] Harici fabrika sample paketi: `User Library\Factory Samples` klasöründen okunuyor mu

## 7. Mixer
- [ ] Fader, pan, mute, solo, send; grup ve return şeritleri
- [ ] Master fader sesi değiştiriyor, L/R peak metreler ve 1.5s peak-hold
- [ ] Çok track'te yana kayma, şerit adından sürükleyip sıralama
- [ ] Şerit genişliği sürükleme

## 8. Genel
- [ ] Pencereyi büyüt/küçült: arayüz aynı oranda büyüyor, kaymıyor (ADR 0071)
- [ ] CTRL+Z / CTRL+SHIFT+Z her işlemde
- [ ] shortcuts.txt ile kısayol değiştirme
- [ ] Uzun kullanımda çökme / donma var mı
- [ ] MIDI efekt preset'leri: browser'dan ve karttaki Preset düğmesinden seç, CTRL+Z geri alır
