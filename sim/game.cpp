#include "game.h"

#include <algorithm>
#include <cmath>
#include <fstream>

#include "core/files.h"
#include "core/log.h"
#include "core/noise.h"
#include "core/profiler.h"
#include "script_api.h"

using namespace px;

namespace {
constexpr float PLAYER_HALF = 0.22f;  // half size of the collision box
}

Game::Game(JobSystem& jobs) : jobs_(jobs), world_(content_, 0, jobs) {}

template <class... A>
void Game::emit(const char* event, const A&... args) {
    lua_State* L = lua_.L();
    lua_getglobal(L, "__emit");
    lua_pushstring(L, event);
    (ScriptApi::push(L, args), ...);
    lua_.call(1 + (int)sizeof...(A), 0);
}

bool Game::init(uint32_t seed, std::string& error) {
    ScriptApi::install(*this);
    if (!content_.load(lua_, error)) return false;
    ++contentVersion_;
    reloadScripts();
    newWorld(seed);
    return true;
}

void Game::newWorld(uint32_t seed, const Appearance& look) {
    world_ = World(content_, seed, jobs_);
    player_ = Player{};
    player_.appearance = look;
    spawn_ = world_.findSpawn();
    player_.teleport({spawn_.x + 0.5f, spawn_.y + 0.5f});
    dayTime_ = content_.rules.startTime * content_.rules.daySeconds;
    day_ = 1;
    lua_.runString("store = {}", "=reset store");
    emit("start");
}

void Game::tick(float dt, const PlayerInput& input) {
    PROFILE("sim tick");
    const Rules& rules = content_.rules;
    player_.prevPos = player_.pos;
    if (!freezeTime) dayTime_ += dt;
    if (dayTime_ >= rules.daySeconds) {
        dayTime_ -= rules.daySeconds;
        ++day_;
        emit("day", day_);
    }

    if (input.selectSlot >= 0 && input.selectSlot < HOTBAR_SIZE) player_.selected = input.selectSlot;
    if (input.craftRecipe >= 0) craft(input.craftRecipe);

    movePlayer(dt, input.move);

    player_.actionCooldown = std::max(0.f, player_.actionCooldown - dt);
    if (player_.actionCooldown <= 0) {
        if (input.primary) doPrimary(input.primaryTile);
        else if (input.secondary) doSecondary(input.secondaryTile);
    }

    if (!godMode) {
        player_.hunger = std::max(0.f, player_.hunger - rules.hungerRate * dt);
        if (player_.hunger <= 0) player_.health -= rules.starveDamage * dt;
        else if (player_.hunger > rules.regenAboveHunger) player_.health = std::min(100.f, player_.health + rules.regenRate * dt);
        if (player_.health <= 0) respawn();
    }
    emit("tick", dt);
}

void Game::movePlayer(float dt, Vec2 dir) {
    dir = dir.normalized();
    player_.moving = dir.length() > 0;
    if (!player_.moving) return;
    player_.facing = dir;

    auto blocked = [&](Vec2 p) {
        for (float ox : {-PLAYER_HALF, PLAYER_HALF})
            for (float oy : {-PLAYER_HALF, PLAYER_HALF})
                if (world_.isBlocked((int)std::floor(p.x + ox), (int)std::floor(p.y + oy))) return true;
        return false;
    };
    // Moving one axis at a time lets the player slide along walls instead of sticking.
    Vec2 start = player_.pos;
    Vec2 step = dir * (content_.rules.playerSpeed * dt);
    Vec2 next{player_.pos.x + step.x, player_.pos.y};
    if (!blocked(next)) player_.pos = next;
    next = {player_.pos.x, player_.pos.y + step.y};
    if (!blocked(next)) player_.pos = next;
    player_.walkDistance += (player_.pos - start).length();
}

bool Game::inReach(Vec2i tile) const {
    Vec2 center{tile.x + 0.5f, tile.y + 0.5f};
    return (center - player_.pos).length() <= content_.rules.reach;
}

