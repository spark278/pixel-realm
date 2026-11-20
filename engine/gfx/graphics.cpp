#include "gfx/graphics.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <cstddef>
#include <vector>

#include "core/file_watcher.h"
#include "core/files.h"
#include "core/log.h"
#include "core/resource_report.h"
#include "platform/engine.h"
#include "stb_truetype.h"

namespace px {

static_assert(sizeof(Vertex) == sizeof(SDL_Vertex) && offsetof(Vertex, r) == offsetof(SDL_Vertex, color) &&
              offsetof(Vertex, uv) == offsetof(SDL_Vertex, tex_coord));
static_assert(sizeof(Rect) == sizeof(SDL_FRect));

namespace {
const SDL_FRect* toSdl(const Rect& r) { return reinterpret_cast<const SDL_FRect*>(&r); }
int frameDrawCalls = 0;  // this frame, by Graphics and every Font (main thread)
int lastDrawCalls = 0;   // the frame before: what drawCalls() shows
}  // namespace

int Graphics::drawCalls() const { return lastDrawCalls; }

void Graphics::endFrame() {
    lastDrawCalls = frameDrawCalls;
    frameDrawCalls = 0;
}

bool Graphics::init(Engine& engine) {
    r_ = engine.renderer.sdl();
    targets_.clear();
    if (descs_.empty()) {  // the first start: the fonts of the config
        const AppConfig& c = engine.config();
        descs_.push_back({"ui", c.font, c.fontSize});
        descs_.insert(descs_.end(), c.fonts.begin(), c.fonts.end());
    }
    loadFonts();
    return true;  // shapes and sprites still draw without fonts
}

bool Graphics::loadFont(const FontDesc& d) {
    if (d.name == "ui") {
        fonts_.set("ui", fonts_.fallback());
        if (r_ && !font.load(r_, d.file, d.size)) return Log::error("UI font failed to load: {}", d.file), false;
        return true;
    }
    // The Font object of a name is made once and rebuilt in place, so references to it stay valid.
    FontHandle h = fonts_.find(d.name);
    std::shared_ptr<Font> f = fonts_.loaded(h) ? fonts_.get(h) : std::make_shared<Font>();
    fonts_.set(d.name, f);
    if (r_ && !f->load(r_, d.file, d.size)) return Log::error("Font {} failed to load: {}", d.name, d.file), false;
    return true;
}

void Graphics::loadFonts() {
    for (const FontDesc& d : descs_) loadFont(d);
}

bool Graphics::addFont(FontDesc desc) {
    auto it = std::find_if(descs_.begin(), descs_.end(), [&](const FontDesc& d) { return d.name == desc.name; });
    if (it != descs_.end()) *it = desc;
    else descs_.push_back(desc);
    bool ok = loadFont(desc);
    if (watcher_) watchFiles(*watcher_);
    return ok;
}

void Graphics::watchFiles(FileWatcher& watcher) {
    watcher_ = &watcher;
    std::vector<std::string> files;
    for (const FontDesc& d : descs_)
        if (std::find(files.begin(), files.end(), d.file) == files.end()) files.push_back(d.file);
    watcher.watch("fonts", files, [this](const std::vector<std::string>& changed) {
        for (const FontDesc& d : descs_)
            if (std::find(changed.begin(), changed.end(), d.file) != changed.end()) loadFont(d);
    });
}

void Graphics::report(ResourceReport& out) const {
    int glyphs = 0, textures = 0;
    size_t bytes = 0;
    fonts_.forEach([&](const std::string&, const std::shared_ptr<Font>& f) {
        glyphs += f->glyphs(), bytes += f->texture().bytes(), textures += f->texture() ? 1 : 0;
    });
    out.add(std::format("Шрифти ({})", fonts_.size()), glyphs, 0, bytes, textures);
}

void Graphics::onRendererLost() {
    fonts_.forEach([](const std::string&, const std::shared_ptr<Font>& f) { f->unload(); });
    r_ = nullptr;
    targets_.clear();
}

uint32_t nextCodepoint(std::string_view s, size_t& i) {
    unsigned char c = (unsigned char)s[i++];
    if (c < 0x80) return c;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t cp = c & (0x3F >> extra);
    for (int k = 0; k < extra && i < s.size(); ++k) cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
    return cp;
}

bool Font::load(SDL_Renderer* r, const std::string& rel, int pixelHeight) {
    auto ttf = Files::read(rel);
    if (!ttf) {
        Log::error("Font not found: {}", rel);
        return false;
    }
    struct Range { int first, count; };
    // ASCII, Latin-1 punctuation (« » °), Cyrillic with Ukrainian letters, Ґґ, dashes/quotes/ellipsis, №.
    const Range ranges[] = {{32, 95}, {0xA0, 32}, {0x400, 0x60}, {0x490, 2}, {0x2010, 0x17}, {0x2116, 1}};
    const int W = 512, H = 256;
    std::vector<unsigned char> alpha(W * H);
    stbtt_pack_context pc;
    if (!stbtt_PackBegin(&pc, alpha.data(), W, H, 0, 1, nullptr)) return false;
    stbtt_PackSetOversampling(&pc, 1, 1);

    std::vector<std::vector<stbtt_packedchar>> packed;
    std::vector<stbtt_pack_range> packRanges;
    for (const Range& rg : ranges) packed.emplace_back(rg.count);
    for (size_t i = 0; i < std::size(ranges); ++i) {
        stbtt_pack_range pr{};
        pr.font_size = (float)pixelHeight;
        pr.first_unicode_codepoint_in_range = ranges[i].first;
        pr.num_chars = ranges[i].count;
        pr.chardata_for_range = packed[i].data();
        packRanges.push_back(pr);
    }
    const unsigned char* data = reinterpret_cast<const unsigned char*>(ttf->data());
    stbtt_PackFontRanges(&pc, data, 0, packRanges.data(), (int)packRanges.size());
    stbtt_PackEnd(&pc);

    stbtt_fontinfo info;
    stbtt_InitFont(&info, data, stbtt_GetFontOffsetForIndex(data, 0));
    int ascent, descent, gap;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    float scale = stbtt_ScaleForPixelHeight(&info, (float)pixelHeight);
    float baseline = std::round(ascent * scale);

    // Hard threshold turns the antialiased atlas into clean pixels.
    std::vector<unsigned char> rgba(W * H * 4);
    for (int i = 0; i < W * H; ++i) {
        rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = alpha[i] >= 110 ? 255 : 0;
    }
    unload();
    tex_ = Texture::create(r, W, H, rgba.data());
    if (!tex_) return false;
    r_ = r;

    for (size_t i = 0; i < std::size(ranges); ++i)
        for (int k = 0; k < ranges[i].count; ++k) {
            const stbtt_packedchar& p = packed[i][k];
            glyphs_[ranges[i].first + k] = {{(float)p.x0, (float)p.y0, (float)(p.x1 - p.x0), (float)(p.y1 - p.y0)},
                                            std::round(p.xoff), std::round(p.yoff + baseline), p.xadvance};
        }
    height_ = pixelHeight;
    return true;
}

void Font::unload() {
    tex_.reset();
    r_ = nullptr;
    glyphs_.clear();
}

void Font::draw(float x, float y, std::string_view s, Color c, int scale) const {
    if (!tex_ || s.empty()) return;
    vertices_.clear();
    indices_.clear();
    const float cr = c.r / 255.f, cg = c.g / 255.f, cb = c.b / 255.f, ca = c.a / 255.f;
    const float atlasW = (float)tex_.w(), atlasH = (float)tex_.h();
    float pen = std::round(x), top = std::round(y);
    for (size_t i = 0; i < s.size();) {
        uint32_t cp = nextCodepoint(s, i);
        auto it = glyphs_.find(cp);
        if (it == glyphs_.end()) it = glyphs_.find('?');
        if (it == glyphs_.end()) continue;
        const Glyph& g = it->second;
        if (g.src.w > 0) {
            float x0 = pen + g.xoff * scale, y0 = top + g.yoff * scale, x1 = x0 + g.src.w * scale, y1 = y0 + g.src.h * scale;
            float u0 = g.src.x / atlasW, v0 = g.src.y / atlasH;
            float u1 = (g.src.x + g.src.w) / atlasW, v1 = (g.src.y + g.src.h) / atlasH;
            int base = (int)vertices_.size();
            vertices_.push_back({{x0, y0}, cr, cg, cb, ca, {u0, v0}});
            vertices_.push_back({{x1, y0}, cr, cg, cb, ca, {u1, v0}});
            vertices_.push_back({{x1, y1}, cr, cg, cb, ca, {u1, v1}});
            vertices_.push_back({{x0, y1}, cr, cg, cb, ca, {u0, v1}});
            for (int k : {0, 1, 2, 0, 2, 3}) indices_.push_back(base + k);
        }
        pen += g.advance * scale;
    }
    if (vertices_.empty()) return;
    SDL_SetTextureColorMod(tex_.sdl(), 255, 255, 255);
    SDL_SetTextureAlphaMod(tex_.sdl(), 255);
    ++frameDrawCalls;
    SDL_RenderGeometry(r_, tex_.sdl(), reinterpret_cast<const SDL_Vertex*>(vertices_.data()), (int)vertices_.size(),
                       indices_.data(), (int)indices_.size());
}

int Font::width(std::string_view s, int scale) const {
    float w = 0;
    for (size_t i = 0; i < s.size();) {
        auto it = glyphs_.find(nextCodepoint(s, i));
        if (it != glyphs_.end()) w += it->second.advance;
    }
    return (int)std::ceil(w) * scale;
}

void Graphics::sprite(const Sprite& s, int frame, float x, float y, Color tint, uint8_t alpha, bool flipX) {
    Rect src = s.src(frame);
    Rect dst{std::round(x - (flipX ? s.w - 1 - s.footX : s.footX)), std::round(y - s.footY), (float)s.w, (float)s.h};
    SDL_Texture* t = s.texture->sdl();
    SDL_SetTextureColorMod(t, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(t, alpha);
    ++frameDrawCalls;
    if (flipX) SDL_RenderTextureRotated(r_, t, toSdl(src), toSdl(dst), 0, nullptr, SDL_FLIP_HORIZONTAL);
    else SDL_RenderTexture(r_, t, toSdl(src), toSdl(dst));
}

void Graphics::spriteIn(const Sprite& s, int frame, Rect dst, Color tint) {
    Rect src = s.src(frame);
    SDL_Texture* t = s.texture->sdl();
    SDL_SetTextureColorMod(t, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(t, tint.a);
    ++frameDrawCalls;
    SDL_RenderTexture(r_, t, toSdl(src), toSdl(dst));
}

void Graphics::image(const Texture& t, Rect dst, Color tint) {
    SDL_SetTextureColorMod(t.sdl(), tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(t.sdl(), tint.a);
    ++frameDrawCalls;
    SDL_RenderTexture(r_, t.sdl(), nullptr, toSdl(dst));
}

void Graphics::image(const Texture& t, Color tint) {
    SDL_SetTextureColorMod(t.sdl(), tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(t.sdl(), tint.a);
    ++frameDrawCalls;
    SDL_RenderTexture(r_, t.sdl(), nullptr, nullptr);
}

void Graphics::geometry(const Vertex* v, int count, const int* indices, int indexCount, const Texture* t) {
    SDL_Texture* tex = t ? t->sdl() : nullptr;
    if (tex) {
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(tex, 255);
    }
    ++frameDrawCalls;
    SDL_RenderGeometry(r_, tex, reinterpret_cast<const SDL_Vertex*>(v), count, indices, indexCount);
}

void Graphics::fillRect(Rect rc, Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    ++frameDrawCalls;
    SDL_RenderFillRect(r_, toSdl(rc));
}

void Graphics::fill(Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    ++frameDrawCalls;
    SDL_RenderFillRect(r_, nullptr);
}

void Graphics::clear(Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    ++frameDrawCalls;
    SDL_RenderClear(r_);
}

void Graphics::rect(Rect rc, Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    ++frameDrawCalls;
    SDL_RenderRect(r_, toSdl(rc));
}

void Graphics::panel(Rect rc, Color fill, Color border) {
    fillRect(rc, fill);
    rect(rc, border);
}

void Graphics::text(float x, float y, std::string_view s, Color c, bool shadow, int scale, FontHandle h) {
    const Font& f = fontOf(h);
    if (shadow) f.draw(x + scale, y + scale, s, {0, 0, 0, (uint8_t)(c.a * 0.7f)}, scale);
    f.draw(x, y, s, c, scale);
}

void Graphics::setClip(Rect clip) {
    SDL_Rect rc{(int)clip.x, (int)clip.y, (int)clip.w, (int)clip.h};
    SDL_SetRenderClipRect(r_, &rc);
}

void Graphics::resetClip() { SDL_SetRenderClipRect(r_, nullptr); }

Texture Graphics::createTexture(int w, int h, const uint8_t* rgba, Filter filter) { return Texture::create(r_, w, h, rgba, filter); }

Texture Graphics::createTarget(int w, int h, Filter filter) { return Texture::createTarget(r_, w, h, filter); }

void Graphics::pushTarget(const Texture& target) {
    targets_.push_back(SDL_GetRenderTarget(r_));
    SDL_SetRenderTarget(r_, target.sdl());
}

void Graphics::popTarget() {
    if (targets_.empty()) return;
    SDL_SetRenderTarget(r_, targets_.back());
    targets_.pop_back();
}

}  // namespace px
