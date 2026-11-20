// Checks of the engine alone: no window, no game, no data/ folder (it makes its own in the temp folder).
// Run: build\engine_test.exe   (-v prints the engine log too)
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "core/command_line.h"
#include "core/event_bus.h"
#include "core/file_watcher.h"
#include "core/files.h"
#include "core/frame_loop.h"
#include "core/job_system.h"
#include "core/log.h"
#include "core/math.h"
#include "core/profiler.h"
#include "core/resource_table.h"
#include "core/settings.h"
#include "gfx/atlas_packer.h"
#include "gfx/render_pipeline.h"
#include "gfx/sprite_batch.h"
#include "gfx/texture.h"
#include "platform/engine.h"
#include "platform/engine_events.h"
#include "platform/input.h"
#include "platform/scene.h"
#include "script/engine_api.h"
#include "script/lua_vm.h"

using namespace px;

static int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED line %d: %s\n", __LINE__, #cond);        \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

static std::vector<std::string> logLines;  // everything the engine logged (the sink in main)

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

namespace stdfs = std::filesystem;
static stdfs::path u8path(const std::string& s) { return stdfs::path(reinterpret_cast<const char8_t*>(s.c_str())); }
static std::string u8str(const stdfs::path& p) {
    std::u8string u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}
// The test's own folder; a Cyrillic name checks that UTF-8 paths work on Windows.
static std::string tempDir;
static void writeFile(const std::string& path, const std::string& text) {
    stdfs::create_directories(u8path(path).parent_path());
    CHECK(Files::writeAbsolute(path, text));
}

static void testMath() {
    CHECK(floorDiv(7, 4) == 1);
    CHECK(floorDiv(-1, 16) == -1);
    CHECK(floorDiv(-16, 16) == -1);
    CHECK(floorDiv(-17, 16) == -2);
    CHECK(floorMod(-1, 16) == 15);
    CHECK(floorMod(16, 16) == 0);
    CHECK(near(Vec2{3, 4}.length(), 5));
    CHECK(near(Vec2{0, 2}.normalized().y, 1));
    CHECK(Vec2{}.normalized().x == 0);
    Rect r{10, 10, 5, 5};
    CHECK(r.contains({10, 10}));
    CHECK(!r.contains({15, 12}));  // the right edge is outside
}

static const Profiler::Entry* profileEntry(const char* name) {
    for (const Profiler::Entry& e : Profiler::entries())
        if (std::string(e.name) == name) return &e;
    return nullptr;
}

