#include <phree/model/UndoStack.h>

#include <phree/model/Project.h>

namespace phree::model
{

void UndoStack::execute (std::unique_ptr<Command> command, Project& project)
{
    if (command == nullptr)
        return;

    command->apply (project);

    if (! command->succeeded())
        return; // invariant rejected it: project untouched, history untouched

    undo_.push_back (std::move (command));
    redo_.clear();
}

void UndoStack::executeTransient (std::unique_ptr<Command> command, Project& project)
{
    if (command == nullptr)
        return;

    command->apply (project);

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
