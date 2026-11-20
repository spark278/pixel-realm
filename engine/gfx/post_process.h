#pragma once
#include <SDL3/SDL.h>

#include <cstring>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace px {

// One effect of the post chain (AppConfig::postEffects, Renderer::addPostEffect).
struct PostEffectDesc {
    std::string name;       // unique in the chain: Renderer::postEffect(name), Lua gfx.set_effect(name, on)
    std::string shader;     // data-relative .frag; <shader>.spv is loaded, the .frag is for hot reload
    bool lightMap = false;  // the shader samples the light map at sampler 1
};

// One full-screen effect of the post chain (Renderer). Works only with the SDL GPU renderer
// (Vulkan on Windows/Android) and a SPIR-V fragment shader. Bindings follow SDL_GPU rules:
//   set 2, binding 0  the image so far: the game view for the first effect (nearest filtering)
//   set 2, binding 1  the light map, when desc.lightMap (smooth filtering)
//   set 3, binding 0  uniform block (std140) that starts with `vec2 resolution; float time;`
//                     (view size and seconds, filled by the engine) and goes on with setParams' values.
class PostEffect {
public:
    explicit PostEffect(PostEffectDesc desc);
    ~PostEffect() { shutdown(); }
    PostEffect(const PostEffect&) = delete;
    PostEffect& operator=(const PostEffect&) = delete;

    const std::string& name() const { return desc_.name; }
    const PostEffectDesc& desc() const { return desc_; }
    bool ready() const { return state_ != nullptr; }
    bool enabled = true;

    // The whole uniform block as a struct, kept in sync with the shader; its first 12 bytes
    // (resolution, time) are overwritten when drawing. Kept across renderer changes.
    template <class T>
    void setParams(const T& params) {
        static_assert(std::is_trivially_copyable_v<T>);
        params_.resize(sizeof(T));
        std::memcpy(params_.data(), &params, sizeof(T));
    }

    // ---- Renderer ----
    // A new shader or light map input under the same name (addPostEffect); init() again to use it.
    void setDesc(PostEffectDesc desc) { desc_ = std::move(desc); }
    bool init(SDL_Renderer* renderer, const std::string& spirv, SDL_Texture* lightMap);
    void shutdown();
    // Draws `src` into `dst` (nullptr: the whole target) through the shader.
    void draw(SDL_Texture* src, const SDL_FRect* dst, float viewW, float viewH, float time);

private:
    PostEffectDesc desc_;
    std::vector<unsigned char> params_;
    std::vector<unsigned char> uniforms_;  // params_ with the engine's header, reused every frame
    SDL_Renderer* r_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* shader_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPURenderState* state_ = nullptr;
};

}  // namespace px
