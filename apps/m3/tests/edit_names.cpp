#include "EditNames.h"
#include "Test.h"

#include <phree/model/Commands.h>

#include <cctype>
#include <string>

using namespace phree;
using namespace phree::m3;

PHREE_TEST (edit_names_read_as_words_not_as_class_names)
{
    REQUIRE_EQ (editDisplayName ("SetPlacement"), std::string ("move or trim clip"));
    REQUIRE_EQ (editDisplayName ("SetPattern"), std::string ("edit notes"));
    REQUIRE_EQ (editDisplayName ("RecordMidi"), std::string ("record MIDI"));
}

PHREE_TEST (an_edit_with_no_name_of_its_own_still_reads_as_words)
{
    REQUIRE_EQ (editDisplayName ("SomeNewCommand"), std::string ("some new command"));
    REQUIRE_EQ (editDisplayName ("Denoise"), std::string ("denoise"));
    REQUIRE_EQ (editDisplayName (""), std::string (""));
}

// What a real command reports reaches the mapping: renaming a command would
// otherwise fall through to the split words without anyone noticing.
PHREE_TEST (real_command_names_have_a_written_name)
{
    const model::RemoveClip remove (1);
    REQUIRE_EQ (editDisplayName (remove.name()), std::string ("delete clip"));

    const model::SetTempo tempo (120.0);
    REQUIRE_EQ (editDisplayName (tempo.name()), std::string ("tempo"));

    const model::SetTrackGain gain (1, 0.0);
    REQUIRE_EQ (editDisplayName (gain.name()), std::string ("track volume"));
}
