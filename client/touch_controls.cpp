#include "touch_controls.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace px;

namespace {
constexpr float STICK_R = 34, KNOB_R = 14;
constexpr float STICK_DEAD = 0.18f;          // of STICK_R: a resting thumb does not walk
constexpr float PINCH_STEP = 1.35f;          // finger distance ratio for one zoom step
constexpr Color FILL{24, 20, 32, 150}, FILL_DOWN{90, 76, 60, 210}, RING{230, 210, 160, 200}, LABEL{255, 240, 200, 255};
constexpr Color OUTLINE{10, 8, 14, 200};

void disc(Graphics& gfx, Vec2 c, float r, Color col) {
    constexpr int N = 28;
    Vertex v[N + 1];
    int idx[N * 3];
    auto fc = [&](Vertex& x) { x.r = col.r / 255.f, x.g = col.g / 255.f, x.b = col.b / 255.f, x.a = col.a / 255.f; };
    v[0].pos = c;
    fc(v[0]);
    for (int i = 0; i < N; ++i) {
        float a = i * 6.2831853f / N;
        v[i + 1].pos = {c.x + std::cos(a) * r, c.y + std::sin(a) * r};
        fc(v[i + 1]);
        idx[i * 3] = 0, idx[i * 3 + 1] = i + 1, idx[i * 3 + 2] = (i + 1) % N + 1;
    }
    gfx.geometry(v, N + 1, idx, N * 3);
}

void ring(Graphics& gfx, Vec2 c, float r, float width, Color col) {
    constexpr int N = 28;
    Vertex v[N * 2];
    int idx[N * 6];
    for (int i = 0; i < N; ++i) {
        float a = i * 6.2831853f / N;
        Vec2 d{std::cos(a), std::sin(a)};
        v[i * 2].pos = c + d * r;
        v[i * 2 + 1].pos = c + d * (r - width);
        for (Vertex* x : {&v[i * 2], &v[i * 2 + 1]})
            x->r = col.r / 255.f, x->g = col.g / 255.f, x->b = col.b / 255.f, x->a = col.a / 255.f;
        int j = (i + 1) % N;
        int* t = idx + i * 6;
        t[0] = i * 2, t[1] = i * 2 + 1, t[2] = j * 2;
        t[3] = j * 2, t[4] = i * 2 + 1, t[5] = j * 2 + 1;
    }
    gfx.geometry(v, N * 2, idx, N * 6);
}

void centeredText(Graphics& gfx, Vec2 c, const std::string& s, Color col) {
    gfx.text(std::round(c.x - gfx.textWidth(s) / 2.f), std::round(c.y - 4), s, col);
}
}  // namespace

TouchControls::Layout TouchControls::layout(int viewW, int viewH) {
    Layout l;
    float w = (float)viewW, h = (float)viewH;
    l.hit = {{w - 46, h - 52}, 28};
    l.use = {{w - 110, h - 34}, 22};
    l.craft = {{w - 34, h - 124}, 22};
    l.pause = {w - 28, 4, 24, 22};
    l.help = {w - 56, 4, 24, 22};
    l.stickRest = {STICK_R + 22, h - STICK_R - 22};
    return l;
}

bool TouchControls::held(Owner o) const {
    return std::any_of(owners_.begin(), owners_.end(), [o](const auto& kv) { return kv.second == o; });
}

