#include "SynthVoice.h"

#include "SynthArp.h"

#include <algorithm>
#include <cmath>

#include "SynthEngine.h"

namespace phly::core
{
namespace
{
//==============================================================================
/** ms cinsinden ADSR değerlerini zarf parametrelerine çevirir. */
phly::core::AnalogEnvelope::Parameters makeAdsr (float attackMs, float decayMs,
                                                 float sustainPercent, float releaseMs) noexcept
{
    phly::core::AnalogEnvelope::Parameters parameters;
    parameters.attack  = juce::jmax (0.001f, attackMs * 0.001f);
    parameters.decay   = juce::jmax (0.001f, decayMs * 0.001f);
    parameters.sustain = juce::jlimit (0.0f, 1.0f, sustainPercent * 0.01f);
    parameters.release = juce::jmax (0.001f, releaseMs * 0.001f);
    return parameters;
}

//==============================================================================
/** 24 dB filtrenin kademe sönümlemesi.

    İki 12 dB kademe seri bağlanır. Toplam rezonans tepe değeri ~10'u
    aşmasın diye kademe Q'su sqrt(toplam Q) üzerinden eğlenir:
    res=0 -> Q_kademe 0.707 (düz), res=1 -> Q_kademe 3.16 (toplam ~10). */
float resonanceToK24 (float resonance01) noexcept
{
    const auto stageQ = 0.7071f * std::pow (4.4721f, juce::jlimit (0.0f, 1.0f, resonance01));
    return 1.0f / stageQ;
}

float waveformIndex (float value) noexcept
{
    return static_cast<float> (juce::jlimit (0, 3, juce::roundToInt (value)));
}

/** An oscillator at level 0 only advances (ring mod reads 1 and 2): its term
    in the layer sum is a zero either way, and a zero added to the sum leaves
    every other value as it was. */
forcedinline float nextOscillatorSample (phly::synth_dsp::PolyBlepOscillator& osc, bool heard) noexcept
{
    if (heard)
        return osc.getNextSample();

    osc.skipSample();
    return 0.0f;
}
} // namespace

//==============================================================================
SynthVoice::SynthVoice (SynthEngine& engineToUse, int voiceIndex)
    : engine (engineToUse)
{
    // Ses kartı toleransı: indeksten türetilen SABİT sapmalar. Rastgele
    // değil — her açılışta aynı, yani preset ve proje tekrarlanabilir kalır.
    std::uint32_t seed = 0x6d2b79f5u ^ (static_cast<std::uint32_t> (voiceIndex + 1) * 2246822519u);
    voiceTuningCents = nextNoise (seed) * 1.6f;              // +-1.6 cent
    voiceCutoffRatio = std::exp2 (nextNoise (seed) * 0.045f); // +-~3 %
    voicePanOffset = nextNoise (seed);                       // -1…+1 (sabit)

}

//==============================================================================
bool SynthVoice::canPlaySound (juce::SynthesiserSound*)
{
    return true;
}

void SynthVoice::setCurrentPlaybackSampleRate (double newRate)
{
    if (newRate <= 0.0)
        return;

    juce::SynthesiserVoice::setCurrentPlaybackSampleRate (newRate);

    ampEnv.setSampleRate (newRate);
    filterEnv.setSampleRate (newRate);
    modEnv.setSampleRate (newRate);

    for (auto& layer : layers)
    {
        layer.osc1.setSampleRate (newRate);
        layer.osc2.setSampleRate (newRate);
        layer.osc3.setSampleRate (newRate);
        layer.subOsc.setSampleRate (newRate);
        layer.gain.reset (newRate, 0.02);
        layer.detuneCents.reset (newRate, 0.02);
        layer.gain.setCurrentAndTargetValue (0.0f);
        layer.detuneCents.setCurrentAndTargetValue (0.0f);
    }

    for (auto& blocker : dcBlockers)
        blocker.prepare (newRate);

    level1.reset (newRate, 0.02);
    level2.reset (newRate, 0.02);
    level3.reset (newRate, 0.02);
    subLevel.reset (newRate, 0.02);
    noiseLevel.reset (newRate, 0.02);
    pulseWidth1.reset (newRate, 0.02);
    pulseWidth2.reset (newRate, 0.02);
    pulseWidth3.reset (newRate, 0.02);

    cutoffSmoothed.reset (newRate, 0.02);
    cutoffBSmoothed.reset (newRate, 0.02);
    resonanceA01.reset (newRate, 0.02);
    resonanceB01.reset (newRate, 0.02);
    modeSmoothed.reset (newRate, 0.02);
    modeBSmoothed.reset (newRate, 0.02);
    filterEnvAmountSmoothed.reset (newRate, 0.02);
    filterBEnvAmountSmoothed.reset (newRate, 0.02);
    filterBOnSmoothed.reset (newRate, 0.02);
    filterRoutingSmoothed.reset (newRate, 0.02);
    filterDriveSmoothed.reset (newRate, 0.02);
    lfoToCutoffSmoothed.reset (newRate, 0.02);
    lfoToPitchSmoothed.reset (newRate, 0.02);
    spreadSmoothed.reset (newRate, 0.02);

    lfo2FadeProgress = 1.0f;
    monoFadeGain = 1.0f;
    monoFadeStep = 0.0f;
    monoFading = false;
}

//==============================================================================
void SynthVoice::initialiseLayer (int layerIndex)
{
    auto& layer = layers[static_cast<size_t> (layerIndex)];

    const auto wave1 = static_cast<phly::synth_dsp::Waveform> (
        juce::jlimit (0, 3, juce::roundToInt (engine.getParam (SynthEngine::osc1Wave))));
    const auto wave2 = static_cast<phly::synth_dsp::Waveform> (
        juce::jlimit (0, 3, juce::roundToInt (engine.getParam (SynthEngine::osc2Wave))));
    const auto wave3 = static_cast<phly::synth_dsp::Waveform> (
        juce::jlimit (0, 3, juce::roundToInt (engine.getParam (SynthEngine::osc3Wave))));
    const auto subWave = engine.getParam (SynthEngine::subWave) >= 0.5f
                             ? phly::synth_dsp::Waveform::sine
                             : phly::synth_dsp::Waveform::pulse;

    layer.osc1.setWaveform (wave1);
    layer.osc2.setWaveform (wave2);
    layer.osc3.setWaveform (wave3);
    layer.subOsc.setWaveform (subWave);

    layer.osc1.setPulseWidth (engine.getParam (SynthEngine::osc1Width) * 0.01f);
    layer.osc2.setPulseWidth (engine.getParam (SynthEngine::osc2Width) * 0.01f);
    layer.osc3.setPulseWidth (engine.getParam (SynthEngine::osc3Width) * 0.01f);
    layer.subOsc.setPulseWidth (0.5f);

    // Unison katmanları farklı fazlarda başlar: daha dolgun, daha geniş.
    const auto phaseOffset = static_cast<double> (layerIndex) * 0.23;
    layer.osc1.reset (phaseOffset);
    layer.osc2.reset (0.25 + phaseOffset);
    layer.osc3.reset (0.5 + phaseOffset);
    layer.subOsc.reset (phaseOffset);

    filterStates.clearLayer (layerIndex);

    layer.noiseState = 0x9e3779b9u
                       ^ (static_cast<std::uint32_t> (currentMidiNote + 1) * 2654435761u)
                       ^ (static_cast<std::uint32_t> (layerIndex + 1) * 40503u);
    const auto randomPhase = (nextNoise (layer.noiseState) + 1.0f) * 0.5f;
    const auto randomRate  = (nextNoise (layer.noiseState) + 1.0f) * 0.5f;
    layer.driftPhase = randomPhase;
    layer.driftRate  = 0.06f + 0.18f * randomRate;
    layer.lastDetuneExp = -999999.0f;
}

float SynthVoice::unisonDetune (int layerIndex, int count, float spreadCents) noexcept
{
    if (count <= 1)
        return 0.0f;

    const auto position = static_cast<float> (layerIndex) / static_cast<float> (count - 1);
    return (2.0f * position - 1.0f) * spreadCents;
}

float SynthVoice::unisonPanPosition (int layerIndex, int count) noexcept
{
    if (count <= 1)
        return 0.0f;

    const auto position = static_cast<float> (layerIndex) / static_cast<float> (count - 1);
    return 2.0f * position - 1.0f;
}

void SynthVoice::updateLayerTargets()
{
    const auto count = juce::jlimit (0, 3, juce::roundToInt (engine.getParam (SynthEngine::unisonCount))) + 1;
    const auto spread = engine.getParam (SynthEngine::unisonDetune);
    const auto normalizedGain = 1.0f / std::sqrt (static_cast<float> (count));

    for (int i = 0; i < 4; ++i)
    {
        auto& layer = layers[static_cast<size_t> (i)];

        if (i < count)
        {
            if (! layer.active)
            {
                initialiseLayer (i);
                layer.gain.setCurrentAndTargetValue (0.0f);
                layer.active = true;
            }

            layer.gain.setTargetValue (normalizedGain);
            layer.detuneCents.setTargetValue (unisonDetune (i, count, spread));
        }
        else if (layer.active)
        {
            layer.gain.setTargetValue (0.0f);
        }
    }

    lastUnisonCount = count;
}

void SynthVoice::updateModSlots()
{
    numActiveModSlots = 0;
    for (int slot = 0; slot < SynthEngine::numModSlots; ++slot)
    {
        const auto base = static_cast<int> (SynthEngine::mod1Source) + slot * 3;
        auto& target = modSlots[static_cast<size_t> (slot)];

        target.source = juce::jlimit (0, static_cast<int> (SynthEngine::ModSource::count) - 1,
                                      juce::roundToInt (engine.getParam (base)));
        target.destination = juce::jlimit (0, static_cast<int> (SynthEngine::ModDestination::count) - 1,
                                           juce::roundToInt (engine.getParam (base + 1)));
        target.amount = engine.getParam (base + 2) * 0.01f;

        if (target.source != 0 && target.destination != 0 && target.amount != 0.0f)
            activeModSlots[static_cast<size_t> (numActiveModSlots++)] = target;
    }
}

//==============================================================================
void SynthVoice::startNote (int midiNoteNumber, float velocity,
                            juce::SynthesiserSound*, int currentPitchWheelPosition)
{
    currentMidiNote = midiNoteNumber;
    pitchWheelValue = currentPitchWheelPosition;
    active = true;
    lastResA = -999999.0f;
    lastResB = -999999.0f;
    lastPitchSemitones = -999999.0f;
    monoFadeGain = 1.0f;
    monoFadeStep = 0.0f;
    monoFading = false;

    for (auto& blocker : dcBlockers)
        blocker.reset();

    const auto noteFrequency = juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber);
    const auto previousFrequency = engine.getLastNoteFrequency().load (std::memory_order_relaxed);
    const auto glideSeconds = engine.getParam (SynthEngine::glide) * 0.001f;

