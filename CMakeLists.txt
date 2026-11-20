cmake_minimum_required(VERSION 3.24)
project(PixelRealm LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Targets, from the bottom up:
#   engine/      - lua, engine_core, imgui, engine: the reusable engine (see engine/CMakeLists.txt).
#   sim          - game simulation: content, world, rules, script API.  No SDL: the future server.
#   PixelRealm   - the game client (client/).
#   sim_test     - headless test of the simulation.
#   gen_placeholder_art - regenerates data/sprites placeholder PNGs.
#   hello        - examples/hello: the smallest game on the engine alone (build/examples/hello/).
# On Android the games are shared libraries (engine_add_game) and tests/tools are skipped.

set(TP ${CMAKE_SOURCE_DIR}/third_party)
set(ENGINE_THIRD_PARTY ${TP})
add_subdirectory(engine)

# Static runtime on MinGW so the exe runs without extra DLLs.
function(static_runtime target)
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()

# ---- sim
file(GLOB SIM_SOURCES CONFIGURE_DEPENDS sim/*.cpp)
add_library(sim STATIC ${SIM_SOURCES})
target_include_directories(sim PUBLIC sim)
target_link_libraries(sim PUBLIC engine_core)

# ---- game client
file(GLOB CLIENT_SOURCES CONFIGURE_DEPENDS client/*.cpp)
engine_add_game(PixelRealm ${CLIENT_SOURCES})
target_include_directories(PixelRealm PRIVATE client)
target_link_libraries(PixelRealm PRIVATE engine sim)
# Release builds have no console window; Debug keeps it for logs.
set_target_properties(PixelRealm PROPERTIES WIN32_EXECUTABLE $<CONFIG:Release>)
static_runtime(PixelRealm)

# Android (platforms/android, Gradle builds this file with the NDK): only the games, no tests or tools.
if(ANDROID)
    add_subdirectory(examples/hello)
    return()
endif()

# ---- tests and tools
add_executable(sim_test tests/sim_test.cpp)
target_link_libraries(sim_test PRIVATE sim)
static_runtime(sim_test)

add_executable(gen_placeholder_art tools/gen_placeholder_art.cpp)
target_include_directories(gen_placeholder_art PRIVATE engine ${TP}/stb)
static_runtime(gen_placeholder_art)

add_subdirectory(examples/hello)

# ---- shaders: `cmake --build build --target shaders` compiles data/shaders/*.frag to SPIR-V
# with the bundled glslang. The .spv files are kept in data/, so normal builds don't need it
# (and the game recompiles a .frag by itself when you save it while playing).
file(GLOB SHADER_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/data/shaders/*.frag)
set(SPIRV_OUTPUTS)
foreach(src ${SHADER_SOURCES})
    add_custom_command(OUTPUT ${src}.spv
        COMMAND ${TP}/glslang/glslang.exe -V ${src} -o ${src}.spv
        DEPENDS ${src}
        COMMENT "glslang ${src}")
    list(APPEND SPIRV_OUTPUTS ${src}.spv)
endforeach()
add_custom_target(shaders DEPENDS ${SPIRV_OUTPUTS})
