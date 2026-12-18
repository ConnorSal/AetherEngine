#pragma once

#include <aether/render/Renderer.h>
#include <aether/runtime/Application.h>

namespace aether::editor
{

class EditorApp final : public Application
{
public:
    EditorApp(ApplicationDesc desc, render::RendererDesc rendererDesc);

protected:
    bool OnInit() override;
    void OnUpdate(f64 dt) override;
    void OnRender() override;
    void OnEvent(const Event& event) override;
    void OnShutdown() override;

private:
    render::RendererDesc m_rendererDesc;
    render::Renderer m_renderer;
    f64 m_titleTimer = 0.0;
    u64 m_framesSinceTitle = 0;
};

} // namespace aether::editor
