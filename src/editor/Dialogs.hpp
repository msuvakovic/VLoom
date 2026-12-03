#pragma once
// All dialogs follow the convention: void open(...), draw() returns bool on confirm.
#include <imgui.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include "editor/EditorWidgets.hpp"
#include "scene/SceneObject.hpp"
#include "scene/SceneSerializer.hpp"
#include "scene/ArchetypeCache.hpp"
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

struct SaveDialog {
    char buf[128]  = "scene";
    bool wantOpen_ = false;

    void open() { wantOpen_ = true; }

    void draw(std::vector<SceneObject>& objects, glm::vec3 spawnPos, const IdAllocator& ids,
              const std::filesystem::path& exeDir) {
        if (wantOpen_) { ImGui::OpenPopup("Save Scene##dlg"); wantOpen_ = false; }
        if (!ImGui::BeginPopupModal("Save Scene##dlg", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Filename (without .txt):");
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##savename", buf, sizeof(buf));
        ImGui::TextDisabled("Will save as: %s.txt", buf);
        ImGui::Spacing();
        if (ImGui::Button("Save", ImVec2(100, 0))) {
            if (buf[0] != '\0')
                SceneSerializer::save((exeDir / (std::string(buf) + ".txt")).string(), objects, spawnPos, ids);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
};

struct LoadDialog {
    char        buf[128]  = "scene";
    std::string error;
    bool        wantOpen_ = false;

    void open() { wantOpen_ = true; }

    void draw(MeshCache& meshCache, TextureCache& texCache, ArchetypeCache& archCache,
              std::vector<SceneObject>& objects,
              glm::vec3& spawnOut, bool& spawnLoaded, IdAllocator& ids,
              const std::filesystem::path& exeDir)
    {
        if (wantOpen_) { ImGui::OpenPopup("Load Scene##dlg"); wantOpen_ = false; }
        if (!ImGui::BeginPopupModal("Load Scene##dlg", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Available scenes (click to select):");
        ImGui::BeginChild("##filelist", ImVec2(260, 120), true);
        try {
            for (auto& entry : std::filesystem::directory_iterator(exeDir)) {
                if (entry.path().extension() == ".txt") {
                    std::string stem = entry.path().stem().string();
                    if (ImGui::Selectable(stem.c_str())) {
                        strncpy(buf, stem.c_str(), sizeof(buf) - 1);
                        buf[sizeof(buf) - 1] = '\0';
                    }
                }
            }
        } catch (...) {}
        ImGui::EndChild();
        ImGui::Spacing();
        ImGui::Text("Filename (without .txt):");
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##loadname", buf, sizeof(buf));
        ImGui::Spacing();
        if (ImGui::Button("Load", ImVec2(100, 0))) {
            if (buf[0] != '\0') {
                std::string fname = std::string(buf) + ".txt";
                error.clear();
                bool ok = SceneSerializer::load((exeDir / fname).string(), meshCache, texCache, archCache, objects, spawnOut, ids);
                if (ok) spawnLoaded = true;
                if (!ok) {
                    error = "File not found: " + fname;
                } else {
                    std::string missing, missingArch;
                    for (auto& obj : objects) {
                        if (obj.mesh && obj.mesh->vao == 0)
                            missing += "\n  " + obj.meshPath;
                        if (obj.archetype && !obj.archetype->found &&
                            missingArch.find(obj.archetypeName + ".arch") == std::string::npos)
                            missingArch += "\n  " + obj.archetypeName + ".arch";
                    }
                    if (!missing.empty())
                        error = "Missing FBX (objects won't render):" + missing;
                    if (!missingArch.empty())
                        error += (error.empty() ? "" : "\n") +
                                 std::string("Missing archetypes (instances use defaults):") + missingArch;
                }
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
};

struct AddDialog {
    char fbxBuf[128]  = "";
    char texBuf[128]  = "";
    char labelBuf[64] = "";
    bool wantOpen_    = false;

    void open() { wantOpen_ = true; }

    void draw(MeshCache& meshCache, TextureCache& texCache,
              std::vector<SceneObject>& objects,
              glm::vec3 playerPos, const std::filesystem::path& exeDir)
    {
        if (wantOpen_) { ImGui::OpenPopup("Add Object##dlg"); wantOpen_ = false; }
        if (!ImGui::BeginPopupModal("Add Object##dlg", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Select Mesh:");
        ImGui::BeginChild("##fbxlist", ImVec2(260, 150), true);
        fileListItems(exeDir, {".fbx", ".obj"}, fbxBuf,
            [&](const std::string& fname) {
                strncpy(fbxBuf, fname.c_str(), sizeof(fbxBuf) - 1);
                fbxBuf[sizeof(fbxBuf) - 1] = '\0';
                std::string stem = std::filesystem::path(fname).stem().string();
                strncpy(labelBuf, stem.c_str(), sizeof(labelBuf) - 1);
                labelBuf[sizeof(labelBuf) - 1] = '\0';
            });
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::Text("Select Texture:");
        ImGui::BeginChild("##texlist", ImVec2(260, 100), true);
        fileListItems(exeDir, {".jpg", ".jpeg", ".png"}, texBuf,
            [&](const std::string& fname) {
                strncpy(texBuf, fname.c_str(), sizeof(texBuf) - 1);
                texBuf[sizeof(texBuf) - 1] = '\0';
            });
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::Text("Label:");
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##addlabel", labelBuf, sizeof(labelBuf));

        ImGui::Spacing();
        bool noSel = (fbxBuf[0] == '\0');
        if (noSel) ImGui::BeginDisabled();
        if (ImGui::Button("Add", ImVec2(100, 0))) {
            SceneObject obj;
            obj.meshPath = fbxBuf;
            obj.texPath  = texBuf[0] ? texBuf : "bricks_color.jpg";
            {
                std::string base = labelBuf[0] ? labelBuf : obj.meshPath;
                obj.label = base;
                int suffix = 2; bool clash;
                do {
                    clash = false;
                    for (auto& e : objects) if (e.label == obj.label) { clash = true; break; }
                    if (clash) obj.label = base + " " + std::to_string(suffix++);
                } while (clash);
            }
            obj.mesh         = &meshCache.get((exeDir / obj.meshPath).string());
            obj.tex          = &texCache.get((exeDir / obj.texPath).string());
            obj.diffuseColor = obj.mesh->defaultDiffuse;
            obj.pos          = playerPos;
            obj.rot     = glm::vec3(90.0f, 0.0f, 0.0f);
            obj.scale   = glm::vec3(1.0f);
            obj.texTile = 1.0f;
            obj.rebuildTransform();
            objects.push_back(std::move(obj));
            fbxBuf[0] = texBuf[0] = labelBuf[0] = '\0';
            ImGui::CloseCurrentPopup();
        }
        if (noSel) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) {
            fbxBuf[0] = texBuf[0] = labelBuf[0] = '\0';
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
};

struct SpawnDialog {
    glm::vec3 editPos   = {};
    bool      wantOpen_ = false;

    void open(glm::vec3 current) {
        editPos   = current;
        wantOpen_ = true;
    }

    // Returns true if the user confirmed a new spawn position.
    bool draw(glm::vec3& spawnPos, glm::vec3 playerPos) {
        if (wantOpen_) { ImGui::OpenPopup("Set Spawn##dlg"); wantOpen_ = false; }
        if (!ImGui::BeginPopupModal("Set Spawn##dlg", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize)) return false;
        ImGui::Text("Spawn position:");
        ImGui::DragFloat("X##sp", &editPos.x, 0.1f);
        ImGui::DragFloat("Y##sp", &editPos.y, 0.1f);
        ImGui::DragFloat("Z##sp", &editPos.z, 0.1f);
        ImGui::Spacing();
        if (ImGui::Button("Use Player Position")) editPos = playerPos;
        ImGui::Spacing();
        bool confirmed = false;
        if (ImGui::Button("Set", ImVec2(100, 0))) {
            spawnPos  = editPos;
            confirmed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return confirmed;
    }
};
