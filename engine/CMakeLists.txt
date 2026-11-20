# The engine: everything a game needs below its own rules and content. Knows nothing about the
# game that uses it (no includes from sim/ or client/, no game paths), so it can be reused.
#
# Targets:
#   lua          - Lua 5.4 interpreter
#   sol2         - sol2 3.3.0 (header only): C++ <-> Lua bindings, used by the engine's Lua API
#   tracy        - Tracy 0.14.1 client (ENGINE_TRACY, on by default): PROFILE zones, plots and the log reach
#                  the Tracy viewer (tools/tracy) once the game runs with --tracy; idle until then.
#   engine_core  - log, files, hot reload, profiler (+ Tracy), settings, command line, frame loop, benchmark,
#                  job system, resource tables (handles), Lua VM.  No SDL: shared with the server.
#   imgui        - Dear ImGui with the SDL3 backends
#   engine       - SDL3 layer: Window, Renderer (pixel view, passes), Engine (runs every Subsystem),
#                  Application (the loop), SceneStack (screens), gfx, audio, input, ImGui dev tools,
#                  the Lua API of the engine (script/engine_api).
#   engine_test  - checks of the engine alone (ENGINE_TESTS, on by default); lands in the top build folder.
#
# Third-party code is taken from ENGINE_THIRD_PARTY (default: <project>/third_party).

if(NOT ENGINE_THIRD_PARTY)
    set(ENGINE_THIRD_PARTY ${CMAKE_SOURCE_DIR}/third_party)
endif()
set(TP ${ENGINE_THIRD_PARTY})

# ---- SDL3 (static). The archive is kept in third_party/ because the MinGW CMake cannot verify GitHub's TLS.
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_ARCHIVE ${TP}/SDL3-3.4.18.tar.gz)
if(NOT EXISTS ${SDL_ARCHIVE})
    set(SDL_ARCHIVE https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz)
endif()
FetchContent_Declare(SDL3
    URL ${SDL_ARCHIVE}
    URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL3)

# ---- Lua
file(GLOB LUA_SOURCES ${TP}/lua/*.c)
add_library(lua STATIC ${LUA_SOURCES})
target_include_directories(lua PUBLIC ${TP}/lua)

# ---- sol2: one header (third_party/sol2/sol/sol.hpp, with the upstream fix of optional<T&>::emplace
# for GCC 14+). SYSTEM: its warnings are not ours. Safeties on: a wrong argument from a script is a Lua
# error with a message, never a crash. No printing: errors reach the log through LuaVM.
add_library(sol2 INTERFACE)
target_include_directories(sol2 SYSTEM INTERFACE ${TP}/sol2)
target_compile_definitions(sol2 INTERFACE SOL_ALL_SAFETIES_ON=1 SOL_PRINT_ERRORS=0)
target_link_libraries(sol2 INTERFACE lua)

# ---- Tracy client. Manual lifetime: nothing starts before Profiler::startTracy() (--tracy), so a normal run
# opens no port. Without ENGINE_TRACY the header still compiles and every Tracy macro is empty.
option(ENGINE_TRACY "Build the Tracy profiler client into the engine" ON)
add_library(tracy INTERFACE)
target_include_directories(tracy SYSTEM INTERFACE ${TP}/tracy/public)
if(ENGINE_TRACY)
    add_library(tracy_client STATIC ${TP}/tracy/public/TracyClient.cpp)
    target_include_directories(tracy_client SYSTEM PUBLIC ${TP}/tracy/public)
    target_compile_definitions(tracy_client PUBLIC TRACY_ENABLE TRACY_DELAYED_INIT TRACY_MANUAL_LIFETIME)
    if(WIN32)
        target_link_libraries(tracy_client PUBLIC ws2_32 dbghelp secur32)
    endif()
    target_link_libraries(tracy INTERFACE tracy_client)
endif()

# ---- engine_core
add_library(engine_core STATIC
    core/log.cpp
    core/files.cpp
    core/file_watcher.cpp
    core/profiler.cpp
    core/settings.cpp
    core/command_line.cpp
    core/frame_loop.cpp
    core/benchmark.cpp
    core/job_system.cpp
    script/lua_vm.cpp)
target_include_directories(engine_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(engine_core PUBLIC lua tracy)

# ---- Dear ImGui
add_library(imgui STATIC
    ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp
    ${TP}/imgui/imgui_widgets.cpp ${TP}/imgui/imgui_demo.cpp
    ${TP}/imgui/imgui_impl_sdl3.cpp ${TP}/imgui/imgui_impl_sdlrenderer3.cpp)
target_include_directories(imgui PUBLIC ${TP}/imgui)
target_link_libraries(imgui PUBLIC SDL3::SDL3-static)

# ---- engine
add_library(engine STATIC
    gfx/assets.cpp
    gfx/atlas_packer.cpp
    gfx/graphics.cpp
    gfx/texture.cpp
    gfx/stb_impl.cpp
    gfx/post_process.cpp
    gfx/pixel_ui.cpp
    gfx/renderer.cpp
    gfx/render_pipeline.cpp
    gfx/sprite_batch.cpp
    gfx/screenshot.cpp
    audio/audio.cpp
    audio/stb_vorbis_impl.c
    platform/input.cpp
    platform/window.cpp
    platform/engine.cpp
    platform/scene.cpp
    platform/app.cpp
    debug/dev_tools.cpp
    debug/input_tab.cpp
    script/engine_api.cpp)
target_include_directories(engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${TP}/stb)
target_link_libraries(engine PUBLIC engine_core imgui sol2 SDL3::SDL3-static)

# ---- engine_add_game(target sources...): the game's own target. An exe on desktop; on Android the shared
# library that SDLActivity loads (lib<target>.so, see platforms/android). Link it to `engine` as usual.
function(engine_add_game target)
    if(ANDROID)
        add_library(${target} SHARED ${ARGN})
    else()
        add_executable(${target} ${ARGN})
    endif()
endfunction()

# ---- engine_test
if(ANDROID)
    set(ENGINE_TESTS OFF)
endif()
option(ENGINE_TESTS "Build engine_test" ON)
if(ENGINE_TESTS)
    add_executable(engine_test tests/engine_test.cpp)
    target_link_libraries(engine_test PRIVATE engine)
    set_target_properties(engine_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    if(MINGW)
        target_link_options(engine_test PRIVATE -static)
    endif()
endif()
