#include "ImGuiPlatform.h"

#include <imgui.h>

#include <cfloat>

namespace aether::editor
{
namespace
{

ImGuiKey ToImGuiKey(Key key)
{
    if (key >= Key::A && key <= Key::Z)
    {
        return static_cast<ImGuiKey>(ImGuiKey_A + (static_cast<int>(key) - static_cast<int>(Key::A)));
    }
    if (key >= Key::Num0 && key <= Key::Num9)
    {
        return static_cast<ImGuiKey>(ImGuiKey_0 + (static_cast<int>(key) - static_cast<int>(Key::Num0)));
    }
    if (key >= Key::F1 && key <= Key::F12)
    {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + (static_cast<int>(key) - static_cast<int>(Key::F1)));
    }
    if (key >= Key::Keypad0 && key <= Key::Keypad9)
    {
        return static_cast<ImGuiKey>(ImGuiKey_Keypad0 +
                                     (static_cast<int>(key) - static_cast<int>(Key::Keypad0)));
    }
    switch (key)
    {
    case Key::Escape:
        return ImGuiKey_Escape;
    case Key::Enter:
        return ImGuiKey_Enter;
    case Key::Tab:
        return ImGuiKey_Tab;
    case Key::Backspace:
        return ImGuiKey_Backspace;
    case Key::Space:
        return ImGuiKey_Space;
    case Key::Insert:
        return ImGuiKey_Insert;
    case Key::Delete:
        return ImGuiKey_Delete;
    case Key::Home:
        return ImGuiKey_Home;
    case Key::End:
        return ImGuiKey_End;
    case Key::PageUp:
        return ImGuiKey_PageUp;
    case Key::PageDown:
        return ImGuiKey_PageDown;
    case Key::Left:
        return ImGuiKey_LeftArrow;
    case Key::Right:
        return ImGuiKey_RightArrow;
    case Key::Up:
        return ImGuiKey_UpArrow;
    case Key::Down:
        return ImGuiKey_DownArrow;
    case Key::Minus:
        return ImGuiKey_Minus;
    case Key::Equals:
        return ImGuiKey_Equal;
    case Key::LeftBracket:
        return ImGuiKey_LeftBracket;
    case Key::RightBracket:
        return ImGuiKey_RightBracket;
    case Key::Backslash:
        return ImGuiKey_Backslash;
    case Key::Semicolon:
        return ImGuiKey_Semicolon;
    case Key::Apostrophe:
        return ImGuiKey_Apostrophe;
    case Key::Grave:
        return ImGuiKey_GraveAccent;
    case Key::Comma:
        return ImGuiKey_Comma;
    case Key::Period:
        return ImGuiKey_Period;
    case Key::Slash:
        return ImGuiKey_Slash;
    case Key::CapsLock:
        return ImGuiKey_CapsLock;
    case Key::ScrollLock:
        return ImGuiKey_ScrollLock;
    case Key::NumLock:
        return ImGuiKey_NumLock;
    case Key::PrintScreen:
        return ImGuiKey_PrintScreen;
    case Key::Pause:
        return ImGuiKey_Pause;
    case Key::Menu:
        return ImGuiKey_Menu;
    case Key::KeypadDecimal:
        return ImGuiKey_KeypadDecimal;
    case Key::KeypadDivide:
        return ImGuiKey_KeypadDivide;
    case Key::KeypadMultiply:
        return ImGuiKey_KeypadMultiply;
    case Key::KeypadMinus:
        return ImGuiKey_KeypadSubtract;
    case Key::KeypadPlus:
        return ImGuiKey_KeypadAdd;
    case Key::KeypadEnter:
        return ImGuiKey_KeypadEnter;
    case Key::KeypadEquals:
        return ImGuiKey_KeypadEqual;
    case Key::LeftShift:
        return ImGuiKey_LeftShift;
    case Key::RightShift:
        return ImGuiKey_RightShift;
    case Key::LeftCtrl:
        return ImGuiKey_LeftCtrl;
    case Key::RightCtrl:
        return ImGuiKey_RightCtrl;
    case Key::LeftAlt:
        return ImGuiKey_LeftAlt;
    case Key::RightAlt:
        return ImGuiKey_RightAlt;
    case Key::LeftSuper:
        return ImGuiKey_LeftSuper;
    case Key::RightSuper:
        return ImGuiKey_RightSuper;
    default:
        return ImGuiKey_None;
    }
}

int ToImGuiButton(MouseButton button)
{
    switch (button)
    {
    case MouseButton::Left:
        return ImGuiMouseButton_Left;
    case MouseButton::Right:
        return ImGuiMouseButton_Right;
    case MouseButton::Middle:
        return ImGuiMouseButton_Middle;
    case MouseButton::X1:
        return 3;
    case MouseButton::X2:
        return 4;
    default:
        return -1;
    }
}

MouseCursor ToCursor(ImGuiMouseCursor cursor)
{
    switch (cursor)
    {
    case ImGuiMouseCursor_None:
        return MouseCursor::Hidden;
    case ImGuiMouseCursor_TextInput:
        return MouseCursor::TextInput;
    case ImGuiMouseCursor_ResizeAll:
        return MouseCursor::ResizeAll;
    case ImGuiMouseCursor_ResizeNS:
        return MouseCursor::ResizeNS;
    case ImGuiMouseCursor_ResizeEW:
        return MouseCursor::ResizeEW;
    case ImGuiMouseCursor_ResizeNESW:
        return MouseCursor::ResizeNESW;
    case ImGuiMouseCursor_ResizeNWSE:
        return MouseCursor::ResizeNWSE;
    case ImGuiMouseCursor_Hand:
        return MouseCursor::Hand;
    case ImGuiMouseCursor_NotAllowed:
        return MouseCursor::NotAllowed;
    default:
        return MouseCursor::Arrow;
    }
}

} // namespace

