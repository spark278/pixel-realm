#include "world_renderer.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "character_art.h"
#include "core/profiler.h"

using namespace px;

namespace {
constexpr float PI = 3.14159265f;
constexpr int BLOCK_W = WorldRenderer::BLOCK * iso::TILE_W;  // 1024 px
constexpr int BLOCK_H = WorldRenderer::BLOCK * iso::TILE_H;  // 512 px
constexpr int BLOCK_HALF_W = BLOCK_W / 2;

Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t), 255};
}

// Sky light over the day: deep blue at night, warm at dawn/dusk, white at noon.
Color ambientFor(float timeOfDay) {
    float sun = (1 - std::cos(timeOfDay * 2 * PI)) * 0.5f;  // 0 midnight .. 1 noon
    float day = std::clamp((sun - 0.25f) / 0.4f, 0.f, 1.f);
    const Color night{50, 60, 110, 255}, dusk{235, 165, 125, 255}, noon{255, 255, 255, 255};
    return day < 0.5f ? mix(night, dusk, day * 2) : mix(dusk, noon, (day - 0.5f) * 2);
}

bool overlaps(Rect a, Rect b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

uint64_t blockKey(int bx, int by) { return (uint64_t(uint32_t(bx)) << 32) | uint32_t(by); }

// Neighbours of a tile, in the order of the edge overlays (tools/art/ground_blend.py): the four
// sides, then the four corners.
constexpr int EDGE_DIRS[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
}  // namespace

void WorldRenderer::rebuildCache(const Content& content) {
    groundSprites_.assign(content.grounds.size(), {});
    for (size_t i = 0; i < content.grounds.size(); ++i) {
        const GroundDef& g = content.grounds[i];
        GroundSprites& gs = groundSprites_[i];
        for (auto& id : g.sprites) gs.sprites.push_back(&assets_.sprite(id));
        for (auto& id : g.decor) gs.decor.push_back(&assets_.sprite(id));
        if (gs.sprites.empty()) gs.sprites.push_back(&assets_.sprite(g.id));
        gs.decorThreshold = gs.decor.empty() ? 0 : (int)(g.decorChance * 256);
        gs.blend = g.blend;
        for (int d = 0; g.blend > 0 && d < 8; ++d)
            for (int v = 0;; ++v) {
                const Sprite* e = assets_.find(g.id + "_edge_" + std::to_string(d) + "_" + std::to_string(v));
                if (!e) break;
                gs.edges[d].push_back(e);
            }
    }
    objectSprites_.assign(content.objects.size(), {});
    for (size_t i = 1; i < content.objects.size(); ++i) {
        const ObjectDef& o = content.objects[i];
        for (auto& id : o.sprites) objectSprites_[i].push_back(&assets_.sprite(id));
        if (objectSprites_[i].empty()) objectSprites_[i].push_back(&assets_.sprite(o.sprite));
    }
    for (int v = 0; v < CharacterArt::VIEW_COUNT; ++v)
        playerViews_[v] = &assets_.sprite(std::string("player_") + CharacterArt::VIEWS[v]);
    shadow_ = &assets_.sprite("shadow");
    outline_ = &assets_.sprite("tile_outline");
    ++epoch_;  // every cached ground block is now stale
}

const Sprite* WorldRenderer::groundSprite(const TileInfo& t) const {
    const GroundSprites& gs = groundSprites_[t.ground < groundSprites_.size() ? t.ground : 0];
    int v = t.variant;
    return v < gs.decorThreshold ? gs.decor[(v * 7) % gs.decor.size()] : gs.sprites[(v * 13) % gs.sprites.size()];
}

Vec2 WorldRenderer::worldToView(Vec2 w) const {
    Vec2 s = iso::toScreen(w.x, w.y);
    return {s.x + camera_.x, s.y + camera_.y};
}

Vec2 WorldRenderer::viewToWorld(Vec2 v) const { return iso::toWorld(v.x - camera_.x, v.y - camera_.y); }

// ---- ground block cache ----

void WorldRenderer::collectEdges(World& world, int x, int y, float sx, float sy, std::vector<EdgeDraw>& out) const {
    auto blendOf = [&](GroundId g) { return g < groundSprites_.size() ? groundSprites_[g].blend : 0; };
    int own = blendOf(world.tile(x, y).ground);
    for (int d = 0; d < 8; ++d) {
        GroundId n = world.tile(x + EDGE_DIRS[d][0], y + EDGE_DIRS[d][1]).ground;
        if (blendOf(n) <= own) continue;
        const auto& shapes = groundSprites_[n].edges[d];
        if (shapes.empty()) continue;
        uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)d * 83492791u;
        out.push_back({blendOf(n), shapes[(h >> 7) % shapes.size()], sx, sy});
    }
}

