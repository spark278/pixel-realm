// The smallest game on the engine: a slime that walks, jumps and collects coins.
// Uses only engine/ (window, sprites, text, sound, input) and its own examples/hello/data,
// so it proves the engine works without Pixel Realm and is a quick check after engine changes.
//
//   hello.exe                          play (WASD / arrows, Space, F1 performance, F2 hitboxes, ` console)
//   hello.exe --shot f.png [--shot-at 0.5]   save a screenshot and quit (--hitboxes: with the F2 overlay)
//
// Drawing is three render passes (engine.passes): the world, the text over it, and the hitboxes,
// drawn over the window at full resolution (Layer::Debug), so they stay one window pixel thin.
// The coin and the slime go through a SpriteBatch sorted by their foot: the lower one is in front.
// Sprites and sounds are taken by handle once (onInit) and used every frame without a string lookup.
// data/scripts/hello.lua uses the engine's Lua API (engine.lua): it is told about every coin (on_coin)
// and keeps the best count in the settings. The console runs Lua there too (Application::onCommand).
#include "platform/main.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <random>

#include "core/log.h"
#include "gfx/sprite_batch.h"
#include "platform/app.h"

using namespace px;

namespace {
AppConfig helloConfig() {
    AppConfig c;
    c.title = "Hello Engine";
    c.app = "HelloEngine";
    c.width = 960, c.height = 540;
    c.targetViewHeight = 180;
    c.clearColor = {34, 40, 58, 255};
    // No post effects and no light map: the view is shown as drawn.
    return c;
}
}  // namespace

class HelloApp : public Application {
public:
    HelloApp() : Application(helloConfig()) {}

protected:
    bool onInit() override {
        shotFile_ = args.value("--shot");
        coin_ = assets.spriteHandle("coin"), slime_ = assets.spriteHandle("slime");
        jumpSound_ = audio.soundHandle("jump"), coinSound_ = audio.soundHandle("coin");
        x_ = viewW() / 2.f, y_ = viewH() / 2.f;
        placeCoin();
        // The window or the zoom changed: keep the slime and the coin inside the new view.
        viewResized_ = engine.events.subscribe<ViewResized>([this](const ViewResized& e) {
            Log::info("Hello: view {}x{} (zoom {})", e.viewW, e.viewH, e.zoom);
            x_ = std::clamp(x_, 8.f, e.viewW - 8.f), y_ = std::clamp(y_, 24.f, e.viewH - 4.f);
            if (coinX_ > e.viewW - 16.f || coinY_ > e.viewH - 20.f) placeCoin();
        });
        engine.passes.add("hello.world", Layer::World, [this] { drawWorld(); });
        engine.passes.add("hello.ui", Layer::Ui, [this] { drawUi(); });
        engine.passes.add("hello.hitboxes", Layer::Debug, [this] { drawHitboxes(); });
        engine.passes.setEnabled("hello.hitboxes", args.has("--hitboxes"));
        Log::info("Hello: {} sprites, sounds: {}", assets.sprites().size(), audio.soundIds().size());
        engine.lua.runFile(SCRIPT);
        watcher.watch("hello script", {SCRIPT}, [this](auto&) { engine.lua.runFile(SCRIPT); });
        return true;
    }

    void onUpdate(float dt) override {
        if (input.pressed("quit")) quit();
        if (input.pressed("dev_ui")) dev.toggleTab(DevTools::PERFORMANCE);
        if (input.pressed("hitboxes")) engine.passes.find("hello.hitboxes")->enabled ^= true;

        // Keys give 0 or 1; a half-tilted stick walks at half speed.
        float dx = input.value("move_right") - input.value("move_left");
        float dy = input.value("move_down") - input.value("move_up");
        if (dx != 0 || dy != 0) {
            float len = std::sqrt(dx * dx + dy * dy), speed = std::min(1.f, len);
            x_ = std::clamp(x_ + dx / len * speed * SPEED * dt, 8.f, viewW() - 8.f);
            y_ = std::clamp(y_ + dy / len * speed * SPEED * dt, 24.f, viewH() - 4.f);
            if (dx != 0) facingLeft_ = dx < 0;
        }
        if (input.pressed("jump") && jump_ <= 0) {
            jump_ = JUMP_TIME;
            audio.play(jumpSound_, 1.f, pan(x_));
        }
        jump_ = std::max(0.f, jump_ - dt);

        if (std::abs(x_ - coinX_) < 10 && std::abs(y_ - coinY_) < 8 && jumpHeight() < 6) {
            ++coins_;
            audio.play(coinSound_, 1.f, pan(coinX_));
            callScript("on_coin", coins_);
            placeCoin();
        }

        if (!shotFile_.empty() && time() > std::stof(args.value("--shot-at", "0.5"))) {
            if (shotTaken_) quit();  // the screenshot was written at the end of the previous frame
            else engine.screenshot.request(shotFile_), shotTaken_ = true;
        }
    }

private:
    static constexpr float SPEED = 70.f, JUMP_TIME = 0.45f, JUMP_HEIGHT = 14.f;
    static constexpr const char* SCRIPT = "scripts/hello.lua";

