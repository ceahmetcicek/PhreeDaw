#include "SynthArp.h"

#include <algorithm>
#include <cmath>

namespace phly::core
{
namespace
{
    // Adım uzunlukları (çeyrek nota cinsinden). Üçlemeler 2/3 oranındadır.
    struct Division { const char* name; double quarters; };

    constexpr Division divisions[Arpeggiator::numDivisions] =
    {
        { "1/1",   4.0        },
        { "1/2",   2.0        },
        { "1/4",   1.0        },
        { "1/4T",  2.0 / 3.0  },
        { "1/8",   0.5        },
        { "1/8T",  1.0 / 3.0  },
        { "1/16",  0.25       },
        { "1/16T", 1.0 / 6.0  },
        { "1/32",  0.125      },
    };
}

//==============================================================================
const char* Arpeggiator::divisionName (int index) noexcept
{
    return divisions[(size_t) juce::jlimit (0, numDivisions - 1, index)].name;
}

double Arpeggiator::divisionInQuarters (int index) noexcept
{
    return divisions[(size_t) juce::jlimit (0, numDivisions - 1, index)].quarters;
}

juce::StringArray Arpeggiator::getModeChoices()
{
    return { "Up", "Down", "Up-Down", "Down-Up", "Random", "As Played" };
}

juce::StringArray Arpeggiator::getDivisionChoices()
{
    juce::StringArray choices;

    for (const auto& division : divisions)
        choices.add (division.name);

    return choices;
}

//==============================================================================
Arpeggiator::Arpeggiator() noexcept
{
    for (auto& note : uiHistory)
        note.store (-1, std::memory_order_relaxed);
}

//==============================================================================
void Arpeggiator::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    reset();
}

void Arpeggiator::reset() noexcept
{
    numHeld = 0;
    keysDownCount = 0;
    needsGridSync = true;
    stepIndex = 0;
    samplesToNextStep = 0.0;
    activeNote = -1;
    gatePending = false;
    samplesToGateOff = 0.0;
    uiNumSteps.store (0, std::memory_order_relaxed);
    uiCurrentStep.store (-1, std::memory_order_relaxed);

    for (auto& note : uiHistory)
        note.store (-1, std::memory_order_relaxed);

    uiWritePos.store (0, std::memory_order_relaxed);
}

//==============================================================================
void Arpeggiator::addHeldNote (int note, float velocity) noexcept
{
    for (int i = 0; i < numHeld; ++i)
        if (heldNotes[(size_t) i] == note)
            return; // zaten tutuluyor

    if (numHeld >= maxHeldNotes)
        return;

    heldNotes[(size_t) numHeld] = note;
    heldVelocities[(size_t) numHeld] = velocity;
    ++numHeld;
}

void Arpeggiator::removeHeldNote (int note) noexcept
{
    for (int i = 0; i < numHeld; ++i)
    {
        if (heldNotes[(size_t) i] != note)
            continue;

        for (int j = i; j < numHeld - 1; ++j)
        {
            heldNotes[(size_t) j] = heldNotes[(size_t) j + 1];
            heldVelocities[(size_t) j] = heldVelocities[(size_t) j + 1];
        }

        --numHeld;
        return;
    }
}