// Our flat profiler, and Tracy staying idle until startTracy() (never called here: it would open a port).
static void testProfiler() {
    CHECK(!Profiler::tracyOn());
    CHECK(!Profiler::tracyConnected());
    {
        PROFILE("test scope");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    { PROFILE("test scope"); }  // the same name adds up within a frame
    const Profiler::Entry* e = profileEntry("test scope");
    CHECK(e && e->ms >= 2);
    double frame = e ? e->ms : 0;
    Profiler::endFrame();
    CHECK(e && e->ms == 0 && e->avgMs > frame * 0.05 - 1e-9);
    std::thread([] {
        Profiler::nameThread("test worker");  // kept for Tracy, nothing sent while it is off
        PROFILE("test worker scope");          // other threads reach only Tracy
    }).join();
    CHECK(!profileEntry("test worker scope"));
    // Off: these do nothing (and must not touch the Tracy client, which does not exist yet).
    Profiler::plot("test plot", 1);
    Profiler::plotBytes("test bytes", 1024);
    Profiler::message("test message");
    Profiler::threadReady();
    { PROFILE_ZONE("test zone"); }
    CHECK(!Profiler::tracyOn());
}

static void testCommandLine() {
    CommandLine args(std::vector<std::string>{"--bench", "10", "--shot", "--seed"});
    CHECK(args.has("--bench"));
    CHECK(!args.has("10x"));
    CHECK(args.value("--bench") == "10");
    CHECK(args.value("--seed", "def") == "def");  // last word: no value
    CHECK(args.value("--missing", "x") == "x");
    CHECK(args.value("--shot") == "--seed");  // a value is simply the next word
    char exe[] = "game.exe", flag[] = "--headless";
    char* argv[] = {exe, flag};
    CommandLine fromMain(2, argv);
    CHECK(fromMain.all().size() == 1 && fromMain.has("--headless"));
}

static void testFrameLoop() {
    FrameLoop loop(50);  // 0.02 s per tick
    CHECK(near(loop.step(), 0.02f));
    loop.beginFrame(0.05f);
    int ticks = 0;
    while (loop.nextTick()) ++ticks;
    CHECK(ticks == 2);
    CHECK(near(loop.alpha(), 0.5f));
    CHECK(near(loop.frameMs(), 50));
    loop.beginFrame(0.01f);  // the leftover 0.01 + 0.01 makes one more tick
    ticks = 0;
    while (loop.nextTick()) ++ticks;
    CHECK(ticks == 1);
    CHECK(near(loop.alpha(), 0));
    loop.beginFrame(10.f);  // a stall counts as maxFrame
    CHECK(near(loop.dt(), loop.maxFrame));
    ticks = 0;
    while (loop.nextTick()) ++ticks;
    CHECK(ticks == 12);
    loop.beginFrame(-1.f);
    CHECK(loop.dt() == 0);
    CHECK(near(loop.time(), 0.05f + 0.01f + 0.25f));
    loop.setTickRate(0);  // clamped to 1 tick per second
    CHECK(near(loop.step(), 1));
}

static void testFiles() {
    Files::setRoot("some\\dir\\");
    CHECK(Files::root() == "some/dir");
    CHECK(Files::fullPath("a/b.lua") == "some/dir/a/b.lua");

    // findDataRoot: walks up, and with a marker skips a data/ folder without it.
    writeFile(tempDir + "/game/data/content/items.lua", "return {}");
    writeFile(tempDir + "/game/build/data/readme.txt", "not the game data");
    stdfs::create_directories(u8path(tempDir + "/game/build/bin"));
    auto found = Files::findDataRoot(tempDir + "/game/build/bin", "content");
    CHECK(found && *found == tempDir + "/game/data");
    auto any = Files::findDataRoot(tempDir + "/game/build/bin");
    CHECK(any && *any == tempDir + "/game/build/data");
    CHECK(!Files::findDataRoot(tempDir + "/game/build/bin", "no_such_marker"));

    Files::setRoot(tempDir + "/game/data");
    writeFile(Files::fullPath("sprites/a.lua"), "x");
    writeFile(Files::fullPath("sprites/sub/b.lua"), "y");
    writeFile(Files::fullPath("sprites/c.png"), "z");
    auto lua = Files::list("sprites", ".lua");
    CHECK(lua.size() == 2 && lua[0] == "sprites/a.lua" && lua[1] == "sprites/sub/b.lua");
    CHECK(Files::read("sprites/sub/b.lua") == std::optional<std::string>("y"));
    CHECK(!Files::read("sprites/none.lua"));
    CHECK(Files::modifiedTime("sprites/a.lua") != 0);
    CHECK(Files::modifiedTime("sprites/none.lua") == 0);

    // A swapped lister (like the SDL one over APK assets): gets the full dir, its output is filtered and sorted.
    std::string askedDir;
    Files::setLister([&](const std::string& dir) {
        askedDir = dir;
        return std::vector<std::string>{"z.lua", "sub/y.lua", "x.png", ".lua"};
    });
    lua = Files::list("sprites", ".lua");
    CHECK(askedDir == tempDir + "/game/data/sprites");
    CHECK(lua.size() == 2 && lua[0] == "sprites/sub/y.lua" && lua[1] == "sprites/z.lua");
    Files::setLister({});
    CHECK(Files::list("sprites", ".lua").size() == 2 && Files::list("sprites", ".lua")[0] == "sprites/a.lua");

    // Save files are written next to the old one and then moved over it.
    std::string save = tempDir + "/збереження.dat", tmp = save + ".tmp";
    writeFile(save, "old");
    writeFile(tmp, "new");
    CHECK(Files::renameAbsolute(tmp, save));
    CHECK(!Files::existsAbsolute(tmp));
    Files::setRoot(tempDir);
    CHECK(Files::read("збереження.dat") == std::optional<std::string>("new"));
    {
        std::ofstream out(Files::osPath(save), std::ios::binary);
        out << "stream";
    }
    CHECK(Files::readAbsolute(save) == std::optional<std::string>("stream"));
    CHECK(!Files::readAbsolute(save + ".none"));
    CHECK(Files::removeAbsolute(save));
    CHECK(!Files::existsAbsolute(save));
}

static void testSettings() {
    std::string path = tempDir + "/налаштування/settings.lua";
    stdfs::create_directories(u8path(path).parent_path());
    Settings s;
    s.set("graphics.zoom", 3.0);
    s.set("graphics.shaders", true);
    s.set("player.name", std::string("Мавка \"зелена\""));
    CHECK(s.save(path, "Test Game"));
    Settings back;
    CHECK(back.load(path));
    CHECK(back.getNumber("graphics.zoom", 0) == 3);
    CHECK(back.getBool("graphics.shaders", false));
    CHECK(back.getString("player.name", "") == "Мавка \"зелена\"");
    // Strings that would break a [[long string]] or need escapes come back the same.
    for (std::string v : {"W, ]", "]], [[", "a\\b", "line\nnext", "tab\there"}) {
        s.set("odd", v);
        CHECK(s.save(path, "Test Game"));
        Settings odd;
        CHECK(odd.load(path) && odd.getString("odd", "") == v);
    }
    s.set("input.jump", std::string("Space"));
    s.set("input.move_up", std::string("W"));
    CHECK(s.keys("input.") == (std::vector<std::string>{"input.jump", "input.move_up"}));
    s.erase("input.jump");
    CHECK(s.keys("input.").size() == 1 && s.keys().size() == 5);
    CHECK(back.getNumber("missing", 7) == 7);
    CHECK(back.getBool("graphics.zoom", true));  // wrong type: the default
    CHECK(Files::read("налаштування/settings.lua").value_or("").starts_with("-- Test Game settings."));

    Settings broken;
    writeFile(path, "return { [\"a\"] = ");
    CHECK(!broken.load(path));
    CHECK(broken.getNumber("a", 1) == 1);
    // The file is data: it sees no libraries, so it cannot run anything.
    writeFile(path, "os.remove('x') return { a = 1 }");
    CHECK(!broken.load(path));
    CHECK(!Settings().load(tempDir + "/no/such/file.lua"));
}

static void testLua() {
    LuaVM vm;
    CHECK(vm.runString("x = 1 + 1"));
    CHECK(!vm.runString("error('boom')"));
    CHECK(vm.lastError().find("boom") != std::string::npos);
    CHECK(!vm.runString("this is not lua"));
    CHECK(vm.runString("t = { id = 'oak', size = 3, tags = { 'a', 'b' }, solid = true }"));
    lua_getglobal(vm.L(), "t");
    CHECK(lua::str(vm.L(), -1, "id") == "oak");
    CHECK(lua::num(vm.L(), -1, "size") == 3);
    CHECK(lua::boolean(vm.L(), -1, "solid"));
    CHECK(lua::strings(vm.L(), -1, "tags") == (std::vector<std::string>{"a", "b"}));
    CHECK(lua::str(vm.L(), -1, "missing", "def") == "def");
    lua_pop(vm.L(), 1);
}

struct Hit {
    int amount = 0;
};
struct Other {};

static void testEventBus() {
    EventBus bus;
    int total = 0, others = 0;
    {
        Subscription a = bus.subscribe<Hit>([&](const Hit& h) { total += h.amount; });
        Subscription b = bus.subscribe<Hit>([&](const Hit& h) { total += h.amount * 10; });
        Subscription o = bus.subscribe<Other>([&](const Other&) { ++others; });
        CHECK(bus.listeners<Hit>() == 2 && bus.listeners<Other>() == 1);
        bus.emit(Hit{1});
        CHECK(total == 11 && others == 0);
        b.reset();
        CHECK(!b.active() && a.active());
        bus.emit(Hit{1});
        CHECK(total == 12);
        Subscription moved = std::move(a);  // still one listener, now owned by `moved`
        CHECK(bus.listeners<Hit>() == 1 && moved.active());
        bus.emit(Other{});
        CHECK(others == 1);
    }
    CHECK(bus.listeners<Hit>() == 0 && bus.listeners<Other>() == 0);  // destroyed: unsubscribed
    bus.emit(Hit{100});
    CHECK(total == 12);

    // From inside a delivery: a listener removed by an earlier one is not called; a new one waits.
    Subscription first, second, added;
    std::string order;
    first = bus.subscribe<Hit>([&](const Hit&) {
        order += "1";
        second.reset();
        added = bus.subscribe<Hit>([&](const Hit&) { order += "+"; });
    });
    second = bus.subscribe<Hit>([&](const Hit&) { order += "2"; });
    bus.emit(Hit{});
    CHECK(order == "1");
    first.reset();
    bus.emit(Hit{});
    CHECK(order == "1+");
    added.reset();

    // post: from any thread, delivered by dispatch on the main thread.
    int posted = 0;
    Subscription p = bus.subscribe<Hit>([&](const Hit& h) {
        posted += h.amount;
        if (h.amount == 1) bus.post(Hit{1000});  // posted while dispatching: the next dispatch
    });
    std::thread worker([&] {
        for (int i = 0; i < 100; ++i) bus.post(Hit{2});
    });
    worker.join();
    bus.post(Hit{1});
    CHECK(posted == 0);
    bus.dispatch();
    CHECK(posted == 201);
    bus.dispatch();
    CHECK(posted == 1201);
    bus.dispatch();
    CHECK(posted == 1201);

    // A subscription may outlive its bus.
    Subscription late;
    {
        EventBus temp;
        late = temp.subscribe<Hit>([](const Hit&) {});
        CHECK(late.active());
    }
    CHECK(!late.active());
    late.reset();
}

static void testJobSystem() {
    {
        JobSystem jobs(3);
        CHECK(jobs.workers() == 3);
        // A group waits for exactly its own jobs.
        std::atomic<int> count{0};
        JobGroup group;
        for (int i = 0; i < 1000; ++i) jobs.submit([&] { count.fetch_add(1); }, &group);
        jobs.wait(group);
        CHECK(group.done() && count == 1000);
        CHECK(jobs.stats().done >= 1000);

        // parallelFor: every index exactly once, also for 0 and 1.
        std::vector<std::atomic<int>> seen(5000);
        jobs.parallelFor((int)seen.size(), [&](int i) { seen[i].fetch_add(1); });
        bool once = true;
        for (auto& v : seen) once &= v == 1;
        CHECK(once);
        int calls = 0;
        jobs.parallelFor(0, [&](int) { ++calls; });
        jobs.parallelFor(1, [&](int) { ++calls; });
        CHECK(calls == 1);

        // Real work on several threads.
        std::mutex m;
        std::vector<std::thread::id> threads;
        jobs.parallelFor(64, [&](int) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            std::lock_guard lock(m);
            if (std::find(threads.begin(), threads.end(), std::this_thread::get_id()) == threads.end())
                threads.push_back(std::this_thread::get_id());
        });
        CHECK(threads.size() >= 2);

        // A failing job is logged and still counts as finished.
        JobGroup failing;
        jobs.submit([] { throw std::runtime_error("boom"); }, &failing);
        jobs.wait(failing);
        CHECK(failing.done());
    }
    {
        // One worker: waiting inside a job helps instead of deadlocking.
        JobSystem jobs(1);
        std::atomic<int> inner{0};
        JobGroup outer;
        jobs.submit([&] {
            JobGroup g;
            for (int i = 0; i < 10; ++i) jobs.submit([&] { inner.fetch_add(1); }, &g);
            jobs.wait(g);
            jobs.parallelFor(10, [&](int) { inner.fetch_add(1); });
        }, &outer);
        jobs.wait(outer);
        CHECK(inner == 20);
    }
    {
        // The destructor finishes every queued job.
        std::atomic<int> count{0};
        {
            JobSystem jobs(1);
            for (int i = 0; i < 50; ++i) jobs.submit([&] {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                count.fetch_add(1);
            });
        }
        CHECK(count == 50);
    }
    {
        // FileWatcher checks on the job system; callbacks run in poll().
        JobSystem jobs(1);
        Files::setRoot(tempDir + "/watch");
        writeFile(Files::fullPath("a.lua"), "1");
        FileWatcher watcher(jobs);
        watcher.interval = std::chrono::milliseconds(0);
        std::vector<std::string> got;
        watcher.watch("test", {"a.lua"}, [&](const std::vector<std::string>& changed) { got = changed; });
        auto t = stdfs::last_write_time(u8path(Files::fullPath("a.lua")));
        stdfs::last_write_time(u8path(Files::fullPath("a.lua")), t + std::chrono::seconds(5));
        for (int i = 0; i < 400 && got.empty(); ++i) {
            watcher.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(got.size() == 1 && got[0] == "a.lua");
        got.clear();
        for (int i = 0; i < 10; ++i) watcher.poll();
        CHECK(got.empty());  // no second report for the same change
    }
}

static SDL_Event keyDown(SDL_Scancode sc) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.scancode = sc;
    return e;
}

