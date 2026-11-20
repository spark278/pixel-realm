#pragma once
#include <vector>

#include "core/math.h"

namespace px {

// Where images go on atlas pages; pixels are copied by the caller (Assets).
// Shelf packing: tallest images first, left to right in rows, new page when one is full.
// Every image takes its size plus `pad` on each side. An image too big for a page gets
// an exact-size page of its own (shared = false).
struct AtlasLayout {
    struct Page {
        int w = 0, h = 0;
        int used = 0;  // rows actually taken (the last page can be trimmed to this)
        bool shared = true;
    };
    struct Place {
        int page = 0;
        int x = 0, y = 0;  // top-left of the padded cell
    };
    std::vector<Page> pages;
    std::vector<Place> places;  // one per input size, in input order
};

AtlasLayout packAtlas(const std::vector<Vec2i>& sizes, int pageSize, int pad);

}  // namespace px
