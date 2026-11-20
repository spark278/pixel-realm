#include "gfx/post_process.h"

#include "core/log.h"

namespace px {

PostEffect::PostEffect(PostEffectDesc desc) : desc_(std::move(desc)) {}

bool PostEffect::init(SDL_Renderer* renderer, const std::string& spirv, SDL_Texture* lightMap) {
    shutdown();
    r_ = renderer;
    device_ = SDL_GetGPURendererDevice(renderer);
    if (!device_ || !(SDL_GetGPUShaderFormats(device_) & SDL_GPU_SHADERFORMAT_SPIRV)) {
        Log::warn("Shaders: this renderer has no SPIR-V GPU device");
        return false;
    }

    SDL_GPUShaderCreateInfo info{};
    info.code = reinterpret_cast<const Uint8*>(spirv.data());
    info.code_size = spirv.size();
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_samplers = desc_.lightMap ? 2 : 1;
    info.num_uniform_buffers = 1;
    shader_ = SDL_CreateGPUShader(device_, &info);
    if (!shader_) {
        Log::error("Shaders: cannot create {}: {}", desc_.name, SDL_GetError());
        shutdown();
        return false;
    }

    SDL_GPURenderStateCreateInfo ci{};
    ci.fragment_shader = shader_;
    SDL_GPUTextureSamplerBinding light{};
    if (desc_.lightMap) {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;  // smooth light, unlike the crisp pixels
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_ = SDL_CreateGPUSampler(device_, &si);
        light.texture = static_cast<SDL_GPUTexture*>(
            SDL_GetPointerProperty(SDL_GetTextureProperties(lightMap), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        light.sampler = sampler_;
        if (!light.texture || !sampler_) {
            Log::error("Shaders: light map is not a GPU texture");
            shutdown();
            return false;
        }
        ci.num_sampler_bindings = 1;
        ci.sampler_bindings = &light;
    }
    state_ = SDL_CreateGPURenderState(renderer, &ci);
    if (!state_) {
        Log::error("Shaders: cannot create render state for {}: {}", desc_.name, SDL_GetError());
        shutdown();
        return false;
    }
    return true;
}

void PostEffect::shutdown() {
    if (state_) SDL_DestroyGPURenderState(state_);
    if (sampler_) SDL_ReleaseGPUSampler(device_, sampler_);
    if (shader_) SDL_ReleaseGPUShader(device_, shader_);
    state_ = nullptr;
    sampler_ = nullptr;
    shader_ = nullptr;
    device_ = nullptr;
}

void PostEffect::draw(SDL_Texture* src, const SDL_FRect* dst, float viewW, float viewH, float time) {
    const float header[4] = {viewW, viewH, time, 0};
    uniforms_.assign(params_.begin(), params_.end());
    if (uniforms_.size() < sizeof header) uniforms_.resize(sizeof header);  // at least a std140 vec4
    std::memcpy(uniforms_.data(), header, 3 * sizeof(float));
    SDL_SetGPURenderStateFragmentUniforms(state_, 0, uniforms_.data(), (Uint32)uniforms_.size());
    SDL_SetGPURenderState(r_, state_);
    SDL_RenderTexture(r_, src, nullptr, dst);
    SDL_SetGPURenderState(r_, nullptr);
}

}  // namespace px
