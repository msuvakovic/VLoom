#pragma once
#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>
#include "editor/EditorWidgets.hpp"
#include <vector>
#include <map>
#include <algorithm>
#include <cstring>
#include <cctype>
#include <filesystem>
#include "scene/SceneObject.hpp"
#include "scene/Archetype.hpp"
#include "scene/ArchetypeCache.hpp"
#include "scene/ObjectIds.hpp"
#include "render/TextureCache.hpp"

struct SceneEditor {
    int selectedIdx_     = -1;
    int editingLabelIdx_ = -1;
    bool revealSelected_ = false;   // set when selection comes from the viewport: opens its group once
    std::string archMessage_;       // result/error of the last archetype action (shown at the top)
    bool        archMessageIsError_ = false;


    void draw(std::vector<SceneObject>& objects,
              TextureCache& texCache,
              ArchetypeCache& archCache,
              const std::filesystem::path& exeDir) {
        bool wantDelete = false;

        if (!archMessage_.empty()) {
            ImGui::TextColored(archMessageIsError_ ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f)
                                                   : ImVec4(0.5f, 0.9f, 0.5f, 1.0f),
                               "%s", archMessage_.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("x##archmsg")) archMessage_.clear();
        }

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
                if (revealSelected_ &&
                    std::find(indices.begin(), indices.end(), selectedIdx_) != indices.end())
                    ImGui::SetNextItemOpen(true);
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

        revealSelected_ = false;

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

        archetypePopups_(objects, archCache);
    }

