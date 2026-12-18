#include "EditorApp.h"

#include <aether/platform/FileSystem.h>
#include <aether/scene/Components.h>

#include <imgui.h>

#if defined(AETHER_HAS_SCRIPTING)
#    include <aether/scripting/ScriptEngine.h>
#endif

#include <algorithm>

namespace aether::editor
{
namespace
{

constexpr std::string_view kLog = "Editor";
// The last project the editor opened, kept next to the executable.
constexpr std::string_view kLastProjectFile = "AetherEditor.project";

} // namespace

EditorApp::EditorApp(ApplicationDesc desc, EditorAppDesc editorDesc)
    : Application(std::move(desc))
    , m_editorDesc(std::move(editorDesc))
{
}

EditorApp::~EditorApp() = default;

bool EditorApp::OnInit()
{
    // The Console panel shows what the engine logs from here on.
    m_logSink = std::make_shared<RingBufferLogSink>(4096);
    log::AddSink(m_logSink);

    RegisterSceneTypes();

#if defined(AETHER_HAS_SCRIPTING)
    // C# script components: their types are loaded (and hot reloaded) so the Inspector can add and edit
    // them. Scripts do not run in the editor yet; HelloScripts runs them.
    m_scripts = std::make_unique<ScriptEngine>();
    m_scripts->SetReloadCallbacks(
        [this]
        {
            if (m_editor)
            {
                m_editor->OnScriptsReloading();
            }
        },
        nullptr);
    if (!m_scripts->Initialize())
    {
        AE_LOG_WARN(kLog,
                    "C# scripting is not available (see the messages above); the editor runs without it");
        m_scripts.reset();
    }
#endif

    if (!m_renderer.Initialize(&GetWindow(), m_editorDesc.renderer))
    {
        AE_LOG_ERROR(kLog, "Could not start the renderer (see the messages above)");
        return false;
    }
    m_sceneRenderer = std::make_unique<SceneRenderer>(m_renderer, &m_assets);
    m_sceneRenderer->RegisterBuiltinMeshes();

    IMGUI_CHECKVERSION();
    m_imgui = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    // The panel layout is kept next to the executable. ImGui keeps the pointer, so the string must live on.
    m_iniPath = (fs::GetExecutableDirectory() / "AetherEditor.ini").string();
    io.IniFilename = m_iniPath.c_str();
    if (m_editorDesc.resetLayout)
    {
        io.IniFilename = nullptr; // start from the default layout and save nothing until the next start
    }

    const f32 scale = std::clamp(GetWindow().GetDisplayScale(), 1.0f, 4.0f);
    SetupImGuiStyle(scale);
    LoadFonts(scale);

    m_imguiPlatform.Initialize(GetWindow());
    if (!m_imguiRenderer.Initialize(m_renderer, m_editorDesc.renderer.shaderDirectory))
    {
        AE_LOG_ERROR(kLog, "Could not start the ImGui renderer (are ImGui.vs.cso and ImGui.ps.cso in the "
                           "shaders folder?)");
        return false;
    }
    m_renderer.SetOverlay(&m_imguiRenderer);

    EditorServices services;
    services.platform = &GetPlatform();
    services.window = &GetWindow();
    services.renderer = &m_renderer;
    services.sceneRenderer = m_sceneRenderer.get();
    services.log = m_logSink;
    services.defaultSceneFolder = fs::GetExecutableDirectory() / "Scenes";
#if defined(AETHER_HAS_SCRIPTING)
    services.scripts = m_scripts.get();
#endif
    services.assets = &m_assets;
    services.openProject = [this](const fs::Path& root) { return OpenProject(root); };
    m_editor = std::make_unique<Editor>(std::move(services));
    OpenProject(ChooseStartupProject());
    if (io.IniFilename && !fs::Exists(fs::Path(m_iniPath)))
    {
        AE_LOG_INFO(kLog, "First start: using the default panel layout");
    }

    if (!m_editorDesc.scenePath.empty())
    {
        m_editor->OpenScene(m_editorDesc.scenePath);
    }
    else if (m_assets.IsOpen())
    {
        // Start in the project's first scene, if it has one.
        for (const auto& record : m_assets.GetRecords())
        {
            if (record->path.ends_with(".scene"))
            {
                m_editor->OpenScene(m_assets.GetAbsolutePath(record->path));
                break;
            }
        }
    }

    AE_LOG_INFO(kLog, "Editor ready. Press F1 for the controls");
    return true;
}

fs::Path EditorApp::ChooseStartupProject() const
{
    if (!m_editorDesc.projectPath.empty())
    {
        return m_editorDesc.projectPath;
    }
    const fs::Path lastFile = fs::GetExecutableDirectory() / kLastProjectFile;
    if (fs::Exists(lastFile))
    {
        if (const std::optional<std::string> text = fs::ReadText(lastFile))
        {
            std::string line = text->substr(0, text->find_first_of("\r\n"));
            const fs::Path last = fs::Path(std::u8string(line.begin(), line.end()));
            if (!line.empty() && fs::Exists(last / "Assets"))
            {
                return last;
            }
        }
    }
#if defined(AETHER_SAMPLE_PROJECT_DIR)
    // A build from the source tree starts with the sample project.
    if (const fs::Path sample = fs::Path(AETHER_SAMPLE_PROJECT_DIR); fs::Exists(sample / "Assets"))
    {
        return sample;
    }
#endif
    return fs::GetExecutableDirectory() / "Projects" / "NewProject";
}

bool EditorApp::OpenProject(const fs::Path& projectRoot)
{
    m_sceneRenderer->ReleaseLoadedAssets();
    if (!m_assets.Open(projectRoot))
    {
        AE_LOG_ERROR(kLog, "Could not open the project at {}", projectRoot.string());
        return false;
    }
    const std::u8string root = m_assets.GetProjectRoot().u8string();
    fs::WriteText(fs::GetExecutableDirectory() / kLastProjectFile,
                  std::string(root.begin(), root.end()) + "\n");
    AE_LOG_INFO(kLog, "Opened the project {} ({} assets)", m_assets.GetProjectRoot().string(),
                m_assets.GetRecords().size());
    return true;
}

void EditorApp::SetupImGuiStyle(f32 scale)
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.GrabRounding = 3.0f;
    style.TabRounding = 3.0f;
    style.PopupRounding = 3.0f;
    style.ScrollbarRounding = 3.0f;
    style.WindowPadding = {8.0f, 8.0f};
    style.FramePadding = {6.0f, 4.0f};
    style.ItemSpacing = {8.0f, 5.0f};
    style.IndentSpacing = 16.0f;
    style.WindowMenuButtonPosition = ImGuiDir_None;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = {0.13f, 0.14f, 0.16f, 1.0f};
    colors[ImGuiCol_ChildBg] = {0.11f, 0.12f, 0.14f, 1.0f};
    colors[ImGuiCol_PopupBg] = {0.12f, 0.13f, 0.15f, 0.98f};
    colors[ImGuiCol_MenuBarBg] = {0.10f, 0.11f, 0.12f, 1.0f};
    colors[ImGuiCol_TitleBg] = {0.10f, 0.11f, 0.12f, 1.0f};
    colors[ImGuiCol_TitleBgActive] = {0.12f, 0.13f, 0.15f, 1.0f};
    colors[ImGuiCol_FrameBg] = {0.20f, 0.21f, 0.24f, 1.0f};
    colors[ImGuiCol_FrameBgHovered] = {0.26f, 0.28f, 0.32f, 1.0f};
    colors[ImGuiCol_FrameBgActive] = {0.30f, 0.33f, 0.38f, 1.0f};
    colors[ImGuiCol_Header] = {0.22f, 0.35f, 0.55f, 0.65f};
    colors[ImGuiCol_HeaderHovered] = {0.26f, 0.42f, 0.65f, 0.80f};
    colors[ImGuiCol_HeaderActive] = {0.28f, 0.46f, 0.72f, 1.0f};
    colors[ImGuiCol_Tab] = {0.15f, 0.16f, 0.18f, 1.0f};
    colors[ImGuiCol_TabHovered] = {0.28f, 0.44f, 0.68f, 1.0f};
    colors[ImGuiCol_TabSelected] = {0.20f, 0.30f, 0.46f, 1.0f};
    colors[ImGuiCol_TabDimmed] = {0.12f, 0.13f, 0.15f, 1.0f};
    colors[ImGuiCol_TabDimmedSelected] = {0.17f, 0.21f, 0.28f, 1.0f};

    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
}

