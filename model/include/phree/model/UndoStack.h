#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace phree::model
{

class Project;
using TrackId = std::uint64_t;

/**
    A reversible model mutation. This is the only way the model changes
    (AGENTS.md rule 6): the UI builds a Command and hands it to
    UndoStack::execute().

    Threading: message-thread only. Commands may allocate; they never run on
    the audio thread.

    Contract:
      - apply() mutates the project and must record whatever revert() needs
        to restore the exact prior state (byte-identical, not "close enough").
      - revert() is only called after a successful apply().
      - A command may legitimately fail to apply (e.g. AddClip would overlap
        an existing clip). In that case succeeded() returns false, the
        project is untouched, and the UndoStack discards the command.
*/
class Command
{
public:
    virtual ~Command() = default;

    virtual void apply (Project&) = 0;
    virtual void revert (Project&) = 0;

    /// True if the most recent apply() actually mutated the project.
    [[nodiscard]] virtual bool succeeded() const noexcept { return true; }

    /// Short type name for diagnostics ("AddClip", ...).
    [[nodiscard]] virtual std::string name() const { return "command"; }
};

/**
    Linear undo/redo history over a Project.

    - execute() applies a command, pushes it on the undo stack and clears the
      redo stack. A command that fails to apply is discarded: it is not
      pushed, and the redo stack is left alone.
    - undo() reverts the most recent applied command and moves it to the redo
      stack; redo() re-applies it. Both restore byte-identical model state
      (verified in tests via serialise()).
    - depth() counts undoable commands, redoDepth() counts redoable ones.

    Unbounded history by design for v0.1 (message thread, one entry per user
    action). A cap is a UI-policy decision, not a model one.

    Threading: message-thread only.
*/
class UndoStack
{
public:
    void execute (std::unique_ptr<Command> command, Project& project);

    /// Apply a command without recording it and without clearing redo.
    ///
    /// For document state that is captured rather than edited by the user:
    /// today the hosted plugin's patch, pulled out of the live instance when
    /// the project is written. It still goes through a Command (AGENTS.md
    /// rule 6) but must not become an undo step, otherwise CTRL+Z after a
    /// save would undo the snapshot instead of the user's last edit.
    void executeTransient (std::unique_ptr<Command> command, Project& project);
    [[nodiscard]] bool undo (Project& project);
    [[nodiscard]] bool redo (Project& project);

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;

    /// Type name of the command undo()/redo() would apply, or an empty string
    /// when that stack is empty. UI feedback only; it never mutates anything.
    [[nodiscard]] std::string undoName() const;
    [[nodiscard]] std::string redoName() const;

    [[nodiscard]] std::size_t depth() const noexcept;
    [[nodiscard]] std::size_t redoDepth() const noexcept;

    /// Called with the command's name when execute() refuses a command
    /// because it would change a frozen track's clips, notes or devices
    /// (ADR 0125). A refused command is reverted and not pushed, like one
    /// that failed to apply. executeTransient() refuses silently.
    std::function<void (const std::string&)> onFrozenEdit;

private:
    std::vector<std::unique_ptr<Command>> undo_;
    std::vector<std::unique_ptr<Command>> redo_;
};

/// True when `track` stands for the same render in both projects (ADR 0125):
/// the same clips, notes, instrument, MIDI effects, devices and device lanes.
/// Name, mixer, routing, CC bindings, volume/pan lanes and the freeze itself
/// are ignored. False when either project lacks the track.
[[nodiscard]] bool sameFrozenContent (const Project& a, const Project& b, TrackId track);

} // namespace phree::model
