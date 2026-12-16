# 0028 — Plugin durumu proje dosyasında (şema v7)

Durum: **Kabul edildi** (M5'in ikinci dilimi)

## Karar

- **Model:** `Track::pluginState` — plugin'in `getStateInformation()` ile
  yazdığı opak chunk, ham bayt olarak. Boş = durum yok. Üst sınır
  `maxTrackPluginStateBytes` = 4 MiB. Model bu baytları yorumlamaz.
- **Değişiklik yolu:** `SetTrackPluginState` komutu (undo/redo'ya girer,
  bilinçli olarak). UI'in kayıt anındaki yakalaması ise
  `UndoStack::executeTransient()` ile uygulanır: komuttan geçer (AGENTS.md
  kural 6) ama geçmişe girmez ve redo'yu bozmaz. Böylece kaydetmek
  `CTRL+Z`'de bir adım oluşturmaz; kullanıcı bir clip taşıyıp kaydettikten
  sonra `CTRL+Z` yine taşımayı geri alır.
- **Enstrüman değişimi durumu temizler:** eski plugin'in chunk'ı yeni
  plugin'e anlamsızdır. `SetTrackInstrument` anahtar değişince durumu siler;
  `revert()` hem anahtarı hem eski durumu geri getirir. Aynı anahtar tekrar
  seçilirse durum korunur.
- **Persistans (şema v7):** track'te `"pluginState"` alanı, base64 (standart
  alfabe, padding'li), yalnızca boş değilse yazılır. Okuyucu katı doğrular:
  geçersiz base64, yanlış tip veya 4 MiB'ı aşan çözülmüş boyut → dosya
  reddedilir. v6 ve öncesi dosyalarda alan yoktur, durum boş açılır.
- **Plugin'e uygulama:** `PluginRack::instanceFor(...)` durumu **yalnızca
  örneği kendisi oluştururken** uygular. Yeniden kullanılan örnek canlı
  yamayı korur; her clip düzenlemesinde player yeniden kurulduğu için bu
  şart — aksi hâlde her rebuild synth'in üzerine eski chunk'ı yazardı.
- **Yakalama anı:** `MainComponent::saveSession()` dosyayı yazmadan önce her
  plugin track'i için canlı chunk'ı alır; değişmişse transient komutla
  modele yazar. Pencere kapanırken `flushSession()` aynı işi yapıp kaydeder,
  böylece yalnızca yama kurcalanıp başka düzenleme yapılmadıysa da kayıp
  olmaz.

## Neden

ADR 0027'nin bilinçli sınırıydı: proje açılınca plugin varsayılan yamasıyla
geliyordu. Bu, M5'in "preset yönetimi" ve "bir projeyi başka gün aç"
çıkış koşullarının önündeki en görünür engeldi. Durumu track'e koymak ikinci
bir clip/varlık tipi yaratmaz; şema v7 tek alan ekler ve mevcut komut/undo
altyapısını kullanır.

## Bilinçli sınırlar

- **Süreç dışı (ADR 0029):** plugin artık ayrı süreçte; chunk köprü
  üzerinden yakalanır. Çöken plugin yalnızca o track'i susturur, kayıtlı
  durum bir sonraki yüklemede geri gelir. Canlı patch kaybolur.
- **Yakalama kayıt anında:** plugin editöründe yapılan değişiklik, başka bir
  düzenleme veya pencere kapanışı olmadan diske yazılmaz. Periyodik
  yakalama yok (her `getStateInformation` büyük synth'lerde pahalı ve
  plugin'in audio thread'iyle yarışabilir). Büyük sampler'larda otomatik
  kayıt bu yüzden kısa bir takılma yapabilir; state yalnızca değiştiyse
  yazılır.
- **Normalizasyon:** bazı plugin'ler (Serum 2 gibi) chunk'ı yüklerken yeniden
  yazar; dosyadaki baytlar ile yüklendikten sonra yakalanan baytlar birebir
  aynı olmayabilir. Yama korunur, bayt kimliği garanti edilmez.
- **Boyut:** 4 MiB üstü chunk (büyük sampler multi'ları) kaydedilmez; eski
  durum korunur ve durum satırında uyarı çıkar.
- **Yalnız enstrüman:** efekt zinciri ve bypass durumu yok (M5'in kalanı).
- **Session View:** plugin track'leri orada sessizdir (ADR 0027); durum
  yalnız arrangement motoru kurulunca yüklenir.

## Sonuçları

- `model/include/phree/model/{Project,Commands,UndoStack,Persistence}.h`,
  `model/src/{Project,Commands,UndoStack,Persistence}.cpp` — alan, komut,
  transient uygulama, base64 + v7 doğrulaması.
- `apps/m3/src/PluginHost.{h,cpp}` — `instanceFor` durumu yeni örnekte
  uygular, `captureState` canlı chunk'ı verir; `--render-plugin` artık
  bellek içi belge turunu ve taze örnek yüklemesini de raporlar.
- `apps/m3/src/{MainComponent,main}.cpp` — kayıt anında yakalama, kapanışta
  `flushSession()`.
- Testler: base64/binary round-trip, v6 geriye uyum, geçersiz base64/yanlış
  tip reddi, boyut sınırı, `SetTrackPluginState` undo/redo, enstrüman
  değişiminin durumu temizlemesi, `executeTransient`'in geçmişi ve redo'yu
  bozmaması.
- Gerçek plugin (Serum 2): 3026 baytlık chunk, belge turu birebir, taze
  örnek chunk'ı normalize etti (yukarıdaki sınır).
