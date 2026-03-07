#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <cmath>
#include "SceneObject.hpp"

class Player {
public:
    struct ControlState {
        bool forward = false, back  = false;
        bool left    = false, right = false;
        bool jump    = false;
        bool up      = false, down  = false; // noclip only
    };

    glm::vec3 position;
    float     verticalVelocity = 0.0f;
    bool      isGrounded       = false;
    bool      lastColliding    = false;

    static constexpr float MOVE_SPEED = 5.0f;
    static constexpr float JUMP_VEL   = 5.0f;
    static constexpr float GRAVITY    = 9.8f;
    static constexpr float RADIUS     = 0.3f;
    static constexpr float HEIGHT     = 1.8f;
    static constexpr float EYE_HEIGHT = 1.6f;
    static constexpr float FALL_LIMIT = -20.0f;

    explicit Player(glm::vec3 spawnPos) : position(spawnPos), spawnPos_(spawnPos) {}

    void setSpawn(glm::vec3 p) {
        spawnPos_        = p;
        position         = p;
        verticalVelocity = 0.0f;
        isGrounded       = false;
    }

    // ctrl fields are all false when ImGui owns the keyboard — caller is responsible.
    // Gravity, collision, and respawn always run so the player doesn't freeze in midair.
    // noclip = true skips all collision/gravity; up/down ascend/descend.
    void update(const ControlState& ctrl, float dt, float azimuth,
                const SceneObject& platform,
                const std::vector<SceneObject>& objects,
                bool noclip = false)
    {
        glm::vec3 forward(-sinf(azimuth), 0.0f, -cosf(azimuth));
        glm::vec3 right(   cosf(azimuth), 0.0f, -sinf(azimuth));

        if (noclip) {
            if (ctrl.forward) position += forward * MOVE_SPEED * dt;
            if (ctrl.back)    position -= forward * MOVE_SPEED * dt;
            if (ctrl.left)    position -= right   * MOVE_SPEED * dt;
            if (ctrl.right)   position += right   * MOVE_SPEED * dt;
            if (ctrl.up)      position.y += MOVE_SPEED * dt;
            if (ctrl.down)    position.y -= MOVE_SPEED * dt;
            verticalVelocity = 0.0f;
            isGrounded       = false;
            return;
        }

        auto [platMin, platMax] = platform.worldAABB();

        glm::vec3 oldPos = position;
        if (ctrl.forward) position += forward * MOVE_SPEED * dt;
        if (ctrl.back)    position -= forward * MOVE_SPEED * dt;
        if (ctrl.left)    position -= right   * MOVE_SPEED * dt;
        if (ctrl.right)   position += right   * MOVE_SPEED * dt;

        // Axis-separated horizontal collision: test X and Z independently so the player
        // slides along surfaces instead of stopping dead on contact.
        glm::vec3 testX(position.x, oldPos.y + 0.1f, oldPos.z);
        glm::vec3 testZ(oldPos.x,   oldPos.y + 0.1f, position.z);

        bool blockedX = aabbOverlap(testX, platMin, platMax);
        bool blockedZ = aabbOverlap(testZ, platMin, platMax);
        if (blockedX) position.x = oldPos.x;
        if (blockedZ) position.z = oldPos.z;
        lastColliding = blockedX || blockedZ;

        std::vector<bool> blockedBy(objects.size(), false);
        for (int i = 0; i < (int)objects.size(); ++i) {
            if (!objects[i].collidable) continue;
            auto [oMin, oMax] = objects[i].worldAABB();
            bool bx = aabbOverlap(testX, oMin, oMax);
            bool bz = aabbOverlap(testZ, oMin, oMax);
            if (bx) position.x = oldPos.x;
            if (bz) position.z = oldPos.z;
            if (bx || bz) { lastColliding = true; blockedBy[i] = true; }
        }

        if (ctrl.jump && isGrounded) {
            verticalVelocity = JUMP_VEL;
            isGrounded = false;
        }

        verticalVelocity -= GRAVITY * dt;
        position.y       += verticalVelocity * dt;
        isGrounded        = false;

        // Find the highest surface the player is standing on (platform + scene objects).
        // Guard: only count a surface if the player was above it before this frame's
        // gravity step — prevents snapping up when walking into the side of an object.
        float landingY = -1e30f;

        if (position.x + RADIUS > platMin.x && position.x - RADIUS < platMax.x &&
            position.z + RADIUS > platMin.z && position.z - RADIUS < platMax.z)
            landingY = platMax.y;

        for (int i = 0; i < (int)objects.size(); ++i) {
            if (!objects[i].collidable) continue;
            if (blockedBy[i]) continue;                               // don't snap up to a wall we just hit
            auto [oMin, oMax] = objects[i].worldAABB();
            if (oldPos.y >= oMax.y - 0.05f &&                        // was above (or on) top
                position.x + RADIUS > oMin.x && position.x - RADIUS < oMax.x &&
                position.z + RADIUS > oMin.z && position.z - RADIUS < oMax.z)
                landingY = glm::max(landingY, oMax.y);
        }

        if (landingY > -1e30f && position.y <= landingY) {
            position.y       = landingY;
            verticalVelocity = 0.0f;
            isGrounded       = true;
        }

        if (position.y < FALL_LIMIT) {
            position         = spawnPos_;
            verticalVelocity = 0.0f;
        }
    }

    glm::vec3 eyePosition() const { return position + glm::vec3(0.0f, EYE_HEIGHT, 0.0f); }

private:
    glm::vec3 spawnPos_;

    static bool aabbOverlap(glm::vec3 pos, glm::vec3 wMin, glm::vec3 wMax) {
        glm::vec3 pMin = pos + glm::vec3(-RADIUS, 0.0f,   -RADIUS);
        glm::vec3 pMax = pos + glm::vec3( RADIUS,  HEIGHT,  RADIUS);
        return pMin.x <= wMax.x && pMax.x >= wMin.x &&
               pMin.y <= wMax.y && pMax.y >= wMin.y &&
               pMin.z <= wMax.z && pMax.z >= wMin.z;
    }
};
