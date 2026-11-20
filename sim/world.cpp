#include "world.h"

#include <cmath>
#include <cstdlib>
#include <istream>
#include <ostream>
#include <string>

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <unordered_set>

#include "core/job_system.h"
#include "core/noise.h"
#include "core/profiler.h"

using namespace px;

namespace {
float smoothstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// How far (in noise units) a point lies inside the area where biomes[k] wins: inside its own ranges and
// outside every earlier biome, which would win first. 0 at the biome's edge.
float biomeDepth(const std::vector<BiomeDef>& biomes, size_t k, float h, float m) {
    const BiomeDef& b = biomes[k];
    float d = std::min({h - b.heightMin, b.heightMax - h, m - b.moistureMin, b.moistureMax - m});
    for (size_t i = 0; i < k; ++i) {
        const BiomeDef& e = biomes[i];
        d = std::min(d, std::max({e.heightMin - h, h - e.heightMax, e.moistureMin - m, m - e.moistureMax}));
    }
    return std::max(d, 0.f);
}

// Pure function of (content, seed, chunk position): safe to run on any thread.
// Objects depend on their neighbours (spacing, near), so a margin around the chunk is worked out too, layer by
// layer, each layer a little further in than the one before. A tile's result depends only on the seed and
// the tiles around it, never on which chunk asked for it.
void generateChunk(const Content& content, uint32_t seed, Chunk& c, int cx, int cy) {
    const Rules& rules = content.rules;
    const std::vector<BiomeDef>& biomes = content.biomes;
    size_t layerCount = 0;
    for (const BiomeDef& b : biomes) layerCount = std::max(layerCount, b.layers.size());
    std::vector<int> nearReach(layerCount, 0), spaceReach(layerCount, 0);
    for (const BiomeDef& b : biomes)
        for (size_t k = 0; k < b.layers.size(); ++k) {
            nearReach[k] = std::max(nearReach[k], (int)std::ceil(b.layers[k].near));
            spaceReach[k] = std::max(spaceReach[k], (int)std::ceil(b.layers[k].spacing));
        }
    int margin = 0;
    for (size_t k = 0; k < layerCount; ++k) margin += nearReach[k] + spaceReach[k];

    const int n = CHUNK_SIZE + 2 * margin, ox = cx * CHUNK_SIZE - margin, oy = cy * CHUNK_SIZE - margin;
    std::vector<uint8_t> biomeAt(n * n), candidate(n * n);
    std::vector<float> depth(n * n);
    std::vector<ObjectId> object(n * n, NONE);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            int wx = ox + x, wy = oy + y, i = y * n + x;
            float height = fbm(wx / rules.heightScale, wy / rules.heightScale, seed, 5);
            float moisture = fbm(wx / rules.moistureScale + 300, wy / rules.moistureScale - 200, seed + 77, 4);
            // The first biome whose ranges match wins; the last one should be a catch-all.
            size_t k = biomes.size() - 1;
            for (size_t b = 0; b < biomes.size(); ++b)
                if (height >= biomes[b].heightMin && height < biomes[b].heightMax && moisture >= biomes[b].moistureMin &&
                    moisture < biomes[b].moistureMax) {
                    k = b;
                    break;
                }
            biomeAt[i] = (uint8_t)k;
            depth[i] = biomeDepth(biomes, k, height, moisture);
        }