TouchControls::Result TouchControls::update(const Input& input, int viewW, int viewH,
                                            const std::function<bool(Vec2)>& onHud) {
    Result r;
    Layout l = layout(viewW, viewH);
    std::vector<Vec2> world;  // fingers on the world, for aiming and pinching
    bool worldBegan = false;

    for (const Input::Touch& t : input.touches()) {
        Vec2 p = t.pos;
        if (t.began) {
            Owner o = Owner::World;
            if (l.pause.contains(p)) o = Owner::Pause, r.pause = true;
            else if (l.help.contains(p)) o = Owner::Help, r.help = true;
            else if (l.hit.contains(p)) o = Owner::Hit;
            else if (l.use.contains(p)) o = Owner::Use;
            else if (l.craft.contains(p)) o = Owner::Craft, r.craft = true;
            else if (onHud(p)) o = Owner::Hud, r.hudTap = p;
            else if (!stickFinger_ && p.x < viewW * 0.45f && p.y > 30) {
                // The joystick appears under the thumb, kept whole on the screen.
                o = Owner::Stick;
                stickFinger_ = t.id;
                stickBase_ = {std::clamp(p.x, STICK_R + 4, viewW * 0.45f), std::clamp(p.y, STICK_R + 30, viewH - STICK_R - 4.f)};
            }
            owners_[t.id] = o;
        }
        auto it = owners_.find(t.id);
        if (it == owners_.end()) continue;  // went down before the controls were shown
        if (it->second == Owner::Stick) {
            Vec2 d = p - stickBase_;
            float len = d.length();
            if (len > STICK_R) d = d * (STICK_R / len), len = STICK_R;
            stickKnob_ = d;
            float k = len / STICK_R;
            r.move = k < STICK_DEAD ? Vec2{} : d.normalized() * ((k - STICK_DEAD) / (1 - STICK_DEAD));
        } else if (it->second == Owner::World && !t.ended) {
            world.push_back(p);
            worldBegan = worldBegan || t.began;
        }
    }
    r.primary = held(Owner::Hit);
    r.secondary = held(Owner::Use);

    // Two fingers on the world zoom; one aims (a tap on an object hits it, holding keeps hitting).
    if (world.size() >= 2) {
        float dist = (world[0] - world[1]).length();
        if (pinch_ <= 0) pinch_ = dist;
        else if (dist > pinch_ * PINCH_STEP) r.zoom = 1, pinch_ = dist;
        else if (dist < pinch_ / PINCH_STEP) r.zoom = -1, pinch_ = dist;
    } else {
        if (world.size() == 1 && pinch_ <= 0) r.worldFinger = world[0], r.worldTap = worldBegan;
        if (world.empty()) pinch_ = 0;
    }

    for (const Input::Touch& t : input.touches()) {
        if (!t.ended) continue;
        if (stickFinger_ == t.id) stickFinger_.reset(), stickKnob_ = {};
        owners_.erase(t.id);
    }
    // A finger that vanished without an "up" (the app went to the background) lets go too.
    std::erase_if(owners_, [&](const auto& kv) {
        return std::none_of(input.touches().begin(), input.touches().end(), [&](const Input::Touch& t) { return t.id == kv.first; });
    });
    if (stickFinger_ && !owners_.count(*stickFinger_)) stickFinger_.reset(), stickKnob_ = {};
    return r;
}

void TouchControls::draw(Graphics& gfx, int viewW, int viewH, const std::string& useLabel) const {
    Layout l = layout(viewW, viewH);

    // Joystick: faint at rest, under the thumb while held.
    if (stickFinger_) {
        ring(gfx, stickBase_, STICK_R + 1.5f, 1.5f, OUTLINE);
        disc(gfx, stickBase_, STICK_R, FILL);
        ring(gfx, stickBase_, STICK_R, 2, RING);
        disc(gfx, stickBase_ + stickKnob_, KNOB_R, {230, 210, 160, 170});
        ring(gfx, stickBase_ + stickKnob_, KNOB_R, 2, {255, 240, 200, 230});
    } else {
        disc(gfx, l.stickRest, STICK_R, {24, 20, 32, 90});
        ring(gfx, l.stickRest, STICK_R, 2, {230, 210, 160, 90});
        disc(gfx, l.stickRest, KNOB_R, {230, 210, 160, 70});
    }

    auto button = [&](const Circle& c, const std::string& label, bool down, bool enabled) {
        ring(gfx, c.c, c.r + 1.5f, 1.5f, OUTLINE);  // a dark edge, so the button stands out on sand and snow too
        disc(gfx, c.c, c.r, down ? FILL_DOWN : FILL);
        ring(gfx, c.c, c.r, 2, enabled ? RING : Color{130, 120, 110, 140});
        centeredText(gfx, c.c, label, enabled ? LABEL : Color{150, 140, 130, 200});
    };
    button(l.hit, "Бити", held(Owner::Hit), true);
    button(l.use, useLabel.empty() ? "—" : useLabel, held(Owner::Use), !useLabel.empty());
    button(l.craft, "Крафт", held(Owner::Craft), true);

    auto square = [&](Rect rc, const std::string& label, bool down) {
        gfx.panel(rc, down ? FILL_DOWN : FILL, RING);
        centeredText(gfx, {rc.x + rc.w / 2, rc.y + rc.h / 2}, label, LABEL);
    };
    square(l.pause, "II", held(Owner::Pause));
    square(l.help, "?", held(Owner::Help));
}