static void testInput() {
    Files::setRoot(tempDir + "/input");
    writeFile(Files::fullPath("config/input.lua"), R"lua(
bind("jump", "Space")
bind("move_up", "W", "Up")
bind("primary", "MouseLeft")
bind("slot_next", "WheelDown")
bind("broken", "NoSuchKey", "F5")
global("console")
bind("console", "`")
)lua");
    Input input;
    CHECK(input.loadBindings());
    CHECK(input.describe("move_up") == "W / Up");
    CHECK(input.describe("broken") == "F5");  // the unknown key is skipped
    CHECK(input.describe("console") == "~");
    CHECK(input.describe("nothing") == "?");
    CHECK(input.bindingNames().size() == 6);

    input.beginFrame();
    input.handleEvent(keyDown(SDL_SCANCODE_UP));
    CHECK(input.pressed("move_up"));
    CHECK(!input.pressed("jump"));
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = -1;
    input.handleEvent(wheel);
    CHECK(input.pressed("slot_next"));
    SDL_Event click{};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT;
    input.handleEvent(click);
    CHECK(input.pressed("primary") && input.mouseClicked && input.anyPressed);
    CHECK(input.matches("primary", click));
    CHECK(input.matches("jump", keyDown(SDL_SCANCODE_SPACE)));
    CHECK(!input.matches("jump", keyDown(SDL_SCANCODE_W)));
    // Every press is also an ActionPressed event, once per frame and action.
    EventBus bus;
    std::vector<std::string> heard;
    Subscription sub = bus.subscribe<ActionPressed>([&](const ActionPressed& e) { heard.push_back(e.action); });
    input.setEvents(&bus);
    input.handleEvent(keyDown(SDL_SCANCODE_W));  // move_up was already pressed this frame
    input.handleEvent(keyDown(SDL_SCANCODE_SPACE));
    input.handleEvent(keyDown(SDL_SCANCODE_SPACE));
    CHECK(heard == std::vector<std::string>{"jump"});
    input.beginFrame();  // a new frame forgets the presses
    CHECK(!input.pressed("move_up") && !input.mouseClicked && !input.anyPressed);
    input.handleEvent(keyDown(SDL_SCANCODE_W));
    CHECK(heard.size() == 2 && heard[1] == "move_up");
    input.setEvents(nullptr);
    input.beginFrame();

    // A dev tools window has the keyboard: only global actions fire.
    input.setCaptured(true, false);
    input.handleEvent(keyDown(SDL_SCANCODE_SPACE));
    input.handleEvent(keyDown(SDL_SCANCODE_GRAVE));
    CHECK(!input.pressed("jump"));
    CHECK(input.pressed("console"));
    SDL_Event repeat = keyDown(SDL_SCANCODE_SPACE);
    repeat.key.repeat = true;
    input.setCaptured(false, false);
    input.handleEvent(repeat);  // held keys repeat, but that is not a new press
    CHECK(!input.pressed("jump") && !input.anyPressed);
    input.handleEvent(keyDown(SDL_SCANCODE_F7));  // any key counts, bound or not
    CHECK(input.anyPressed);

    // A broken file keeps the old bindings.
    writeFile(Files::fullPath("config/input.lua"), "bind(");
    CHECK(!input.loadBindings());
    CHECK(input.describe("jump") == "Space");
}

static SDL_Event padButton(SDL_GamepadButton button, bool down, SDL_JoystickID pad = 1) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    e.gbutton.which = pad;
    e.gbutton.button = (Uint8)button;
    return e;
}