void Game::doPrimary(Vec2i tile) {
    ObjectId obj = world_.object(tile.x, tile.y);
    if (obj == NONE || !inReach(tile)) return;
    const ObjectDef& def = content_.object(obj);
    Vec2 center{tile.x + 0.5f, tile.y + 0.5f};
    player_.facing = (center - player_.pos).normalized();
    player_.actionCooldown = content_.rules.hitCooldown;

    int damage = (!def.tool.empty() && hasTool(def.tool)) ? content_.rules.toolDamage : 1;
    if (!world_.damageObject(tile.x, tile.y, damage)) {
        events_.push_back({GameEvent::Hit, center, "", def.hitSound});
        emit("object_hit", def.id, tile.x, tile.y);
        return;
    }
    events_.push_back({GameEvent::Broke, center, "", def.breakSound});
    if (def.drop != NONE) {
        uint32_t roll = hash2(tile.x, tile.y, world_.seed() + (uint32_t)(dayTime_ * 1000));
        int count = def.dropMin + (int)(roll % (uint32_t)(std::max(0, def.dropMax - def.dropMin) + 1));
        int left = addItem(def.drop, count);
        if (count - left > 0)
            events_.push_back({GameEvent::Pickup, center, "+" + std::to_string(count - left) + " " + content_.item(def.drop).name, "pickup"});
        if (left > 0) message("Інвентар повний");
    }
    emit("object_broken", def.id, tile.x, tile.y);
}

void Game::doSecondary(Vec2i tile) {
    InventorySlot& slot = player_.slots[player_.selected];
    if (slot.item == NONE) return;
    const ItemDef& def = content_.item(slot.item);

    if (def.food > 0) {
        if (player_.hunger >= 99.f) return;
        player_.hunger = std::min(100.f, player_.hunger + def.food);
        events_.push_back({GameEvent::Ate, player_.pos, def.name, def.useSound});
        player_.actionCooldown = content_.rules.useCooldown;
        std::string id = def.id;
        removeItem(slot.item, 1);
        emit("ate", id);
        return;
    }

    if (def.places != NONE) {
        if (!inReach(tile) || world_.object(tile.x, tile.y) != NONE || world_.isBlocked(tile.x, tile.y)) return;
        // Do not build a solid block on top of the player.
        bool overlaps = player_.pos.x + PLAYER_HALF > tile.x && player_.pos.x - PLAYER_HALF < tile.x + 1 &&
                        player_.pos.y + PLAYER_HALF > tile.y && player_.pos.y - PLAYER_HALF < tile.y + 1;
        if (overlaps && content_.object(def.places).solid) return;
        world_.setObject(tile.x, tile.y, def.places);
        events_.push_back({GameEvent::Placed, {tile.x + 0.5f, tile.y + 0.5f}, "", def.useSound.empty() ? "place" : def.useSound});
        player_.actionCooldown = content_.rules.useCooldown;
        std::string placed = content_.object(def.places).id;
        removeItem(slot.item, 1);
        emit("placed", placed, tile.x, tile.y);
    }
}

bool Game::canCraft(int recipe) const {
    if (recipe < 0 || recipe >= (int)content_.recipes.size()) return false;
    for (auto [item, n] : content_.recipes[recipe].cost)
        if (countItem(item) < n) return false;
    return true;
}

void Game::craft(int recipe) {
    if (!canCraft(recipe)) return;
    const RecipeDef& r = content_.recipes[recipe];
    for (auto [item, n] : r.cost) removeItem(item, n);
    int left = addItem(r.result, r.count);
    if (left > 0) {  // no room: give the ingredients back
        for (auto [item, n] : r.cost) addItem(item, n);
        removeItem(r.result, r.count - left);
        message("Інвентар повний");
        return;
    }
    events_.push_back({GameEvent::Crafted, player_.pos, "Створено: " + content_.item(r.result).name, "craft"});
    emit("crafted", content_.item(r.result).id, r.count);
}

int Game::countItem(ItemId id) const {
    int n = 0;
    for (auto& s : player_.slots)
        if (s.item == id) n += s.count;
    return n;
}

