#include "EditorApp.h"

#include <format>

namespace aether::editor
{

EditorApp::EditorApp(ApplicationDesc desc, render::RendererDesc rendererDesc)
    : Application(std::move(desc))
    , m_rendererDesc(std::move(rendererDesc))
{
}

bool EditorApp::OnInit()
{
    if (!m_renderer.Initialize(&GetWindow(), m_rendererDesc))
    {
        AE_LOG_ERROR("Editor", "Could not start the renderer");
        return false;
    }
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

void EditorApp::OnRender()
{
    // Nothing to draw yet: the renderer clears the window. The Scene and Game views arrive in milestone 4.
    m_renderer.RenderFrame();
}

void EditorApp::OnEvent(const Event& event)
{
    if (event.type == EventType::WindowPixelSizeChanged)
    {
        m_renderer.Resize(event.width, event.height);
    }
}

void EditorApp::OnShutdown()
{
    m_renderer.Shutdown();
    AE_LOG_INFO("Editor", "Editor closing");
}

} // namespace aether::editor
