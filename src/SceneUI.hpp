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
// Owns the FPS overlay + Scene ImGui window. Call init() once after
// ImGui::CreateContext(), then draw() every frame.
class SceneUI {
public:
    void init(const ImGuiStyle& baseStyle) { defaultStyle_ = baseStyle; }

    void draw(bool cursorLocked,
              bool& useAffineMapping,
              bool& useNormalMap,
              bool& noclip,
              const std::filesystem::path& exeDir,
              MeshCache&  meshCache,
              TextureCache& texCache,
              SceneObject& platform,
              std::vector<SceneObject>& objects,
              glm::vec3 playerPos,
              glm::vec3& spawnPos)
    {
        if (cursorLocked) return;

        // ── FPS overlay ──────────────────────────────────────────────────────
        ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGui::Begin("##fps", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoInputs     | ImGuiWindowFlags_NoNav |
            ImGuiWindowFlags_NoMove       | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::Text("FPS: %.1f  (%.2f ms)", ImGui::GetIO().Framerate,
                                             1000.0f / ImGui::GetIO().Framerate);
        ImGui::End();

        // ── Scene window ─────────────────────────────────────────────────────
        ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::Text("UI Scale:");
        ImGui::SameLine();
        if (ImGui::Button(kScaleNames[scaleIdx_])) {
            scaleIdx_ = (scaleIdx_ + 1) % 3;
            ImGui::GetStyle() = defaultStyle_;
            ImGui::GetStyle().ScaleAllSizes(kScales[scaleIdx_]);
            ImGui::GetIO().FontGlobalScale = kScales[scaleIdx_];
        }

        ImGui::Separator();
        ImGui::Checkbox("Retro Texture Warp", &useAffineMapping);
        ImGui::Checkbox("Normal Mapping",     &useNormalMap);
        ImGui::Checkbox("Noclip (Q/E up/down)", &noclip);

        ImGui::Separator();
        ImGui::Text("Scene");
        ImGui::Separator();
        if (ImGui::Button("Save Scene")) save_.open();
        ImGui::SameLine();
        if (ImGui::Button("Load Scene")) load_.open();
        if (!load_.error.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", load_.error.c_str());

        save_.draw(platform, objects, spawnPos, exeDir);
        load_.draw(meshCache, texCache, platform, objects, pendingSpawn, hasPendingSpawn, exeDir);

        ImGui::Spacing();
        if (ImGui::Button("Set Spawn")) spawn_.open(spawnPos);
        if (spawn_.draw(spawnPos, playerPos)) {
            pendingSpawn    = spawnPos;
            hasPendingSpawn = true;
        }

        ImGui::Spacing();
        if (ImGui::Button("Add Object")) add_.open();
        add_.draw(meshCache, texCache, objects, editor_.undoObjects_, editor_.hasUndo_, playerPos, exeDir);

        ImGui::Separator();
        editor_.draw(platform, objects, texCache, exeDir);

        // ── Ctrl+C / Ctrl+V — copy/paste selected object ─────────────────────
        const ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput) {
            int sel = editor_.selectedIdx_;
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                if (sel >= 0 && sel < (int)objects.size()) {
                    auto& src  = objects[sel];
                    clipboard_ = { src.meshPath, src.texPath, src.label, src.groupName,
                                   src.pos, src.rot, src.scale, src.texTile, src.collidable };
                    clipboardValid_ = true;
                }
            }
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && editor_.hasUndo_) {
                objects          = std::move(editor_.undoObjects_);
                editor_.hasUndo_ = false;
                editor_.selectedIdx_     = -1;
                editor_.editingLabelIdx_ = -1;
            }
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && clipboardValid_) {
                editor_.undoObjects_ = objects;
                editor_.hasUndo_     = true;
                SceneObject obj;
                obj.meshPath   = clipboard_.meshPath;
                obj.texPath    = clipboard_.texPath;
                obj.mesh       = &meshCache.get((exeDir / obj.meshPath).string());
                obj.tex        = &texCache.get((exeDir / obj.texPath).string());
                obj.pos        = clipboard_.pos;
                obj.rot        = clipboard_.rot;
                obj.scale      = clipboard_.scale;
                obj.texTile    = clipboard_.texTile;
                obj.collidable = clipboard_.collidable;
                obj.groupName  = clipboard_.groupName;
                std::string base = clipboard_.label;
                obj.label = base;
                int suffix = 2; bool clash;
                do {
                    clash = false;
                    for (auto& e : objects) if (e.label == obj.label) { clash = true; break; }
                    if (clash) obj.label = base + " " + std::to_string(suffix++);
                } while (clash);
                obj.rebuildTransform();
                objects.push_back(std::move(obj));
            }
        }

        ImGui::End();
    }

    // Set by LoadDialog when a scene with a spawn point is loaded.
    // main.cpp reads and clears these each frame.
    glm::vec3 pendingSpawn    = {};
    bool      hasPendingSpawn = false;

private:
    struct Clipboard {
        std::string meshPath, texPath, label, groupName;
        glm::vec3   pos{}, rot{}, scale{1.0f};
        float       texTile    = 1.0f;
        bool        collidable = true;
    };

    SceneEditor editor_;
    SaveDialog  save_;
    LoadDialog  load_;
    AddDialog   add_;
    SpawnDialog spawn_;
    ImGuiStyle  defaultStyle_;
    int         scaleIdx_      = 0;
    Clipboard   clipboard_;
    bool        clipboardValid_ = false;

    static constexpr float       kScales[3]     = { 1.0f, 1.5f, 2.0f };
    static constexpr const char* kScaleNames[3] = { "Small", "Medium", "Large" };
};
