#include "gfx/assets.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

#include "core/file_watcher.h"
#include "core/event_bus.h"
#include "core/files.h"
#include "core/log.h"
#include "core/profiler.h"
#include "core/resource_report.h"
#include "gfx/atlas_packer.h"
#include "platform/engine.h"
#include "platform/engine_events.h"
#include "script/lua_vm.h"
#include "stb_image.h"

namespace px {

namespace {
constexpr int PAD = 1;  // border around every image, filled with its edge pixels so filtering never bleeds
}  // namespace

bool Assets::init(Engine& engine) {
    r_ = engine.renderer.sdl();
    jobs_ = &engine.jobs;
    events_ = &engine.events;
    createMissingTexture();
    sprites_.setFallback(missing_);  // missing_ points at missingTexture_, which is remade in place
    loadSprites();
    return true;
}

Assets::~Assets() {
    if (jobs_) jobs_->wait(decoding_);  // the jobs write into this object
}

void Assets::createMissingTexture() {
    uint8_t px[16 * 16 * 4];
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            bool on = ((x / 4) + (y / 4)) % 2 == 0;
            uint8_t* p = px + (y * 16 + x) * 4;
            p[0] = on ? 255 : 0, p[1] = 0, p[2] = on ? 255 : 0, p[3] = 255;
        }
    missingTexture_ = Texture::create(r_, 16, 16, px);
    missing_ = {"missing", "", &missingTexture_, 0, 0, 16, 16, 1, 0, 8, 15};
}

void Assets::onRendererLost() {
    pages_.clear();
    placement_.clear();
    missingTexture_.reset();
}

void Assets::shutdown() {
    jobs_->wait(decoding_);
    decoded_.clear();
    onRendererLost();
    images_.clear();
    sprites_.clear();
}

void Assets::onRendererReady(Engine& engine) {
    r_ = engine.renderer.sdl();
    createMissingTexture();
    buildAtlas();
    resolveSprites();
}

void Assets::watchFiles(FileWatcher& watcher) {
    watcher.watch("sprite definitions", definitionFiles(), [this, &watcher](auto&) {
        loadSprites();
        watchFiles(watcher);
    });
    watcher.watch("textures", textureFiles(), [this, &watcher](const std::vector<std::string>& changed) {
        reloadTextures(changed);
        watchFiles(watcher);
    });
}

std::optional<Assets::Image> Assets::decodeImage(const std::string& rel) {
    auto bytes = Files::read(rel);
    if (!bytes) {
        Log::warn("Texture not found: {}", rel);
        return std::nullopt;
    }
    int w, h, n;
    uint8_t* rgba = stbi_load_from_memory(reinterpret_cast<const uint8_t*>(bytes->data()), (int)bytes->size(), &w, &h, &n, 4);
    if (!rgba) {
        Log::warn("Cannot decode {}: {}", rel, stbi_failure_reason());
        return std::nullopt;
    }
    Image img;
    img.w = w;
    img.h = h;
    img.rgba.assign(rgba, rgba + (size_t)w * h * 4);
    stbi_image_free(rgba);
    return img;
}

void Assets::decode(const std::vector<std::string>& rels) {
    PROFILE("decode images");
    std::vector<std::optional<Image>> out(rels.size());
    jobs_->parallelFor((int)rels.size(), [&](int i) { out[i] = decodeImage(rels[i]); });
    for (size_t i = 0; i < rels.size(); ++i) {
        if (out[i]) images_[rels[i]] = std::move(*out[i]);
        else images_.erase(rels[i]);
    }
}

