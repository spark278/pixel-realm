#include "gfx/renderer.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/file_watcher.h"
#include "core/files.h"
#include "core/log.h"

namespace px {

void Renderer::configure(RenderConfig config) {
    config_ = std::move(config);
    zoom_ = std::clamp(config_.zoom, 0, 8);
    post_.clear();
    for (const PostEffectDesc& d : config_.postEffects) addPostEffect(d);
}

bool Renderer::create(SDL_Window* window, bool gpu) {
    destroy();
    window_ = window;
    int vsync = vsync_ && !config_.uncapped ? 1 : 0;
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window_);
    SDL_SetNumberProperty(p, SDL_PROP_RENDERER_CREATE_PRESENT_VSYNC_NUMBER, vsync);
    if (gpu) {
        SDL_SetStringProperty(p, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER);
        SDL_SetBooleanProperty(p, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_SPIRV_BOOLEAN, true);
    }
    renderer_ = SDL_CreateRendererWithProperties(p);
    SDL_DestroyProperties(p);
    if (!renderer_) {
        Log::warn("Renderer ({}) failed: {}", gpu ? "gpu" : "default", SDL_GetError());
        return false;
    }
    isGpu_ = gpu;
    SDL_SetRenderVSync(renderer_, vsync);  // the GPU renderer ignores the create property
    name_ = SDL_GetRendererName(renderer_);
    if (gpu)
        if (SDL_GPUDevice* dev = SDL_GetGPURendererDevice(renderer_)) name_ += std::string(" / ") + SDL_GetGPUDeviceDriver(dev);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    Log::info("Renderer: {}", name_);
    createSoftLight();
    updateView();
    return true;
}

void Renderer::destroy() {
    destroyTargets();
    softLight_.reset();
    if (renderer_) SDL_DestroyRenderer(renderer_), renderer_ = nullptr;
}

void Renderer::setVsync(bool on) {
    vsync_ = on;
    if (renderer_) SDL_SetRenderVSync(renderer_, on && !config_.uncapped ? 1 : 0);
}

// Soft round light, drawn additively into the light map.
void Renderer::createSoftLight() {
    const int S = 64;
    std::vector<Uint8> px(S * S * 4);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            float dx = (x + 0.5f) / S * 2 - 1, dy = (y + 0.5f) / S * 2 - 1;
            float k = std::max(0.f, 1.f - std::sqrt(dx * dx + dy * dy));
            Uint8* p8 = &px[(y * S + x) * 4];
            p8[0] = p8[1] = p8[2] = 255;
            p8[3] = (Uint8)(std::pow(k, 1.4f) * 255);  // softer than k^2: light reaches further
        }
    softLight_ = Texture::create(renderer_, S, S, px.data(), Filter::Linear);
    softLight_.setBlend(Blend::Add);
}

// ---- the view ----

void Renderer::setZoom(int zoom) {
    zoom_ = std::clamp(zoom, 1, 8);
    updateView();
}

void Renderer::updateView() {
    if (!renderer_) return;
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    if (zoom_ == 0) zoom_ = std::max(1, (int)std::lround(ph / (float)config_.targetViewHeight));
    viewW_ = std::max(1, pw / zoom_);
    viewH_ = std::max(1, ph / zoom_);
    float w = (float)viewW_ * zoom_, h = (float)viewH_ * zoom_;
    viewDst_ = {std::floor((pw - w) / 2), std::floor((ph - h) / 2), w, h};
    createTargets();
}

Vec2 Renderer::windowToView(Vec2 p) const {
    float density = SDL_GetWindowPixelDensity(window_);
    return {(p.x * density - viewDst_.x) / zoom_, (p.y * density - viewDst_.y) / zoom_};
}

