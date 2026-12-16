#include <phree/model/Pattern.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace phree::model
{

bool isValid (const Note& note) noexcept
{
    return std::isfinite (note.beat) && note.beat >= 0.0
        && std::isfinite (note.length) && note.length > 0.0
        && note.pitch >= 0 && note.pitch <= 127
        && std::isfinite (note.velocity) && note.velocity > 0.0f
        && note.velocity <= 1.0f;
}

bool isValid (const Pattern& pattern) noexcept
{
    if (pattern.id == 0
        || ! std::isfinite (pattern.lengthBeats)
        || ! (pattern.lengthBeats > 0.0)
        || pattern.lengthBeats > maxPatternBeats
        || pattern.notes.size() > maxPatternNotes)
        return false;

    return std::all_of (pattern.notes.begin(), pattern.notes.end(),
                        [&] (const Note& note)
                        {
                            return isValid (note) && note.beat < pattern.lengthBeats;
                        });
}

void sortNotes (std::vector<Note>& notes)
{
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
    {
        return std::tie (a.beat, a.pitch, a.length, a.velocity)
             < std::tie (b.beat, b.pitch, b.length, b.velocity);
    });
}

} // namespace phree::model
