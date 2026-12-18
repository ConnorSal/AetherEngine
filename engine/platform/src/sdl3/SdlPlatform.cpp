#include "SdlPlatform.h"

#include <aether/core/Log.h>

#include "SdlWindow.h"
#include <SDL3/SDL.h>

#include <cctype>
#include <filesystem>
#include <memory>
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

Key TranslateScancode(SDL_Scancode code)
{
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
    {
        return static_cast<Key>(static_cast<int>(Key::A) + (code - SDL_SCANCODE_A));
    }
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
    {
        return static_cast<Key>(static_cast<int>(Key::Num1) + (code - SDL_SCANCODE_1));
    }
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12)
    {
        return static_cast<Key>(static_cast<int>(Key::F1) + (code - SDL_SCANCODE_F1));
    }
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9)
    {
        return static_cast<Key>(static_cast<int>(Key::Keypad1) + (code - SDL_SCANCODE_KP_1));
    }
    switch (code)
    {
    case SDL_SCANCODE_0:
        return Key::Num0;
    case SDL_SCANCODE_ESCAPE:
        return Key::Escape;
    case SDL_SCANCODE_RETURN:
        return Key::Enter;
    case SDL_SCANCODE_TAB:
        return Key::Tab;
    case SDL_SCANCODE_BACKSPACE:
        return Key::Backspace;
    case SDL_SCANCODE_SPACE:
        return Key::Space;
    case SDL_SCANCODE_INSERT:
        return Key::Insert;
    case SDL_SCANCODE_DELETE:
        return Key::Delete;
    case SDL_SCANCODE_HOME:
        return Key::Home;
    case SDL_SCANCODE_END:
        return Key::End;
    case SDL_SCANCODE_PAGEUP:
        return Key::PageUp;
    case SDL_SCANCODE_PAGEDOWN:
        return Key::PageDown;
    case SDL_SCANCODE_LEFT:
        return Key::Left;
    case SDL_SCANCODE_RIGHT:
        return Key::Right;
    case SDL_SCANCODE_UP:
        return Key::Up;
    case SDL_SCANCODE_DOWN:
        return Key::Down;
    case SDL_SCANCODE_MINUS:
        return Key::Minus;
    case SDL_SCANCODE_EQUALS:
        return Key::Equals;
    case SDL_SCANCODE_LEFTBRACKET:
        return Key::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET:
        return Key::RightBracket;
    case SDL_SCANCODE_BACKSLASH:
        return Key::Backslash;
    case SDL_SCANCODE_SEMICOLON:
        return Key::Semicolon;
    case SDL_SCANCODE_APOSTROPHE:
        return Key::Apostrophe;
    case SDL_SCANCODE_GRAVE:
        return Key::Grave;
    case SDL_SCANCODE_COMMA:
        return Key::Comma;
    case SDL_SCANCODE_PERIOD:
        return Key::Period;
    case SDL_SCANCODE_SLASH:
        return Key::Slash;
    case SDL_SCANCODE_CAPSLOCK:
        return Key::CapsLock;
    case SDL_SCANCODE_SCROLLLOCK:
        return Key::ScrollLock;
    case SDL_SCANCODE_NUMLOCKCLEAR:
        return Key::NumLock;
    case SDL_SCANCODE_PRINTSCREEN:
        return Key::PrintScreen;
    case SDL_SCANCODE_PAUSE:
        return Key::Pause;
    case SDL_SCANCODE_APPLICATION:
        return Key::Menu;
    case SDL_SCANCODE_KP_0:
        return Key::Keypad0;
    case SDL_SCANCODE_KP_PERIOD:
        return Key::KeypadDecimal;
    case SDL_SCANCODE_KP_DIVIDE:
        return Key::KeypadDivide;
    case SDL_SCANCODE_KP_MULTIPLY:
        return Key::KeypadMultiply;
    case SDL_SCANCODE_KP_MINUS:
        return Key::KeypadMinus;
    case SDL_SCANCODE_KP_PLUS:
        return Key::KeypadPlus;
    case SDL_SCANCODE_KP_ENTER:
        return Key::KeypadEnter;
    case SDL_SCANCODE_KP_EQUALS:
        return Key::KeypadEquals;
    case SDL_SCANCODE_LSHIFT:
        return Key::LeftShift;
    case SDL_SCANCODE_RSHIFT:
        return Key::RightShift;
    case SDL_SCANCODE_LCTRL:
        return Key::LeftCtrl;
    case SDL_SCANCODE_RCTRL:
        return Key::RightCtrl;
    case SDL_SCANCODE_LALT:
        return Key::LeftAlt;
    case SDL_SCANCODE_RALT:
        return Key::RightAlt;
    case SDL_SCANCODE_LGUI:
        return Key::LeftSuper;
    case SDL_SCANCODE_RGUI:
        return Key::RightSuper;
    default:
        return Key::Unknown;
    }
}

