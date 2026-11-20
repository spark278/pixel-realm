#include "gfx/texture.h"

#include <SDL3/SDL.h>

#include <atomic>

namespace px {

namespace {
std::atomic<int> liveCount_{0};
std::atomic<size_t> liveBytes_{0};

void track(int w, int h, int sign) {
    liveCount_ += sign;
    if (sign > 0) liveBytes_ += (size_t)w * h * 4;
    else liveBytes_ -= (size_t)w * h * 4;
}

SDL_ScaleMode scaleMode(Filter f) { return f == Filter::Linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST; }

SDL_Texture* make(SDL_Renderer* r, int w, int h, SDL_TextureAccess access, Filter filter) {
    SDL_Texture* t = r ? SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, access, w, h) : nullptr;
    if (t) {
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, scaleMode(filter));
    }
    return t;
}
}  // namespace

Texture& Texture::operator=(Texture&& o) noexcept {
    if (this != &o) {
        reset();
        tex_ = o.tex_, w_ = o.w_, h_ = o.h_;
        o.tex_ = nullptr, o.w_ = o.h_ = 0;
    }
    return *this;
}

Texture Texture::create(SDL_Renderer* r, int w, int h, const uint8_t* rgba, Filter filter) {
    Texture t;
    t.tex_ = make(r, w, h, SDL_TEXTUREACCESS_STATIC, filter);
    if (!t.tex_) return t;
    if (rgba) SDL_UpdateTexture(t.tex_, nullptr, rgba, w * 4);
    t.w_ = w, t.h_ = h;
    track(w, h, 1);
    return t;
}

Texture Texture::createTarget(SDL_Renderer* r, int w, int h, Filter filter) {
    Texture t;
    t.tex_ = make(r, w, h, SDL_TEXTUREACCESS_TARGET, filter);
    if (t.tex_) t.w_ = w, t.h_ = h, track(w, h, 1);
    return t;
}

int Texture::liveCount() { return liveCount_.load(); }
size_t Texture::liveBytes() { return liveBytes_.load(); }

void Texture::reset() {
    if (tex_) SDL_DestroyTexture(tex_), track(w_, h_, -1);
    tex_ = nullptr;
    w_ = h_ = 0;
}

void Texture::setFilter(Filter filter) {
    if (tex_) SDL_SetTextureScaleMode(tex_, scaleMode(filter));
}

void Texture::setBlend(Blend blend) {
    if (!tex_) return;
    SDL_BlendMode m = blend == Blend::Add ? SDL_BLENDMODE_ADD : blend == Blend::None ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND;
    SDL_SetTextureBlendMode(tex_, m);
}

}  // namespace px