//==============================================================================
int Arpeggiator::noteForStep (int step, const Settings& settings) noexcept
{
    if (numHeld <= 0)
        return -1;

    // Step sequencer: arp deseninin yerine geçer. Kök = tutulan en alçak
    // nota; akor basılsa bile tek ses çizgisi çalar (klasik step sequencer).
    if (settings.sequencerOn)
    {
        const int length = juce::jlimit (1, maxSeqSteps, settings.sequencerLength);
        const int index = step % length;

        if (! settings.sequencerGates[(size_t) index])
            return -1;

        int root = heldNotes[0];

        for (int i = 1; i < numHeld; ++i)
            root = juce::jmin (root, heldNotes[(size_t) i]);

        const int offset = juce::jlimit (seqMinSemitone, seqMaxSemitone,
                                         settings.sequencerNotes[(size_t) index]);

        return juce::jlimit (0, 127, root + offset);
    }

    const auto mode = (Mode) juce::jlimit (0, (int) Mode::count - 1, settings.mode);
    const int layers = juce::jlimit (1, 4, settings.octaves);
    const int perOctave = numHeld;
    const int total = perOctave * layers;

    if (total <= 0)
        return -1;

    // Sıralı görünüm: up/down desenleri tuş sırasına değil perdeye bakar.
    for (int i = 0; i < numHeld; ++i)
        sortedNotes[(size_t) i] = heldNotes[(size_t) i];

    std::sort (sortedNotes.begin(), sortedNotes.begin() + numHeld);

    int index = 0; // 0 .. total-1 (alçaktan yükseğe sıradaki konum)

    switch (mode)
    {
        case Mode::up:
            index = step % total;
            break;

        case Mode::down:
            index = total - 1 - (step % total);
            break;

        case Mode::upDown:
        {
            // Uçlar TEKRARLANMAZ: 0 1 2 1 (3 nota için) — müzikal olan budur.
            const int span = total > 1 ? (total - 1) * 2 : 1;
            const int position = step % span;
            index = position < total ? position : span - position;
            break;
        }

        case Mode::downUp:
        {
            const int span = total > 1 ? (total - 1) * 2 : 1;
            const int position = step % span;
            index = total - 1 - (position < total ? position : span - position);
            break;
        }

        case Mode::random:
            index = random.nextInt (total);
            break;

        case Mode::asPlayed:
        default:
        {
            const int position = step % total;
            const int octave = position / perOctave;
            const int which = position % perOctave;
            return juce::jlimit (0, 127, heldNotes[(size_t) which] + octave * 12);
        }
    }

    index = juce::jlimit (0, total - 1, index);

    const int octave = index / perOctave;
    const int which = index % perOctave;

    return juce::jlimit (0, 127, sortedNotes[(size_t) which] + octave * 12);
}

//==============================================================================
void Arpeggiator::stopActiveNote (juce::MidiBuffer& output, int sample)
{
    if (activeNote < 0)
        return;

    output.addEvent (juce::MidiMessage::noteOff (1, activeNote), sample);
    activeNote = -1;
    gatePending = false;
}

