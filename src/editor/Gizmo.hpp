#pragma once
#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include "scene/SceneObject.hpp"

// ── TransformGizmo ────────────────────────────────────────────────────────────
// Viewport translate/rotate/scale handles for one SceneObject, via ImGuizmo.
// Writes results back into pos / rot / scale (never the raw matrix), so the
// object's Euler angles stay in our YXZ convention and serialization is unchanged.
class TransformGizmo {
public:
    enum class Op { Translate, Rotate, Scale };

    bool enabled    = true;
    Op   op         = Op::Translate;
    bool localSpace = false;   // Translate/Rotate axes: world (false) or object-local (true)

    // Draws the gizmo for `obj` and applies any drag. Returns true while dragging.
    // Undo is handled by UndoHistory::track() (a whole drag = one step).
    bool draw(const glm::mat4& view, const glm::mat4& proj, SceneObject& obj) {
        const ImGuiIO& io = ImGui::GetIO();
        ImGuizmo::BeginFrame();
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetRect(0.0f, 0.0f, io.DisplaySize.x, io.DisplaySize.y);

        const bool isLight = obj.type == SceneObject::Type::PointLight;
        Op activeOp = isLight ? Op::Translate : op;   // lights only have a position

        glm::mat4 m = isLight ? glm::translate(glm::mat4(1.0f), obj.pos) : obj.transform;

        ImGuizmo::OPERATION gop =
            activeOp == Op::Translate ? ImGuizmo::TRANSLATE :
            activeOp == Op::Rotate    ? ImGuizmo::ROTATE    : ImGuizmo::SCALE;
        // ImGuizmo always scales in local space.
        ImGuizmo::MODE mode = (localSpace || activeOp == Op::Scale) ? ImGuizmo::LOCAL : ImGuizmo::WORLD;

        // Hold Ctrl to snap: 0.5 units / 15 degrees / 0.1 scale.
        float snapVal = activeOp == Op::Translate ? 0.5f : activeOp == Op::Rotate ? 15.0f : 0.1f;
        float snap[3] = { snapVal, snapVal, snapVal };

        bool changed = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj),
                                            gop, mode, glm::value_ptr(m), nullptr,
                                            io.KeyCtrl ? snap : nullptr);

        bool using_ = ImGuizmo::IsUsing();

        if (changed) {
            // Only the component being edited is written back, so e.g. a move
            // never re-derives (and possibly re-folds) the Euler angles.
            if (activeOp == Op::Translate) {
                obj.pos = glm::vec3(m[3]);
            } else if (activeOp == Op::Scale) {
                for (int i = 0; i < 3; ++i) {
                    float len = glm::length(glm::vec3(m[i]));
                    obj.scale[i] = (obj.scale[i] < 0.0f) ? -len : len;
                }
            } else {
                glm::mat3 r(glm::normalize(glm::vec3(m[0])),
                            glm::normalize(glm::vec3(m[1])),
                            glm::normalize(glm::vec3(m[2])));
                obj.rot = eulerYXZDegrees(r, obj.rot.z);
            }
            if (!isLight) obj.rebuildTransform();
        }
        return using_;
    }

    // True when the mouse is over a gizmo handle or dragging one.
    bool active() const { return ImGuizmo::IsOver() || ImGuizmo::IsUsing(); }

private:
    // Inverse of SceneObject::rebuildTransform's rotation: R = Ry(a) * Rx(b) * Rz(c).
    // glm is column-major, so element (row i, col j) is r[j][i].
    // At gimbal lock (|b| = 90°, which includes the common rot.x = 90 case) only
    // a±c is defined; keep the previous Z angle and solve for Y so values don't jump.
    static glm::vec3 eulerYXZDegrees(const glm::mat3& r, float prevZDeg) {
        float sb = glm::clamp(-r[2][1], -1.0f, 1.0f);   // r12 = -sin(b)
        float b  = std::asin(sb);
        float a, c;
        if (std::abs(sb) < 0.999999f) {
            a = std::atan2(r[2][0], r[2][2]);           // r02 = sa*cb, r22 = ca*cb
            c = std::atan2(r[0][1], r[1][1]);           // r10 = cb*sc, r11 = cb*cc
        } else {
            c = glm::radians(prevZDeg);
            // Strip Rz(c): M' = R * Rz(-c) = Ry(a) * Rx(b); then r'00 = ca, r'20 = -sa.
            glm::mat3 rzInv = glm::mat3(glm::rotate(glm::mat4(1.0f), -c, glm::vec3(0, 0, 1)));
            glm::mat3 mp = r * rzInv;
            a = std::atan2(-mp[0][2], mp[0][0]);
        }
        return glm::degrees(glm::vec3(b, a, c));       // rot = (x, y, z)
    }
};