KeyModifiers TranslateModifiers(SDL_Keymod mod)
{
    KeyModifiers result = KeyModifiers::None;
    if (mod & SDL_KMOD_SHIFT)
    {
        result = result | KeyModifiers::Shift;
    }
    if (mod & SDL_KMOD_CTRL)
    {
        result = result | KeyModifiers::Ctrl;
    }
    if (mod & SDL_KMOD_ALT)
    {
        result = result | KeyModifiers::Alt;
    }
    if (mod & SDL_KMOD_GUI)
    {
        result = result | KeyModifiers::Super;
    }
    return result;
}

MouseButton TranslateButton(Uint8 button)
{
    switch (button)
    {
    case SDL_BUTTON_LEFT:
        return MouseButton::Left;
    case SDL_BUTTON_RIGHT:
        return MouseButton::Right;
    case SDL_BUTTON_MIDDLE:
        return MouseButton::Middle;
    case SDL_BUTTON_X1:
        return MouseButton::X1;
    case SDL_BUTTON_X2:
        return MouseButton::X2;
    default:
        return MouseButton::None;
    }
}

// SDL reports mouse positions in window coordinates; the engine uses drawable pixels.
f32 PixelDensity(SDL_WindowID windowId)
{
    SDL_Window* window = SDL_GetWindowFromID(windowId);
    const float density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return density > 0.0f ? density : 1.0f;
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
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        out.type = EventType::WindowMouseLeft;
        break;

    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        out.type = sdl.type == SDL_EVENT_KEY_DOWN ? EventType::KeyDown : EventType::KeyUp;
        out.window = sdl.key.windowID;
        out.key = TranslateScancode(sdl.key.scancode);
        out.modifiers = TranslateModifiers(sdl.key.mod);
        out.repeat = sdl.key.repeat;
        return true;
    case SDL_EVENT_TEXT_INPUT:
    {
        out.type = EventType::TextInput;
        out.window = sdl.text.windowID;
        const char* text = sdl.text.text ? sdl.text.text : "";
        usize length = 0;
        while (text[length] != '\0' && length + 1 < Event::kMaxTextBytes)
        {
            out.text[length] = text[length];
            ++length;
        }
        out.text[length] = '\0';
        return true;
    }
    case SDL_EVENT_MOUSE_MOTION:
    {
        out.type = EventType::MouseMoved;
        out.window = sdl.motion.windowID;
        const f32 density = PixelDensity(sdl.motion.windowID);
        out.x = sdl.motion.x * density;
        out.y = sdl.motion.y * density;
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        out.type = sdl.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? EventType::MouseDown : EventType::MouseUp;
        out.window = sdl.button.windowID;
        const f32 density = PixelDensity(sdl.button.windowID);
        out.x = sdl.button.x * density;
        out.y = sdl.button.y * density;
        out.button = TranslateButton(sdl.button.button);
        out.clicks = sdl.button.clicks;
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
    {
        out.type = EventType::MouseWheel;
        out.window = sdl.wheel.windowID;
        const f32 flip = sdl.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        out.x = sdl.wheel.x * flip;
        out.y = sdl.wheel.y * flip;
        return true;
    }
    default:
        return false;
    }
    out.window = sdl.window.windowID;
    return true;
}

