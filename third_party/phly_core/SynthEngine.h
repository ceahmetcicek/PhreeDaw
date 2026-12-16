#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"
#include "SpectrumTap.h"
#include "SynthArp.h"

namespace phly::core
{
class SynthVoice;

//==============================================================================
/**
    PhlySynth'in ses motoru — 8 sesli subtraktif sentez çekirdeği.

    Sinyal zinciri (ses başına):
      OSC 1 + OSC 2 + NOISE
        -> 24 dB LP/HP filtre (iki kademe TPT SVF, rezonans + zarf + LFO)
        -> AMP zarfı
        -> ses toplamı (soft limit) -> çıkış

    Tasarım ilkeleri:
      - Parametreler atomiktir (UI yazar, ses iş parçacığı okur); geçişler
        sesin İÇİNDE yumuşatılır (marka standardı: tık yok).
      - Motor plugin kabuğundan bağımsızdır: başsız test edilebilir ve
        ileride bir enstrüman host'u (PhlyNest'in synth karşılığı) aynı
        çekirdeği kullanabilir.
      - Çıkışta şeffaf soft limit vardır: çok sesli akorlarda bile |x| <= 1.

    Parametre tanımları `getParamType()` içinde tek doğruluk kaynağıdır:
    APVTS düzeni ve arayüz etiketleri buradan üretilir.
*/
class SynthEngine
{
public:
    //==========================================================================
    static constexpr int numVoices = 8;
    static constexpr int maxUnisonLayers = 4;
    static constexpr int numModSlots = 8;

    /** Mod matrisi kaynakları — parametre seçenekleriyle birebir aynı sıra. */
    enum class ModSource : int
    {
        off = 0, lfo1, lfo2, ampEnv, filterEnv, modEnv,
        velocity, modWheel, aftertouch, keyTrack, count
    };

    /** Mod matrisi hedefleri — parametre seçenekleriyle birebir aynı sıra. */
    enum class ModDestination : int
    {
        off = 0,
        pitch,
        osc1Level, osc2Level, osc3Level, subLevel, noiseLevel,
        osc1Width, osc2Width, osc3Width,
        filterACutoff, filterBCutoff,
        filterAResonance, filterBResonance,
        pan, ampLevel,
        count
    };

    /** Parametre indeksleri — tanım sırasıyla birebir aynıdır. */
    enum ParamIndex
    {
        osc1Wave = 0, osc1Octave, osc1Tune, osc1Level, osc1Width,
        osc2Wave, osc2Octave, osc2Tune, osc2Level, osc2Width,
        osc3Wave, osc3Octave, osc3Tune, osc3Level, osc3Width,
        subLevel, subWave, subOctave,
        noiseLevel,

        cutoff, resonance, filterMode, filterEnvAmount, filterDrive,
        filterBOn, filterBCutoff, filterBResonance, filterBMode,
        filterBEnvAmount, filterRouting,
        filterAttack, filterDecay, filterSustain, filterRelease,

        ampAttack, ampDecay, ampSustain, ampRelease,

        lfoWave, lfoRate, lfoToCutoff, lfoToPitch,

        glide, output,

        // v0.2b — LFO2, mod zarfı, mod matrisi, ses modları, karakter
        lfo2Wave, lfo2Rate, lfo2Phase, lfo2Fade, lfo2Retrigger,
        modAttack, modDecay, modSustain, modRelease,
        mod1Source, mod1Dest, mod1Amount,
        mod2Source, mod2Dest, mod2Amount,
        mod3Source, mod3Dest, mod3Amount,
        mod4Source, mod4Dest, mod4Amount,
        mod5Source, mod5Dest, mod5Amount,
        mod6Source, mod6Dest, mod6Amount,
        mod7Source, mod7Dest, mod7Amount,
        mod8Source, mod8Dest, mod8Amount,
        unisonCount, unisonDetune, voiceMode, drift,
        ringMod, syncOsc2, syncOsc3,

        // v0.4 — arpeggiator
        arpOn, arpMode, arpRate, arpOctaves, arpGate, arpSwing, arpHold,

        // v0.5 — filtre klavye takibi + velocity duyarlılığı
        filterKeyTrack, filterVelocity,

        // v0.8 — LFO tempo kilidi ve kutupluluk
        lfoSync, lfoDivision, lfoPolarity,
        lfo2Sync, lfo2Division, lfo2Polarity,

        // v0.6 — stereo yayılım (unison katmanları + ses başına)
        stereoSpread,