void Renderer::createTargets() {
    destroyTargets();
    auto target = [&](int w, int h, SDL_ScaleMode scale) {
        // RGBA32 is the GPU-native R8G8B8A8 order: no hidden conversion copy, and the GPU texture is accessible.
        SDL_Texture* t = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
        SDL_SetTextureScaleMode(t, scale);
        return t;
    };
    view_ = target(viewW_, viewH_, SDL_SCALEMODE_NEAREST);
    // The light map exists in both modes: classic multiplies it over the view, shaders sample it.
    light_ = target(std::max(1, (int)(viewW_ * LIGHT_MAP_SCALE)), std::max(1, (int)(viewH_ * LIGHT_MAP_SCALE)),
                    SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(light_, SDL_BLENDMODE_MOD);
    if (isGpu_) {
        // UI is drawn onto a transparent texture, so its colours are already multiplied by alpha.
        ui_ = target(viewW_, viewH_, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(ui_, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        for (SDL_Texture*& t : between_) t = target(viewW_, viewH_, SDL_SCALEMODE_NEAREST);
        reloadPostEffects();
    }
}

size_t Renderer::targetBytes(int* count) const {
    size_t bytes = 0;
    int n = 0;
    for (SDL_Texture* t : {view_, ui_, light_, between_[0], between_[1]}) {
        float w = 0, h = 0;
        if (t && SDL_GetTextureSize(t, &w, &h)) bytes += (size_t)w * (size_t)h * 4, ++n;
    }
    if (count) *count = n;
    return bytes;
}

void Renderer::destroyTargets() {
    for (auto& e : post_) e->shutdown();
    for (SDL_Texture** t : {&view_, &ui_, &light_, &between_[0], &between_[1]})
        if (*t) SDL_DestroyTexture(*t), *t = nullptr;
}

// ---- the post chain ----

PostEffect& Renderer::addPostEffect(PostEffectDesc desc) {
    PostEffect* e = postEffect(desc.name);
    if (e) {
        e->setDesc(std::move(desc));
    } else {
        post_.push_back(std::make_unique<PostEffect>(std::move(desc)));
        e = post_.back().get();
    }
    loadPostEffect(*e);
    if (watcher_) watchPostEffect(*e);
    return *e;
}

bool Renderer::removePostEffect(const std::string& name) {
    if (watcher_) watcher_->unwatch("shader " + name);
    return std::erase_if(post_, [&](const auto& e) { return e->name() == name; }) > 0;
}

PostEffect* Renderer::postEffect(const std::string& name) {
    for (auto& e : post_)
        if (e->name() == name) return e.get();
    return nullptr;
}

bool Renderer::shadersActive() const {
    return std::any_of(post_.begin(), post_.end(), [](const auto& e) { return e->enabled && e->ready(); });
}

void Renderer::loadPostEffect(PostEffect& e) {
    e.shutdown();
    if (!isGpu_ || !light_) return;
    const std::string& shader = e.desc().shader;
    auto spirv = Files::read(shader + ".spv");
    if (!spirv) {
        Log::warn("Shaders: data/{}.spv not found (compile it with glslang), {} is off", shader, e.name());
        return;
    }
    if (e.init(renderer_, *spirv, light_)) Log::info("Shaders: post effect {} active", e.name());
}

void Renderer::reloadPostEffects() {
    for (auto& e : post_) loadPostEffect(*e);
}

void Renderer::watchPostEffect(const PostEffect& effect) {
    const std::string& frag = effect.desc().shader;
    std::string name = effect.name();
    watcher_->watch("shader " + name, {frag, frag + ".spv"}, [this, name](const std::vector<std::string>& changed) {
        for (const std::string& f : changed)
            if (f.ends_with(".frag")) compileShader(config_.glslang, f);
        if (PostEffect* e = postEffect(name)) loadPostEffect(*e);
    });
}

void Renderer::watchFiles(FileWatcher& watcher) {
    watcher_ = &watcher;
    for (auto& e : post_) watchPostEffect(*e);
}

// ---- frame passes ----

void Renderer::beginWorld() {
    SDL_SetRenderTarget(renderer_, view_);
    const Color& c = config_.clearColor;
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255);
    SDL_RenderClear(renderer_);
}

void Renderer::beginLightMap() {
    SDL_SetRenderTarget(renderer_, light_);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
}

void Renderer::beginUi() {
    chain_.clear();
    for (auto& e : post_)
        if (e->enabled && e->ready()) chain_.push_back(e.get());
    if (!chain_.empty()) {
        SDL_SetRenderTarget(renderer_, ui_);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
        SDL_RenderClear(renderer_);
        return;
    }
    // Classic: multiply the (smoothly upscaled) light map over the world, then the UI goes on top.
    SDL_SetRenderTarget(renderer_, view_);
    if (config_.lighting) SDL_RenderTexture(renderer_, light_, nullptr, nullptr);
}

// Runs the chain beginUi picked, so the UI layer and the composite agree within the frame.
void Renderer::composite(float time) {
    if (chain_.empty()) {
        SDL_SetRenderTarget(renderer_, nullptr);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        SDL_RenderClear(renderer_);
        SDL_RenderTexture(renderer_, view_, nullptr, &viewDst_);
        return;
    }
    if (!config_.lighting) {  // nothing drew the light map: neutral light for the effects that read it
        SDL_SetRenderTarget(renderer_, light_);
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
        SDL_RenderClear(renderer_);
    }
    float w = (float)viewW_, h = (float)viewH_;
    SDL_Texture* src = view_;
    for (size_t i = 0; i + 1 < chain_.size(); ++i) {
        SDL_Texture* dst = between_[i % 2];
        SDL_SetRenderTarget(renderer_, dst);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
        SDL_RenderClear(renderer_);
        chain_[i]->draw(src, nullptr, w, h, time);
        src = dst;
    }
    SDL_SetRenderTarget(renderer_, nullptr);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    chain_.back()->draw(src, &viewDst_, w, h, time);
    SDL_RenderTexture(renderer_, ui_, nullptr, &viewDst_);
}

void compileShader(const std::string& glslang, const std::string& fragRel) {
    std::string exe = Files::fullPath(glslang);
    std::string src = Files::fullPath(fragRel), out = src + ".spv";
    const char* argv[] = {exe.c_str(), "-V", src.c_str(), "-o", out.c_str(), nullptr};
    SDL_Process* proc = SDL_CreateProcess(argv, true);
    if (!proc) {
        Log::warn("Shaders: cannot run glslang ({}), compile {} manually", SDL_GetError(), fragRel);
        return;
    }
    size_t len = 0;
    int code = -1;
    char* output = static_cast<char*>(SDL_ReadProcess(proc, &len, &code));
    if (code != 0) Log::error("Shader compile failed:\n{}", output ? output : "");
    else Log::info("Shader compiled: {}", fragRel);
    SDL_free(output);
    SDL_DestroyProcess(proc);
}

}  // namespace px