bool Game::hasTool(const std::string& tool) const {
    for (auto& s : player_.slots)
        if (s.item != NONE && content_.item(s.item).tool == tool) return true;
    return false;
}

int Game::addItem(ItemId id, int count) {
    if (id == NONE || count <= 0) return 0;
    int requested = count;
    int maxStack = content_.item(id).stack;
    for (auto& s : player_.slots) {  // top up existing stacks first
        if (s.item != id || s.count >= maxStack) continue;
        int add = std::min(count, maxStack - s.count);
        s.count += add;
        count -= add;
        if (count == 0) break;
    }
    for (auto& s : player_.slots) {
        if (count == 0) break;
        if (s.item != NONE) continue;
        int add = std::min(count, maxStack);
        s = {id, add};
        count -= add;
    }
    if (requested - count > 0) emit("item_added", content_.item(id).id, requested - count);
    return count;
}

void Game::removeItem(ItemId id, int count) {
    for (auto& s : player_.slots) {
        if (s.item != id) continue;
        int take = std::min(count, s.count);
        s.count -= take;
        count -= take;
        if (s.count == 0) s = {};
        if (count == 0) return;
    }
}

void Game::message(std::string text, std::string sound) {
    events_.push_back({GameEvent::Message, player_.pos, std::move(text), std::move(sound)});
}

void Game::respawn() {
    player_.teleport({spawn_.x + 0.5f, spawn_.y + 0.5f});
    player_.health = 100;
    player_.hunger = 60;
    emit("player_died");
}

std::vector<std::string> Game::scriptFiles() const { return Files::list("scripts", ".lua"); }

bool Game::reloadScripts() {
    lua_State* L = lua_.L();
    lua_getglobal(L, "__reset_handlers");
    lua_.call(0, 0);
    bool ok = true;
    for (const std::string& f : scriptFiles()) ok &= lua_.runFile(f);
    lastError_ = ok ? "" : lua_.lastError();
    return ok;
}

bool Game::reloadContent() {
    Content next;
    std::string error;
    if (!next.load(lua_, error)) {
        lastError_ = error;
        Log::error("Content reload failed: {}", error);
        return false;
    }
    world_.flushGeneration();  // generator jobs read content: finish them before swapping
    // Translate ids already used by the world and inventory from old indices to new ones by name.
    std::vector<GroundId> grounds;
    std::vector<ObjectId> objects;
    for (auto& g : content_.grounds) grounds.push_back(next.findGround(g.id));
    for (auto& o : content_.objects) objects.push_back(next.findObject(o.id));
    world_.remap(grounds, objects);
    for (auto& s : player_.slots) {
        s.item = next.findItem(content_.item(s.item).id);
        if (s.item == NONE) s.count = 0;
    }
    content_ = std::move(next);
    world_.setContent(content_);
    ++contentVersion_;
    lastError_.clear();
    return true;
}

void Game::runCommand(const std::string& line) {
    lua_State* L = lua_.L();
    lua_getglobal(L, "__run_command");
    lua_pushstring(L, line.c_str());
    lua_.call(1, 0);
}

std::vector<Game::CommandInfo> Game::commands() {
    std::vector<CommandInfo> out;
    lua_State* L = lua_.L();
    lua_getglobal(L, "commands");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
                lua_getfield(L, -1, "help");
                const char* help = lua_tostring(L, -1);
                out.push_back({lua_tostring(L, -3), help ? help : ""});
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    std::sort(out.begin(), out.end(), [](const CommandInfo& a, const CommandInfo& b) { return a.name < b.name; });
    return out;
}

// Save format v2: everything is stored by string id, so content edits never break old saves.
namespace {
constexpr uint32_t SAVE_MAGIC = 0x50524C47;  // "PRLG"
constexpr uint32_t SAVE_VERSION = 4;  // 3: + character appearance, 4: + build

void writeStr(std::ostream& out, const std::string& s) {
    uint32_t n = (uint32_t)s.size();
    out.write(reinterpret_cast<const char*>(&n), sizeof n);
    out.write(s.data(), n);
}

bool readStr(std::istream& in, std::string& s) {
    uint32_t n = 0;
    if (!in.read(reinterpret_cast<char*>(&n), sizeof n) || n > (1u << 26)) return false;
    s.resize(n);
    return bool(in.read(s.data(), n));
}
}  // namespace

