#pragma once
#include <string>
#include <cstdlib>
#include <vector>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <iostream>
#include "scene/SceneObject.hpp"
#include "scene/ObjectIds.hpp"
#include "scene/Archetype.hpp"
#include "scene/ArchetypeCache.hpp"
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

// Simple INI-style scene format:
//   spawn=x y z       — player spawn point (top-level, before any section)
//   nextId=N          — ID allocator high-water mark (top-level); IDs are never reused
//   [platform]        — legacy (pre-modular-ground) files only; loaded as a regular [object]
//   [object]          — one per scene object
//
// Plain object (full field list, as always):
//   id=3  label=Ramp  mesh=ramp1.fbx  tex=bricks_color.jpg  pos=10 0 10  rot=0 0 0
//   scale=1 1 1  tile=1  collidable=1  flatColor=0  diffuse=1 1 1  normalTex=  group=
// Plain light:  type=light  id=  label=  pos=  diffuse=  intensity=  [group=]
// Archetype instance (delta — only what differs from the archetype):
//   archetype=coin  id=7  label=coin 2  pos=0 1 -10  [group=]  [any overridden field]
//
// All asset values are basenames relative to the scene file's directory
// (which is always the executable directory, same as the archetypes).

namespace SceneSerializer {

// Lenient parses: malformed input gives 0 / false instead of throwing.
inline uint32_t parseU32(const std::string& s) {
    char* end = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &end, 10);
    return (end == s.c_str()) ? 0u : (uint32_t)v;
}
inline float parseF(const std::string& s) {
    std::istringstream ss(s); float f = 0.0f; ss >> f; return f;
}
inline glm::vec3 parseVec3(const std::string& s) {
    std::istringstream ss(s); glm::vec3 v(0.0f); ss >> v.x >> v.y >> v.z; return v;
}
inline bool parseBool(const std::string& s) { return parseU32(s) != 0; }

inline bool save(const std::string& filePath,
                 const std::vector<SceneObject>& objects,
                 glm::vec3 spawnPos, const IdAllocator& ids) {
    namespace AF = ArchField;
    std::ofstream f(filePath);
    if (!f) { std::cerr << "Scene save failed: " << filePath << '\n'; return false; }

    auto v3 = [&](const glm::vec3& v) { f << v.x << ' ' << v.y << ' ' << v.z << '\n'; };

    f << "spawn=";  v3(spawnPos);
    f << "nextId=" << ids.next() << '\n';
    f << '\n';

    for (const auto& obj : objects) {
        const bool inst  = !obj.archetypeName.empty();
        const bool light = obj.type == SceneObject::Type::PointLight;

        // Which fields to write. Instances: only overrides, computed here from the
        // current values (doesn't depend on syncOverrides having run this frame).
        uint32_t w;
        if (inst)
            w = (obj.archetype ? diffArchFields(obj, archetypeDefaults(*obj.archetype))
                               : obj.overrideMask) & AF::Overridable;
        else if (light)
            w = AF::Diffuse | AF::Intensity;
        else
            w = AF::Mesh | AF::Tex | AF::Rot | AF::Scale | AF::Tile | AF::Collidable |
                AF::FlatColor | AF::Diffuse | AF::NormalTex;

        f << "[object]\n";
        if (inst)       f << "archetype=" << obj.archetypeName << '\n';
        else if (light) f << "type=light\n";
        f << "id="    << obj.id    << '\n';
        f << "label=" << obj.label << '\n';
        if (w & AF::Mesh)       f << "mesh="       << obj.meshPath << '\n';
        if (w & AF::Tex)        f << "tex="        << obj.texPath  << '\n';
        f << "pos=";  v3(obj.pos);
        if (w & AF::Rot)      { f << "rot=";       v3(obj.rot); }
        if (w & AF::Scale)    { f << "scale=";     v3(obj.scale); }
        if (w & AF::Tile)       f << "tile="       << obj.texTile << '\n';
        if (w & AF::Collidable) f << "collidable=" << (obj.collidable ? 1 : 0) << '\n';
        if (w & AF::FlatColor)  f << "flatColor="  << (obj.useVertexColor ? 1 : 0) << '\n';
        if (w & AF::Diffuse)  { f << "diffuse=";   v3(obj.diffuseColor); }
        if (w & AF::Intensity)  f << "intensity="  << obj.lightIntensity << '\n';
        if (w & AF::NormalTex)  f << "normalTex="  << obj.normalTexPath << '\n';
        if (!inst && !light)    f << "group="      << obj.groupName << '\n';   // plain meshes: always, as before
        else if (!obj.groupName.empty()) f << "group=" << obj.groupName << '\n';
        f << '\n';
    }

    std::cout << "Scene saved: " << filePath << " (" << objects.size() << " objects)\n";
    return true;
}

