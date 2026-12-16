#pragma once

#include <phree/model/Commands.h>
#include <phree/model/Pattern.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    Sample'dan MIDI'ye (ADR 0088): bir audio clip'in işaretli onset'lerini
    nota başlangıçlarına çevirir ve bunları yeni bir MIDI track'ine yazar.

    İki fonksiyon da saf tutulur (JUCE yok), böylece pencere açmadan test
    edilebilirler. Ses thread'ine, SPSC kuyruklarına ve render yoluna
    dokunmazlar; model yazımı tek bir CommandGroup'tan geçer.
*/

/**
    Content-sample işaretlerini nota başlangıçlarına çevirir.

    - Yalnız [contentOffset, contentOffset + contentLength) içindeki
      işaretler sayılır.
    - beat = (onset - contentOffset) * tempo / (60 * sampleRate)
    - beat >= lengthBeats olanlar düşer.
    - pitch sabit `pitch`, gate = min(0.25 beat, 0.9 * sonraki onset'e
      uzaklık), en az 0.05 beat; velocity `velocity`.
    - Sonuç kanonik sırada (model::sortNotes) ve maxPatternNotes sınırında.

    Geçersiz sampleRate/tempo/lengthBeats veya boş içerik boş liste verir.
    Aynı örnekteki iki işaret ayrı onset sayılır; sıralama sonucu belirler.
*/
[[nodiscard]] std::vector<model::Note> notesFromOnsets (
    const std::vector<std::int64_t>& onsets,
    std::int64_t contentOffset, std::int64_t contentLength,
    double sampleRate, double tempo, double lengthBeats,
    int pitch = 60, float velocity = 0.9f);

/**
    Bir audio clip'ten yeni bir MIDI track + pattern + clip kuran tek komut.

    AddTrack + AddPattern + AddClip tek CommandGroup ("SampleToMidi") içinde
    toplanır: tek undo, tek redo. Yeni track normal türdedir ve adı
    `trackName`den tekilleştirilir. Yeni id'ler projeden gelir
    (nextPatternId / nextClipId); track id'si makeAddTrack ile aynı kuraldan
    hesaplanır (mevcut track'lerde max (id + 1), taban 1).

    Pattern uzunluğu patternFromNotes ile tam barlara yuvarlanır. Clip,
    audio clip'in görünen aralığına oturur: `start` ve `length` aynı,
    `offset` 0. Böylece pattern'in 0. beat'i audio clip'in
    görünen başlangıcına denk gelir.

    `instrumentKey` boşsa yeni track sessizdir; komut yine kurulur. Boş nota
    listesi, ses olmayan clip veya track sınırı komut üretmez (nullptr).
*/
[[nodiscard]] std::unique_ptr<model::Command> makeSampleToMidiCommand (
    const model::Project&, model::ClipId audioClip,
    const std::vector<model::Note>& notes,
    const std::string& instrumentKey, const std::string& trackName);

} // namespace phree::m3
