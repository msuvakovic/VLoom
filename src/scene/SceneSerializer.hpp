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
#include "scene/ParseUtil.hpp"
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
        f << "pos=";  v3(obj.pos);
        for (auto& fi : kArchFields)
            if (w & fi.bit) f << fi.key << '=' << formatArchField(obj, fi.bit) << '\n';
        if (!inst && !light)    f << "group="      << obj.groupName << '\n';   // plain meshes: always, as before
        else if (!obj.groupName.empty()) f << "group=" << obj.groupName << '\n';
        f << '\n';
    }

    std::cout << "Scene saved: " << filePath << " (" << objects.size() << " objects)\n";
    return true;
}

// Cheap check that a file is a VLoom scene: it must contain an [object]/[platform]
// section or a top-level spawn=/nextId= line. Lets the Load dialog hide (and load()
// refuse) unrelated .txt files like CMakeCache.txt instead of wiping the scene.
inline bool isSceneFile(const std::string& filePath) {
    std::ifstream f(filePath);
    if (!f) return false;
    std::string line;
    for (int n = 0; n < 200 && std::getline(f, line); ++n) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "[object]" || line == "[platform]" ||
            line.rfind("spawn=", 0) == 0 || line.rfind("nextId=", 0) == 0) return true;
    }
    return false;
}

enum class LoadResult { Ok, NotFound, NotAScene };

inline LoadResult load(const std::string& filePath,
                 MeshCache& meshCache, TextureCache& texCache, ArchetypeCache& archCache,
                 std::vector<SceneObject>& objects,
                 glm::vec3& spawnPos, IdAllocator& ids) {
    namespace AF = ArchField;
    std::ifstream f(filePath);
    if (!f) { std::cerr << "Scene load failed: " << filePath << '\n'; return LoadResult::NotFound; }
    // Validate *before* objects.clear() so a wrong file never wipes the scene.
    if (!isSceneFile(filePath)) {
        std::cerr << "Not a VLoom scene: " << filePath << '\n';
        return LoadResult::NotAScene;
    }

    // Assets sit next to the scene file (= exe dir).
    std::filesystem::path dir = std::filesystem::path(filePath).parent_path();

    // Fields parse straight into a SceneObject; `seen` records which ArchField
    // keys the file set (= the instance's overrides, for archetype instances).
    struct Pending {
        SceneObject obj;
        uint32_t    seen = 0;
        std::string archetype;
        bool        active  = false;
    } cur;

    auto flush = [&]() {
        if (!cur.active) return;
        SceneObject& obj = cur.obj;
        bindArchAssets(obj, cur.seen, meshCache, texCache, dir);

        if (!cur.archetype.empty()) {
            // Archetype instance: file fields are the overrides; the rest inherit.
            obj.archetypeName = cur.archetype;
            obj.archetype     = &archCache.get(cur.archetype);
            obj.overrideMask  = cur.seen & AF::Overridable;
            resolve(obj);
        } else if (obj.type == SceneObject::Type::PointLight) {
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
            if      (key == "spawn")  spawnPos = Parse::vec3(val);
            else if (key == "nextId") ids.raiseTo(Parse::u32(val));
            continue;
        }

        SceneObject& o = cur.obj;
        if      (key == "archetype") { cur.archetype = val; }
        else if (key == "id")        { o.id        = Parse::u32(val); }
        else if (key == "label")     { o.label     = val; }
        else if (key == "group")     { o.groupName = val; }
        else if (key == "pos")       { o.pos       = Parse::vec3(val); }
        else cur.seen |= parseArchField(o, key, val);   // type, mesh, tex, rot, ... (unknown keys ignored)
    }
    flush(); // last object

    std::cout << "Scene loaded: " << filePath << " (" << objects.size() << " objects)\n";
    ids.ensure(objects);   // legacy files without id= get IDs now
    return LoadResult::Ok;
}

} // namespace SceneSerializer
