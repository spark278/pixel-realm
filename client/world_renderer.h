#pragma once
#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "character_art.h"
#include "game.h"
#include "gfx/graphics.h"
#include "gfx/sprite_batch.h"

// Draws the isometric world: ground, objects and the player, depth-sorted.
//
// Ground is drawn in blocks of 16x16 tiles, each pre-rendered once into its own texture and
// redrawn only when that ground changes (editor, scripts, content or sprite reload). One draw
// call per block instead of 256 per block. Animated ground (water) keeps one texture per frame.
//
// Objects, the player and tile highlights go through one SpriteBatch: the engine sorts them by
// isometric depth, drops what is off the view and draws runs of one atlas page in a single call.
//
// Lighting is not baked into sprites: drawLightMap() renders ambient + point lights into a
// light map that the engine multiplies over the view (or the post shader does, with glow).
class WorldRenderer {
public:
    WorldRenderer(px::Graphics& gfx, const px::Assets& assets) : gfx_(gfx), assets_(assets) { tiles_.sortByDepth = false; }

    struct Highlight {
        std::vector<px::Vec2i> tiles;
        px::Color color{255, 230, 90, 255};
        uint8_t alpha = 200;
    };
    // `alpha` interpolates moving things between the last two simulation ticks.
    void draw(Game& game, px::Vec2 cameraWorld, int viewW, int viewH, float time, float alpha, const Highlight& highlight,
              bool drawPlayer);
    // Draws ambient light and every light of the last drawn frame into the current target.
    void drawLightMap(const px::Texture& softLight, float scale);
    // Frees GPU textures (before the renderer changes or the game quits).
    void releaseGpu();

    // Frontmost object whose sprite is under the given view point (from the last drawn frame).
    std::optional<px::Vec2i> pickObject(px::Vec2 view) const;
    px::Vec2 worldToView(px::Vec2 world) const;
    px::Vec2 viewToWorld(px::Vec2 view) const;
    void notifyHit(px::Vec2i tile, float time) { hits_[key(tile)] = time; }

    struct Stats {
        int blocksDrawn = 0, blocksBuilt = 0, blocksCached = 0, looseTiles = 0, objects = 0;
        px::SpriteBatch::Stats sprites;  // the depth-sorted layer of the last frame
    };
    const Stats& stats() const { return stats_; }

    static constexpr int BLOCK = 16;  // tiles per block side; a block always lies inside one chunk

private:
    static constexpr int MAX_BLOCK_FRAMES = 4;
    static constexpr int BUILDS_PER_FRAME = 6;  // spreads cache building so it never causes a hitch
    static constexpr float FADE_SECONDS = 0.25f;  // how long an object takes to fade out in front of the hero
    static constexpr uint8_t FADED_OPACITY = 100;

    struct GroundSprites {
        std::vector<const px::Sprite*> sprites, decor;
        int decorThreshold = 0;  // variant byte below this picks a decor sprite
        int blend = 0;
        std::array<std::vector<const px::Sprite*>, 8> edges;  // shapes per side of the lower tile (EDGE_DIRS)
    };
    // A higher ground's overlay on a tile, drawn after all tiles, lowest blend first.
    struct EdgeDraw {
        int blend;
        const px::Sprite* sprite;
        float x, y;
    };
    struct Light {
        px::Vec2 pos;
        LightDef def;
    };
    struct GroundBlock {
        std::array<px::Texture, MAX_BLOCK_FRAMES> tex;
        int frames = 1;
        float fps = 0;
        uint64_t version = 0, epoch = 0, lastUsed = 0;
    };

    void rebuildCache(const Content& content);
    const px::Sprite* groundSprite(const TileInfo& t) const;
    void collectEdges(World& world, int x, int y, float sx, float sy, std::vector<EdgeDraw>& out) const;
    void drawEdges(std::vector<EdgeDraw>& edges);
    uint64_t blockVersion(World& world, int bx, int by);
    bool buildBlock(GroundBlock& b, World& world, int bx, int by);
    void drawBlockTiles(World& world, int bx, int by, float time, px::Rect view);
    void evictBlocks(size_t keep);
    static uint64_t key(px::Vec2i t) { return (uint64_t(uint32_t(t.x)) << 32) | uint32_t(t.y); }

    px::Graphics& gfx_;
    const px::Assets& assets_;
    uint64_t assetsVersion_ = 0, contentVersion_ = 0;
    std::vector<GroundSprites> groundSprites_;
    std::vector<std::vector<const px::Sprite*>> objectSprites_;  // variants per object
    std::array<const px::Sprite*, CharacterArt::VIEW_COUNT> playerViews_{};
    const px::Sprite *shadow_ = nullptr, *outline_ = nullptr;
    bool playerFlip_ = false;  // the hero sprites face right; facing left mirrors them

    px::Vec2 camera_;  // view-space offset of the world origin
    px::Color ambient_{255, 255, 255, 255};
    float time_ = 0;
    uint64_t epoch_ = 1, frame_ = 0;
    Stats stats_;
    std::vector<Light> lights_;
    px::SpriteBatch batch_, tiles_;  // depth-sorted layer; ground tiles in drawing order
    std::vector<EdgeDraw> edges_;    // scratch for collectEdges
    struct ObjectRect {
        px::Rect rect;  // sprite on the view, without the hit shake
        px::Vec2i tile;
        float depth;
    };
    std::vector<ObjectRect> objectRects_;  // visible objects of the last frame
    std::unordered_map<uint64_t, float> hits_;
    // Objects in front of the hero fade out while they cover it, and back in after.
    struct Fade {
        float amount = 0;  // 0 opaque .. 1 faded
        uint64_t frame = 0;  // last frame the object was drawn
    };
    std::unordered_map<uint64_t, Fade> fades_;
    float fadeTime_ = 0;
    std::unordered_map<uint64_t, GroundBlock> blocks_;
};
