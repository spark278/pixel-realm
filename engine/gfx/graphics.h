#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/math.h"
#include "core/resource_table.h"
#include "gfx/assets.h"
#include "gfx/texture.h"
#include "platform/subsystem.h"

struct SDL_Renderer;
struct SDL_Texture;

namespace px {

// A corner of a triangle for Graphics::geometry: position in view pixels, colour 0..1, texture coordinate 0..1.
struct Vertex {
    Vec2 pos;
    float r = 1, g = 1, b = 1, a = 1;
    Vec2 uv;
};

// Pixel font baked from a TTF with stb_truetype. Glyphs are thresholded (no smoothing),
// so a pixel font like Press Start 2P stays crisp. Covers Latin and Cyrillic incl. Ukrainian.
class Font {
public:
    // Engine side (Graphics builds its fonts): `rel` is a TTF under data/.
    bool load(SDL_Renderer* r, const std::string& rel, int pixelHeight);
    void unload();
    // `scale` draws every font pixel as scale x scale pixels: big pixel-art titles stay crisp.
    void draw(float x, float y, std::string_view utf8, Color color, int scale = 1) const;
    int width(std::string_view utf8, int scale = 1) const;
    int height() const { return height_; }
    int glyphs() const { return (int)glyphs_.size(); }
    const Texture& texture() const { return tex_; }

private:
    struct Glyph {
        Rect src;
        float xoff, yoff, advance;
    };
    std::unordered_map<uint32_t, Glyph> glyphs_;
    SDL_Renderer* r_ = nullptr;
    Texture tex_;
    int height_ = 8;
    // Reused buffers: a whole string becomes one geometry call.
    mutable std::vector<Vertex> vertices_;
    mutable std::vector<int> indices_;
};

// A named font: a TTF from data/ baked at one pixel size (AppConfig::fonts, Graphics::addFont).
struct FontDesc {
    std::string name;
    std::string file;  // under data/
    int size = 8;
};
// A font by name: gfx.fontHandle("title") once, gfx.text(..., handle) every frame without a string lookup.
using FontHandle = Handle<std::shared_ptr<Font>>;

// Everything the game draws goes through here, in view (low resolution) pixels, into the current
// target: the pass the renderer is in (world, light map, UI) or a texture from pushTarget().
// Owns the fonts and rebuilds them when the renderer changes or their TTF changes (hot reload).
// `font` is the UI font (AppConfig::font, fontSize), named "ui"; AppConfig::fonts and addFont() add more
// by name. They live in stable slots like sprites: an unknown name gives the UI font until a font with
// that name is added, and a reference from fontOf() stays valid across reloads.
class Graphics : public Subsystem {
public:
    const char* name() const override { return "graphics"; }
    bool needsWindow() const override { return true; }
    bool init(Engine& engine) override;
    void shutdown() override { onRendererLost(); }
    void onRendererLost() override;
    void onRendererReady(Engine& engine) override { init(engine); }
    void watchFiles(FileWatcher& watcher) override;
    void reload() override { loadFonts(); }  // every font from its TTF again
    void report(ResourceReport& out) const override;

    Font font;  // the UI font: text() without a font handle

    // Adds a font, or changes the one with the same name in place (its handles stay valid). It is built
    // right away when there is a renderer, and again on every renderer change.
    bool addFont(FontDesc desc);
    FontHandle fontHandle(std::string_view name) { return fonts_.handle(name); }
    const Font& fontOf(FontHandle h) const { return *fonts_.get(h); }
    const ResourceTable<std::shared_ptr<Font>>& fonts() const { return fonts_; }
    const std::vector<FontDesc>& fontDescs() const { return descs_; }

    // Draws a sprite with its foot pixel at (x, y). Positions are rounded so pixels stay crisp.
    void sprite(const Sprite& s, int frame, float x, float y, Color tint = WHITE, uint8_t alpha = 255, bool flipX = false);
    // Draws a sprite stretched into a rectangle (icons, previews).
    void spriteIn(const Sprite& s, int frame, Rect dst, Color tint = WHITE);
    // Draws a whole texture stretched into `dst`, or over the whole target. tint.a is the opacity.
    void image(const Texture& t, Rect dst, Color tint = WHITE);
    void image(const Texture& t, Color tint = WHITE);
    // Triangles (three indices each), untextured when `t` is null.
    void geometry(const Vertex* vertices, int count, const int* indices, int indexCount, const Texture* t = nullptr);
    void fillRect(Rect rect, Color c);
    void fill(Color c);   // blends `c` over the whole target
    void clear(Color c);  // replaces every pixel of the target with `c`
    void rect(Rect rect, Color c);
    void panel(Rect rect, Color fill, Color border);
    // `f`: a font from fontHandle(); without one, the UI font.
    void text(float x, float y, std::string_view s, Color c = WHITE, bool shadow = true, int scale = 1, FontHandle f = {});
    int textWidth(std::string_view s, int scale = 1, FontHandle f = {}) const { return fontOf(f).width(s, scale); }

    // Only pixels inside `clip` (whole pixels of the target) are drawn until resetClip().
    void setClip(Rect clip);
    void resetClip();

    Texture createTexture(int w, int h, const uint8_t* rgba, Filter filter = Filter::Nearest);
    Texture createTarget(int w, int h, Filter filter = Filter::Nearest);
    // Draws into `target` until the matching popTarget(); pushes nest.
    void pushTarget(const Texture& target);
    void popTarget();

    // Draw calls of the last finished frame made through Graphics and the fonts (SDL may batch them further).
    int drawCalls() const;
    void endFrame();  // Engine::endFrame

    SDL_Renderer* sdl() const { return r_; }  // engine side

private:
    bool loadFont(const FontDesc& desc);
    void loadFonts();

    SDL_Renderer* r_ = nullptr;
    std::vector<SDL_Texture*> targets_;  // what pushTarget() replaced
    std::vector<FontDesc> descs_;        // "ui" first, then the others in the order they were added
    // `font` itself (a pointer that owns nothing) is "ui" and the fallback; the others are owned here.
    ResourceTable<std::shared_ptr<Font>> fonts_{std::shared_ptr<Font>(std::shared_ptr<Font>(), &font)};
    FileWatcher* watcher_ = nullptr;
};

// Decodes one code point from UTF-8 and advances `i`.
uint32_t nextCodepoint(std::string_view s, size_t& i);

}  // namespace px