bool Game::saveTo(const std::string& path) {
    std::ofstream out(Files::osPath(path), std::ios::binary);
    if (!out) return false;
    auto write = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
    write(SAVE_MAGIC);
    write(SAVE_VERSION);
    write(player_.pos);
    write(player_.health);
    write(player_.hunger);
    write(player_.selected);
    const Appearance& look = player_.appearance;
    for (const std::string* str : {&look.name, &look.body, &look.hair, &look.build}) writeStr(out, *str);
    for (int v : {look.skin, look.hairColor, look.eyes, look.underwear}) write(v);
    for (auto& s : player_.slots) {
        writeStr(out, content_.item(s.item).id);
        write(s.count);
    }
    write(spawn_);
    write(dayTime_);
    write(day_);
    writeStr(out, ScriptApi::serializeStore(*this));
    world_.save(out);
    return bool(out);
}

bool Game::readAppearance(const std::string& path, Appearance& look) {
    std::ifstream in(Files::osPath(path), std::ios::binary);
    auto read = [&](auto& v) { return bool(in.read(reinterpret_cast<char*>(&v), sizeof(v))); };
    uint32_t magic = 0, version = 0;
    Player p;
    if (!in || !read(magic) || magic != SAVE_MAGIC || !read(version) || version < 3 || version > SAVE_VERSION) return false;
    if (!read(p.pos) || !read(p.health) || !read(p.hunger) || !read(p.selected)) return false;
    Appearance a;
    if (!readStr(in, a.name) || !readStr(in, a.body) || !readStr(in, a.hair)) return false;
    if (version >= 4 && !readStr(in, a.build)) return false;
    for (int* v : {&a.skin, &a.hairColor, &a.eyes, &a.underwear})
        if (!read(*v)) return false;
    look = a;
    return true;
}

bool Game::loadFrom(const std::string& path) {
    std::ifstream in(Files::osPath(path), std::ios::binary);
    if (!in) return false;
    auto read = [&](auto& v) { return bool(in.read(reinterpret_cast<char*>(&v), sizeof(v))); };
    auto damaged = [&](const char* part) {
        Log::warn("Save {} is damaged ({}), not loaded", path, part);
        return false;
    };
    uint32_t magic = 0, version = 0;
    if (!read(magic) || magic != SAVE_MAGIC || !read(version) || version < 2 || version > SAVE_VERSION) {
        Log::warn("Save {} has an unknown format, starting a new world", path);
        return false;
    }
    Player p;
    std::string id, store;
    if (!read(p.pos) || !read(p.health) || !read(p.hunger) || !read(p.selected)) return damaged("player");
    if (version >= 3) {  // version 2 saves keep the default look
        Appearance& look = p.appearance;
        if (!readStr(in, look.name) || !readStr(in, look.body) || !readStr(in, look.hair)) return damaged("appearance");
        if (version >= 4 && !readStr(in, look.build)) return damaged("appearance");  // older: the default build
        for (int* v : {&look.skin, &look.hairColor, &look.eyes, &look.underwear})
            if (!read(*v)) return damaged("appearance");
    }
    for (auto& s : p.slots) {
        if (!readStr(in, id) || !read(s.count)) return damaged("inventory");
        s.item = content_.findItem(id);
        if (s.item == NONE) s.count = 0;
    }
    Vec2i spawn;
    float dayTime;
    int day;
    if (!read(spawn) || !read(dayTime) || !read(day) || !readStr(in, store)) return damaged("time/store");
    World w(content_, 0, jobs_);
    if (!w.load(in)) return damaged("world");
    world_ = std::move(w);
    player_ = p;
    player_.prevPos = p.pos;
    spawn_ = spawn;
    dayTime_ = dayTime;
    day_ = day;
    ScriptApi::deserializeStore(*this, store);
    emit("start");
    return true;
}