static SDL_Event padAxis(SDL_GamepadAxis axis, float value, SDL_JoystickID pad = 1) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e.gaxis.which = pad;
    e.gaxis.axis = (Uint8)axis;
    e.gaxis.value = (Sint16)(value * 32767);
    return e;
}

static SDL_Event finger(SDL_EventType type, SDL_FingerID id, float x, float y) {
    SDL_Event e{};
    e.type = type;
    e.tfinger.fingerID = id;
    e.tfinger.x = x, e.tfinger.y = y;
    return e;
}

// Input 2.0: contexts, gamepads, touches, key changes kept in the settings.
static void testInput2() {
    Files::setRoot(tempDir + "/input2");
    writeFile(Files::fullPath("config/input.lua"), R"lua(
bind("close", "Escape", "PadB")              label("close", "Назад")
context("menu")
bind("menu_up", "W", "Up", "PadUp", "LStickUp")
bind("menu_select", "Return", "PadA")
context("game")
bind("move_up", "W", "PadUp", "LStickUp")
bind("move_right", "D", "LStickRight")
bind("jump", "Space", "PadA")                label("jump", "Стрибок")
bind("shoot", "PadRT", "Touch")
context("editor", "game")
bind("undo", "Z")
context()
bind("console", "`")
)lua");
    Input input;
    CHECK(input.loadBindings());
    CHECK(input.actions().size() == 9);
    CHECK(input.actions()[0].name == "close" && input.actions()[0].label == "Назад" && input.actions()[0].context.empty());
    CHECK(input.action("move_up")->label == "move_up");  // no label: the name
    CHECK(input.action("undo")->context == "editor" && input.action("console")->context.empty());
    CHECK(input.describe("move_up") == "W");  // the keyboard counts as used last (nothing yet)
    CHECK(input.describe("move_up", Input::Device::Gamepad) == "PadUp / LStickUp");
    CHECK(input.describe("shoot") == "PadRT");  // no keyboard key: the gamepad's
    CHECK(Input::deviceOf("PadA") == Input::Device::Gamepad && Input::deviceOf("Touch") == Input::Device::Touch &&
          Input::deviceOf("MouseLeft") == Input::Device::KeyboardMouse);
    CHECK(Input::validKey("LStickDown") && Input::validKey(",") && !Input::validKey("PadZ"));

    // Contexts: W is menu_up in the menu and move_up in the game.
    EventBus bus;
    std::vector<std::string> heard;
    Subscription sub = bus.subscribe<ActionPressed>([&](const ActionPressed& e) { heard.push_back(e.action); });
    input.setEvents(&bus);
    input.setContext("menu");
    input.beginFrame();
    input.handleEvent(keyDown(SDL_SCANCODE_W));
    input.handleEvent(keyDown(SDL_SCANCODE_ESCAPE));
    CHECK(input.pressed("menu_up") && !input.pressed("move_up") && input.pressed("close"));
    CHECK((heard == std::vector<std::string>{"menu_up", "close"}));
    CHECK(input.active("menu_select") && !input.active("jump") && !input.active("nothing"));
    input.setContext("editor");  // its parent "game" works too
    CHECK(input.active("undo") && input.active("jump") && input.active("close") && !input.active("menu_up"));
    CHECK(input.pressed("move_up") && !input.pressed("menu_up"));  // the same press, read in the new context
    input.setContext("game");
    CHECK(!input.active("undo"));
    heard.clear();

    // Gamepad: buttons, the stick with its dead zone, presses past half way.
    input.beginFrame();
    input.handleEvent(padButton(SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(input.pressed("jump") && input.down("jump") && input.value("jump") == 1.f);
    CHECK(input.lastDevice() == Input::Device::Gamepad && input.describe("move_up") == "PadUp / LStickUp");
    CHECK((heard == std::vector<std::string>{"jump"}));  // menu_select (also PadA) is not active
    input.handleEvent(padButton(SDL_GAMEPAD_BUTTON_SOUTH, false));
    CHECK(!input.down("jump"));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTX, 0.2f));  // inside the dead zone
    CHECK(input.value("move_right") == 0.f && !input.pressed("move_right"));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTX, 0.7f));  // (0.7 - 0.25) / 0.75
    CHECK(std::abs(input.value("move_right") - 0.6f) < 0.01f && input.down("move_right") && input.pressed("move_right"));
    input.beginFrame();
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTX, 1.f));  // further on: no new press
    CHECK(input.value("move_right") == 1.f && !input.pressed("move_right"));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTX, -1.f));
    CHECK(input.value("move_right") == 0.f && !input.down("move_right"));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTY, -0.9f));
    CHECK(input.pressed("move_up") && input.value("move_up") > 0.8f);
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.9f, 2));  // a second pad
    CHECK(input.pressed("shoot") && input.down("shoot"));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTY, 0.f));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_LEFTX, 0.f));
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.f, 2));
    CHECK(!input.down("move_up") && !input.down("shoot"));

    // Touches: a finger is the "Touch" key while it is down; an ended one is gone next frame.
    input.beginFrame();
    input.handleEvent(finger(SDL_EVENT_FINGER_DOWN, 7, 0.25f, 0.5f));
    CHECK(input.pressed("shoot") && input.down("shoot") && input.lastDevice() == Input::Device::Touch);
    CHECK(input.touches().size() == 1 && input.touches()[0].began && input.touches()[0].norm.x == 0.25f);
    input.mapTouches([](Vec2 n) { return Vec2{n.x * 100, n.y * 100}; });
    CHECK(input.touches()[0].pos.x == 25.f && input.touches()[0].pos.y == 50.f);
    input.beginFrame();
    input.handleEvent(finger(SDL_EVENT_FINGER_MOTION, 7, 0.5f, 0.5f));
    CHECK(!input.touches()[0].began && input.touches()[0].norm.x == 0.5f);
    input.handleEvent(finger(SDL_EVENT_FINGER_UP, 7, 0.5f, 0.6f));
    CHECK(input.touches()[0].ended && !input.down("shoot"));
    input.beginFrame();
    CHECK(input.touches().empty());

    // Changing keys: the next key goes to the chosen slot and leaves actions it could clash with.
    std::vector<std::string> changed;
    Subscription sub2 = bus.subscribe<BindingsChanged>([&](const BindingsChanged& e) { changed.push_back(e.action); });
    input.capture("jump", Input::Device::KeyboardMouse, 0);
    CHECK(input.capturing() && input.capturing("jump") && !input.capturing("undo"));
    input.handleEvent(padButton(SDL_GAMEPAD_BUTTON_NORTH, true));  // not the device asked for
    CHECK(input.capturing());
    input.handleEvent(keyDown(SDL_SCANCODE_D));  // move_right had D: it loses it; menu_* never clash with jump
    CHECK(!input.capturing() && !input.pressed("move_right") && !input.pressed("jump"));
    CHECK((input.action("jump")->keys == std::vector<std::string>{"D", "PadA"}));
    CHECK((input.action("move_right")->keys == std::vector<std::string>{"LStickRight"}));
    CHECK(input.action("jump")->changed() && input.action("move_right")->changed());
    CHECK((changed == std::vector<std::string>{"move_right", "jump"}));
    input.capture("jump", Input::Device::KeyboardMouse, 5);  // past the end: one more key
    input.handleEvent(keyDown(SDL_SCANCODE_COMMA));
    CHECK((input.action("jump")->keys == std::vector<std::string>{"D", "PadA", ","}));
    input.capture("jump", Input::Device::Gamepad, 0);
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1.f));  // shoot (same context) loses PadRT
    input.handleEvent(padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.f));
    CHECK((input.action("jump")->keys == std::vector<std::string>{"D", "PadRT", ","}));
    CHECK((input.action("shoot")->keys == std::vector<std::string>{"Touch"}));
    input.capture("undo", Input::Device::KeyboardMouse, 0);
    input.handleEvent(keyDown(SDL_SCANCODE_W));  // the editor clashes with its parent: move_up loses W, menu_up keeps it
    CHECK(input.keys("move_up", Input::Device::KeyboardMouse).empty() && input.action("menu_up")->keys[0] == "W");
    CHECK(input.clashes("menu_select", "PadA").empty());
    CHECK((input.clashes("close", "W") == std::vector<std::string>{"menu_up", "undo"}));
    input.capture("undo", Input::Device::KeyboardMouse, 0);
    input.handleEvent(keyDown(SDL_SCANCODE_ESCAPE));  // cancels
    CHECK(!input.capturing() && input.action("undo")->keys[0] == "W" && !input.pressed("close"));
    input.capture("undo", Input::Device::KeyboardMouse, 0);
    input.handleEvent(keyDown(SDL_SCANCODE_BACKSPACE));  // removes that key
    CHECK(!input.capturing() && input.action("undo")->keys.empty() && input.describe("undo") == "?");
    input.capture("move_up", Input::Device::KeyboardMouse, 0);
    SDL_Event click{};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_RIGHT;
    input.handleEvent(click);
    CHECK((input.keys("move_up", Input::Device::KeyboardMouse) == std::vector<std::string>{"MouseRight"}) && !input.mouseClicked);
    CHECK(!input.setKeys("jump", {"NoSuchKey"}) && !input.setKeys("nothing", {}));
    input.removeKey("jump", Input::Device::KeyboardMouse, 1);
    CHECK((input.action("jump")->keys == std::vector<std::string>{"D", "PadRT"}));

    // The changes go to the settings and come back in a new run, on top of the bindings file.
    Settings settings;
    settings.set("input.gone", std::string("F1"));  // an action the file no longer has: left alone
    input.saveSettings(settings);
    CHECK(settings.getString("input.jump", "") == "D, PadRT");
    CHECK(settings.getString("input.undo", "?") == "");
    CHECK(settings.keys("input.").size() == 6);  // gone, jump, move_right, move_up, shoot, undo
    CHECK(settings.getString("input.close", "-") == "-");  // unchanged actions are not written
    settings.set("input.close", std::string(",, Escape"));
    Input next;
    next.loadSettings(settings);
    CHECK(next.loadBindings());
    CHECK((next.action("close")->keys == std::vector<std::string>{",", "Escape"}));
    CHECK((next.action("jump")->keys == std::vector<std::string>{"D", "PadRT"}) && next.action("undo")->keys.empty());
    CHECK((next.action("jump")->defaults == std::vector<std::string>{"Space", "PadA"}));
    next.beginFrame();
    next.setContext("game");
    next.handleEvent(keyDown(SDL_SCANCODE_D));
    CHECK(next.pressed("jump") && !next.pressed("move_right"));
    CHECK(next.loadBindings() && next.action("jump")->keys[0] == "D");  // hot reload keeps the player's keys
    next.resetKeys("jump");
    CHECK(!next.action("jump")->changed());
    next.resetAll();
    next.saveSettings(settings);
    CHECK((settings.keys("input.") == std::vector<std::string>{"input.gone"}));
}

