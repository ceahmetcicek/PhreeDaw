#include "SynthRandomizer.h"

#include <cmath>

namespace phly::core
{
namespace
{
    /** Logaritmik seçim: knob'un her bölgesi eşit şansa sahip olsun
        (zaman ve frekans parametreleri böyle "adil" dağılır). */
    float logRandom (juce::Random& random, float low, float high)
    {
        const auto t = random.nextFloat();
        return low * std::pow (high / low, t);
    }

    float linearRandom (juce::Random& random, float low, float high)
    {
        return low + (high - low) * random.nextFloat();
    }

    /** `chance` olasılıkla true. */
    bool roll (juce::Random& random, float chance)
    {
        return random.nextFloat() < chance;
    }

    /** Değeri parametrenin kendi aralığına kırpar. */
    float clampTo (const ParamDescriptor& descriptor, float value)
    {
        return juce::jlimit (descriptor.range.start, descriptor.range.end, value);
    }

    //==========================================================================
    /** Hiç dokunulmayan parametreler.

        output    : seviye eşitliği korunmalı (kulak güvenliği).
        arpOn     : kullanıcının açık tercihi; randomizer arp'ı açıp kapatmaz.
        seq*      : step sequencer deseni kullanıcının bilinçli seçimi; RANDOM
                    onu açmaz, VARY deseni yeniden yazmaz. */
    bool isUntouched (const juce::String& id)
    {
        return id == "output" || id == "arpOn" || id == "seqOn"
               || id == "osc1On" || id == "osc2On" || id == "osc3On"
               || id == "seqLength"
               || id.startsWith ("seqNote") || id.startsWith ("seqStepOn");
    }

