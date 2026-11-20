#pragma once
#include <cstdint>
#include <vector>

#include "core/math.h"
#include "gfx/assets.h"
#include "gfx/graphics.h"

namespace px {

// Collects sprites for one layer, sorts them by depth and draws them with as few draw calls as possible:
// every run of neighbouring sprites on the same atlas page becomes one Graphics::geometry call.
//
//   batch.begin(Rect{0, 0, viewW, viewH});        // sprites wholly outside are dropped
//   batch.sprite(tree, 0, x, y, depth);           // isometric depth, e.g. tile x + y
//   batch.end(gfx);                               // sort, build quads, draw
//
// Higher depth is drawn later (in front); equal depth keeps the order of submission, so a shadow
// added just before its owner with the same depth stays under it. Placement, rounding and tint
// are exactly those of Graphics::sprite, so switching to the batch does not move a pixel.
// The batch knows nothing about SDL: building the quads (prepare) is separate from drawing them.
class SpriteBatch {
public:
    struct Stats {
        int sprites = 0;    // added and visible
        int culled = 0;     // dropped by the cull rectangle
        int drawCalls = 0;  // geometry calls in the last end()
    };
    // Sprites that share one texture and follow each other after sorting: quads [first, first + count).
    struct Run {
        const Texture* texture;
        int first, count;
    };

    // Starts a new batch. With a cull rectangle (pixels of the target) sprites that do not touch it are dropped.
    void begin();
    void begin(Rect cull);
    // Same arguments as Graphics::sprite plus the depth. Returns false when the sprite was culled.
    bool sprite(const Sprite& s, int frame, float x, float y, float depth, Color tint = WHITE, uint8_t alpha = 255,
                bool flipX = false);
    // A sprite stretched into `dst`, like Graphics::spriteIn (tint.a is the opacity).
    bool spriteIn(const Sprite& s, int frame, Rect dst, float depth, Color tint = WHITE);
    // Sorts and draws everything added since begin() into the current target of `gfx`.
    void end(Graphics& gfx);

    // Off: sprites are drawn in the order they were added (e.g. tiles already in back-to-front order).
    bool sortByDepth = true;

    // end() without drawing: sorts and fills vertices() and runs(). For tests and custom renderers.
    void prepare();
    const std::vector<Vertex>& vertices() const { return vertices_; }  // four corners per quad
    const std::vector<Run>& runs() const { return runs_; }
    int size() const { return (int)items_.size(); }
    const Stats& stats() const { return stats_; }

private:
    struct Item {
        float depth;
        uint32_t order;
        const Texture* texture;
        Rect src, dst;
        Color color;
        bool flipX;
    };
    bool add(const Texture* t, Rect src, Rect dst, float depth, Color color, bool flipX);

    std::vector<Item> items_;
    std::vector<Vertex> vertices_;
    std::vector<Run> runs_;
    std::vector<int> indices_;  // 0 1 2 0 2 3 per quad, shared by every run
    Rect cull_{};
    bool culling_ = false;
    Stats stats_;
};

}  // namespace px
