#include "gfx/render_pipeline.h"

#include <algorithm>

#include "core/log.h"
#include "core/profiler.h"

namespace px {

const char* layerName(Layer layer) {
    switch (layer) {
        case Layer::World: return "world";
        case Layer::LightMap: return "light map";
        case Layer::Ui: return "ui";
        case Layer::Debug: return "debug";
    }
    return "?";
}

bool RenderPipeline::editable(const std::string& what) const {
    if (drawing_) Log::error("Render pass '{}': the pipeline cannot change while it draws", what);
    return !drawing_;
}

void RenderPipeline::add(std::string name, Layer layer, std::function<void()> draw) {
    if (!editable(name)) return;
    if (RenderPass* p = find(name)) {
        p->layer = layer;
        p->draw = std::move(draw);
        return;
    }
    passes_.push_back({std::move(name), layer, std::move(draw)});
}

bool RenderPipeline::insert(const std::string& other, int offset, std::string name, std::function<void()> draw) {
    if (!editable(name)) return false;
    auto at = [&] { return std::find_if(passes_.begin(), passes_.end(), [&](const RenderPass& p) { return p.name == other; }); };
    if (at() == passes_.end() || other == name) return false;
    remove(name);  // a pass of that name moves to the new place
    auto it = at();
    passes_.insert(it + offset, {std::move(name), it->layer, std::move(draw)});
    return true;
}

bool RenderPipeline::addBefore(const std::string& other, std::string name, std::function<void()> draw) {
    return insert(other, 0, std::move(name), std::move(draw));
}

bool RenderPipeline::addAfter(const std::string& other, std::string name, std::function<void()> draw) {
    return insert(other, 1, std::move(name), std::move(draw));
}

bool RenderPipeline::remove(const std::string& name) {
    if (!editable(name)) return false;
    return std::erase_if(passes_, [&](const RenderPass& p) { return p.name == name; }) > 0;
}

RenderPass* RenderPipeline::find(const std::string& name) {
    for (RenderPass& p : passes_)
        if (p.name == name) return &p;
    return nullptr;
}

bool RenderPipeline::setEnabled(const std::string& name, bool on) {
    RenderPass* p = find(name);
    if (p) p->enabled = on;
    return p != nullptr;
}

bool RenderPipeline::has(Layer layer) const {
    return std::any_of(passes_.begin(), passes_.end(), [&](const RenderPass& p) { return p.layer == layer && p.enabled; });
}

void RenderPipeline::draw(Layer layer) {
    drawing_ = true;
    for (RenderPass& p : passes_)
        if (p.layer == layer && p.enabled && p.draw) {
#ifdef TRACY_ENABLE
            // In Tracy every pass is a zone named after the pass ("scenes.world"...).
            ZoneNamedN(passZone, "pass", Profiler::tracyOn());
            passZone.Name(p.name.data(), p.name.size());  // nothing while Tracy is off
#endif
            p.draw();
        }
    drawing_ = false;
}

std::vector<std::string> RenderPipeline::names(Layer layer) const {
    std::vector<std::string> out;
    for (const RenderPass& p : passes_)
        if (p.layer == layer) out.push_back(p.name);
    return out;
}

}  // namespace px
