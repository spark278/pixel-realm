#pragma once
#include <iosfwd>
#include <memory>
#include <unordered_map>
#include <vector>

#include "content.h"
#include "core/math.h"
#include "iso.h"

namespace px {
class JobSystem;
}

constexpr int CHUNK_SIZE = 32;
constexpr int CHUNK_AREA = CHUNK_SIZE * CHUNK_SIZE;

struct Chunk {
    GroundId ground[CHUNK_AREA];
    ObjectId object[CHUNK_AREA];
    uint16_t objectHp[CHUNK_AREA];
    uint8_t variant[CHUNK_AREA];  // picks a sprite variant, purely visual
    int lights = 0;               // light-emitting objects inside, lets renderers skip dark chunks
    bool modified = false;        // only modified chunks are saved (and never unloaded)
    uint64_t groundVersion = 0;   // unique, changes whenever the ground layer changes (render caches)
};

class ChunkGenerator;  // background generation on the job system (world.cpp)

struct TileInfo {
    GroundId ground;
    ObjectId object;
    uint8_t variant;
};

// Infinite procedurally generated world, split into chunks created on first access.
// Terrain comes from the biome table in content, so changing biomes changes new chunks.
// prefetch() generates chunks ahead of time as jobs on the JobSystem (several at once); any chunk
// that is needed before it is ready is simply generated on the spot (same seed, same result).
class World {
public:
    World(const Content& content, uint32_t seed, px::JobSystem& jobs);
    ~World();
    World(World&&) noexcept;
    World& operator=(World&&) noexcept;

    // Queues missing chunks within `radius` chunks of the centers (nearest first) and adopts the
    // chunks the background jobs have finished. Call once per frame or tick.
    void prefetch(const std::vector<px::Vec2>& centers, int radius);
    // Drops queued work and waits for the running jobs. Must be called before content changes.
    void flushGeneration();
    size_t pendingChunks() const;
    // Ground layer version of the chunk containing tile (x, y).
    uint64_t groundVersion(int x, int y) { return chunkAt(x, y).groundVersion; }

    uint32_t seed() const { return seed_; }
    void setContent(const Content& content);

    GroundId ground(int x, int y);
    ObjectId object(int x, int y);
    uint16_t objectHp(int x, int y);
    uint8_t variant(int x, int y);
    TileInfo tile(int x, int y);  // everything about one tile with a single chunk lookup
    bool isBlocked(int x, int y);

    void setGround(int x, int y, GroundId g);
    void setObject(int x, int y, ObjectId o);
    // Deals damage and returns true when the object breaks (it is removed then).
    bool damageObject(int x, int y, int amount);

    // Calls fn(x, y, object) for every light-emitting object in the tile rectangle.
    template <class F>
    void forEachLight(int x0, int y0, int x1, int y1, F fn);

    px::Vec2i findSpawn();
    size_t loadedChunks() const { return chunks_.size(); }
    size_t modifiedChunks() const;
    // Forgets every chunk that was never changed so it regenerates with the current biomes.
    void dropUnmodifiedChunks();
    // Frees unmodified chunks farther than `radius` chunks from every center (they regenerate
    // identically when visited again), so memory stays flat however far players travel.
    void unloadFar(const std::vector<px::Vec2>& centers, int radius);
    // Translates stored ids after content was reloaded (old index -> new index).
    void remap(const std::vector<GroundId>& grounds, const std::vector<ObjectId>& objects);

    void save(std::ostream& out) const;
    bool load(std::istream& in);

private:
    Chunk& chunkAt(int x, int y);  // chunk containing tile (x, y), generated on demand
    static int index(int x, int y) { return (y & (CHUNK_SIZE - 1)) * CHUNK_SIZE + (x & (CHUNK_SIZE - 1)); }
    void generate(Chunk& c, int cx, int cy) const;
    void countLights(Chunk& c) const;
    static uint64_t nextVersion();
    static uint64_t key(int cx, int cy) { return (uint64_t(uint32_t(cx)) << 32) | uint32_t(cy); }

    const Content* content_;
    uint32_t seed_;
    px::JobSystem* jobs_;
    std::unordered_map<uint64_t, std::unique_ptr<Chunk>> chunks_;
    // Most lookups hit the same chunk as the previous one; remembering it skips the hash map.
    uint64_t lastKey_ = 0;
    Chunk* lastChunk_ = nullptr;
    std::unique_ptr<ChunkGenerator> generator_;
};

template <class F>
void World::forEachLight(int x0, int y0, int x1, int y1, F fn) {
    for (int cy = px::floorDiv(y0, CHUNK_SIZE); cy <= px::floorDiv(y1, CHUNK_SIZE); ++cy)
        for (int cx = px::floorDiv(x0, CHUNK_SIZE); cx <= px::floorDiv(x1, CHUNK_SIZE); ++cx) {
            Chunk& c = chunkAt(cx * CHUNK_SIZE, cy * CHUNK_SIZE);
            if (c.lights == 0) continue;
            for (int i = 0; i < CHUNK_AREA; ++i) {
                if (c.object[i] == NONE || content_->object(c.object[i]).light.radius <= 0) continue;
                int x = cx * CHUNK_SIZE + i % CHUNK_SIZE, y = cy * CHUNK_SIZE + i / CHUNK_SIZE;
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) fn(x, y, c.object[i]);
            }
        }
}