    glideTarget  = noteFrequency;
    glideCurrent = (glideSeconds > 0.0005f && previousFrequency > 1.0f)
                       ? static_cast<double> (previousFrequency)
                       : noteFrequency;

    engine.getLastNoteFrequency().store (static_cast<float> (noteFrequency),
                                         std::memory_order_relaxed);

    // Klavye takibi: %100'de kesim nota ile birebir yürür (C4 referans).
    const auto keyTrackAmount = engine.getParam (SynthEngine::filterKeyTrack) * 0.01f;
    keyTrackRatio = std::exp2 (keyTrackAmount * (float) (midiNoteNumber - 60) / 12.0f);

    velocity01 = juce::jlimit (0.0f, 1.0f, velocity);
    velocityGain = 0.25f + 0.75f * velocity01;

    // Velocity -> kesim: sert basınca ses açılır (analog çalım hissi).
    const auto velocityAmount = engine.getParam (SynthEngine::filterVelocity) * 0.01f;
    velocityCutoffRatio = std::exp2 (velocityAmount * velocity01 * 2.0f);
    pitchBendSemitones = (static_cast<float> (currentPitchWheelPosition) - 8192.0f)
                         / 8192.0f * 2.0f;

    lfo1Phase = 0.0f;
    lfo1Hold = 0.0f;
    lfo2Hold = 0.0f;

    std::uint32_t seed = 0x9e3779b9u ^ static_cast<std::uint32_t> (midiNoteNumber * 2654435761u);
    lfo1Hold = nextNoise (seed);
    lfo2Hold = nextNoise (seed);

    const auto lfo2Retrigger = engine.getParam (SynthEngine::lfo2Retrigger) >= 0.5f;

    if (lfo2Retrigger)
    {
        lfo2Phase = engine.getParam (SynthEngine::lfo2Phase) / 360.0f;
        lfo2FadeProgress = 0.0f;
    }

    aftertouch01 = 0.0f;

    const auto count = juce::jlimit (0, 3, juce::roundToInt (engine.getParam (SynthEngine::unisonCount))) + 1;
    const auto spread = engine.getParam (SynthEngine::unisonDetune);
    const auto normalizedGain = 1.0f / std::sqrt (static_cast<float> (count));

    for (int i = 0; i < 4; ++i)
    {
        auto& layer = layers[static_cast<size_t> (i)];
        initialiseLayer (i);
        layer.active = i < count;
        layer.gain.setCurrentAndTargetValue (layer.active ? normalizedGain : 0.0f);
        layer.detuneCents.setCurrentAndTargetValue (unisonDetune (i, count, spread));
    }