void WorldRenderer::drawEdges(std::vector<EdgeDraw>& edges) {
    std::stable_sort(edges.begin(), edges.end(), [](const EdgeDraw& a, const EdgeDraw& b) { return a.blend < b.blend; });
    for (const EdgeDraw& e : edges) tiles_.sprite(*e.sprite, 0, e.x, e.y, 0);
    edges.clear();
}

// A block's edges depend on the tiles around it too: its chunk's ground version and the chunks next to it.
uint64_t WorldRenderer::blockVersion(World& world, int bx, int by) {
    uint64_t v = world.groundVersion(bx * BLOCK, by * BLOCK);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            if (dx || dy) {
                int x = dx < 0 ? bx * BLOCK - 1 : dx > 0 ? (bx + 1) * BLOCK : bx * BLOCK;
                int y = dy < 0 ? by * BLOCK - 1 : dy > 0 ? (by + 1) * BLOCK : by * BLOCK;
                v = v * 1000003u + world.groundVersion(x, y);
            }
    return v;
}

bool WorldRenderer::buildBlock(GroundBlock& b, World& world, int bx, int by) {
    PROFILE("ground block build");
    // Tile sprites of the block, and how many animation frames the block needs.
    const Sprite* tiles[BLOCK * BLOCK];
    b.frames = 1;
    b.fps = 0;
    for (int j = 0; j < BLOCK; ++j)
        for (int i = 0; i < BLOCK; ++i) {
            const Sprite* s = groundSprite(world.tile(bx * BLOCK + i, by * BLOCK + j));
            tiles[j * BLOCK + i] = s;
            if (s->frames > b.frames && s->fps > 0) {
                b.frames = std::min(s->frames, MAX_BLOCK_FRAMES);
                b.fps = s->fps;
            }
        }

    for (int f = 0; f < MAX_BLOCK_FRAMES; ++f) {
        if (f >= b.frames) {
            b.tex[f].reset();
            continue;
        }
        if (!b.tex[f]) {
            b.tex[f] = gfx_.createTarget(BLOCK_W, BLOCK_H);
            if (!b.tex[f]) return false;
        }
        gfx_.pushTarget(b.tex[f]);
        gfx_.clear({0, 0, 0, 0});
        // Tile (i, j) of the block has its top corner at ((i - j) * TILE_W / 2, (i + j) * TILE_H / 2) relative to the block's top tile.
        tiles_.begin();
        for (int j = 0; j < BLOCK; ++j)
            for (int i = 0; i < BLOCK; ++i) {
                const Sprite* s = tiles[j * BLOCK + i];
                float sx = (float)(BLOCK_HALF_W + (i - j) * iso::TILE_W / 2), sy = (float)((i + j) * iso::TILE_H / 2);
                tiles_.sprite(*s, f % s->frames, sx, sy, 0);
                collectEdges(world, bx * BLOCK + i, by * BLOCK + j, sx, sy, edges_);
            }
        drawEdges(edges_);
        tiles_.end(gfx_);
        gfx_.popTarget();
    }
    return true;
}

// Fallback while a block waits for its cache: the tiles one by one, like before caching.
void WorldRenderer::drawBlockTiles(World& world, int bx, int by, float time, Rect view) {
    tiles_.begin(view);
    for (int j = 0; j < BLOCK; ++j)
        for (int i = 0; i < BLOCK; ++i) {
            int x = bx * BLOCK + i, y = by * BLOCK + j;
            const Sprite* s = groundSprite(world.tile(x, y));
            Vec2 top = worldToView({(float)x, (float)y});
            if (tiles_.sprite(*s, s->frameAt(time), top.x, top.y, 0)) ++stats_.looseTiles;
            collectEdges(world, x, y, top.x, top.y, edges_);
        }
    drawEdges(edges_);
    tiles_.end(gfx_);
}

void WorldRenderer::evictBlocks(size_t keep) {
    if (blocks_.size() <= keep) return;
    std::vector<std::pair<uint64_t, uint64_t>> byAge;  // lastUsed, key
    for (auto& [k, b] : blocks_) byAge.push_back({b.lastUsed, k});
    std::sort(byAge.begin(), byAge.end());
    for (size_t i = 0; i < byAge.size() - keep; ++i) {
        blocks_.erase(byAge[i].second);
    }
}

void WorldRenderer::releaseGpu() { blocks_.clear(); }

// ---- frame ----

