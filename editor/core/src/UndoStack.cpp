#include <aether/core/Assert.h>
#include <aether/editor/UndoStack.h>

namespace aether::editor
{

UndoStack::UndoStack(usize maxCommands)
    : m_maxCommands(maxCommands > 0 ? maxCommands : 1)
{
}

void UndoStack::Execute(Scene& scene, std::unique_ptr<ICommand> command)
{
    AE_ASSERT(command != nullptr);
    command->Do(scene);
    Record(std::move(command));
}

void UndoStack::Push(std::unique_ptr<ICommand> command)
{
    AE_ASSERT(command != nullptr);
    Record(std::move(command));
}

void UndoStack::Record(std::unique_ptr<ICommand> command)
{
    // Drop the redo steps. If the saved state was among them, it can no longer be reached.
    if (m_savedPosition != kNever && m_savedPosition > m_position)
    {
        m_savedPosition = kNever;
    }
    m_commands.resize(m_position);

    // Merging changes the state of the last step, so the saved state can't sit on it any more.
    if (m_canMerge && m_position > 0 && m_savedPosition != m_position &&
        m_commands[m_position - 1]->MergeWith(*command))
    {
        return;
    }

    m_commands.push_back(std::move(command));
    ++m_position;
    m_canMerge = true;

    if (m_commands.size() > m_maxCommands)
    {
        m_commands.erase(m_commands.begin());
        --m_position;
        if (m_savedPosition != kNever)
        {
            m_savedPosition = m_savedPosition == 0 ? kNever : m_savedPosition - 1;
        }
    }
}

std::string_view UndoStack::GetUndoName() const
{
    return CanUndo() ? m_commands[m_position - 1]->GetName() : std::string_view();
}

std::string_view UndoStack::GetRedoName() const
{
    return CanRedo() ? m_commands[m_position]->GetName() : std::string_view();
}

bool UndoStack::Undo(Scene& scene)
{
    if (!CanUndo())
    {
        return false;
    }
    --m_position;
    m_commands[m_position]->Undo(scene);
    m_canMerge = false;
    return true;
}

bool UndoStack::Redo(Scene& scene)
{
    if (!CanRedo())
    {
        return false;
    }
    m_commands[m_position]->Do(scene);
    ++m_position;
    m_canMerge = false;
    return true;
}

void UndoStack::MarkSaved()
{
    m_savedPosition = m_position;
    m_canMerge = false;
}

bool UndoStack::IsDirty() const
{
    return m_savedPosition != m_position;
}

void UndoStack::Clear()
{
    m_commands.clear();
    m_position = 0;
    m_savedPosition = 0;
    m_canMerge = false;
}

} // namespace aether::editor