    int lo = 0, hi = n;  // where the layers placed so far are known
    for (size_t k = 0; k < layerCount; ++k) {
        uint32_t ls = seed + 1000 + (uint32_t)k * 97;
        auto layerAt = [&](int i) { const BiomeDef& b = biomes[biomeAt[i]]; return k < b.layers.size() ? &b.layers[k] : nullptr; };

        // Candidates: free tiles that pass this layer's chance there.
        int clo = lo + nearReach[k], chi = hi - nearReach[k];
        std::fill(candidate.begin(), candidate.end(), 0);
        for (int y = clo; y < chi; ++y)
            for (int x = clo; x < chi; ++x) {
                int i = y * n + x, wx = ox + x, wy = oy + y;
                const ObjectLayer* l = layerAt(i);
                if (!l || object[i] != NONE) continue;
                float d = l->density;
                if (l->clearing >= 0)  // groves and clearings
                    d = l->clearing + (l->density - l->clearing) * smoothstep(0.42f, 0.58f, fbm(wx / l->patches, wy / l->patches, ls + 1, 3));
                if (l->near > 0) {  // next to something an earlier layer placed
                    int r = (int)std::ceil(l->near);
                    bool close = false;
                    for (int dy = -r; dy <= r && !close; ++dy)
                        for (int dx = -r; dx <= r && !close; ++dx)
                            close = dx * dx + dy * dy <= l->near * l->near && object[i + dy * n + dx] != NONE;
                    if (close) d = l->nearDensity;
                }
                if (l->edge > 0) d *= smoothstep(0, l->edge, depth[i]);
                if (l->rim > 0) d *= 1 - smoothstep(0, l->rim, depth[i]);
                candidate[i] = hashFloat(wx, wy, ls + 2) < d;
            }

        // A candidate stays if no candidate within its spacing has a higher priority.
        int plo = clo + spaceReach[k], phi = chi - spaceReach[k];
        for (int y = plo; y < phi; ++y)
            for (int x = plo; x < phi; ++x) {
                int i = y * n + x, wx = ox + x, wy = oy + y;
                if (!candidate[i]) continue;
                const ObjectLayer& l = *layerAt(i);
                uint32_t priority = hash2(wx, wy, ls + 3);
                int r = (int)std::ceil(l.spacing);
                bool wins = true;
                for (int dy = -r; dy <= r && wins; ++dy)
                    for (int dx = -r; dx <= r && wins; ++dx) {
                        if ((dx == 0 && dy == 0) || dx * dx + dy * dy > l.spacing * l.spacing || !candidate[i + dy * n + dx]) continue;
                        uint32_t other = hash2(wx + dx, wy + dy, ls + 3);
                        wins = other < priority || (other == priority && (dy > 0 || (dy == 0 && dx > 0)));
                    }
                if (!wins) continue;
                // Which object: by a slow noise, so the kinds grow in groups, with a little chance mixed in.
                float u = hashFloat(wx, wy, ls + 5);
                if (l.groups > 0)
                    u = std::clamp((fbm(wx / l.groups, wy / l.groups, ls + 4, 3) - 0.32f) / 0.36f + (u - 0.5f) * 0.35f, 0.f, 0.999f);
                float total = 0;
                for (auto [o, w] : l.objects) total += w;
                float acc = 0;
                for (auto [o, w] : l.objects) {
                    acc += w / total;
                    object[i] = o;
                    if (u < acc) break;
                }
            }
        lo = plo, hi = phi;
    }

    for (int ly = 0; ly < CHUNK_SIZE; ++ly)
        for (int lx = 0; lx < CHUNK_SIZE; ++lx) {
            int x = cx * CHUNK_SIZE + lx, y = cy * CHUNK_SIZE + ly;
            int i = ly * CHUNK_SIZE + lx, r = (ly + margin) * n + lx + margin;
            ObjectId obj = object[r];
            c.ground[i] = biomes[biomeAt[r]].ground;
            c.object[i] = obj;
            c.objectHp[i] = (uint16_t)content.object(obj).hp;
            c.variant[i] = (uint8_t)(hash2(x, y, seed + 11) & 0xFF);
            if (obj != NONE && content.object(obj).light.radius > 0) ++c.lights;
        }
}
}  // namespace

