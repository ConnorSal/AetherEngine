#include "EditorApp.h"

#include <format>

namespace aether::editor
{

EditorApp::EditorApp(ApplicationDesc desc)
    : Application(std::move(desc))
{
}

bool EditorApp::OnInit()
{
    AE_LOG_INFO("Editor",
                "Editor shell ready. Panels (Hierarchy, Inspector, Scene view) come in milestone 4");
    return true;
}

void EditorApp::OnUpdate(f64 dt)
{
    // Show the frame rate in the title until the editor has a status bar.
    m_titleTimer += dt;
    ++m_framesSinceTitle;
    if (m_titleTimer >= 0.5)
    {
        const f64 fps = static_cast<f64>(m_framesSinceTitle) / m_titleTimer;
        GetWindow().SetTitle(std::format("AetherEditor - {:.0f} FPS", fps));
        m_titleTimer = 0.0;
        m_framesSinceTitle = 0;
    }
}

void EditorApp::OnShutdown()
{
    AE_LOG_INFO("Editor", "Editor closing");
}

} // namespace aether::editor
