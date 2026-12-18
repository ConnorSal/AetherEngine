#pragma once

#include <aether/core/Types.h>
#include <aether/platform/Event.h>

#include <string>
#include <string_view>

namespace aether
{

struct Extent2D
{
    u32 width = 0;
    u32 height = 0;

    friend constexpr bool operator==(Extent2D, Extent2D) = default;
};

// Mouse cursor shapes (IWindow::SetCursor).
enum class MouseCursor : u8
{
    Arrow,
    TextInput,
    ResizeAll,
    ResizeNS,
    ResizeEW,
    ResizeNESW,
    ResizeNWSE,
    Hand,
    NotAllowed,
    Hidden,
};

struct WindowDesc
{
    std::string title = "AetherEngine";
    u32 width = 1280;
    u32 height = 720;
    bool resizable = true;
    bool maximized = false;
    bool highDpi = true;
};

class IWindow
{
public:
    virtual ~IWindow() = default;

    virtual WindowId GetId() const = 0;

    // Size in logical (DPI-independent) units.
    virtual Extent2D GetSize() const = 0;
    // Size of the drawable area in pixels. Use this for swap chains.
    virtual Extent2D GetPixelSize() const = 0;
    virtual f32 GetDisplayScale() const = 0;

    virtual bool IsMinimized() const = 0;
    virtual bool HasFocus() const = 0;

    virtual void SetTitle(std::string_view title) = 0;

    // While text input is on, typed characters arrive as EventType::TextInput (with the OS input method for
    // languages that need one). Turn it on while a text field has focus.
    virtual void SetTextInputActive(bool active) = 0;
    virtual void SetCursor(MouseCursor cursor) = 0;
    // While captured, the window keeps receiving mouse events when the mouse leaves it (dragging).
    virtual void SetMouseCapture(bool captured) = 0;

    // HWND on Windows, for creating a DX12 swap chain. nullptr where there is no native handle.
    virtual void* GetNativeHandle() const = 0;
};

} // namespace aether
