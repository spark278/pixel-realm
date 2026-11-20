#pragma once
#include <map>
#include <string>
#include <vector>

#include "game.h"
#include "gfx/assets.h"

// Builds a character's sprites from layered parts: body, underwear (later clothes and armour)
// and hair. Parts are frame strips drawn in marker colours (tools/art/hero.py) and recoloured with
// the palettes of data/sprites/characters/appearance.lua. The result is an animation strip (see
// frameFor) per view (VIEWS), registered as runtime sprites "<prefix>_<view>".
class CharacterArt {
public:
    struct Body {
        std::string id, name, defaultName;
        std::vector<std::string> hair;
        std::vector<std::string> builds;  // the first is the default; others have their own body parts
    };
    struct Ramp {
        std::string name;
        px::Color c[4];  // highlight, base, shadow, deep shadow
    };

    bool load(px::Assets& assets);
    std::vector<std::string> files() const;

    const std::vector<Body>& bodies() const { return bodies_; }
    const std::vector<Ramp>& skins() const { return skins_; }
    const std::vector<Ramp>& hairColors() const { return hairColors_; }
    const std::vector<Ramp>& eyeColors() const { return eyes_; }
    const std::vector<Ramp>& underwear() const { return underwear_; }
    std::string hairName(const std::string& id) const;
    std::string buildName(const std::string& id) const;
    const Body* body(const std::string& id) const;

    Appearance valid(Appearance a) const;  // clamps indices, fixes unknown ids
    Appearance random(uint32_t seed) const;
    void apply(px::Assets& assets, const Appearance& a, const std::string& prefix);

    // One frame of a part strip. Frames 0-1 idle (breathing), then WALK_FRAMES of the walk cycle.
    static constexpr int W = 48, H = 72, WALK_FRAMES = 6, FRAMES = 2 + WALK_FRAMES, FOOT_X = 25, FOOT_Y = 69;
    // walkCycles counts walk cycles (two steps). In the world it is the distance walked over
    // CYCLE_TILES, so the feet keep up with the ground at any speed instead of sliding.
    static constexpr float CYCLE_TILES = 1.4f;
    static int frameFor(bool moving, float walkCycles, float time) {
        return moving ? 2 + (int)(walkCycles * WALK_FRAMES) % WALK_FRAMES : (int)(time * 0.8f) % 2;
    }

    // The views, each drawn facing right (or straight down / up); the left half of the 8 directions
    // mirrors them. A view without parts yet (or without the chosen hair style) shows its FALLBACK.
    enum View { FRONT, BACK, SOUTH, NORTH, SIDE, VIEW_COUNT };
    static constexpr const char* VIEWS[VIEW_COUNT] = {"front", "back", "south", "north", "side"};
    static constexpr View FALLBACK[VIEW_COUNT] = {FRONT, BACK, FRONT, BACK, FRONT};
    // The view for a direction on screen (y down), one of 8 sectors of 45 degrees, and whether to
    // mirror it. Straight up or down keeps `flip` as it was.
    static View viewFor(px::Vec2 dirOnScreen, bool& flip);

private:
    const std::vector<uint8_t>* part(const std::string& name);
    std::vector<uint8_t> compose(const Appearance& a, const char* view);

    px::Assets* assets_ = nullptr;
    std::vector<Body> bodies_;
    std::map<std::string, std::string> hairNames_, buildNames_;
    std::vector<Ramp> skins_, hairColors_, eyes_, underwear_;
    px::Color outline_{30, 26, 36, 255};
    std::map<std::string, std::vector<uint8_t>> parts_;  // decoded part strips, W * FRAMES x H RGBA
};
