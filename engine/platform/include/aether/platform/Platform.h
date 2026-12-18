#pragma once

#include <aether/platform/Event.h>
#include <aether/platform/Window.h>

#include <memory>
#include <string_view>
#include <vector>

namespace aether
{

struct PlatformDesc
{
    std::string_view appName = "AetherEngine";
    std::string_view appVersion = "0.1.0";
    std::string_view appIdentifier = "com.aetherengine.app";
};

// The OS abstraction. Everything above this layer talks to windows and the event loop only through
// IPlatform and IWindow, so another backend (or another OS) can be added without touching engine code.
// The only backend today is SDL3, which the input system will also use in milestone 7.
// All IPlatform calls must come from the main thread.
class IPlatform
{
public:
    virtual ~IPlatform() = default;

    virtual bool Initialize(const PlatformDesc& desc) = 0;
    virtual void Shutdown() = 0;

    virtual std::string_view GetBackendName() const = 0;

    // Returns nullptr and logs an error on failure.
    virtual std::unique_ptr<IWindow> OpenWindow(const WindowDesc& desc) = 0;

    // Appends pending events to `out` (clear it yourself; reuse it between frames to avoid allocations).
    virtual void PollEvents(std::vector<Event>& out) = 0;

    // Blocks until an event arrives or the timeout passes. Used to idle while minimized.
    virtual void WaitForEvents(u32 timeoutMs) = 0;
};

std::unique_ptr<IPlatform> CreatePlatform();

} // namespace aether
