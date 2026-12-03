#pragma once
#include <deque>
#include <vector>
#include "scene/SceneObject.hpp"

// ── UndoHistory ───────────────────────────────────────────────────────────────
// Multi-level undo/redo of the whole `objects` vector, driven by change
// detection instead of explicit snapshot calls.
//
// Call track() once per frame, after all editing code has run. It keeps
// `settled_`, the scene as of the last frame when no edit was in progress.
// When the scene differs from `settled_` and no edit is in progress, the old
// settled state becomes one undo step. "Edit in progress" = an ImGui widget is
// active (mid-drag, typing, mouse held on a button) or the gizmo is dragging,
// so one slider drag / gizmo drag / rename collapses into a single step.
//
// Any code path that changes `objects` is covered automatically: Scene-window
// widgets, menu actions, dialogs (Add, Load, New Scene), keyboard shortcuts,
// the gizmo, delete. Snapshots are cheap: SceneObject only holds non-owning
// pointers into MeshCache/TextureCache.
class UndoHistory {
public:
    static constexpr size_t kMaxSteps = 100;

    void track(const std::vector<SceneObject>& objects, bool editInProgress) {
        if (!initialized_) { settled_ = objects; initialized_ = true; return; }
        if (editInProgress) return;
        if (sameScene(settled_, objects)) return;
        undo_.push_back(std::move(settled_));
        if (undo_.size() > kMaxSteps) undo_.pop_front();
        redo_.clear();
        settled_ = objects;
    }

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    void undo(std::vector<SceneObject>& objects) {
        if (undo_.empty()) return;
        redo_.push_back(std::move(objects));
        objects = std::move(undo_.back());
        undo_.pop_back();
        settled_ = objects;   // so track() doesn't record the undo itself as an edit
    }

    void redo(std::vector<SceneObject>& objects) {
        if (redo_.empty()) return;
        undo_.push_back(std::move(objects));
        objects = std::move(redo_.back());
        redo_.pop_back();
        settled_ = objects;
    }

private:
    using Scene = std::vector<SceneObject>;
    std::deque<Scene> undo_, redo_;
    Scene settled_;
    bool  initialized_ = false;

    // Field-by-field compare of everything the editor can change.
    // `transform` is derived from pos/rot/scale; mesh/tex pointers follow their paths.
    static bool sameObj(const SceneObject& a, const SceneObject& b) {
        return a.id == b.id && a.archetypeName == b.archetypeName &&
               a.overrideMask == b.overrideMask && a.type == b.type && a.label == b.label && a.groupName == b.groupName &&
               a.meshPath == b.meshPath && a.texPath == b.texPath &&
               a.normalTexPath == b.normalTexPath &&
               a.pos == b.pos && a.rot == b.rot && a.scale == b.scale &&
               a.diffuseColor == b.diffuseColor && a.texTile == b.texTile &&
               a.lightIntensity == b.lightIntensity && a.collidable == b.collidable &&
               a.useVertexColor == b.useVertexColor;
    }
    static bool sameScene(const Scene& a, const Scene& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (!sameObj(a[i], b[i])) return false;
        return true;
    }
};
