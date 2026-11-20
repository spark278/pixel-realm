# Pixel Realm engine: handover notes

Read this first in every chat that touches `engine/`. It says what the engine is, how to work on it,
how to check a change, what went wrong before, and what is still open.
- How the engine works (API, frame life cycle, subsystems, scenes, rendering…): **`engine/README.md`**.
  Every class is documented in its own header.
- Game notes are split by topic in this folder (`memory_chat_next/`, start with `README.md`). The full Ukrainian log of steps 1–17 is in
  `backup/next_chat_engine_uk/NEXT_CHAT_ENGINE.md` (detailed check results per step, if ever needed).
- The user speaks Ukrainian: reply in Ukrainian. Code, comments and this file are English; the user-facing
  docs (`README.md`, `engine/README.md`) are Ukrainian.

## Goal
A fast, modular engine fully separated from the game: `engine/` knows nothing about `sim/` or `client/`,
is easy to maintain and extend, and runs the game. The smallest game on it, `examples/hello/`, proves the
separation and is the quick check after every engine change.

## How we work
- **One plan item per chat.** After it: build, run the tests, take screenshots, compare with the
  previous build, then add a short entry to the "Log" below and tick the item ✅.
- **Library first, own code only as glue.** Before a step, look for a proven library (licence, Android/iOS
  support, builds with CMake) and vendor it into `third_party/`. Write from scratch only when nothing fits or it
  is a few lines, and say why in the log. (Done so far: SDL3, Lua 5.4, sol2, Dear ImGui, stb, Tracy, glslang.)
- **The project is not in git.** Before a step, copy every file you will change to `backup/engine_stepN/`
  (same relative paths). Step 15 forgot some and had to restore them by reverse patch: copy first.
- **Dependency rule:** `engine/*` includes only `engine/*`, `third_party` and SDL. CMake enforces it (engine
  targets only see `engine/`). `core/` and `script/lua_vm` have no SDL at all (the future server uses them).
- **Nothing game specific in `engine/`** (paths, tile size, texts, colours): the game passes it through
  `AppConfig` or setters.
- **Performance must not drop:** after heavy steps run `--bench 10` before and after, alternating builds.
  Baseline (D3D11, game `--seed 7`): ≈0.67–0.73 ms per frame; anything within that range is noise.
- Write files with Ukrainian text with the Write/Edit tools or Python, never a bash heredoc (apostrophes break it).
- Every new engine module gets a test in `engine/tests/engine_test.cpp` and a line in `engine/README.md`.

## Build and check
- Toolchain: MinGW g++ 15.2 + Ninja + CMake in `D:\Developing\Compilers\mingw64\bin` (put it on PATH).
  Build: `cmake --build build`. Everything links statically. Test exes must be `-static`, otherwise Git's
  `libstdc++-6.dll` on PATH crashes them.
