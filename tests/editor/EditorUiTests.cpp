// Runs the editor's user interface without a window or a GPU: a Dear ImGui context with a fake renderer
// backend, the Editor with no renderer, and a few frames with different selections and edits. Catches ImGui
// asserts (mismatched Begin/End, ID clashes, ...) and crashes in the panels.
#include <aether/scene/Components.h>

#include "../assets/AssetTestUtils.h"
#include <doctest/doctest.h>
#include <Editor.h>
#include <imgui.h>

#include <ostream> // doctest prints std::string_view operands through operator<<

using namespace aether;
using namespace aether::editor;

namespace
{

class ImGuiTestContext
{
public:
    ImGuiTestContext()
    {
        m_context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
        io.DisplaySize = {1600.0f, 900.0f};
        io.DeltaTime = 1.0f / 60.0f;
    }
    ~ImGuiTestContext() { ImGui::DestroyContext(m_context); }
    ImGuiTestContext(const ImGuiTestContext&) = delete;
    ImGuiTestContext& operator=(const ImGuiTestContext&) = delete;

    void Frame(Editor& editor)
    {
        ImGui::NewFrame();
        editor.DrawUi(1.0 / 60.0);
        ImGui::Render();
        editor.SubmitScene();
        // The fake renderer backend: every texture request succeeds.
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        {
            if (texture->Status == ImTextureStatus_WantCreate ||
                texture->Status == ImTextureStatus_WantUpdates)
            {
                texture->SetTexID(static_cast<ImTextureID>(1));
                texture->SetStatus(ImTextureStatus_OK);
            }
            else if (texture->Status == ImTextureStatus_WantDestroy)
            {
                texture->SetTexID(ImTextureID_Invalid);
                texture->SetStatus(ImTextureStatus_Destroyed);
            }
        }
    }

private:
    ImGuiContext* m_context = nullptr;
};

} // namespace

