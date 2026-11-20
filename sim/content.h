#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace px { class LuaVM; }

// Numeric handles into the content tables. 0 always means "none".
using GroundId = uint16_t;
using ObjectId = uint16_t;
using ItemId = uint16_t;
constexpr uint16_t NONE = 0;

struct GroundDef {
    std::string id, name;
    bool walkable = true;
    std::vector<std::string> sprites;  // variants picked per tile
    std::vector<std::string> decor;    // rarer decorated variants
    float decorChance = 0;
    int blend = 0;  // reaches onto neighbouring grounds of a lower blend (render only)
};

struct LightDef {
    float radius = 0;
    uint8_t r = 255, g = 165, b = 80;
};

struct ObjectDef {
    std::string id, name;
    int hp = 1;
    bool solid = false;
    ItemId drop = NONE;
    int dropMin = 1, dropMax = 1;
    std::string tool;  // tool kind that hits harder ("axe", "pickaxe")
    LightDef light;
    std::string sprite, hitSound, breakSound;
    std::vector<std::string> sprites;  // variants picked per tile (empty: just `sprite`)
    // Render only: a random shift off the tile centre (in tiles) and mirroring, so plants don't stand in rows.
    float jitter = 0;
    bool mirror = false;
};

struct ItemDef {
    std::string id, name;
    int stack = 99;
    std::string tool;
    int food = 0;
    ObjectId places = NONE;
    std::string icon, useSound;
};

struct RecipeDef {
    ItemId result = NONE;
    int count = 1;
    std::vector<std::pair<ItemId, int>> cost;
};

// One pass of object placement in a biome (see content/worldgen.lua for what each field does).
struct ObjectLayer {
    std::vector<std::pair<ObjectId, float>> objects;  // weights
    float density = 0, clearing = -1, patches = 0;   // clearing < 0: no groves and clearings
    float spacing = 0, groups = 0, edge = 0, rim = 0;
    float near = 0, nearDensity = 0;
};

struct BiomeDef {
    std::string id;
    GroundId ground = NONE;
    float heightMin = 0, heightMax = 1, moistureMin = 0, moistureMax = 1;
    std::vector<ObjectLayer> layers;  // placed in order, a later layer only on tiles still free
};

// Game rules: every tweakable number lives in content/rules.lua.
struct Rules {
    float daySeconds = 360, startTime = 0.3f;
    float playerSpeed = 3.2f, reach = 2.2f;
    float hungerRate = 0.25f, starveDamage = 1.f, regenRate = 0.5f, regenAboveHunger = 50.f;
    float hitCooldown = 0.4f, useCooldown = 0.25f;
    int toolDamage = 2;
    float heightScale = 48, moistureScale = 64;
    std::string spawnGround = "grass";
};

// Everything the game is made of, loaded from data/content/*.lua.
class Content {
public:
    // Runs every content file in a fresh table and fills the registry. On failure the
    // registry is left untouched and `error` explains what went wrong.
    bool load(px::LuaVM& vm, std::string& error);
    std::vector<std::string> files() const { return files_; }

    std::vector<GroundDef> grounds;
    std::vector<ObjectDef> objects;
    std::vector<ItemDef> items;
    std::vector<RecipeDef> recipes;
    std::vector<BiomeDef> biomes;
    Rules rules;

    const GroundDef& ground(GroundId id) const { return grounds[id < grounds.size() ? id : 0]; }
    const ObjectDef& object(ObjectId id) const { return objects[id < objects.size() ? id : 0]; }
    const ItemDef& item(ItemId id) const { return items[id < items.size() ? id : 0]; }

    GroundId findGround(std::string_view id) const { return find(groundIndex_, id); }
    ObjectId findObject(std::string_view id) const { return find(objectIndex_, id); }
    ItemId findItem(std::string_view id) const { return find(itemIndex_, id); }

private:
    static uint16_t find(const std::unordered_map<std::string, uint16_t>& index, std::string_view id) {
        auto it = index.find(std::string(id));
        return it == index.end() ? NONE : it->second;
    }
    std::unordered_map<std::string, uint16_t> groundIndex_, objectIndex_, itemIndex_;
    std::vector<std::string> files_;
};
