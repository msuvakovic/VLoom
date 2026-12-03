#pragma once
#include <filesystem>
#include "scene/SceneObject.hpp"
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

// The starter ground tile: an ordinary SceneObject (movable, deletable, copyable).
// Used for the startup scene and File → New Scene.
inline SceneObject makeDefaultGround(MeshCache& meshCache, TextureCache& texCache,
                                     const std::filesystem::path& exeDir) {
    SceneObject g;
    g.label    = "Ground";
    g.meshPath = ASSET_PATH;
    g.texPath  = "bricks_color.jpg";
    g.mesh     = &meshCache.get((exeDir / g.meshPath).string());
    g.tex      = &texCache.get((exeDir / g.texPath).string());
    g.pos      = glm::vec3(0.0f, -1.0f, -5.0f);
    g.rot      = glm::vec3(90.0f, 0.0f, 0.0f);
    g.scale    = glm::vec3(20.0f, 20.0f, 0.2f);
    g.texTile  = 4.0f;
    g.rebuildTransform();
    return g;
}