    lastUnisonCount = count;

    ampEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::ampAttack),
                                    engine.getParam (SynthEngine::ampDecay),
                                    engine.getParam (SynthEngine::ampSustain),
                                    engine.getParam (SynthEngine::ampRelease)));
    filterEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::filterAttack),
                                       engine.getParam (SynthEngine::filterDecay),
                                       engine.getParam (SynthEngine::filterSustain),
                                       engine.getParam (SynthEngine::filterRelease)));
    modEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::modAttack),
                                    engine.getParam (SynthEngine::modDecay),
                                    engine.getParam (SynthEngine::modSustain),
                                    engine.getParam (SynthEngine::modRelease)));

    ampEnv.reset();
    filterEnv.reset();
    modEnv.reset();
    ampEnv.noteOn();
    filterEnv.noteOn();
    modEnv.noteOn();

    level1.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc1Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc1On) >= 0.5f ? 1.0f : 0.0f));
    level2.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc2Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc2On) >= 0.5f ? 1.0f : 0.0f));
    level3.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc3Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc3On) >= 0.5f ? 1.0f : 0.0f));
    subLevel.setCurrentAndTargetValue (engine.getParam (SynthEngine::subLevel) * 0.01f);
    noiseLevel.setCurrentAndTargetValue (engine.getParam (SynthEngine::noiseLevel) * 0.01f);

    pulseWidth1.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc1Width) * 0.01f);
    pulseWidth2.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc2Width) * 0.01f);
    pulseWidth3.setCurrentAndTargetValue (engine.getParam (SynthEngine::osc3Width) * 0.01f);

    cutoffSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::cutoff));
    cutoffBSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterBCutoff));
    resonanceA01.setCurrentAndTargetValue (engine.getParam (SynthEngine::resonance) * 0.01f);
    resonanceB01.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterBResonance) * 0.01f);
    modeSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterMode));
    modeBSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterBMode));
    filterEnvAmountSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterEnvAmount));
    filterBEnvAmountSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterBEnvAmount));
    filterBOnSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterBOn));
    filterRoutingSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterRouting));
    filterDriveSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::filterDrive) * 0.01f);
    lfoToCutoffSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::lfoToCutoff));
    lfoToPitchSmoothed.setCurrentAndTargetValue (engine.getParam (SynthEngine::lfoToPitch));

    updateModSlots();
}

void SynthVoice::startNoteManaged (int midiNoteNumber, float velocity, int pitchWheelPosition)
{
    startNote (midiNoteNumber, velocity, nullptr, pitchWheelPosition);
}

void SynthVoice::changeNoteManaged (int midiNoteNumber, float velocity, int pitchWheelPosition)
{
    if (! active)
    {
        startNoteManaged (midiNoteNumber, velocity, pitchWheelPosition);
        return;
    }

    currentMidiNote = midiNoteNumber;
    pitchWheelValue = pitchWheelPosition;

    const auto noteFrequency = juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber);
    glideTarget = noteFrequency;
    engine.getLastNoteFrequency().store (static_cast<float> (noteFrequency),
                                         std::memory_order_relaxed);

    pitchBendSemitones = (static_cast<float> (pitchWheelPosition) - 8192.0f)
                         / 8192.0f * 2.0f;

    // Legato: zarflar, filtre durumları ve osilatör fazları korunur. Yalnızca
    // hedef frekans değişir; glide varsa örnek başına yaklaşılır.
    juce::ignoreUnused (velocity);
}

void SynthVoice::stopNote (float, bool allowTailOff)
{
    if (! allowTailOff)
    {
        ampEnv.reset();
        filterEnv.reset();
        modEnv.reset();
        clearFilterState();
        monoFading = false;
        monoFadeGain = 1.0f;
        active = false;
        clearCurrentNote();
        return;
    }

    ampEnv.noteOff();
    filterEnv.noteOff();
    modEnv.noteOff();
}

void SynthVoice::stopNoteManaged (bool allowTailOff)
{
    stopNote (0.0f, allowTailOff);
}

void SynthVoice::fadeOutForRetrigger (float seconds)
{
    if (! active || monoFading)
        return;

    const auto rate = getSampleRate();

    if (rate <= 0.0)
        return;

    monoFadeGain = 1.0f;
    monoFadeStep = 1.0f / juce::jmax (1.0f,
                                      static_cast<float> (juce::jmax (0.001, static_cast<double> (seconds)) * rate));
    monoFading = true;
}

void SynthVoice::pitchWheelMoved (int newPitchWheelValue)
{
    pitchWheelValue = newPitchWheelValue;
    pitchBendSemitones = (static_cast<float> (newPitchWheelValue) - 8192.0f)
                         / 8192.0f * 2.0f;
}

void SynthVoice::controllerMoved (int controllerNumber, int newControllerValue)
{
    if (controllerNumber == 1)
        modWheel01 = juce::jlimit (0.0f, 1.0f, static_cast<float> (newControllerValue) / 127.0f);
}

void SynthVoice::aftertouchChanged (int newAftertouchValue)
{
    aftertouch01 = juce::jlimit (0.0f, 1.0f, static_cast<float> (newAftertouchValue) / 127.0f);
}

void SynthVoice::channelPressureChanged (int newChannelPressureValue)
{
    aftertouch01 = juce::jlimit (0.0f, 1.0f, static_cast<float> (newChannelPressureValue) / 127.0f);
}