- **One command for everything: `tools\check.bat`** → build, `engine_test`, `sim_test`, screenshots of hello,
  the game (`--seed 7`) and the creator into `build\check\`; exit code 0 when all passed.
- Fuller manual check:
  - `build\PixelRealm.exe --seed 7 --shot f.png --shot-time 0.4` (add `--shaders on` for the Vulkan path);
  - `build\PixelRealm.exe --title --creator --creator-seed 3 --shot f.png --shot-ui --shot-at 1.5`;
  - `build\PixelRealm.exe --menu settings|controls --shot f.png`;
  - `build\examples\hello\hello.exe --shot h.png` (and with `--shaders on`, `--hitboxes`);
  - `build\PixelRealm.exe --headless --bench 2` → exit code 0.
- **Reference build:** build the previous step from `backup/engine_stepN/` in the scratchpad (or copy the old exe
  there next to a copy of `data/`) and compare screenshots with `python tools/pngdiff.py a.png b.png` (pure Python,
  prints the number of differing pixels and their bounding box).
- **Screenshot noise to ignore:** without `--seed N` the world is random. In game frames the highlight diamond
  (and its label) under the mouse cursor depends on where the mouse is: ≈420–1040 pixels. Title and creator
  differ between runs of the same build (fire, sparks, pulsing button): compare old-vs-old to know the noise level.
  Settings, pause and hello screenshots are normally byte-identical between builds.
- `--perf` opens the "Продуктивність" tab; with `--shot-ui` it is in the screenshot. `--dev-tab <name>` opens any
  tab, `--console "<text>"` opens the console with text typed (to screenshot suggestions).
- **Traps:**
  - `--exec "shaders on"` (and `zoom`, `vsync`) **writes** the option to `%APPDATA%\Horielov\PixelRealm\settings.lua`.
    Set `["graphics.shaders"] = false` back afterwards, otherwise `--bench` runs on Vulkan.
  - `--shot` and `--bench` never save the world or the settings. Never run anything that could overwrite
    the user's `world.sav` (it happened once and could not be recovered).
  - `--headless` without `--bench` never exits by itself (the `--shot` exit lives in the UI pass).
  - On Vulkan the frame is capped at the display rate (8.33 ms at 120 Hz) even with vsync off: SDL picks MAILBOX
    and Windows syncs with DWM. Measure CPU cost on D3D11.
  - A test run of a new example game creates `%APPDATA%\Horielov\<App>\` (at least `imgui.ini`): delete it afterwards.
  - The auto-mode classifier once blocked running the downloaded `third_party/glslang/glslang.exe`; if shader
    compilation is needed, the user can run `cmake --build build --target shaders`.
- **Android check** (details in `engine/README.md`, "Платформи"): `cd platforms\android`, `JAVA_HOME=D:\Developing\Java`,
  `gradlew assembleDebug [-Pgame=hello]` (first build ≈5 min, both ABIs; native build dirs in `build/android/<game>/`).
  Emulator: `emulator -avd px_test -gpu swiftshader_indirect` (WHPX works; `-gpu host` crashed), then
  `adb install -r app\build\outputs\apk\debug\app-debug.apk`, start with
  `adb shell "am start -n com.horielov.pixelrealm/px.engine.GameActivity --es args '--seed 7 --bench 5'"`,
  log `adb logcat -s SDL/APP`, screenshot `adb exec-out screencap -p` (via `cmd /c ... > f.png`, PowerShell `>` breaks PNGs),
  taps `adb shell input tap x y`, keys `adb shell input keyevent KEYCODE_BACK`. Save files:
  `adb shell run-as com.horielov.pixelrealm ls -l files/`.
  - In PowerShell never pipe gradlew into `Select -First N`: it kills the pipeline, Gradle keeps running orphaned
    and the next build fails with "Permission denied" on `.o.d` files. Redirect to a file (`*> log`) instead.
- **Not testable automatically:** real keyboard/mouse clicks (SendKeys/mouse_event do not reach SDL; use `--exec`
  and command-line flags), real gamepads (only SDL's virtual gamepad in `engine_test`), touch on a phone.
  List anything you could not check under "Not verified" in the log.
- **Checking code samples in docs:** extract the ```` ```cpp ```` blocks with Python, compile with the hello flags
  plus `-Wall -Wextra`, link against `build/engine/*.a` (the link line comes from
  `ninja -C build -t commands hello`), run with `--bench 2` on a copy of `examples/hello/data`.

## Engine state (2026-11-10, after step 18)
`engine/` ≈ 8 750 lines including the test. Modules (details in `engine/README.md`):
- `core` (no SDL): log, files, file_watcher, settings, command_line, frame_loop, benchmark, job_system,
  event_bus, resource_table, resource_report, profiler (+ Tracy), math, noise, clock.
- `script`: LuaVM, engine Lua API on sol2 (`log`, `input`, `audio`, `assets`, `settings`, `gfx`, `engine`).
- `platform`: Application (the loop), Engine (owns everything, `AppConfig`), Subsystem, Scene/SceneStack, Input,
  Window, engine_events, main.h.
- `gfx`: Renderer (pixel view, light map, post-effect chain), RenderPipeline (layers World/LightMap/Ui/Debug and
  passes), Graphics (all drawing, fonts by name), Texture, Assets (atlas, sprites), atlas_packer, SpriteBatch,
  PostEffect, PixelUi, Screenshot.
- `audio`: software mixer (WAV/OGG), sounds by handle. `debug`: one ImGui dev window with tabs, "Клавіші" tab.
- `tests/engine_test.cpp`: runs without a window or `data/`.
- Third party: SDL 3.4.18, Lua 5.4.7, sol2 3.3.0 (patched, see below), Dear ImGui 1.91.8, stb, Tracy 0.14.1
  (client; viewer in `tools/tracy/`), glslang (shader hot reload only).
- Subsystem order: assets → gfx → audio → input → dev, then the game's own (`engine.add`).
- Platforms: Windows (main), Android (`platforms/android/`, Gradle project from SDL's `android-project`; Pixel Realm
  and hello both run on the emulator). iOS not done (needs a Mac). Server = `--headless`.

