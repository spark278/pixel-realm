#pragma once
#include <string>
#include <vector>

#include "game.h"

// The player's heroes, kept apart from the world: heroes.txt in the user folder. Plain text, one
// hero per line, so it is easy to read and fix by hand:
//   last 1
//   hero <name> TAB <body> TAB <hair> TAB <build> TAB <skin> TAB <hair colour> TAB <eyes> TAB <underwear>
struct HeroRoster {
    static constexpr int MAX = 3;
    std::vector<Appearance> heroes;
    int last = 0;  // the hero chosen last

    bool full() const { return (int)heroes.size() >= MAX; }
    std::string serialize() const;
    static HeroRoster parse(const std::string& text);  // skips broken lines
};
