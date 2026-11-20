// Headless checks of the simulation. It must build and run without SDL: a future server will too.
// Run from the project folder or build/ (it looks for data/ upwards).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#include "core/files.h"
#include "core/job_system.h"
#include "core/log.h"
#include "game.h"
#include "heroes.h"

using namespace px;

static JobSystem jobs;  // chunk generation of every Game below
static int failures = 0;
static int logErrors = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED line %d: %s\n", __LINE__, #cond);        \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

// Finds a seed whose spawn has an object of `type` within reach and returns its tile.
static uint32_t seedWithNearby(const char* type, Vec2i& tile) {
    for (uint32_t seed = 1; seed < 500; ++seed) {
        Game probe(jobs);
        std::string err;
        if (!probe.init(seed, err)) return 0;
        ObjectId want = probe.content().findObject(type);
        Vec2 pos = probe.player().pos;
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                Vec2i t{(int)pos.x + x, (int)pos.y + y};
                if (probe.world().object(t.x, t.y) == want && probe.inReach(t)) {
                    tile = t;
                    return seed;
                }
            }
    }
    return 0;
}

int main() {
    auto root = Files::findDataRoot(std::filesystem::current_path().string(), "content");
    if (!root) {
        std::puts("data/ folder not found; run from the project or build folder");
        return 1;
    }
    Files::setRoot(*root);
    Log::setSink([](LogLevel level, const std::string& text) {
        if (level != LogLevel::Info) std::printf("  log: %s\n", text.c_str());
    });

    Vec2i tree;
    uint32_t seed = seedWithNearby("tree_oak", tree);
    CHECK(seed != 0);

    Game game(jobs);
    std::string err;
    CHECK(game.init(seed, err));
    const Content& c = game.content();
    CHECK(c.findItem("wood") != NONE && c.findObject("campfire") != NONE && !c.recipes.empty());

    // Chopping a tree drops wood.
    PlayerInput hit;
    hit.primary = true;
    hit.primaryTile = tree;
    for (int i = 0; i < 600 && game.world().object(tree.x, tree.y) != NONE; ++i) game.tick(1 / 60.f, hit);
    CHECK(game.world().object(tree.x, tree.y) == NONE);
    CHECK(game.countItem(c.findItem("wood")) >= 2);

    // Console commands from Lua scripts, and arbitrary Lua.
    game.runCommand("give stone 5");
    CHECK(game.countItem(c.findItem("stone")) == 5);
    game.runCommand("store.answer = 42");

    // Crafting a recipe from content.
    game.runCommand("give wood 10");
    PlayerInput craft;
    craft.craftRecipe = 3;  // campfire
    game.tick(1 / 60.f, craft);
    CHECK(game.countItem(c.findItem("campfire")) == 1);

    // Hunger drains over time.
    float hunger = game.player().hunger;
    for (int i = 0; i < 600; ++i) game.tick(1 / 60.f, {});
    CHECK(game.player().hunger < hunger);

    // Light sources are tracked per chunk; far unmodified chunks unload, modified ones stay.
    {
        World& w = game.world();
        int lights = 0;
        w.setObject(5000, 5000, c.findObject("campfire"));
        w.forEachLight(4990, 4990, 5010, 5010, [&](int x, int y, ObjectId) { lights += x == 5000 && y == 5000; });
        CHECK(lights == 1);
        w.ground(-7000, 3000);  // generates an untouched chunk far away
        size_t before = w.loadedChunks();
        w.unloadFar({game.player().pos}, 4);
        CHECK(w.loadedChunks() < before);
        CHECK(w.object(5000, 5000) == c.findObject("campfire"));  // modified chunk survived
        w.setObject(5000, 5000, NONE);
        lights = 0;
        w.forEachLight(4990, 4990, 5010, 5010, [&](int, int, ObjectId) { ++lights; });
        CHECK(lights == 0);
    }

    // Background generation gives exactly the same chunks as generating on the spot.
    {
        Game a(jobs), b(jobs);
        CHECK(a.init(4242, err) && b.init(4242, err));
        Vec2 far{3000.5f, -2000.5f};
        a.world().prefetch({far}, 1);
        for (int i = 0; i < 400 && a.world().pendingChunks() > 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            a.world().prefetch({far}, 1);
        }
        CHECK(a.world().pendingChunks() == 0);
        bool same = true;
        for (int y = -2040; y < -1960; ++y)
            for (int x = 2960; x < 3040; ++x) {
                TileInfo ta = a.world().tile(x, y), tb = b.world().tile(x, y);
                same &= ta.ground == tb.ground && ta.object == tb.object && ta.variant == tb.variant;
            }
        CHECK(same);
        // Ground versions change when the ground changes (render caches rely on it).
        uint64_t v = a.world().groundVersion(3000, -2000);
        a.world().setGround(3000, -2000, a.content().findGround("sand"));
        CHECK(a.world().groundVersion(3000, -2000) != v);
    }

    // Content reload keeps items and world (ids are translated by name).
    int woodBefore = game.countItem(c.findItem("wood"));
    CHECK(game.reloadContent());
    CHECK(game.countItem(game.content().findItem("wood")) == woodBefore);

    // Save/load round trip: chopped tree, inventory and the script store survive.
    // The hero's look is part of the save.
    game.player().appearance = {"Олеся", "female", "ponytail", "athletic", 2, 3, 1, 4};
    std::string path = (std::filesystem::temp_directory_path() / "pixel_realm_sim_test.sav").string();
    CHECK(game.saveTo(path));
    Game other(jobs);
    CHECK(other.init(1, err));
    CHECK(other.loadFrom(path));
    CHECK(other.world().seed() == seed);
    CHECK(other.player().appearance.name == "Олеся" && other.player().appearance.body == "female" &&
          other.player().appearance.hair == "ponytail" && other.player().appearance.build == "athletic" &&
          other.player().appearance.underwear == 4);
    Appearance peeked;
    CHECK(Game::readAppearance(path, peeked) && peeked.name == "Олеся" && peeked.build == "athletic" && peeked.underwear == 4);
    CHECK(other.world().object(tree.x, tree.y) == NONE);
    CHECK(other.countItem(other.content().findItem("wood")) == woodBefore);
    int errorsBefore = logErrors;
    other.runCommand("assert(store.answer == 42, 'store lost')");
    CHECK(logErrors == errorsBefore);
    std::filesystem::remove(path);

    // The hero roster survives a round trip; a tab in a name cannot break the line format.
    HeroRoster roster;
    roster.heroes.push_back(other.player().appearance);
    Appearance tabbed;
    tabbed.name = "Тарас\tБульба";
    tabbed.skin = 3;
    roster.heroes.push_back(tabbed);
    roster.last = 1;
    HeroRoster back = HeroRoster::parse(roster.serialize() + "hero broken line\n");
    CHECK(back.heroes.size() == 2 && back.last == 1);
    CHECK(back.heroes.size() == 2 && back.heroes[0].name == "Олеся" && back.heroes[0].hair == "ponytail" &&
          back.heroes[0].underwear == 4 && back.heroes[1].name == "Тарас Бульба" && back.heroes[1].skin == 3);
    CHECK(HeroRoster::parse("last 7\n").last == 0);

    std::puts(failures ? "SOME CHECKS FAILED" : "all simulation checks passed");
    return failures ? 1 : 0;
}
