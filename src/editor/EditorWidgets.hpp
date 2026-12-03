#pragma once
#include <imgui.h>
#include <filesystem>
#include <initializer_list>
#include <string>

// Renders an ImGui::Selectable for each file in `dir` whose extension matches one of `exts`.
// Highlights the entry whose filename equals `current`. Calls onSelect(fname) on click.
// Must be called inside a BeginChild / EndChild pair. Silently skips unreadable directories.
template<typename Fn>
inline void fileListItems(const std::filesystem::path& dir,
                          std::initializer_list<const char*> exts,
                          const std::string& current,
                          Fn&& onSelect)
{
    try {
        for (auto& e : std::filesystem::directory_iterator(dir)) {
            auto ext = e.path().extension().string();
            bool match = false;
            for (const char* x : exts) if (ext == x) { match = true; break; }
            if (!match) continue;
            std::string fname = e.path().filename().string();
            if (ImGui::Selectable(fname.c_str(), fname == current))
                onSelect(fname);
        }
    } catch (...) {}
}