static void testAtlasPacker() {
    // Tallest first, rows left to right, a padded cell per image.
    std::vector<Vec2i> sizes{{10, 10}, {30, 40}, {20, 20}, {98, 9}};
    AtlasLayout a = packAtlas(sizes, 100, 1);
    CHECK(a.pages.size() == 1);
    CHECK(a.places[1].x == 0 && a.places[1].y == 0);   // 32x42, tallest
    CHECK(a.places[2].x == 32 && a.places[2].y == 0);  // 22x22 next to it
    CHECK(a.places[0].x == 54 && a.places[0].y == 0);  // 12x12
    CHECK(a.places[3].x == 0 && a.places[3].y == 42);  // 100 wide: a new row under the tallest
    CHECK(a.pages[0].used == 53);

    // Oversized images get a page of their own; nothing ever overlaps or leaves its page.
    std::vector<Vec2i> many;
    for (int i = 0; i < 200; ++i) many.push_back({1 + (i * 37) % 60, 1 + (i * 53) % 70});
    many.push_back({300, 20});
    AtlasLayout b = packAtlas(many, 256, 1);
    int own = 0;
    for (const AtlasLayout::Page& p : b.pages) own += !p.shared;
    CHECK(own == 1);
    const AtlasLayout::Place& big = b.places.back();
    CHECK(!b.pages[big.page].shared && b.pages[big.page].w == 302 && b.pages[big.page].h == 22);
    bool inside = true, overlap = false;
    for (size_t i = 0; i < many.size(); ++i) {
        const auto& p = b.places[i];
        const auto& page = b.pages[p.page];
        int w = many[i].x + 2, h = many[i].y + 2;
        if (p.x < 0 || p.y < 0 || p.x + w > page.w || p.y + h > page.h || p.y + h > page.used) inside = false;
        for (size_t j = 0; j < i; ++j) {
            const auto& q = b.places[j];
            int qw = many[j].x + 2, qh = many[j].y + 2;
            if (q.page == p.page && p.x < q.x + qw && q.x < p.x + w && p.y < q.y + qh && q.y < p.y + h) overlap = true;
        }
    }
    CHECK(inside);
    CHECK(!overlap);
    CHECK(b.pages.size() > 2);
    CHECK(packAtlas({}, 256, 1).pages.empty());
}

// Records what the stack does with its scenes.
static std::vector<std::string> trace;
struct TestScene : Scene {
    std::string id;
    bool isOverlay, pauses;
    TestScene(std::string id, bool overlay = false, bool pauses = true) : id(std::move(id)), isOverlay(overlay), pauses(pauses) {}
    const char* name() const override { return id.c_str(); }
    void onEnter() override { trace.push_back(id + ".enter"); }
    void onExit() override { trace.push_back(id + ".exit"); }
    void onCovered() override { trace.push_back(id + ".covered"); }
    void onUncovered() override { trace.push_back(id + ".uncovered"); }
    void update(float) override { trace.push_back(id + ".update"); }
    void render() override { trace.push_back(id + ".render"); }
    bool overlay() const override { return isOverlay; }
    bool pausesBelow() const override { return pauses; }
};

