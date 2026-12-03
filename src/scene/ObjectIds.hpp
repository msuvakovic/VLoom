#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>
#include "scene/SceneObject.hpp"

// ── IdAllocator ───────────────────────────────────────────────────────────────
// Stable per-object IDs. 0 means "unassigned". IDs are never reused: next_ only
// ever grows, even across delete, New Scene, load and undo. A script or saved
// reference to id 7 can therefore never silently start pointing at a different
// object; at worst the object is gone and the lookup fails.
//
// ensure() is run once per frame (like UndoHistory::track) instead of at every
// creation site, so Add, Paste, Add Light, New Scene, Load and legacy files
// without IDs are all covered automatically. It also repairs duplicates
// (keeps the first occurrence, renumbers later ones).
class IdAllocator {
public:
    // Assigns IDs to objects with id == 0 and renumbers duplicates.
    // Returns true if anything changed.
    bool ensure(std::vector<SceneObject>& objects) {
        // Never hand out an ID that's already in the scene (e.g. after a load
        // whose file had no nextId line).
        for (const auto& o : objects)
            if (o.id >= next_) next_ = o.id + 1;

        bool changed = false;
        seen_.clear();
        for (auto& o : objects) {
            if (o.id == 0 || !seen_.insert(o.id).second) {
                o.id = next_++;
                seen_.insert(o.id);
                changed = true;
            }
        }
        return changed;
    }

    uint32_t next() const { return next_; }

    // Raise the counter (e.g. from a scene file's nextId=). Never lowers it,
    // so undoing back to a pre-load scene can't collide with loaded IDs.
    void raiseTo(uint32_t n) { if (n > next_) next_ = n; }

private:
    uint32_t next_ = 1;
    std::unordered_set<uint32_t> seen_;   // reused across calls to avoid reallocating
};

// `base`, or "base 2", "base 3", ... — the first label no object in `objects` uses.
inline std::string uniqueLabel(const std::vector<SceneObject>& objects, const std::string& base) {
    auto taken = [&](const std::string& l) {
        for (const auto& o : objects) if (o.label == l) return true;
        return false;
    };
    if (!taken(base)) return base;
    for (int n = 2; ; ++n) {
        std::string l = base + " " + std::to_string(n);
        if (!taken(l)) return l;
    }
}

// Index of the object with `id` in `objects`, or -1.
inline int indexOfId(const std::vector<SceneObject>& objects, uint32_t id) {
    if (id == 0) return -1;
    for (int i = 0; i < (int)objects.size(); ++i)
        if (objects[i].id == id) return i;
    return -1;
}
