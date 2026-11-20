// Generates the placeholder pixel art in data/sprites (the art the MVP drew in code): item icons and the old
// fixed player. World art (ground, objects, shadow, tile outline) is painted by tools/art/world_art.py.
// Run once, or again after tweaking a drawing function:  gen_placeholder_art <data/sprites folder>
// Real art (e.g. from ComfyUI) simply overwrites these PNGs.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "core/noise.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

using namespace px;

enum class ItemId : uint8_t { None, Wood, Stone, Berries, StoneAxe, StonePickaxe, WoodWall, Campfire, Count };

namespace {

struct Color {
    uint8_t r, g, b, a;
};

constexpr Color hex(uint32_t v, uint8_t a = 255) {
    return {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v), a};
}
constexpr Color CLEAR{0, 0, 0, 0};

struct Canvas {
    int w, h;
    std::vector<Color> px;

    Canvas(int w, int h) : w(w), h(h), px(size_t(w * h), CLEAR) {}

    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    void set(int x, int y, Color c) { if (inside(x, y)) px[size_t(y * w + x)] = c; }
    bool opaque(int x, int y) const { return inside(x, y) && px[size_t(y * w + x)].a > 0; }

    void rect(int x0, int y0, int rw, int rh, Color c) {
        for (int y = y0; y < y0 + rh; ++y)
            for (int x = x0; x < x0 + rw; ++x) set(x, y, c);
    }

    // Filled ellipse; shade(nx, ny, x, y) gets the pixel position normalized to [-1, 1].
    void ellipse(float cx, float cy, float rx, float ry, const std::function<Color(float, float, int, int)>& shade) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float nx = (x + 0.5f - cx) / rx, ny = (y + 0.5f - cy) / ry;
                if (nx * nx + ny * ny <= 1.f) set(x, y, shade(nx, ny, x, y));
            }
    }

    // Dark 1px border around everything drawn so far: classic pixel-art readability trick.
    void outline(Color c) {
        std::vector<Color> copy = px;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (opaque(x, y)) continue;
                if (opaque(x - 1, y) || opaque(x + 1, y) || opaque(x, y - 1) || opaque(x, y + 1))
                    copy[size_t(y * w + x)] = c;
            }
        px = std::move(copy);
    }
};

// 3-tone shading lit from the top-left, with a little dithering on the borders between tones.
std::function<Color(float, float, int, int)> shaded(Color light, Color mid, Color dark, uint32_t seed) {
    return [=](float nx, float ny, int x, int y) {
        float d = nx * 0.7f + ny + (hashFloat(x, y, seed) - 0.5f) * 0.45f;
        if (d < -0.55f) return light;
        if (d > 0.45f) return dark;
        return mid;
    };
}

// Player: 14x22, front or back view, frame 0 = standing, 1/2 = left/right foot forward.
Canvas playerArt(bool back, int frame) {
    Canvas c(14, 22);
    const Color skin = hex(0xf1c27d), hair = hex(0x5a3820), shirt = hex(0x3b6fc4),
                shirtDark = hex(0x2d5698), pants = hex(0x3b3b55), boots = hex(0x4a2e1a);
    // Head
    c.rect(3, 1, 8, 7, back ? hair : skin);
    c.rect(3, 0, 8, 2, hair);
    if (!back) {
        c.rect(3, 2, 1, 3, hair);
        c.rect(10, 2, 1, 3, hair);
        c.set(5, 4, hex(0x2b2b2b));
        c.set(8, 4, hex(0x2b2b2b));
        c.set(6, 6, hex(0xd9a066));
        c.set(7, 6, hex(0xd9a066));
    }
    // Body and arms
    c.rect(3, 8, 8, 7, shirt);
    c.rect(3, 13, 8, 1, shirtDark);
    c.rect(1, 9, 2, 3, shirt);
    c.rect(11, 9, 2, 3, shirt);
    c.rect(1, 12, 2, 2, skin);
    c.rect(11, 12, 2, 2, skin);
    c.rect(3, 14, 8, 1, hex(0x5a3b1f));
    // Legs: the lifted leg is one pixel shorter.
    int liftL = frame == 1 ? 1 : 0, liftR = frame == 2 ? 1 : 0;
    c.rect(4, 15, 3, 5 - liftL, pants);
    c.rect(7, 15, 3, 5 - liftR, pants);
    c.rect(4, 20 - liftL, 3, 2, boots);
    c.rect(7, 20 - liftR, 3, 2, boots);
    c.outline(hex(0x1e1a24));
    return c;
}