//==============================================================================
float SynthVoice::nextNoise (std::uint32_t& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;

    return static_cast<float> (state >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

float SynthVoice::lfoValue (int shape, float phase, float& hold, bool wrapped) noexcept
{
    switch (shape)
    {
        case 0:
            return std::sin (juce::MathConstants<float>::twoPi * phase);

        case 1:
            return 1.0f - 4.0f * std::abs (phase - 0.5f);

        case 2:
            return 2.0f * phase - 1.0f;

        case 3:
            return phase < 0.5f ? 1.0f : -1.0f;

        case 4:
            return 1.0f - 2.0f * phase;

        case 5:
        default:
            if (wrapped)
            {
                // Deterministik S&H: mevcut değerden yeni bir [-1, +1] değeri.
                const auto hash = std::sin (hold * 12.9898f + 78.233f) * 43758.5453f;
                hold = 2.0f * (hash - std::floor (hash)) - 1.0f;
            }

            return hold;
    }
}

//==============================================================================
forcedinline float SynthVoice::blendModes (const Filter24Outputs& outputs, float mode) noexcept
{
    const auto clamped = juce::jlimit (0.0f, 3.0f, mode);
    const auto lower = juce::jlimit (0, 2, static_cast<int> (clamped));
    const auto upper = juce::jmin (lower + 1, 3);
    const auto fraction = clamped - static_cast<float> (lower);

    const float values[4] { outputs.lp, outputs.hp, outputs.bp, outputs.notch };
    return values[lower] + (values[upper] - values[lower]) * fraction;
}

void SynthVoice::clearFilterState() noexcept
{
    filterStates.clear();
}

float SynthVoice::modSourceValue (int source, float lfo1, float lfo2,
                                  float ampEnvValue, float filterEnvValue,
                                  float modEnvValue) const noexcept
{
    switch (static_cast<SynthEngine::ModSource> (source))
    {
        case SynthEngine::ModSource::lfo1:       return lfo1;
        case SynthEngine::ModSource::lfo2:       return lfo2;
        case SynthEngine::ModSource::ampEnv:     return ampEnvValue;
        case SynthEngine::ModSource::filterEnv:  return filterEnvValue;
        case SynthEngine::ModSource::modEnv:     return modEnvValue;
        case SynthEngine::ModSource::velocity:   return velocity01;
        case SynthEngine::ModSource::modWheel:   return modWheel01;
        case SynthEngine::ModSource::aftertouch: return aftertouch01;
        case SynthEngine::ModSource::keyTrack:
        {
            if (currentMidiNote < 0)
                return 0.0f;

            return juce::jlimit (-1.0f, 1.0f,
                                 (static_cast<float> (currentMidiNote) - 60.0f) / 60.0f);
        }

        case SynthEngine::ModSource::off:
        default:
            return 0.0f;
    }
}

//==============================================================================
void SynthVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
                                  int startSample, int numSamples)
{
    if (! active || numSamples <= 0)
        return;

    const auto sampleRate = getSampleRate();

    if (sampleRate <= 0.0)
        return;

    //--- Blok başı: hedefleri oku (örnek başına yumuşatılır) ----------------
    level1.setTargetValue (engine.getParam (SynthEngine::osc1Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc1On) >= 0.5f ? 1.0f : 0.0f));
    level2.setTargetValue (engine.getParam (SynthEngine::osc2Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc2On) >= 0.5f ? 1.0f : 0.0f));
    level3.setTargetValue (engine.getParam (SynthEngine::osc3Level) * 0.01f
                            * (engine.getParam (SynthEngine::osc3On) >= 0.5f ? 1.0f : 0.0f));
    subLevel.setTargetValue (engine.getParam (SynthEngine::subLevel) * 0.01f);
    noiseLevel.setTargetValue (engine.getParam (SynthEngine::noiseLevel) * 0.01f);
    pulseWidth1.setTargetValue (engine.getParam (SynthEngine::osc1Width) * 0.01f);
    pulseWidth2.setTargetValue (engine.getParam (SynthEngine::osc2Width) * 0.01f);
    pulseWidth3.setTargetValue (engine.getParam (SynthEngine::osc3Width) * 0.01f);

    cutoffSmoothed.setTargetValue (engine.getParam (SynthEngine::cutoff));
    cutoffBSmoothed.setTargetValue (engine.getParam (SynthEngine::filterBCutoff));
    resonanceA01.setTargetValue (engine.getParam (SynthEngine::resonance) * 0.01f);
    resonanceB01.setTargetValue (engine.getParam (SynthEngine::filterBResonance) * 0.01f);
    modeSmoothed.setTargetValue (engine.getParam (SynthEngine::filterMode));
    modeBSmoothed.setTargetValue (engine.getParam (SynthEngine::filterBMode));

    filterEnvAmountSmoothed.setTargetValue (engine.getParam (SynthEngine::filterEnvAmount));
    filterBEnvAmountSmoothed.setTargetValue (engine.getParam (SynthEngine::filterBEnvAmount));
    filterBOnSmoothed.setTargetValue (engine.getParam (SynthEngine::filterBOn));
    filterRoutingSmoothed.setTargetValue (engine.getParam (SynthEngine::filterRouting));
    filterDriveSmoothed.setTargetValue (engine.getParam (SynthEngine::filterDrive) * 0.01f);
    lfoToCutoffSmoothed.setTargetValue (engine.getParam (SynthEngine::lfoToCutoff));
    lfoToPitchSmoothed.setTargetValue (engine.getParam (SynthEngine::lfoToPitch));

    ampEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::ampAttack),
                                    engine.getParam (SynthEngine::ampDecay),
                                    engine.getParam (SynthEngine::ampSustain),
                                    engine.getParam (SynthEngine::ampRelease)));
    filterEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::filterAttack),
                                       engine.getParam (SynthEngine::filterDecay),
                                       engine.getParam (SynthEngine::filterSustain),
                                       engine.getParam (SynthEngine::filterRelease)));
    modEnv.setParameters (makeAdsr (engine.getParam (SynthEngine::modAttack),
                                    engine.getParam (SynthEngine::modDecay),
                                    engine.getParam (SynthEngine::modSustain),
                                    engine.getParam (SynthEngine::modRelease)));

    const auto wave1 = static_cast<phly::synth_dsp::Waveform> (static_cast<int> (waveformIndex (
        engine.getParam (SynthEngine::osc1Wave))));
    const auto wave2 = static_cast<phly::synth_dsp::Waveform> (static_cast<int> (waveformIndex (
        engine.getParam (SynthEngine::osc2Wave))));
    const auto wave3 = static_cast<phly::synth_dsp::Waveform> (static_cast<int> (waveformIndex (
        engine.getParam (SynthEngine::osc3Wave))));
    const auto subWave = engine.getParam (SynthEngine::subWave) >= 0.5f
                             ? phly::synth_dsp::Waveform::sine
                             : phly::synth_dsp::Waveform::pulse;

    for (auto& layer : layers)
    {
        if (! layer.active)
            continue;

        layer.osc1.setWaveform (wave1);
        layer.osc2.setWaveform (wave2);
        layer.osc3.setWaveform (wave3);
        layer.subOsc.setWaveform (subWave);
        layer.subOsc.setPulseWidth (0.5f);
    }

    const auto osc1Ratio = std::exp2 (engine.getParam (SynthEngine::osc1Octave)
                                      + engine.getParam (SynthEngine::osc1Tune) / 1200.0f);
    const auto osc2Ratio = std::exp2 (engine.getParam (SynthEngine::osc2Octave)
                                      + engine.getParam (SynthEngine::osc2Tune) / 1200.0f);
    const auto osc3Ratio = std::exp2 (engine.getParam (SynthEngine::osc3Octave)
                                      + engine.getParam (SynthEngine::osc3Tune) / 1200.0f);

    const auto subChoice = juce::jlimit (0, 1, juce::roundToInt (engine.getParam (SynthEngine::subOctave)));
    const auto subRatio = subChoice == 0 ? 0.5f : 0.25f;

    const auto lfo1Shape = juce::jlimit (0, 5, juce::roundToInt (engine.getParam (SynthEngine::lfoWave)));
    const auto lfo2Shape = juce::jlimit (0, 5, juce::roundToInt (engine.getParam (SynthEngine::lfo2Wave)));
    const auto lfo1Rate  = engine.getParam (SynthEngine::lfoRate);
    const auto lfo2Rate  = engine.getParam (SynthEngine::lfo2Rate);

    // Tempo kilidi: faz host'un ızgarasından türetilir, böylece tüm sesler
    // ve host AYNI fazı görür (serbest kipte her ses kendi fazını yürütür).
    const auto lfo1Synced = engine.getParam (SynthEngine::lfoSync) > 0.5f;
    const auto lfo2Synced = engine.getParam (SynthEngine::lfo2Sync) > 0.5f;
    const auto lfo1Quarters = phly::core::Arpeggiator::divisionInQuarters (
        juce::roundToInt (engine.getParam (SynthEngine::lfoDivision)));
    const auto lfo2Quarters = phly::core::Arpeggiator::divisionInQuarters (
        juce::roundToInt (engine.getParam (SynthEngine::lfo2Division)));

    const auto lfo1Unipolar = engine.getParam (SynthEngine::lfoPolarity) > 0.5f;
    const auto lfo2Unipolar = engine.getParam (SynthEngine::lfo2Polarity) > 0.5f;

    // Transport duruyorsa ızgara ilerlemez: o zaman tempodan türetilen
    // sabit bir hızla serbest çalınır (canlı çalımda LFO donmasın).
    const auto bpm = engine.getTransportBpm() > 1.0 ? engine.getTransportBpm() : 120.0;
    const auto quartersPerSample = bpm / 60.0 / sampleRate;
    const auto transportRunning = engine.isTransportPlaying();
    auto ppq = engine.getTransportPpq();

    const auto glideMs = engine.getParam (SynthEngine::glide);
    const auto glideCoefficient = glideMs > 0.5f
        ? static_cast<float> (std::exp (-1.0 / (static_cast<double> (glideMs) * 0.001 * sampleRate)))
        : 0.0f;

    const auto driftDepthCents = engine.getParam (SynthEngine::drift) * 0.1f;
    const auto ringAmount = engine.getParam (SynthEngine::ringMod) * 0.01f;
    const auto sync2 = engine.getParam (SynthEngine::syncOsc2) >= 0.5f;
    const auto sync3 = engine.getParam (SynthEngine::syncOsc3) >= 0.5f;

    // Stereo yayılım (0 = bugünkü tam mono merkez).
    spreadSmoothed.setTargetValue (
        juce::jlimit (0.0f, 1.0f, engine.getParam (SynthEngine::stereoSpread) * 0.01f));

    const auto lfo2FadeSamples = juce::jmax (
        1.0f, engine.getParam (SynthEngine::lfo2Fade) * 0.001f * static_cast<float> (sampleRate));

    updateLayerTargets();
    updateModSlots();

    // An LFO nothing reads is not evaluated (its phase still runs, and the
    // sample-and-hold shape still draws its value on each wrap). With both
    // direct amounts at 0 the products below are 0 whatever the LFO says.
    bool lfo1Read = lfoToPitchSmoothed.isSmoothing() || lfoToPitchSmoothed.getTargetValue() != 0.0f
                 || lfoToCutoffSmoothed.isSmoothing() || lfoToCutoffSmoothed.getTargetValue() != 0.0f;
    bool lfo2Read = false;

    for (int s = 0; s < numActiveModSlots; ++s)
    {
        const auto source = static_cast<SynthEngine::ModSource> (activeModSlots[static_cast<size_t> (s)].source);
        lfo1Read = lfo1Read || source == SynthEngine::ModSource::lfo1;
        lfo2Read = lfo2Read || source == SynthEngine::ModSource::lfo2;
    }

    const bool lfo1Evaluated = lfo1Read || lfo1Shape == 5;
    const bool lfo2Evaluated = lfo2Read || lfo2Shape == 5;

    const auto toleranceAmount = 0.5f + 0.5f * juce::jlimit (0.0f, 1.0f, driftDepthCents / 10.0f);
    const auto voiceCutoffOffset = (1.0f + (voiceCutoffRatio - 1.0f) * toleranceAmount)
                                   * keyTrackRatio * velocityCutoffRatio;

    float layerSpreadFactor[4];
    for (int l = 0; l < 4; ++l)
        layerSpreadFactor[l] = unisonPanPosition (l, lastUnisonCount) * 0.9f + voicePanOffset * 0.35f;

    const auto lfo1RateEffective = lfo1Synced ? (float) (bpm / 60.0 / juce::jmax (1.0e-6, lfo1Quarters))
                                              : lfo1Rate;
    const auto lfo1Increment = lfo1RateEffective / static_cast<float> (sampleRate);

    const auto lfo2RateEffective = lfo2Synced ? (float) (bpm / 60.0 / juce::jmax (1.0e-6, lfo2Quarters))
                                              : lfo2Rate;
    const auto lfo2Increment = lfo2RateEffective / static_cast<float> (sampleRate);

    // The filter coefficients per lane group (see FilterStates). Packed from
    // the two cached sets whenever one of them changes, and once per block.
    namespace sf = phly::core::synth_filter;
    sf::Coefficients4 coefficientsStage1 {}, coefficientsStage2 {}, coefficientsSerial {};
    bool coefficientsStale = true;

    //--- Örnek döngüsü ------------------------------------------------------
    for (int i = 0; i < numSamples; ++i)
    {
        // Portamento (frekans alanında üstel yaklaşım).
        if (glideCoefficient > 0.0f)
            glideCurrent = glideTarget + (glideCurrent - glideTarget) * glideCoefficient;
        else
            glideCurrent = glideTarget;

        const auto amp  = ampEnv.getNextSample();
        const auto fenv = filterEnv.getNextSample();
        const auto menv = modEnv.getNextSample();

        // LFO 1 + LFO 2 (S&H faz sıfırlanınca yeni değer üretir).
        // Kilitli kipte faz ızgaradan okunur; sarma, faz geri döndüğünde
        // anlaşılır (S&H yeni değerini orada üretir).
        const auto advance = [&] (float& phase, bool synced, double quarters, float increment)
        {
            const auto previous = phase;

            if (synced && transportRunning)
            {
                const auto position = ppq / juce::jmax (1.0e-6, quarters);
                phase = (float) (position - std::floor (position));
            }
            else
            {
                phase += increment;

                if (phase >= 1.0f)
                    phase -= 1.0f;
            }

            return phase < previous; // faz geri döndü = yeni döngü
        };

        const bool lfo1Wrapped = advance (lfo1Phase, lfo1Synced, lfo1Quarters, lfo1Increment);
        const bool lfo2Wrapped = advance (lfo2Phase, lfo2Synced, lfo2Quarters, lfo2Increment);

        ppq += quartersPerSample;

        lfo2FadeProgress = juce::jmin (1.0f, lfo2FadeProgress + 1.0f / lfo2FadeSamples);

        // Kutupluluk: unipolar kipte çıkış 0…1 aralığına taşınır (kesim gibi
        // tek yönlü hedeflerde "aşağı inmeyen" modülasyon istenir).
        const auto polarise = [] (float value, bool unipolar)
        {
            return unipolar ? value * 0.5f + 0.5f : value;
        };

        const auto lfo1 = lfo1Evaluated
                              ? polarise (lfoValue (lfo1Shape, lfo1Phase, lfo1Hold, lfo1Wrapped), lfo1Unipolar)
                              : 0.0f;
        const auto lfo2 = lfo2Evaluated
                              ? polarise (lfoValue (lfo2Shape, lfo2Phase, lfo2Hold, lfo2Wrapped), lfo2Unipolar)
                                    * lfo2FadeProgress
                              : 0.0f;

        //--- Mod matrisi -----------------------------------------------------
        float pitchMod = 0.0f;
        float levelMod1 = 0.0f, levelMod2 = 0.0f, levelMod3 = 0.0f;
        float levelModSub = 0.0f, levelModNoise = 0.0f;
        float widthMod1 = 0.0f, widthMod2 = 0.0f, widthMod3 = 0.0f;
        float cutoffModA = 0.0f, cutoffModB = 0.0f;
        float resonanceModA = 0.0f, resonanceModB = 0.0f;
        float panMod = 0.0f, ampMod = 0.0f;

        for (int s = 0; s < numActiveModSlots; ++s)
        {
            const auto& slot = activeModSlots[static_cast<size_t> (s)];

            const auto source = modSourceValue (slot.source, lfo1, lfo2, amp, fenv, menv);
            const auto amount = slot.amount * source;

            switch (static_cast<SynthEngine::ModDestination> (slot.destination))
            {
                case SynthEngine::ModDestination::pitch:              pitchMod += amount * 12.0f; break;
                case SynthEngine::ModDestination::osc1Level:          levelMod1 += amount; break;
                case SynthEngine::ModDestination::osc2Level:          levelMod2 += amount; break;
                case SynthEngine::ModDestination::osc3Level:          levelMod3 += amount; break;
                case SynthEngine::ModDestination::subLevel:           levelModSub += amount; break;
                case SynthEngine::ModDestination::noiseLevel:         levelModNoise += amount; break;
                case SynthEngine::ModDestination::osc1Width:          widthMod1 += amount * 0.45f; break;
                case SynthEngine::ModDestination::osc2Width:          widthMod2 += amount * 0.45f; break;
                case SynthEngine::ModDestination::osc3Width:          widthMod3 += amount * 0.45f; break;
                case SynthEngine::ModDestination::filterACutoff:      cutoffModA += amount * 5.0f; break;
                case SynthEngine::ModDestination::filterBCutoff:      cutoffModB += amount * 5.0f; break;
                case SynthEngine::ModDestination::filterAResonance:   resonanceModA += amount * 0.5f; break;
                case SynthEngine::ModDestination::filterBResonance:   resonanceModB += amount * 0.5f; break;
                case SynthEngine::ModDestination::pan:                panMod += amount; break;
                case SynthEngine::ModDestination::ampLevel:           ampMod += amount; break;
                case SynthEngine::ModDestination::off:
                default: break;
            }
        }

        // Pitch: bend (±2 st) + doğrudan LFO 1 + matris.
        const auto pitchSemitones = pitchBendSemitones
                                    + lfo1 * lfoToPitchSmoothed.getNextValue()
                                    + pitchMod;
        if (pitchSemitones != lastPitchSemitones)
        {
            lastPitchSemitones = pitchSemitones;
            cachedPitchRatio = std::exp2 (pitchSemitones / 12.0f);
        }
        const auto pitchRatio = cachedPitchRatio;

        const auto lfoCutoff = lfo1 * lfoToCutoffSmoothed.getNextValue();
        const auto envAmountA = filterEnvAmountSmoothed.getNextValue();
        const auto envAmountB = filterBEnvAmountSmoothed.getNextValue();

        const auto cutoffExpA = fenv * envAmountA + lfoCutoff + cutoffModA;
        const auto cutoffExpB = fenv * envAmountB + lfoCutoff + cutoffModB;

        if (cutoffExpA != lastCutoffExpA)
        {
            lastCutoffExpA = cutoffExpA;
            cachedCutoffExpA = std::exp2 (cutoffExpA);
        }
        if (cutoffExpB != lastCutoffExpB)
        {
            lastCutoffExpB = cutoffExpB;
            cachedCutoffExpB = std::exp2 (cutoffExpB);
        }

        const auto cutoffA = juce::jlimit (20.0f, 20000.0f,
                                           cutoffSmoothed.getNextValue() * voiceCutoffOffset * cachedCutoffExpA);
        const auto cutoffB = juce::jlimit (20.0f, 20000.0f,
                                           cutoffBSmoothed.getNextValue() * voiceCutoffOffset * cachedCutoffExpB);

        const auto resA = juce::jlimit (0.0f, 1.0f, resonanceA01.getNextValue() + resonanceModA);
        const auto resB = juce::jlimit (0.0f, 1.0f, resonanceB01.getNextValue() + resonanceModB);

        if (resA != lastResA)
        {
            lastResA = resA;
            cachedKA = resonanceToK24 (resA);
        }
        if (resB != lastResB)
        {
            lastResB = resB;
            cachedKB = resonanceToK24 (resB);
        }

        if (sampleRate != lastCoefRate)
        {
            lastCoefRate = sampleRate;
            lastCutoffA = lastCutoffB = std::numeric_limits<float>::quiet_NaN();
        }
        if (cutoffA != lastCutoffA || cachedKA != lastCoefKA)
        {
            lastCutoffA = cutoffA;
            lastCoefKA = cachedKA;
            cachedCoefficientsA = phly::filter_dsp::makeCoefficients (cutoffA, cachedKA, sampleRate);
            coefficientsStale = true;
        }
        if (cutoffB != lastCutoffB || cachedKB != lastCoefKB)
        {
            lastCutoffB = cutoffB;
            lastCoefKB = cachedKB;
            cachedCoefficientsB = phly::filter_dsp::makeCoefficients (cutoffB, cachedKB, sampleRate);
            coefficientsStale = true;
        }

        if (coefficientsStale)
        {
            coefficientsStale = false;

            const auto& a = cachedCoefficientsA;
            const auto& b = cachedCoefficientsB;

            coefficientsStage1 = { _mm_setr_ps (a.k,  b.k,  a.k,  b.k),
                                   _mm_setr_ps (a.a1, b.a1, a.a1, b.a1),
                                   _mm_setr_ps (a.a2, b.a2, a.a2, b.a2),
                                   _mm_setr_ps (a.a3, b.a3, a.a3, b.a3) };
            coefficientsStage2 = { _mm_setr_ps (a.k,  a.k,  b.k,  b.k),
                                   _mm_setr_ps (a.a1, a.a1, b.a1, b.a1),
                                   _mm_setr_ps (a.a2, a.a2, b.a2, b.a2),
                                   _mm_setr_ps (a.a3, a.a3, b.a3, b.a3) };
            coefficientsSerial = { _mm_set1_ps (b.k), _mm_set1_ps (b.a1),
                                   _mm_set1_ps (b.a2), _mm_set1_ps (b.a3) };
        }

        const auto modeA = modeSmoothed.getNextValue();
        const auto modeB = modeBSmoothed.getNextValue();
        const auto bAmount = filterBOnSmoothed.getNextValue();
        const auto routing = filterRoutingSmoothed.getNextValue();
        const auto drive = filterDriveSmoothed.getNextValue();
        const auto driveGain = 1.0f + 4.0f * drive;
        if (drive > 0.0001f && driveGain != lastDriveGain)
        {
            lastDriveGain = driveGain;
            cachedTanhDriveGain = std::tanh (driveGain);
        }
        const auto tanhDriveGain = drive > 0.0001f ? cachedTanhDriveGain : 1.0f;
        const auto filterCharacter = juce::jlimit (0.0f, 1.0f, 0.35f + 0.65f * drive);

        const auto level1Now = juce::jlimit (0.0f, 1.5f, level1.getNextValue() + levelMod1);
        const auto level2Now = juce::jlimit (0.0f, 1.5f, level2.getNextValue() + levelMod2);
        const auto level3Now = juce::jlimit (0.0f, 1.5f, level3.getNextValue() + levelMod3);
        const auto subLevelNow = juce::jlimit (0.0f, 1.5f, subLevel.getNextValue() + levelModSub);
        const auto noiseLevelNow = juce::jlimit (0.0f, 1.5f, noiseLevel.getNextValue() + levelModNoise);

        const auto width1Now = juce::jlimit (0.05f, 0.95f, pulseWidth1.getNextValue() + widthMod1);
        const auto width2Now = juce::jlimit (0.05f, 0.95f, pulseWidth2.getNextValue() + widthMod2);
        const auto width3Now = juce::jlimit (0.05f, 0.95f, pulseWidth3.getNextValue() + widthMod3);

        const auto pan = juce::jlimit (-1.0f, 1.0f, panMod);
        const auto ampModNow = juce::jlimit (0.0f, 2.0f, 1.0f + ampMod);
        const auto spreadNow = spreadSmoothed.getNextValue();

        float voiceSample = 0.0f;
        float voiceLeft = 0.0f, voiceRight = 0.0f;

        // The layers go in three passes so that their filters can run side by
        // side: each sounding layer up to its filter input, then the filters
        // of all layers together, then the mix. No layer reads another one's
        // state, and the mix adds them in the same order as before.
        float filterInput[4] {};   // stays 0 for a layer that is not sounding
        float layerGains[4] {};
        int sounding = 0;          // one bit per layer

        for (int layerIndex = 0; layerIndex < static_cast<int> (layers.size()); ++layerIndex)
        {
            auto& layer = layers[static_cast<size_t> (layerIndex)];
            if (! layer.active)
                continue;

            const auto layerGain = layer.gain.getNextValue();

            if (layerGain <= 1.0e-6f && layer.gain.getTargetValue() <= 1.0e-6f)
            {
                layer.active = false;
                continue;
            }

            const auto detuneCents = layer.detuneCents.getNextValue();

            float driftCents = 0.0f;
            if (driftDepthCents > 0.0f)
            {
                layer.driftPhase += layer.driftRate / static_cast<float> (sampleRate);
                if (layer.driftPhase >= 1.0f)
                    layer.driftPhase -= 1.0f;

                driftCents = std::sin (juce::MathConstants<float>::twoPi * layer.driftPhase)
                             * driftDepthCents;
            }

            const auto detuneExp = (detuneCents + driftCents + voiceTuningCents * toleranceAmount) / 1200.0f;
            if (detuneExp != layer.lastDetuneExp)
            {
                layer.lastDetuneExp = detuneExp;
                layer.cachedDetuneRatio = std::exp2 (detuneExp);
            }

            const auto layerPitch = glideCurrent * pitchRatio * layer.cachedDetuneRatio;

            layer.osc1.setFrequency (layerPitch * osc1Ratio);
            layer.osc2.setFrequency (layerPitch * osc2Ratio);
            layer.osc3.setFrequency (layerPitch * osc3Ratio);
            layer.subOsc.setFrequency (layerPitch * osc1Ratio * subRatio);

            layer.osc1.setPulseWidth (width1Now);
            layer.osc2.setPulseWidth (width2Now);
            layer.osc3.setPulseWidth (width3Now);

            const bool ring = ringAmount > 0.0f;
            const auto s1 = nextOscillatorSample (layer.osc1, ring || level1Now != 0.0f);

            // Hard sync: ana osilatör sıfırlandığında köle fazı da sıfırlanır.
            // Sıfırlama faz 0'a oturduğu için polyBLEP bu kenarı da düzeltir.
            if (sync2 && layer.osc1.hasWrapped())
                layer.osc2.setPhase (0.0);
            if (sync3 && layer.osc1.hasWrapped())
                layer.osc3.setPhase (0.0);

            const auto s2 = nextOscillatorSample (layer.osc2, ring || level2Now != 0.0f);
            const auto s3 = nextOscillatorSample (layer.osc3, level3Now != 0.0f);
            const auto sub = nextOscillatorSample (layer.subOsc, subLevelNow != 0.0f);

            auto layerSample = s1 * level1Now
                             + s2 * level2Now
                             + s3 * level3Now
                             + sub * subLevelNow
                             + nextNoise (layer.noiseState) * noiseLevelNow;

            if (ringAmount > 0.0f)
                layerSample += s1 * s2 * ringAmount;

            // DC'yi kaynağında temizle: dar pulse ve ring mod ofseti filtreye
            // ve zarfa girmeden önce giderilir (zarf kapanınca çıkış tam 0).
            layerSample = dcBlockers[static_cast<size_t> (layerIndex)]
                              .process (layerSample);

            // Filtre öncesi drive: 0'da tamamen şeffaf; açıldıkça normalize
            // tanh eğrisiyle yumuşak doyum.
            if (drive > 0.0001f)
            {
                const auto driven = std::tanh (layerSample * driveGain) / tanhDriveGain;
                layerSample += (driven - layerSample) * drive;
            }

            filterInput[layerIndex] = layerSample;
            layerGains[layerIndex] = layerGain;
            sounding |= 1 << layerIndex;
        }

        // Filter A, then B twice: in series after A and in parallel beside it.
        // İki B yolu da sürekli işlenir: yönlendirme değişiminde durum hazır
        // olur, crossfade sırasında transient oluşmaz.
        //
        // Four lanes at a time (SynthFilterDsp.h). A lane of a layer that is
        // not sounding filters silence into a state that is cleared before the
        // layer sounds again (initialiseLayer), and nothing reads its output.
        float aOut[4] {}, bSerial[4] {}, bParallel[4] {};

        if (sounding != 0)
        {
            const auto character = _mm_set1_ps (filterCharacter);

            for (int pair = 0; pair < 2; ++pair)
            {
                if ((sounding & (3 << (pair * 2))) == 0)
                    continue;

                // First stage of A and of parallel B, both fed the layer input.
                const auto in0 = filterInput[pair * 2];
                const auto in1 = filterInput[pair * 2 + 1];
                const auto first = sf::process4 (_mm_setr_ps (in0, in0, in1, in1),
                                                 filterStates.stage1[pair], coefficientsStage1, character);

                float firstBp[4], firstNotch[4];
                _mm_storeu_ps (firstBp, first.bp);
                _mm_storeu_ps (firstNotch, first.notch);

                for (int half = 0; half < 2; ++half)
                {
                    const auto layerIndex = pair * 2 + half;

                    if ((sounding & (1 << layerIndex)) == 0)
                        continue;

                    // Second stages: LP of A, HP of A, LP of B, HP of B.
                    const auto second = sf::process4 (half == 0 ? _mm_unpacklo_ps (first.lp, first.hp)
                                                                : _mm_unpackhi_ps (first.lp, first.hp),
                                                      filterStates.stage2[layerIndex], coefficientsStage2, character);

                    float lp[4], hp[4];
                    _mm_storeu_ps (lp, second.lp);
                    _mm_storeu_ps (hp, second.hp);

                    const auto lane = half * 2;
                    aOut[layerIndex] = blendModes ({ lp[0], hp[1], firstBp[lane], firstNotch[lane] }, modeA);
                    bParallel[layerIndex] = blendModes ({ lp[2], hp[3], firstBp[lane + 1], firstNotch[lane + 1] }, modeB);
                }
            }

            // Serial B reads A's output: first stage of every layer at once.
            const auto serialFirst = sf::process4 (_mm_loadu_ps (aOut), filterStates.serial1,
                                                   coefficientsSerial, character);

            float serialBp[4], serialNotch[4];
            _mm_storeu_ps (serialBp, serialFirst.bp);
            _mm_storeu_ps (serialNotch, serialFirst.notch);

            for (int pair = 0; pair < 2; ++pair)
            {
                if ((sounding & (3 << (pair * 2))) == 0)
                    continue;

                const auto second = sf::process4 (pair == 0 ? _mm_unpacklo_ps (serialFirst.lp, serialFirst.hp)
                                                            : _mm_unpackhi_ps (serialFirst.lp, serialFirst.hp),
                                                  filterStates.serial2[pair], coefficientsSerial, character);

                float lp[4], hp[4];
                _mm_storeu_ps (lp, second.lp);
                _mm_storeu_ps (hp, second.hp);

                for (int half = 0; half < 2; ++half)
                {
                    const auto layerIndex = pair * 2 + half;
                    const auto lane = half * 2;

                    if ((sounding & (1 << layerIndex)) != 0)
                        bSerial[layerIndex] = blendModes ({ lp[lane], hp[lane + 1],
                                                            serialBp[layerIndex], serialNotch[layerIndex] }, modeB);
                }
            }
        }

        for (int layerIndex = 0; layerIndex < static_cast<int> (layers.size()); ++layerIndex)
        {
            if ((sounding & (1 << layerIndex)) == 0)
                continue;

            auto& layer = layers[static_cast<size_t> (layerIndex)];
            const auto layerGain = layerGains[layerIndex];

            const auto bOut = bSerial[layerIndex]
                              + (0.5f * (aOut[layerIndex] + bParallel[layerIndex]) - bSerial[layerIndex]) * routing;
            auto layerSample = aOut[layerIndex] + (bOut - aOut[layerIndex]) * bAmount;

            layerSample *= amp * velocityGain * voiceGain * layerGain * ampModNow;
            voiceSample += layerSample;

            // Stereo yayılım: unison katmanı konumu + ses başına sabit sapma.
            // 0'da konum da 0'dır, yani çıkış bugünküyle birebir aynı kalır.
            const auto spreadPosition = spreadNow > 0.0f
                ? layerSpreadFactor[layerIndex] * spreadNow
                : 0.0f;

            const auto layerPan = juce::jlimit (-1.0f, 1.0f, pan + spreadPosition);
            voiceLeft  += layerSample * (1.0f - juce::jmax (0.0f, layerPan));
            voiceRight += layerSample * (1.0f + juce::jmin (0.0f, layerPan));

            if (layerGain <= 1.0e-6f && layer.gain.getTargetValue() <= 1.0e-6f)
                layer.active = false;
        }

        bool stopAfterThisSample = false;

        if (monoFading)
        {
            voiceSample *= monoFadeGain;
            voiceLeft *= monoFadeGain;
            voiceRight *= monoFadeGain;
            monoFadeGain -= monoFadeStep;

            if (monoFadeGain <= 0.0f)
            {
                monoFadeGain = 0.0f;
                monoFading = false;
                voiceSample = 0.0f;
                voiceLeft = 0.0f;
                voiceRight = 0.0f;
                active = false;
                clearFilterState();
                clearCurrentNote();
                stopAfterThisSample = true;
            }
        }

        const auto numChannels = outputBuffer.getNumChannels();

        if (numChannels == 1)
        {
            outputBuffer.addSample (0, startSample + i, voiceSample);
        }
        else
        {
            outputBuffer.addSample (0, startSample + i, voiceLeft);
            outputBuffer.addSample (1, startSample + i, voiceRight);

            for (int channel = 2; channel < numChannels; ++channel)
                outputBuffer.addSample (channel, startSample + i, voiceSample);
        }

        if (stopAfterThisSample)
            break;
    }

    if (! ampEnv.isActive())
    {
        active = false;
        clearFilterState();
        clearCurrentNote();
    }
}
} // namespace phly::core
