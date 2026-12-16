#pragma once

namespace phree::m3
{

/**
    Which device channels one take records (ADR 0075).

        input1 = 0   input 1, mono, copied to both sides
        input2 = 1   input 2, mono, copied to both sides
        stereo = 2   inputs 1+2 as they arrive

    The device only reports the channels it opened, so a mode that names a
    channel the device does not have falls back to the one it does. A take is
    therefore never garbage: it is either the requested input or the available
    one, and silence when the device has no inputs at all.
*/
enum class TakeInput : int
{
    input1 = 0,
    input2 = 1,
    stereo = 2
};

struct InputPair
{
    const float* left = nullptr;
    const float* right = nullptr;
};

/// Audio thread. `inputs` is the callback's own channel array; the returned
/// pointers are only valid for that callback, nothing is copied.
InputPair pickTakeInput (const float* const* inputs, int numInputs, int mode) noexcept;

} // namespace phree::m3
