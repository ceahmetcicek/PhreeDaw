#pragma once

#include <string>

namespace phree::m3
{

/**
    What an undo step did, in the words someone using the app would use: the
    undo stack keeps command class names ("SetPlacement"), which are for the code.
    A name with no entry is split into lower-case words ("SomeNewCommand" becomes
    "some new command"), so a new command can read plainly before it gets one.
*/
[[nodiscard]] std::string editDisplayName (const std::string& commandName);

} // namespace phree::m3
