#include <phree/model/UndoStack.h>

#include <phree/model/Project.h>

#include <algorithm>

namespace phree::model
{

namespace
{

/// What a frozen track's file stands for (ADR 0125): everything the render
/// read, minus the parts that stay live (name, mixer, routing, CC bindings,
/// volume/pan lanes) and minus the freeze itself.
struct LockedTrack
{
    TrackId id = 0;
    TrackFreeze freeze;
    Track body;
    std::vector<Clip> clips;
    std::vector<Pattern> patterns;

    friend bool operator== (const LockedTrack&, const LockedTrack&) = default;
};

bool anyFrozen (const Project& project)
{
    return std::any_of (project.tracks().begin(), project.tracks().end(),
                        [] (const Track& t) { return t.freeze.has_value(); });
}

LockedTrack lockedTrack (const Project& project, const Track& track)
{
    LockedTrack locked;
    locked.id = track.id;
    locked.freeze = track.freeze.value_or (TrackFreeze {});
    locked.body = track;
    locked.body.name.clear();
    locked.body.gainDb = 0.0;
    locked.body.pan = 0.0;
    locked.body.mute = false;
    locked.body.solo = false;
    locked.body.output = 0;
    locked.body.sends.clear();
    locked.body.midiCCBindings.clear();
    locked.body.freeze.reset();
    std::erase_if (locked.body.automationLanes, [] (const AutomationLane& lane)
    {
        return lane.parameter == "volume" || lane.parameter == "pan";
    });

    for (const auto clipId : track.clipOrder)
        if (const Clip* clip = project.findClip (clipId))
        {
            locked.clips.push_back (*clip);

            if (clip->content.kind == ContentKind::Pattern)
                if (const Pattern* pattern = project.findPattern (clip->content.id))
                    locked.patterns.push_back (*pattern);
        }

    return locked;
}

std::vector<LockedTrack> lockedState (const Project& project)
{
    std::vector<LockedTrack> out;

    for (const auto& track : project.tracks())
        if (track.freeze.has_value())
            out.push_back (lockedTrack (project, track));

    return out;
}

/// True when the command just applied changed a track that was frozen before
/// it and is still frozen the same way. A track it removed or unfroze (or
/// froze anew) is free to change, and a sample-rate change rescales every
/// position consistently, freeze starts included (makeSampleRateChange).
bool changedFrozen (const std::vector<LockedTrack>& before, double rateBefore,
                    const Project& project)
{
    if (project.sampleRate() != rateBefore)
        return false;

    const auto after = lockedState (project);

    for (const auto& was : before)
    {
        const auto it = std::find_if (after.begin(), after.end(),
                                      [&was] (const LockedTrack& t) { return t.id == was.id; });

        if (it != after.end() && it->freeze == was.freeze && ! (*it == was))
            return true;
    }

    return false;
}

/// Applies `command`; false when it failed or was refused (and reverted).
bool applyGuarded (Command& command, Project& project, bool& refused)
{
    refused = false;
    const bool guarded = anyFrozen (project);
    const double rate = project.sampleRate();
    std::vector<LockedTrack> before;

    if (guarded)
        before = lockedState (project);

    command.apply (project);

    if (! command.succeeded())
        return false; // invariant rejected it: project untouched

    if (guarded && changedFrozen (before, rate, project))
    {
        command.revert (project);
        refused = true;
        return false;
    }

    return true;
}

} // namespace

bool sameFrozenContent (const Project& a, const Project& b, TrackId track)
{
    const Track* ta = a.findTrack (track);
    const Track* tb = b.findTrack (track);

    if (ta == nullptr || tb == nullptr)
        return false;

    auto la = lockedTrack (a, *ta);
    auto lb = lockedTrack (b, *tb);
    la.freeze = lb.freeze = TrackFreeze {};
    return la == lb;
}

void UndoStack::execute (std::unique_ptr<Command> command, Project& project)
{
    if (command == nullptr)
        return;

    bool refused = false;

    if (! applyGuarded (*command, project, refused))
    {
        // History untouched either way; a frozen-track refusal tells the UI.
        if (refused && onFrozenEdit)
            onFrozenEdit (command->name());

        return;
    }

    undo_.push_back (std::move (command));
    redo_.clear();
}

void UndoStack::executeTransient (std::unique_ptr<Command> command, Project& project)
{
    if (command == nullptr)
        return;

    bool refused = false;
    (void) applyGuarded (*command, project, refused);

    // Deliberately not pushed (and redo is left alone): this is captured
    // document state, not a user edit.
}

bool UndoStack::undo (Project& project)
{
    if (undo_.empty())
        return false;

    std::unique_ptr<Command> command = std::move (undo_.back());
    undo_.pop_back();

    // LIFO order plus "no mutators outside commands" means revert() is the
    // exact inverse of apply() and cannot fail here.
    command->revert (project);
    redo_.push_back (std::move (command));
    return true;
}

bool UndoStack::redo (Project& project)
{
    if (redo_.empty())
        return false;

    std::unique_ptr<Command> command = std::move (redo_.back());
    redo_.pop_back();

    command->apply (project);

    if (! command->succeeded())
    {
        // Unreachable while Project invariants hold; keep history honest if
        // they ever do not: nothing was mutated, so the command stays redoable.
        redo_.push_back (std::move (command));
        return false;
    }

    undo_.push_back (std::move (command));
    return true;
}

bool UndoStack::canUndo() const noexcept
{
    return ! undo_.empty();
}

bool UndoStack::canRedo() const noexcept
{
    return ! redo_.empty();
}

std::string UndoStack::undoName() const
{
    return undo_.empty() ? std::string {} : undo_.back()->name();
}

std::string UndoStack::redoName() const
{
    return redo_.empty() ? std::string {} : redo_.back()->name();
}

std::size_t UndoStack::depth() const noexcept
{
    return undo_.size();
}

std::size_t UndoStack::redoDepth() const noexcept
{
    return redo_.size();
}

} // namespace phree::model
