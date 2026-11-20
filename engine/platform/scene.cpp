#include "platform/scene.h"

#include "core/log.h"

namespace px {

bool Scene::onTop() const { return stack_ && stack_->top() == this; }

void SceneStack::push(std::unique_ptr<Scene> scene) { pending_.push_back({Op::Push, std::move(scene)}); }
void SceneStack::pop() { pending_.push_back({Op::Pop, nullptr}); }
void SceneStack::replace(std::unique_ptr<Scene> scene) { pending_.push_back({Op::Replace, std::move(scene)}); }
void SceneStack::clear() { pending_.push_back({Op::Clear, nullptr}); }

void SceneStack::popNow() {
    std::unique_ptr<Scene> s = std::move(scenes_.back());
    scenes_.pop_back();
    s->onExit();
    s->stack_ = nullptr;
}

void SceneStack::pushNow(std::unique_ptr<Scene> scene) {
    scene->stack_ = this;
    scenes_.push_back(std::move(scene));
    scenes_.back()->onEnter();
    Log::info("Scene: {} ({} on the stack)", scenes_.back()->name(), scenes_.size());
}

void SceneStack::applyPending() {
    // onEnter/onExit may queue more changes: they are applied in the same pass.
    while (!pending_.empty()) {
        std::vector<Op> ops = std::move(pending_);
        pending_.clear();
        for (Op& op : ops) {
            switch (op.kind) {
            case Op::Push:
                if (Scene* t = top()) t->onCovered();
                pushNow(std::move(op.scene));
                break;
            case Op::Pop:
                if (scenes_.empty()) break;
                popNow();
                if (Scene* t = top()) t->onUncovered();
                break;
            case Op::Replace:
                if (!scenes_.empty()) popNow();
                pushNow(std::move(op.scene));
                break;
            case Op::Clear:
                while (!scenes_.empty()) popNow();
                break;
            }
        }
    }
}

void SceneStack::shutdown() {
    pending_.clear();
    while (!scenes_.empty()) popNow();
}

size_t SceneStack::firstUpdated() const {
    for (size_t i = scenes_.size(); i-- > 0;)
        if (scenes_[i]->pausesBelow()) return i;
    return 0;
}

size_t SceneStack::firstDrawn() const {
    for (size_t i = scenes_.size(); i-- > 0;)
        if (!scenes_[i]->overlay()) return i;
    return 0;
}

void SceneStack::update(float dt) {
    for (size_t i = scenes_.size(), first = firstUpdated(); i-- > first;) scenes_[i]->update(dt);
}

void SceneStack::fixedTick(float dt) {
    for (size_t i = scenes_.size(), first = firstUpdated(); i-- > first;) scenes_[i]->fixedTick(dt);
}

void SceneStack::render() {
    for (size_t i = firstDrawn(); i < scenes_.size(); ++i) scenes_[i]->render();
}

void SceneStack::renderLightMap(float scale) {
    for (size_t i = firstDrawn(); i < scenes_.size(); ++i) scenes_[i]->renderLightMap(scale);
}

void SceneStack::renderUi() {
    for (size_t i = firstDrawn(); i < scenes_.size(); ++i) scenes_[i]->renderUi();
}

void SceneStack::onRendererLost() {
    for (auto& s : scenes_) s->onRendererLost();
}

}  // namespace px
