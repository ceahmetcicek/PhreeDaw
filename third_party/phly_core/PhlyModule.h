#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

//==============================================================================
/**
    PhlyAudio modül kontratı (Aşama 7a).

    İlke: **"Bir modül = hem tek başına plugin, hem PhlyNest rack birimi."**

    Her modül üç parçadan oluşur:
      1) ModuleType : kalıcı kimlik (typeId), görünen ad ve parametre tanımları
                      — tek doğruluk kaynağı (APVTS düzeni + rack kartı buradan)
      2) Module     : ses işleme örneği (prepare / reset / process) + atomik
                      parametre deposu
      3) Arayüz     : parametre tanımlarından üretilir (rack kartı: 7c; tek
                      başına editörler şimdilik elle)

    İş parçacığı güvenliği: parametre değerleri atomiktir (UI yazar, ses iş
    parçacığı okur). Geçişler modülün İÇİNDE 20 ms yumuşatılır (marka
    standardı) — yumuşatma artık çekirdeğin sorumluluğundadır, kabuğun değil.

    Denormal koruması çağırana aittir (plugin işlemcileri ve rack
    `juce::ScopedNoDenormals` uygular).
*/
namespace phly::core
{
//==============================================================================
/** Parametrenin arayüz türü — üretilecek kontrolün ipucu. */
enum class ParamKind
{
    Knob,      // döner knob (float değer)
    Toggle,    // aç/kapa düğmesi (değer 0/1)
    Selector   // seçenekler arasında geçiş (değer 0 ... choices-1)
};

/** Tek bir parametrenin tüm tanımı. */
struct ParamDescriptor
{
    juce::String id;                              // "cutoff" — APVTS/durum anahtarı
    juce::String name;                            // "Cutoff" — insan-okur ad
    ParamKind kind = ParamKind::Knob;

    juce::NormalisableRange<float> range { 0.0f, 1.0f };
    float defaultValue = 0.0f;

    juce::String unitLabel;                       // "dB" — DAW parametre etiketi (isteğe bağlı)
    juce::StringArray choices;                    // yalnızca Selector için

    // Metin dönüşümleri (DAW + arayüz); boşsa JUCE varsayılanı kullanılır.
    std::function<juce::String (float)> textFromValue;        // "480 Hz", "0.00 dB"
    std::function<float (const juce::String&)> valueFromText; // "5k" -> 5000

    // Knob içi büyük metin + birim (rack kartı + editörler); boşsa arayüz
    // makul bir varsayılana düşer.
    std::function<juce::String (float)> displayValueFromValue; // "480", "+0.00"
    std::function<juce::String (float)> displayUnitFromValue;  // "Hz"/"kHz", "%"

    // Çift yönlü parametre (ör. EQ kazancı ±12 dB): knob yayı varsayılan
    // değerden (0 dB) başlar — 0'da yay görünmez, artı sağa, eksi sola.
    bool bipolar = false;
};

/** Bir modül türünün tam tanımı (örnekler arasında paylaşılır). */
struct ModuleType
{
    juce::String typeId;      // "filter" — KALICI; durum dosyalarında kullanılır
    juce::String displayName; // "FILTER" — kart başlığı
    std::vector<ParamDescriptor> params;

    // Arayüz ipuçları (rack kartı):
    int cardColumns = 1;                // kart genişliği (yuva sayısı); knob'lar ızgaraya dizilir
    bool hasGainReductionMeter = false; // kazanç azaltımı göstergesi (bkz. Module::getGainReductionDb)

    /** id ile parametre indeksini bulur; yoksa -1 döner. */
    int indexOf (const juce::String& paramId) const;
};

//==============================================================================
/** APVTS düzeni üreticisi: tek başına plugin'ler parametrelerini bundan kurar.
    (Rack kendi durum ağacını yönetir; aynı tanımları kullanır.) */
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout (const ModuleType& type);

//==============================================================================
/** True if all `count` samples are zero (either sign). NaN and infinity
    count as sound. For rest checks (ADR 0119): reads bits, so it is exact. */
inline bool isSilent (const float* data, std::size_t count) noexcept
{
    constexpr std::size_t chunk = 64;

    for (std::size_t start = 0; start < count; start += chunk)
    {
        const auto end = start + chunk < count ? start + chunk : count;
        std::uint32_t bits = 0;

        for (std::size_t i = start; i < end; ++i)
        {
            std::uint32_t value;
            std::memcpy (&value, data + i, sizeof (value));
            bits |= value & 0x7fffffffu;
        }

        if (bits != 0)
            return false;
    }

    return true;
}

inline bool isSilent (const std::vector<float>& data) noexcept
{
    return isSilent (data.data(), data.size());
}

/** Advances a circular write position by `count` steps of
    `index = index + 1 >= length ? 0 : index + 1`. */
inline int advanceIndex (int index, int count, int length) noexcept
{
    return length > 0 ? (int) (((std::int64_t) index + count) % length) : index;
}

/** Bir modül ÖRNEĞİ: ses işleme + atomik parametre deposu. */
class Module
{
public:
    virtual ~Module() = default;

