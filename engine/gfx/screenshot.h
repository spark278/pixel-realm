#pragma once
#include <SDL3/SDL.h>

#include <string>

namespace px {

// A screenshot asked for during a frame, saved as PNG from the window's back buffer at the end
// of that frame: right after the game view is drawn, or after the dev UI when `withDevUi` is on.
class Screenshot {
public:
    enum class Stage { GameView, DevUi };

    void request(std::string fullPath) { path_ = std::move(fullPath); }
    bool pending() const { return !path_.empty(); }
    // Saves the pending screenshot if `stage` is the one it waits for.
    void capture(SDL_Renderer* renderer, Stage stage);

    bool withDevUi = false;  // --shot-ui: keep the dev tools in the picture (for checking the tools themselves)

private:
    std::string path_;
};

// Saves what the renderer's current target holds as a PNG.
bool saveRenderTarget(SDL_Renderer* renderer, const std::string& path);

}  // namespace px