static std::string takeTrace() {
    std::string s;
    for (auto& t : trace) s += (s.empty() ? "" : " ") + t;
    trace.clear();
    return s;
}

static void testSceneStack() {
    SceneStack stack;
    stack.push<TestScene>("play");
    CHECK(stack.empty());  // changes wait for applyPending
    stack.applyPending();
    CHECK(takeTrace() == "play.enter");
    CHECK(stack.top()->onTop());

    stack.push<TestScene>("pause", true, true);
    stack.applyPending();
    CHECK(takeTrace() == "play.covered pause.enter");
    CHECK(!stack.find<TestScene>()->onTop());
    stack.update(0);
    stack.render();
    CHECK(takeTrace() == "pause.update play.render pause.render");  // paused below, drawn below

    stack.push<TestScene>("menu", true, false);  // an overlay that lets the scenes below run
    stack.applyPending();
    takeTrace();
    stack.update(0);
    CHECK(takeTrace() == "menu.update pause.update");

    stack.replace(std::make_unique<TestScene>("settings"));  // opaque: hides everything below
    stack.applyPending();
    CHECK(takeTrace() == "menu.exit settings.enter");
    stack.render();
    CHECK(takeTrace() == "settings.render");

    stack.pop();
    stack.pop();
    stack.applyPending();
    CHECK(takeTrace() == "settings.exit pause.uncovered pause.exit play.uncovered");

    stack.clear();
    stack.push<TestScene>("title");
    stack.applyPending();
    CHECK(takeTrace() == "play.exit title.enter");
    stack.pop();
    stack.pop();  // popping an empty stack does nothing
    stack.applyPending();
    CHECK(takeTrace() == "title.exit");
    CHECK(stack.empty());

    stack.push<TestScene>("a");
    stack.push<TestScene>("b");
    stack.applyPending();
    takeTrace();
    stack.shutdown();
    CHECK(takeTrace() == "b.exit a.exit");
}

static void testRenderPipeline() {
    RenderPipeline passes;
    auto pass = [&](const char* name) { return [name] { trace.push_back(name); }; };
    passes.add("world", Layer::World, pass("world"));
    passes.add("ui", Layer::Ui, pass("ui"));
    passes.add("lights", Layer::LightMap, pass("lights"));
    passes.add("hud", Layer::Ui, pass("hud"));
    CHECK(passes.addBefore("world", "sky", pass("sky")));  // takes the layer of "world"
    CHECK(passes.addAfter("world", "fx", pass("fx")));
    CHECK(!passes.addAfter("missing", "x", pass("x")));
    CHECK(!passes.has(Layer::Debug));
    for (Layer l : LAYERS) passes.draw(l);
    CHECK(takeTrace() == "sky world fx lights ui hud");
    CHECK(passes.names(Layer::World) == std::vector<std::string>({"sky", "world", "fx"}));

    CHECK(passes.setEnabled("ui", false));
    CHECK(!passes.setEnabled("missing", false));
    passes.add("fx", Layer::Ui, pass("fx2"));  // same name: replaced in its place, now in another layer
    passes.draw(Layer::World);
    passes.draw(Layer::Ui);
    CHECK(takeTrace() == "sky world fx2 hud");
    CHECK(passes.addBefore("sky", "hud", pass("hud2")));  // an existing name moves to the new place
    passes.draw(Layer::World);
    passes.draw(Layer::Ui);
    CHECK(takeTrace() == "hud2 sky world fx2");
    CHECK(passes.find("hud")->layer == Layer::World);

    CHECK(passes.remove("sky"));
    CHECK(!passes.remove("sky"));
    CHECK(passes.find("sky") == nullptr);
    // No changes while drawing: they are refused and the pass list stays as it was.
    passes.add("edit", Layer::World, [&] {
        passes.add("late", Layer::World, pass("late"));
        CHECK(!passes.remove("world"));
        trace.push_back("edit");
    });
    passes.draw(Layer::World);
    CHECK(takeTrace() == "hud2 world edit");
    CHECK(passes.find("late") == nullptr);
    CHECK(passes.has(Layer::World) && passes.has(Layer::Ui) && !passes.has(Layer::Debug));
    CHECK(std::string(layerName(Layer::LightMap)) == "light map");
}

// Without a renderer: textures are empty handles (size 0, so texture coordinates come out in pixels).
static void testResourceTable() {
    struct Res {
        int value = -1;  // -1: the fallback
    };
    ResourceTable<Res> t(Res{-1});
    CHECK(t.size() == 0 && t.slots() == 0);
    CHECK(!t.find("a"));
    CHECK(t.get(Handle<Res>{}).value == -1);  // an invalid handle gives the fallback
    CHECK(t.id(Handle<Res>{}).empty());

    // A handle taken before the resource exists starts working when it is defined.
    Handle<Res> early = t.handle("b");
    CHECK(early.valid() && !t.loaded(early) && t.get(early).value == -1);
    CHECK(t.size() == 0 && t.slots() == 1);
    CHECK(t.handle("b") == early);
    Handle<Res> a = t.set("a", {1});
    CHECK(t.find("a") == a && t.loaded(a) && t.get(a).value == 1);
    const Res* pa = &t.get(a);
    uint64_t v0 = t.version(), va = t.version(a);

    // A whole reload: "b" is defined now, "a" goes away; slots and references stay.
    std::map<std::string, Res, std::less<>> next;
    next["b"] = {2};
    next["c"] = {3};
    for (int i = 0; i < 100; ++i) next["x" + std::to_string(i)] = {100 + i};  // the deque grows
    t.assign(std::move(next));
    CHECK(t.loaded(early) && t.get(early).value == 2);
    CHECK(!t.loaded(a) && t.get(a).value == -1 && &t.get(a) == pa);  // same object, now the fallback
    CHECK(t.find("a") == a);  // the slot of a removed resource stays (handles keep working)
    CHECK(t.size() == 102 && t.slots() == 103);
    CHECK(t.version() > v0 && t.version(a) > va);
    CHECK(t.id(early) == "b");

    // forEach: loaded only, in id order.
    std::vector<std::string> ids;
    t.forEach([&](const std::string& id, const Res&) { ids.push_back(id); });
    CHECK(ids.size() == 102 && ids[0] == "b" && ids[1] == "c" && ids[2] == "x0");
    CHECK(std::is_sorted(ids.begin(), ids.end()));
    t.forEach([](const std::string&, Res& r) { r.value += 1000; });
    CHECK(t.get(early).value == 1002);

    // unset and set again: the version moves every time, the slot does not.
    uint64_t vb = t.version(early);
    t.unset(early);
    CHECK(!t.loaded(early) && t.version(early) > vb);
    uint64_t same = t.version();
    t.unset(early);  // already unloaded: nothing changes
    CHECK(t.version() == same);
    CHECK(t.set("b", {7}) == early && t.get(early).value == 7);

    // A new fallback reaches every unloaded slot.
    t.setFallback(Res{-5});
    CHECK(t.get(a).value == -5 && t.get(early).value == 7 && t.get(Handle<Res>{}).value == -5);

    t.clear();
    CHECK(t.slots() == 0 && !t.find("b"));
}

