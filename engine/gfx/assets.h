#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/job_system.h"
#include "core/math.h"
#include "core/resource_table.h"
#include "gfx/texture.h"
#include "platform/subsystem.h"

struct SDL_Renderer;

namespace px {

class EventBus;

// A sprite is a region of an atlas page, optionally a horizontal strip of animation frames,
// with a "foot" pixel that is placed on the sprite's position in the world.
struct Sprite {
    std::string id, file;
    Texture* texture = nullptr;
    int x = 0, y = 0, w = 0, h = 0;  // first frame, in the texture
    int frames = 1;
    float fps = 0;
    int footX = 0, footY = 0;

    int frameAt(float time) const { return frames > 1 && fps > 0 ? (int)(time * fps) % frames : 0; }
    Rect src(int frame) const { return {(float)(x + (frame % frames) * w), (float)y, (float)w, (float)h}; }
};
using SpriteHandle = Handle<Sprite>;

// Images and sprite definitions from data/sprites. Sprites are described in Lua:
//   sprite{ id = "tree_oak", file = "objects/tree_oak.png", foot = {16, 42} }
// Every PNG is packed into a few big atlas pages, so the renderer can batch thousands of
// sprites into a handful of draw calls. Unknown ids give a magenta "missing" sprite.
// Hot reload: a changed sprites/*.lua re-reads everything, a changed PNG re-packs only the atlas.
// PNGs are decoded in parallel on the engine's JobSystem: at start and on a definition change the
// caller waits; a changed PNG is decoded in the background and applied in update(), a frame or a
// few later (then ResourcesReloaded{"textures"} goes out).
//
// Sprites live in stable slots (ResourceTable): a reference or pointer from sprite() and a
// SpriteHandle stay valid across every reload, which changes them in place. A handle is the fast
// way for per-frame code: spriteHandle("coin") once, sprite(handle) every frame, no string lookup.
class Assets : public Subsystem {
public:
    const char* name() const override { return "assets"; }
    bool needsWindow() const override { return true; }
    bool init(Engine& engine) override;
    void shutdown() override;
    // Renderer switch: every GPU texture is freed before the old renderer dies, and the atlas is
    // rebuilt for the new one from the decoded images kept in memory.
    void onRendererLost() override;
    void onRendererReady(Engine& engine) override;
    void watchFiles(FileWatcher& watcher) override;
    void reload() override { loadSprites(); }
    void update() override;  // applies images decoded in the background
    void report(ResourceReport& out) const override;
    ~Assets() override;

    bool loadSprites();  // (re)reads every sprites/*.lua and packs the images
    // Decodes the changed images in the background; update() packs them once all are done.
    void reloadTextures(const std::vector<std::string>& changed);
    int loading() const { return decoding_.pending(); }
    std::vector<std::string> textureFiles() const;
    std::vector<std::string> definitionFiles() const { return defFiles_; }

    // Sprites made by code at runtime (e.g. a character composed from parts). They go into the
    // atlas like any PNG and override a sprite with the same id from sprites.lua.
    void setRuntimeSprite(const std::string& id, int w, int h, std::vector<uint8_t> rgba, int frames, int footX, int footY);
    // Decoded RGBA of an image under data/ (loaded on first use), for code that builds sprites.
    bool imagePixels(const std::string& rel, int& w, int& h, std::vector<uint8_t>& rgba);

    // The "missing" sprite for an unknown id (until a reload defines it: take a handle to get it then).
    const Sprite& sprite(std::string_view id) const;
    const Sprite& sprite(SpriteHandle h) const { return sprites_.get(h); }
    // Made when the id is unknown, so it starts working when a reload defines the sprite.
    SpriteHandle spriteHandle(std::string_view id) { return sprites_.handle(id); }
    const Sprite* find(std::string_view id) const;  // null unless the sprite is defined
    const ResourceTable<Sprite>& sprites() const { return sprites_; }
    int atlasPages() const { return (int)pages_.size(); }
    // Changes whenever sprites or textures are rebuilt, so caches know to refresh.
    uint64_t version() const { return version_; }

private:
    struct Image {
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
    };
    struct SpriteDef {
        std::string id, file;
        int frames = 1;
        float fps = 0;
        std::vector<double> rect, foot;
    };
    struct Placement {
        Texture* page = nullptr;
        int x = 0, y = 0;
    };
    void createMissingTexture();
    static std::optional<Image> decodeImage(const std::string& rel);  // any thread
    void decode(const std::vector<std::string>& rels);  // in parallel; failed ones are forgotten
    void buildAtlas();
    void resolveSprites();

    SDL_Renderer* r_ = nullptr;
    JobSystem* jobs_ = nullptr;
    EventBus* events_ = nullptr;
    JobGroup decoding_;  // background decodes of changed PNGs
    std::mutex decodedMutex_;
    std::vector<std::pair<std::string, std::optional<Image>>> decoded_;  // finished, not applied yet
    std::map<std::string, Image> images_;  // decoded PNGs (CPU), keyed by path under data/
    std::map<std::string, Placement> placement_;
    std::vector<std::unique_ptr<Texture>> pages_;
    std::vector<SpriteDef> defs_;
    std::map<std::string, SpriteDef> runtimeDefs_;  // images live in images_ under "runtime:<id>"
    ResourceTable<Sprite> sprites_;
    std::vector<std::string> defFiles_;
    Texture missingTexture_;
    Sprite missing_;
    uint64_t version_ = 1;
};

}  // namespace px
