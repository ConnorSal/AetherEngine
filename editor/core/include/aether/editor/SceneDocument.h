#pragma once

#include <aether/editor/Selection.h>
#include <aether/editor/UndoStack.h>
#include <aether/platform/FileSystem.h>
#include <aether/scene/SceneSerializer.h>

#include <memory>
#include <string>

namespace aether::editor
{

// The scene open in the editor, with its file, undo history and selection.
class SceneDocument
{
public:
    SceneDocument();

    Scene& GetScene() { return *m_scene; }
    const Scene& GetScene() const { return *m_scene; }
    UndoStack& GetUndo() { return m_undo; }
    Selection& GetSelection() { return m_selection; }
    const Selection& GetSelection() const { return m_selection; }

    // The file the scene was opened from or last saved to; empty for a new scene.
    const fs::Path& GetPath() const { return m_path; }
    bool HasPath() const { return !m_path.empty(); }
    // The file name (or "Untitled"), for the title bar.
    std::string GetDisplayName() const;
    // True when there are changes since the scene was opened or saved.
    bool IsDirty() const { return m_undo.IsDirty(); }

    // A new, empty scene.
    void NewEmpty();
    // A new scene with a camera, a directional light and a cube, ready to look at.
    void NewDefault();

    // Opens a scene file. On failure the current scene stays open and the result says why.
    SceneLoadResult Open(const fs::Path& path);
    // Saves to the current path (false when there is none: use SaveAs).
    bool Save();
    bool SaveAs(const fs::Path& path);

    // Scene changes go through these so they can be undone.
    void Execute(std::unique_ptr<ICommand> command);
    void Push(std::unique_ptr<ICommand> command);
    bool Undo();
    bool Redo();

private:
    void Reset(std::unique_ptr<Scene> scene, fs::Path path);

    std::unique_ptr<Scene> m_scene;
    UndoStack m_undo;
    Selection m_selection;
    fs::Path m_path;
};

} // namespace aether::editor