// px::Texture counts what is alive, for the memory report (a software renderer: no window needed).
static void testTextureCounters() {
    SDL_Surface* surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    CHECK(r);
    if (!r) return;
    int count0 = Texture::liveCount();
    size_t bytes0 = Texture::liveBytes();
    {
        std::vector<uint8_t> px(8 * 4 * 4, 255);
        Texture a = Texture::create(r, 8, 4, px.data());
        Texture b = Texture::createTarget(r, 16, 16);
        CHECK(a && b && a.bytes() == 8 * 4 * 4);
        CHECK(Texture::liveCount() == count0 + 2 && Texture::liveBytes() == bytes0 + 8 * 4 * 4 + 16 * 16 * 4);
        Texture moved = std::move(a);  // a move does not count twice
        CHECK(Texture::liveCount() == count0 + 2 && !a && moved);
        b.reset();
        CHECK(Texture::liveCount() == count0 + 1 && Texture::liveBytes() == bytes0 + 8 * 4 * 4);
        Texture failed = Texture::create(nullptr, 4, 4, nullptr);  // no renderer: nothing made, nothing counted
        CHECK(!failed && Texture::liveCount() == count0 + 1);
    }
    CHECK(Texture::liveCount() == count0 && Texture::liveBytes() == bytes0);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(surface);
}

static void testSpriteBatch() {
    Texture pageA, pageB;
    Sprite tree;
    tree.texture = &pageA;
    tree.x = 100, tree.y = 4, tree.w = 10, tree.h = 8, tree.frames = 2, tree.footX = 3, tree.footY = 7;
    Sprite rock = tree;
    rock.texture = &pageB;

    SpriteBatch batch;
    batch.begin(Rect{0, 0, 100, 100});
    CHECK(batch.sprite(tree, 1, 50.4f, 50.6f, 2));  // rounded like Graphics::sprite: (47, 44)
    CHECK(batch.sprite(rock, 0, 20, 20, 1));
    CHECK(batch.sprite(tree, 0, 30, 30, 1, {255, 0, 0, 255}, 51, true));  // same depth as rock, added later
    CHECK(!batch.sprite(tree, 0, -50, -50, 0));                           // far outside
    CHECK(!batch.sprite(tree, 0, -7, 50, 0));                             // right edge exactly at x = 0: outside
    CHECK(batch.sprite(tree, 0, -6, 50, 5, WHITE, 255));                  // one column inside
    CHECK(batch.size() == 4 && batch.stats().sprites == 4 && batch.stats().culled == 2);

    batch.prepare();
    // Depth 1: rock, then the flipped tree (submission order); depth 2: tree; depth 5: the edge tree.
    const auto& runs = batch.runs();
    CHECK(runs.size() == 2);
    CHECK(runs.size() == 2 && runs[0].texture == &pageB && runs[0].first == 0 && runs[0].count == 1);
    CHECK(runs.size() == 2 && runs[1].texture == &pageA && runs[1].first == 1 && runs[1].count == 3);
    const auto& v = batch.vertices();
    CHECK(v.size() == 16);
    if (v.size() == 16) {
        CHECK(v[0].pos.x == 17 && v[0].pos.y == 13 && v[2].pos.x == 27 && v[2].pos.y == 21);  // rock
        // Flipped: the foot is counted from the right edge (w - 1 - footX = 6), u runs backwards.
        CHECK(v[4].pos.x == 24 && v[4].pos.y == 23);
        CHECK(v[4].uv.x == 110 && v[5].uv.x == 100 && v[4].uv.y == 4 && v[6].uv.y == 12);
        CHECK(v[4].r == 1 && v[4].g == 0 && near(v[4].a, 0.2f));
        CHECK(v[8].pos.x == 47 && v[8].pos.y == 44 && v[8].uv.x == 110 && v[9].uv.x == 120);  // frame 1
        CHECK(v[12].pos.x == -9 && v[13].pos.x == 1);
    }

    // Without sorting the order of submission is kept; begin() starts empty and without culling.
    batch.sortByDepth = false;
    batch.begin();
    batch.sprite(tree, 0, -500, 0, 9);
    batch.sprite(rock, 0, 0, 0, 1);
    batch.sprite(tree, 0, 0, 0, 0);
    batch.spriteIn(tree, 0, {1, 2, 30, 40}, 0, {10, 20, 30, 128});
    CHECK(batch.stats().culled == 0 && batch.size() == 4);
    batch.prepare();
    CHECK(batch.runs().size() == 3 && batch.runs()[0].texture == &pageA && batch.runs()[2].count == 2);
    CHECK(batch.vertices().size() == 16 && batch.vertices()[0].pos.x == -503);
    CHECK(batch.vertices().size() == 16 && batch.vertices()[14].pos.x == 31 && batch.vertices()[14].pos.y == 42 &&
          near(batch.vertices()[14].a, 128 / 255.f));
}

// A virtual gamepad of SDL goes the real way: GAMEPAD_ADDED opens it, its buttons and stick arrive
// as SDL events, unplugging it closes it.
static void testVirtualGamepad() {
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        std::printf("  (no gamepad subsystem, virtual gamepad skipped: %s)\n", SDL_GetError());
        return;
    }
    Files::setRoot(tempDir + "/input3");
    writeFile(Files::fullPath("config/input.lua"), "bind('jump', 'PadA') bind('right', 'LStickRight')");
    Input input;
    CHECK(input.loadBindings());
    EventBus bus;
    std::vector<bool> plugged;
    Subscription sub = bus.subscribe<GamepadChanged>([&](const GamepadChanged& e) { plugged.push_back(e.connected); });
    input.setEvents(&bus);
    auto pump = [&] {
        SDL_UpdateGamepads();
        SDL_Event e;
        while (SDL_PollEvent(&e)) input.handleEvent(e);
    };
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "px test pad";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    CHECK(id != 0);
    SDL_Joystick* stick = SDL_OpenJoystick(id);
    CHECK(stick != nullptr);
    pump();
    CHECK(input.gamepads() == 1 && plugged == std::vector<bool>{true});
    input.beginFrame();
    SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    pump();
    CHECK(input.pressed("jump") && input.down("jump") && input.pressed("right") && input.value("right") == 1.f);
    SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    pump();
    CHECK(!input.down("jump") && input.value("right") == 0.f);
    SDL_CloseJoystick(stick);
    SDL_DetachVirtualJoystick(id);
    pump();
    CHECK(input.gamepads() == 0 && plugged.size() == 2 && !plugged[1]);
    input.shutdown();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