// Background chunk generation: a queue of chunk keys in, finished chunks out. Every request
// submits one job, and each job takes the nearest key still queued (not necessarily its own), so
// several chunks are generated at once, nearest first, and jobs left after flush() do nothing.
class ChunkGenerator {
public:
    ChunkGenerator(const Content* content, uint32_t seed, JobSystem& jobs) : content_(content), seed_(seed), jobs_(jobs) {}
    ~ChunkGenerator() { flush(); }  // the jobs use `this`

    void request(uint64_t key) {
        {
            std::lock_guard lock(mutex_);
            if (!queued_.insert(key).second) return;
            queue_.push_back(key);
        }
        jobs_.submit([this] { generateNext(); }, &group_);
    }

    std::vector<std::pair<uint64_t, std::unique_ptr<Chunk>>> takeReady() {
        std::lock_guard lock(mutex_);
        for (auto& [k, c] : ready_) queued_.erase(k);
        return std::move(ready_);
    }

    void flush() {
        {
            std::lock_guard lock(mutex_);
            queue_.clear();
        }
        jobs_.wait(group_);
        std::lock_guard lock(mutex_);
        ready_.clear();
        queued_.clear();
    }

    size_t pending() const {
        std::lock_guard lock(mutex_);
        return queued_.size();
    }

private:
    void generateNext() {
        uint64_t key;
        {
            std::lock_guard lock(mutex_);
            if (queue_.empty()) return;  // flushed
            key = queue_.front();
            queue_.pop_front();
        }
        auto chunk = std::make_unique<Chunk>();
        generateChunk(*content_, seed_, *chunk, int32_t(key >> 32), int32_t(key & 0xFFFFFFFF));
        std::lock_guard lock(mutex_);
        ready_.emplace_back(key, std::move(chunk));
    }

    const Content* content_;
    uint32_t seed_;
    JobSystem& jobs_;
    JobGroup group_;
    mutable std::mutex mutex_;
    std::deque<uint64_t> queue_;
    std::unordered_set<uint64_t> queued_;  // queued, in progress or ready but not adopted yet
    std::vector<std::pair<uint64_t, std::unique_ptr<Chunk>>> ready_;
};

uint64_t World::nextVersion() {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
}

World::World(const Content& content, uint32_t seed, JobSystem& jobs)
    : content_(&content), seed_(seed), jobs_(&jobs), generator_(std::make_unique<ChunkGenerator>(&content, seed, jobs)) {}
World::~World() = default;
World::World(World&&) noexcept = default;
World& World::operator=(World&&) noexcept = default;

void World::setContent(const Content& content) {
    content_ = &content;
    for (auto& [k, c] : chunks_) {
        countLights(*c);  // light radii may have changed
        c->groundVersion = nextVersion();
    }
}

void World::flushGeneration() {
    if (generator_) generator_->flush();
}

size_t World::pendingChunks() const { return generator_ ? generator_->pending() : 0; }

void World::prefetch(const std::vector<Vec2>& centers, int radius) {
    if (!generator_) return;
    for (auto& [k, c] : generator_->takeReady()) {
        auto& slot = chunks_[k];
        if (slot) continue;  // was needed earlier and generated on the spot
        c->groundVersion = nextVersion();
        slot = std::move(c);
    }
    // Missing chunks around each center, nearest first.
    std::vector<std::pair<int, uint64_t>> wanted;
    for (Vec2 center : centers) {
        int ccx = floorDiv((int)std::floor(center.x), CHUNK_SIZE), ccy = floorDiv((int)std::floor(center.y), CHUNK_SIZE);
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx) {
                uint64_t k = key(ccx + dx, ccy + dy);
                if (!chunks_.count(k)) wanted.push_back({dx * dx + dy * dy, k});
            }
    }
    std::sort(wanted.begin(), wanted.end());
    for (auto& [d, k] : wanted) generator_->request(k);
}

