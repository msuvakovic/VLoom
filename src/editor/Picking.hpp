#pragma once
#include <imgui.h>
#include <glm/glm.hpp>
#include <vector>
#include <cfloat>
#include <cmath>
#include <utility>
#include "scene/SceneObject.hpp"

// ── Viewport picking ──────────────────────────────────────────────────────────
// Click-to-select: a ray from the camera through the mouse is tested against
// every mesh object's actual triangles (two-sided, model space), and against
// point-light markers in screen space. Lights have no geometry, so they are
// drawn as small circles by drawLightMarkers() and picked by pixel distance.
namespace Picking {

constexpr float kLightMarkerRadius = 7.0f;    // px
constexpr float kLightPickRadius   = 11.0f;   // px, a little more forgiving than the drawn dot

struct Ray { glm::vec3 origin, dir; };   // dir normalized

// World-space ray through a pixel. `mouse` and `display` are in ImGui coordinates.
inline Ray screenRay(ImVec2 mouse, ImVec2 display, const glm::mat4& view, const glm::mat4& proj) {
    float x =  2.0f * mouse.x / display.x - 1.0f;
    float y =  1.0f - 2.0f * mouse.y / display.y;
    glm::mat4 inv = glm::inverse(proj * view);
    glm::vec4 n = inv * glm::vec4(x, y, -1.0f, 1.0f);
    glm::vec4 f = inv * glm::vec4(x, y,  1.0f, 1.0f);
    glm::vec3 nearP = glm::vec3(n) / n.w;
    glm::vec3 farP  = glm::vec3(f) / f.w;
    return { nearP, glm::normalize(farP - nearP) };
}

// World point → ImGui screen coords. Returns false if behind the camera.
inline bool worldToScreen(glm::vec3 p, ImVec2 display, const glm::mat4& view, const glm::mat4& proj,
                          ImVec2& out) {
    glm::vec4 c = proj * view * glm::vec4(p, 1.0f);
    if (c.w <= 0.0f) return false;
    glm::vec3 ndc = glm::vec3(c) / c.w;
    out = ImVec2((ndc.x * 0.5f + 0.5f) * display.x, (0.5f - ndc.y * 0.5f) * display.y);
    return true;
}

// Slab test. Returns false if the ray misses or the box is entirely behind it.
inline bool rayAABB(glm::vec3 o, glm::vec3 d, glm::vec3 bmin, glm::vec3 bmax) {
    float tmin = -FLT_MAX, tmax = FLT_MAX;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-12f) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) return false;
            continue;
        }
        float t1 = (bmin[i] - o[i]) / d[i];
        float t2 = (bmax[i] - o[i]) / d[i];
        if (t1 > t2) std::swap(t1, t2);
        tmin = std::max(tmin, t1);
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    return tmax >= 0.0f;
}

// Möller–Trumbore, two-sided (FBX winding is inconsistent and nothing is culled).
inline bool rayTriangle(glm::vec3 o, glm::vec3 d, glm::vec3 a, glm::vec3 b, glm::vec3 c, float& t) {
    glm::vec3 e1 = b - a, e2 = c - a;
    glm::vec3 p  = glm::cross(d, e2);
    float det = glm::dot(e1, p);
    if (std::abs(det) < 1e-12f) return false;
    float inv = 1.0f / det;
    glm::vec3 s = o - a;
    float u = glm::dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return false;
    glm::vec3 q = glm::cross(s, e1);
    float v = glm::dot(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return false;
    t = glm::dot(e2, q) * inv;
    return t > 1e-4f;
}

// Nearest hit distance along the world ray, or -1.
// The ray is moved into model space with an *unnormalized* direction, so the
// returned t is still in world units along the original ray.
inline float rayMesh(const Ray& r, const SceneObject& obj) {
    const Mesh* m = obj.mesh;
    if (!m || m->cpuIndices.empty()) return -1.0f;
    glm::mat4 inv = glm::inverse(obj.transform);
    glm::vec3 lo = glm::vec3(inv * glm::vec4(r.origin, 1.0f));
    glm::vec3 ld = glm::vec3(inv * glm::vec4(r.dir,    0.0f));
    if (!rayAABB(lo, ld, m->boundsMin, m->boundsMax)) return -1.0f;

    float best = FLT_MAX;
    const auto& P = m->cpuPositions;
    const auto& I = m->cpuIndices;
    for (size_t i = 0; i + 2 < I.size(); i += 3) {
        float t;
        if (rayTriangle(lo, ld, P[I[i]], P[I[i + 1]], P[I[i + 2]], t) && t < best) best = t;
    }
    return best < FLT_MAX ? best : -1.0f;
}

// Index into `objects` under the mouse, or -1. Light markers win over meshes
// (they're drawn on top); among several lights, the one nearest the cursor wins.
inline int pick(ImVec2 mouse, ImVec2 display, const glm::mat4& view, const glm::mat4& proj,
                const std::vector<SceneObject>& objects) {
    int   bestLight = -1;
    float bestPx    = kLightPickRadius;
    for (int i = 0; i < (int)objects.size(); ++i) {
        if (objects[i].type != SceneObject::Type::PointLight) continue;
        ImVec2 s;
        if (!worldToScreen(objects[i].pos, display, view, proj, s)) continue;
        float dx = s.x - mouse.x, dy = s.y - mouse.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= bestPx) { bestPx = dist; bestLight = i; }
    }
    if (bestLight >= 0) return bestLight;

    Ray r = screenRay(mouse, display, view, proj);
    int   best  = -1;
    float bestT = FLT_MAX;
    for (int i = 0; i < (int)objects.size(); ++i) {
        if (objects[i].type != SceneObject::Type::Mesh) continue;
        float t = rayMesh(r, objects[i]);
        if (t >= 0.0f && t < bestT) { bestT = t; best = i; }
    }
    return best;
}

// Draws a dot for every point light (tinted with its color; ringed when selected)
// on ImGui's background draw list — over the 3D scene, under all ImGui windows.
inline void drawLightMarkers(const glm::mat4& view, const glm::mat4& proj,
                             const std::vector<SceneObject>& objects, int selectedIdx) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    for (int i = 0; i < (int)objects.size(); ++i) {
        const auto& o = objects[i];
        if (o.type != SceneObject::Type::PointLight) continue;
        ImVec2 s;
        if (!worldToScreen(o.pos, display, view, proj, s)) continue;
        glm::vec3 c = glm::clamp(o.diffuseColor, 0.0f, 1.0f);
        dl->AddCircleFilled(s, kLightMarkerRadius, ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, 0.9f)));
        dl->AddCircle(s, kLightMarkerRadius, IM_COL32(0, 0, 0, 200), 0, 1.5f);
        if (i == selectedIdx)
            dl->AddCircle(s, kLightMarkerRadius + 4.0f, IM_COL32(255, 200, 40, 255), 0, 2.0f);
    }
}

} // namespace Picking
