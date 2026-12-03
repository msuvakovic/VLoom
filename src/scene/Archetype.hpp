#pragma once
#include <cstdint>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <filesystem>
#include "scene/SceneObject.hpp"
#include "scene/ParseUtil.hpp"
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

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

// Key used for each field in .arch and scene files, in canonical write order.
struct ArchFieldInfo { uint32_t bit; const char* key; };
inline constexpr ArchFieldInfo kArchFields[] = {
    { ArchField::Type,       "type"       }, { ArchField::Mesh,      "mesh"      },
    { ArchField::Tex,        "tex"        }, { ArchField::NormalTex, "normalTex" },
    { ArchField::Rot,        "rot"        }, { ArchField::Scale,     "scale"     },
    { ArchField::Tile,       "tile"       }, { ArchField::Collidable,"collidable"},
    { ArchField::FlatColor,  "flatColor"  }, { ArchField::Diffuse,   "diffuse"   },
    { ArchField::Intensity,  "intensity"  },
};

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

// ── The field table ──────────────────────────────────────────────────────────
// Every archetype-controlled field appears in exactly these places, all in this
// file: an ArchField bit, kArchFields (bit → file key), copyArchFields,
// diffArchFields, formatArchField, parseArchField, and bindArchAssets if it names
// an asset. Scene files, .arch files, undo, overrides and the editor's Apply /
// Create all go through these functions. (Editor only: add a revertButton_ next
// to the field's widget in SceneEditor.)

// Copy the fields selected by `mask` from `src` to `dst`.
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

// ArchField bits whose values differ between `a` and `b` (the comparison twin of
// copyArchFields — keep the two in sync). Meshes/textures compare by path.
inline uint32_t diffArchFields(const SceneObject& a, const SceneObject& b) {
    namespace AF = ArchField;
    uint32_t m = 0;
    if (a.type           != b.type)           m |= AF::Type;
    if (a.meshPath       != b.meshPath)       m |= AF::Mesh;
    if (a.texPath        != b.texPath)        m |= AF::Tex;
    if (a.normalTexPath  != b.normalTexPath)  m |= AF::NormalTex;
    if (a.rot            != b.rot)            m |= AF::Rot;
    if (a.scale          != b.scale)          m |= AF::Scale;
    if (a.texTile        != b.texTile)        m |= AF::Tile;
    if (a.collidable     != b.collidable)     m |= AF::Collidable;
    if (a.useVertexColor != b.useVertexColor) m |= AF::FlatColor;
    if (a.diffuseColor   != b.diffuseColor)   m |= AF::Diffuse;
    if (a.lightIntensity != b.lightIntensity) m |= AF::Intensity;
    return m;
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

// Recompute every instance's overrideMask from its current values: a field is
// overridden exactly when it differs from what the archetype chain gives it.
// Run once per frame (SceneUI::drawViewport), so any edit path — Scene window,
// gizmo, paste — marks overrides without per-widget code, and setting a field
// back to its inherited value makes it follow the archetype again.
inline void syncOverrides(std::vector<SceneObject>& objects) {
    std::map<const Archetype*, SceneObject> defaults;   // one archetypeDefaults() per archetype per call
    for (auto& o : objects) {
        if (!o.archetype) { o.overrideMask = 0; continue; }
        auto it = defaults.find(o.archetype);
        if (it == defaults.end()) it = defaults.emplace(o.archetype, archetypeDefaults(*o.archetype)).first;
        o.overrideMask = diffArchFields(o, it->second) & ArchField::Overridable;
    }
}

// Text value of one field as written in .arch / scene files (same formatting as
// SceneSerializer: vec3 = "x y z", bools = 0/1, floats via ostream).
inline std::string formatArchField(const SceneObject& o, uint32_t bit) {
    namespace AF = ArchField;
    std::ostringstream ss;
    auto v3 = [&](const glm::vec3& v) { ss << v.x << ' ' << v.y << ' ' << v.z; };
    switch (bit) {
        case AF::Type:       ss << (o.type == SceneObject::Type::PointLight ? "light" : "mesh"); break;
        case AF::Mesh:       ss << o.meshPath;       break;
        case AF::Tex:        ss << o.texPath;        break;
        case AF::NormalTex:  ss << o.normalTexPath;  break;
        case AF::Rot:        v3(o.rot);              break;
        case AF::Scale:      v3(o.scale);            break;
        case AF::Tile:       ss << o.texTile;        break;
        case AF::Collidable: ss << (o.collidable ? 1 : 0);     break;
        case AF::FlatColor:  ss << (o.useVertexColor ? 1 : 0); break;
        case AF::Diffuse:    v3(o.diffuseColor);     break;
        case AF::Intensity:  ss << o.lightIntensity; break;
        default: break;
    }
    return ss.str();
}

// Fields worth writing when turning a plain object into a new archetype: anything
// that differs from engine defaults, plus the mesh for mesh objects.
inline uint32_t archetypeFieldsFor(const SceneObject& o) {
    uint32_t m = diffArchFields(o, SceneObject{});
    if (o.type == SceneObject::Type::Mesh && !o.meshPath.empty()) m |= ArchField::Mesh;
    if (o.type == SceneObject::Type::PointLight)
        m &= ArchField::Type | ArchField::Diffuse | ArchField::Intensity;
    return m;
}

// Parse one `key=value` line into `o` if `key` is an archetype field. Returns the
// field's bit, or 0 if `key` isn't a field (caller handles id/label/pos/etc.).
// Asset fields only set the path; call bindArchAssets() afterwards.
inline uint32_t parseArchField(SceneObject& o, const std::string& key, const std::string& val) {
    namespace AF = ArchField;
    if (key == "type")       { o.type = (val == "light") ? SceneObject::Type::PointLight
                                                         : SceneObject::Type::Mesh;  return AF::Type; }
    if (key == "mesh")       { o.meshPath       = val;                 return AF::Mesh; }
    if (key == "tex")        { o.texPath        = val;                 return AF::Tex; }
    if (key == "normalTex")  { o.normalTexPath  = val;                 return AF::NormalTex; }
    if (key == "rot")        { o.rot            = Parse::vec3(val);    return AF::Rot; }
    if (key == "scale")      { o.scale          = Parse::vec3(val);    return AF::Scale; }
    if (key == "tile")       { o.texTile        = Parse::f32(val);     return AF::Tile; }
    if (key == "collidable") { o.collidable     = Parse::boolean(val); return AF::Collidable; }
    if (key == "flatColor")  { o.useVertexColor = Parse::boolean(val); return AF::FlatColor; }
    if (key == "diffuse")    { o.diffuseColor   = Parse::vec3(val);    return AF::Diffuse; }
    if (key == "intensity")  { o.lightIntensity = Parse::f32(val);     return AF::Intensity; }
    return 0;
}

// Resolve the asset paths named by `mask` into cache pointers (paths are relative
// to `dir`, the exe dir). Empty paths clear the pointer.
inline void bindArchAssets(SceneObject& o, uint32_t mask, MeshCache& meshes, TextureCache& textures,
                           const std::filesystem::path& dir) {
    namespace AF = ArchField;
    if (mask & AF::Mesh)
        o.mesh = o.meshPath.empty() ? nullptr : &meshes.get((dir / o.meshPath).string());
    if (mask & AF::Tex)
        o.tex = o.texPath.empty() ? nullptr : &textures.get((dir / o.texPath).string());
    if (mask & AF::NormalTex)
        o.normalTex = o.normalTexPath.empty() ? nullptr : &textures.get((dir / o.normalTexPath).string());
}
