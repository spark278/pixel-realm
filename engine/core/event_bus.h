#pragma once
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace px {

// Typed events between parts of the engine and the game, so neither has to know the other.
// Any struct is an event; the engine's own are in platform/engine_events.h.
//   Subscription sub = engine.events.subscribe<ViewResized>([this](const ViewResized& e) { ... });
//   engine.events.emit(ViewResized{w, h, zoom});  // delivered right now, on this thread
//   engine.events.post(ChunkReady{...});          // any thread; delivered by dispatch() (main thread, every frame)
// A Subscription unsubscribes when it is destroyed, so keep it as a member of the listener.
// subscribe and emit are for the main thread only. A listener may subscribe or unsubscribe while
// an event is being delivered: a new listener first hears the next event, a removed one hears no more.
class EventBus {
    struct Handler {
        std::function<void(const void*)> fn;
        bool alive = true;
    };
    using Lists = std::vector<std::vector<std::shared_ptr<Handler>>>;  // by event type

public:
    class Subscription {
    public:
        Subscription() = default;
        Subscription(Subscription&& o) noexcept { *this = std::move(o); }
        Subscription& operator=(Subscription&& o) noexcept {
            if (this != &o) {
                reset();
                lists_ = std::move(o.lists_), type_ = o.type_, handler_ = std::move(o.handler_);
            }
            return *this;
        }
        ~Subscription() { reset(); }

        void reset() {
            auto lists = lists_.lock();
            if (auto h = handler_.lock()) {
                h->alive = false;
                if (lists) std::erase((*lists)[type_], h);
            }
            lists_.reset(), handler_.reset();
        }
        // False after reset() or once the bus is gone.
        bool active() const { return !handler_.expired() && !lists_.expired(); }

    private:
        friend class EventBus;
        std::weak_ptr<Lists> lists_;
        size_t type_ = 0;
        std::weak_ptr<Handler> handler_;
    };

    EventBus() = default;
    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    template <class E, class F>
    [[nodiscard]] Subscription subscribe(F&& fn) {
        auto h = std::make_shared<Handler>();
        h->fn = [f = std::forward<F>(fn)](const void* e) { f(*static_cast<const E*>(e)); };
        list(typeOf<E>()).push_back(h);
        Subscription s;
        s.lists_ = lists_, s.type_ = typeOf<E>(), s.handler_ = h;
        return s;
    }

    template <class E>
    void emit(const E& e) {
        size_t type = typeOf<E>();
        if (type >= lists_->size() || (*lists_)[type].empty()) return;
        auto snapshot = (*lists_)[type];  // listeners may (un)subscribe from inside
        for (auto& h : snapshot)
            if (h->alive) h->fn(&e);
    }

    // Thread-safe: queues the event for the next dispatch().
    template <class E>
    void post(E e) {
        std::lock_guard lock(queueMutex_);
        queue_.push_back([this, e = std::move(e)] { emit(e); });
    }
    // Main thread: delivers what was posted before the call (events posted by listeners wait for the next one).
    void dispatch() {
        std::vector<std::function<void()>> now;
        {
            std::lock_guard lock(queueMutex_);
            now.swap(queue_);
        }
        for (auto& deliver : now) deliver();
    }

    template <class E>
    size_t listeners() const {
        size_t type = typeOf<E>();
        return type < lists_->size() ? (*lists_)[type].size() : 0;
    }

private:
    template <class E>
    static size_t typeOf() {
        static const size_t id = nextType_++;
        return id;
    }
    std::vector<std::shared_ptr<Handler>>& list(size_t type) {
        if (type >= lists_->size()) lists_->resize(type + 1);
        return (*lists_)[type];
    }

    inline static std::atomic<size_t> nextType_{0};
    std::shared_ptr<Lists> lists_ = std::make_shared<Lists>();  // shared with Subscriptions, which may outlive the bus
    std::mutex queueMutex_;
    std::vector<std::function<void()>> queue_;
};

using Subscription = EventBus::Subscription;

}  // namespace px