void WorldRenderer::draw(Game& game, Vec2 cameraWorld, int viewW, int viewH, float time, float alpha,
                         const Highlight& highlight, bool drawPlayer) {
    PROFILE("world render");
    World& world = game.world();
    const Content& content = game.content();
    if (assets_.version() != assetsVersion_ || game.contentVersion() != contentVersion_) {
        rebuildCache(content);
        assetsVersion_ = assets_.version();
        contentVersion_ = game.contentVersion();
    }
    time_ = time;
    ++frame_;
    stats_ = {};
    ambient_ = ambientFor(game.timeOfDay());

    const Rect view{0, 0, (float)viewW, (float)viewH};
    Vec2 cs = iso::toScreen(cameraWorld.x, cameraWorld.y);
    camera_ = {std::round(viewW / 2.f - cs.x), std::round(viewH / 2.f - cs.y)};

    // Tile range covering the view.
    Vec2 corners[4] = {viewToWorld({0, 0}), viewToWorld({(float)viewW, 0}), viewToWorld({0, (float)viewH}),
                       viewToWorld({(float)viewW, (float)viewH})};
    float minX = corners[0].x, maxX = minX, minY = corners[0].y, maxY = minY;
    for (Vec2 c : corners) {
        minX = std::min(minX, c.x), maxX = std::max(maxX, c.x);
        minY = std::min(minY, c.y), maxY = std::max(maxY, c.y);
    }

    // Ground: cached blocks.
    {
        PROFILE("ground");
        int bx0 = floorDiv((int)std::floor(minX) - 1, BLOCK), bx1 = floorDiv((int)std::ceil(maxX) + 1, BLOCK);
        int by0 = floorDiv((int)std::floor(minY) - 1, BLOCK), by1 = floorDiv((int)std::ceil(maxY) + 1, BLOCK);
        int builds = 0, visible = 0;
        for (int by = by0; by <= by1; ++by)
            for (int bx = bx0; bx <= bx1; ++bx) {
                Vec2 top = worldToView({(float)(bx * BLOCK), (float)(by * BLOCK)});
                Rect dst{top.x - BLOCK_HALF_W, top.y, (float)BLOCK_W, (float)BLOCK_H};
                if (dst.x + dst.w < 0 || dst.x > viewW || dst.y + dst.h < 0 || dst.y > viewH) continue;
                ++visible;
                uint64_t version = blockVersion(world, bx, by);
                GroundBlock& b = blocks_[blockKey(bx, by)];
                b.lastUsed = frame_;
                bool fresh = b.tex[0] && b.version == version && b.epoch == epoch_;
                if (!fresh && builds < BUILDS_PER_FRAME) {
                    ++builds;
                    if (buildBlock(b, world, bx, by)) {
                        b.version = version;
                        b.epoch = epoch_;
                        fresh = true;
                        ++stats_.blocksBuilt;
                    }
                }
                if (!fresh) {
                    drawBlockTiles(world, bx, by, time, view);
                    continue;
                }
                int f = b.frames > 1 && b.fps > 0 ? (int)(time * b.fps) % b.frames : 0;
                gfx_.image(b.tex[f], dst);
                ++stats_.blocksDrawn;
            }
        // Keep what is on screen plus a ring around it; forget the rest (least recently used first).
        evictBlocks((size_t)visible + 48);
        stats_.blocksCached = (int)blocks_.size();
    }

    // Objects (with a margin: tall sprites poke in from below the view).
    const int margin = 4;
    int x0 = (int)std::floor(minX) - margin, x1 = (int)std::ceil(maxX) + margin;
    int y0 = (int)std::floor(minY) - margin, y1 = (int)std::ceil(maxY) + margin;

    lights_.clear();
    world.forEachLight(x0 - 6, y0 - 6, x1 + 6, y1 + 6, [&](int x, int y, ObjectId o) {
        lights_.push_back({{x + 0.5f, y + 0.5f}, content.object(o).light});
    });

    // Highlights lie on the ground, under everything else of the layer.
    batch_.begin(view);
    for (Vec2i t : highlight.tiles) {
        Vec2 top = worldToView({(float)t.x, (float)t.y});
        batch_.sprite(*outline_, 0, top.x, top.y, std::numeric_limits<float>::lowest(), highlight.color, highlight.alpha);
    }

    // The hero first: objects in front of it that cover its body fade out, so it never gets lost behind them.
    const Player& player = game.player();
    CharacterArt::View heroView = CharacterArt::viewFor(iso::toScreen(player.facing.x, player.facing.y), playerFlip_);
    Vec2 heroPos = player.renderPos(alpha);
    Vec2 heroV = worldToView(heroPos);
    float heroDepth = heroPos.x + heroPos.y;
    const Sprite& heroSprite = *playerViews_[heroView];
    // The body: the middle of the sprite, without the empty sides and the feet.
    Rect heroBody{heroV.x - heroSprite.footX + heroSprite.w * 0.3f, heroV.y - heroSprite.footY + heroSprite.h * 0.15f,
                  heroSprite.w * 0.4f, heroSprite.footY * 0.75f};
    float dt = std::clamp(time - fadeTime_, 0.f, 0.1f);
    fadeTime_ = time;

    objectRects_.clear();
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            ObjectId obj = world.object(x, y);
            if (obj == NONE || obj >= objectSprites_.size()) continue;
            const ObjectDef& def = content.object(obj);
            uint32_t h = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u;
            // Plants stand off the tile centre a little, so they don't line up in rows (drawing only).
            float jx = 0, jy = 0;
            if (def.jitter > 0) {
                jx = (((h >> 8) & 0xFF) / 255.f - 0.5f) * 2 * def.jitter;
                jy = (((h >> 16) & 0xFF) / 255.f - 0.5f) * 2 * def.jitter;
            }
            bool flip = def.mirror && (h >> 24) & 1;
            Vec2 v = worldToView({x + 0.5f + jx, y + 0.5f + jy});
            float shake = 0;
            auto hit = hits_.find(key({x, y}));
            if (hit != hits_.end()) {
                float age = time - hit->second;
                if (age < 0.2f) shake = std::sin(age * 70.f) * 2.f * (1 - age / 0.2f);
                else hits_.erase(hit);
            }
            const auto& variants = objectSprites_[obj];
            const Sprite* s = variants[h % variants.size()];
            float depth = x + y + 1.f + jx + jy;
            Rect rect{std::round(v.x - (flip ? s->w - 1 - s->footX : s->footX)), std::round(v.y - s->footY), (float)s->w, (float)s->h};
            bool covers = drawPlayer && depth > heroDepth && overlaps(rect, heroBody);
            uint8_t opacity = 255;
            auto fade = fades_.find(key({x, y}));
            if (covers || fade != fades_.end()) {
                Fade& f = covers && fade == fades_.end() ? fades_[key({x, y})] : fade->second;
                f.amount = std::clamp(f.amount + (covers ? dt : -dt) / FADE_SECONDS, 0.f, 1.f);
                f.frame = frame_;
                opacity = (uint8_t)std::lround(255 - f.amount * (255 - FADED_OPACITY));
            }
            if (!batch_.sprite(*s, s->frameAt(time + x * 0.37f), v.x + shake, v.y, depth, WHITE, opacity, flip)) continue;
            objectRects_.push_back({rect, {x, y}, depth});
        }
    // Forget fades that are over, or of objects no longer drawn.
    for (auto it = fades_.begin(); it != fades_.end();)
        it = it->second.frame != frame_ || it->second.amount <= 0 ? fades_.erase(it) : std::next(it);

    if (drawPlayer) {
        int frame = CharacterArt::frameFor(player.moving, player.walkDistance / CharacterArt::CYCLE_TILES, time);
        batch_.sprite(*shadow_, 0, heroV.x, heroV.y, heroDepth);  // same depth, added first: stays under the hero
        batch_.sprite(heroSprite, frame, heroV.x, heroV.y, heroDepth, WHITE, 255, playerFlip_);
    }

    batch_.end(gfx_);
    stats_.sprites = batch_.stats();
    stats_.objects = (int)objectRects_.size();
}