    //==========================================================================
    /** Tam rastgele kipte tek bir parametrenin değeri. */
    float randomValueFor (const ParamDescriptor& descriptor, juce::Random& random)
    {
        const auto& id = descriptor.id;

        //--- Seçiciler / anahtarlar -------------------------------------------
        if (descriptor.kind == ParamKind::Selector)
        {
            // Nadir olması gerekenler düşük olasılıkla açılır.
            if (id == "voiceMode")
                return roll (random, 0.75f) ? 0.0f : (float) random.nextInt (3); // çoğunlukla Poly

            if (id == "unisonCount")
                return roll (random, 0.55f) ? 0.0f : (float) random.nextInt (4); // çoğunlukla tek

            if (id.startsWith ("mod") && id.endsWith ("Source"))
                return roll (random, 0.4f) ? (float) random.nextInt (descriptor.choices.size())
                                           : 0.0f; // çoğu slot kapalı

            if (id.startsWith ("mod") && id.endsWith ("Dest"))
                return (float) random.nextInt (descriptor.choices.size());

            // Filtre modu düz rastgele DEĞİL: alçak-geçiren synth'in işçi
            // atıdır, bant-geçiren ve çentik özel durumlardır. Eşit dağıtmak
            // ince/az sesli patch oranını gereksiz yükseltiyordu.
            // 0 = LP24, 1 = HP24, 2 = BP12, 3 = Notch
            if (id == "filterMode" || id == "filterBMode")
            {
                const auto draw = random.nextFloat();

                if (draw < 0.58f) return 0.0f;
                if (draw < 0.76f) return 1.0f;
                if (draw < 0.92f) return 2.0f;
                return 3.0f;
            }

            return (float) random.nextInt (juce::jmax (1, descriptor.choices.size()));
        }

        if (descriptor.kind == ParamKind::Toggle)
        {
            if (id == "syncOsc2" || id == "syncOsc3")
                return roll (random, 0.12f) ? 1.0f : 0.0f;

            if (id == "filterBOn")
                return roll (random, 0.3f) ? 1.0f : 0.0f;

            if (id == "arpHold")
                return roll (random, 0.2f) ? 1.0f : 0.0f;

            return roll (random, 0.5f) ? 1.0f : 0.0f;
        }

        //--- Frekanslar (logaritmik) -----------------------------------------
        if (id == "cutoff" || id == "filterBCutoff")
            return clampTo (descriptor, logRandom (random, 180.0f, 12000.0f));

        if (id == "lfoRate")
            return clampTo (descriptor, logRandom (random, 0.05f, 9.0f));

        if (id == "lfo2Rate")
            return clampTo (descriptor, logRandom (random, 0.05f, 12.0f));

        //--- Zarf süreleri (logaritmik, müzikal üst sınır) --------------------
        if (id.endsWith ("Attack"))
            return clampTo (descriptor, logRandom (random, 1.0f, roll (random, 0.75f) ? 120.0f : 1500.0f));

        if (id.endsWith ("Decay"))
            return clampTo (descriptor, logRandom (random, 40.0f, 2000.0f));

        if (id.endsWith ("Release"))
            return clampTo (descriptor, logRandom (random, 60.0f, 2500.0f));

        if (id.endsWith ("Sustain"))
            return clampTo (descriptor, linearRandom (random, 0.0f, 100.0f));

        //--- Rezonans: yüksek değerler nadir ---------------------------------
        if (id == "resonance" || id == "filterBResonance")
            return clampTo (descriptor, roll (random, 0.8f) ? linearRandom (random, 0.0f, 45.0f)
                                                            : linearRandom (random, 45.0f, 80.0f));

        //--- Ses kaynakları ---------------------------------------------------
        if (id == "osc1Level")
            return clampTo (descriptor, linearRandom (random, 45.0f, 100.0f)); // ana kaynak hep var

        if (id == "osc2Level" || id == "osc3Level")
            return clampTo (descriptor, roll (random, 0.6f) ? linearRandom (random, 20.0f, 90.0f) : 0.0f);

        if (id == "subLevel")
            return clampTo (descriptor, roll (random, 0.5f) ? linearRandom (random, 15.0f, 80.0f) : 0.0f);

        if (id == "noiseLevel")
            return clampTo (descriptor, roll (random, 0.3f) ? linearRandom (random, 3.0f, 30.0f) : 0.0f);

        //--- Akort: oktav/ince akort müzikal kalsın ---------------------------
        if (id.endsWith ("Octave"))
            return clampTo (descriptor, (float) random.nextInt (3) - 1.0f);

        if (id.endsWith ("Tune"))
            return clampTo (descriptor, roll (random, 0.5f) ? 0.0f
                                                            : (float) (random.nextInt (25) - 12));

        //--- Karakter: baskın değerler nadir ----------------------------------
        if (id == "ringMod")
            return clampTo (descriptor, roll (random, 0.8f) ? 0.0f : linearRandom (random, 10.0f, 60.0f));

        if (id == "filterDrive")
            return clampTo (descriptor, roll (random, 0.6f) ? linearRandom (random, 0.0f, 35.0f)
                                                            : linearRandom (random, 35.0f, 80.0f));

        if (id == "drift")
            return clampTo (descriptor, linearRandom (random, 0.0f, 35.0f));

        if (id == "stereoSpread")
            return clampTo (descriptor, roll (random, 0.5f) ? 0.0f
                                                            : linearRandom (random, 15.0f, 55.0f));

        if (id == "glide")
            return clampTo (descriptor, roll (random, 0.7f) ? 0.0f : linearRandom (random, 10.0f, 220.0f));

        if (id.startsWith ("mod") && id.endsWith ("Amount"))
            return clampTo (descriptor, linearRandom (random, -45.0f, 45.0f));

        //--- Geri kalan knob'lar: aralığın tamamı ------------------------------
        return clampTo (descriptor, linearRandom (random, descriptor.range.start, descriptor.range.end));
    }
} // namespace

//==============================================================================
std::map<juce::String, float> SynthRandomizer::generate (const ModuleType& type,
                                                         const std::map<juce::String, float>& current,
                                                         Mode mode, float amount,
                                                         juce::Random& random,
                                                         Scope scope)
{
    std::map<juce::String, float> values;
    const auto variation = juce::jlimit (0.05f, 1.0f, amount);

    for (const auto& descriptor : type.params)
    {
        if (isUntouched (descriptor.id))
            continue;

        if (! scope.sound)
            continue; // yalnızca desen isteniyor: sese dokunma

        if (mode == Mode::randomize)
        {
            values[descriptor.id] = randomValueFor (descriptor, random);
            continue;
        }

        //--- vary: mevcut değerin etrafında sapma -----------------------------
        const auto found = current.find (descriptor.id);
        const auto base = found != current.end() ? found->second : descriptor.defaultValue;

        if (descriptor.kind == ParamKind::Selector || descriptor.kind == ParamKind::Toggle)
        {
            // Ayrık değerler ancak küçük bir ihtimalle değişir; yoksa her
            // "vary" patch'in karakterini baştan yazardı.
            if (roll (random, 0.12f * variation))
                values[descriptor.id] = randomValueFor (descriptor, random);

            continue;
        }

        // Sürekli değerler: aralığın yüzdesi kadar iki yönlü sapma.
        const auto span = descriptor.range.end - descriptor.range.start;
        const auto spread = span * 0.18f * variation;
        values[descriptor.id] = clampTo (descriptor, base + linearRandom (random, -spread, spread));
    }

    //--------------------------------------------------------------------------
    // Tutarlılık geçişi (yalnızca tam rastgele kipte).
    //
    // Parametreler tek tek makul seçilse bile BİRLİKTE sesi yok edebiliyorlar;
    // ölçümde 40 patch'in 3'ü tamamen sessiz çıktı. Üçünün de sebebi filtre
    // zinciriydi:
    //   - filtre zarfı güçlü NEGATİF + alçak kesim -> LP tamamen kapanıyor,
    //   - HP modu + yüksek kesim -> bütün bant kesiliyor,
    //   - uzun attack + çok düşük sustain -> ses duyulmadan sönüyor.
    // Bu yüzden değerler birbirine göre düzeltilir.
    //--------------------------------------------------------------------------
    if (scope.sound && mode == Mode::randomize)
    {
        const auto get = [&values] (const char* id, float fallback)
        {
            const auto found = values.find (id);
            return found != values.end() ? found->second : fallback;
        };

        const auto set = [&values, &type] (const char* id, float value)
        {
            const auto index = type.indexOf (id);

            if (index < 0)
                return;

            const auto& descriptor = type.params[(size_t) index];
            values[id] = juce::jlimit (descriptor.range.start, descriptor.range.end, value);
        };

        // 1) Zarf miktarı: pozitife meyilli ve ölçülü. Negatif yön filtreyi
        //    kapatmak için kullanılır; büyük negatif değer sesi yutuyor.
        set ("filterEnvAmount", juce::jlimit (-1.2f, 2.5f, get ("filterEnvAmount", 0.0f)));
        set ("filterBEnvAmount", juce::jlimit (-1.2f, 2.5f, get ("filterBEnvAmount", 0.0f)));

        // 2) DALGA BİÇİMİ FİLTRE MODUNU BAĞLAR. Sinüs ve üçgenin harmoniği
        //    yok denecek kadar azdır; bunların üstünde yüksek-geçiren ya da
        //    bant-geçiren kullanınca geriye hiçbir şey kalmaz. (Ölçümde
        //    inatla sessiz çıkan patch tam olarak buydu: üç osilatör de
        //    sinüs + yüksek-geçiren filtre.)
        {
            auto brightestWave = -1;

            const auto consider = [&] (const char* levelId, const char* waveId)
            {
                if (get (levelId, 0.0f) <= 5.0f)
                    return;

                brightestWave = juce::jmax (brightestWave, juce::roundToInt (get (waveId, 0.0f)));
            };

            consider ("osc1Level", "osc1Wave");
            consider ("osc2Level", "osc2Wave");
            consider ("osc3Level", "osc3Wave");

            // Gürültü her zaman geniş bantlıdır: varsa filtre serbest kalır.
            const auto hasNoise = get ("noiseLevel", 0.0f) > 5.0f;

            // 0 = SIN, 1 = TRI, 2 = SAW, 3 = PLS
            if (! hasNoise && brightestWave >= 0 && brightestWave <= 1)
            {
                set ("filterMode", 0.0f);   // alçak-geçiren: tonu inceltir, yok etmez
                set ("filterBMode", 0.0f);
            }
        }

        // 3) Kesim, filtre MODUNA göre anlamlı bantta olmalı.
        //    0 = LP24, 1 = HP24, 2 = BP12, 3 = Notch.
        const auto fitCutoff = [&] (const char* modeId, const char* cutoffId)
        {
            const auto filterMode = juce::roundToInt (get (modeId, 0.0f));
            const auto cutoff = get (cutoffId, 1000.0f);

            if (filterMode == 1)                       // HP: yüksek kesim her şeyi siler
            {
                // En fazla 900 Hz: yuksek-gecirenin isi bas ucunu inceltmek,
                // tonu bastan yazmak degil. Daha yukarida, harmonigi az olan
                // dalgalarda (sinus/ucgen) butun ses yok oluyor.
                set (cutoffId, juce::jmin (cutoff, 900.0f));

                // Yüksek-geçirende zarf YUKARI iterse bant kapanır; bu modda
                // zarf aşağı yönde (ya da küçük) kalsın.
                const char* envelopeId = juce::String (cutoffId) == "cutoff" ? "filterEnvAmount"
                                                                              : "filterBEnvAmount";
                set (envelopeId, juce::jmin (0.8f, get (envelopeId, 0.0f)));
            }
            else if (filterMode == 2)                  // BP: dar bant, uçlarda ses kalmaz
                set (cutoffId, juce::jlimit (300.0f, 3500.0f, cutoff));
            else                                       // LP/Notch: alt uçta boğulmasın
                set (cutoffId, juce::jmax (cutoff, 220.0f));
        };

        fitCutoff ("filterMode", "cutoff");
        fitCutoff ("filterBMode", "filterBCutoff");

        // 4) İKİ FİLTRE SERİ BAĞLIYKEN GEÇİŞ BANTLARI ÖRTÜŞMELİ.
        //    Ölçümdeki sessiz patch'lerin asıl sebebi buydu: A alçak-geçiren
        //    428 Hz, B yüksek-geçiren 2200 Hz -> aralarında hiçbir bant
        //    kalmıyor, ses tamamen yok oluyor. Her filtre tek başına makul
        //    olduğu için bu ancak BİRLİKTE bakınca görülür.
        if (get ("filterBOn", 0.0f) > 0.5f && get ("filterRouting", 0.0f) < 0.5f) // 0 = seri
        {
            const auto aMode = juce::roundToInt (get ("filterMode", 0.0f));
            const auto bMode = juce::roundToInt (get ("filterBMode", 0.0f));
            const auto aCutoff = get ("cutoff", 1000.0f);
            const auto bCutoff = get ("filterBCutoff", 1000.0f);

            // ÖNEMLİ: A'nın kesimi sabit değil — filtre zarfı onu oktavlarca
            // kaydırır. Örtüşme, zarfın İTTİĞİ uca göre hesaplanmalı; yoksa
            // nota basılınca bant kayıp kapanır (ölçümde tam sessiz patch
            // tam olarak böyle çıktı: HP 2200 Hz + 2.5 oktav zarf = 12.4 kHz,
            // ardından LP 8800 Hz -> arada bant kalmıyor).
            const auto envelope = get ("filterEnvAmount", 0.0f);
            const auto aHighest = aCutoff * std::pow (2.0f, juce::jmax (0.0f, envelope));
            const auto aLowest  = aCutoff * std::pow (2.0f, juce::jmin (0.0f, envelope));

            if (aMode == 0 && bMode == 1)        // A alçak-geçiren, B yüksek-geçiren
                set ("filterBCutoff", juce::jmin (bCutoff, aLowest * 0.25f));
            else if (aMode == 1 && bMode == 0)   // A yüksek-geçiren, B alçak-geçiren
                set ("filterBCutoff", juce::jmax (bCutoff, aHighest * 4.0f));
            else if (aMode == 2 || bMode == 2)
            {
                // Seri iki bant-geçiren birbirini kemirir: 12 dB'lik iki dar
                // bant üst üste binince geriye neredeyse hiç enerji kalmıyor
                // (ölçümde -68 dB'lik patch bu yüzden çıktı). İkincisini
                // alçak-geçirene çevirip bandın üstünü açık bırakıyoruz.
                set ("filterBMode", 0.0f);
                set ("filterBCutoff", juce::jmax (bCutoff, aCutoff * 2.0f));
            }
        }

        // 5) Mod matrisi SESİ KISMAMALI. "Amp Level" hedefine negatif
        //    yönde yazılan büyük bir miktar, sesi tamamen yok edebiliyor
        //    (ölçümde tam sıfır çıkan patch'lerin sebebi buydu). Hedefin
        //    indeksi adından bulunur: seçenek listesi değişirse kural
        //    kendiliğinden doğru kalır.
        {
            const auto destinationIndex = type.indexOf ("mod1Dest");

            if (destinationIndex >= 0)
            {
                const auto& choices = type.params[(size_t) destinationIndex].choices;
                const auto ampLevelIndex = (float) choices.indexOf ("Amp Level");

                if (ampLevelIndex >= 0.0f)
                {
                    for (int slot = 1; slot <= 8; ++slot)
                    {
                        const auto prefix = "mod" + juce::String (slot);
                        const auto destId = (prefix + "Dest").toStdString();
                        const auto amountId = (prefix + "Amount").toStdString();

                        const auto destination = values.find (destId);

                        if (destination == values.end()
                            || std::abs (destination->second - ampLevelIndex) > 0.5f)
                            continue;

                        const auto amountEntry = values.find (amountId);

                        if (amountEntry == values.end())
                            continue;

                        // Yalnızca sesi AÇAN yönde ve ölçülü.
                        amountEntry->second = juce::jmin (35.0f, std::abs (amountEntry->second));
                    }
                }
            }
        }

        // 6) Uzun attack + düşük sustain = duyulmadan biten ses.
        if (get ("ampAttack", 0.0f) > 400.0f)
            set ("ampSustain", juce::jmax (get ("ampSustain", 0.0f), 40.0f));

        // 7) Kısa decay + sıfır sustain yalnızca kısa attack ile müzikal.
        if (get ("ampSustain", 0.0f) < 5.0f && get ("ampDecay", 0.0f) < 120.0f)
            set ("ampDecay", 180.0f);
    }

    // Güvenlik: hiçbir kaynak duyulmuyorsa ana osilatörü aç. (Yalnızca ses
    // kapsamı açıkken: kapsam kapalıyken sese hiç dokunulmamalı.)
    const auto audible = [&values] (const char* id)
    {
        const auto found = values.find (id);
        return found != values.end() && found->second > 5.0f;
    };

    if (scope.sound
        && ! audible ("osc1Level") && ! audible ("osc2Level")
        && ! audible ("osc3Level") && ! audible ("subLevel") && ! audible ("noiseLevel"))
    {
        values["osc1Level"] = 70.0f;
    }

    //--------------------------------------------------------------------------
    // Step sequencer deseni (kapsam açıkken).
    //
    // Notalar rastgele yarım seslerden seçilmez: KULLANILABİLİR olması için
    // bir gamdan seçilir. Düz rastgele bir dizi müzikal olmuyor; doğal minör
    // ve minör pentatonik hem karanlık hem "her yere oturan" iki seçim.
    //--------------------------------------------------------------------------
    if (scope.sequencer)
    {
        static const int naturalMinor[]    { 0, 2, 3, 5, 7, 8, 10, 12 };
        static const int minorPentatonic[] { 0, 3, 5, 7, 10, 12, 15, 19 };
        static const int majorScale[]      { 0, 2, 4, 5, 7, 9, 11, 12 };

        const auto pick = random.nextInt (3);
        const int* scale = pick == 0 ? minorPentatonic : (pick == 1 ? naturalMinor : majorScale);
        constexpr int scaleSize = 8;

        const auto setValue = [&values, &type] (const juce::String& id, float value)
        {
            const auto index = type.indexOf (id);

            if (index < 0)
                return;

            const auto& descriptor = type.params[(size_t) index];
            values[id] = juce::jlimit (descriptor.range.start, descriptor.range.end, value);
        };

        // Kullanıcı açıkça desen istedi: sequencer açılır.
        setValue ("seqOn", 1.0f);

        // 8 adım daha çok kullanılır; 16 bazen.
        const auto length = roll (random, 0.7f) ? 8.0f : 16.0f;
        setValue ("seqLength", length);

        for (int step = 1; step <= 16; ++step)
        {
            // Oktav dağılımı: çoğu nota kök oktavda, bazen bir oktav aşağı/yukarı.
            const auto octave = roll (random, 0.72f) ? 0 : (roll (random, 0.5f) ? -12 : 12);
            const auto degree = scale[random.nextInt (scaleSize)];

            setValue ("seqNote" + juce::String (step), (float) (degree + octave));

            // İlk adım her zaman çalar (desenin tutamağı); kalanlarda %25 sus.
            const auto plays = step == 1 || ! roll (random, 0.25f);
            setValue ("seqStepOn" + juce::String (step), plays ? 1.0f : 0.0f);
        }
    }

    return values;
}
} // namespace phly::core