    // A global function of the script, if it has one; an error in it goes to the log.
    void callScript(const char* fn, int arg) {
        lua_State* L = engine.lua.L();
        if (lua_getglobal(L, fn) != LUA_TFUNCTION) return void(lua_pop(L, 1));
        lua_pushinteger(L, arg);
        engine.lua.call(1, 0);
    }

    void drawWorld() {
        // A dotted floor, so movement is visible.
        for (int gy = 4; gy < viewH(); gy += 16)
            for (int gx = 4 + (gy / 16 % 2) * 8; gx < viewW(); gx += 16) gfx.fillRect({(float)gx, (float)gy, 1, 1}, {60, 68, 92, 255});

        const Sprite& coin = assets.sprite(coin_);
        const Sprite& slime = assets.sprite(slime_);
        float bob = std::sin(time() * 4) * 1.5f, h = jumpHeight();
        gfx.fillRect({coinX_ - 4, coinY_ - 1, 8, 2}, {20, 24, 36, 160});
        gfx.fillRect({x_ - 6 + h / 4, y_ - 1, 12 - h / 2, 2}, {20, 24, 36, 160});

        batch_.begin(Rect{0, 0, (float)viewW(), (float)viewH()});
        batch_.sprite(coin, coin.frameAt(time()), coinX_, coinY_ - 2 + bob, coinY_);
        batch_.sprite(slime, h > 0 ? 1 : slime.frameAt(time()), x_, y_ - h, y_, WHITE, 255, facingLeft_);
        batch_.end(gfx);
    }

    void drawUi() {
        gfx.text(6, 6, "Привіт, рушію!", {250, 210, 70, 255}, true, 2);
        gfx.text(6, 26, std::format("Монети: {}", coins_));
        std::string help = std::format("WASD — рух   {} — стрибок", input.describe("jump"));
        gfx.text(6, (float)viewH() - 12, help, {170, 180, 200, 255});
    }

    // Window pixels: the view rectangle in the window and the zoom map view pixels onto them.
    void drawHitboxes() {
        Rect view = engine.renderer.viewRect();
        float z = (float)engine.renderer.zoom();
        auto box = [&](float x, float y, float w, float h, Color c) { gfx.rect({view.x + x * z, view.y + y * z, w * z, h * z}, c); };
        // The coin is picked up when its point gets into the slime's box (see onUpdate).
        box(x_ - 10, y_ - 8, 20, 16, {120, 255, 140, 255});
        box(coinX_ - 0.5f, coinY_ - 0.5f, 1, 1, {255, 220, 90, 255});
    }

    float jumpHeight() const {
        float k = jump_ / JUMP_TIME;  // 1 -> 0 during the jump
        return JUMP_HEIGHT * 4 * k * (1 - k);
    }
    float pan(float x) const { return std::clamp(x / viewW() * 2 - 1, -1.f, 1.f) * 0.6f; }
    void placeCoin() {
        std::uniform_real_distribution<float> rx(16.f, viewW() - 16.f), ry(40.f, viewH() - 20.f);
        do coinX_ = rx(rng_), coinY_ = ry(rng_);
        while (std::abs(coinX_ - x_) < 40 && std::abs(coinY_ - y_) < 30);
    }

    float x_ = 0, y_ = 0, jump_ = 0, coinX_ = 0, coinY_ = 0;
    bool facingLeft_ = false;
    int coins_ = 0;
    std::mt19937 rng_{7};
    SpriteHandle coin_, slime_;
    SoundHandle jumpSound_, coinSound_;
    SpriteBatch batch_;
    Subscription viewResized_;
    std::string shotFile_;
    bool shotTaken_ = false;
};

int main(int argc, char** argv) {
    HelloApp app;
    return app.run(argc, argv);
}
