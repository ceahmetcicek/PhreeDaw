#pragma once

#include <phree/engine/AudioNode.h>
#include <phree/model/Project.h>

#include <functional>
#include <memory>

namespace phree::m3
{

/**
    Message thread, once per enabled channel-strip device during build()
    (ADR 0082). Returns the device node, or null to leave that slot out of the
    path (an unknown or failed device never silences the track). The engine
    owns the returned node and puts it after the insert chain and before the
    fader.
*/
using StripFactory =
    std::function<std::unique_ptr<engine::AudioNode> (const model::Track&, model::StripSlot)>;

} // namespace phree::m3
