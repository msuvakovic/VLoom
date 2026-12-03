#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "scene/Archetype.hpp"
#include "render/MeshCache.hpp"
#include "render/TextureCache.hpp"

// ── ArchetypeCache ────────────────────────────────────────────────────────────
// Loads each <name>.arch from `dir` once and returns a stable const Archetype&
// (std::map: insertions never invalidate references, same as MeshCache).
// Meshes and textures go through MeshCache / TextureCache, which keep owning the
// GPU resources; archetypes only hold non-owning pointers into them.
//
// File format (INI-style, same keys as scene files):
//   # comment                      (also trailing " # comment" after a value)
//   parent=pickup                  single inheritance; loaded recursively
//   type=light | mesh
//   mesh=coin.fbx   tex=...   normalTex=...
//   rot=x y z   scale=x y z   tile=f   collidable=0/1
//   flatColor=0/1   diffuse=r g b   intensity=f
//   var.<name>=<any text>          custom variables (for scripting)
//
// Missing file → Archetype with found=false (instances resolve to engine
// defaults). Parent cycles are cut: the archetype whose parent would close the
// loop becomes a root, and an error is recorded.
class ArchetypeCache {
public:
    ArchetypeCache(MeshCache& meshes, TextureCache& textures, std::filesystem::path dir)
        : meshes_(meshes), textures_(textures), dir_(std::move(dir)) {}

    ArchetypeCache(const ArchetypeCache&)            = delete;
    ArchetypeCache& operator=(const ArchetypeCache&) = delete;

    const Archetype& get(const std::string& name) {
        auto it = cache_.find(name);
        if (it != cache_.end()) return it->second;
        // Insert first so the reference is stable and recursive parent loads
        // that loop back to `name` find this entry instead of recursing forever.
        Archetype& a = cache_[name];
        a.name = name;
        parseInto_(a);
        linkParent_(a);
        return a;
    }

    // Re-read an archetype's file in place. Pointers to it (from instances and
    // child archetypes) stay valid. Caller should then call
    // resolveInstancesOf(objects, arch) to update the scene.
    const Archetype& reload(const std::string& name) {
        auto it = cache_.find(name);
        if (it == cache_.end()) return get(name);
        Archetype& a = it->second;
        a = Archetype{};
        a.name = name;
        parseInto_(a);
        linkParent_(a);
        return a;
    }

    // Re-read every loaded archetype from disk (parse all first, then relink, so
    // parent links see fresh data). Pointers stay valid. Caller should then
    // resolve() every archetype instance.
    void reloadAll() {
        for (auto& [name, a] : cache_) {
            a = Archetype{};
            a.name = name;
            parseInto_(a);
        }
        for (auto& [name, a] : cache_) linkParent_(a);
    }

    // Archetype names are file stems: letters, digits, '_' and '-' only.
    static bool validName(const std::string& n) {
        if (n.empty() || n.size() > 64) return false;
        for (char c : n)
            if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) return false;
        return true;
    }

    bool fileExists(const std::string& name) const {
        std::error_code ec;
        return std::filesystem::exists(dir_ / (name + ".arch"), ec);
    }

    // Write the `mask` fields of `vals` into an existing <name>.arch: replaces
    // matching key= lines in place (keeping other lines, comments, and vars) and
    // appends keys the file doesn't have yet. Then reloads it.
    bool writeFields(const std::string& name, const SceneObject& vals, uint32_t mask, std::string& err) {
        std::filesystem::path p = dir_ / (name + ".arch");
        std::vector<std::string> lines;
        {
            std::ifstream in(p);
            if (!in) { err = "can't read " + name + ".arch"; return false; }
            for (std::string l; std::getline(in, l); ) lines.push_back(l);
        }
        std::map<std::string, std::string> pending;
        for (auto& fi : kArchFields)
            if (mask & fi.bit) pending[fi.key] = formatArchField(vals, fi.bit);

        for (auto& l : lines) {
            std::string body = l, comment;
            if (auto h = body.find(" #"); h != std::string::npos) { comment = body.substr(h); body.erase(h); }
            std::string t = trim_(body);
            if (t.empty() || t[0] == '#') continue;
            auto eq = t.find('=');
            if (eq == std::string::npos) continue;
            auto it = pending.find(trim_(t.substr(0, eq)));
            if (it == pending.end()) continue;
            l = it->first + "=" + it->second + comment;
            pending.erase(it);
        }
        for (auto& fi : kArchFields)   // append the rest in canonical order
            if (auto it = pending.find(fi.key); it != pending.end())
                lines.push_back(it->first + "=" + it->second);

        std::ofstream out(p);
        if (!out) { err = "can't write " + name + ".arch"; return false; }
        for (auto& l : lines) out << l << '\n';
        out.close();
        reload(name);
        return true;
    }

    // Create a new <name>.arch (refuses to overwrite) with an optional parent and
    // the `mask` fields of `vals`. Returns the loaded archetype via get().
    bool create(const std::string& name, const std::string& parent,
                const SceneObject& vals, uint32_t mask, std::string& err) {
        if (!validName(name)) { err = "name must be letters, digits, _ or -"; return false; }
        if (fileExists(name)) { err = name + ".arch already exists"; return false; }
        std::ofstream out(dir_ / (name + ".arch"));
        if (!out) { err = "can't write " + name + ".arch"; return false; }
        out << "# Created in the VLoom editor.\n";
        if (!parent.empty()) out << "parent=" << parent << '\n';
        for (auto& fi : kArchFields)
            if (mask & fi.bit) out << fi.key << '=' << formatArchField(vals, fi.bit) << '\n';
        out.close();
        reload(name);   // replaces a cached "missing" entry if the name was requested before
        return true;
    }

    // Names of all *.arch files in the directory (for editor pickers).
    std::vector<std::string> available() const {
        std::vector<std::string> out;
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(dir_, ec))
            if (e.path().extension() == ".arch") out.push_back(e.path().stem().string());
        std::sort(out.begin(), out.end());
        return out;
    }

    // Problems found while loading (missing files, cycles, bad keys), newest last.
    const std::vector<std::string>& errors() const { return errors_; }

