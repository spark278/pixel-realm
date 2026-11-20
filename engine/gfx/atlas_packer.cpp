#include "gfx/atlas_packer.h"

#include <algorithm>
#include <numeric>

namespace px {

AtlasLayout packAtlas(const std::vector<Vec2i>& sizes, int pageSize, int pad) {
    AtlasLayout out;
    out.places.resize(sizes.size());
    std::vector<size_t> order(sizes.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return sizes[a].y > sizes[b].y; });

    int px = 0, py = 0, shelf = 0;
    for (size_t i : order) {
        int w = sizes[i].x + pad * 2, h = sizes[i].y + pad * 2;
        if (w > pageSize || h > pageSize) {  // oversized image: a page of its own
            out.pages.push_back({w, h, h, false});
            out.places[i] = {(int)out.pages.size() - 1, 0, 0};
            px = pageSize;  // force a fresh page for the next one
            continue;
        }
        if (out.pages.empty() || px + w > pageSize) {
            px = 0;
            py += shelf;
            shelf = 0;
        }
        if (out.pages.empty() || py + h > pageSize || !out.pages.back().shared) {
            out.pages.push_back({pageSize, pageSize, 0, true});
            px = py = shelf = 0;
        }
        out.places[i] = {(int)out.pages.size() - 1, px, py};
        out.pages.back().used = std::max(out.pages.back().used, py + h);
        px += w;
        shelf = std::max(shelf, h);
    }
    return out;
}

}  // namespace px
