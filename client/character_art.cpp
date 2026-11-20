#include "character_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/files.h"
#include "core/log.h"
#include "core/noise.h"
#include "script/lua_vm.h"

using namespace px;

namespace {
constexpr const char* FILE_PATH = "sprites/characters/appearance.lua";

Color hexColor(const std::string& s) {
    unsigned v = 0;
    if (s.size() == 7 && s[0] == '#') v = (unsigned)std::stoul(s.substr(1), nullptr, 16);
    return {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v), 255};
}

std::vector<CharacterArt::Ramp> readRamps(lua_State* L, const char* global) {
    std::vector<CharacterArt::Ramp> out;
    lua_getglobal(L, global);
    int t = lua_gettop(L);
    for (int i = 1; lua_istable(L, t) && i <= (int)lua_rawlen(L, t); ++i) {
        lua_rawgeti(L, t, i);
        int e = lua_gettop(L);
        CharacterArt::Ramp r;
        r.name = lua::str(L, e, "name");
        std::vector<std::string> colors = lua::strings(L, e, "colors");
        if (colors.size() >= 4) {
            for (int k = 0; k < 4; ++k) r.c[k] = hexColor(colors[k]);
        } else {
            // One colour (eyes): a ramp around it, lighter towards white, darker towards black.
            Color base = hexColor(colors.empty() ? lua::str(L, e, "color", "#ff00ff") : colors[0]);
            auto mix = [&](Color to, float t) {
                return Color{uint8_t(base.r + (to.r - base.r) * t), uint8_t(base.g + (to.g - base.g) * t),
                                 uint8_t(base.b + (to.b - base.b) * t), 255};
            };
            r.c[0] = mix({255, 255, 255, 255}, 0.45f);
            r.c[1] = base;
            r.c[2] = mix({10, 8, 20, 255}, 0.35f);
            r.c[3] = mix({10, 8, 20, 255}, 0.62f);
        }
        out.push_back(r);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (out.empty()) out.push_back({"?", {{255, 0, 255, 255}, {200, 0, 200, 255}, {150, 0, 150, 255}, {100, 0, 100, 255}}});
    return out;
}

// Marker colours used in the part images (see tools/art/hero.py); the value 255/204/153/102
// picks the shade.
enum class Marker { None, Skin, Hair, Underwear, Eye };
Marker classify(const uint8_t* p, int& shade) {
    int r = p[0], g = p[1], b = p[2];
    auto level = [&](int v) { return v == 255 ? 0 : v == 204 ? 1 : v == 153 ? 2 : v == 102 ? 3 : -1; };
    if (g == 0 && r == b && (shade = level(r)) >= 0) return Marker::Skin;
    if (r == 0 && g == b && (shade = level(g)) >= 0) return Marker::Hair;
    if (b == 0 && r == g && (shade = level(r)) >= 0) return Marker::Underwear;
    if (r == 0 && g == 0 && (shade = level(b)) >= 0) return Marker::Eye;
    return Marker::None;
}
}  // namespace

bool CharacterArt::load(Assets& assets) {
    assets_ = &assets;
    parts_.clear();
    LuaVM vm;
    if (!vm.runFile(FILE_PATH)) return false;
    lua_State* L = vm.L();

    bodies_.clear();
    lua_getglobal(L, "bodies");
    int t = lua_gettop(L);
    for (int i = 1; lua_istable(L, t) && i <= (int)lua_rawlen(L, t); ++i) {
        lua_rawgeti(L, t, i);
        int e = lua_gettop(L);
        Body b{lua::str(L, e, "id"), lua::str(L, e, "name"), lua::str(L, e, "default_name"), lua::strings(L, e, "hair"),
               lua::strings(L, e, "builds")};
        if (b.builds.empty()) b.builds.push_back("normal");
        bodies_.push_back(std::move(b));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    auto names = [&](const char* global, std::map<std::string, std::string>& out) {
        out.clear();
        lua_getglobal(L, global);
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) out[lua_tostring(L, -2)] = lua_tostring(L, -1);
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
    };
    names("hair_styles", hairNames_);
    names("builds", buildNames_);
    lua_getglobal(L, "outline");
    if (lua_type(L, -1) == LUA_TSTRING) outline_ = hexColor(lua_tostring(L, -1));
    lua_pop(L, 1);

    skins_ = readRamps(L, "skin");
    hairColors_ = readRamps(L, "hair_colors");
    eyes_ = readRamps(L, "eye_colors");
    underwear_ = readRamps(L, "underwear_colors");
    if (bodies_.empty()) {
        Log::error("Characters: no bodies in {}", FILE_PATH);
        return false;
    }
    return true;
}

