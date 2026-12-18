#pragma once

#include <aether/core/Types.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace aether
{
class Scene;
} // namespace aether

namespace aether::editor
{

// One undoable change to a scene. Commands name game objects by their stable EntityId, never by Entity
// handle, so they keep working after the objects they touch were destroyed and recreated by other undo steps.
class ICommand
{
public:
    virtual ~ICommand() = default;

    // Shown in the Edit menu: "Undo Rename".
    virtual std::string_view GetName() const = 0;
    virtual void Do(Scene& scene) = 0;
    virtual void Undo(Scene& scene) = 0;

    // Folds `next`, which was just done, into this command (several nudges of one value become one step).
    // Return false to keep them separate.
    virtual bool MergeWith(const ICommand& /*next*/) { return false; }

    // Identifies the command's class without RTTI: the address of a static owned by the class. MergeWith
    // implementations compare it before casting.
    virtual const void* GetClassTag() const { return nullptr; }
};

// The editor's undo history for one scene.
class UndoStack
{
public:
    explicit UndoStack(usize maxCommands = 500);

    // Does the command and records it. Clears the redo steps.
    void Execute(Scene& scene, std::unique_ptr<ICommand> command);
    // Records a command whose change has already been applied (the Inspector edits values in place while a
    // slider is dragged, then records the whole drag as one step). Clears the redo steps.
    void Push(std::unique_ptr<ICommand> command);

    bool CanUndo() const { return m_position > 0; }
    bool CanRedo() const { return m_position < m_commands.size(); }
    std::string_view GetUndoName() const;
    std::string_view GetRedoName() const;
    bool Undo(Scene& scene);
    bool Redo(Scene& scene);

    // Saved-state tracking: the scene is dirty when the history is not where it was at the last MarkSaved().
    void MarkSaved();
    bool IsDirty() const;

    void Clear();
    usize GetUndoCount() const { return m_position; }
    usize GetRedoCount() const { return m_commands.size() - m_position; }

    // Stops the next Push/Execute from merging into the previous command (call between separate edits).
    void BreakMerge() { m_canMerge = false; }

private:
    void Record(std::unique_ptr<ICommand> command);

    std::vector<std::unique_ptr<ICommand>> m_commands;
    usize m_position = 0; // commands before it are done, the rest can be redone
    usize m_maxCommands;
    // Position of the saved state; kNever when the saved state was dropped from the history.
    static constexpr usize kNever = ~usize(0);
    usize m_savedPosition = 0;
    bool m_canMerge = false;
};

} // namespace aether::editor
