#include "platform/window.h"

#include "core/log.h"

namespace px {

bool Window::create(const std::string& title, int width, int height) {
    destroy();
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    flags |= SDL_WINDOW_FULLSCREEN;  // phones: the whole screen, no system bars; width/height are ignored
#endif
    window_ = SDL_CreateWindow(title.c_str(), width, height, flags);
    if (!window_) Log::error("Window creation failed: {}", SDL_GetError());
    return window_ != nullptr;
}

void Window::destroy() {
    if (window_) SDL_DestroyWindow(window_), window_ = nullptr;
}

Vec2i Window::pixelSize() const {
    Vec2i s;
    SDL_GetWindowSizeInPixels(window_, &s.x, &s.y);
    return s;
}

void Window::setTextInput(bool on) {
    if (on == SDL_TextInputActive(window_)) return;
    if (on) SDL_StartTextInput(window_);
    else SDL_StopTextInput(window_);
}

}  // namespace px