        // v0.7 — step sequencer (arp deseninin yerine geçer)
        seqOn, seqLength,
        seqNote1, seqNote2, seqNote3, seqNote4, seqNote5, seqNote6, seqNote7, seqNote8,
        seqNote9, seqNote10, seqNote11, seqNote12, seqNote13, seqNote14, seqNote15, seqNote16,
        seqStepOn1, seqStepOn2, seqStepOn3, seqStepOn4, seqStepOn5, seqStepOn6, seqStepOn7, seqStepOn8,
        seqStepOn9, seqStepOn10, seqStepOn11, seqStepOn12, seqStepOn13, seqStepOn14, seqStepOn15, seqStepOn16,

        // Osilatör başına aç/kapa; kapalı osilatörün ayarları kaybolmaz.
        osc1On, osc2On, osc3On,
        numParams
    };

    //==========================================================================
    /** Modül tanımı: parametre aralıkları, metin biçimleri ve varsayılanlar. */
    static const ModuleType& getParamType();

    /** Mod matrisi seçenekleri (UI ve parametre tanımı aynı kaynaktan). */
    static juce::StringArray getModSourceChoices();
    static juce::StringArray getModDestinationChoices();

    /** Tek başına plugin'in APVTS düzenini üretir. */
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    //==========================================================================
    SynthEngine();

    /** Örnekleme oranı + blok boyutu hazırlığı. */
    void prepare (double sampleRate, int maximumBlockSize);

    /** Tüm sesleri ve efekt hafızasını temizler. */
    void reset();

    /** MIDI'yi işleyip çıkış tamponunu ÜRETİR (önce temizler, sonra ekler). */
    void render (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, int numSamples);

    /** Host transport bilgisi (arp senkronu). Ses iş parçacığı, blok başında. */
    void setTransport (double bpm, double ppqPosition, bool isPlaying) noexcept;

    /** Host transport bilgisi (LFO tempo kilidi; ses iş parçacığı okur). */
    double getTransportBpm() const noexcept { return transportBpm; }
    double getTransportPpq() const noexcept { return transportPpq; }
    bool isTransportPlaying() const noexcept { return transportPlaying; }

    /** Arpeggiator (arayüz göstergesi: çalan adım). */
    const Arpeggiator& getArpeggiator() const noexcept { return arp; }

    //==========================================================================
    /** Kilitsiz parametre yazma/okuma (UI <-> ses iş parçacığı). */
    void setParam (int index, float value) noexcept;
    float getParam (int index) const noexcept;

    /** Arayüz osiloskobu için son çıkış örnekleri. */
    SpectrumTap& getScopeTap() noexcept { return scopeTap; }

    /** Aktif ses sayısı (arayüz göstergesi; yarış zararsızdır). */
    int getActiveVoiceCount() const noexcept;

    //==========================================================================
    // Yalnızca SynthVoice tarafından kullanılır.
    std::atomic<float>& getLastNoteFrequency() noexcept { return lastNoteFrequency; }

private:
    //==========================================================================
    // Mono/legato yolu: Synthesiser'ın nota dağıtımını kullanmadan tek sesi
    // doğrudan yönetir. Poly yolu Synthesiser'ın MIDI işleyişini korur.
    void renderMono (juce::AudioBuffer<float>& output,
                     const juce::MidiBuffer& midi, int numSamples);
    void renderMonoSegment (juce::AudioBuffer<float>& output,
                            int startSample, int numSamples);
    void handleMonoEvent (const juce::MidiMessage& message);
    void startMonoVoice (int midiNote, float velocity);
    void monoNoteOn (int midiNote, float velocity);
    void monoNoteOff (int midiNote);
    void stopMonoVoice (bool allowTailOff);
    void clearMonoState();
    void releaseSustainedMonoNotes();

    std::array<std::atomic<float>, numParams> params;
    std::atomic<float> lastNoteFrequency { 0.0f };

    juce::Synthesiser synth;
    Arpeggiator arp;
    juce::MidiBuffer arpBuffer;        // arp çıkışı (prepare'da yer ayrılır)
    double transportBpm = 120.0;
    double transportPpq = 0.0;
    bool transportPlaying = false;
    std::array<SynthVoice*, numVoices> voicePointers {};
    SpectrumTap scopeTap;
    juce::SmoothedValue<float> outputGain;

    std::array<int, 16> heldNotes {};
    std::array<float, 16> heldVelocities {};
    int numHeldNotes = 0;

    std::array<bool, 128> sustainedNotes {};
    bool sustainPedalDown = false;

    int monoVoiceIndex = 0;
    int monoCurrentNote = -1;
    int lastPitchWheel = 8192;
    int lastVoiceMode = 0;

    JUCE_DECLARE_NON_COPYABLE (SynthEngine)
};
} // namespace phly::core
