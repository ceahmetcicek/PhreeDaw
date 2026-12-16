#pragma once

#include <map>

#include <juce_core/juce_core.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/**
    SynthRandomizer — PhlySynth için "şans eseri güzel" patch üretici (v0.6).

    Neden sınırlı rastgelelik?
      90 parametreyi düz rastgele doldurursanız çıkanların neredeyse hepsi
      kullanılamaz olur: duyulmayan sesler, çığlık atan rezonanslar, 20
      saniyelik attack'lar. Randomizer bir oyuncak değil, FİKİR ÜRETECİ
      olmalı; bu yüzden her parametre kendi müzikal aralığında ve kendi
      dağılımıyla seçilir, bazıları da hiç dokunulmadan bırakılır.

    Kurallar (özet):
      - **Çıkış kazancı asla rastgele değildir.** Fabrika presetleri seviye
        olarak eşitlendi; randomizer bunu bozmamalı (kulak güvenliği).
      - **En az bir ses kaynağı duyulur olmalı.** Tüm osilatör seviyeleri
        birden kısılamaz.
      - **Filtre kapanıp sesi yutmaz:** kesim, logaritmik olarak geniş ama
        makul bir banttan seçilir; yüksek rezonans ihtimali düşüktür.
      - **Zarflar çalınabilir kalır:** attack/decay/release logaritmik,
        üst sınırları müzikal.
      - **Nadir şeyler nadir kalır:** ring mod, hard sync, mono/legato,
        yüksek unison — düşük olasılıkla açılır.
      - **Arp açık/kapalı durumu korunur** (kullanıcı onu kendi seçmiştir);
        yalnızca deseni/hızı değişir.

    İki kip:
      - `randomize`: sıfırdan yeni bir patch.
      - `vary`: mevcut patch'in etrafında küçük sapma (aynı karakterin
        farklı bir hâli). Bir fikri kaybetmeden döndürmek için.
*/
class SynthRandomizer
{
public:
    enum class Mode { randomize, vary };

    //==========================================================================
    /** Üretecin KAPSAMI.

        "Hepsini birden rastgele yap" çoğu zaman istenmez: kullanıcı genelde
        sesi beğenmiştir, yeni bir desen ister — ya da tersi. Kapsam, RANDOM
        düğmesine sağ tıklayarak seçilir ve kalıcıdır.

        - `sound`     : osilatörler, filtre, zarflar, LFO'lar, mod matrisi.
        - `sequencer` : step sequencer deseni (notalar + hangi adım çalacak).
                        Kapalıyken desen HİÇ yazılmaz; açıkken SEQ de açılır,
                        çünkü kullanıcı açıkça desen istemiştir.
        - `fx`        : FX zincirindeki modüllerin knob'ları. ZİNCİRİN YAPISI
                        (hangi modüller, hangi sırada) asla değişmez — onu
                        kullanıcı kurmuştur. Bu bayrağı işlemci uygular;
                        `generate` ile ilgisi yoktur. */
    struct Scope
    {
        bool sound = true;
        bool sequencer = false;
        bool fx = false;
    };

    /** Yeni parametre değerleri (id -> değer). Dokunulmayan parametreler
        sonuçta YER ALMAZ; çağıran yalnızca dönenleri yazar.

        @param type     parametre tanımları (tek doğruluk kaynağı)
        @param current  şu anki değerler (vary kipinde taban)
        @param amount   0.05 … 1.0 — vary kipinde sapma genişliği
        @param random   tohumlanabilir üreteç (test tekrarlanabilirliği) */
    static std::map<juce::String, float> generate (const ModuleType& type,
                                                   const std::map<juce::String, float>& current,
                                                   Mode mode, float amount,
                                                   juce::Random& random,
                                                   Scope scope = {});
};
} // namespace phly::core
