#pragma once
#include <glad/glad.h>
#include <imgui.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include "scene/SceneObject.hpp"
#include "editor/SceneEditor.hpp"
#include "editor/Dialogs.hpp"
#include "editor/Gizmo.hpp"
#include "scene/DefaultGround.hpp"
#include "editor/Picking.hpp"
#include "editor/UndoHistory.hpp"
#include "scene/ObjectIds.hpp"

// ── SceneUI ───────────────────────────────────────────────────────────────────
// Owns the main menu bar, FPS overlay, and Scene ImGui window.
// Call init() once after ImGui::CreateContext(), then draw() every frame.
class SceneUI {
public:
    void init(const ImGuiStyle& baseStyle) { defaultStyle_ = baseStyle; }

    void draw(bool cursorLocked,
              bool& useAffineMapping,
              bool& useNormalMap,
              bool& noclip,
              const std::filesystem::path& exeDir,
              MeshCache&   meshCache,
              TextureCache& texCache,
              std::vector<SceneObject>& objects,
              glm::vec3 playerPos,
              glm::vec3& spawnPos)
    {
        if (cursorLocked) return;

        const ImGuiIO& io = ImGui::GetIO();

        // ── Main menu bar ─────────────────────────────────────────────────────
        float menuBarHeight = 0.0f;
        if (ImGui::BeginMainMenuBar()) {
            menuBarHeight = ImGui::GetWindowSize().y;

            // File ------------------------------------------------------------
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New Scene")) {
                    objects.clear();
                    objects.push_back(makeDefaultGround(meshCache, texCache, exeDir));
                    editor_.selectedIdx_     = -1;
                    editor_.editingLabelIdx_ = -1;
                    spawnPos = glm::vec3(0.0f);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Save Scene")) save_.open();
                if (ImGui::MenuItem("Load Scene")) load_.open();
                ImGui::EndMenu();
            }

            // Edit ------------------------------------------------------------
            if (ImGui::BeginMenu("Edit")) {
                if (ImGui::MenuItem("Undo", "Ctrl+Z", false, history_.canUndo()))
                    doUndoRedo(objects, /*redo=*/false);
                if (ImGui::MenuItem("Redo", "Ctrl+Y", false, history_.canRedo()))
                    doUndoRedo(objects, /*redo=*/true);
                ImGui::Separator();
                bool hasSel = editor_.selectedIdx_ >= 0 &&
                              editor_.selectedIdx_ < (int)objects.size();
                if (ImGui::MenuItem("Copy",  "Ctrl+C", false, hasSel))
                    doCopy(objects);
                if (ImGui::MenuItem("Paste", "Ctrl+V", false, clipboardValid_))
                    doPaste(objects, meshCache, texCache, exeDir);
                ImGui::Separator();
                if (ImGui::MenuItem("Set Spawn Point...")) spawn_.open(spawnPos);
                ImGui::EndMenu();
            }

            // Add -------------------------------------------------------------
            if (ImGui::BeginMenu("Add")) {
                if (ImGui::MenuItem("Object...")) add_.open();
                if (ImGui::MenuItem("Point Light")) addLight(objects, playerPos);
                ImGui::EndMenu();
            }

            // View ------------------------------------------------------------
            if (ImGui::BeginMenu("View")) {
                ImGui::MenuItem("FPS Counter",           nullptr, &showFps_);
                ImGui::Separator();
                ImGui::MenuItem("Retro Texture Warp",   nullptr, &useAffineMapping);
                ImGui::MenuItem("Normal Mapping",        nullptr, &useNormalMap);
                ImGui::MenuItem("Noclip (Q/E up/down)", nullptr, &noclip);
                ImGui::Separator();
                ImGui::MenuItem("Transform Gizmo", nullptr, &gizmo_.enabled);
                if (ImGui::BeginMenu("Gizmo Mode", gizmo_.enabled)) {
                    using Op = TransformGizmo::Op;
                    if (ImGui::MenuItem("Move",   "1", gizmo_.op == Op::Translate)) gizmo_.op = Op::Translate;
                    if (ImGui::MenuItem("Rotate", "2", gizmo_.op == Op::Rotate))    gizmo_.op = Op::Rotate;
                    if (ImGui::MenuItem("Scale",  "3", gizmo_.op == Op::Scale))     gizmo_.op = Op::Scale;
                    ImGui::Separator();
                    ImGui::MenuItem("Local Space", nullptr, &gizmo_.localSpace);
                    ImGui::TextDisabled("Hold Ctrl to snap");
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::BeginMenu("UI Scale")) {
                    for (int i = 0; i < 3; i++) {
                        if (ImGui::MenuItem(kScaleNames[i], nullptr, scaleIdx_ == i)) {
                            scaleIdx_ = i;
                            ImGui::GetStyle() = defaultStyle_;
                            ImGui::GetStyle().ScaleAllSizes(kScales[i]);
                            ImGui::GetIO().FontGlobalScale = kScales[i];
                        }
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }

            ImGui::EndMainMenuBar();
        }

        // ── FPS overlay ───────────────────────────────────────────────────────
        if (showFps_) {
            ImGui::SetNextWindowPos(ImVec2(10, menuBarHeight + 10), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.55f);
            ImGui::Begin("##fps", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoInputs     | ImGuiWindowFlags_NoNav |
                ImGuiWindowFlags_NoMove       | ImGuiWindowFlags_NoBringToFrontOnFocus);
            ImGui::Text("FPS: %.1f  (%.2f ms)", io.Framerate, 1000.0f / io.Framerate);
            ImGui::End();
        }

        // ── Scene window ──────────────────────────────────────────────────────
        ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

        if (!load_.error.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", load_.error.c_str());

        // Dialog bodies — must be invoked every frame so their modal popups can
        // render. The triggers now live in the main menu bar (File / Edit / Add).
        save_.draw(objects, spawnPos, ids_, exeDir);
        load_.draw(meshCache, texCache, objects, pendingSpawn, hasPendingSpawn, ids_, exeDir);
        add_.draw(meshCache, texCache, objects, playerPos, exeDir);
        if (spawn_.draw(spawnPos, playerPos)) {
            pendingSpawn    = spawnPos;
            hasPendingSpawn = true;
        }

        editor_.draw(objects, texCache, exeDir);

        // ── Keyboard shortcuts ─────────────────────────────────────────────────
        if (!io.WantTextInput) {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
                doCopy(objects);
            bool redoKey = (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) ||
                           (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false));
            if (redoKey && history_.canRedo())
                doUndoRedo(objects, /*redo=*/true);
            else if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false) && history_.canUndo())
                doUndoRedo(objects, /*redo=*/false);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && clipboardValid_)
                doPaste(objects, meshCache, texCache, exeDir);
            if (!io.KeyCtrl) {
                using Op = TransformGizmo::Op;
                if (ImGui::IsKeyPressed(ImGuiKey_1, false)) gizmo_.op = Op::Translate;
                if (ImGui::IsKeyPressed(ImGuiKey_2, false)) gizmo_.op = Op::Rotate;
                if (ImGui::IsKeyPressed(ImGuiKey_3, false)) gizmo_.op = Op::Scale;
            }
        }

        ImGui::End();
    }

    // Viewport editing: light markers, transform gizmo for the selection, and
    // click-to-select. Call every frame after draw().
    void drawViewport(bool cursorLocked, const glm::mat4& view, const glm::mat4& proj,
                      std::vector<SceneObject>& objects)
    {
        if (cursorLocked) return;
        const ImGuiIO& io = ImGui::GetIO();

        Picking::drawLightMarkers(view, proj, objects, editor_.selectedIdx_);

        bool gizmoHot      = false;
        bool gizmoDragging = false;   // from this frame's draw only; ImGuizmo's flag can go stale
        int  sel           = editor_.selectedIdx_;
        if (gizmo_.enabled && sel >= 0 && sel < (int)objects.size()) {
            gizmoDragging = gizmo_.draw(view, proj, objects[sel]);
            gizmoHot = gizmo_.active();
        }

        // Left-click on the 3D view (not on an ImGui window or a gizmo handle) selects
        // the object under the cursor; clicking empty space clears the selection.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.WantCaptureMouse && !gizmoHot) {
            int hit = Picking::pick(io.MousePos, io.DisplaySize, view, proj, objects);
            if (hit != editor_.selectedIdx_) editor_.editingLabelIdx_ = -1;
            editor_.selectedIdx_    = hit;
            editor_.revealSelected_ = hit >= 0;
        }

        // Give any new object (Add, Paste, Add Light, New Scene, ...) its stable ID
        // before undo records the frame, so every snapshot has IDs.
        ids_.ensure(objects);

        // Record an undo step for whatever changed this frame, once no widget
        // or gizmo drag is still in progress (see UndoHistory).
        history_.track(objects, ImGui::IsAnyItemActive() || gizmoDragging);
    }

    // Assign IDs to any objects that lack one. drawViewport() does this every
    // frame; main.cpp calls it once at startup for the initial scene.
    void ensureIds(std::vector<SceneObject>& objects) { ids_.ensure(objects); }

    // Set by LoadDialog when a scene with a spawn point is loaded.
    // main.cpp reads and clears these each frame.
    glm::vec3 pendingSpawn    = {};
    bool      hasPendingSpawn = false;

