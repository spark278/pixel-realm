#pragma once
#include <functional>
#include <map>
#include <optional>

#include "gfx/graphics.h"
#include "platform/input.h"

// On-screen controls for phones, in view pixels: a floating joystick on the left half, round action
// buttons on the bottom right, pause and help in the top right corner. A finger belongs to the control
// it went down on until it lifts, so the joystick and a button work at the same time. Fingers on
// nothing else are on the world (aim and hold, or pinch with two of them to zoom).
// Shown while the last input device is the touch screen (or with --touch, for screenshots).
class TouchControls {
public:
    struct Result {
        px::Vec2 move;                       // screen direction, length 0..1
        bool primary = false;                // the hit button is held
        bool secondary = false;              // the use button is held
        std::optional<px::Vec2> worldFinger;  // a finger held on the world
        bool worldTap = false;               // ... and it went down this frame
        std::optional<px::Vec2> hudTap;      // a finger went down on the HUD (hotbar, crafting list)
        bool craft = false, pause = false, help = false;  // tapped this frame
        int zoom = 0;                        // pinch: +1 closer, -1 farther
    };

    bool shown(const px::Input& input) const { return forced || input.lastDevice() == px::Input::Device::Touch; }
    // `onHud` says whether a view point is on the HUD (those taps go to hudTap).
    Result update(const px::Input& input, int viewW, int viewH, const std::function<bool(px::Vec2)>& onHud);
    // `useLabel` names what the use button does now ("Їсти", "Ставити"); empty: it does nothing.
    void draw(px::Graphics& gfx, int viewW, int viewH, const std::string& useLabel) const;
    void reset() { owners_.clear(), stickFinger_.reset(), pinch_ = 0; }

    bool forced = false;  // --touch

private:
    enum class Owner { Stick, Hit, Use, Craft, Pause, Help, Hud, World };
    struct Circle {
        px::Vec2 c;
        float r;
        bool contains(px::Vec2 p) const { return (p - c).length() <= r + 4; }  // a little slack for fingers
    };
    struct Layout {
        Circle hit, use, craft;
        px::Rect pause, help;
        px::Vec2 stickRest;
    };
    static Layout layout(int viewW, int viewH);
    bool held(Owner o) const;

    std::map<uint64_t, Owner> owners_;
    std::optional<uint64_t> stickFinger_;
    px::Vec2 stickBase_, stickKnob_;
    float pinch_ = 0;  // finger distance when the pinch started or last zoomed; 0: no pinch
};
