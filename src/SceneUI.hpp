#pragma once
#include <glad/glad.h>
#include <imgui.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include "SceneObject.hpp"
#include "SceneEditor.hpp"
#include "Dialogs.hpp"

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
              SceneObject& platform,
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
                    editor_.undoObjects_ = objects;
                    editor_.hasUndo_     = true;
                    objects.clear();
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
                if (ImGui::MenuItem("Undo", "Ctrl+Z", false, editor_.hasUndo_))
                    doUndo(objects);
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
        save_.draw(platform, objects, spawnPos, exeDir);
        load_.draw(meshCache, texCache, platform, objects, pendingSpawn, hasPendingSpawn, exeDir);
        add_.draw(meshCache, texCache, objects, editor_.undoObjects_, editor_.hasUndo_, playerPos, exeDir);
        if (spawn_.draw(spawnPos, playerPos)) {
            pendingSpawn    = spawnPos;
            hasPendingSpawn = true;
        }

        editor_.draw(platform, objects, texCache, exeDir);

        // ── Keyboard shortcuts ─────────────────────────────────────────────────
        if (!io.WantTextInput) {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
                doCopy(objects);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && editor_.hasUndo_)
                doUndo(objects);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && clipboardValid_)
                doPaste(objects, meshCache, texCache, exeDir);
        }

        ImGui::End();
    }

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
        editor_.undoObjects_ = objects;
        editor_.hasUndo_     = true;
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

    void doUndo(std::vector<SceneObject>& objects) {
        objects                  = std::move(editor_.undoObjects_);
        editor_.hasUndo_         = false;
        editor_.selectedIdx_     = -1;
        editor_.editingLabelIdx_ = -1;
    }

    void doPaste(std::vector<SceneObject>& objects,
                 MeshCache& meshCache, TextureCache& texCache,
                 const std::filesystem::path& exeDir)
    {
        if (!clipboardValid_) return;
        editor_.undoObjects_ = objects;
        editor_.hasUndo_     = true;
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
    ImGuiStyle  defaultStyle_;
    int         scaleIdx_      = 0;
    bool        showFps_       = true;
    Clipboard   clipboard_;
    bool        clipboardValid_ = false;

    static constexpr float       kScales[3]     = { 1.0f, 1.5f, 2.0f };
    static constexpr const char* kScaleNames[3] = { "Small", "Medium", "Large" };
};