std::vector<std::string> CharacterArt::files() const {
    std::vector<std::string> out{FILE_PATH};
    for (const std::string& f : Files::list("sprites/characters/parts", ".png")) out.push_back(f);
    return out;
}

std::string CharacterArt::hairName(const std::string& id) const {
    auto it = hairNames_.find(id);
    return it == hairNames_.end() ? id : it->second;
}

std::string CharacterArt::buildName(const std::string& id) const {
    auto it = buildNames_.find(id);
    return it == buildNames_.end() ? id : it->second;
}

const CharacterArt::Body* CharacterArt::body(const std::string& id) const {
    for (const Body& b : bodies_)
        if (b.id == id) return &b;
    return bodies_.empty() ? nullptr : &bodies_[0];
}

Appearance CharacterArt::valid(Appearance a) const {
    const Body* b = body(a.body);
    if (!b) return a;
    a.body = b->id;
    if (std::find(b->hair.begin(), b->hair.end(), a.hair) == b->hair.end() && !b->hair.empty()) a.hair = b->hair[0];
    if (std::find(b->builds.begin(), b->builds.end(), a.build) == b->builds.end()) a.build = b->builds[0];
    auto clampIndex = [](int& v, size_t n) { v = std::clamp(v, 0, (int)n - 1); };
    clampIndex(a.skin, skins_.size());
    clampIndex(a.hairColor, hairColors_.size());
    clampIndex(a.eyes, eyes_.size());
    clampIndex(a.underwear, underwear_.size());
    if (a.name.empty()) a.name = b->defaultName;
    return a;
}

Appearance CharacterArt::random(uint32_t seed) const {
    Appearance a;
    auto pick = [&](size_t n, int salt) { return n ? (int)(hash2((int)seed, salt, 991) % n) : 0; };
    const Body& b = bodies_[pick(bodies_.size(), 1)];
    a.body = b.id;
    a.name = b.defaultName;
    a.hair = b.hair.empty() ? "" : b.hair[pick(b.hair.size(), 2)];
    a.build = b.builds[pick(b.builds.size(), 7)];
    a.skin = pick(skins_.size(), 3);
    a.hairColor = pick(hairColors_.size(), 4);
    a.eyes = pick(eyes_.size(), 5);
    a.underwear = pick(underwear_.size(), 6);
    return a;
}

const std::vector<uint8_t>* CharacterArt::part(const std::string& name) {
    auto it = parts_.find(name);
    if (it != parts_.end()) return it->second.empty() ? nullptr : &it->second;
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    std::string path = "sprites/characters/parts/" + name + ".png";
    if (!assets_->imagePixels(path, w, h, px) || w != W * FRAMES || h != H) {
        if (Files::modifiedTime(path) != 0) Log::warn("Characters: {} must be {}x{}", path, W * FRAMES, H);
        px.clear();  // a missing optional layer (e.g. no back view) is fine
    }
    parts_[name] = std::move(px);
    return parts_[name].empty() ? nullptr : &parts_[name];
}

