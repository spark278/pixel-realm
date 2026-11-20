#include "content.h"

#include <algorithm>

#include "core/files.h"
#include "core/log.h"
#include "script/lua_vm.h"

using namespace px;

namespace {
// Definition functions available to content files. Each just records its table;
// C++ reads everything afterwards and resolves cross references by id.
constexpr const char* PRELUDE = R"lua(
__content = { grounds = {}, objects = {}, items = {}, recipes = {}, biomes = {}, rules = {} }
function ground(t) table.insert(__content.grounds, t) end
function object(t) table.insert(__content.objects, t) end
function item(t) table.insert(__content.items, t) end
function recipe(t) table.insert(__content.recipes, t) end
function biome(t) table.insert(__content.biomes, t) end
function rules(t) for k, v in pairs(t) do __content.rules[k] = v end end
)lua";

template <class Def>
void indexIds(lua_State* L, int content, const char* list, std::vector<Def>& defs,
              std::unordered_map<std::string, uint16_t>& index) {
    defs.clear();
    index.clear();
    defs.push_back({});
    defs[0].id = "none";
    index["none"] = 0;
    lua::eachTable(L, content, list, [&](int t) {
        std::string id = lua::str(L, t, "id");
        if (id.empty()) {
            Log::warn("Content: a {} entry has no id, skipped", list);
            return;
        }
        if (index.count(id)) {
            Log::warn("Content: duplicate {} id '{}', the later one wins", list, id);
            defs[index[id]] = {};
            defs[index[id]].id = id;
            return;
        }
        index[id] = (uint16_t)defs.size();
        defs.push_back({});
        defs.back().id = id;
    });
}
}  // namespace