TEST_SUITE("Editor")
{
    TEST_CASE("Editor UI draws without a renderer")
    {
        RegisterSceneTypes();
        ImGuiTestContext imgui;
        Editor editor(EditorServices{});
        Scene& scene = editor.GetScene();
        CHECK(scene.GetEntityCount() == 3); // the default scene: camera, light, cube

        for (int i = 0; i < 3; ++i)
        {
            imgui.Frame(editor);
        }

        // Every kind of object, each selected in turn, so the Inspector draws every built-in component.
        const Editor::CreateKind kinds[] = {
            Editor::CreateKind::Empty,      Editor::CreateKind::Cube,
            Editor::CreateKind::Sphere,     Editor::CreateKind::Plane,
            Editor::CreateKind::Camera,     Editor::CreateKind::DirectionalLight,
            Editor::CreateKind::PointLight, Editor::CreateKind::SpotLight,
            Editor::CreateKind::Sprite,
        };
        Entity parent;
        for (const Editor::CreateKind kind : kinds)
        {
            const Entity created = editor.CreateObject(kind, parent);
            REQUIRE(scene.IsAlive(created));
            imgui.Frame(editor);
            imgui.Frame(editor);
            parent = created;
        }
        CHECK(scene.GetEntityCount() == 12);

        // Several objects selected: the Inspector shows the shared components with mixed values.
        std::vector<EntityId> all;
        scene.ForEachEntity([&](Entity entity) { all.push_back(scene.GetId(entity)); });
        editor.GetDocument().GetSelection().Set(all);
        imgui.Frame(editor);
        imgui.Frame(editor);

        editor.DuplicateSelection();
        imgui.Frame(editor);
        CHECK(scene.GetEntityCount() == 24);

        editor.DeleteSelection();
        imgui.Frame(editor);
        CHECK(scene.GetEntityCount() == 12);

        editor.Undo();
        imgui.Frame(editor);
        CHECK(scene.GetEntityCount() == 24);
        editor.Undo();
        editor.Undo();
        imgui.Frame(editor);
        CHECK(scene.GetEntityCount() == 11);

        // Nothing selected: the Inspector shows the scene settings.
        editor.GetDocument().GetSelection().Clear();
        imgui.Frame(editor);
        CHECK(editor.GetDocument().IsDirty());
    }

    TEST_CASE("Editor UI survives clicks and drags everywhere")
    {
        RegisterSceneTypes();
        // With a project, so the Assets panel has folders and tiles to click and drag.
        tests::TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin"});
        project.Add({"box.fbx"}, "Models");
        assets::AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        database.Update();
        ImGuiTestContext imgui;
        EditorServices services;
        services.assets = &database;
        Editor editor(std::move(services));
        ImGuiIO& io = ImGui::GetIO();
        imgui.Frame(editor);
        imgui.Frame(editor);

        // Click, then drag a little, on a grid of points covering the window: every panel, menu and popup
        // gets some input. Escape closes whatever popup a click opened.
        for (f32 y = 5.0f; y < 900.0f; y += 37.0f)
        {
            for (f32 x = 5.0f; x < 1600.0f; x += 61.0f)
            {
                io.AddMousePosEvent(x, y);
                imgui.Frame(editor);
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
                imgui.Frame(editor);
                io.AddMousePosEvent(x + 12.0f, y + 7.0f);
                imgui.Frame(editor);
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                imgui.Frame(editor);
                io.AddKeyEvent(ImGuiKey_Escape, true);
                imgui.Frame(editor);
                io.AddKeyEvent(ImGuiKey_Escape, false);
                imgui.Frame(editor);
            }
        }

        // Keyboard shortcuts with the mouse over the window.
        io.AddMousePosEvent(800.0f, 450.0f);
        for (const ImGuiKey key : {ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_F, ImGuiKey_Delete})
        {
            io.AddKeyEvent(key, true);
            imgui.Frame(editor);
            io.AddKeyEvent(key, false);
            imgui.Frame(editor);
        }
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_Z, true);
        imgui.Frame(editor);
        io.AddKeyEvent(ImGuiKey_Z, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        imgui.Frame(editor);
        CHECK(editor.GetScene().GetEntityCount() > 0);
    }

    TEST_CASE("Editor UI with a project: the Assets panel, asset Inspector and placing assets")
    {
        RegisterSceneTypes();
        tests::TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin", "beep.wav", "sky.hdr"});
        project.Add({"box.fbx"}, "Models");
        assets::AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        database.Update();

        ImGuiTestContext imgui;
        EditorServices services;
        services.assets = &database;
        Editor editor(std::move(services));
        imgui.Frame(editor);
        imgui.Frame(editor);

        // Every asset in the Inspector in turn: files and what is inside them.
        for (const auto& record : database.GetRecords())
        {
            for (const assets::SubAsset& sub : record->assets)
            {
                editor.SelectAsset(sub.guid);
                imgui.Frame(editor);
                CHECK(editor.GetSelectedAsset() == sub.guid);
            }
        }

        // A model placed in the scene, undone and redone.
        Scene& scene = editor.GetScene();
        const usize before = scene.GetEntityCount();
        const assets::AssetRecord* quad = database.FindByPath("quad.gltf");
        REQUIRE(quad);
        const Entity placed = editor.InstantiateAsset(quad->guid, {}, Vec3{1.0f, 0.0f, 2.0f});
        REQUIRE(placed);
        CHECK(scene.GetEntityCount() > before);
        CHECK(scene.GetTransform(placed).position.z == doctest::Approx(2.0f));
        CHECK(editor.GetSelectedAsset() == AssetGuid{}); // selecting the new object ends the asset view
        imgui.Frame(editor);
        editor.Undo();
        imgui.Frame(editor);
        CHECK(editor.GetScene().GetEntityCount() == before);
        editor.Redo();
        imgui.Frame(editor);
        CHECK(editor.GetScene().GetEntityCount() > before);

        // A texture onto the default cube's MeshRenderer, as one undo step.
        const Entity cube = editor.GetScene().FindByName("Cube");
        REQUIRE(cube);
        const assets::AssetRecord* checker = database.FindByPath("checker.png");
        REQUIRE(checker);
        CHECK(editor.AssignAsset(cube, checker->guid));
        CHECK(editor.GetScene().TryGet<MeshRenderer>(cube)->baseColorTexture.guid == checker->guid);
        CHECK_FALSE(editor.AssignAsset(editor.GetScene().FindByName("Main Camera"), checker->guid));
        editor.Undo();
        CHECK_FALSE(editor.GetScene().TryGet<MeshRenderer>(cube)->baseColorTexture.IsSet());
        editor.GetDocument().GetSelection().Set(editor.GetScene().GetId(cube));
        imgui.Frame(editor);
        imgui.Frame(editor);
    }
}