Known weak spots:
- The game no longer sees SDL (0 mentions in `client/`), but public engine headers `engine.h`, `input.h`,
  `renderer.h` (also `post_process.h`, `window.h`, `screenshot.h`, `audio.h`, `dev_tools.h`) still include
  `<SDL3/SDL.h>`. Another backend would need them hidden.
- `Graphics`, `Renderer` and `Assets` are checked only by screenshots (`engine_test` has no renderer, except a
  software SDL renderer for the Texture counters).

## Plan
1. ✅ Engine boundary: own `engine/CMakeLists.txt`, no game code in the engine.
2. ✅ `examples/hello/`: minimal game on `engine` only, with its own `data/`.
3. ✅ Namespace `px::` for every engine type.
4. ✅ `Application` split into Window, Renderer, FrameLoop, Benchmark, Screenshot, CommandLine; `Engine` is the context.
5. ✅ One Subsystem interface; subsystems switched on/off in `AppConfig`; headless mode.
6. ✅ Scene stack; Title, Creator, Playing, Pause, Settings are scenes.
7. ✅ Render abstraction: the game never sees `SDL_Renderer`/`SDL_Texture` (`px::Texture`, `px::Color`, `px::Rect`).
8. ✅ Render pipeline with passes; chain of post effects.
9. ✅ SpriteBatch: depth sort (isometric), culling, fewer draw calls.
10. ✅ Resources with handles, background decoding, memory report.
11. ✅ JobSystem thread pool.
12. ✅ Typed EventBus.
13. ✅ Input 2.0: contexts, gamepad, touch, key rebinding saved in settings.
14. ✅ Engine Lua API on sol2; fonts by name; post effects changed in place.
15. ✅ Profiler 2.0 on Tracy.
16. ✅ `engine_test` and `tools/check.bat`.
17. ✅ Documentation: `engine/README.md`, header comments.
18. ✅ Platforms: Android build (game + hello run on the emulator). iOS left (no Mac), see "What next".

The plan is finished. 

## Plan 2 (2026-11-10, agreed with the user; order not fixed, ask which item next)
Verdict after step 18: the engine is ready for game development. The items below are added when the game needs
them, one per chat, same rules as the first plan (backup, test, README line, log entry). Keyword search in
`engine/` headers found no camera, particles, collision, tilemap, localization or networking code.

**Quick fixes**
- Cyrillic screenshot path bug: `STBIW_WINDOWS_UTF8` in `gfx/stb_impl.cpp` (see "Open issues").
- Delete the old `build/libengine*.a` leftovers.

**Networking (required by the user)**
- Goal: PC and phone players play together on **one server** (the user wants this; it is not optional).
- Server = the `--headless` build (desktop; later maybe a dedicated server exe without SDL: `core/` and
  `script/lua_vm` are already SDL-free). Clients: Windows and Android (later iOS).
- Do this **early**, before the game grows: it decides the shape of `sim/`. The server must own the world
  (authoritative `sim`), clients send inputs/actions and receive state (snapshots/deltas), the local single-player
  game becomes "client + server in one process". Saves live on the server.
- Library first: compare ENet, GameNetworkingSockets (Valve), yojimbo/netcode, SDL_net (licence, Android/iOS, CMake,
  UDP + reliable channels). Needs: connect/disconnect, reliable and unreliable messages, timeouts, works over LAN
  and the internet (NAT/port forwarding question), later encryption/auth.
- Open questions for the design chat: how many players, LAN only or internet, who hosts (a player or a separate
  server), what happens to `world.sav`, client-side prediction for movement, protocol versioning.
- Test: two clients (desktop + emulator) on one local server; engine_test for the transport (loopback).

**Missing engine features (add when the game asks for them; some may belong in `sim/` or `client/`)**
- Camera: smooth follow, shake, world bounds.
- Particles: sparks, dust, leaves, smoke (title screen effects are hand-made in game code now).
- Sprite animation as a system: states (idle/walk/attack), frame events; tweens for UI.
- Collision and pathfinding (needed for mobs/NPCs; may be `sim/`, must run on the server).
- Localization: texts are Ukrainian in code now; move to string tables early if an English version is planned.

**Technical debt**
- `Graphics`, `Renderer`, `Assets` are checked only by screenshots.
- SDL in public engine headers (see weak spots); only matters for another backend.
- Never verified by hand: console key, key rebinding UI, gamepad, touch (see "Open issues"). The user should try them once.