Chunk& World::chunkAt(int x, int y) {
    int cx = x >> 5, cy = y >> 5;  // floor division by CHUNK_SIZE (32)
    uint64_t k = key(cx, cy);
    if (lastChunk_ && k == lastKey_) return *lastChunk_;
    auto& slot = chunks_[k];
    if (!slot) {
        PROFILE("chunk gen (main)");
        slot = std::make_unique<Chunk>();
        generate(*slot, cx, cy);
        slot->groundVersion = nextVersion();
    }
    lastKey_ = k;
    lastChunk_ = slot.get();
    return *slot;
}

void World::countLights(Chunk& c) const {
    c.lights = 0;
    for (int i = 0; i < CHUNK_AREA; ++i)
        if (c.object[i] != NONE && content_->object(c.object[i]).light.radius > 0) ++c.lights;
}

void World::generate(Chunk& c, int cx, int cy) const { generateChunk(*content_, seed_, c, cx, cy); }

GroundId World::ground(int x, int y) { return chunkAt(x, y).ground[index(x, y)]; }
ObjectId World::object(int x, int y) { return chunkAt(x, y).object[index(x, y)]; }
uint16_t World::objectHp(int x, int y) { return chunkAt(x, y).objectHp[index(x, y)]; }
uint8_t World::variant(int x, int y) { return chunkAt(x, y).variant[index(x, y)]; }

TileInfo World::tile(int x, int y) {
    Chunk& c = chunkAt(x, y);
    int i = index(x, y);
    return {c.ground[i], c.object[i], c.variant[i]};
}

bool World::isBlocked(int x, int y) {
    Chunk& c = chunkAt(x, y);
    int i = index(x, y);
    return !content_->ground(c.ground[i]).walkable || content_->object(c.object[i]).solid;
}

void World::setGround(int x, int y, GroundId g) {
    Chunk& c = chunkAt(x, y);
    c.ground[index(x, y)] = g;
    c.modified = true;
    c.groundVersion = nextVersion();
}

void World::setObject(int x, int y, ObjectId o) {
    Chunk& c = chunkAt(x, y);
    int i = index(x, y);
    c.lights += (content_->object(o).light.radius > 0) - (content_->object(c.object[i]).light.radius > 0);
    c.object[i] = o;
    c.objectHp[i] = (uint16_t)content_->object(o).hp;
    c.modified = true;
}

bool World::damageObject(int x, int y, int amount) {
    Chunk& c = chunkAt(x, y);
    int i = index(x, y);
    if (c.object[i] == NONE) return false;
    c.modified = true;
    if (c.objectHp[i] > amount) {
        c.objectHp[i] = (uint16_t)(c.objectHp[i] - amount);
        return false;
    }
    if (content_->object(c.object[i]).light.radius > 0) --c.lights;
    c.object[i] = NONE;
    c.objectHp[i] = 0;
    return true;
}

Vec2i World::findSpawn() {
    GroundId wanted = content_->findGround(content_->rules.spawnGround);
    // Walk outward from the origin in growing squares until a free tile of the spawn ground appears.
    for (int r = 0; r < 512; ++r)
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x) {
                if (std::abs(x) != r && std::abs(y) != r) continue;
                if ((wanted == NONE || ground(x, y) == wanted) && !isBlocked(x, y) && object(x, y) == NONE) return {x, y};
            }
    return {0, 0};
}

size_t World::modifiedChunks() const {
    size_t n = 0;
    for (auto& [k, c] : chunks_) n += c->modified;
    return n;
}

void World::dropUnmodifiedChunks() {
    std::erase_if(chunks_, [](const auto& kv) { return !kv.second->modified; });
    lastChunk_ = nullptr;
}

void World::unloadFar(const std::vector<Vec2>& centers, int radius) {
    std::erase_if(chunks_, [&](const auto& kv) {
        if (kv.second->modified) return false;
        int cx = int32_t(kv.first >> 32), cy = int32_t(kv.first & 0xFFFFFFFF);
        for (Vec2 c : centers) {
            int dx = cx - floorDiv((int)std::floor(c.x), CHUNK_SIZE), dy = cy - floorDiv((int)std::floor(c.y), CHUNK_SIZE);
            if (std::abs(dx) <= radius && std::abs(dy) <= radius) return false;
        }
        return true;
    });
    lastChunk_ = nullptr;
}

