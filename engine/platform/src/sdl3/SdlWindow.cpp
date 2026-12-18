#include "SdlWindow.h"

#include <SDL3/SDL.h>

#include <string>

namespace aether
{

SdlWindow::SdlWindow(SDL_Window* window)
    : m_window(window)
{
}

SdlWindow::~SdlWindow()
{
    for (SDL_Cursor*& cursor : m_cursors)
    {
        if (cursor)
        {
            SDL_DestroyCursor(cursor);
            cursor = nullptr;
        }
    }
    if (m_mouseCaptured)
    {
        SDL_CaptureMouse(false);
    }
    if (m_window)
    {
        SDL_DestroyWindow(m_window);
    }
}

WindowId SdlWindow::GetId() const
{
    return SDL_GetWindowID(m_window);
}

Extent2D SdlWindow::GetSize() const
{
    int w = 0, h = 0;
    SDL_GetWindowSize(m_window, &w, &h);
    return {static_cast<u32>(w), static_cast<u32>(h)};
}

Extent2D SdlWindow::GetPixelSize() const
{
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    return {static_cast<u32>(w), static_cast<u32>(h)};
}

f32 SdlWindow::GetDisplayScale() const
{
    const float scale = SDL_GetWindowDisplayScale(m_window);
    return scale > 0.0f ? scale : 1.0f;
}

bool SdlWindow::IsMinimized() const
{
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0;
}

bool SdlWindow::HasFocus() const
{
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

void SdlWindow::SetTitle(std::string_view title)
{
    const std::string terminated(title);
    SDL_SetWindowTitle(m_window, terminated.c_str());
}

void SdlWindow::SetTextInputActive(bool active)
{
    if (active == m_textInput)
    {
        return;
    }
    m_textInput = active;
    if (active)
    {
        SDL_StartTextInput(m_window);
    }
    else
    {
        SDL_StopTextInput(m_window);
    }
}

void SdlWindow::SetCursor(MouseCursor cursor)
{
    if (cursor == m_cursor)
    {
        return;
    }
    m_cursor = cursor;
    if (cursor == MouseCursor::Hidden)
    {
        SDL_HideCursor();
        return;
    }
    SDL_SystemCursor system = SDL_SYSTEM_CURSOR_DEFAULT;
    switch (cursor)
    {
    case MouseCursor::TextInput:
        system = SDL_SYSTEM_CURSOR_TEXT;
        break;
    case MouseCursor::ResizeAll:
        system = SDL_SYSTEM_CURSOR_MOVE;
        break;
    case MouseCursor::ResizeNS:
        system = SDL_SYSTEM_CURSOR_NS_RESIZE;
        break;
    case MouseCursor::ResizeEW:
        system = SDL_SYSTEM_CURSOR_EW_RESIZE;
        break;
    case MouseCursor::ResizeNESW:
        system = SDL_SYSTEM_CURSOR_NESW_RESIZE;
        break;
    case MouseCursor::ResizeNWSE:
        system = SDL_SYSTEM_CURSOR_NWSE_RESIZE;
        break;
    case MouseCursor::Hand:
        system = SDL_SYSTEM_CURSOR_POINTER;
        break;
    case MouseCursor::NotAllowed:
        system = SDL_SYSTEM_CURSOR_NOT_ALLOWED;
        break;
    default:
        break;
    }
    SDL_Cursor*& slot = m_cursors[static_cast<int>(cursor)];
    if (!slot)
    {
        slot = SDL_CreateSystemCursor(system);
    }
    SDL_SetCursor(slot);
    SDL_ShowCursor();
}

void SdlWindow::SetMouseCapture(bool captured)
{
    if (captured != m_mouseCaptured)
    {
        m_mouseCaptured = captured;
        SDL_CaptureMouse(captured);
    }
}

void* SdlWindow::GetNativeHandle() const
{
#if defined(SDL_PLATFORM_WINDOWS)
    return SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
                                  nullptr);
#else
    return nullptr;
#endif
}

} // namespace aether
