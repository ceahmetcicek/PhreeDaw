# 0032 — Ableton tarzı browser paneli

Durum: **Kabul edildi** (kullanıcı isteği: "browser yapalım ableton gibi")

## Karar

- Arrangement View'un solunda açılıp kapanan bir **browser** (`BrowserPanel`,
  `juce::TreeView`): başlıktaki `BROWSER` düğmesi gösterir/gizler. Üç bölüm:
  - **INSTRUMENTS:** dahili enstrümanlar (kick, snare, hat, bass).
  - **PLUGINS:** taranmış VST3 enstrümanları + "Scan/Rescan VST3 folders..."
    (ADR 0027'deki arka plan taraması; bitince liste yenilenir).
  - **PLACES:** Müzik, Masaüstü, Belgeler, İndirilenler ve kullanıcının
    eklediği klasörler ("Add folder...", `%APPDATA%\PhreeDaw\browser-places.txt`).
    Klasörler açıldıkça **tembel** listelenir: önce alt klasörler, sonra
    desteklenen dosyalar (ses formatları `AudioPool`'dan, + `.mid/.midi`),
    klasör başına en fazla 2000 girdi, gizli dosyalar hariç.
- Panel modele hiç dokunmaz. Sürükleme açıklaması metindir:
  `"instrument:<anahtar>"` veya `"file:<yol>"`. `MainComponent` bir
  `juce::DragAndDropContainer`, `ArrangementView` bir `juce::DragAndDropTarget`;
  sürüklerken hedef barda Explorer bırakmasıyla aynı "DROP" kutusu çizilir.
- **Bırakma:** enstrüman → o lane'in track'i o enstrümanı çalar
  (`makeSetTrackInstrument`, tek undo adımı). Dosya → `importFilesAt`
  (ADR 0030/0031 ile aynı yol: MIDI pattern clip, ses audio clip).
- **Çift tık:** enstrüman → "seçili track" (seçili clip'in track'i, yoksa
  menüsü son açılan track); dosya → seçili track'te playhead'in barına.
- **Önizleme (tek tık, ses dosyası):** dosyanın ilk 30 s'si cihaz hızında
  çözülür, ayrı bir `dsp::SamplerNode`'a verilir ve ses callback'inde
  motorların çıkışına eklenir. Örnekleyicinin tek üreticisi mesaj thread'i,
  tek okuyucusu ses thread'idir (SPSC); ara tamponlar cihaz başlarken
  ayrılır — ses thread'inde tahsis/kilit yok (kural 1). Başka bir dosyaya
  tıklamak öncekini keser.

## Bilinçli sınırlar

- Arama/filtre kutusu, etiketler/koleksiyonlar, "son kullanılanlar" yok.
- Önizleme tempoya senkron değil, ses seviyesi ayarı yok, dururken/çalarken
  aynı şekilde çalar; MIDI dosyaları önizlenmez.
- Track'lerin altındaki boşluğa bırakıp yeni track oluşturma yok (lane'ler
  yüksekliği dolduruyor); yeni track için `+ TRACK`.
- Plugin efektleri ve preset'leri browser'da yok (efekt zinciri yok).
- Klasör listesi açılırken senkron okunur; çok büyük klasörde kısa donma.

## Sonuçları

- Yeni: `apps/m3/src/BrowserPanel.{h,cpp}`; `AudioPool::decodePreview`.
- `ArrangementView` (DragAndDropTarget, `onBrowserDrop`), `MainComponent`
  (DragAndDropContainer, panel yerleşimi, `applyBrowserItem`, önizleme
  sampler'ı ve callback'te karıştırma, `refreshBrowser`).
