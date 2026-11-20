#include "platform/app.h"

#include "core/log.h"
#include "core/profiler.h"

namespace px {

int Application::run(int argc, char** argv) {
    if (!engine.init(argc, argv)) return 1;
    engine.dev.onCommand = [this](const std::string& line) { onCommand(line); };
    // The scenes are the first pass of every layer; a game adds its own passes after (or before) them.
    engine.passes.add("scenes.world", Layer::World, [this] { scenes.render(); });
    engine.passes.add("scenes.lights", Layer::LightMap, [this] { scenes.renderLightMap(engine.renderer.lightMapScale()); });
    engine.passes.add("scenes.ui", Layer::Ui, [this] { scenes.renderUi(); });
    if (!onInit()) {
        Log::error("Game initialization failed");
        quit();
    }

    Renderer& r = engine.renderer;
    while (engine.running()) {
        if (r.needsRecreate()) {
            scenes.onRendererLost();
            onRendererLost();
            engine.recreateRenderer();
            if (!engine.running()) break;
        }
        engine.beginFrame([this](const SDL_Event& e) { onEvent(e); });
        scenes.applyPending();
        if (Scene* top = scenes.top(); top && top->inputContext()) engine.input.setContext(top->inputContext());
        {
            PROFILE("update");
            scenes.update(engine.loop.dt());
            onUpdate(engine.loop.dt());
        }
        {
            PROFILE("fixed ticks");
            while (engine.loop.nextTick()) {
                scenes.fixedTick(engine.loop.step());
                onFixedTick(engine.loop.step());
            }
        }
        scenes.applyPending();
        engine.render();
        if (engine.dev.active()) {
            PROFILE("dev ui");
            onDevUi();
            engine.drawDevTools();
        }
        engine.endFrame();
    }

    scenes.shutdown();
    onShutdown();
    engine.shutdown();
    return 0;
}

}  // namespace px
