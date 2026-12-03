#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "scene/SceneObject.hpp"

// ── Archetypes ────────────────────────────────────────────────────────────────
// Data-driven object types with single inheritance (like Unity prefab variants /
// Godot inherited scenes / HPL .ent files). An archetype sets some fields; the
// rest inherit from its parent, then from engine defaults (SceneObject{}).
// Instances (SceneObjects with `archetype` set) inherit every field they don't
// override (see SceneObject::overrideMask).
//
// Values are resolved on change, not per frame: resolve() writes the final values
// into the instance's ordinary fields, so rendering, collision and picking never
// look at archetypes.

// One bit per field an archetype can set and an instance can override.
// Per-instance-only fields (id, label, groupName, pos) are deliberately absent.
namespace ArchField {
enum : uint32_t {
    Type       = 1u << 0,   // archetype-only; instances can't override it
    Mesh       = 1u << 1,
    Tex        = 1u << 2,
    NormalTex  = 1u << 3,
    Rot        = 1u << 4,
    Scale      = 1u << 5,
    Tile       = 1u << 6,
    Collidable = 1u << 7,
    FlatColor  = 1u << 8,
    Diffuse    = 1u << 9,
    Intensity  = 1u << 10,

    All        = (1u << 11) - 1,
    Overridable = All & ~Type,
};
} // namespace ArchField

struct Archetype {
    std::string name;                   // file stem: "coin" for coin.arch
    std::string parentName;             // as written in the file ("" = root)
    const Archetype* parent = nullptr;  // non-owning, into ArchetypeCache; nullptr if root/missing/cycle
    bool        found = false;          // false if the .arch file couldn't be read

    uint32_t    defined = 0;            // ArchField bits this file sets
    SceneObject values;                 // field values; only bits in `defined` are meaningful
    std::map<std::string, std::string> vars;   // var.* entries from this file only

    // Look up a custom variable, walking up the parent chain (child wins).
    const std::string* findVar(const std::string& key) const {
        for (const Archetype* a = this; a; a = a->parent) {
            auto it = a->vars.find(key);
            if (it != a->vars.end()) return &it->second;
        }
        return nullptr;
    }

    // All variables with inheritance applied (child entries replace parent ones).
    std::map<std::string, std::string> allVars() const {
        std::vector<const Archetype*> chain;
        for (const Archetype* a = this; a; a = a->parent) chain.push_back(a);
        std::map<std::string, std::string> out;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            for (auto& [k, v] : (*it)->vars) out[k] = v;
        return out;
    }
};

// Copy the fields selected by `mask` from `src` to `dst`. This is the single list
// of archetype-controlled fields; add a branch here (and an ArchField bit, the
// parser key in ArchetypeCache, and UndoHistory::sameObj) when adding a field.
inline void copyArchFields(SceneObject& dst, const SceneObject& src, uint32_t mask) {
    namespace AF = ArchField;
    if (mask & AF::Type)       dst.type           = src.type;
    if (mask & AF::Mesh)     { dst.meshPath       = src.meshPath;      dst.mesh      = src.mesh; }
    if (mask & AF::Tex)      { dst.texPath        = src.texPath;       dst.tex       = src.tex; }
    if (mask & AF::NormalTex){ dst.normalTexPath  = src.normalTexPath; dst.normalTex = src.normalTex; }
    if (mask & AF::Rot)        dst.rot            = src.rot;
    if (mask & AF::Scale)      dst.scale          = src.scale;
    if (mask & AF::Tile)       dst.texTile        = src.texTile;
    if (mask & AF::Collidable) dst.collidable     = src.collidable;
    if (mask & AF::FlatColor)  dst.useVertexColor = src.useVertexColor;
    if (mask & AF::Diffuse)    dst.diffuseColor   = src.diffuseColor;
    if (mask & AF::Intensity)  dst.lightIntensity = src.lightIntensity;
}

// The fully inherited field values of an archetype: engine defaults, then each
// archetype from the root down to `arch`.
inline SceneObject archetypeDefaults(const Archetype& arch) {
    std::vector<const Archetype*> chain;
    for (const Archetype* a = &arch; a; a = a->parent) chain.push_back(a);
    SceneObject base;   // engine defaults
    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        copyArchFields(base, (*it)->values, (*it)->defined);
    return base;
}

// Write inherited values into every field `obj` doesn't override, then rebuild
// its transform. No-op for plain objects (archetype == nullptr).
inline void resolve(SceneObject& obj) {
    if (!obj.archetype) return;
    SceneObject base = archetypeDefaults(*obj.archetype);
    copyArchFields(obj, base, ArchField::All & ~(obj.overrideMask & ArchField::Overridable));
    obj.rebuildTransform();
}

// Re-resolve every instance of `arch` or of any archetype inheriting from it.
// Call after an archetype (or one of its ancestors) is reloaded/edited.
inline void resolveInstancesOf(std::vector<SceneObject>& objects, const Archetype& arch) {
    for (auto& o : objects) {
        for (const Archetype* a = o.archetype; a; a = a->parent)
            if (a == &arch) { resolve(o); break; }
    }
}