//==============================================================================
void Arpeggiator::process (const juce::MidiBuffer& input, juce::MidiBuffer& output,
                           int numSamples, const Settings& settings)
{
    output.clear();

    // Arp kapalı: MIDI dokunulmadan geçer. Yeni kapandıysa açık nota kapatılır
    // (tuş takılı kalmaz).
    if (! settings.on)
    {
        if (wasOn)
        {
            stopActiveNote (output, 0);
            reset();
            wasOn = false;
        }

        output.addEvents (input, 0, numSamples, 0);
        return;
    }

    if (! wasOn)
    {
        reset();
        wasOn = true;
    }

    const auto quarters = divisionInQuarters (settings.division);
    const auto bpm = settings.bpm > 1.0 ? settings.bpm : 120.0;
    const auto samplesPerStep = juce::jmax (16.0, (60.0 / bpm) * quarters * sampleRate);
    const auto gate = juce::jlimit (0.05f, 1.0f, settings.gate);
    const auto swing = juce::jlimit (0.0f, 1.0f, settings.swing);

    // Host çalıyorsa adım ızgarası ppq'dan türetilir: arp projenin gridine
    // kilitlidir. Swing varsa ızgara yalnızca BİR KEZ hizalanır; her blokta
    // yeniden hizalamak swing gecikmesini silerdi.
    if (settings.transportPlaying && (needsGridSync || swing <= 0.0f))
    {
        // The next step is the first grid line at or after the block start. A
        // block that starts on a line plays that step at sample 0; counting a
        // full step from there skipped every step whose line fell on a block
        // start (all of them at 60 BPM with 480-sample blocks).
        const auto stepPosition = juce::jmax (0.0, settings.ppqAtBlockStart / quarters);
        auto nextStep = std::ceil (stepPosition);

        if (nextStep - stepPosition < 1.0e-9)
            nextStep = std::round (stepPosition);
        else if (stepPosition - std::floor (stepPosition) < 1.0e-9)
            nextStep = std::floor (stepPosition);

        stepIndex = (int) juce::jlimit (0.0, 1.0e9, nextStep);
        samplesToNextStep = juce::jmax (0.0, (nextStep - stepPosition) * samplesPerStep);
        needsGridSync = false;
    }

    auto event = input.begin();
    const auto eventsEnd = input.end();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        //--- Bu örnekteki MIDI olayları --------------------------------------
        while (event != eventsEnd && (*event).samplePosition <= sample)
        {
            const auto message = (*event).getMessage();
            ++event;

            if (message.isNoteOn())
            {
                // HOLD: tüm tuşlar bırakılmışken gelen yeni tuş, tutulan
                // akoru siler (yeni akor başlar).
                if (settings.hold && keysDownCount == 0)
                {
                    numHeld = 0;
                    stepIndex = 0;
                    needsGridSync = true;
                }

                addHeldNote (message.getNoteNumber(), message.getFloatVelocity());
                lastVelocity = message.getFloatVelocity();
                ++keysDownCount;

                if (numHeld == 1 && ! settings.transportPlaying)
                    samplesToNextStep = 0.0; // canlı çalımda ilk nota hemen duyulsun
            }
            else if (message.isNoteOff())
            {
                keysDownCount = juce::jmax (0, keysDownCount - 1);

                if (! settings.hold)
                    removeHeldNote (message.getNoteNumber());
            }
            else if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                // Transport stop or panic: the held chord goes too, HOLD or
                // not. Kept, it stepped again whenever the graph next ran
                // (a key on another track), with no note left to release it.
                stopActiveNote (output, sample);
                numHeld = 0;
                keysDownCount = 0;
                output.addEvent (message, sample);
            }
            else
            {
                // Nota dışı (CC, pitch bend, sustain, aftertouch) aynen geçer.
                output.addEvent (message, sample);
            }
        }

        if (numHeld <= 0)
        {
            stopActiveNote (output, sample);
            stepIndex = 0;
            needsGridSync = true;
            uiNumSteps.store (0, std::memory_order_relaxed);
            uiCurrentStep.store (-1, std::memory_order_relaxed);
            continue;
        }

        //--- Gate: adım notası süresi dolunca kapanır ------------------------
        if (gatePending)
        {
            samplesToGateOff -= 1.0;

            if (samplesToGateOff <= 0.0)
                stopActiveNote (output, sample);
        }

        //--- Adım sınırı ------------------------------------------------------
        if (samplesToNextStep <= 0.0)
        {
            stopActiveNote (output, sample);

            // Arayüz göstergesi: seq açıkken desen uzunluğu, değilse akor x
            // oktav. Susan adımda da güncellenir (gösterge "çalıyor" kalsın).
            const int uiSteps = settings.sequencerOn
                                    ? juce::jlimit (1, maxSeqSteps, settings.sequencerLength)
                                    : numHeld * juce::jlimit (1, 4, settings.octaves);

            const auto note = noteForStep (stepIndex, settings);

            uiNumSteps.store (uiSteps, std::memory_order_relaxed);
            uiCurrentStep.store (settings.sequencerOn ? stepIndex % juce::jmax (1, uiSteps)
                                                      : stepIndex,
                                 std::memory_order_relaxed);

            if (note >= 0)
            {
                output.addEvent (juce::MidiMessage::noteOn (1, note, lastVelocity), sample);
                activeNote = note;

                samplesToGateOff = samplesPerStep * (double) gate;
                gatePending = true;

                // Piano roll geçmişi: en yeni nota halkada bir sonraki slota.
                const auto slot = uiWritePos.load (std::memory_order_relaxed);
                uiHistory[(size_t) juce::jlimit (0, uiHistorySize - 1, slot)]
                    .store (note, std::memory_order_relaxed);
                uiWritePos.store ((slot + 1) % uiHistorySize, std::memory_order_relaxed);
            }

            ++stepIndex;

            // Swing: tek sıradaki adımlar geciktirilir, çiftler aynı kadar
            // öne alınır; ortalama adım boyu korunur (tempo kaymaz).
            const auto swingOffset = (stepIndex % 2) != 0 ? samplesPerStep * (double) swing / 3.0
                                                          : -samplesPerStep * (double) swing / 3.0;

            samplesToNextStep += samplesPerStep + swingOffset;
        }

        samplesToNextStep -= 1.0;
    }
}
} // namespace phly::core
