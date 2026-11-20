#include "gfx/screenshot.h"

#include "core/log.h"
#include "stb_image_write.h"

namespace px {

void Screenshot::capture(SDL_Renderer* renderer, Stage stage) {
    if (!pending() || (stage == Stage::GameView && withDevUi)) return;
    saveRenderTarget(renderer, path_);
    path_.clear();
}

bool saveRenderTarget(SDL_Renderer* renderer, const std::string& path) {
    bool ok = false;
    if (SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr)) {
        if (SDL_Surface* rgba = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32)) {
            ok = stbi_write_png(path.c_str(), rgba->w, rgba->h, 4, rgba->pixels, rgba->pitch) != 0;
            SDL_DestroySurface(rgba);
        }
        SDL_DestroySurface(shot);
    }
    if (ok) Log::info("Screenshot saved: {}", path);
    else Log::error("Screenshot failed: {}", path);
    return ok;
}

}  // namespace px
