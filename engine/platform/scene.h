#pragma once
#include <memory>
#include <utility>
#include <vector>

namespace px {

class SceneStack;

// One screen of a game (main menu, gameplay, pause menu...). Scenes live on a SceneStack: the top
// one has the focus, and an overlay (a pause menu, a dialog) is drawn over the scenes below it.
//
// Life cycle: onEnter when it joins the stack, onCovered / onUncovered when another scene is pushed
// above it / the scene above is gone, onExit when it leaves the stack (also at shutdown).
class Scene {
public:
    virtual ~Scene() = default;
    virtual const char* name() const = 0;

    virtual void onEnter() {}
    virtual void onExit() {}
    virtual void onCovered() {}
    virtual void onUncovered() {}

    // Once per frame with the real frame time (see pausesBelow for the scenes below).
    virtual void update(float /*dt*/) {}
    // 0..N times per frame with the fixed simulation step.
    virtual void fixedTick(float /*dt*/) {}
    // The world into the view (Layer::World).
    virtual void render() {}
    // Lights, added to the light map, which is already cleared to black (Layer::LightMap).
    // `scale` maps view pixels to light map pixels.
    virtual void renderLightMap(float /*scale*/) {}
    // HUD and menus over the lit view (Layer::Ui).
    virtual void renderUi() {}
    // The renderer is about to be replaced: free the textures the scene created itself.
    virtual void onRendererLost() {}

    // Overlay: the scenes below are drawn first (otherwise only this scene is drawn).
    virtual bool overlay() const { return false; }
    // The scenes below get no update or fixedTick while this one is on the stack above them.
    virtual bool pausesBelow() const { return true; }
    // The Input context while this scene is on top (asked every frame, so it may change, e.g. an
    // editor mode). Null: the context is left as it is.
    virtual const char* inputContext() const { return nullptr; }

    // Only the top scene should read input; scenes below that still update check this.
    bool onTop() const;
    SceneStack& scenes() const { return *stack_; }

private:
    friend class SceneStack;
    SceneStack* stack_ = nullptr;
};

// Scenes from bottom to top. push/pop/replace/clear only queue the change: it is applied between
// frame steps (Application calls applyPending before the update and before the render), so a
// scene can safely remove itself from inside its own update or renderUi.
class SceneStack {
public:
    ~SceneStack() { shutdown(); }

    void push(std::unique_ptr<Scene> scene);
    template <class T, class... Args>
    void push(Args&&... args) { push(std::make_unique<T>(std::forward<Args>(args)...)); }
    void pop();
    // Swaps the top scene for `scene` (the one below is neither uncovered nor covered).
    void replace(std::unique_ptr<Scene> scene);
    // Removes every scene, top first (then e.g. a push starts from an empty stack).
    void clear();

    void applyPending();
    // Every scene leaves right away, top first (at shutdown).
    void shutdown();

    Scene* top() const { return scenes_.empty() ? nullptr : scenes_.back().get(); }
    bool empty() const { return scenes_.empty(); }
    template <class T>
    T* find() const {
        for (auto& s : scenes_)
            if (auto* t = dynamic_cast<T*>(s.get())) return t;
        return nullptr;
    }

    // ---- frame steps (Application) ----
    // Updated: the top scene and the ones below it, down to the first that pauses the rest.
    void update(float dt);
    void fixedTick(float dt);
    // Drawn: from the topmost opaque scene up to the top.
    void render();
    void renderLightMap(float scale);
    void renderUi();
    void onRendererLost();

private:
    struct Op {
        enum Kind { Push, Pop, Replace, Clear } kind;
        std::unique_ptr<Scene> scene;
    };
    size_t firstUpdated() const;
    size_t firstDrawn() const;
    void pushNow(std::unique_ptr<Scene> scene);
    void popNow();

    std::vector<std::unique_ptr<Scene>> scenes_;
    std::vector<Op> pending_;
};

}  // namespace px
