#pragma once

#include <array>

#include <juce_audio_basics/juce_audio_basics.h>

namespace phly::core
{
//==============================================================================
/**
    Arpeggiator — PhlySynth v0.4.

    Nota akışını DÖNÜŞTÜRÜR: basılı tutulan notaları alır, seçilen desene ve
    tempoya göre tek tek çalar. Ses motoru hiç değişmez; arp yalnızca MIDI
    üretir (giriş tamponu -> çıkış tamponu), böylece poly/mono/unison/mod
    matrisi dahil her şey arp ile olduğu gibi çalışır.

    Zamanlama:
      - Host ÇALIYORSA adım ızgarası `ppqPosition`dan türetilir; yani arp
        projenin gridine kilitlidir (döngüde, başa sarmada kaymaz).
      - Host durmuşsa iç sayaçla serbest çalar (canlı çalım / standalone).
      - Swing: çift sıradaki adımlar adım boyunun en fazla 1/3'ü kadar geciktirilir.

    Nota tutma:
      - Tuş bırakılınca nota listeden düşer; HOLD açıkken son akor, yeni bir
        tuşa basılana kadar çalmaya devam eder.
      - Tüm tuşlar bırakılınca (HOLD kapalı) desen başa döner: bir sonraki
        akor her zaman ilk adımdan başlar.

    Ses iş parçacığında çalışır: bellek ayırmaz, kilit kullanmaz.
*/
class Arpeggiator
{
public:
    //==========================================================================
    static constexpr int maxHeldNotes = 16;
    static constexpr int numDivisions = 9;

    /** Step sequencer: sabit 16 adım (arayüz 2 x 8 çizer). */
    static constexpr int maxSeqSteps = 16;
    static constexpr int seqMinSemitone = -24;
    static constexpr int seqMaxSemitone = 24;

    /** Piano roll geçmişi: son çalınan adımlar (arayüz göstergesi). */
    static constexpr int uiHistorySize = 64;

    /** Desen sırası — parametre seçenekleriyle birebir aynı. */
    enum class Mode : int { up = 0, down, upDown, downUp, random, asPlayed, count };

    /** Adım uzunluğu (çeyrek nota cinsinden); seçenek sırasıyla aynı. */
    static const char* divisionName (int index) noexcept;
    static double divisionInQuarters (int index) noexcept;

    /** Arayüzün gösterdiği seçenek listeleri (tek doğruluk kaynağı). */
    static juce::StringArray getModeChoices();
    static juce::StringArray getDivisionChoices();

    //==========================================================================
    struct Settings
    {
        bool on = false;
        int mode = 0;         // Mode
        int division = 6;     // varsayılan 1/16
        int octaves = 1;      // 1..4
        float gate = 0.5f;    // 0.05 .. 1.0 (adım boyunun oranı)
        float swing = 0.0f;   // 0 .. 1
        bool hold = false;

        // Step sequencer (v0.7): açıkken arp DESENİNİN YERİNE geçer. Tutulan
        // en alçak nota kök kabul edilir; her adım yarım ton cinsinden köke
        // eklenir. Kapalı adım susar (adım süresi yine ilerler).
        bool sequencerOn = false;
        int sequencerLength = maxSeqSteps;
        std::array<int, maxSeqSteps> sequencerNotes {};
        std::array<bool, maxSeqSteps> sequencerGates = []
        {
            std::array<bool, maxSeqSteps> gates {};
            gates.fill (true);
            return gates;
        }();

        double bpm = 120.0;
        double ppqAtBlockStart = 0.0;
        bool transportPlaying = false;
    };

    //==========================================================================
    Arpeggiator() noexcept;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;

    /** Girişteki MIDI'yi arp çıkışına çevirir (nota dışı mesajlar aynen geçer). */
    void process (const juce::MidiBuffer& input, juce::MidiBuffer& output,
                  int numSamples, const Settings& settings);

    //--- Arayüz göstergesi (yarış zararsız) -----------------------------------
    /** Desendeki toplam adım sayısı (tutulan nota x oktav); 0 = çalmıyor. */
    int getNumSteps() const noexcept { return uiNumSteps.load (std::memory_order_relaxed); }

    /** Şu an çalan adımın sırası; desen boşsa -1. */
    int getCurrentStep() const noexcept { return uiCurrentStep.load (std::memory_order_relaxed); }

    /** Piano roll: halka tampondaki nota (slot 0..uiHistorySize-1); -1 = boş. */
    int getPlayedNoteAt (int slot) const noexcept
    {
        return uiHistory[(size_t) juce::jlimit (0, uiHistorySize - 1, slot)]
            .load (std::memory_order_relaxed);
    }

    /** Piano roll: bir sonraki yazma konumu (en yeni nota bir önceki slotta). */
    int getPlayedNoteWritePos() const noexcept
    {
        return uiWritePos.load (std::memory_order_relaxed);
    }

private:
    //==========================================================================
    /** Desendeki `step` numaralı adımın notası; desen boşsa -1. */
    int noteForStep (int step, const Settings& settings) noexcept;

    void addHeldNote (int note, float velocity) noexcept;
    void removeHeldNote (int note) noexcept;
    void stopActiveNote (juce::MidiBuffer& output, int sample);

    //==========================================================================
    double sampleRate = 44100.0;

    // Basılı tutulan notalar: ÇALMA SIRASI (as played) korunur; up/down
    // desenleri sıralı bir görünüm üzerinden okur.
    std::array<int, maxHeldNotes> heldNotes {};
    std::array<float, maxHeldNotes> heldVelocities {};
    std::array<int, maxHeldNotes> sortedNotes {};
    int numHeld = 0;

    int keysDownCount = 0;      // fiziksel olarak basılı tuş sayısı (HOLD için)
    float lastVelocity = 0.8f;  // son basılan tuşun hızı: adımlar bunu kullanır
    int stepIndex = 0;          // desendeki sıra
    double samplesToNextStep = 0.0;
    int activeNote = -1;        // arp'ın çaldığı nota (çıkışta açık)
    double samplesToGateOff = 0.0;
    bool gatePending = false;
    bool wasOn = false;         // arp açık/kapalı geçişini yakalamak için
    bool needsGridSync = true;  // ilk adım host ızgarasına hizalansın

    juce::Random random;

    std::atomic<int> uiNumSteps { 0 };
    std::atomic<int> uiCurrentStep { -1 };

    // Piano roll geçmişi: ses iş parçacığı yazar, arayüz okur.
    std::array<std::atomic<int>, uiHistorySize> uiHistory {};
    std::atomic<int> uiWritePos { 0 };
};
} // namespace phly::core
