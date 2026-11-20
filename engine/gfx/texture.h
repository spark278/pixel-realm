#pragma once
#include <cstddef>
#include <cstdint>

struct SDL_Renderer;
struct SDL_Texture;

namespace px {

enum class Filter { Nearest, Linear };
// How a texture is mixed into the target: alpha blending, added light, or copied as is.
enum class Blend { Alpha, Add, None };

// A GPU image (or a render target) made by Graphics. Move-only; the destructor frees it.
// Textures live as long as the renderer: free them in onRendererLost() and make them again
// when they are next needed.
class Texture {
public:
    Texture() = default;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& o) noexcept { *this = static_cast<Texture&&>(o); }
    Texture& operator=(Texture&& o) noexcept;
    ~Texture() { reset(); }

    // RGBA pixels (w * h * 4 bytes), or nullptr for an uninitialised texture.
    static Texture create(SDL_Renderer* r, int w, int h, const uint8_t* rgba, Filter filter = Filter::Nearest);
    // A texture that can be drawn into (Graphics::pushTarget). Starts with undefined pixels.
    static Texture createTarget(SDL_Renderer* r, int w, int h, Filter filter = Filter::Nearest);

    void reset();
    bool valid() const { return tex_ != nullptr; }
    explicit operator bool() const { return valid(); }
    int w() const { return w_; }
    int h() const { return h_; }
    void setFilter(Filter filter);
    void setBlend(Blend blend);

    size_t bytes() const { return (size_t)w_ * h_ * 4; }
    SDL_Texture* sdl() const { return tex_; }  // engine side
    void* native() const { return tex_; }      // for ImGui::Image

    // Every Texture alive right now (any thread may ask), for the memory report.
    static int liveCount();
    static size_t liveBytes();

private:
    SDL_Texture* tex_ = nullptr;
    int w_ = 0, h_ = 0;
};

}  // namespace px