// Packs every decoded image into atlas pages (see packAtlas) and uploads them.
void Assets::buildAtlas() {
    PROFILE("atlas build");
    pages_.clear();
    placement_.clear();
    if (images_.empty()) return;

    int maxSize = (int)SDL_GetNumberProperty(SDL_GetRendererProperties(r_), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 2048);
    const int pageSize = std::clamp(maxSize, 256, 2048);  // 2048 is safe on every phone too

    std::vector<const std::string*> paths;
    std::vector<Vec2i> sizes;
    for (auto& [path, img] : images_) paths.push_back(&path), sizes.push_back({img.w, img.h});
    const AtlasLayout layout = packAtlas(sizes, pageSize, PAD);

    struct PagePixels {
        int w, h, used;
        std::vector<uint8_t> px;
    };
    std::vector<PagePixels> pixels;
    for (const AtlasLayout::Page& p : layout.pages) pixels.push_back({p.w, p.h, p.used, std::vector<uint8_t>((size_t)p.w * p.h * 4)});

    // Copy images in, extruding their edges into the padding.
    for (size_t i = 0; i < paths.size(); ++i) {
        const Image& img = images_[*paths[i]];
        const AtlasLayout::Place& where = layout.places[i];
        PagePixels& page = pixels[where.page];
        int ox = where.x, oy = where.y;
        for (int y = -PAD; y < img.h + PAD; ++y) {
            int sy = std::clamp(y, 0, img.h - 1);
            for (int x = -PAD; x < img.w + PAD; ++x) {
                int sx = std::clamp(x, 0, img.w - 1);
                std::memcpy(&page.px[((size_t)(oy + PAD + y) * page.w + ox + PAD + x) * 4], &img.rgba[((size_t)sy * img.w + sx) * 4], 4);
            }
        }
    }
    for (PagePixels& page : pixels) {
        int h = std::max(1, page.used);  // trim unused rows of the last page
        pages_.push_back(std::make_unique<Texture>(Texture::create(r_, page.w, h, page.px.data())));
    }
    for (size_t i = 0; i < paths.size(); ++i) {
        const AtlasLayout::Place& where = layout.places[i];
        placement_[*paths[i]] = {pages_[where.page].get(), where.x + PAD, where.y + PAD};
    }
}

void Assets::resolveSprites() {
    std::map<std::string, Sprite, std::less<>> next;
    std::vector<SpriteDef> all = defs_;
    for (auto& [id, d] : runtimeDefs_) all.push_back(d);  // later entries win
    for (const SpriteDef& d : all) {
        Sprite s;
        s.id = d.id;
        s.file = d.file;
        s.frames = std::max(1, d.frames);
        s.fps = d.fps;
        std::string key = d.file.starts_with("runtime:") ? d.file : "sprites/" + d.file;
        auto img = images_.find(key);
        auto at = placement_.find(key);
        if (img == images_.end() || at == placement_.end()) {
            Sprite m = missing_;  // defined, but the image is missing
            m.id = d.id;
            m.file = d.file;
            next[d.id] = m;
            continue;
        }
        s.texture = at->second.page;
        if (d.rect.size() == 4) {
            s.x = at->second.x + (int)d.rect[0], s.y = at->second.y + (int)d.rect[1];
            s.w = (int)d.rect[2], s.h = (int)d.rect[3];
        } else {
            s.x = at->second.x, s.y = at->second.y;
            s.w = img->second.w / s.frames, s.h = img->second.h;
        }
        s.footX = d.foot.size() == 2 ? (int)d.foot[0] : s.w / 2;
        s.footY = d.foot.size() == 2 ? (int)d.foot[1] : s.h - 1;
        next[d.id] = std::move(s);
    }
    sprites_.assign(std::move(next));  // in place: references and handles stay valid
    ++version_;
}

void Assets::reloadTextures(const std::vector<std::string>& changed) {
    for (const std::string& rel : changed)
        jobs_->submit(
            [this, rel] {
                std::optional<Image> img = decodeImage(rel);
                std::lock_guard lock(decodedMutex_);
                decoded_.emplace_back(rel, std::move(img));
            },
            &decoding_);
}

void Assets::update() {
    // One atlas rebuild for the whole batch: wait until every queued decode is done.
    if (!decoding_.done()) return;
    std::vector<std::pair<std::string, std::optional<Image>>> done;
    {
        std::lock_guard lock(decodedMutex_);
        done.swap(decoded_);
    }
    if (done.empty()) return;
    PROFILE("apply decoded images");
    for (auto& [rel, img] : done) {
        if (img) images_[rel] = std::move(*img);
        else images_.erase(rel);
    }
    buildAtlas();
    resolveSprites();
    Log::info("Textures: {} image(s) decoded in the background, {} atlas page(s)", done.size(), pages_.size());
    events_->emit(ResourcesReloaded{"textures", (int)done.size()});
}