inline bool load(const std::string& filePath,
                 MeshCache& meshCache, TextureCache& texCache, ArchetypeCache& archCache,
                 std::vector<SceneObject>& objects,
                 glm::vec3& spawnPos, IdAllocator& ids) {
    namespace AF = ArchField;
    std::ifstream f(filePath);
    if (!f) { std::cerr << "Scene load failed: " << filePath << '\n'; return false; }

    // Assets sit next to the scene file (= exe dir).
    std::filesystem::path dir = std::filesystem::path(filePath).parent_path();
    auto path = [&](const std::string& name) { return (dir / name).string(); };

    // Fields parse straight into a SceneObject; `seen` records which ArchField
    // keys the file set (= the instance's overrides, for archetype instances).
    struct Pending {
        SceneObject obj;
        uint32_t    seen = 0;
        std::string archetype;
        bool        isLight = false;
        bool        active  = false;
    } cur;

    auto flush = [&]() {
        if (!cur.active) return;
        SceneObject& obj = cur.obj;
        if ((cur.seen & AF::Mesh) && !obj.meshPath.empty())
            obj.mesh = &meshCache.get(path(obj.meshPath));
        if ((cur.seen & AF::Tex) && !obj.texPath.empty())
            obj.tex = &texCache.get(path(obj.texPath));
        if ((cur.seen & AF::NormalTex) && !obj.normalTexPath.empty())
            obj.normalTex = &texCache.get(path(obj.normalTexPath));

        if (!cur.archetype.empty()) {
            // Archetype instance: file fields are the overrides; the rest inherit.
            obj.archetypeName = cur.archetype;
            obj.archetype     = &archCache.get(cur.archetype);
            obj.overrideMask  = cur.seen & AF::Overridable;
            resolve(obj);
        } else if (cur.isLight) {
            obj.type       = SceneObject::Type::PointLight;
            obj.collidable = false;
        } else {
            if (obj.meshPath.empty()) { cur = {}; return; }   // plain mesh without a mesh: skip
            if (obj.label.empty()) obj.label = "Ground";      // legacy [platform] without a label
            obj.rebuildTransform();
        }
        objects.push_back(std::move(obj));
        cur = {};
    };

    objects.clear();
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // Legacy [platform] sections become ordinary objects (listed first, as before).
        if (line == "[platform]" || line == "[object]") { flush(); cur.active = true; continue; }

        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if (!cur.active) {   // top-level keys (before any section)
            if      (key == "spawn")  spawnPos = parseVec3(val);
            else if (key == "nextId") ids.raiseTo(parseU32(val));
            continue;
        }

        SceneObject& o = cur.obj;
        if      (key == "archetype")  { cur.archetype = val; }
        else if (key == "type")       { cur.isLight   = (val == "light"); }
        else if (key == "id")         { o.id          = parseU32(val); }
        else if (key == "label")      { o.label       = val; }
        else if (key == "group")      { o.groupName   = val; }
        else if (key == "pos")        { o.pos         = parseVec3(val); }
        else if (key == "mesh")       { o.meshPath       = val;             cur.seen |= AF::Mesh; }
        else if (key == "tex")        { o.texPath        = val;             cur.seen |= AF::Tex; }
        else if (key == "normalTex")  { o.normalTexPath  = val;             cur.seen |= AF::NormalTex; }
        else if (key == "rot")        { o.rot            = parseVec3(val);  cur.seen |= AF::Rot; }
        else if (key == "scale")      { o.scale          = parseVec3(val);  cur.seen |= AF::Scale; }
        else if (key == "tile")       { o.texTile        = parseF(val);     cur.seen |= AF::Tile; }
        else if (key == "collidable") { o.collidable     = parseBool(val);  cur.seen |= AF::Collidable; }
        else if (key == "flatColor")  { o.useVertexColor = parseBool(val);  cur.seen |= AF::FlatColor; }
        else if (key == "diffuse")    { o.diffuseColor   = parseVec3(val);  cur.seen |= AF::Diffuse; }
        else if (key == "intensity")  { o.lightIntensity = parseF(val);     cur.seen |= AF::Intensity; }
    }
    flush(); // last object

    std::cout << "Scene loaded: " << filePath << " (" << objects.size() << " objects)\n";
    ids.ensure(objects);   // legacy files without id= get IDs now
    return true;
}

} // namespace SceneSerializer
