#include "GainModule.h"

namespace phly::core
{
namespace
{
    /** "-∞" metni: sembol kod noktasından üretilir (kaynak kodlama sorunlarından bağımsız). */
    juce::String minusInfinityText()
    {
        return juce::String ("-") + juce::String::charToString (static_cast<juce::juce_wchar> (0x221E));
    }

    /** Hedef gain çarpanı: dB -> lineer; mute ya da taban değer tam sessizlik;
        invert işareti çevirir. */
    float computeTargetGain (float gainDb, bool inverted, bool muted)
    {
        if (muted || gainDb <= GainModule::minusInfinityDb + 0.01f)
            return 0.0f;

        return juce::Decibels::decibelsToGain (gainDb) * (inverted ? -1.0f : 1.0f);
    }
}

//==============================================================================
const ModuleType& GainModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "gain";
        result.displayName = "Gain";

        // Gain: -∞ (taban) ... +24 dB; skew eğrisi sayesinde 0 dB tam ortada.
        ParamDescriptor gainParam;
        gainParam.id   = "gain";
        gainParam.name = "Gain";
        gainParam.kind = ParamKind::Knob;
        gainParam.range = []
        {
            juce::NormalisableRange<float> range { GainModule::minusInfinityDb, 24.0f, 0.01f };
            range.setSkewForCentre (0.0f);
            return range;
        }();
        gainParam.defaultValue = 0.0f;
        gainParam.unitLabel    = "dB";
        gainParam.textFromValue = [] (float value)
        {
            if (value <= GainModule::minusInfinityDb + 0.01f)
                return minusInfinityText() + " dB";

            return juce::String (value, 2) + " dB";
        };
        gainParam.valueFromText = [] (const juce::String& text)
        {
            if (text.containsIgnoreCase ("inf")
                || text.containsChar (static_cast<juce::juce_wchar> (0x221E)))
                return GainModule::minusInfinityDb;

            return text.getFloatValue();
        };
        gainParam.displayValueFromValue = [] (float value)
        {
            // Aralık adımına (0.01) yuvarlama kayan nokta artığı bırakabilir
            // (0 dB -> -0.000001): önce yuvarla, "+ 0.0f" ile -0'ı +0 yap;
            // böylece 0 dB her zaman "+0.00" okunur, "-0.00" değil.
            return value <= GainModule::minusInfinityDb + 0.01f
                ? minusInfinityText()
                : juce::String::formatted ("%+.2f", std::round (value * 100.0f) / 100.0f + 0.0f);
        };
        gainParam.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (gainParam));

        // Polarity invert: sinyali "gain x (-1)" ile çarpar. Varsayılan: kapalı.
        ParamDescriptor invertParam;
        invertParam.id           = "invert";
        invertParam.name         = "Polarity Invert";
        invertParam.kind         = ParamKind::Toggle;
        invertParam.defaultValue = 0.0f;
        result.params.push_back (std::move (invertParam));

        // Mute: çıkışı susturur ("gain x 0"). Yumuşatıcı sayesinde tık yapmaz.
        ParamDescriptor muteParam;
        muteParam.id           = "mute";
        muteParam.name         = "Mute";
        muteParam.kind         = ParamKind::Toggle;
        muteParam.defaultValue = 0.0f;
        result.params.push_back (std::move (muteParam));

        return result;
    }();

    return type;
}

//==============================================================================
GainModule::GainModule()
    : Module (getStaticType())
{
}

void GainModule::prepare (double sampleRate, int)
{
    // 20 ms'lik yumuşatma rampası: parametre değişimleri duyulmadan uygulanır.
    gainSmoother.reset (sampleRate, 0.02);
    gainSmoother.setCurrentAndTargetValue (computeTargetGain (getParam (gain),
                                                              getParam (invert) > 0.5f,
                                                              getParam (mute) > 0.5f));
}

void GainModule::reset()
{
    gainSmoother.setCurrentAndTargetValue (gainSmoother.getTargetValue());
}

void GainModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    // Hedef gain: dB -> lineer çarpan; polarite ve mute aynı rampadan geçer.
    const auto targetGain = computeTargetGain (getParam (gain),
                                               getParam (invert) > 0.5f,
                                               getParam (mute) > 0.5f);

    if (! juce::approximatelyEqual (targetGain, gainSmoother.getTargetValue()))
        gainSmoother.setTargetValue (targetGain);

    if (gainSmoother.isSmoothing())
    {
        // Rampa sürüyor: örnek örnek yumuşatılmış çarpanı uygula.
        for (int i = 0; i < numSamples; ++i)
        {
            const auto value = gainSmoother.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.getWritePointer (ch)[i] *= value;
        }
    }
    else
    {
        // Rampa yokken tek çağrıyla tüm bloğa sabit çarpan uygulamak daha hızlıdır.
        buffer.applyGain (gainSmoother.getCurrentValue());
    }
}
} // namespace phly::core
