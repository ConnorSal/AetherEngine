#pragma once

#include <aether/platform/Event.h>
#include <aether/platform/Window.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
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

struct FileDialogFilter
{
    std::string name;    // "Scene files"
    std::string pattern; // extensions without dots, separated by ';': "scene" or "png;jpg"
};

enum class FileDialogKind : u8
{
    Open,
    Save,
    Folder, // pick a folder (filters are ignored)
};

struct FileDialogDesc
{
    FileDialogKind kind = FileDialogKind::Open;
    IWindow* parent = nullptr; // the dialog is modal for this window
    std::vector<FileDialogFilter> filters;
    std::filesystem::path defaultLocation; // folder, or file name for Save dialogs (may be empty)
};

// Called once with the chosen file, or std::nullopt when the dialog was cancelled or failed. It may be
// called on another thread, and before ShowFileDialog returns.
using FileDialogCallback = std::function<void(std::optional<std::filesystem::path> path)>;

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

    // Shows the OS file dialog without blocking. See FileDialogCallback for where the answer arrives.
    virtual void ShowFileDialog(const FileDialogDesc& desc, FileDialogCallback callback) = 0;

    // Opens a file or folder with the OS (a folder opens in Explorer). False if that failed.
    virtual bool OpenPath(const std::filesystem::path& path) = 0;
};

std::unique_ptr<IPlatform> CreatePlatform();

} // namespace aether
