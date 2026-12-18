#pragma once

#include <aether/platform/Platform.h>

namespace aether
{

class SdlPlatform final : public IPlatform
{
public:
    SdlPlatform() = default;
    ~SdlPlatform() override;
    SdlPlatform(const SdlPlatform&) = delete;
    SdlPlatform& operator=(const SdlPlatform&) = delete;

    bool Initialize(const PlatformDesc& desc) override;
    void Shutdown() override;
    std::string_view GetBackendName() const override { return "SDL3"; }
    std::unique_ptr<IWindow> OpenWindow(const WindowDesc& desc) override;
    void PollEvents(std::vector<Event>& out) override;
    void WaitForEvents(u32 timeoutMs) override;
    void ShowFileDialog(const FileDialogDesc& desc, FileDialogCallback callback) override;
    bool OpenPath(const std::filesystem::path& path) override;

private:
    bool m_initialized = false;
};

} // namespace aether
