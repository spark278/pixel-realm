#include "gfx/sprite_batch.h"

#include <algorithm>
#include <cmath>

#include "core/profiler.h"

namespace px {

void SpriteBatch::begin() {
    items_.clear();
    culling_ = false;
    stats_ = {};
}

void SpriteBatch::begin(Rect cull) {
    begin();
    cull_ = cull;
    culling_ = true;
}

bool SpriteBatch::add(const Texture* t, Rect src, Rect dst, float depth, Color color, bool flipX) {
    if (!t) return false;
    if (culling_ && (dst.x >= cull_.x + cull_.w || dst.x + dst.w <= cull_.x || dst.y >= cull_.y + cull_.h ||
                     dst.y + dst.h <= cull_.y)) {
        ++stats_.culled;
        return false;
    }
    items_.push_back({depth, (uint32_t)items_.size(), t, src, dst, color, flipX});
    ++stats_.sprites;
    return true;
}

bool SpriteBatch::sprite(const Sprite& s, int frame, float x, float y, float depth, Color tint, uint8_t alpha, bool flipX) {
    Rect dst{std::round(x - (flipX ? s.w - 1 - s.footX : s.footX)), std::round(y - s.footY), (float)s.w, (float)s.h};
    return add(s.texture, s.src(frame), dst, depth, {tint.r, tint.g, tint.b, alpha}, flipX);
}

bool SpriteBatch::spriteIn(const Sprite& s, int frame, Rect dst, float depth, Color tint) {
    return add(s.texture, s.src(frame), dst, depth, tint, false);
}

void SpriteBatch::prepare() {
    if (sortByDepth)
        std::sort(items_.begin(), items_.end(), [](const Item& a, const Item& b) {
            return a.depth < b.depth || (a.depth == b.depth && a.order < b.order);
        });
    vertices_.clear();
    runs_.clear();
    vertices_.reserve(items_.size() * 4);
    for (const Item& it : items_) {
        // Texture coordinates as SDL_RenderTexture computes them, so the pixels match exactly.
        float tw = it.texture->w() > 0 ? (float)it.texture->w() : 1.f, th = it.texture->h() > 0 ? (float)it.texture->h() : 1.f;
        float u0 = it.src.x / tw, v0 = it.src.y / th, u1 = (it.src.x + it.src.w) / tw, v1 = (it.src.y + it.src.h) / th;
        if (it.flipX) std::swap(u0, u1);
        float x0 = it.dst.x, y0 = it.dst.y, x1 = it.dst.x + it.dst.w, y1 = it.dst.y + it.dst.h;
        float r = it.color.r / 255.f, g = it.color.g / 255.f, b = it.color.b / 255.f, a = it.color.a / 255.f;
        vertices_.push_back({{x0, y0}, r, g, b, a, {u0, v0}});
        vertices_.push_back({{x1, y0}, r, g, b, a, {u1, v0}});
        vertices_.push_back({{x1, y1}, r, g, b, a, {u1, v1}});
        vertices_.push_back({{x0, y1}, r, g, b, a, {u0, v1}});
        if (runs_.empty() || runs_.back().texture != it.texture) runs_.push_back({it.texture, (int)(vertices_.size() / 4) - 1, 0});
        ++runs_.back().count;
    }
}

void SpriteBatch::end(Graphics& gfx) {
    PROFILE("sprite batch");
    prepare();
    size_t quads = 0;
    for (const Run& r : runs_) quads = std::max(quads, (size_t)r.count);
    while (indices_.size() < quads * 6) {
        int base = (int)(indices_.size() / 6) * 4;
        for (int k : {0, 1, 2, 0, 2, 3}) indices_.push_back(base + k);
    }
    for (const Run& r : runs_)
        gfx.geometry(vertices_.data() + r.first * 4, r.count * 4, indices_.data(), r.count * 6, r.texture);
    stats_.drawCalls = (int)runs_.size();
    items_.clear();
}

}  // namespace px
