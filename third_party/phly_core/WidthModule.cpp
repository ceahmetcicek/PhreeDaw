#include "WidthModule.h"

namespace phly::core
{
namespace
{
    inline void applyWidthSample (float& left, float& right, float width, float swapMix)
    {
        const auto mid  = (left + right) * 0.5f;
        const auto side = (left - right) * 0.5f * width;

        const auto normalLeft  = mid + side;
        const auto normalRight = mid - side;

        if (swapMix <= 0.0f)
        {
            left  = normalLeft;
            right = normalRight;
        }
        else if (swapMix >= 1.0f)
        {
            left  = normalRight;
            right = normalLeft;
        }
        else
        {
            left  = normalLeft  + (normalRight - normalLeft) * swapMix;
            right = normalRight + (normalLeft  - normalRight) * swapMix;
        }
    }
}

//==============================================================================
const ModuleType& WidthModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "width";
        result.displayName = "Width";

        ParamDescriptor widthParam;
        widthParam.id           = "width";
        widthParam.name         = "Width";
        widthParam.kind         = ParamKind::Knob;
        widthParam.range        = { 0.0f, 200.0f, 1.0f };
        widthParam.defaultValue = 100.0f;
        widthParam.textFromValue = [] (float value)
        {
            return juce::String (juce::roundToInt (value)) + "%";
        };
        widthParam.valueFromText = [] (const juce::String& text)
        {
            return juce::jlimit (0.0f, 200.0f, text.getFloatValue());
        };
        widthParam.displayValueFromValue = [] (float value)
        {
            return juce::String (juce::roundToInt (value));
        };
        widthParam.displayUnitFromValue = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (widthParam));

        ParamDescriptor monoParam;
        monoParam.id           = "mono";
        monoParam.name         = "Mono";
        monoParam.kind         = ParamKind::Toggle;
        monoParam.defaultValue = 0.0f;
        result.params.push_back (std::move (monoParam));

        ParamDescriptor swapParam;
        swapParam.id           = "swap";
        swapParam.name         = "Swap";
        swapParam.kind         = ParamKind::Toggle;
        swapParam.defaultValue = 0.0f;
        result.params.push_back (std::move (swapParam));

        return result;
    }();

    return type;
}

//==============================================================================
WidthModule::WidthModule()
    : Module (getStaticType())
{
}

void WidthModule::prepare (double sampleRate, int)
{
    widthSmoother.reset (sampleRate, 0.02);
    widthSmoother.setCurrentAndTargetValue (getParam (mono) > 0.5f ? 0.0f
                                                                  : getParam (width) * 0.01f);

    swapSmoother.reset (sampleRate, 0.02);
    swapSmoother.setCurrentAndTargetValue (getParam (swap) > 0.5f ? 1.0f : 0.0f);

    cachedTargetWidth = -9999.0f;
    cachedTargetSwap = -9999.0f;
}

void WidthModule::reset()
{
    widthSmoother.setCurrentAndTargetValue (widthSmoother.getTargetValue());
    swapSmoother.setCurrentAndTargetValue (swapSmoother.getTargetValue());

    cachedTargetWidth = -9999.0f;
    cachedTargetSwap = -9999.0f;
}

void WidthModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    const auto monoOn      = getParam (mono) > 0.5f;
    const auto targetWidth = monoOn ? 0.0f : getParam (width) * 0.01f;
    const auto targetSwap  = getParam (swap) > 0.5f ? 1.0f : 0.0f;

    if (targetWidth != cachedTargetWidth)
    {
        cachedTargetWidth = targetWidth;
        widthSmoother.setTargetValue (targetWidth);
    }

    if (targetSwap != cachedTargetSwap)
    {
        cachedTargetSwap = targetSwap;
        swapSmoother.setTargetValue (targetSwap);
    }

    if (numChannels < 2)
        return;

    auto* left  = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    if (widthSmoother.isSmoothing() || swapSmoother.isSmoothing())
    {
        for (int i = 0; i < numSamples; ++i)
            applyWidthSample (left[i], right[i], widthSmoother.getNextValue(), swapSmoother.getNextValue());
    }
    else
    {
        const auto widthValue = widthSmoother.getCurrentValue();
        const auto swapMix    = swapSmoother.getCurrentValue();

        if (swapMix <= 0.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const auto l = left[i];
                const auto r = right[i];
                const auto mid  = (l + r) * 0.5f;
                const auto side = (l - r) * 0.5f * widthValue;
                left[i]  = mid + side;
                right[i] = mid - side;
            }
        }
        else if (swapMix >= 1.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const auto l = left[i];
                const auto r = right[i];
                const auto mid  = (l + r) * 0.5f;
                const auto side = (l - r) * 0.5f * widthValue;
                left[i]  = mid - side;
                right[i] = mid + side;
            }
        }
        else
        {
            for (int i = 0; i < numSamples; ++i)
                applyWidthSample (left[i], right[i], widthValue, swapMix);
        }
    }
}
} // namespace phly::core