private:
    // ── Spawn a new point light at the player, with a unique label ─────────────
    void addLight(std::vector<SceneObject>& objects, glm::vec3 playerPos) {
        SceneObject light;
        light.type           = SceneObject::Type::PointLight;
        light.pos            = playerPos;
        light.diffuseColor   = glm::vec3(1.0f);
        light.lightIntensity = 1.0f;
        light.collidable     = false;
        std::string base = "Point Light";
        light.label = base;
        int suffix = 2; bool clash;
        do {
            clash = false;
            for (auto& e : objects) if (e.label == light.label) { clash = true; break; }
            if (clash) light.label = base + " " + std::to_string(suffix++);
        } while (clash);
        objects.push_back(std::move(light));
    }

    // ── Clipboard actions (shared by menu items and keyboard shortcuts) ────────
    void doCopy(const std::vector<SceneObject>& objects) {
        int sel = editor_.selectedIdx_;
        if (sel < 0 || sel >= (int)objects.size()) return;
        auto& src             = objects[sel];
        clipboard_.type           = src.type;
        clipboard_.meshPath       = src.meshPath;
        clipboard_.texPath        = src.texPath;
        clipboard_.label          = src.label;
        clipboard_.groupName      = src.groupName;
        clipboard_.pos            = src.pos;
        clipboard_.rot            = src.rot;
        clipboard_.scale          = src.scale;
        clipboard_.normalTexPath  = src.normalTexPath;
        clipboard_.diffuseColor   = src.diffuseColor;
        clipboard_.texTile        = src.texTile;
        clipboard_.collidable     = src.collidable;
        clipboard_.useVertexColor = src.useVertexColor;
        clipboard_.lightIntensity = src.lightIntensity;
        clipboardValid_ = true;
    }

    // Undo/redo, keeping the same object selected (matched by stable ID) when it
    // still exists in the restored scene.
    void doUndoRedo(std::vector<SceneObject>& objects, bool redo) {
        int sel = editor_.selectedIdx_;
        uint32_t selId = (sel >= 0 && sel < (int)objects.size()) ? objects[sel].id : 0;

        if (redo) history_.redo(objects);
        else      history_.undo(objects);

        editor_.selectedIdx_     = indexOfId(objects, selId);
        editor_.editingLabelIdx_ = -1;
    }

    void doPaste(std::vector<SceneObject>& objects,
                 MeshCache& meshCache, TextureCache& texCache,
                 const std::filesystem::path& exeDir)
    {
        if (!clipboardValid_) return;
        SceneObject obj;
        obj.type = clipboard_.type;
        std::string base = clipboard_.label;
        obj.label = base;
        int suffix = 2; bool clash;
        do {
            clash = false;
            for (auto& e : objects) if (e.label == obj.label) { clash = true; break; }
            if (clash) obj.label = base + " " + std::to_string(suffix++);
        } while (clash);
        obj.pos          = clipboard_.pos;
        obj.diffuseColor = clipboard_.diffuseColor;
        if (clipboard_.type == SceneObject::Type::PointLight) {
            obj.lightIntensity = clipboard_.lightIntensity;
            obj.collidable     = false;
        } else {
            obj.meshPath   = clipboard_.meshPath;
            obj.texPath    = clipboard_.texPath;
            obj.mesh       = &meshCache.get((exeDir / obj.meshPath).string());
            obj.tex        = &texCache.get((exeDir / obj.texPath).string());
            obj.rot        = clipboard_.rot;
            obj.scale      = clipboard_.scale;
            obj.normalTexPath  = clipboard_.normalTexPath;
            if (!obj.normalTexPath.empty())
                obj.normalTex = &texCache.get((exeDir / obj.normalTexPath).string());
            obj.texTile        = clipboard_.texTile;
            obj.collidable     = clipboard_.collidable;
            obj.useVertexColor = clipboard_.useVertexColor;
            obj.groupName      = clipboard_.groupName;
            obj.rebuildTransform();
        }
        objects.push_back(std::move(obj));
    }

    struct Clipboard {
        SceneObject::Type type = SceneObject::Type::Mesh;
        std::string meshPath, texPath, normalTexPath, label, groupName;
        glm::vec3   pos{}, rot{}, scale{1.0f};
        glm::vec3   diffuseColor{1.0f};
        float       texTile        = 1.0f;
        float       lightIntensity = 1.0f;
        bool        collidable     = true;
        bool        useVertexColor = false;
    };

    SceneEditor editor_;
    SaveDialog  save_;
    LoadDialog  load_;
    AddDialog   add_;
    SpawnDialog spawn_;
    TransformGizmo gizmo_;
    UndoHistory    history_;
    IdAllocator    ids_;
    ImGuiStyle  defaultStyle_;
    int         scaleIdx_      = 0;
    bool        showFps_       = true;
    Clipboard   clipboard_;
    bool        clipboardValid_ = false;

    static constexpr float       kScales[3]     = { 1.0f, 1.5f, 2.0f };
    static constexpr const char* kScaleNames[3] = { "Small", "Medium", "Large" };
};
