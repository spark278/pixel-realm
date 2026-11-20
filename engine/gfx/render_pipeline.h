#pragma once
#include <functional>
#include <string>
#include <vector>

namespace px {

// The target a render pass draws into. Every frame the layers run in this order (the Renderer
// switches the target before each one), and the passes of a layer run in their list order.
enum class Layer {
    World,     // the low-resolution view, cleared to AppConfig::clearColor
    LightMap,  // lights added onto black (only with AppConfig::lighting); view pixels * Renderer::lightMapScale()
    Ui,        // over the lit view: never darkened by lighting, never post-processed in shader mode
    Debug,     // the window itself at full resolution (window pixels), after the view is scaled into it
               // and before the dev UI; not in screenshots unless --shot-ui
};
constexpr Layer LAYERS[] = {Layer::World, Layer::LightMap, Layer::Ui, Layer::Debug};
const char* layerName(Layer layer);

struct RenderPass {
    std::string name;
    Layer layer;
    std::function<void()> draw;
    bool enabled = true;
};

// The list of render passes the engine runs every frame (Engine::passes). Application adds the
// scene stack as one pass per layer ("scenes.world", "scenes.lights", "scenes.ui"); a game adds its
// own passes around them, by name. Passes are not changed while a layer is drawing (such a change
// is refused with an error), so a scene adds and removes its passes in onEnter/onExit.
class RenderPipeline {
public:
    // At the end of `layer`. A pass with the same name is replaced in its place.
    void add(std::string name, Layer layer, std::function<void()> draw);
    // Right before / after the pass `other`, in its layer. False when there is no `other`.
    bool addBefore(const std::string& other, std::string name, std::function<void()> draw);
    bool addAfter(const std::string& other, std::string name, std::function<void()> draw);
    bool remove(const std::string& name);
    RenderPass* find(const std::string& name);
    bool setEnabled(const std::string& name, bool on);

    bool has(Layer layer) const;  // an enabled pass in `layer`
    void draw(Layer layer);
    std::vector<std::string> names(Layer layer) const;  // in drawing order (dev UI, tests)
    const std::vector<RenderPass>& passes() const { return passes_; }

private:
    bool editable(const std::string& what) const;
    bool insert(const std::string& other, int offset, std::string name, std::function<void()> draw);

    std::vector<RenderPass> passes_;  // every layer in one list; a layer's passes keep their relative order
    bool drawing_ = false;
};

}  // namespace px