    const ModuleType& getType() const noexcept { return type; }
    int getNumParams() const noexcept { return static_cast<int> (paramValues.size()); }

    /** Parametreyi kilitsiz okur (ses iş parçacığı güvenli).
        Değer = taban + modülasyon ofseti (PhlyMotion). */
    float getParam (int index) const noexcept;

    /** Kullanıcı/otomasyon taban değeri (modülasyon ofseti hariç). */
    float getBaseParam (int index) const noexcept;

    /** Parametreyi kilitsiz yazar; tanım aralığına kırpılır (UI güvenli). */
    void setParam (int index, float value) noexcept;

    /** Bumped after every write that changes a parameter or a modulation
        offset (release), so one acquire load tells a resting host whether
        anything getParam() returns has moved (ADR 0119). */
    std::uint32_t getParamVersion() const noexcept
    {
        return paramVersion.load (std::memory_order_acquire);
    }

    /** PhlyMotion: normalize (-1..+1) ofseti taban değerin üzerine ekler.
        Yalnızca Knob parametrelerinde etkilidir; ses iş parçacığı yazar. */
    void setModulationOffsetNormalized (int index, float normalizedOffset) noexcept;

    /** Tek parametrenin modülasyon ofsetini sıfırlar (ses iş parçacığı). */
    void clearModulationOffset (int index) noexcept;

    /** Tüm modülasyon ofsetlerini sıfırlar (ses iş parçacığı). */
    void clearModulationOffsets() noexcept;

    /** İşleme hazırlığı: rampalar mevcut değerlerle başlatılır. */
    virtual void prepare (double sampleRate, int maxBlockSize) = 0;

    /** Durumları (rampa + filtre hafızası) mevcut hedeflere sıfırlar. */
    virtual void reset() = 0;

    /** Sesi yerinde işler. */
    virtual void process (juce::AudioBuffer<float>& buffer) = 0;

    /** Rest on silence (PhreeDaw ADR 0119). True when processing more silent
        input would output only zeros and change no state except what
        skipSilence() advances: every buffer and filter state that carries
        sound is exactly zero and no smoother is moving. Called on the audio
        thread after a silent block, with the parameters that block used; the
        host skips process() only while input stays silent and parameters
        stay the same. The default never rests. */
    virtual bool atRest() const noexcept { return false; }

    /** Instead of process() on a silent block while at rest: advances what
        processing `numSamples` of silence on `numChannels` channels would
        advance (write positions, LFO phases), in the same steps, so the state
        is the one process() would have left. */
    virtual void skipSilence (int numChannels, int numSamples) noexcept
    {
        juce::ignoreUnused (numChannels, numSamples);
    }

    /** Kazanç azaltımı göstergesi (dB, pozitif; 0 = azaltım yok). Yalnızca
        `hasGainReductionMeter` olan modüller (ör. COMP) yayınlar; arayüz
        iş parçacığından kilitsiz okunur. */
    virtual float getGainReductionDb() const noexcept { return 0.0f; }

protected:
    explicit Module (ModuleType typeToUse);

private:
    ModuleType type;
    std::vector<std::atomic<float>> paramValues;   // taban değerler
    std::vector<std::atomic<float>> modOffsets;    // parametre biriminde ofset
    std::atomic<std::uint32_t> paramVersion { 0 };

    /** Stores `value` and bumps the version if it differs from what is there. */
    void storeChanged (std::atomic<float>& slot, float value) noexcept;

    JUCE_DECLARE_NON_COPYABLE (Module)
};

//==============================================================================
/** Kayıtlı tüm modül türleri — PhlyNest paleti buradan beslenir. */
const std::vector<ModuleType>& allModuleTypes();

/** typeId'den yeni modül örneği üretir; bilinmeyen türde nullptr döner. */
std::unique_ptr<Module> createModule (const juce::String& typeId);

/** Tür kimliğinden modül tanımını bulur; bilinmeyen türde nullptr döner.
    (PhlyNest paleti, kart başlıkları ve durum doğrulaması buradan beslenir.) */
const ModuleType* findModuleType (const juce::String& typeId);
} // namespace phly::core
