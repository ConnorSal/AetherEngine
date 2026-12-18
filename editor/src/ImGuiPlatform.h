#pragma once

#include <aether/platform/Event.h>
#include <aether/platform/Window.h>

namespace aether::editor
{

// Dear ImGui's platform backend: feeds the engine's window events (keyboard, mouse, text, focus) to ImGui
// and applies what ImGui asks for (mouse cursor, text input, mouse capture). ImGui works in the window's
// pixels, the same units the events use.
class ImGuiPlatform
{
public:
    // Call with the ImGui context current.
    void Initialize(IWindow& window);
    void Shutdown();

    void ProcessEvent(const Event& event);
    // Before ImGui::NewFrame().
    void NewFrame(f64 deltaSeconds);

private:
    IWindow* m_window = nullptr;
    MouseCursor m_lastCursor = MouseCursor::Arrow;
};

} // namespace aether::editor
