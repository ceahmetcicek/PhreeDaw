#include "RecordingInput.h"

namespace phree::m3
{

InputPair pickTakeInput (const float* const* inputs, int numInputs, int mode) noexcept
{
    if (inputs == nullptr || numInputs <= 0)
        return {};

    const float* first = inputs[0];
    const float* second = numInputs > 1 ? inputs[1] : nullptr;

    // A device may open only its second channel; a mono take then uses it.
    if (first == nullptr && second != nullptr)
        first = second;

    if (first == nullptr)
        return {};

    if (second == nullptr)
        second = first;

    switch ((TakeInput) mode)
    {
        case TakeInput::input1: return { first, first };
        case TakeInput::input2: return { second, second };
        case TakeInput::stereo: break;
    }

    return { first, second };
}

} // namespace phree::m3
