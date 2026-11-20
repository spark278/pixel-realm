#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "core/math.h"
#include "gfx/post_process.h"
#include "gfx/texture.h"

namespace px {

class FileWatcher;

struct RenderConfig {
    int targetViewHeight = 340;  // picks the zoom when `zoom` is 0
    int zoom = 0;                // starting zoom, 1..8; 0: from targetViewHeight
    Color clearColor{16, 14, 22, 255};
    bool lighting = false;       // light map pass, multiplied over the view
    std::vector<PostEffectDesc> postEffects;  // the post chain, first to last (shader mode only)
    std::string glslang;         // data-relative compiler for hot reload of the post shaders
    bool uncapped = false;       // never wait for vsync (benchmark)
};

// The SDL renderer and the low-resolution pixel view it draws through.
//
// The game draws into a small view texture that is scaled to the window by a whole number
// (crisp pixels at any size). A frame sets the target for each Layer of the RenderPipeline:
//   beginWorld()     view target, cleared to clearColor
//   beginLightMap()  light map target (lightMapScale() of the view), cleared to black; lights are added
//   beginUi()        classic: light map multiplied over the view, UI drawn on top of it;
//                    shaders: a separate transparent UI layer, never lit or post-processed
//   composite()      view (through the post chain if active) and the UI layer into the window
//   beginDebug()     the window, at full resolution
//   present()
//
// Post chain (shader mode): every enabled, compiled effect in order. Each one but the last draws
// into a view-sized texture that the next one reads; the last one draws into the window. Without
// lighting the light map is white, so effects that use it see neutral light.
//
// Two kinds of renderer:
//   classic - the platform default (Direct3D 11 on Windows), no custom shaders;
//   gpu     - SDL GPU renderer (Vulkan) with the post chain and a smooth light map.
class Renderer {
public:
    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer() { destroy(); }

    void configure(RenderConfig config);
    // Creates the renderer for `window` with its own textures (view targets, soft light).
    bool create(SDL_Window* window, bool gpu);
    // Frees every texture the renderer owns and the renderer itself. Textures made by others must go first.
    void destroy();

    SDL_Renderer* sdl() const { return renderer_; }
    bool isGpu() const { return isGpu_; }
    const std::string& name() const { return name_; }  // "direct3d11", "gpu / vulkan"...

    void setVsync(bool on);
    bool vsync() const { return vsync_; }
    // Shaders need the gpu renderer: after a change, needsRecreate() asks for a new one between frames.
    void requestShaders(bool on) { wantShaders_ = on; }
    bool shadersRequested() const { return wantShaders_; }
    bool shadersActive() const;  // an enabled post effect is compiled and runs this frame
    bool needsRecreate() const { return renderer_ && wantShaders_ != isGpu_; }

    // The post chain. Effects (and their params) are kept when the renderer is recreated.
    // Adding one with an existing name changes that effect in place: the same object (pointers to it stay
    // valid), the same place in the chain, its params and `enabled` kept; only the shader and lightMap change.
    PostEffect& addPostEffect(PostEffectDesc desc);
    bool removePostEffect(const std::string& name);
    PostEffect* postEffect(const std::string& name);
    const std::vector<std::unique_ptr<PostEffect>>& postEffects() const { return post_; }
    void reloadPostEffects();
    // Hot reload of the post shaders: a changed .frag is compiled with glslang, a changed .spv is loaded.
    void watchFiles(FileWatcher& watcher);

    // The view: size in view pixels, where it lies in the window, and the zoom between them.
    void setZoom(int zoom);  // 1..8
    int zoom() const { return zoom_; }
    int viewW() const { return viewW_; }
    int viewH() const { return viewH_; }
    Rect viewRect() const { return {viewDst_.x, viewDst_.y, viewDst_.w, viewDst_.h}; }  // in window pixels
    void updateView();  // after the window size changed
    Vec2 windowToView(Vec2 windowPoint) const;  // window coordinates (SDL points) -> view pixels
    float lightMapScale() const { return LIGHT_MAP_SCALE; }

    void beginWorld();
    void beginLightMap();
    void beginUi();
    void composite(float time);
    void beginDebug() { SDL_SetRenderTarget(renderer_, nullptr); }
    void present() { SDL_RenderPresent(renderer_); }

    // Radial white gradient, added to the target: lights in the light map, glows in the UI.
    const Texture& softLight() const { return softLight_; }
    // The view targets (view, UI, light map, between post effects): GPU bytes and how many.
    size_t targetBytes(int* count = nullptr) const;

private:
    static constexpr float LIGHT_MAP_SCALE = 0.5f;  // the light map is smooth anyway

    void createSoftLight();
    void createTargets();
    void destroyTargets();
    void loadPostEffect(PostEffect& effect);
    void watchPostEffect(const PostEffect& effect);

    RenderConfig config_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture *view_ = nullptr, *ui_ = nullptr, *light_ = nullptr;
    SDL_Texture* between_[2] = {};  // ping-pong targets between post effects
    Texture softLight_;
    std::vector<std::unique_ptr<PostEffect>> post_;
    std::vector<PostEffect*> chain_;  // this frame's running effects
    FileWatcher* watcher_ = nullptr;
    SDL_FRect viewDst_{};
    int viewW_ = 640, viewH_ = 360, zoom_ = 0;
    bool isGpu_ = false, wantShaders_ = false, vsync_ = true;
    std::string name_;
};

// Dev hot reload: compiles a GLSL fragment shader to <frag>.spv with glslang (data-relative paths).
void compileShader(const std::string& glslang, const std::string& fragRel);

}  // namespace px