Canvas iconArt(ItemId id) {
    Canvas c(16, 16);
    switch (id) {
    case ItemId::Wood:
        c.rect(2, 6, 10, 6, hex(0x8a5a30));
        c.rect(2, 7, 10, 1, hex(0x6b4424));
        c.rect(2, 10, 10, 1, hex(0x6b4424));
        c.ellipse(12, 9, 2.5f, 3.2f, [](float nx, float ny, int, int) {
            return nx * nx + ny * ny < 0.3f ? hex(0xa8743e) : hex(0xd3a46a);
        });
        break;
    case ItemId::Stone:
        c.ellipse(8, 9, 6.5f, 5.f, shaded(hex(0xb5b0a5), hex(0x8f8a80), hex(0x6a665e), 51));
        break;
    case ItemId::Berries:
        for (auto [x, y] : {std::pair{5.5f, 10.f}, {10.5f, 10.f}, {8.f, 6.5f}})
            c.ellipse(x, y, 2.8f, 2.8f, [](float nx, float ny, int, int) {
                return nx < -0.2f && ny < -0.2f ? hex(0xff8a80) : hex(0xd83a3a);
            });
        c.rect(8, 2, 3, 2, hex(0x3f8a36));
        break;
    case ItemId::StoneAxe:
    case ItemId::StonePickaxe:
        for (int i = 0; i < 10; ++i) c.rect(3 + i, 13 - i, 2, 2, hex(0x8a5a30));
        if (id == ItemId::StoneAxe) {
            c.rect(9, 1, 4, 6, hex(0x9c968a));
            c.rect(12, 2, 2, 4, hex(0xc4beb2));
        } else {
            for (int i = 0; i < 9; ++i) c.rect(4 + i, 2 + std::abs(i - 4) / 2, 1, 2, hex(0x9c968a));
        }
        break;
    case ItemId::WoodWall:
        c.rect(2, 3, 12, 10, hex(0xa37442));
        for (int y : {6, 9}) c.rect(2, y, 12, 1, hex(0x6e4c27));
        c.rect(7, 3, 1, 3, hex(0x6e4c27));
        c.rect(5, 6, 1, 3, hex(0x6e4c27));
        c.rect(10, 9, 1, 4, hex(0x6e4c27));
        break;
    case ItemId::Campfire:
        c.rect(2, 11, 12, 2, hex(0x7a5230));
        c.ellipse(8, 7, 3.5f, 5.f, [](float nx, float ny, int, int) {
            return nx * nx + ny * ny < 0.35f ? hex(0xffe066) : hex(0xff9a1f);
        });
        break;
    default: break;
    }
    c.outline(hex(0x1e1a24));
    return c;
}

}  // namespace

namespace {
std::string outDir;

void save(const std::string& rel, const Canvas& c) {
    std::filesystem::path p = std::filesystem::path(outDir) / rel;
    std::filesystem::create_directories(p.parent_path());
    if (!stbi_write_png(p.string().c_str(), c.w, c.h, 4, c.px.data(), c.w * 4)) std::printf("FAILED %s\n", rel.c_str());
}

// Places frames side by side: the engine reads animations as horizontal strips.
Canvas strip(const std::vector<Canvas>& frames) {
    Canvas out(frames[0].w * (int)frames.size(), frames[0].h);
    for (size_t f = 0; f < frames.size(); ++f)
        for (int y = 0; y < frames[f].h; ++y)
            for (int x = 0; x < frames[f].w; ++x) out.set((int)f * frames[f].w + x, y, frames[f].px[size_t(y * frames[f].w + x)]);
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    outDir = argc > 1 ? argv[1] : "data/sprites";
    save("characters/player_front.png", strip({playerArt(false, 0), playerArt(false, 1), playerArt(false, 2)}));
    save("characters/player_back.png", strip({playerArt(true, 0), playerArt(true, 1), playerArt(true, 2)}));
    const char* itemNames[] = {"", "wood", "stone", "berries", "stone_axe", "stone_pickaxe", "wood_wall", "campfire"};
    for (int i = 1; i < (int)ItemId::Count; ++i) save(std::string("items/") + itemNames[i] + ".png", iconArt((ItemId)i));

    std::printf("placeholder art written to %s\n", outDir.c_str());
}
