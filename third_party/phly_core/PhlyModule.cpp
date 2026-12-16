#include "PhlyModule.h"

#include <cmath>

#include "CompModule.h"
#include "MultibandModule.h"
#include "DelayModule.h"
#include "ReverbModule.h"
#include "ChorusModule.h"
#include "FlangerModule.h"
#include "GateModule.h"
#include "PhaserModule.h"
#include "CrushModule.h"
#include "DriveModule.h"
#include "LimiterModule.h"
#include "Eq3Module.h"
#include "Eq8Module.h"
#include "FilterModule.h"
#include "GainModule.h"
#include "WidthModule.h"
#include "TransientModule.h"
#include "DeEsserModule.h"
#include "TapeModule.h"
#include "PitchModule.h"
#include "ConvolveModule.h"
#include "MeterModule.h"

namespace phly::core
{
//==============================================================================
int ModuleType::indexOf (const juce::String& paramId) const
{
    for (int i = 0; i < static_cast<int> (params.size()); ++i)
        if (params[static_cast<size_t> (i)].id == paramId)
            return i;

    return -1;
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout (const ModuleType& type)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (const auto& param : type.params)
    {
        switch (param.kind)
        {
            case ParamKind::Toggle:
                layout.add (std::make_unique<juce::AudioParameterBool> (
                    juce::ParameterID { param.id, 1 },
                    param.name,
                    param.defaultValue > 0.5f));
                break;

            case ParamKind::Selector:
                layout.add (std::make_unique<juce::AudioParameterChoice> (
                    juce::ParameterID { param.id, 1 },
                    param.name,
                    param.choices,
                    juce::roundToInt (param.defaultValue)));
                break;

            case ParamKind::Knob:
            default:
            {
                auto attributes = juce::AudioParameterFloatAttributes();

                if (param.unitLabel.isNotEmpty())
                    attributes = attributes.withLabel (param.unitLabel);

                if (param.textFromValue != nullptr)
                    attributes = attributes.withStringFromValueFunction ([fn = param.textFromValue] (float value, int)
                                                                        { return fn (value); });

                if (param.valueFromText != nullptr)
                    attributes = attributes.withValueFromStringFunction (param.valueFromText);

                layout.add (std::make_unique<juce::AudioParameterFloat> (
                    juce::ParameterID { param.id, 1 },
                    param.name,
                    param.range,
                    param.defaultValue,
                    attributes));
                break;
            }
        }
    }

    return layout;
}

//==============================================================================
Module::Module (ModuleType typeToUse)
    : type (std::move (typeToUse)),
      paramValues (type.params.size()),
      modOffsets (type.params.size())
{
    // Başlangıç değerleri: tanımlardaki varsayılanlar (atomic'ler değer-init
    // edilir ama açıkça yazmak niyeti netleştirir).
    for (size_t i = 0; i < type.params.size(); ++i)
    {
        paramValues[i].store (type.params[i].defaultValue, std::memory_order_relaxed);
        modOffsets[i].store (0.0f, std::memory_order_relaxed);
    }
}

float Module::getParam (int index) const noexcept
{
    const auto i = static_cast<size_t> (index);
    const auto& descriptor = type.params[i];

    const float base = paramValues[i].load (std::memory_order_relaxed);
    const float offset = modOffsets[i].load (std::memory_order_relaxed);

    return juce::jlimit (descriptor.range.start, descriptor.range.end, base + offset);
}

float Module::getBaseParam (int index) const noexcept
{
    return paramValues[static_cast<size_t> (index)].load (std::memory_order_relaxed);
}

void Module::storeChanged (std::atomic<float>& slot, float value) noexcept
{
    // Every store is followed by its own bump, so a reader that sees the new
    // version (acquire) also sees the value.
    if (slot.load (std::memory_order_relaxed) != value)
    {
        slot.store (value, std::memory_order_relaxed);
        paramVersion.fetch_add (1, std::memory_order_release);
    }
}

void Module::setParam (int index, float value) noexcept
{
    const auto& descriptor = type.params[static_cast<size_t> (index)];

    storeChanged (paramValues[static_cast<size_t> (index)],
                  juce::jlimit (descriptor.range.start, descriptor.range.end, value));
}

void Module::setModulationOffsetNormalized (int index, float normalizedOffset) noexcept
{
    const auto& descriptor = type.params[static_cast<size_t> (index)];

    if (descriptor.kind != ParamKind::Knob || ! std::isfinite (normalizedOffset))
    {
        storeChanged (modOffsets[static_cast<size_t> (index)], 0.0f);
        return;
    }

    const float base = paramValues[static_cast<size_t> (index)].load (std::memory_order_relaxed);
    const float normalizedBase = descriptor.range.convertTo0to1 (base);
    const float normalizedEffective = juce::jlimit (0.0f, 1.0f,
                                                    normalizedBase + normalizedOffset);
    const float effective = descriptor.range.convertFrom0to1 (normalizedEffective);

    storeChanged (modOffsets[static_cast<size_t> (index)], effective - base);
}

void Module::clearModulationOffset (int index) noexcept
{
    if (index < 0 || index >= (int) modOffsets.size())
        return;

    storeChanged (modOffsets[(size_t) index], 0.0f);
}

void Module::clearModulationOffsets() noexcept
{
    for (auto& offset : modOffsets)
        storeChanged (offset, 0.0f);
}

//==============================================================================
const std::vector<ModuleType>& allModuleTypes()
{
    static const std::vector<ModuleType> types
    {
        GainModule::getStaticType(),
        WidthModule::getStaticType(),
        FilterModule::getStaticType(),
        Eq3Module::getStaticType(),
        Eq8Module::getStaticType(),
        CompModule::getStaticType(),
        MultibandModule::getStaticType(),
        DriveModule::getStaticType(),
        DelayModule::getStaticType(),
        ReverbModule::getStaticType(),
        LimiterModule::getStaticType(),
        CrushModule::getStaticType(),
        ChorusModule::getStaticType(),
        PhaserModule::getStaticType(),
        FlangerModule::getStaticType(),
        GateModule::getStaticType(),
        TransientModule::getStaticType(),
        DeEsserModule::getStaticType(),
        TapeModule::getStaticType(),
        PitchModule::getStaticType(),
        ConvolveModule::getStaticType(),
        MeterModule::getStaticType()
    };

    return types;
}

std::unique_ptr<Module> createModule (const juce::String& typeId)
{
    if (typeId == GainModule::getStaticType().typeId)
        return std::make_unique<GainModule>();

    if (typeId == WidthModule::getStaticType().typeId)
        return std::make_unique<WidthModule>();

    if (typeId == FilterModule::getStaticType().typeId)
        return std::make_unique<FilterModule>();

    if (typeId == CompModule::getStaticType().typeId)
        return std::make_unique<CompModule>();

    if (typeId == MultibandModule::getStaticType().typeId)
        return std::make_unique<MultibandModule>();

    if (typeId == Eq3Module::getStaticType().typeId)
        return std::make_unique<Eq3Module>();

    if (typeId == Eq8Module::getStaticType().typeId)
        return std::make_unique<Eq8Module>();

    if (typeId == DriveModule::getStaticType().typeId)
        return std::make_unique<DriveModule>();

    if (typeId == DelayModule::getStaticType().typeId)
        return std::make_unique<DelayModule>();

    if (typeId == ReverbModule::getStaticType().typeId)
        return std::make_unique<ReverbModule>();

    if (typeId == LimiterModule::getStaticType().typeId)
        return std::make_unique<LimiterModule>();

    if (typeId == CrushModule::getStaticType().typeId)
        return std::make_unique<CrushModule>();

    if (typeId == ChorusModule::getStaticType().typeId)
        return std::make_unique<ChorusModule>();

    if (typeId == PhaserModule::getStaticType().typeId)
        return std::make_unique<PhaserModule>();

    if (typeId == FlangerModule::getStaticType().typeId)
        return std::make_unique<FlangerModule>();

    if (typeId == GateModule::getStaticType().typeId)
        return std::make_unique<GateModule>();

    if (typeId == TransientModule::getStaticType().typeId)
        return std::make_unique<TransientModule>();

    if (typeId == DeEsserModule::getStaticType().typeId)
        return std::make_unique<DeEsserModule>();

    if (typeId == TapeModule::getStaticType().typeId)
        return std::make_unique<TapeModule>();

    if (typeId == PitchModule::getStaticType().typeId)
        return std::make_unique<PitchModule>();

    if (typeId == ConvolveModule::getStaticType().typeId)
        return std::make_unique<ConvolveModule>();

    if (typeId == MeterModule::getStaticType().typeId)
        return std::make_unique<MeterModule>();

    return nullptr;
}

const ModuleType* findModuleType (const juce::String& typeId)
{
    for (const auto& type : allModuleTypes())
        if (type.typeId == typeId)
            return &type;

    return nullptr;
}
} // namespace phly::core
