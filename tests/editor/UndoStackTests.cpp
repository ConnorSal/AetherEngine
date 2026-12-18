#include <aether/editor/UndoStack.h>
#include <aether/scene/Scene.h>

#include <doctest/doctest.h>

#include <memory>
#include <ostream> // doctest prints std::string_view operands through operator<<
#include <string>

using namespace aether;
using namespace aether::editor;

namespace
{

// Adds `amount` to a counter; merges with other adds when both allow it.
class AddCommand final : public ICommand
{
public:
    AddCommand(int& counter, int amount, bool mergeable = false)
        : m_counter(counter)
        , m_amount(amount)
        , m_mergeable(mergeable)
    {
    }
    std::string_view GetName() const override { return "Add"; }
    void Do(Scene&) override { m_counter += m_amount; }
    void Undo(Scene&) override { m_counter -= m_amount; }
    const void* GetClassTag() const override { return &kTag; }
    bool MergeWith(const ICommand& next) override
    {
        if (!m_mergeable || next.GetClassTag() != &kTag)
        {
            return false;
        }
        const auto& other = static_cast<const AddCommand&>(next);
        if (!other.m_mergeable)
        {
            return false;
        }
        m_amount += other.m_amount;
        return true;
    }

private:
    static constexpr char kTag = 0;
    int& m_counter;
    int m_amount;
    bool m_mergeable;
};

} // namespace

TEST_SUITE("Editor")
{
    TEST_CASE("Undo and redo walk the history")
    {
        Scene scene;
        UndoStack undo;
        int counter = 0;
        CHECK_FALSE(undo.CanUndo());
        CHECK_FALSE(undo.Undo(scene));

        undo.Execute(scene, std::make_unique<AddCommand>(counter, 1));
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 10));
        CHECK(counter == 11);
        CHECK(undo.GetUndoName() == "Add");
        CHECK(undo.GetUndoCount() == 2);

        CHECK(undo.Undo(scene));
        CHECK(counter == 1);
        CHECK(undo.CanRedo());
        CHECK(undo.Redo(scene));
        CHECK(counter == 11);
        CHECK_FALSE(undo.Redo(scene));

        // A new command drops the redo steps.
        undo.Undo(scene);
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 100));
        CHECK(counter == 101);
        CHECK_FALSE(undo.CanRedo());
        undo.Undo(scene);
        undo.Undo(scene);
        CHECK(counter == 0);
    }

    TEST_CASE("Push records a change that was already made")
    {
        Scene scene;
        UndoStack undo;
        int counter = 5; // as if a command adding 5 had already run
        undo.Push(std::make_unique<AddCommand>(counter, 5));
        CHECK(counter == 5);
        undo.Undo(scene);
        CHECK(counter == 0);
        undo.Redo(scene);
        CHECK(counter == 5);
    }

    TEST_CASE("Mergeable commands fold into one step until the merge is broken")
    {
        Scene scene;
        UndoStack undo;
        int counter = 0;
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 1, true));
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 2, true));
        CHECK(undo.GetUndoCount() == 1);
        undo.BreakMerge();
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 4, true));
        CHECK(undo.GetUndoCount() == 2);
        undo.Undo(scene);
        CHECK(counter == 3);
        undo.Undo(scene);
        CHECK(counter == 0);
    }

    TEST_CASE("The scene is dirty when the history moves away from the saved point")
    {
        Scene scene;
        UndoStack undo;
        int counter = 0;
        CHECK_FALSE(undo.IsDirty());
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 1, true));
        CHECK(undo.IsDirty());
        undo.MarkSaved();
        CHECK_FALSE(undo.IsDirty());

        // Merging into the saved step would change the saved state, so it starts a new step instead.
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 1, true));
        CHECK(undo.GetUndoCount() == 2);
        CHECK(undo.IsDirty());
        undo.Undo(scene);
        CHECK_FALSE(undo.IsDirty());
        undo.Undo(scene);
        CHECK(undo.IsDirty());

        // Once the saved step is dropped from the redo list it can't be reached again.
        undo.Execute(scene, std::make_unique<AddCommand>(counter, 7));
        CHECK(undo.IsDirty());
        undo.Undo(scene);
        CHECK(undo.IsDirty());
    }

    TEST_CASE("The history keeps at most its limit")
    {
        Scene scene;
        UndoStack undo(3);
        int counter = 0;
        for (int i = 0; i < 5; ++i)
        {
            undo.Execute(scene, std::make_unique<AddCommand>(counter, 1));
        }
        CHECK(undo.GetUndoCount() == 3);
        while (undo.Undo(scene))
        {
        }
        CHECK(counter == 2);
        CHECK(undo.IsDirty()); // the saved (empty) state fell off the history
    }
}
