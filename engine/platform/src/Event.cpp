#include <aether/platform/Event.h>

#include <array>

namespace aether
{

std::string_view ToString(Key key)
{
    // clang-format off
    static constexpr std::array<std::string_view, static_cast<usize>(Key::Count)> kNames = {
        "Unknown",
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U",
        "V", "W", "X", "Y", "Z",
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
        "Escape", "Enter", "Tab", "Backspace", "Space", "Insert", "Delete", "Home", "End", "PageUp", "PageDown",
        "Left", "Right", "Up", "Down",
        "Minus", "Equals", "LeftBracket", "RightBracket", "Backslash", "Semicolon", "Apostrophe", "Grave",
        "Comma", "Period", "Slash",
        "CapsLock", "ScrollLock", "NumLock", "PrintScreen", "Pause", "Menu",
        "Keypad0", "Keypad1", "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7", "Keypad8",
        "Keypad9",
        "KeypadDecimal", "KeypadDivide", "KeypadMultiply", "KeypadMinus", "KeypadPlus", "KeypadEnter",
        "KeypadEquals",
        "LeftShift", "RightShift", "LeftCtrl", "RightCtrl", "LeftAlt", "RightAlt", "LeftSuper", "RightSuper",
    };
    // clang-format on
    const usize index = static_cast<usize>(key);
    return index < kNames.size() ? kNames[index] : std::string_view("Unknown");
}

} // namespace aether
