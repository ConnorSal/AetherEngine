#pragma once

#include <aether/platform/Window.h>

struct SDL_Window;

namespace aether
{

class SdlWindow final : public IWindow
{
public:
    explicit SdlWindow(SDL_Window* window);
    ~SdlWindow() override;
    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;

    WindowId GetId() const override;
    Extent2D GetSize() const override;
    Extent2D GetPixelSize() const override;
    f32 GetDisplayScale() const override;
    bool IsMinimized() const override;
    bool HasFocus() const override;
    void SetTitle(std::string_view title) override;
    void* GetNativeHandle() const override;

    SDL_Window* GetSdlWindow() const { return m_window; }

private:
    SDL_Window* m_window = nullptr;
};

} // namespace aether