// Owns everything an SDL file dialog reads until its callback runs.
struct FileDialogRequest
{
    std::vector<std::string> names;
    std::vector<std::string> patterns;
    std::vector<SDL_DialogFileFilter> filters;
    std::string defaultLocation;
    FileDialogCallback callback;
};

void SDLCALL OnFileDialogDone(void* userdata, const char* const* files, int /*filter*/)
{
    std::unique_ptr<FileDialogRequest> request(static_cast<FileDialogRequest*>(userdata));
    if (!files)
    {
        AE_LOG_ERROR(kLogCategory, "The file dialog failed: {}", SDL_GetError());
        request->callback(std::nullopt);
        return;
    }
    if (!files[0])
    {
        request->callback(std::nullopt); // cancelled
        return;
    }
    request->callback(std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(files[0]))));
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

void SdlPlatform::ShowFileDialog(const FileDialogDesc& desc, FileDialogCallback callback)
{
    auto request = std::make_unique<FileDialogRequest>();
    request->callback = std::move(callback);
    request->names.reserve(desc.filters.size());
    request->patterns.reserve(desc.filters.size());
    for (const FileDialogFilter& filter : desc.filters)
    {
        request->names.push_back(filter.name);
        request->patterns.push_back(filter.pattern);
    }
    for (usize i = 0; i < desc.filters.size(); ++i)
    {
        request->filters.push_back({request->names[i].c_str(), request->patterns[i].c_str()});
    }
    const std::u8string location = desc.defaultLocation.u8string();
    request->defaultLocation.assign(location.begin(), location.end());

    SDL_Window* parent = desc.parent ? static_cast<SdlWindow*>(desc.parent)->GetSdlWindow() : nullptr;
    const SDL_DialogFileFilter* filters = request->filters.empty() ? nullptr : request->filters.data();
    const int filterCount = static_cast<int>(request->filters.size());
    const char* defaultLocation =
        request->defaultLocation.empty() ? nullptr : request->defaultLocation.c_str();

    // SDL owns the request until the callback runs, which deletes it.
    FileDialogRequest* userdata = request.release();
    if (desc.kind == FileDialogKind::Save)
    {
        SDL_ShowSaveFileDialog(&OnFileDialogDone, userdata, parent, filters, filterCount, defaultLocation);
    }
    else if (desc.kind == FileDialogKind::Folder)
    {
        SDL_ShowOpenFolderDialog(&OnFileDialogDone, userdata, parent, defaultLocation, false);
    }
    else
    {
        SDL_ShowOpenFileDialog(&OnFileDialogDone, userdata, parent, filters, filterCount, defaultLocation,
                               false);
    }
}

bool SdlPlatform::OpenPath(const std::filesystem::path& path)
{
    // A file:// URL with '/' separators and percent-encoded bytes outside the safe set.
    const std::u8string utf8 = std::filesystem::absolute(path).generic_u8string();
    std::string url = "file:///";
    for (const char8_t c8 : utf8)
    {
        const auto c = static_cast<unsigned char>(c8);
        if (std::isalnum(c) || c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~')
        {
            url += static_cast<char>(c);
        }
        else
        {
            static constexpr char kHex[] = "0123456789ABCDEF";
            url += '%';
            url += kHex[c >> 4];
            url += kHex[c & 0xF];
        }
    }
    if (url.starts_with("file:////"))
    {
        url.erase(7, 1); // POSIX paths already start with '/'
    }
    if (!SDL_OpenURL(url.c_str()))
    {
        AE_LOG_WARN(kLogCategory, "Could not open {}: {}", url, SDL_GetError());
        return false;
    }
    return true;
}

std::unique_ptr<IPlatform> CreatePlatform()
{
    return std::make_unique<SdlPlatform>();
}

} // namespace aether