bool Content::load(LuaVM& vm, std::string& error) {
    lua_State* L = vm.L();
    if (!vm.runString(PRELUDE, "=content prelude")) {
        error = vm.lastError();
        return false;
    }
    std::vector<std::string> files = Files::list("content", ".lua");
    if (files.empty()) {
        error = "no files in " + Files::fullPath("content");
        return false;
    }
    for (const std::string& f : files)
        if (!vm.runFile(f)) {
            error = vm.lastError();
            return false;
        }

    Content next;
    next.files_ = files;
    lua_getglobal(L, "__content");
    int c = lua_gettop(L);

    indexIds(L, c, "grounds", next.grounds, next.groundIndex_);
    indexIds(L, c, "objects", next.objects, next.objectIndex_);
    indexIds(L, c, "items", next.items, next.itemIndex_);
    next.grounds[0].walkable = false;

    auto ref = [&](auto findFn, const std::string& id, const char* what, const std::string& owner) -> uint16_t {
        if (id.empty()) return NONE;
        uint16_t v = (next.*findFn)(id);
        if (v == NONE) Log::warn("Content: '{}' refers to unknown {} '{}'", owner, what, id);
        return v;
    };

    lua::eachTable(L, c, "grounds", [&](int t) {
        GroundDef& d = next.grounds[next.findGround(lua::str(L, t, "id"))];
        d.name = lua::str(L, t, "name", d.id);
        d.walkable = lua::boolean(L, t, "walkable", true);
        d.sprites = lua::strings(L, t, "sprites");
        d.decor = lua::strings(L, t, "decor");
        d.decorChance = (float)lua::num(L, t, "decor_chance", 0);
        d.blend = (int)lua::num(L, t, "blend", 0);
    });

    lua::eachTable(L, c, "items", [&](int t) {
        ItemDef& d = next.items[next.findItem(lua::str(L, t, "id"))];
        d.name = lua::str(L, t, "name", d.id);
        d.stack = std::max(1, (int)lua::num(L, t, "stack", 99));
        d.tool = lua::str(L, t, "tool");
        d.food = (int)lua::num(L, t, "food", 0);
        d.places = ref(&Content::findObject, lua::str(L, t, "places"), "object", d.id);
        d.icon = lua::str(L, t, "icon", d.id);
        d.useSound = lua::str(L, t, "use_sound");
    });

    lua::eachTable(L, c, "objects", [&](int t) {
        ObjectDef& d = next.objects[next.findObject(lua::str(L, t, "id"))];
        d.name = lua::str(L, t, "name", d.id);
        d.hp = std::max(1, (int)lua::num(L, t, "hp", 1));
        d.solid = lua::boolean(L, t, "solid", false);
        d.drop = ref(&Content::findItem, lua::str(L, t, "drop"), "item", d.id);
        std::vector<double> count = lua::numbers(L, t, "drop_count");
        d.dropMin = count.size() > 0 ? (int)count[0] : 1;
        d.dropMax = count.size() > 1 ? (int)count[1] : d.dropMin;
        d.tool = lua::str(L, t, "tool");
        d.sprites = lua::strings(L, t, "sprites");
        d.sprite = lua::str(L, t, "sprite", d.sprites.empty() ? d.id : d.sprites[0]);
        d.jitter = std::clamp((float)lua::num(L, t, "jitter", 0), 0.f, 0.45f);
        d.mirror = lua::boolean(L, t, "mirror", false);
        d.hitSound = lua::str(L, t, "hit_sound");
        d.breakSound = lua::str(L, t, "break_sound");
        lua_getfield(L, t, "light");
        if (lua_istable(L, -1)) {
            int l = lua_gettop(L);
            d.light.radius = (float)lua::num(L, l, "radius", 0);
            std::vector<double> col = lua::numbers(L, l, "color");
            if (col.size() == 3) d.light = {d.light.radius, (uint8_t)col[0], (uint8_t)col[1], (uint8_t)col[2]};
        }
        lua_pop(L, 1);
    });

    lua::eachTable(L, c, "recipes", [&](int t) {
        RecipeDef r;
        std::string result = lua::str(L, t, "result");
        r.result = ref(&Content::findItem, result, "item", "recipe");
        r.count = std::max(1, (int)lua::num(L, t, "count", 1));
        lua_getfield(L, t, "cost");
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                if (lua_type(L, -2) == LUA_TSTRING)
                    if (ItemId id = ref(&Content::findItem, lua_tostring(L, -2), "item", "recipe " + result))
                        r.cost.push_back({id, (int)lua_tointeger(L, -1)});
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
        std::sort(r.cost.begin(), r.cost.end());  // Lua tables have no order; keep it stable
        if (r.result != NONE) next.recipes.push_back(std::move(r));
    });

    lua::eachTable(L, c, "biomes", [&](int t) {
        BiomeDef b;
        b.id = lua::str(L, t, "id");
        b.ground = ref(&Content::findGround, lua::str(L, t, "ground"), "ground", "biome " + b.id);
        std::vector<double> h = lua::numbers(L, t, "height"), m = lua::numbers(L, t, "moisture");
        if (h.size() == 2) b.heightMin = (float)h[0], b.heightMax = (float)h[1];
        if (m.size() == 2) b.moistureMin = (float)m[0], b.moistureMax = (float)m[1];
        auto readObjects = [&](int table, ObjectLayer& layer) {
            lua::eachTable(L, table, "objects", [&](int o) {
                lua_rawgeti(L, o, 1);
                lua_rawgeti(L, o, 2);
                std::string id = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
                float weight = (float)lua_tonumber(L, -1);
                lua_pop(L, 2);
                if (ObjectId obj = ref(&Content::findObject, id, "object", "biome " + b.id)) layer.objects.push_back({obj, weight});
            });
        };
        // The short form objects = { {id, chance}, ... }: one plain layer, the chances add up to its density.
        ObjectLayer plain;
        readObjects(t, plain);
        for (auto [o, chance] : plain.objects) plain.density += chance;
        if (!plain.objects.empty()) b.layers.push_back(std::move(plain));
        lua::eachTable(L, t, "layers", [&](int l) {
            ObjectLayer layer;
            readObjects(l, layer);
            layer.density = (float)lua::num(L, l, "density", 0);
            layer.clearing = (float)lua::num(L, l, "clearing", -1);
            layer.patches = (float)lua::num(L, l, "patches", 12);
            layer.spacing = std::clamp((float)lua::num(L, l, "spacing", 0), 0.f, 4.f);
            layer.groups = (float)lua::num(L, l, "groups", 0);
            layer.edge = (float)lua::num(L, l, "edge", 0);
            layer.rim = (float)lua::num(L, l, "rim", 0);
            layer.near = std::clamp((float)lua::num(L, l, "near", 0), 0.f, 4.f);
            layer.nearDensity = (float)lua::num(L, l, "near_density", layer.density);
            if (!layer.objects.empty()) b.layers.push_back(std::move(layer));
        });
        if (b.ground != NONE) next.biomes.push_back(std::move(b));
    });

    lua_getfield(L, c, "rules");
    int r = lua_gettop(L);
    Rules& rl = next.rules;
    rl.daySeconds = (float)lua::num(L, r, "day_seconds", rl.daySeconds);
    rl.startTime = (float)lua::num(L, r, "start_time", rl.startTime);
    rl.playerSpeed = (float)lua::num(L, r, "player_speed", rl.playerSpeed);
    rl.reach = (float)lua::num(L, r, "reach", rl.reach);
    rl.hungerRate = (float)lua::num(L, r, "hunger_rate", rl.hungerRate);
    rl.starveDamage = (float)lua::num(L, r, "starve_damage", rl.starveDamage);
    rl.regenRate = (float)lua::num(L, r, "regen_rate", rl.regenRate);
    rl.regenAboveHunger = (float)lua::num(L, r, "regen_above_hunger", rl.regenAboveHunger);
    rl.hitCooldown = (float)lua::num(L, r, "hit_cooldown", rl.hitCooldown);
    rl.useCooldown = (float)lua::num(L, r, "use_cooldown", rl.useCooldown);
    rl.toolDamage = (int)lua::num(L, r, "tool_damage", rl.toolDamage);
    rl.heightScale = (float)lua::num(L, r, "height_scale", rl.heightScale);
    rl.moistureScale = (float)lua::num(L, r, "moisture_scale", rl.moistureScale);
    rl.spawnGround = lua::str(L, r, "spawn_ground", rl.spawnGround);
    lua_pop(L, 2);

    if (next.grounds.size() < 2 || next.biomes.empty()) {
        error = "content needs at least one ground and one biome";
        return false;
    }
    *this = std::move(next);
    Log::info("Content: {} grounds, {} objects, {} items, {} recipes, {} biomes", grounds.size() - 1,
              objects.size() - 1, items.size() - 1, recipes.size(), biomes.size());
    return true;
}