// The engine's Lua API (script/engine_api) on an Engine that was never started: no window, renderer or
// audio device, so it also checks that parts which are off answer quietly.
static void testEngineApi() {
    Files::setRoot(tempDir + "/api");
    writeFile(Files::fullPath("config/input.lua"), R"lua(
bind("jump", "Space")
bind("left", "A")
context("menu")
bind("ok", "Return")
)lua");
    Engine engine{AppConfig{}};
    engine.input.setBindingsFile("config/input.lua");
    CHECK(engine.input.loadBindings());
    LuaVM vm;
    installEngineApi(vm, engine);

    logLines.clear();
    CHECK(vm.runString("log.info('coins', 3, true, nil)"));
    CHECK(!logLines.empty() && logLines.back() == "coins  3  true  nil");
    CHECK(vm.runString("log.warn('w') log.error('e')") && logLines.size() == 3);

    engine.input.beginFrame();
    engine.input.handleEvent(keyDown(SDL_SCANCODE_SPACE));
    // down() and value() of keys read SDL's keyboard state, which synthetic events don't change.
    CHECK(vm.runString("assert(input.pressed('jump') and not input.pressed('left'))"));
    CHECK(vm.runString("assert(not input.down('left') and input.value('left') == 0 and not input.pressed('nothing'))"));
    CHECK(vm.runString("assert(input.describe('jump') == 'Space')"));
    CHECK(vm.runString("local a = input.actions() assert(#a == 3 and a[1] == 'jump' and a[3] == 'ok')"));
    CHECK(vm.runString("input.set_context('menu') assert(input.context() == 'menu')"));
    CHECK(engine.input.context() == "menu");
    CHECK(vm.runString("local x, y, inside = input.mouse() assert(type(x) == 'number' and inside == false)"));
    CHECK(vm.runString("assert(#input.touches() == 0)"));
    CHECK(!vm.runString("input.down(nil)"));  // a wrong argument is a Lua error with a message
    CHECK(vm.lastError().find("bad argument") != std::string::npos || vm.lastError().find("expected") != std::string::npos);
    CHECK(vm.runString("assert(input.pressed('jump'))"));  // and the state is fine after it

    CHECK(vm.runString("settings.set('game.name', 'Слиз') settings.set('game.coins', 7) settings.set('game.sound', false)"));
    CHECK(engine.settings.getString("game.name", "") == "Слиз" && engine.settings.getNumber("game.coins", 0) == 7 &&
          !engine.settings.getBool("game.sound", true));
    CHECK(vm.runString("assert(settings.get('game.coins') == 7 and settings.get('game.sound') == false)"));
    CHECK(vm.runString("assert(settings.get('game.name') == 'Слиз' and settings.get('no', 5) == 5 and settings.get('no') == nil)"));
    CHECK(vm.runString("local k = settings.keys('game.') assert(#k == 3 and k[1] == 'game.coins' and #settings.keys() == 3)"));
    CHECK(vm.runString("settings.erase('game.sound') assert(settings.get('game.sound') == nil)"));
    CHECK(!vm.runString("settings.set('game.bad', {})"));
    CHECK(vm.lastError().find("boolean, number or string") != std::string::npos);

    CHECK(vm.runString("audio.play('coin') audio.play('coin', 0.5, -3) audio.music('theme') audio.stop_music()"));
    CHECK(vm.runString("assert(#audio.sounds() == 0)"));
    CHECK(vm.runString("audio.set_volume('music', 2) assert(audio.volume('music') == 1 and audio.volume('no') == nil)"));
    CHECK(engine.audio.musicVolume == 1.f);
    CHECK(vm.runString("audio.set_volume('sfx', 0.25)") && engine.audio.sfxVolume == 0.25f);
    CHECK(!vm.runString("audio.set_volume('loud', 1)"));
    CHECK(vm.lastError().find("unknown volume 'loud'") != std::string::npos);

    CHECK(vm.runString("assert(#assets.sprites() == 0 and not assets.has('coin') and assets.sprite('coin') == nil)"));
    CHECK(vm.runString("assert(gfx.text_width('abc') == 0 and gfx.text_width('abc', 'title', 2) == 0)"));
    CHECK(vm.runString("assert(#gfx.fonts() == 0 and #gfx.effects() == 0)"));
    CHECK(!vm.runString("gfx.set_effect('post', false)"));

    // The post chain (no renderer: the effects are only listed, never compiled). Adding an existing name
    // changes that effect in place: the same object, place, params and `enabled`, a new shader.
    Renderer& r = engine.renderer;
    PostEffect* post = &r.addPostEffect({"post", "shaders/post.frag", true});
    r.addPostEffect({"invert", "shaders/invert.frag"});
    CHECK(vm.runString("gfx.set_effect('post', false)") && !post->enabled);
    CHECK(vm.runString("local e = gfx.effects() assert(#e == 2 and e[1].name == 'post' and not e[1].enabled and e[2].enabled)"));
    CHECK(vm.runString("assert(not gfx.effects()[1].ready)"));
    post->setParams(42);
    PostEffect* again = &r.addPostEffect({"post", "shaders/post2.frag", false});
    CHECK(again == post && r.postEffects()[0].get() == post && r.postEffects()[1]->name() == "invert");
    CHECK(!post->enabled && post->desc().shader == "shaders/post2.frag" && !post->desc().lightMap);
    CHECK(r.removePostEffect("invert") && r.postEffects().size() == 1 && r.postEffect("post") == post);
    CHECK(vm.runString("local w, h, z = engine.view() assert(engine.time() == 0 and type(z) == 'number')"));

    // The console: an expression prints its values, a statement just runs, an error is logged.
    logLines.clear();
    CHECK(vm.runConsole("1 + 2, 'x'") && !logLines.empty() && logLines.back() == "3  x");
    CHECK(vm.runConsole("y = 5") && logLines.size() == 1);
    CHECK(vm.runConsole("y") && logLines.back() == "5");
    CHECK(vm.runConsole("settings.get('game.coins')") && logLines.back() == "7.0");
    CHECK(!vm.runConsole("nope()"));
    CHECK(lua_gettop(vm.L()) == 0);  // nothing left on the stack
}

int main(int argc, char** argv) {
    bool verbose = argc > 1 && std::string(argv[1]) == "-v";
    Log::setSink([verbose](LogLevel, const std::string& text) {
        logLines.push_back(text);
        if (verbose) std::printf("  log: %s\n", text.c_str());
    });
    std::error_code ec;
    tempDir = u8str(stdfs::temp_directory_path(ec) / u8"px_engine_test_тест");
    stdfs::remove_all(u8path(tempDir), ec);
    stdfs::create_directories(u8path(tempDir), ec);

    testMath();
    testCommandLine();
    testFrameLoop();
    testProfiler();
    testFiles();
    testSettings();
    testLua();
    testEventBus();
    testJobSystem();
    testInput();
    testInput2();
    testVirtualGamepad();
    testAtlasPacker();
    testSceneStack();
    testRenderPipeline();
    testSpriteBatch();
    testResourceTable();
    testTextureCounters();
    testEngineApi();

    stdfs::remove_all(u8path(tempDir), ec);
    if (failures) {
        std::printf("engine_test: %d check(s) FAILED\n", failures);
        return 1;
    }
    std::printf("engine_test: all checks passed\n");
    return 0;
}
