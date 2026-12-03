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
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

// Simple INI-style scene format:
//   spawn=x y z       — player spawn point (top-level, before any section)
//   nextId=N          — ID allocator high-water mark (top-level); IDs are never reused
//   id=N              — per-object stable ID (missing in old files → assigned on load)
//   [platform]        — legacy (pre-modular-ground) files only; loaded as a regular [object]
//   [object]          — one per scene object
//   label=Ramp
//   mesh=ramp1.fbx
//   tex=bricks_color.jpg
//   pos=10 0 10
//   rot=0 0 0
//   scale=1 1 1
//   tile=1
//
// All mesh/tex values are basenames relative to the scene file's directory
// (which is always the same as the executable directory).

namespace SceneSerializer {

// Lenient unsigned parse: malformed or missing numbers become 0 instead of throwing
// (an object with id 0 just gets a fresh ID from IdAllocator::ensure).
inline uint32_t parseU32(const std::string& s) {
    char* end = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &end, 10);
    return (end == s.c_str()) ? 0u : (uint32_t)v;
}

inline bool save(const std::string& filePath,
                 const std::vector<SceneObject>& objects,
                 glm::vec3 spawnPos, const IdAllocator& ids) {
    std::ofstream f(filePath);
    if (!f) { std::cerr << "Scene save failed: " << filePath << '\n'; return false; }

    f << "spawn=" << spawnPos.x << ' ' << spawnPos.y << ' ' << spawnPos.z << '\n';
    f << "nextId=" << ids.next() << '\n';
    f << '\n';

    auto writeObj = [&](const SceneObject& obj) {
        f << "[object]\n";
        if (obj.type == SceneObject::Type::PointLight) {
            f << "type=light\n";
            f << "id="        << obj.id << '\n';
            f << "label="     << obj.label << '\n';
            f << "pos="       << obj.pos.x << ' ' << obj.pos.y << ' ' << obj.pos.z << '\n';
            f << "diffuse="   << obj.diffuseColor.r << ' ' << obj.diffuseColor.g << ' ' << obj.diffuseColor.b << '\n';
            f << "intensity=" << obj.lightIntensity << '\n';
            f << '\n';
            return;
        }
        f << "id="    << obj.id    << '\n';
        f << "label=" << obj.label << '\n';
        f << "mesh="  << obj.meshPath << '\n';
        f << "tex="   << obj.texPath  << '\n';
        f << "pos="   << obj.pos.x   << ' ' << obj.pos.y   << ' ' << obj.pos.z   << '\n';
        f << "rot="   << obj.rot.x   << ' ' << obj.rot.y   << ' ' << obj.rot.z   << '\n';
        f << "scale=" << obj.scale.x << ' ' << obj.scale.y << ' ' << obj.scale.z << '\n';
        f << "tile="       << obj.texTile            << '\n';
        f << "collidable=" << (obj.collidable ? 1 : 0) << '\n';
        f << "flatColor="  << (obj.useVertexColor ? 1 : 0) << '\n';
        f << "diffuse="    << obj.diffuseColor.r << ' ' << obj.diffuseColor.g << ' ' << obj.diffuseColor.b << '\n';
        f << "normalTex="  << obj.normalTexPath       << '\n';
        f << "group="      << obj.groupName           << '\n';
        f << '\n';
    };

    for (const auto& obj : objects) writeObj(obj);

    std::cout << "Scene saved: " << filePath << " (" << objects.size() << " objects)\n";
    return true;
}