private:
    MeshCache&    meshes_;
    TextureCache& textures_;
    std::filesystem::path dir_;
    std::map<std::string, Archetype> cache_;
    std::vector<std::string> errors_;

    void error_(const std::string& msg) {
        std::cerr << "Archetype: " << msg << '\n';
        errors_.push_back(msg);
    }

    static std::string trim_(const std::string& s) {
        size_t b = s.find_first_not_of(" \t\r");
        if (b == std::string::npos) return "";
        size_t e = s.find_last_not_of(" \t\r");
        return s.substr(b, e - b + 1);
    }
    static glm::vec3 vec3_(const std::string& v) {
        glm::vec3 r(0.0f);
        std::istringstream ss(v);
        ss >> r.x >> r.y >> r.z;
        return r;
    }
    static float float_(const std::string& v) {
        std::istringstream ss(v);
        float f = 0.0f;
        ss >> f;
        return f;
    }

    void parseInto_(Archetype& a) {
        std::ifstream f(dir_ / (a.name + ".arch"));
        if (!f) { error_("missing file " + a.name + ".arch"); return; }
        a.found = true;

        namespace AF = ArchField;
        SceneObject& v = a.values;
        std::string line;
        int lineNo = 0;
        while (std::getline(f, line)) {
            ++lineNo;
            // Strip comments: whole-line '#', or " #..." after a value.
            if (auto h = line.find(" #"); h != std::string::npos) line.erase(h);
            line = trim_(line);
            if (line.empty() || line[0] == '#') continue;
            auto eq = line.find('=');
            if (eq == std::string::npos) {
                error_(a.name + ".arch:" + std::to_string(lineNo) + ": expected key=value");
                continue;
            }
            std::string key = trim_(line.substr(0, eq));
            std::string val = trim_(line.substr(eq + 1));

            if (key.rfind("var.", 0) == 0 && key.size() > 4) { a.vars[key.substr(4)] = val; continue; }

            if      (key == "parent")     { a.parentName = val; }
            else if (key == "type")       { v.type = (val == "light") ? SceneObject::Type::PointLight
                                                                      : SceneObject::Type::Mesh;
                                            a.defined |= AF::Type; }
            else if (key == "mesh")       { v.meshPath = val;
                                            v.mesh = &meshes_.get((dir_ / val).string());
                                            if (!v.mesh->vao) error_(a.name + ".arch: mesh not found: " + val);
                                            a.defined |= AF::Mesh; }
            else if (key == "tex")        { v.texPath = val;
                                            v.tex = val.empty() ? nullptr : &textures_.get((dir_ / val).string());
                                            a.defined |= AF::Tex; }
            else if (key == "normalTex")  { v.normalTexPath = val;
                                            v.normalTex = val.empty() ? nullptr : &textures_.get((dir_ / val).string());
                                            a.defined |= AF::NormalTex; }
            else if (key == "rot")        { v.rot            = vec3_(val);  a.defined |= AF::Rot; }
            else if (key == "scale")      { v.scale          = vec3_(val);  a.defined |= AF::Scale; }
            else if (key == "tile")       { v.texTile        = float_(val); a.defined |= AF::Tile; }
            else if (key == "collidable") { v.collidable     = (val == "1"); a.defined |= AF::Collidable; }
            else if (key == "flatColor")  { v.useVertexColor = (val == "1"); a.defined |= AF::FlatColor; }
            else if (key == "diffuse")    { v.diffuseColor   = vec3_(val);  a.defined |= AF::Diffuse; }
            else if (key == "intensity")  { v.lightIntensity = float_(val); a.defined |= AF::Intensity; }
            else error_(a.name + ".arch:" + std::to_string(lineNo) + ": unknown key '" + key + "'");
        }
    }

    // Load the parent (recursively) and link it, refusing links that would make
    // the chain loop back to `a`.
    void linkParent_(Archetype& a) {
        a.parent = nullptr;
        if (a.parentName.empty()) return;
        if (a.parentName == a.name) { error_(a.name + ".arch: parent is itself"); return; }
        const Archetype& p = get(a.parentName);
        for (const Archetype* q = &p; q; q = q->parent) {
            if (q == &a) {
                error_(a.name + ".arch: parent cycle via '" + a.parentName + "' (treated as root)");
                return;
            }
        }
        a.parent = &p;
    }
};
