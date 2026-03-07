#pragma once
#include <imgui.h>
#include <vector>
#include <map>
#include <cstring>
#include <filesystem>
#include "SceneObject.hpp"
#include "TextureCache.hpp"

struct SceneEditor {
    int selectedIdx_     = -1;
    int editingLabelIdx_ = -1;

    // Undo — single-level snapshot; written before delete and paste; restored by Ctrl+Z in SceneUI.
    std::vector<SceneObject> undoObjects_;
    bool                     hasUndo_ = false;

    void draw(SceneObject& platform,
              std::vector<SceneObject>& objects,
              TextureCache& texCache,
              const std::filesystem::path& exeDir) {
        // ── Ground platform — always shown first, cannot be deleted ──────────
        ImGui::PushID(-1);
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.25f, 0.35f, 0.25f, 1.0f));
        bool platOpen = ImGui::CollapsingHeader(platform.label.c_str());
        ImGui::PopStyleColor();
        if (platOpen) {
            bool changed = false;
            ImGui::Indent();
            if (ImGui::TreeNode("Position")) {
                changed |= ImGui::DragFloat("X##pos", &platform.pos.x, 0.1f);
                changed |= ImGui::DragFloat("Y##pos", &platform.pos.y, 0.1f);
                changed |= ImGui::DragFloat("Z##pos", &platform.pos.z, 0.1f);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Rotation")) {
                changed |= ImGui::DragFloat("X##rot", &platform.rot.x, 1.0f);
                changed |= ImGui::DragFloat("Y##rot", &platform.rot.y, 1.0f);
                changed |= ImGui::DragFloat("Z##rot", &platform.rot.z, 1.0f);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Scale")) {
                changed |= ImGui::DragFloat("X##scl", &platform.scale.x, 0.01f, 0.01f, 100.0f);
                changed |= ImGui::DragFloat("Y##scl", &platform.scale.y, 0.01f, 0.01f, 100.0f);
                changed |= ImGui::DragFloat("Z##scl", &platform.scale.z, 0.01f, 0.01f, 100.0f);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Texture")) {
                ImGui::DragFloat("Tile##tex", &platform.texTile, 0.1f, 0.01f, 64.0f);
                ImGui::Text("Color: %s", platform.texPath.empty() ? "(none)" : platform.texPath.c_str());
                ImGui::BeginChild("##ptexswap", ImVec2(0.0f, 80.0f), true);
                try {
                    for (auto& entry : std::filesystem::directory_iterator(exeDir)) {
                        auto ext = entry.path().extension().string();
                        if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") {
                            std::string fname = entry.path().filename().string();
                            bool isCurrent = (fname == platform.texPath);
                            if (ImGui::Selectable(fname.c_str(), isCurrent)) {
                                platform.texPath = fname;
                                platform.tex = &texCache.get((exeDir / fname).string());
                            }
                        }
                    }
                } catch (...) {}
                ImGui::EndChild();
                ImGui::Spacing();
                ImGui::Text("Normal Map: %s", platform.normalTexPath.empty() ? "(default)" : platform.normalTexPath.c_str());
                ImGui::BeginChild("##pnormswap", ImVec2(0.0f, 80.0f), true);
                if (ImGui::Selectable("(default)", platform.normalTexPath.empty()))
                    { platform.normalTexPath.clear(); platform.normalTex = nullptr; }
                try {
                    for (auto& entry : std::filesystem::directory_iterator(exeDir)) {
                        auto ext = entry.path().extension().string();
                        if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") {
                            std::string fname = entry.path().filename().string();
                            bool isCurrent = (fname == platform.normalTexPath);
                            if (ImGui::Selectable(fname.c_str(), isCurrent)) {
                                platform.normalTexPath = fname;
                                platform.normalTex = &texCache.get((exeDir / fname).string());
                            }
                        }
                    }
                } catch (...) {}
                ImGui::EndChild();
                ImGui::TreePop();
            }
            ImGui::Unindent();
            if (changed) platform.rebuildTransform();
        }
        ImGui::PopID();

        ImGui::Separator();

        bool wantDelete = false;

        // Pre-pass: collect group → [object indices], preserving vector order within each group.
        std::map<std::string, std::vector<int>> groups;
        std::vector<int> ungrouped;
        for (int i = 0; i < (int)objects.size(); ++i) {
            if (!objects[i].groupName.empty())
                groups[objects[i].groupName].push_back(i);
            else
                ungrouped.push_back(i);
        }

        // ── Groups ───────────────────────────────────────────────────────────
        for (auto& [gname, indices] : groups) {
            ImGui::PushID(gname.c_str());
            if (editingGroupName_ == gname) {
                // Rename mode — show InputText instead of header
                if (focusGroupRename_) { ImGui::SetKeyboardFocusHere(); focusGroupRename_ = false; }
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                bool entered     = ImGui::InputText("##grpname", groupNameBuf_, sizeof(groupNameBuf_),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
                bool deactivated = ImGui::IsItemDeactivated();
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                    editingGroupName_.clear();
                } else if (entered || deactivated) {
                    std::string newName = groupNameBuf_;
                    if (!newName.empty() && newName != gname)
                        for (int i : indices) objects[i].groupName = newName;
                    editingGroupName_.clear();
                }
            } else {
                std::string hdr = gname + "  (" + std::to_string(indices.size()) + ")";
                ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.22f, 0.22f, 0.45f, 1.0f));
                bool gOpen = ImGui::CollapsingHeader(hdr.c_str());
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                    editingGroupName_ = gname;
                    strncpy(groupNameBuf_, gname.c_str(), sizeof(groupNameBuf_) - 1);
                    groupNameBuf_[sizeof(groupNameBuf_) - 1] = '\0';
                    focusGroupRename_ = true;
                }
                if (gOpen) {
                    ImGui::Indent();
                    for (int i : indices) renderObj_(i, objects, texCache, exeDir, wantDelete);
                    ImGui::Unindent();
                }
            }
            ImGui::PopID();
        }

        // ── Ungrouped objects ────────────────────────────────────────────────
        for (int i : ungrouped) renderObj_(i, objects, texCache, exeDir, wantDelete);

        if (wantDelete)
            ImGui::OpenPopup("Delete?##confirm");

        if (ImGui::BeginPopupModal("Delete?##confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (pendingDeleteIdx_ >= 0 && pendingDeleteIdx_ < (int)objects.size())
                ImGui::Text("Delete \"%s\"?", objects[pendingDeleteIdx_].label.c_str());
            ImGui::Separator();
            if (ImGui::Button("Yes", ImVec2(80, 0))) {
                if (pendingDeleteIdx_ >= 0 && pendingDeleteIdx_ < (int)objects.size()) {
                    undoObjects_ = objects;
                    hasUndo_     = true;
                    objects.erase(objects.begin() + pendingDeleteIdx_);
                    if (selectedIdx_ == pendingDeleteIdx_)         selectedIdx_ = -1;
                    else if (selectedIdx_ > pendingDeleteIdx_)     --selectedIdx_;
                    if (editingLabelIdx_ == pendingDeleteIdx_)     editingLabelIdx_ = -1;
                    else if (editingLabelIdx_ > pendingDeleteIdx_) --editingLabelIdx_;
                    if (groupEditIdx_ == pendingDeleteIdx_)        groupEditIdx_ = -1;
                    else if (groupEditIdx_ > pendingDeleteIdx_)    --groupEditIdx_;
                }
                pendingDeleteIdx_ = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(80, 0))) {
                pendingDeleteIdx_ = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

private:
    int  pendingDeleteIdx_  = -1;
    char labelEditBuf_[128] = "";
    bool focusLabelEdit_    = false;
    int  groupEditIdx_      = -1;
    char groupEditBuf_[64]  = "";
    bool focusGroupEdit_    = false;
    std::string editingGroupName_;
    char groupNameBuf_[64]  = "";
    bool focusGroupRename_  = false;

    void renderObj_(int i,
                    std::vector<SceneObject>& objects,
                    TextureCache& texCache,
                    const std::filesystem::path& exeDir,
                    bool& wantDelete)
    {
        auto& obj = objects[i];
        ImGui::PushID(i);

        if (ImGui::SmallButton("-")) {
            pendingDeleteIdx_ = i;
            wantDelete = true;
        }
        ImGui::SameLine();

        if (i == editingLabelIdx_) {
            if (focusLabelEdit_) { ImGui::SetKeyboardFocusHere(); focusLabelEdit_ = false; }
            bool clash = labelClash_(objects, i);
            if (clash)
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.55f, 0.1f, 0.1f, 1.0f));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            bool entered     = ImGui::InputText("##rename", labelEditBuf_,
                                                sizeof(labelEditBuf_),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
            bool deactivated = ImGui::IsItemDeactivated();
            if (clash) ImGui::PopStyleColor();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                editingLabelIdx_ = -1;
            } else if (entered || deactivated) {
                if (!clash) commitRename_(objects, i);
            }
        } else {
            bool isSelected = (i == selectedIdx_);
            if (isSelected)
                ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
            bool open = ImGui::CollapsingHeader(obj.label.c_str());
            if (isSelected) ImGui::PopStyleColor();

            if (ImGui::IsItemClicked()) selectedIdx_ = i;
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                editingLabelIdx_ = i;
                strncpy(labelEditBuf_, obj.label.c_str(), sizeof(labelEditBuf_) - 1);
                labelEditBuf_[sizeof(labelEditBuf_) - 1] = '\0';
                focusLabelEdit_ = true;
            }

            if (open) {
                bool changed = false;
                ImGui::Indent();

                if (ImGui::TreeNode("Position")) {
                    changed |= ImGui::DragFloat("X##pos", &obj.pos.x, 0.1f);
                    changed |= ImGui::DragFloat("Y##pos", &obj.pos.y, 0.1f);
                    changed |= ImGui::DragFloat("Z##pos", &obj.pos.z, 0.1f);
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Rotation")) {
                    changed |= ImGui::DragFloat("X##rot", &obj.rot.x, 1.0f);
                    changed |= ImGui::DragFloat("Y##rot", &obj.rot.y, 1.0f);
                    changed |= ImGui::DragFloat("Z##rot", &obj.rot.z, 1.0f);
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Scale")) {
                    changed |= ImGui::DragFloat("X##scl", &obj.scale.x, 0.01f, 0.01f, 100.0f);
                    changed |= ImGui::DragFloat("Y##scl", &obj.scale.y, 0.01f, 0.01f, 100.0f);
                    changed |= ImGui::DragFloat("Z##scl", &obj.scale.z, 0.01f, 0.01f, 100.0f);
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Texture")) {
                    ImGui::DragFloat("Tile##tex", &obj.texTile, 0.1f, 0.01f, 64.0f);
                    ImGui::Text("Color: %s", obj.texPath.empty() ? "(none)" : obj.texPath.c_str());
                    ImGui::BeginChild("##texswap", ImVec2(0.0f, 80.0f), true);
                    try {
                        for (auto& entry : std::filesystem::directory_iterator(exeDir)) {
                            auto ext = entry.path().extension().string();
                            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") {
                                std::string fname = entry.path().filename().string();
                                bool isCurrent = (fname == obj.texPath);
                                if (ImGui::Selectable(fname.c_str(), isCurrent)) {
                                    obj.texPath = fname;
                                    obj.tex = &texCache.get((exeDir / fname).string());
                                }
                            }
                        }
                    } catch (...) {}
                    ImGui::EndChild();
                    ImGui::Spacing();
                    ImGui::Text("Normal Map: %s", obj.normalTexPath.empty() ? "(default)" : obj.normalTexPath.c_str());
                    ImGui::BeginChild("##normswap", ImVec2(0.0f, 80.0f), true);
                    if (ImGui::Selectable("(default)", obj.normalTexPath.empty()))
                        { obj.normalTexPath.clear(); obj.normalTex = nullptr; }
                    try {
                        for (auto& entry : std::filesystem::directory_iterator(exeDir)) {
                            auto ext = entry.path().extension().string();
                            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") {
                                std::string fname = entry.path().filename().string();
                                bool isCurrent = (fname == obj.normalTexPath);
                                if (ImGui::Selectable(fname.c_str(), isCurrent)) {
                                    obj.normalTexPath = fname;
                                    obj.normalTex = &texCache.get((exeDir / fname).string());
                                }
                            }
                        }
                    } catch (...) {}
                    ImGui::EndChild();
                    ImGui::TreePop();
                }
                ImGui::Checkbox("Collidable", &obj.collidable);

                // Group assignment — Enter to commit, Esc to cancel, click-away commits.
                ImGui::Text("Group:");
                ImGui::SameLine();
                if (groupEditIdx_ == i) {
                    if (focusGroupEdit_) { ImGui::SetKeyboardFocusHere(); focusGroupEdit_ = false; }
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                    bool entered     = ImGui::InputText("##grp", groupEditBuf_, sizeof(groupEditBuf_),
                                                        ImGuiInputTextFlags_EnterReturnsTrue);
                    bool deactivated = ImGui::IsItemDeactivated();
                    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                        groupEditIdx_ = -1;
                    } else if (entered || deactivated) {
                        obj.groupName = groupEditBuf_;
                        groupEditIdx_ = -1;
                    }
                } else {
                    ImGui::TextDisabled("%s", obj.groupName.empty() ? "(none)" : obj.groupName.c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Set##grp")) {
                        groupEditIdx_ = i;
                        strncpy(groupEditBuf_, obj.groupName.c_str(), sizeof(groupEditBuf_) - 1);
                        groupEditBuf_[sizeof(groupEditBuf_) - 1] = '\0';
                        focusGroupEdit_ = true;
                    }
                }

                ImGui::Unindent();
                if (changed) obj.rebuildTransform();
            }
        }
        ImGui::PopID();
    }

    bool labelClash_(const std::vector<SceneObject>& objects, int i) const {
        std::string name = labelEditBuf_;
        for (int j = 0; j < (int)objects.size(); ++j)
            if (j != i && objects[j].label == name) return true;
        return false;
    }

    // Commits the rename for item i; silently keeps original on name clash.
    // Guard against double-commit (Enter fires both EnterReturnsTrue and IsItemDeactivated).
    void commitRename_(std::vector<SceneObject>& objects, int i) {
        if (editingLabelIdx_ != i) return;
        if (labelEditBuf_[0] != '\0') {
            std::string newLabel = labelEditBuf_;
            if (newLabel != objects[i].label) {
                bool clash = false;
                for (int j = 0; j < (int)objects.size(); ++j)
                    if (j != i && objects[j].label == newLabel) { clash = true; break; }
                if (!clash) objects[i].label = newLabel;
            }
        }
        editingLabelIdx_ = -1;
    }
};