void EditorApp::LoadFonts(f32 /*scale*/)
{
    ImGuiIO& io = ImGui::GetIO();
    // Segoe UI is on every Windows install; fall back to ImGui's built-in font elsewhere. Fonts are
    // rasterized on demand at the size in use (FontScaleDpi applies the display scale).
    const fs::Path segoe = "C:/Windows/Fonts/segoeui.ttf";
    ImFont* font = nullptr;
    if (fs::Exists(segoe))
    {
        font = io.Fonts->AddFontFromFileTTF(segoe.string().c_str(), 16.0f);
    }
    if (!font)
    {
        io.Fonts->AddFontDefault();
    }
}

void EditorApp::OnUpdate(f64 dt)
{
#if defined(AETHER_HAS_SCRIPTING)
    if (m_scripts)
    {
        // The document replaces its Scene object on New and Open; hot reload keeps the current one.
        m_scripts->SetScene(&m_editor->GetScene());
        m_scripts->Update(static_cast<f32>(dt));
    }
#endif
    // Finished imports and changed files: the SceneRenderer reloads what changed when it next draws it.
    m_assets.Update(dt);
    m_imguiPlatform.NewFrame(dt);
    ImGui::NewFrame();
    m_editor->DrawUi(dt);
    ImGui::Render();
    m_imguiRenderer.Prepare(ImGui::GetDrawData());
    m_editor->SubmitScene();
    m_frameStarted = true;

    m_titleTimer += dt;
    if (m_titleTimer >= 0.25)
    {
        m_titleTimer = 0.0;
        GetWindow().SetTitle(m_editor->GetTitle());
    }

    if (m_editor->WantsToQuit())
    {
        RequestQuit();
    }
}