void ImGuiPlatform::Initialize(IWindow& window)
{
    m_window = &window;
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "AetherEngine Platform";
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
}

void ImGuiPlatform::Shutdown()
{
    if (ImGui::GetCurrentContext())
    {
        ImGuiIO& io = ImGui::GetIO();
        io.BackendPlatformName = nullptr;
        io.BackendFlags &= ~ImGuiBackendFlags_HasMouseCursors;
    }
    if (m_window)
    {
        m_window->SetTextInputActive(false);
        m_window->SetMouseCapture(false);
        m_window->SetCursor(MouseCursor::Arrow);
    }
    m_window = nullptr;
}

void ImGuiPlatform::ProcessEvent(const Event& event)
{
    ImGuiIO& io = ImGui::GetIO();
    switch (event.type)
    {
    case EventType::KeyDown:
    case EventType::KeyUp:
    {
        const bool down = event.type == EventType::KeyDown;
        io.AddKeyEvent(ImGuiMod_Ctrl, HasModifier(event.modifiers, KeyModifiers::Ctrl));
        io.AddKeyEvent(ImGuiMod_Shift, HasModifier(event.modifiers, KeyModifiers::Shift));
        io.AddKeyEvent(ImGuiMod_Alt, HasModifier(event.modifiers, KeyModifiers::Alt));
        io.AddKeyEvent(ImGuiMod_Super, HasModifier(event.modifiers, KeyModifiers::Super));
        const ImGuiKey key = ToImGuiKey(event.key);
        if (key != ImGuiKey_None)
        {
            io.AddKeyEvent(key, down);
        }
        break;
    }
    case EventType::TextInput:
        io.AddInputCharactersUTF8(event.text);
        break;
    case EventType::MouseMoved:
        io.AddMousePosEvent(event.x, event.y);
        break;
    case EventType::MouseDown:
    case EventType::MouseUp:
    {
        const int button = ToImGuiButton(event.button);
        if (button >= 0)
        {
            io.AddMousePosEvent(event.x, event.y);
            io.AddMouseButtonEvent(button, event.type == EventType::MouseDown);
        }
        break;
    }
    case EventType::MouseWheel:
        io.AddMouseWheelEvent(-event.x, event.y); // ImGui scrolls left for positive x
        break;
    case EventType::WindowMouseLeft:
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;
    case EventType::WindowFocusGained:
        io.AddFocusEvent(true);
        break;
    case EventType::WindowFocusLost:
        io.AddFocusEvent(false);
        break;
    default:
        break;
    }
}

void ImGuiPlatform::NewFrame(f64 deltaSeconds)
{
    ImGuiIO& io = ImGui::GetIO();
    const Extent2D size = m_window->GetPixelSize();
    io.DisplaySize = ImVec2(static_cast<f32>(size.width), static_cast<f32>(size.height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.DeltaTime = deltaSeconds > 0.0 ? static_cast<f32>(deltaSeconds) : 1.0f / 60.0f;

    m_window->SetTextInputActive(io.WantTextInput);
    m_window->SetMouseCapture(ImGui::IsAnyMouseDown());

    if ((io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) == 0)
    {
        const MouseCursor cursor =
            io.MouseDrawCursor ? MouseCursor::Hidden : ToCursor(ImGui::GetMouseCursor());
        if (cursor != m_lastCursor)
        {
            m_window->SetCursor(cursor);
            m_lastCursor = cursor;
        }
    }
}

} // namespace aether::editor