**Game items noted with this plan (see `world_on_hold.md`, `character_art.md`)**
- The world draws fixed `player_front/back`, not the hero from the creator (`client/world_renderer.cpp:46`).
- Pending: feedback on builds/tavern, PixelLab hairstyles, world on 64x32 tiles.

## What next (ask the user which)
- **On a real phone:** install the APK (`adb install`, USB debugging), check speed (`--bench` via intent args),
  multi-touch, rotation, a gamepad, Tracy over `adb forward`. Nothing was tried on real hardware yet.
- ✅ **Touch controls for the game** (2026-11-10, game side: `client/touch_controls.*`, see `world_on_hold.md`).
- **Release APK:** signing config (keystore) and `assembleRelease`; icon (`res/mipmap-*` is SDL's placeholder).
- **iOS:** SDL's `Xcode/` template, `engine_add_game` would need a MACOSX_BUNDLE/iOS branch, shaders via
  SDL_shadercross. Needs macOS.
- Hide SDL from public engine headers (see weak spots), if another backend is ever wanted.

## Key decisions and gotchas from the log
Short version of what a future change must not break. The full log with check results is in the backup copy.

**Boundary and structure (1–5)**
- Isometry (`iso::TILE_W/H`, `toScreen/toWorld`) lives in the game, `sim/iso.h`; moving to 64x32 tiles changes only that file.
- `AppConfig` carries everything game specific: `title`, `org/app` (user folder), size, `tickRate`, `workerThreads`,
  `targetViewHeight`, `font/fontSize/fonts`, `clearColor`, `lighting`, `audio/devTools/headless`, `dataMarker`
  (the data folder is the first `data/` from the exe upwards that contains `data/<marker>`; the game uses
  `"content"`), `inputBindings`, `postEffects`, `glslang`.
- hello copies its `data/` next to its exe on every build, because the game's `data/` lies above it.
- Without `AppConfig::lighting` the LightMap layer is skipped and the light map is white (a new game without lights
  must not be black). Empty `postEffects` = no post chain at all.
- `PROFILE(name)` expands to `::px::ProfileScope`, so it works in any namespace. Lua helpers are `px::lua::*`.
- The game gets `Engine&`; `Application` is a thin loop with `on*` hooks and shortcut references (`gfx`, `assets`…).
- Subsystem order matters: `init`, `onRendererReady`, `watchFiles`, `update` go forward; `shutdown` and
  `onRendererLost` go backward. An inactive subsystem ignores every call.
- `Engine` field order matters: `events` first, `jobs` second (they outlive everything that uses them), `lua` last.

**Scenes (6)**
- Scene changes are queued and applied before update and before render, so a scene can pop itself.
- The game's scenes are nested classes of `GameApp`. The world is saved in `PlayScene::onExit`, settings in
  `SettingsScene::onExit`. Pause stops the world (`pausesBelow`), but in one-shot runs (`--shot`) the world behind
  it keeps running, as before.

**Rendering (7–9)**
- `px::Vertex` matches `SDL_Vertex` (static_assert). `Texture` is move-only and must be freed in
  `onRendererLost` (renderer switch classic ↔ gpu). Render targets must be `SDL_PIXELFORMAT_RGBA32`, otherwise
  the gpu renderer makes a hidden copy.
- Passes: `Application` adds `scenes.world`, `scenes.lights`, `scenes.ui`; the game adds its own around them by
  name. Changing the pass list while a layer draws is refused (logged error), so add/remove in onEnter/onExit.
  Layer `Debug` is the window at full resolution, in screenshots only with `--shot-ui`.
- Post effects: uniform block starts with `vec2 resolution; float time;`, sampler 0 = image so far, 1 = light map.
  The post look (`PostLook`) belongs to the game. Hot reload watches each effect separately. A two-effect chain was
  verified (copy → post is pixel-identical to post alone).
- SpriteBatch produces exactly the pixels of `Graphics::sprite` (same rounding and UVs). Equal depth keeps submission
  order (shadow before its owner). It does not handle clip or target changes; ground blocks (one texture each)
  are not batched.

**Resources, jobs, events (10–12)**
- `ResourceTable`: slots never move (deque), so pointers/handles survive reloads; an unknown id gets a slot with the
  fallback and starts working once defined.
- Changed PNG/sound files decode in the background and are applied in `Subsystem::update` (then
  `ResourcesReloaded`); `sprites/*.lua` and `sounds/*.lua` changes are synchronous. Sound samples are cached per file.
- There is no `ResourceManager` class: each subsystem holds its own table; shared parts are the table, `report`, `update`.
- JobSystem: one FIFO queue; waiting threads run queued jobs themselves (no deadlock even with one worker);
  exceptions in jobs are logged. `FileWatcher` and chunk generation run on it (no own threads).
- EventBus: `emit` main thread only, `post` from any thread, delivered by `dispatch` in `beginFrame`.
  `Subscription` may outlive the bus.
- `ResourcesReloaded`, `RendererChanged`, `DataReloaded` have no listener in the game yet (only hello listens to
  `ViewResized`). Candidates: game caches that poll `assets.version()`.

**Console (outside the plan)**
- One dev window with tabs: "Консоль", "Клавіші", the game's tabs (`dev.addTab`), "Продуктивність" last.
  Suggestions via `dev.onComplete`. F1 in the game was removed; the console key is the physical key left of 1.

**Input 2.0 (13)**
- `input.lua`: `bind`, `label`, `context(name[, parent])`, `global(...)`. Actions of an inactive context return
  false/0 and send no `ActionPressed`. `Scene::inputContext()` sets the context every frame.
- Player key changes are stored as `["input.<action>"] = "K, PadY"` (only actions that differ) and stay on top
  after a hot reload of `input.lua`. `Settings` strings are quoted with escaping (was `[[…]]`, broke on `]]`).
- Limits: the "Геймпад" column shows only the first pad button; Esc cannot be bound through the UI (it cancels);
  mining/building have no pad buttons (the target comes from the mouse; a game task, not an engine one).

**Lua API (14)**
- sol2 3.3.0 does not build with GCC 14+ (`optional<T&>::emplace`): patched like upstream, line marked
  `// px: upstream fix`. Keep the patch when updating sol2. sol2 is SYSTEM-include with `SOL_ALL_SAFETIES_ON=1`.
- `Application::onCommand` runs the console line as Lua in `engine.lua` (REPL style) unless the game overrides it.
  Pixel Realm installs the API into its own state with `installEngineApi(game_.lua(), engine)` before `game_.init`.

**Tracy (15)**
- Client 0.14.1 with `TRACY_MANUAL_LIFETIME`: nothing starts before `--tracy` or `debug.tracy`. The viewer version
  must match the client (both in the repo). The client is **never shut down** (job threads keep Tracy queues until
  exit; an early shutdown would leave dangling pointers).
- Automatic check: `tools\tracy\tracy-capture.exe -o t.tracy -a 127.0.0.1` while the game runs with `--tracy --bench 4`,
  then `tracy-csvexport -u -p t.tracy`. Do not cut the capture with `-s N`: zone names may stay `???`.
- Not done: GPU zones (SDL_Renderer gives no GPU timers), `TracyAlloc`, `TracyLockable`.

**Tests (16)**
- `engine_test` creates its folder in `%TEMP%\px_engine_test_тест` (Cyrillic on purpose). It found that
  `std::ifstream(std::string)` reads paths in ANSI on Windows; always use `Files::osPath(utf8)` /
  `Files::readAbsolute` / `Files::writeAbsolute` for paths outside `data/`.

**Docs (17)**
- `engine/README.md` written; header comment gaps filled (comments only, verified). Its C++ samples are real code:
  a comment ending in `\` once swallowed the next line of a sample, so keep compile-checking samples.

**Platforms (18)**
- `engine_add_game(target srcs)` (engine/CMakeLists.txt): exe on desktop, SHARED `lib<target>.so` on Android. The root
  CMakeLists under `ANDROID` builds only the games (`return()` before tests/tools); `ENGINE_TESTS` is forced off.
- `platforms/android/`: SDL 3.4.18 template (AGP 8.7.3, Gradle 8.12 wrapper, compileSdk 35, NDK 27.0.12077973, SDK
  CMake 3.31.6 because the root needs ≥3.24). `org/libsdl/app/*.java` must match the SDL C version: copy them again
  when SDL is updated. `px.engine.GameActivity` loads only the game lib (SDL static inside) and passes intent
  `args` as argv. Games are listed in `app/build.gradle` (`games` map); `-Pgame=hello`. Native code is always
  built Release (also in the debug APK). `data/` is synced into `build/generated/game_assets/<game>/data`.
- Data on Android: no `findDataRoot` (on Android `"/data"` exists and would be found!), root stays relative
  `data`, which SDL resolves to APK assets. `Files::setLister` (new, like `setReader`): the engine installs an
  SDL lister (`SDL_EnumerateDirectory` + `SDL_GetPathInfo`, sees APK assets) on all platforms; an empty lister
  restores the std::filesystem one (core default, used by engine_test).
- Window: `SDL_WINDOW_FULLSCREEN` on Android/iOS. SDL overrides `android:screenOrientation` for resizable windows,
  so landscape is the hint `SDL_ENV.SDL_ORIENTATIONS` in the manifest. Back button: `SDL_ANDROID_TRAP_BACK_BUTTON=1`
  + `AC_BACK` rewritten to Escape in `Engine::beginFrame`. Taps arrive as left mouse clicks (SDL default).
- Life cycle: `AppSuspended`/`AppResumed` events from an `SDL_AddEventWatch` (polling them does not work: SDL
  blocks the thread right after queueing WILL_ENTER_BACKGROUND). The engine saves settings first; `PlayScene`
  saves the world on `AppSuspended`. Verified: Home → `world.sav` + `settings.lua` written; force-stop → loads.
- ImGui font on Android: `/system/fonts/Roboto-Regular.ttf` (Cyrillic). Renderer on the emulator: opengles2.

## Open issues
- **Bug, not fixed:** screenshots to a path with Cyrillic letters get a garbled name, because `stbi_write_png` opens
  the file with `fopen` (ANSI). Fix: define `STBIW_WINDOWS_UTF8` in `gfx/stb_impl.cpp`, as already done for reading.
- `std::format` needs a constant format string: no ternaries as the format argument.
- Old leftovers `build/libengine*.a` in the root of `build/` (from before step 1) can be deleted.
- Never verified live (need hands or devices): pressing the console key, Tab/↑/↓ in suggestions, F1/F2 in hello,
  clicks and Esc on the "Керування" screen and the "Клавіші" tab, a real gamepad, touch, typing Lua in hello's
  console, `on_coin` on a real pickup, font rebuild on a live classic ↔ shaders switch, Tracy GUI thread names,
  `RendererChanged` / `DataReloaded` events.
- Android, not verified: a real phone (arm64 build never ran), the gpu renderer / post effects (`graphics.shaders`)
  on Android, multi-touch, the dev console on a phone (needs a keyboard), audio (emulator ran with `-no-audio`),
  Tracy over adb. The bench process stays alive after `--bench` ends (Android keeps the process; harmless).
- Game (not engine): the world always draws the fixed `player_front/back` sprites, not the hero from the creator
  (`client/world_renderer.cpp:46`); same on desktop.

## Log
Add one entry per finished item: date, what was done (files, API), what was verified and how, what was not
verified or not done, where the backup is. Keep it short; put API details into `engine/README.md` and headers.

- 2026-11-07 – 2026-11-10: items 1–17 done (see "Key decisions" above; full Ukrainian log in
  `backup/next_chat_engine_uk/NEXT_CHAT_ENGINE.md`; per-step backups in `backup/engine_step1…17/`,
  console tabs in `backup/console_tabs/`).
- 2026-11-10: this file rewritten in English as a condensed handover (the Ukrainian original is in
  `backup/next_chat_engine_uk/`).
- 2026-11-10: item 18, Android. New: `platforms/android/` (SDL template + `px.engine.GameActivity`),
  `engine_add_game`, `Files::setLister`, SDL lister, fullscreen on phones, Back = Esc, `AppSuspended/AppResumed`,
  `PlayScene` saves on suspend, `.gitignore` (+.gradle/.cxx/local.properties). SDK additions: `cmake;3.31.6`,
  `platforms;android-35`, AVD `px_test`. Verified: `tools\check.bat` passes; hello screenshot byte-identical with
  step 17, game identical when the mouse is in the same place (old-vs-new runs, diff 0), creator within noise;
  engine_test has a lister test. On the emulator (x86_64): hello and Pixel Realm start, read data from the APK
  (39 sprites, 13 sounds, content, scripts), title → creator → world by taps, Back opens pause, Home saves,
  force-stop + restart loads the save, rendering survives background/foreground, `--bench 5` via intent args
  (opengles2, swiftshader, avg 16.6 ms). Not verified: see "Open issues". Backup: `backup/engine_step18/`.
- 2026-11-10 (game side request): `Input::anyPressed`, true for a frame when any key (not a repeat, not captured by dev tools), mouse button or gamepad button went down; for "press any key" screens. Checked in `testInput`. Backup: `backup/press_start/`.