std::vector<uint8_t> CharacterArt::compose(const Appearance& a, const char* view) {
    constexpr int SW = W * FRAMES;
    std::vector<uint8_t> strip(SW * H * 4, 0);
    const Ramp& skin = skins_[a.skin];
    const Ramp& hair = hairColors_[a.hairColor];
    const Ramp& under = underwear_[a.underwear];
    const Ramp& eye = eyes_[a.eyes];

    // Layers, bottom to top: hair behind the body, body, underwear (clothes and armour will slot
    // in here), hair. Every part already holds all the frames. The default build (the body's first)
    // is "<body>_body_<view>" and "<body>_underwear_<view>", the others carry the build's id
    // ("<body>_body_<build>_<view>"): a build reshapes the figure, so its underwear differs too.
    std::string hairPart = "hair_" + a.hair + "_" + view;
    const Body* b = body(a.body);
    std::string suffix = b && a.build != b->builds[0] && part(a.body + "_body_" + a.build + "_" + view) ? "_" + a.build : "";
    std::string bodyPart = a.body + "_body" + suffix + "_" + view;
    std::string underPart = a.body + "_underwear" + suffix + "_" + view;
    if (!part(underPart)) underPart = a.body + "_underwear_" + view;
    std::string layers[] = {hairPart + "_under", bodyPart, underPart, hairPart};
    for (const std::string& name : layers) {
        const std::vector<uint8_t>* px = part(name);
        if (!px) continue;
        for (int i = 0; i < SW * H; ++i) {
            const uint8_t* src = &(*px)[i * 4];
            if (src[3] < 128) continue;
            int shade = 0;
            Color c{src[0], src[1], src[2], 255};
            switch (classify(src, shade)) {
            case Marker::Skin: c = skin.c[shade]; break;
            case Marker::Hair: c = hair.c[shade]; break;
            case Marker::Underwear: c = under.c[shade]; break;
            case Marker::Eye: c = eye.c[shade]; break;
            case Marker::None: break;
            }
            uint8_t* dst = &strip[i * 4];
            dst[0] = c.r, dst[1] = c.g, dst[2] = c.b, dst[3] = 255;
        }
    }

    // Outline: each pixel around the silhouette is nearly black, faintly tinted by what it borders.
    std::vector<uint8_t> out = strip;
    for (int f = 0; f < FRAMES; ++f)
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                auto at = [&](int fx, int fy) -> const uint8_t* {
                    if (fx < 0 || fy < 0 || fx >= W || fy >= H) return nullptr;
                    const uint8_t* p = &strip[(fy * SW + f * W + fx) * 4];
                    return p[3] ? p : nullptr;
                };
                if (at(x, y)) continue;
                int sum[3] = {0, 0, 0}, n = 0;
                for (const uint8_t* q : {at(x - 1, y), at(x + 1, y), at(x, y - 1), at(x, y + 1)})
                    if (q) sum[0] += q[0], sum[1] += q[1], sum[2] += q[2], ++n;
                if (!n) continue;
                uint8_t* dst = &out[(y * SW + f * W + x) * 4];
                dst[0] = uint8_t(sum[0] / n * 0.18f + outline_.r * 0.82f);
                dst[1] = uint8_t(sum[1] / n * 0.18f + outline_.g * 0.82f);
                dst[2] = uint8_t(sum[2] / n * 0.18f + outline_.b * 0.82f);
                dst[3] = 255;
            }
    return out;
}

void CharacterArt::apply(Assets& assets, const Appearance& look, const std::string& prefix) {
    assets_ = &assets;
    if (bodies_.empty()) return;
    Appearance a = valid(look);
    // A view is drawn once it has the body and the chosen hair style; till then its fallback shows.
    auto has = [&](const char* view) {
        return part(a.body + "_body_" + view) && (a.hair.empty() || part("hair_" + a.hair + "_" + view));
    };
    for (int v = 0; v < VIEW_COUNT; ++v) {
        const char* view = has(VIEWS[v]) ? VIEWS[v] : VIEWS[FALLBACK[v]];
        assets.setRuntimeSprite(prefix + "_" + VIEWS[v], W * FRAMES, H, compose(a, view), FRAMES, FOOT_X, FOOT_Y);
    }
}

CharacterArt::View CharacterArt::viewFor(Vec2 d, bool& flip) {
    // Sectors counted clockwise from straight right: E, SE, S, SW, W, NW, N, NE.
    int sector = (int)std::floor(std::atan2(d.y, d.x) / (3.14159265f / 4) + 0.5f);
    sector = (sector % 8 + 8) % 8;
    static constexpr View view[8] = {SIDE, FRONT, SOUTH, FRONT, SIDE, BACK, NORTH, BACK};
    if (sector != 2 && sector != 6) flip = sector >= 3 && sector <= 5;
    return view[sector];
}
