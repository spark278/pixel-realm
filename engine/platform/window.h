#pragma once
#include <SDL3/SDL.h>

#include <string>

#include "core/math.h"

namespace px {

// The OS window: resizable, high pixel density.
class Window {
public:
    Window() = default;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    ~Window() { destroy(); }

    bool create(const std::string& title, int width, int height);
    void destroy();

    SDL_Window* sdl() const { return window_; }
    Vec2i pixelSize() const;  // drawable size in real pixels
    float pixelDensity() const { return SDL_GetWindowPixelDensity(window_); }
    // Turns typing on (text events, on-screen keyboard on phones) or off.
    void setTextInput(bool on);

private:
    SDL_Window* window_ = nullptr;
};

}  // namespace px
