#pragma once

#include <aether/assets/AssetDatabase.h>
#include <aether/core/LogSinks.h>
#include <aether/render/Renderer.h>
#include <aether/runtime/Application.h>
#include <aether/scenerender/SceneRenderer.h>

#include "Editor.h"
#include "ImGuiPlatform.h"
#include "ImGuiRenderer.h"

#include <memory>

struct ImGuiContext;

namespace aether
{
class ScriptEngine;
}

namespace aether::editor
{

struct EditorAppDesc
{
    render::RendererDesc renderer;
    fs::Path scenePath;       // opened at startup when set (--scene)
    fs::Path projectPath;     // opened at startup when set (--project); else the last one, else the sample
    bool resetLayout = false; // ignore imgui.ini (--reset-layout)
};

// The editor application: owns the renderer, Dear ImGui and the Editor, and runs them each frame.
class EditorApp final : public Application
{
public:
    EditorApp(ApplicationDesc desc, EditorAppDesc editorDesc);
    ~EditorApp() override;

protected:
    bool OnInit() override;
    void OnUpdate(f64 dt) override;
    void OnRender() override;
    void OnEvent(const Event& event) override;
    void OnCloseRequested() override;
    void OnShutdown() override;

private:
    void SetupImGuiStyle(f32 scale);
    bool OpenProject(const fs::Path& projectRoot);
    fs::Path ChooseStartupProject() const;
    void LoadFonts(f32 scale);

    EditorAppDesc m_editorDesc;
    render::Renderer m_renderer;
    std::unique_ptr<SceneRenderer> m_sceneRenderer;
    assets::AssetDatabase m_assets;
    std::shared_ptr<RingBufferLogSink> m_logSink;

    ImGuiContext* m_imgui = nullptr;
    std::string m_iniPath;
    ImGuiPlatform m_imguiPlatform;
    ImGuiRenderer m_imguiRenderer;
    std::unique_ptr<Editor> m_editor;
#if defined(AETHER_HAS_SCRIPTING)
    std::unique_ptr<ScriptEngine> m_scripts; // C# scripts: edited here, not run (Play mode is milestone 10)
#endif

    bool m_frameStarted = false;
    f64 m_titleTimer = 0.0;
};

} // namespace aether::editor
