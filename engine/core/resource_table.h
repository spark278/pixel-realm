#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace px {

// A resource of type T in a ResourceTable: just a slot number, cheap to copy and to look up (no string
// compare). A handle stays valid as long as its table, across reloads, because a slot never moves.
template <class T>
struct Handle {
    uint32_t index = UINT32_MAX;
    bool valid() const { return index != UINT32_MAX; }
    explicit operator bool() const { return valid(); }
    friend bool operator==(Handle, Handle) = default;
};

// Named resources in stable slots (sprites, sounds). A slot is made the first time its id is asked
// for (handle) or defined (set, assign) and stays until clear(), so a handle, a reference or a pointer
// to the value never dangles: a reload changes the value in place. A slot whose resource is not
// defined, yet or any more, holds the fallback (e.g. the magenta "missing" sprite) and is not loaded().
// Every change bumps the slot's version and the table's, so caches know what to refresh.
// No locking: an owner read from other threads (the audio callback) locks around it.
template <class T>
class ResourceTable {
public:
    explicit ResourceTable(T fallback = {}) : fallback_(std::move(fallback)) {}

    // The value of slots without a resource (and of invalid handles).
    void setFallback(T fallback) {
        fallback_ = std::move(fallback);
        for (Slot& s : slots_)
            if (!s.loaded) s.value = fallback_, bump(s);
    }
    const T& fallback() const { return fallback_; }

    // The slot of `id`, made (holding the fallback) when there is none: a game can take handles before
    // the data is loaded, and they start working once it is.
    Handle<T> handle(std::string_view id) {
        if (Handle<T> h = find(id)) return h;
        Handle<T> h{(uint32_t)slots_.size()};
        slots_.push_back({std::string(id), fallback_, 0, false});
        index_.emplace(slots_.back().id, h.index);
        return h;
    }
    // Invalid when `id` has no slot.
    Handle<T> find(std::string_view id) const {
        auto it = index_.find(id);
        return it == index_.end() ? Handle<T>{} : Handle<T>{it->second};
    }

    Handle<T> set(std::string_view id, T value) {
        Handle<T> h = handle(id);
        Slot& s = slots_[h.index];
        s.value = std::move(value);
        s.loaded = true;
        bump(s);
        return h;
    }
    // Back to the fallback; the slot and its handles stay.
    void unset(Handle<T> h) {
        if (!h || !slots_[h.index].loaded) return;
        Slot& s = slots_[h.index];
        s.value = fallback_;
        s.loaded = false;
        bump(s);
    }
    // A whole reload: every id of `next` is set, every other slot is unset.
    void assign(std::map<std::string, T, std::less<>> next) {
        for (uint32_t i = 0; i < slots_.size(); ++i)
            if (!next.count(slots_[i].id)) unset(Handle<T>{i});
        for (auto& [id, value] : next) set(id, std::move(value));
    }

    const T& get(Handle<T> h) const { return h ? slots_[h.index].value : fallback_; }
    T& get(Handle<T> h) { return h ? slots_[h.index].value : fallback_; }
    bool loaded(Handle<T> h) const { return h && slots_[h.index].loaded; }
    uint64_t version(Handle<T> h) const { return h ? slots_[h.index].version : 0; }
    const std::string& id(Handle<T> h) const {
        static const std::string none;
        return h ? slots_[h.index].id : none;
    }

    // Changes whenever any slot changes.
    uint64_t version() const { return version_; }
    size_t slots() const { return slots_.size(); }
    size_t size() const {  // loaded resources
        size_t n = 0;
        for (const Slot& s : slots_) n += s.loaded;
        return n;
    }
    // fn(id, value) for every loaded resource, in id order.
    template <class F>
    void forEach(F&& fn) const {
        for (auto& [id, i] : index_)
            if (slots_[i].loaded) fn(slots_[i].id, slots_[i].value);
    }
    template <class F>
    void forEach(F&& fn) {
        for (auto& [id, i] : index_)
            if (slots_[i].loaded) fn(slots_[i].id, slots_[i].value);
    }

    // Drops every slot: handles taken before are invalid after this (shutdown only).
    void clear() {
        slots_.clear();
        index_.clear();
        ++version_;
    }

private:
    struct Slot {
        std::string id;
        T value;
        uint64_t version = 0;
        bool loaded = false;
    };
    void bump(Slot& s) { s.version = ++version_; }

    std::deque<Slot> slots_;  // a deque never moves its elements when it grows
    std::map<std::string, uint32_t, std::less<>> index_;
    T fallback_;
    uint64_t version_ = 1;
};

}  // namespace px
