#include <aether/platform/Event.h>

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string_view operands through operator<<
#include <set>
#include <string>

using namespace aether;

TEST_SUITE("Event")
{
    TEST_CASE("Every key has its own name")
    {
        std::set<std::string> names;
        for (u16 i = 0; i < static_cast<u16>(Key::Count); ++i)
        {
            const std::string_view name = ToString(static_cast<Key>(i));
            CHECK_FALSE(name.empty());
            names.emplace(name);
        }
        CHECK(names.size() == static_cast<usize>(Key::Count));
        CHECK(ToString(Key::A) == "A");
        CHECK(ToString(Key::Num7) == "7");
        CHECK(ToString(Key::F12) == "F12");
        CHECK(ToString(Key::Escape) == "Escape");
        CHECK(ToString(Key::RightSuper) == "RightSuper");
        CHECK(ToString(Key::Count) == "Unknown");
    }

    TEST_CASE("Key modifiers combine")
    {
        const KeyModifiers mods = KeyModifiers::Ctrl | KeyModifiers::Shift;
        CHECK(HasModifier(mods, KeyModifiers::Ctrl));
        CHECK(HasModifier(mods, KeyModifiers::Shift));
        CHECK_FALSE(HasModifier(mods, KeyModifiers::Alt));
    }
}
