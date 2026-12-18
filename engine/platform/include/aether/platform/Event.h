#pragma once

#include <aether/core/Types.h>

#include <string_view>

namespace aether
{

using WindowId = u32;
inline constexpr WindowId kInvalidWindowId = 0;

enum class EventType : u8
{
    Quit,                   // the OS or user asked the application to quit
    WindowCloseRequested,   // the close button was pressed; the app decides what to do
    WindowResized,          // logical size changed (width, height)
    WindowPixelSizeChanged, // back buffer size changed (width, height): resize swap chains on this
    WindowMinimized,
    WindowRestored,
    WindowFocusGained,
    WindowFocusLost,
    WindowMouseLeft, // the mouse left the window

    // Raw keyboard and mouse input (milestone 4, for the editor). The input system of milestone 7 builds
    // named actions and rebinding on top of these.
    KeyDown,    // key, modifiers, repeat
    KeyUp,      // key, modifiers
    TextInput,  // text (UTF-8), while text input is on (IWindow::SetTextInputActive)
    MouseMoved, // x, y
    MouseDown,  // button, x, y, clicks
    MouseUp,    // button, x, y
    MouseWheel, // x, y: scroll amount (positive y scrolls up, positive x scrolls right)
};

enum class MouseButton : u8
{
    None,
    Left,
    Right,
    Middle,
    X1,
    X2,
};

// Keys by position on a US layout (scan codes), so WASD stays where it is on every keyboard layout.
// clang-format off
enum class Key : u16
{
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Escape, Enter, Tab, Backspace, Space, Insert, Delete, Home, End, PageUp, PageDown,
    Left, Right, Up, Down,
    Minus, Equals, LeftBracket, RightBracket, Backslash, Semicolon, Apostrophe, Grave, Comma, Period, Slash,
    CapsLock, ScrollLock, NumLock, PrintScreen, Pause, Menu,
    Keypad0, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6, Keypad7, Keypad8, Keypad9,
    KeypadDecimal, KeypadDivide, KeypadMultiply, KeypadMinus, KeypadPlus, KeypadEnter, KeypadEquals,
    LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt, LeftSuper, RightSuper,
    Count,
};
// clang-format on

std::string_view ToString(Key key);

enum class KeyModifiers : u8
{
    None = 0,
    Shift = 1u << 0,
    Ctrl = 1u << 1,
    Alt = 1u << 2,
    Super = 1u << 3,
};

constexpr KeyModifiers operator|(KeyModifiers a, KeyModifiers b)
{
    return static_cast<KeyModifiers>(static_cast<u8>(a) | static_cast<u8>(b));
}
constexpr bool HasModifier(KeyModifiers modifiers, KeyModifiers modifier)
{
    return (static_cast<u8>(modifiers) & static_cast<u8>(modifier)) != 0;
}

// Platform events. Mouse positions are in pixels of the window's drawable area (the size
// IWindow::GetPixelSize() reports), with the origin at the top-left corner.
struct Event
{
    static constexpr usize kMaxTextBytes = 32;

    EventType type = EventType::Quit;
    WindowId window = kInvalidWindowId;
    u32 width = 0;  // window size events
    u32 height = 0; // window size events

    f32 x = 0.0f; // mouse position, or the wheel's scroll amount
    f32 y = 0.0f;
    MouseButton button = MouseButton::None;
    u8 clicks = 0; // MouseDown: 1 for a single click, 2 for a double click, ...
    Key key = Key::Unknown;
    KeyModifiers modifiers = KeyModifiers::None;
    bool repeat = false; // KeyDown sent again because the key is held

    char text[kMaxTextBytes] = {}; // TextInput, zero-terminated UTF-8

    std::string_view Text() const { return std::string_view(text); }
};

} // namespace aether
