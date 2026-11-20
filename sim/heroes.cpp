#include "heroes.h"

#include <algorithm>
#include <sstream>

namespace {
// A name comes from a text field: tabs and line breaks would break the line format.
std::string clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t tab; (tab = line.find('\t', start)) != std::string::npos; start = tab + 1)
        parts.push_back(line.substr(start, tab - start));
    parts.push_back(line.substr(start));
    return parts;
}
}  // namespace

std::string HeroRoster::serialize() const {
    std::ostringstream out;
    out << "last " << last << "\n";
    for (const Appearance& a : heroes)
        out << "hero " << clean(a.name) << '\t' << clean(a.body) << '\t' << clean(a.hair) << '\t' << clean(a.build) << '\t'
            << a.skin << '\t' << a.hairColor << '\t' << a.eyes << '\t' << a.underwear << "\n";
    return out.str();
}

HeroRoster HeroRoster::parse(const std::string& text) {
    HeroRoster roster;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line) && (int)roster.heroes.size() < MAX) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("last ", 0) == 0) {
            roster.last = std::atoi(line.c_str() + 5);
        } else if (line.rfind("hero ", 0) == 0) {
            auto f = splitTabs(line.substr(5));
            if (f.size() != 8) continue;
            Appearance a;
            a.name = f[0], a.body = f[1], a.hair = f[2], a.build = f[3];
            a.skin = std::atoi(f[4].c_str()), a.hairColor = std::atoi(f[5].c_str());
            a.eyes = std::atoi(f[6].c_str()), a.underwear = std::atoi(f[7].c_str());
            roster.heroes.push_back(a);
        }
    }
    roster.last = roster.heroes.empty() ? 0 : std::clamp(roster.last, 0, (int)roster.heroes.size() - 1);
    return roster;
}
