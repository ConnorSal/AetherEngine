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
