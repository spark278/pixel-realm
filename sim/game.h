#pragma once
#include <array>
#include <string>
#include <vector>

#include "content.h"
#include "script/lua_vm.h"
#include "world.h"

constexpr int HOTBAR_SIZE = 8;

struct InventorySlot {
    ItemId item = NONE;
    int count = 0;
};

// How a character looks. Ids are strings (body "male"/"female", hair style id, build id) and
// colours are indices into the palettes of data/sprites/characters/appearance.lua, so saves stay
// readable.
struct Appearance {
    std::string name = "Мандрівник";
    std::string body = "male";
    std::string hair = "undercut";
    std::string build = "normal";
    int skin = 0, hairColor = 1, eyes = 0, underwear = 0;
};

struct Player {
    Appearance appearance;
    px::Vec2 pos;
    px::Vec2 prevPos;  // position before the last tick: renderers interpolate between the two
    px::Vec2 renderPos(float alpha) const { return prevPos + (pos - prevPos) * alpha; }
    void teleport(px::Vec2 p) { pos = prevPos = p; }
    px::Vec2 facing{0, 1};
    float health = 100, hunger = 100;
    bool moving = false;
    float walkDistance = 0;  // tiles actually walked, drives the walk animation
    float actionCooldown = 0;
    std::array<InventorySlot, HOTBAR_SIZE> slots{};
    int selected = 0;
};

// Everything the player wants to do this tick. A future network client will send exactly this.
struct PlayerInput {
    px::Vec2 move;           // world-space direction, any length
    bool primary = false;    // hit / gather
    px::Vec2i primaryTile;
    bool secondary = false;  // use selected item (eat / place)
    px::Vec2i secondaryTile;
    int selectSlot = -1;
    int craftRecipe = -1;
};

// What happened during a tick, for the client to show and play. `sound` may be empty.
struct GameEvent {
    enum Type { Hit, Broke, Pickup, Crafted, Placed, Ate, Message } type;
    px::Vec2 pos;
    std::string text;
    std::string sound;
};

// The whole simulation: world, player, content and the Lua scripts that drive game logic.
// Knows nothing about SDL or rendering, so it can run on a server as is.
// Background work (chunk generation) goes to `jobs`, which must outlive the game.
class Game {
public:
    explicit Game(px::JobSystem& jobs);
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Loads content and scripts, then creates a world. Returns false with `error` set if content is broken.
    bool init(uint32_t seed, std::string& error);
    void newWorld(uint32_t seed, const Appearance& look = {});
    void tick(float dt, const PlayerInput& input);

    World& world() { return world_; }
    const Content& content() const { return content_; }
    Player& player() { return player_; }
    const Player& player() const { return player_; }
    float timeOfDay() const { return dayTime_ / content_.rules.daySeconds; }  // 0 = midnight, 0.5 = noon
    void setTimeOfDay(float t) { dayTime_ = t * content_.rules.daySeconds; }
    int day() const { return day_; }

    int countItem(ItemId id) const;
    int addItem(ItemId id, int count);  // returns how many did not fit
    void removeItem(ItemId id, int count);
    bool canCraft(int recipe) const;
    bool inReach(px::Vec2i tile) const;
    void message(std::string text, std::string sound = "");
    void sound(std::string id, px::Vec2 pos) { events_.push_back({GameEvent::Message, pos, "", std::move(id)}); }
    std::vector<GameEvent> takeEvents() { return std::move(events_); }

    // Hot reload. Content reload keeps the world and inventory, translating ids by name.
    bool reloadContent();
    bool reloadScripts();
    std::vector<std::string> scriptFiles() const;
    std::vector<std::string> contentFiles() const { return content_.files(); }
    const std::string& lastError() const { return lastError_; }
    // Changes whenever content is (re)loaded, so renderers know to rebuild their caches.
    uint64_t contentVersion() const { return contentVersion_; }
    // Console line: a registered command ("give wood 5") or any Lua code.
    void runCommand(const std::string& line);
    struct CommandInfo {
        std::string name, help;
    };
    std::vector<CommandInfo> commands();  // command(...) from the scripts, sorted by name
    px::LuaVM& lua() { return lua_; }

    bool saveTo(const std::string& path);
    bool loadFrom(const std::string& path);
    // Only the hero's look from a save, without loading the world.
    static bool readAppearance(const std::string& path, Appearance& look);

    bool freezeTime = false;
    bool godMode = false;  // no hunger, no damage

private:
    friend struct ScriptApi;
    template <class... A>
    void emit(const char* event, const A&... args);
    void movePlayer(float dt, px::Vec2 dir);
    void doPrimary(px::Vec2i tile);
    void doSecondary(px::Vec2i tile);
    void craft(int recipe);
    bool hasTool(const std::string& tool) const;
    void respawn();

    px::JobSystem& jobs_;
    px::LuaVM lua_;
    Content content_;
    World world_;
    Player player_;
    px::Vec2i spawn_;
    float dayTime_ = 0;
    int day_ = 1;
    std::vector<GameEvent> events_;
    std::string lastError_;
    uint64_t contentVersion_ = 0;
};
