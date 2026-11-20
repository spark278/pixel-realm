#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace px {

// What the engine holds in memory, for the performance panel (Engine::resourceReport).
// Every subsystem adds its own lines (Subsystem::report); the engine adds the renderer and the
// textures nobody claimed (a game's own, made with Graphics::createTexture).
struct ResourceReport {
    struct Line {
        std::string name;
        int count = 0;         // sprites, sounds, glyphs...
        size_t cpuBytes = 0;   // decoded pixels and samples kept in RAM
        size_t gpuBytes = 0;
        int textures = 0;      // px::Texture objects behind gpuBytes (0: GPU memory outside px::Texture)
    };
    std::vector<Line> lines;
    int loading = 0;  // files being decoded in the background right now

    void add(std::string name, int count, size_t cpuBytes, size_t gpuBytes = 0, int textures = 0) {
        lines.push_back({std::move(name), count, cpuBytes, gpuBytes, textures});
    }
};

}  // namespace px