private:
    // ── Archetype editing ────────────────────────────────────────────────────
    enum class ArchAction { None, Apply, Create, Variant };
    ArchAction archAction_   = ArchAction::None;
    uint32_t   archTargetId_ = 0;       // stable ID, not an index (survives undo/delete while open)
    bool       wantArchPopup_ = false;
    char       archNameBuf_[64] = "";
    std::string archPopupError_;

    static constexpr ImVec4 kOverrideColor{0.45f, 0.75f, 1.0f, 1.0f};

    // "Rotation *###rot" when any of `bits` is overridden; the ### part keeps the ID stable.
    static std::string nodeLabel_(const SceneObject& obj, uint32_t bits, const char* name, const char* id) {
        bool ovr = obj.archetype && (obj.overrideMask & bits);
        return std::string(name) + (ovr ? " *" : "") + "###" + id;
    }

    // Small "revert" button after a widget whose field overrides the archetype.
    // Reverting copies the inherited value back; syncOverrides then clears the bit.
    static bool revertButton_(SceneObject& obj, uint32_t bits, const char* id) {
        if (!obj.archetype || !(obj.overrideMask & bits)) return false;
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, kOverrideColor);
        bool clicked = ImGui::SmallButton(id);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Overrides %s.arch - click to use the inherited value", obj.archetypeName.c_str());
        if (clicked) {
            copyArchFields(obj, archetypeDefaults(*obj.archetype), bits);
            obj.rebuildTransform();
        }
        return clicked;
    }

    // Buttons at the bottom of an expanded object.
    void archetypeActions_(int i, std::vector<SceneObject>& objects) {
        SceneObject& obj = objects[i];
        ImGui::Separator();
        auto request = [&](ArchAction a) {
            archAction_ = a; archTargetId_ = obj.id; wantArchPopup_ = true;
            archPopupError_.clear();
            std::string suggestion = (a == ArchAction::Variant) ? obj.archetypeName + "_variant" : obj.label;
            for (char& c : suggestion) if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) c = '_';
            strncpy(archNameBuf_, suggestion.c_str(), sizeof(archNameBuf_) - 1);
            archNameBuf_[sizeof(archNameBuf_) - 1] = '\0';
        };
        if (!obj.archetype) {
            if (ImGui::SmallButton("Create Archetype...")) request(ArchAction::Create);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Save this object's settings as a new .arch and make it an instance");
            return;
        }
        int n = 0;
        for (auto& fi : kArchFields) if (obj.overrideMask & fi.bit) ++n;
        if (n > 0) {
            ImGui::TextColored(kOverrideColor, "%d override%s", n, n == 1 ? "" : "s");
            ImGui::SameLine();
        }
        bool canApply = n > 0 && obj.archetype->found;
        if (!canApply) ImGui::BeginDisabled();
        if (ImGui::SmallButton("Apply to Archetype")) request(ArchAction::Apply);
        if (!canApply) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::SmallButton("Save as Variant...")) request(ArchAction::Variant);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("New archetype with parent=%s holding this object's overrides", obj.archetypeName.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Detach")) {
            obj.archetypeName.clear();   // keeps all current values; becomes a plain object
            obj.archetype    = nullptr;
            obj.overrideMask = 0;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Unlink from %s.arch (keeps current values)", obj.archetypeName.c_str());
    }

    void setMessage_(std::string msg, bool isError) { archMessage_ = std::move(msg); archMessageIsError_ = isError; }

    void archetypePopups_(std::vector<SceneObject>& objects, ArchetypeCache& archCache) {
        if (wantArchPopup_) {
            ImGui::OpenPopup(archAction_ == ArchAction::Apply ? "Apply to Archetype?##arch" : "Archetype Name##arch");
            wantArchPopup_ = false;
        }

        // Apply: write this instance's overrides into its .arch file.
        if (ImGui::BeginPopupModal("Apply to Archetype?##arch", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            int idx = indexOfId(objects, archTargetId_);
            if (idx < 0 || !objects[idx].archetype) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
            SceneObject& obj = objects[idx];
            ImGui::Text("Write these fields from \"%s\" into %s.arch?", obj.label.c_str(), obj.archetypeName.c_str());
            for (auto& fi : kArchFields)
                if (obj.overrideMask & fi.bit)
                    ImGui::BulletText("%s = %s", fi.key, formatArchField(obj, fi.bit).c_str());
            ImGui::TextDisabled("Every instance that doesn't override these fields will change.");
            ImGui::TextDisabled("Editing the .arch file can't be undone with Ctrl+Z.");
            ImGui::Separator();
            if (ImGui::Button("Apply", ImVec2(90, 0))) {
                std::string err;
                std::string name = obj.archetypeName;
                if (archCache.writeFields(name, obj, obj.overrideMask, err)) {
                    resolveInstancesOf(objects, archCache.get(name));
                    setMessage_("Updated " + name + ".arch", false);
                } else {
                    setMessage_("Apply failed: " + err, true);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(90, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        // Create / Variant: ask for a name, write a new .arch, convert the object.
        if (ImGui::BeginPopupModal("Archetype Name##arch", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            int idx = indexOfId(objects, archTargetId_);
            if (idx < 0) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
            SceneObject& obj = objects[idx];
            bool variant = archAction_ == ArchAction::Variant;
            if (variant) ImGui::Text("New archetype inheriting from %s.arch:", obj.archetypeName.c_str());
            else         ImGui::Text("New archetype from \"%s\":", obj.label.c_str());
            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            bool enter = ImGui::InputText("##archname", archNameBuf_, sizeof(archNameBuf_),
                                          ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("Saves %s.arch next to the executable", archNameBuf_);
            if (!archPopupError_.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", archPopupError_.c_str());
            ImGui::Separator();
            if (ImGui::Button("Create", ImVec2(90, 0)) || enter) {
                std::string name = archNameBuf_;
                std::string err;
                bool ok = variant
                    ? archCache.create(name, obj.archetypeName, obj, obj.overrideMask, err)
                    : archCache.create(name, "", obj, archetypeFieldsFor(obj), err);
                if (ok) {
                    obj.archetypeName = name;
                    obj.archetype     = &archCache.get(name);
                    obj.overrideMask  = 0;
                    resolve(obj);
                    setMessage_("Created " + name + ".arch", false);
                    ImGui::CloseCurrentPopup();
                } else {
                    archPopupError_ = err;   // keep the popup open so the name can be fixed
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(90, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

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
                ImGui::Indent();
                ImGui::TextDisabled("ID %u", obj.id);
                if (obj.archetype) {
                    ImGui::SameLine();
                    if (obj.archetype->found)
                        ImGui::TextDisabled("  archetype: %s", obj.archetypeName.c_str());
                    else
                        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                                           "  archetype: %s (missing)", obj.archetypeName.c_str());
                }

                if (obj.type == SceneObject::Type::PointLight) {
                    // ── Light properties ─────────────────────────────────────
                    ImGui::DragFloat("X##pos", &obj.pos.x, 0.1f);
                    ImGui::DragFloat("Y##pos", &obj.pos.y, 0.1f);
                    ImGui::DragFloat("Z##pos", &obj.pos.z, 0.1f);
                    ImGui::ColorEdit3("Color", glm::value_ptr(obj.diffuseColor));
                    revertButton_(obj, ArchField::Diffuse, "revert##lcol");
                    ImGui::DragFloat("Intensity", &obj.lightIntensity, 0.05f, 0.0f, 20.0f);
                    revertButton_(obj, ArchField::Intensity, "revert##lint");
                } else {
                    // ── Mesh properties ──────────────────────────────────────
                    bool changed = false;
                    if (ImGui::TreeNode("Position")) {
                        changed |= ImGui::DragFloat("X##pos", &obj.pos.x, 0.1f);
                        changed |= ImGui::DragFloat("Y##pos", &obj.pos.y, 0.1f);
                        changed |= ImGui::DragFloat("Z##pos", &obj.pos.z, 0.1f);
                        ImGui::TreePop();
                    }
                    namespace AF = ArchField;
                    // Labels use ### so the tree node ID stays stable when the
                    // override marker appears/disappears.
                    bool rotOpen = ImGui::TreeNode(nodeLabel_(obj, AF::Rot, "Rotation", "rot").c_str());
                    if (revertButton_(obj, AF::Rot, "revert##rot")) changed = true;
                    if (rotOpen) {
                        changed |= ImGui::DragFloat("X##rot", &obj.rot.x, 1.0f);
                        changed |= ImGui::DragFloat("Y##rot", &obj.rot.y, 1.0f);
                        changed |= ImGui::DragFloat("Z##rot", &obj.rot.z, 1.0f);
                        ImGui::TreePop();
                    }
                    bool sclOpen = ImGui::TreeNode(nodeLabel_(obj, AF::Scale, "Scale", "scl").c_str());
                    if (revertButton_(obj, AF::Scale, "revert##scl")) changed = true;
                    if (sclOpen) {
                        changed |= ImGui::DragFloat("X##scl", &obj.scale.x, 0.01f, 0.01f, 100.0f);
                        changed |= ImGui::DragFloat("Y##scl", &obj.scale.y, 0.01f, 0.01f, 100.0f);
                        changed |= ImGui::DragFloat("Z##scl", &obj.scale.z, 0.01f, 0.01f, 100.0f);
                        ImGui::TreePop();
                    }
                    const uint32_t texBits = AF::FlatColor | AF::Diffuse | AF::Tile | AF::Tex | AF::NormalTex;
                    if (ImGui::TreeNode(nodeLabel_(obj, texBits, "Texture", "tex").c_str())) {
                        ImGui::Checkbox("Flat Color", &obj.useVertexColor);
                        revertButton_(obj, AF::FlatColor, "revert##flat");
                        if (obj.useVertexColor) {
                            ImGui::SameLine();
                            ImGui::ColorEdit3("##diffuse", glm::value_ptr(obj.diffuseColor),
                                              ImGuiColorEditFlags_NoInputs);
                            revertButton_(obj, AF::Diffuse, "revert##diff");
                        }
                        ImGui::DragFloat("Tile##tex", &obj.texTile, 0.1f, 0.01f, 64.0f);
                        revertButton_(obj, AF::Tile, "revert##tile");
                        ImGui::Text("Color: %s", obj.texPath.empty() ? "(none)" : obj.texPath.c_str());
                        revertButton_(obj, AF::Tex, "revert##ctex");
                        ImGui::BeginChild("##texswap", ImVec2(0.0f, 80.0f), true);
                        fileListItems(exeDir, {".jpg", ".jpeg", ".png"}, obj.texPath,
                            [&](const std::string& fname) {
                                obj.texPath = fname;
                                obj.tex = &texCache.get((exeDir / fname).string());
                            });
                        ImGui::EndChild();
                        ImGui::Spacing();
                        ImGui::Text("Normal Map: %s", obj.normalTexPath.empty() ? "(default)" : obj.normalTexPath.c_str());
                        revertButton_(obj, AF::NormalTex, "revert##ntex");
                        ImGui::BeginChild("##normswap", ImVec2(0.0f, 80.0f), true);
                        if (ImGui::Selectable("(default)", obj.normalTexPath.empty()))
                            { obj.normalTexPath.clear(); obj.normalTex = nullptr; }
                        fileListItems(exeDir, {".jpg", ".jpeg", ".png"}, obj.normalTexPath,
                            [&](const std::string& fname) {
                                obj.normalTexPath = fname;
                                obj.normalTex = &texCache.get((exeDir / fname).string());
                            });
                        ImGui::EndChild();
                        ImGui::TreePop();
                    }
                    ImGui::Checkbox("Collidable", &obj.collidable);
                    revertButton_(obj, AF::Collidable, "revert##coll");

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
                    if (changed) obj.rebuildTransform();
                }

                archetypeActions_(i, objects);
                ImGui::Unindent();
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
