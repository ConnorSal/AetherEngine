#include "SdlPlatform.h"

#include <aether/core/Log.h>

#include "SdlWindow.h"
#include <SDL3/SDL.h>

#include <string>

namespace aether
{
namespace
{

constexpr std::string_view kLogCategory = "Platform";

void SDLCALL ForwardSdlLog(void*, int category, SDL_LogPriority priority, const char* message)
{
    LogLevel level = LogLevel::Info;
    switch (priority)
    {
    case SDL_LOG_PRIORITY_VERBOSE:
    case SDL_LOG_PRIORITY_TRACE:
        level = LogLevel::Trace;
        break;
    case SDL_LOG_PRIORITY_DEBUG:
        level = LogLevel::Debug;
        break;
    case SDL_LOG_PRIORITY_WARN:
        level = LogLevel::Warn;
        break;
    case SDL_LOG_PRIORITY_ERROR:
        level = LogLevel::Error;
        break;
    case SDL_LOG_PRIORITY_CRITICAL:
        level = LogLevel::Fatal;
        break;
    default:
        break;
    }
    AE_LOG(level, "SDL", "{} (category {})", message ? message : "", category);
}

bool TranslateEvent(const SDL_Event& sdl, Event& out)
{
    out = {};
    switch (sdl.type)
    {
    case SDL_EVENT_QUIT:
        out.type = EventType::Quit;
        return true;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        out.type = EventType::WindowCloseRequested;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        out.type = EventType::WindowResized;
        out.width = static_cast<u32>(sdl.window.data1);
        out.height = static_cast<u32>(sdl.window.data2);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        out.type = EventType::WindowPixelSizeChanged;
        out.width = static_cast<u32>(sdl.window.data1);
        out.height = static_cast<u32>(sdl.window.data2);
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
        out.type = EventType::WindowMinimized;
        break;
    case SDL_EVENT_WINDOW_RESTORED:
        out.type = EventType::WindowRestored;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        out.type = EventType::WindowFocusGained;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        out.type = EventType::WindowFocusLost;
        break;
    default:
        return false;
    }
    out.window = sdl.window.windowID;
    return true;
}

} // namespace

SdlPlatform::~SdlPlatform()
{
    Shutdown();
}

bool SdlPlatform::Initialize(const PlatformDesc& desc)
{
    if (m_initialized)
    {
        return true;
    }

    SDL_SetLogOutputFunction(&ForwardSdlLog, nullptr);

    const std::string name(desc.appName);
    const std::string version(desc.appVersion);
    const std::string identifier(desc.appIdentifier);
    SDL_SetAppMetadata(name.c_str(), version.c_str(), identifier.c_str());

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        AE_LOG_FATAL(kLogCategory, "SDL_Init failed: {}", SDL_GetError());
        return false;
    }

    m_initialized = true;
    const int version3 = SDL_GetVersion();
    AE_LOG_INFO(kLogCategory, "SDL {}.{}.{} initialized (video driver: {})", SDL_VERSIONNUM_MAJOR(version3),
                SDL_VERSIONNUM_MINOR(version3), SDL_VERSIONNUM_MICRO(version3),
                SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none");
    return true;
}

void SdlPlatform::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }
    SDL_Quit();
    m_initialized = false;
    AE_LOG_INFO(kLogCategory, "SDL shut down");
}

std::unique_ptr<IWindow> SdlPlatform::OpenWindow(const WindowDesc& desc)
{
    SDL_WindowFlags flags = 0;
    if (desc.resizable)
    {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (desc.maximized)
    {
        flags |= SDL_WINDOW_MAXIMIZED;
    }
    if (desc.highDpi)
    {
        flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    }

    SDL_Window* window = SDL_CreateWindow(desc.title.c_str(), static_cast<int>(desc.width),
                                          static_cast<int>(desc.height), flags);
    if (!window)
    {
        AE_LOG_ERROR(kLogCategory, "SDL_CreateWindow failed: {}", SDL_GetError());
        return nullptr;
    }

    auto result = std::make_unique<SdlWindow>(window);
    const Extent2D pixels = result->GetPixelSize();
    AE_LOG_INFO(kLogCategory, "Opened window '{}' ({}x{}, {}x{} pixels, scale {:.2f})", desc.title,
                desc.width, desc.height, pixels.width, pixels.height, result->GetDisplayScale());
    return result;
}

void SdlPlatform::PollEvents(std::vector<Event>& out)
{
    SDL_Event sdlEvent;
    while (SDL_PollEvent(&sdlEvent))
    {
        Event event;
        if (TranslateEvent(sdlEvent, event))
        {
            out.push_back(event);
        }
    }
}

void SdlPlatform::WaitForEvents(u32 timeoutMs)
{
    SDL_WaitEventTimeout(nullptr, static_cast<Sint32>(timeoutMs));
}

std::unique_ptr<IPlatform> CreatePlatform()
{
    return std::make_unique<SdlPlatform>();
}

} // namespace aether