void World::remap(const std::vector<GroundId>& grounds, const std::vector<ObjectId>& objects) {
    for (auto& [k, c] : chunks_)
        for (int i = 0; i < CHUNK_AREA; ++i) {
            c->ground[i] = c->ground[i] < grounds.size() ? grounds[c->ground[i]] : NONE;
            c->object[i] = c->object[i] < objects.size() ? objects[c->object[i]] : NONE;
        }
    for (auto& [k, c] : chunks_) {
        countLights(*c);
        c->groundVersion = nextVersion();
    }
}

// Format: magic, seed, ground and object id palettes (string ids, so saves survive content
// changes), then each modified chunk with its coordinates and layers.
namespace {
constexpr uint32_t WORLD_MAGIC = 0x50524C58;  // "PRLX"

void writeString(std::ostream& out, const std::string& s) {
    uint16_t n = (uint16_t)s.size();
    out.write(reinterpret_cast<const char*>(&n), sizeof n);
    out.write(s.data(), n);
}

bool readString(std::istream& in, std::string& s) {
    uint16_t n = 0;
    if (!in.read(reinterpret_cast<char*>(&n), sizeof n)) return false;
    s.resize(n);
    return bool(in.read(s.data(), n));
}
}  // namespace

void World::save(std::ostream& out) const {
    auto write = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
    write(WORLD_MAGIC);
    write(seed_);
    write(uint32_t(content_->grounds.size()));
    for (auto& g : content_->grounds) writeString(out, g.id);
    write(uint32_t(content_->objects.size()));
    for (auto& o : content_->objects) writeString(out, o.id);
    write(uint32_t(modifiedChunks()));
    for (auto& [k, c] : chunks_) {
        if (!c->modified) continue;
        write(k);
        out.write(reinterpret_cast<const char*>(c->ground), sizeof(c->ground));
        out.write(reinterpret_cast<const char*>(c->object), sizeof(c->object));
        out.write(reinterpret_cast<const char*>(c->objectHp), sizeof(c->objectHp));
    }
}

bool World::load(std::istream& in) {
    auto read = [&](auto& v) { return bool(in.read(reinterpret_cast<char*>(&v), sizeof(v))); };
    uint32_t magic = 0, count = 0;
    if (!read(magic) || magic != WORLD_MAGIC || !read(seed_)) return false;

    std::vector<GroundId> groundMap;
    std::vector<ObjectId> objectMap;
    std::string id;
    if (!read(count)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (!readString(in, id)) return false;
        groundMap.push_back(content_->findGround(id));
    }
    if (!read(count)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (!readString(in, id)) return false;
        objectMap.push_back(content_->findObject(id));
    }

    // The seed came from the file: the background generator must use it, not the old one.
    generator_.reset();  // its jobs must finish before a new generator takes over
    generator_ = std::make_unique<ChunkGenerator>(content_, seed_, *jobs_);
    chunks_.clear();
    lastChunk_ = nullptr;
    if (!read(count)) return false;
    for (uint32_t n = 0; n < count; ++n) {
        uint64_t k;
        if (!read(k)) return false;
        auto c = std::make_unique<Chunk>();
        generate(*c, int32_t(k >> 32), int32_t(k & 0xFFFFFFFF));
        in.read(reinterpret_cast<char*>(c->ground), sizeof(c->ground));
        in.read(reinterpret_cast<char*>(c->object), sizeof(c->object));
        in.read(reinterpret_cast<char*>(c->objectHp), sizeof(c->objectHp));
        if (!in) return false;
        c->modified = true;
        c->groundVersion = nextVersion();
        chunks_[k] = std::move(c);
    }
    remap(groundMap, objectMap);
    return true;
}
