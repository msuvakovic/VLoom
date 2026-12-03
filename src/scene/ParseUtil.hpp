#pragma once
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <glm/glm.hpp>

// Lenient text → value parses shared by scene files and .arch files.
// Malformed input gives 0 / false / zero-vector instead of throwing.
namespace Parse {

inline uint32_t u32(const std::string& s) {
    char* end = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &end, 10);
    return (end == s.c_str()) ? 0u : (uint32_t)v;
}
inline float f32(const std::string& s) {
    std::istringstream ss(s); float f = 0.0f; ss >> f; return f;
}
inline glm::vec3 vec3(const std::string& s) {
    std::istringstream ss(s); glm::vec3 v(0.0f); ss >> v.x >> v.y >> v.z; return v;
}
inline bool boolean(const std::string& s) { return u32(s) != 0; }

inline std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r");
    return s.substr(b, e - b + 1);
}

} // namespace Parse