inline bool load(const std::string& filePath,
                 MeshCache& meshCache, TextureCache& texCache,
                 std::vector<SceneObject>& objects,
                 glm::vec3& spawnPos, IdAllocator& ids) {
    std::ifstream f(filePath);
    if (!f) { std::cerr << "Scene load failed: " << filePath << '\n'; return false; }

    // Assets sit next to the scene file (= exe dir).
    std::filesystem::path dir = std::filesystem::path(filePath).parent_path();
    auto resolve = [&](const std::string& name) {
        return (dir / name).string();
    };

    // Accumulate fields for the current object, then flush into the vector.
    struct Pending {
        std::string label, meshPath, texPath, normalTexPath, groupName;
        uint32_t id = 0;
        glm::vec3 pos{0.0f}, rot{0.0f}, scale{1.0f};
        glm::vec3 diffuseColor{1.0f};
        float tile      = 1.0f;
        float intensity = 1.0f;
        bool collidable    = true;
        bool useVertexColor = false;
        bool isLight    = false;
        bool active     = false;
    } cur;

    auto flush = [&]() {
        if (!cur.active) return;
        SceneObject obj;
        obj.label = cur.label;
        obj.id    = cur.id;
        if (cur.isLight) {
            obj.type           = SceneObject::Type::PointLight;
            obj.pos            = cur.pos;
            obj.diffuseColor   = cur.diffuseColor;
            obj.lightIntensity = cur.intensity;
            obj.collidable     = false;
            objects.push_back(std::move(obj));
            cur = {};
            return;
        }
        if (cur.meshPath.empty()) { cur = {}; return; }
        obj.meshPath = cur.meshPath;
        obj.texPath  = cur.texPath;
        obj.mesh     = &meshCache.get(resolve(cur.meshPath));
        if (!cur.texPath.empty())
            obj.tex = &texCache.get(resolve(cur.texPath));
        if (!cur.normalTexPath.empty()) {
            obj.normalTexPath = cur.normalTexPath;
            obj.normalTex = &texCache.get(resolve(cur.normalTexPath));
        }
        obj.pos     = cur.pos;
        obj.rot     = cur.rot;
        obj.scale   = cur.scale;
        obj.texTile        = cur.tile;
        obj.collidable     = cur.collidable;
        obj.useVertexColor = cur.useVertexColor;
        obj.diffuseColor   = cur.diffuseColor;
        obj.groupName      = cur.groupName;
        obj.rebuildTransform();
        if (obj.label.empty()) obj.label = "Ground";   // legacy [platform] without a label
        objects.push_back(std::move(obj));
        cur = {};
    };

    objects.clear();
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        // Legacy [platform] sections become ordinary objects (listed first, as before).
        if (line == "[platform]" || line == "[object]") { flush(); cur.active = true; continue; }
        if (!cur.active) {
            // top-level keys (before any section)
            auto eq2 = line.find('=');
            if (eq2 != std::string::npos && line.substr(0, eq2) == "spawn") {
                std::istringstream ss(line.substr(eq2 + 1));
                ss >> spawnPos.x >> spawnPos.y >> spawnPos.z;
            } else if (eq2 != std::string::npos && line.substr(0, eq2) == "nextId") {
                ids.raiseTo(parseU32(line.substr(eq2 + 1)));
            }
            continue;
        }

        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if      (key == "label") { cur.label    = val; }
        else if (key == "id")    { cur.id       = parseU32(val); }
        else if (key == "type")  { cur.isLight  = (val == "light"); }
        else if (key == "mesh")  { cur.meshPath = val; }
        else if (key == "tex")   { cur.texPath  = val; }
        else if (key == "tile")  { cur.tile = std::stof(val); }
        else if (key == "intensity") { cur.intensity = std::stof(val); }
        else if (key == "pos")   { std::istringstream ss(val); ss >> cur.pos.x   >> cur.pos.y   >> cur.pos.z;   }
        else if (key == "rot")   { std::istringstream ss(val); ss >> cur.rot.x   >> cur.rot.y   >> cur.rot.z;   }
        else if (key == "scale")     { std::istringstream ss(val); ss >> cur.scale.x >> cur.scale.y >> cur.scale.z; }
        else if (key == "collidable")  { cur.collidable     = (std::stoi(val) != 0); }
        else if (key == "flatColor")   { cur.useVertexColor = (std::stoi(val) != 0); }
        else if (key == "diffuse")     { std::istringstream ss(val); ss >> cur.diffuseColor.r >> cur.diffuseColor.g >> cur.diffuseColor.b; }
        else if (key == "normalTex")   { cur.normalTexPath = val; }
        else if (key == "group")       { cur.groupName     = val; }
    }
    flush(); // last object

    std::cout << "Scene loaded: " << filePath << " (" << objects.size() << " objects)\n";
    ids.ensure(objects);   // legacy files without id= get IDs now
    return true;
}

} // namespace SceneSerializer