void WorldRenderer::drawLightMap(const Texture& softLight, float scale) {
    PROFILE("light map");
    gfx_.fill({ambient_.r, ambient_.g, ambient_.b, 255});
    // A light of radius R tiles is an ellipse on screen: one tile is TILE_W x TILE_H pixels, so the
    // world-space circle becomes R*sqrt(2)*TILE_W/2 wide and half as tall.
    for (const Light& l : lights_) {
        float flicker = 1.f + 0.06f * std::sin(time_ * 11.f + l.pos.x * 3.f);
        float rx = l.def.radius * flicker * (1.4142f * iso::TILE_W / 2) * scale, ry = rx * 0.5f;
        Vec2 c = worldToView(l.pos);
        Rect dst{c.x * scale - rx, c.y * scale - ry, rx * 2, ry * 2};
        gfx_.image(softLight, dst, {l.def.r, l.def.g, l.def.b, 255});
    }
}

std::optional<Vec2i> WorldRenderer::pickObject(Vec2 view) const {
    // The frontmost is the one the batch drew last: highest depth, and the later one of equal depths.
    const ObjectRect* best = nullptr;
    for (const ObjectRect& o : objectRects_)
        if (o.rect.contains(view) && (!best || o.depth >= best->depth)) best = &o;
    if (!best) return std::nullopt;
    return best->tile;
}
