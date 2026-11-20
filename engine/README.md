# Рушій `px`

Рушій для 2D піксельних ігор на **C++20 + SDL3**: вікно й піксельний view з цілим масштабом, спрайти з атласу,
шрифти, звук, дії вводу (клавіатура, миша, геймпад, дотики), сцени, проходи рендера, пост-ефекти на шейдерах,
Lua, гаряче перезавантаження даних, пул потоків, консоль розробника на ImGui і профайлер (свій + Tracy).

Рушій **нічого не знає про гру**: `engine/` не включає `sim/` чи `client/` і не містить шляхів, розмірів чи текстів
конкретної гри. Усе це гра передає через `AppConfig` і сеттери. Найменша гра на рушії — `examples/hello/` (≈170 рядків).

Короткий довідник. Подробиці кожного класу є в коментарях його заголовка (англійською), а історія рішень — у
`memory_chat_next/engine.md`.

## Зміст
- [Структура](#структура)
- [Мінімальна гра](#мінімальна-гра)
- [Життєвий цикл](#життєвий-цикл): старт, кадр, перестворення рендера, вихід
- [Підсистеми і як додати свою](#підсистеми-і-як-додати-свою)
- [Сцени](#сцени)
- [Рендер](#рендер): view, шари й проходи, батч, пост-ефекти, текстури
- [Ресурси і гаряче перезавантаження](#ресурси-і-гаряче-перезавантаження)
- [Ввід](#ввід)
- [Події](#події)
- [Потоки і задачі](#потоки-і-задачі)
- [Lua](#lua)
- [Налаштування, файли, командний рядок](#налаштування-файли-командний-рядок)
- [Платформи](#платформи): Windows, Android, iOS, сервер
- [Інструменти розробника і профайлер](#інструменти-розробника-і-профайлер)
- [Тести і перевірка](#тести-і-перевірка)
- [Правила для коду рушія](#правила-для-коду-рушія)

## Структура

```
engine/
  core/       без SDL (спільне з майбутнім сервером)
    log            Log::info/warn/error з std::format, останні рядки для консолі
    files          Files: шляхи відносно data/, UTF-8 шляхи ОС, читач і перелік файлів, що підміняються (APK)
    file_watcher   FileWatcher: гаряче перезавантаження груп файлів
    settings       Settings: налаштування гравця в Lua-файлі
    command_line   CommandLine: has("--x"), value("--x", def)
    frame_loop     FrameLoop: фіксований крок симуляції, alpha для інтерполяції
    benchmark      Benchmark: --bench, спайки й підсумок
    job_system     JobSystem, JobGroup: пул потоків
    event_bus      EventBus, Subscription: типізовані події (лише заголовок)
    resource_table Handle<T>, ResourceTable<T>: іменовані ресурси в стабільних слотах
    resource_report ResourceReport: звіт про пам'ять
    profiler       PROFILE / PROFILE_ZONE, Profiler (+ Tracy)
    math, noise, clock   Vec2, Rect, Color, floorDiv; хеш і value noise; wallClockMs, randomSeed
  script/
    lua_vm         LuaVM: стан Lua, помилки в лог, REPL для консолі; хелпери lua::str/num/eachTable
    engine_api     installEngineApi: таблиці log, input, audio, assets, settings, gfx, engine (sol2)
  platform/   SDL
    app            Application: цикл кадру й хуки on*
    engine         Engine (усі частини разом), AppConfig
    subsystem      Subsystem: спільний життєвий цикл частин рушія
    scene          Scene, SceneStack
    input          Input: дії, контексти, геймпад, дотики, зміна клавіш
    window         Window
    engine_events  події рушія (ViewResized, FilesChanged...)
    main           підключити один раз у .cpp з main()
  gfx/
    renderer       Renderer: SDL-рендер, піксельний view, карта світла, ланцюжок пост-ефектів
    render_pipeline RenderPipeline, Layer: проходи кадру
    graphics       Graphics: усе малювання гри, шрифти; Vertex, Font
    texture        Texture: move-only хендл текстури GPU
    assets         Assets, Sprite: спрайти з Lua-описів, атлас
    atlas_packer   packAtlas: розкладка атласу (без SDL)
    sprite_batch   SpriteBatch: сортування за глибиною, відсікання, менше викликів
    post_process   PostEffect, PostEffectDesc
    pixel_ui       PixelUi: кнопки й поля для ігрових меню
    screenshot     Screenshot: --shot
  audio/      Audio: мікшер, Sound, Sample (WAV, OGG)
  debug/      DevTools (ImGui-вікно з вкладками), вкладка «Клавіші»
  tests/      engine_test.cpp
```

**Цілі CMake** (`engine/CMakeLists.txt`): `lua`, `sol2`, `tracy`, `engine_core` (без SDL), `imgui`, `engine`
(усе разом, лінкує SDL3 статично) і `engine_test`. Гра лінкує лише `engine`. Опції: `ENGINE_TRACY` (ON),
`ENGINE_TESTS` (ON), `ENGINE_THIRD_PARTY` (тека сторонніх бібліотек, за замовчуванням `<проєкт>/third_party`).
Включення пишуться від кореня рушія: `#include "gfx/sprite_batch.h"`. Усе лежить у просторі імен `px`.

## Мінімальна гра

```cpp
#include "platform/main.h"   // один раз, у файлі з main(): точка входу на Android/iOS

#include "platform/app.h"

using namespace px;

class MyGame : public Application {
public:
    MyGame() : Application(config()) {}

protected:
    bool onInit() override {
        hero_ = assets.spriteHandle("hero");          // хендл беремо один раз
        engine.passes.add("game.world", Layer::World, [this] {
            const Sprite& s = assets.sprite(hero_);
            gfx.sprite(s, s.frameAt(time()), x_, 100);
        });
        engine.passes.add("game.ui", Layer::Ui, [this] { gfx.text(4, 4, "Привіт!"); });
        return true;
    }
    void onUpdate(float dt) override {
        if (input.pressed("quit")) quit();
        x_ += (input.value("move_right") - input.value("move_left")) * 60 * dt;
    }

private:
    static AppConfig config() {
        AppConfig c;
        c.title = "My Game";
        c.app = "MyGame";          // тека налаштувань: %APPDATA%/<org>/<app>
        c.targetViewHeight = 180;  // view ≈ 180 пікселів заввишки, масштаб добирається цілий
        return c;
    }
    SpriteHandle hero_;
    float x_ = 50;
};

int main(int argc, char** argv) {
    MyGame game;
    return game.run(argc, argv);
}
```

Поруч з exe (або вище) має лежати `data/`:
`config/input.lua` (`bind("quit", "Escape")`…), `sprites/*.lua` (`sprite{ id = "hero", file = "hero.png", foot = {8, 15} }`),
`sounds/*.lua`, `fonts/PressStart2P-Regular.ttf` (шрифт за замовчуванням, `AppConfig::font`).
Рушій шукає першу `data/` від exe вгору. Якщо вище лежить `data/` іншої гри, задайте `AppConfig::dataMarker`
(тека, яка має бути в `data/`) або копіюйте `data/` поруч з exe, як це робить `examples/hello/CMakeLists.txt`.

Гра з кількома екранами робить їх сценами (`scenes.push<TitleScene>(...)` в `onInit`), а не проходами.

## Життєвий цикл

### Старт: `Application::run` → `Engine::init`
1. Командний рядок, `--headless`, `--no-audio`, `--no-dev-tools` перевизначають `AppConfig`.
2. `SDL_Init`, пошук `data/`, тека користувача (`SDL_GetPrefPath(org, app)`), читання `settings.lua`.
3. Прапорці розробника: `--bench`, `--shot-ui`, `--perf`, `--dev-tab`, `--console`, `--tracy`.
4. Вікно й рендер (classic чи gpu за `graphics.shaders`; якщо gpu не вийшло, то classic). У headless їх немає.
5. Підсистеми по черзі `init`: **assets → gfx → audio → input → dev**, далі ігрові (`engine.add`). У лозі рядок
   `Subsystems: assets, graphics, audio, input, dev tools   jobs: 11 worker(s)`, вимкнені позначені `(off)`.
6. `watchFiles` (гаряче перезавантаження), `installEngineApi(engine.lua)`.
7. `Application` додає проходи `scenes.world`, `scenes.lights`, `scenes.ui`, потім викликає **`onInit`** гри.

### Кадр

```
[renderer.needsRecreate()]  scenes.onRendererLost → onRendererLost → engine.recreateRenderer
engine.beginFrame
    input.beginFrame                      скинути pressed, wheel, typed
    SDL-події → клавіша консолі → dev → Input → onEvent(e)
    ViewResized (якщо змінилося вікно чи zoom)
    loop.beginFrame(dt)                   dt реального часу (не більше maxFrame = 0.25 с)
    mouseView, touches у пікселях view
    watcher.poll()                        колбеки гарячого перезавантаження, FilesChanged
    subsystem.update() × N                результати фонового декодування, ResourcesReloaded
    events.dispatch()                     події, надіслані з інших потоків (post)
    dev.beginFrame()                      кадр ImGui
scenes.applyPending                       відкладені push/pop/replace
input.setContext(top.inputContext())
scenes.update(dt) → onUpdate(dt)
while loop.nextTick(): scenes.fixedTick(step) → onFixedTick(step)
scenes.applyPending
engine.render
    World      → view-текстура, залита clearColor
    LightMap   → карта світла (лише з AppConfig::lighting)
    Ui         → поверх освітленого view
    composite  → view (через ланцюжок пост-ефектів, якщо він активний) у вікно
    знімок GameView (--shot)
    Debug      → саме вікно в повній роздільності
onDevUi → engine.drawDevTools             лише з dev tools
engine.endFrame
    знімок DevUi (--shot-ui), present     у headless — сон до наступного тіку
    benchmark.frame (кінець --bench → quit), лічильники, Profiler::endFrame
```

Головне: **рендер не викликає оновлення**, і навпаки. Логіку, яка має бути детермінованою (симуляція), ставте
в `fixedTick`, а плавну (камера, анімація інтерфейсу) — в `update`. Для інтерполяції між тіками є `engine.loop.alpha()`.

### Перестворення рендера
Перемикання шейдерів (`engine.setShaders(on)`, налаштування `graphics.shaders`) потребує нового SDL-рендера,
тож усі текстури старого мусять зникнути. На початку наступного кадру:
`Scene::onRendererLost` → `Application::onRendererLost` → `Subsystem::onRendererLost` (у зворотному порядку) →
новий рендер → `Subsystem::onRendererReady` (уперед) → подія `RendererChanged`.
Гра звільняє в `onRendererLost` кожну свою `px::Texture` (`tex.reset()`) і створює її знову, коли вона знадобиться.
Спрайти, шрифти, ImGui й цілі рендера відновлює рушій. Якщо Vulkan недоступний, рушій лишається на classic.

### Вихід
`quit()` → кінець циклу → `scenes.shutdown()` (усі `onExit`, згори вниз) → **`onShutdown`** →
`Engine::shutdown`: збереження налаштувань (крім запусків із `--shot` чи `--bench`), `shutdown` підсистем
у зворотному порядку, рендер, вікно, `SDL_Quit`.

## Підсистеми і як додати свою

`Subsystem` (`platform/subsystem.h`) — частина з життєвим циклом. Рушій викликає всі однаково:

| Хук | Коли | Порядок |
|---|---|---|
| `init(Engine&)` | після вікна й рендера; `false` = підсистема лишається вимкненою | уперед |
| `watchFiles(FileWatcher&)` | після init і після кожного перезавантаження | уперед |
| `update()` | щокадру в `beginFrame`, до подій і до `onUpdate` | уперед |
| `reload()` | консольне `reload` (`Engine::reload`), потім `DataReloaded` | уперед |
| `onRendererLost()` | перед заміною рендера: звільнити його текстури | назад |
| `onRendererReady(Engine&)` | з новим рендером: створити їх знову | уперед |
| `saveSettings(Settings&)` | коли рушій пише файл налаштувань | уперед |
| `report(ResourceReport&)` | звіт про пам'ять для вкладки «Продуктивність» | уперед |
| `shutdown()` | на виході | назад |

`needsWindow() == true` вимикає підсистему в headless. Неактивна підсистема (`active() == false`) має мовчки
ігнорувати виклики: так `Audio` без звукової карти просто нічого не грає.

**Своя підсистема** — для частини гри зі своїм життям (кеш текстур, мережа, музика, мод-менеджер):

```cpp
class Minimap : public px::Subsystem {
public:
    const char* name() const override { return "minimap"; }
    bool needsWindow() const override { return true; }   // у headless не потрібна
    bool init(px::Engine& engine) override {
        gfx_ = &engine.gfx;
        engine.passes.add("minimap", px::Layer::Ui, [this] { draw(); });
        return true;
    }
    void onRendererLost() override { tex_.reset(); }      // текстура належить старому рендеру
    void watchFiles(px::FileWatcher& w) override {
        w.watch("minimap", {"config/minimap.lua"}, [this](auto&) { load(); });
    }
    void reload() override { load(); }
    void saveSettings(px::Settings& s) override { s.set("minimap.zoom", (double)zoom_); }
    void report(px::ResourceReport& out) const override {
        out.add("Мінімапа", 1, 0, tex_.bytes(), tex_ ? 1 : 0);
    }

private:
    void load() { /* прочитати config/minimap.lua */ }
    void draw() {
        if (!tex_) tex_ = gfx_->createTarget(64, 64);     // ліниво: і на старті, і після зміни рендера
        gfx_->image(tex_, px::Rect{4, 4, 64, 64});
    }
    px::Graphics* gfx_ = nullptr;
    px::Texture tex_;
    int zoom_ = 2;
};

// У грі: поле `Minimap minimap_;` (живе до кінця гри) і в onInit():
engine.add(minimap_);   // після init рушія стартує одразу: init → watchFiles
```

Підсистема має жити до `Engine::shutdown`, тобто довше за `onShutdown`. Тому робіть її полем класу гри.

## Сцени

`Scene` (`platform/scene.h`) — один екран: меню, гра, пауза, діалог. `SceneStack scenes` у `Application`.

- `push / pop / replace / clear` лише стають у чергу, а застосовуються між кроками кадру, тож сцена може
  прибрати себе зі свого `update` чи `renderUi`.
- Життя: `onEnter` → (`onCovered` / `onUncovered`) → `onExit` (і на виході з гри).
- `overlay() == true`: сцени під нею теж малюються (пауза поверх гри).
- `pausesBelow() == true` (за замовчуванням): сцени під нею не отримують `update`/`fixedTick`.
- `inputContext()`: контекст вводу, поки сцена згори (`"menu"`, `"game"`); `nullptr` нічого не змінює.
- Сцени малюються як проходи `scenes.world` / `scenes.lights` / `scenes.ui`. Свої додаткові проходи сцена додає
  в `onEnter` і прибирає в `onExit`.
- Читати ввід має лише верхня сцена (`onTop()`).

## Рендер

**View.** Гра малює в маленьку текстуру (view), яку рушій масштабує у вікно на ціле число (`zoom` 1–8,
стартовий добирається з `AppConfig::targetViewHeight`). Усі координати малювання — пікселі view.
`engine.viewW()/viewH()`, `renderer.windowToView(p)`, `input.mouseView`.

**Шари й проходи** (`gfx/render_pipeline.h`). Кадр іде шарами `World → LightMap → Ui → Debug`, у кожному
шарі — список проходів у порядку додавання.
```cpp
engine.passes.add("fog", Layer::World, [this] { drawFog(); });          // у кінець шару
engine.passes.addAfter("scenes.ui", "overlay", [this] { drawOverlay(); });
engine.passes.setEnabled("fog", false);
```
`LightMap` — карта світла в `renderer.lightMapScale()` від розміру view, залита чорним; гра додає на неї світло
(наприклад, `renderer.softLight()` з `Blend::Add`), а рушій множить її на view. `Ui` світло не затемнює. `Debug` — пікселі вікна (тонкі рамки, налагодження), на знімках лише з `--shot-ui`.
Змінювати список під час малювання шару не можна: така зміна відхиляється з помилкою в лозі.

**Малювання** (`gfx/graphics.h`, `engine.gfx`): `sprite` (ніжкою спрайта в точку), `spriteIn`, `image`, `geometry`,
`fillRect`, `rect`, `panel`, `text` / `textWidth`, `fill`, `clear`, `setClip`, `pushTarget/popTarget`.
Шрифт інтерфейсу — `gfx.font` (назва `"ui"`), інші — `AppConfig::fonts` чи `gfx.addFont`, а потім `gfx.fontHandle("title")`.

**Багато спрайтів** — через `SpriteBatch` (`gfx/sprite_batch.h`): `begin(cull)`, `sprite(..., depth)`, `end(gfx)`.
Сортує за глибиною (за рівної — порядок додавання), відкидає те, що поза `cull`, і склеює сусідні спрайти однієї
сторінки атласу в один виклик. Пікселі ті самі, що в `Graphics::sprite`.

**Текстури гри** — `px::Texture` з `gfx.createTexture` / `gfx.createTarget`. Move-only, звільняються в деструкторі.
Живуть не довше за рендер: див. [перестворення рендера](#перестворення-рендера).

**Два режими.** *classic* — платформний рендер (Direct3D 11 на Windows), без своїх шейдерів. *gpu* — SDL GPU
(Vulkan) з ланцюжком пост-ефектів (`AppConfig::postEffects`, `renderer.addPostEffect`). Кожен ефект — SPIR-V
фрагментний шейдер (`<shader>.spv` поруч із `.frag`); семплер 0 — картинка, 1 — карта світла; uniform-блок
починається з `vec2 resolution; float time;`, решту задає `effect.setParams(struct)`. Деталі в `gfx/post_process.h`.
Ефект із тією самою назвою міняється на місці, тож збережений `PostEffect*` лишається дійсним.

**Ігрове меню** без ImGui: `PixelUi` (`gfx/pixel_ui.h`) — `button`, `stepper`, `textField`, `label`.

## Ресурси і гаряче перезавантаження

- **Спрайти:** `data/sprites/*.lua` + PNG, пакуються в атлас. `assets.spriteHandle(id)` → `assets.sprite(h)`.
  Невідомий id дає пурпурний спрайт `missing`, доки його не визначать. `assets.setRuntimeSprite` додає спрайт, зібраний кодом.
- **Звуки:** `data/sounds/*.lua` + WAV/OGG. `audio.soundHandle(id)` → `audio.play(h, volume, pan)`, `playMusic`.
- **Шрифти:** за назвою (`gfx.fontHandle`).

Ресурси лежать у `ResourceTable` (`core/resource_table.h`): **слот ніколи не переїжджає**, тож хендли, посилання
й вказівники на спрайт лишаються дійсними після будь-якого перезавантаження. Хендл можна взяти до завантаження:
він запрацює, щойно ресурс з'явиться. `assets.version()` змінюється після кожної перебудови (для кешів гри).

**Гаряче перезавантаження.** Кожна підсистема реєструє свої файли (`watchFiles`). Двічі на секунду `FileWatcher`
перевіряє час зміни у фоновій задачі, а колбеки виконує в головному потоці. Змінений `.lua` спрайтів чи звуків
перечитується одразу; змінений PNG чи звук декодується у фоні й застосовується через кадр чи кілька
(`ResourcesReloaded`). Свої файли гра реєструє так само: `watcher.watch("група", files, callback)`.
Новий файл (якого раніше не було) підхоплює `engine.reload()` (консольне `reload`).

**Пам'ять:** `engine.resourceReport()` (таблиця «Ресурси» у вкладці «Продуктивність»).

## Ввід

`data/config/input.lua` (шлях — `AppConfig::inputBindings`):
```lua
bind("jump", "Space", "PadA")              -- дія і її клавіші (фізичні: однаково на будь-якій розкладці)
label("jump", "Стрибок")                   -- назва для екрана клавіш
context("game")                            -- далі дії лише для контексту "game"
bind("move_up", "W", "Up", "LStickUp")
context("editor", "game")                  -- "editor" успадковує дії "game"
global("console")                          -- працює навіть коли фокус в ImGui
```
У коді: `input.down/pressed/value(action)` (`value` дає 0..1 для стіків і курків), `input.describe(action)` для
підказок («W / Up» або кнопки геймпада, залежно від того, чим грали останнім), `input.mouseView`, `input.touches()`,
`input.typed` (текст, коли `engine.window.setTextInput(true)`), `input.anyPressed` (будь-яка клавіша чи кнопка в цьому
кадрі, для екранів «натисни будь-яку клавішу»). Дії неактивного контексту завжди `false`.
Гравець міняє клавіші через `input.capture(action, device, index)` (екран налаштувань гри або вкладка «Клавіші»);
зміни лягають у налаштування як `["input.jump"] = "Space, PadA"`.

## Події

`engine.events` (`core/event_bus.h`) — типізована шина. Подією може бути будь-яка структура.
```cpp
Subscription sub_ = engine.events.subscribe<ViewResized>([this](const ViewResized& e) { relayout(e.viewW, e.viewH); });
engine.events.emit(MyEvent{...});   // одразу, лише з головного потоку
engine.events.post(MyEvent{...});   // з будь-якого потоку, прийде в наступному beginFrame
```
`Subscription` відписується в деструкторі, тож тримайте її полем слухача. Події рушія (`platform/engine_events.h`):
`ViewResized`, `RendererChanged`, `FilesChanged`, `ResourcesReloaded`, `DataReloaded`, `ActionPressed`,
`BindingsChanged`, `GamepadChanged`, `AppSuspended`/`AppResumed` (застосунок іде у фон і повертається; телефони).

## Потоки і задачі

Усе, що стосується стану гри, SDL, рендера й Lua, — **лише головний потік**. Фонова робота йде в
`engine.jobs` (`core/job_system.h`):
```cpp
px::JobGroup group;                         // має пережити свої задачі
engine.jobs.submit([&] { heavyWork(); }, &group);
engine.jobs.wait(group);                    // потік, що чекає, сам виконує задачі з черги
engine.jobs.parallelFor(n, [&](int i) { process(i); });
```
Результати повертаються в головний потік через власну чергу під mutex (як у `Assets`) або `events.post`.
`PROFILE` у задачі видно лише в Tracy.

## Lua

`engine.lua` — стан Lua рушія з таблицями `log`, `input`, `audio`, `assets`, `settings`, `gfx`, `engine`
(повний список у `script/engine_api.h`). Він виконує рядок консолі, якщо гра не перевизначила `onCommand`.
Гра з власним станом Lua (правила, моди) додає ті самі таблиці: `installEngineApi(myVm, engine)`.
Помилки Lua не кидають винятків і не валять гру: вони йдуть у лог, а функція повертає `false`.
Хелпери для описів на кшталт `item{ id = "wood" }` — `lua::str/num/boolean/strings/numbers/eachTable` у `script/lua_vm.h`.
Для нових прив'язок є sol2 (`#include <sol/sol.hpp>`, ціль `sol2` уже підключена до `engine`).

## Налаштування, файли, командний рядок

- **Файли даних:** `Files::read("sprites/x.lua")` — шлях відносно `data/`, працюватиме й з APK. Файли поза `data/`
  (сейви) — `Files::readAbsolute/writeAbsolute(engine.userPath("world.sav"))`. Шляхи в UTF-8; для потоків
  `std::ofstream` беріть `Files::osPath(p)`, інакше кирилиця в шляху ламається на Windows.
- **Налаштування:** `engine.settings.getBool/getNumber/getString/set` (ключі на кшталт `"graphics.zoom"`),
  файл `<тека користувача>/settings.lua`. Підсистеми самі пишуть свої ключі в `saveSettings`.
  Ключі рушія: `graphics.zoom/shaders/vsync`, `audio.master/sfx/music`, `input.<дія>`, `debug.tracy`.
- **Прапорці рушія:** `--headless`, `--no-audio`, `--no-dev-tools`, `--shaders on|off`, `--bench <с>`,
  `--shot-ui`, `--perf`, `--dev-tab <назва>`, `--console "<текст>"`, `--tracy`. Свої прапорці гра читає з `args`
  (`args.has("--shot")`, `args.value("--seed", "0")`).
- **Знімок екрана:** `engine.screenshot.request(path)`, файл запишеться наприкінці кадру.

## Платформи

Ціль гри створюється функцією `engine_add_game(ціль джерела...)` з `engine/CMakeLists.txt`: на десктопі це exe,
на Android — спільна бібліотека `lib<ціль>.so`, яку завантажує Java-активність. `main()` гри не змінюється
(`platform/main.h` перейменовує його на `SDL_main`).

- **Windows** (основна): MinGW + Ninja, `cmake --build build`, усе статично.
- **Android:** Gradle-проєкт `platforms/android/` з офіційного шаблону SDL 3.4.18 (`android-project`; Java-файли
  `org/libsdl/app` мають бути з тієї ж версії SDL, що й C-код). Збирає кореневий `CMakeLists.txt` через NDK, лише
  обрану гру, без тестів і інструментів; `data/` гри стає `data/` в assets APK.
  ```
  cd platforms\android
  gradlew assembleDebug                 # Pixel Realm → app\build\outputs\apk\debug\app-debug.apk
  gradlew assembleDebug -Pgame=hello    # examples/hello
  adb install -r app\build\outputs\apk\debug\app-debug.apk
  ```
  Потрібні: JDK 17+ (`JAVA_HOME`), Android SDK з платформою 35, NDK 27.0.12077973 і CMake 3.31.6 (ставляться
  `sdkmanager`). Нова гра — рядок у таблиці `games` в `app/build.gradle` (id пакета, назва, тека даних).
  Як це працює:
  - `px.engine.GameActivity` (наслідник `SDLActivity`) завантажує одну бібліотеку гри: SDL вшитий у неї статично.
  - Дані читаються через SDL: `SDL_LoadFile` (читач `Files`) і `SDL_EnumerateDirectory` (перелік `Files::list`)
    бачать assets APK. Корінь даних — відносний `data`, пошуку теки на диску немає. Гаряче перезавантаження там не
    працює (`Files::modifiedTime` дає 0).
  - Вікно на телефоні завжди на весь екран (`SDL_WINDOW_FULLSCREEN`), орієнтація — підказка SDL у маніфесті
    (`SDL_ENV.SDL_ORIENTATIONS`, зараз альбомна). Рендер — OpenGL ES 2 (classic), тека користувача — внутрішня
    пам'ять застосунку (`/data/data/<id>/files/`).
  - Системна кнопка «Назад» приходить у гру як Esc (`SDL_ANDROID_TRAP_BACK_BUTTON` у маніфесті + заміна в
    `Engine::beginFrame`). Дотик SDL сам перетворює на ліву кнопку миші, тож меню працюють пальцем.
  - Телефон може вбити застосунок у фоні без жодної події. Перед фоном рушій зберігає налаштування й надсилає
    `AppSuspended` (повернення — `AppResumed`): тут гра зберігає те, що має вижити (Pixel Realm зберігає світ).
  - Командного рядка немає, але для тестів аргументи можна передати через intent (лапки двічі, без пробілів
    усередині аргументів): `adb shell "am start -n com.horielov.pixelrealm/px.engine.GameActivity --es args '--seed 7 --bench 5'"`.
    Tracy вмикає `["debug.tracy"] = true` у `settings.lua` або `--tracy` (debug-збірка має дозвіл INTERNET;
    `adb forward tcp:8086 tcp:8086`).
  - Лог: `adb logcat -s SDL/APP`, знімок: `adb exec-out screencap -p > f.png`. Емулятор: AVD `px_test`
    (Pixel 6, android-34 x86_64), запуск `emulator -avd px_test -gpu swiftshader_indirect` (`-gpu host` падав).
- **iOS:** ще не зроблено (потрібні macOS і Xcode). Шлях той самий: шаблон SDL `Xcode/`, `engine_add_game` дасть
  ціль, пост-ефекти — через SDL_shadercross (`.spv` → Metal).
- **Сервер:** `--headless` / `AppConfig::headless` — без вікна, рендера, ассетів і інструментів, цикл лише крутить
  `onUpdate`/`onFixedTick` і спить між тіками. `core/` і `script/lua_vm` не залежать від SDL.

## Інструменти розробника і профайлер

- **Консоль** (клавіша дії `console`, `` ` `` / ё): одне вікно з вкладками «Консоль» (лог, команди, підказки),
  «Клавіші», вкладки гри (`dev.addTab(name, draw)`) і «Продуктивність». Підказки дає гра через
  `dev.onComplete = [](const std::string& line) -> std::vector<ConsoleSuggestion> {...}`.
- **Профайлер:** `PROFILE("назва")` на початку блоку (назва — рядковий літерал). Вкладка «Продуктивність» показує
  ділянки головного потоку, виклики малювання, задачі й пам'ять. `PROFILE_ZONE("назва")` — лише зона Tracy.
- **Tracy:** запуск із `--tracy`, viewer — `tools/tracy/tracy-profiler.exe` (версія 0.14.1, має збігатися з клієнтом),
  порт 8086 (`TRACY_PORT`). Без `--tracy` клієнт не стартує й порт не відкриває. Збірка без Tracy: `-DENGINE_TRACY=OFF`.
- **Бенчмарк:** `--bench 10` — 10 с без vsync, підсумок і спайки в лог.

## Тести і перевірка

- `build\engine_test.exe` — рушій без вікна й без `data/` (math, CommandLine, FrameLoop, Files, Settings, LuaVM,
  Input, атлас, SceneStack, EventBus, RenderPipeline, SpriteBatch, JobSystem, ResourceTable, Lua-API, профайлер).
  `-v` друкує лог рушія. Новий модуль без SDL — додайте сюди тест.
- `tools\check.bat` — збірка, `engine_test`, `sim_test`, знімки hello і гри в `build\check\`, код 0, якщо все гаразд.
- Рендер перевіряється знімками: `hello.exe --shot h.png` (і з `--shaders on`) та порівнянням із попередньою збіркою
  (`python tools/pngdiff.py a.png b.png`).

## Правила для коду рушія

- `engine/*` включає лише `engine/*`, `third_party` і SDL. Межу тримає CMake: цілі рушія не бачать тек гри.
- Нічого конкретного для гри (шляхи, розмір тайла, тексти, кольори) — це йде через `AppConfig` чи сеттери.
- `core/` і `script/lua_vm` — без SDL, бо їх використовуватиме сервер.
- Публічні заголовки рушія не мають тягнути SDL у гру без потреби: для гри є `px::Texture`, `px::Color`, `px::Rect`.
  (Поки що `engine.h`, `input.h` і `renderer.h` ще підключають `<SDL3/SDL.h>`.)
- Спершу шукаємо перевірену бібліотеку (ліцензія, Android/iOS, CMake) і кладемо її в `third_party/`; свій код — клей.
- Коментарі в коді — англійською, у заголовку пояснюємо «що й навіщо», а не переказуємо реалізацію.
- Продуктивність не повинна падати: після важких змін — `--bench 10` до і після.

### Додати новий модуль рушія
1. Файли в потрібній теці (`core/` без SDL, решта — за темою), `namespace px { ... }`.
2. `.cpp` — у список `engine_core` або `engine` в `engine/CMakeLists.txt`.
3. Якщо в нього є життєвий цикл — це `Subsystem`: поле в `Engine` і рядок у списку `subsystems_` (`Engine::Engine`)
   на своєму місці в порядку ініціалізації; ввімкнення через `AppConfig` — у `Engine::enabled`.
4. Тест у `engine/tests/engine_test.cpp`, перевірка `tools\check.bat`, рядок у цьому README.
