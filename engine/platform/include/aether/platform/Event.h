#pragma once

#include <aether/core/Types.h>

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
};

// Platform events. Input events (keyboard, mouse, gamepad) arrive in milestone 7 through the input system.
struct Event
{
    EventType type = EventType::Quit;
    WindowId window = kInvalidWindowId;
    u32 width = 0;
    u32 height = 0;
};

} // namespace aether