void EditorApp::OnRender()
{
    if (!m_frameStarted)
    {
        return;
    }
    m_frameStarted = false;
    m_renderer.RenderFrame();
}

void EditorApp::OnEvent(const Event& event)
{
    if (event.type == EventType::WindowPixelSizeChanged)
    {
        m_renderer.Resize(event.width, event.height);
    }
    if (m_imgui)
    {
        m_imguiPlatform.ProcessEvent(event);
    }
}

void EditorApp::OnCloseRequested()
{
    // Asks about unsaved changes first; the answer arrives on a later frame through WantsToQuit().
    if (!m_editor || m_editor->RequestQuit())
    {
        RequestQuit();
    }
}

void EditorApp::OnShutdown()
{
#if defined(AETHER_HAS_SCRIPTING)
    if (m_scripts)
    {
        m_scripts->Shutdown();
        m_scripts.reset();
    }
#endif
    m_editor.reset();
    m_renderer.SetOverlay(nullptr);
    if (m_imgui)
    {
        // Saves the layout, then lets the backends free the font atlas while the renderer still exists.
        if (ImGui::GetIO().IniFilename)
        {
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        m_imguiRenderer.Shutdown();
        m_imguiPlatform.Shutdown();
        ImGui::DestroyContext(m_imgui);
        m_imgui = nullptr;
    }
    m_sceneRenderer.reset();
    m_assets.Close();
    m_renderer.Shutdown();
    if (m_logSink)
    {
        log::RemoveSink(m_logSink.get());
        m_logSink.reset();
    }
    AE_LOG_INFO(kLog, "Editor closing");
}

} // namespace aether::editor