void Assets::report(ResourceReport& out) const {
    size_t cpu = 0, gpu = missingTexture_.bytes();
    for (auto& [path, img] : images_) cpu += img.rgba.size();
    for (auto& page : pages_) gpu += page->bytes();
    out.add("Спрайти", (int)sprites_.size(), cpu, gpu, (int)pages_.size() + (missingTexture_ ? 1 : 0));
    out.loading += decoding_.pending();
}

std::vector<std::string> Assets::textureFiles() const {
    std::vector<std::string> out;
    for (auto& [path, img] : images_) out.push_back(path);
    return out;
}

bool Assets::loadSprites() {
    LuaVM vm;
    lua_State* L = vm.L();
    vm.runString("__sprites = {} function sprite(t) table.insert(__sprites, t) end", "=sprite prelude");
    defFiles_ = Files::list("sprites", ".lua");
    bool ok = true;
    for (const std::string& f : defFiles_) ok &= vm.runFile(f);

    std::vector<SpriteDef> defs;
    std::vector<std::string> toDecode;
    lua_getglobal(L, "__sprites");
    int n = (int)lua_rawlen(L, -1);
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        int t = lua_gettop(L);
        SpriteDef d;
        d.id = lua::str(L, t, "id");
        d.file = lua::str(L, t, "file");
        d.frames = (int)lua::num(L, t, "frames", 1);
        d.fps = (float)lua::num(L, t, "fps", 0);
        d.rect = lua::numbers(L, t, "rect");
        d.foot = lua::numbers(L, t, "foot");
        lua_pop(L, 1);
        if (d.id.empty() || d.file.empty()) {
            Log::warn("Sprite #{} needs id and file", i);
            continue;
        }
        std::string rel = "sprites/" + d.file;
        if (!images_.count(rel) && std::find(toDecode.begin(), toDecode.end(), rel) == toDecode.end()) toDecode.push_back(rel);
        defs.push_back(std::move(d));
    }
    lua_pop(L, 1);
    decode(toDecode);
    // Forget images no sprite uses any more, so they don't take atlas space.
    std::erase_if(images_, [&](const auto& kv) {
        if (kv.first.starts_with("runtime:")) return false;
        for (const SpriteDef& d : defs)
            if (kv.first == "sprites/" + d.file) return false;
        return true;
    });
    defs_ = std::move(defs);
    buildAtlas();
    resolveSprites();
    Log::info("Sprites: {} from {} image(s) packed into {} atlas page(s)", sprites_.size(), images_.size(), pages_.size());
    return ok;
}

void Assets::setRuntimeSprite(const std::string& id, int w, int h, std::vector<uint8_t> rgba, int frames, int footX,
                              int footY) {
    std::string key = "runtime:" + id;
    Image& img = images_[key];
    img.w = w;
    img.h = h;
    img.rgba = std::move(rgba);
    SpriteDef d;
    d.id = id;
    d.file = key;
    d.frames = frames;
    d.foot = {(double)footX, (double)footY};
    runtimeDefs_[id] = d;
    buildAtlas();
    resolveSprites();
}

bool Assets::imagePixels(const std::string& rel, int& w, int& h, std::vector<uint8_t>& rgba) {
    // Decoded on the side: these images are building material, not atlas content.
    auto bytes = Files::read(rel);
    if (!bytes) return false;
    int n;
    uint8_t* px = stbi_load_from_memory(reinterpret_cast<const uint8_t*>(bytes->data()), (int)bytes->size(), &w, &h, &n, 4);
    if (!px) return false;
    rgba.assign(px, px + (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
}

const Sprite* Assets::find(std::string_view id) const {
    SpriteHandle h = sprites_.find(id);
    return sprites_.loaded(h) ? &sprites_.get(h) : nullptr;
}

const Sprite& Assets::sprite(std::string_view id) const { return sprites_.get(sprites_.find(id)); }

}  // namespace px
