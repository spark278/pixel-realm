#include "editor.h"

#include <algorithm>
#include <cstdint>
#include <unordered_set>

#include "imgui.h"

using namespace px;

namespace {
constexpr size_t MAX_UNDO = 100;
constexpr int MAX_FILL = 4096;  // tiles per flood fill, so a click on the ocean does not hang the game

ImTextureID texId(const Sprite& s) { return (ImTextureID)(intptr_t)s.texture->native(); }

// Sprite preview as an ImGui image button, scaled to fit `size`.
bool spriteButton(const char* id, const Sprite& s, float size, bool selected) {
    float scale = std::min(size / s.w, size / s.h);
    ImVec2 uv0((float)s.x / s.texture->w(), (float)s.y / s.texture->h());
    ImVec2 uv1((float)(s.x + s.w) / s.texture->w(), (float)(s.y + s.h) / s.texture->h());
    if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    bool clicked = ImGui::ImageButton(id, texId(s), {s.w * scale, s.h * scale}, uv0, uv1);
    if (selected) ImGui::PopStyleColor();
    return clicked;
}
}  // namespace

std::vector<Vec2i> Editor::brushTiles(Vec2i c) const {
    std::vector<Vec2i> out;
    int r = brush / 2;
    for (int y = c.y - r; y < c.y - r + brush; ++y)
        for (int x = c.x - r; x < c.x - r + brush; ++x) out.push_back({x, y});
    return out;
}

void Editor::record(Game& game, Vec2i t) {
    for (const Change& c : current_)
        if (c.tile == t) return;  // keep the state from before the stroke
    current_.push_back({t, game.world().ground(t.x, t.y), game.world().object(t.x, t.y)});
}

void Editor::update(Game& game, std::optional<Vec2i> tile, bool paint) {
    World& world = game.world();
    if (!paint || !tile) {
        if (stroke_ && !current_.empty()) {
            undo_.push_back(std::move(current_));
            if (undo_.size() > MAX_UNDO) undo_.erase(undo_.begin());
        }
        current_.clear();
        stroke_ = false;
        return;
    }
    bool first = !stroke_;
    stroke_ = true;

    switch (tool) {
    case Tool::Pick:
        if (first) {
            if (ObjectId o = world.object(tile->x, tile->y)) {
                object = o;
                tool = Tool::Object;
            } else {
                ground = world.ground(tile->x, tile->y);
                tool = Tool::Ground;
            }
        }
        break;
    case Tool::Fill:
        if (first) floodFill(game, *tile);
        break;
    default:
        for (Vec2i t : brushTiles(*tile)) {
            if (tool == Tool::Ground && world.ground(t.x, t.y) != ground) {
                record(game, t);
                world.setGround(t.x, t.y, ground);
            } else if (tool == Tool::Object && world.object(t.x, t.y) != object) {
                record(game, t);
                world.setObject(t.x, t.y, object);
            } else if (tool == Tool::Erase && world.object(t.x, t.y) != NONE) {
                record(game, t);
                world.setObject(t.x, t.y, NONE);
            }
        }
    }
}

void Editor::floodFill(Game& game, Vec2i start) {
    World& world = game.world();
    GroundId from = world.ground(start.x, start.y);
    if (from == ground) return;
    std::vector<Vec2i> stack{start};
    std::unordered_set<uint64_t> seen;
    int filled = 0;
    while (!stack.empty() && filled < MAX_FILL) {
        Vec2i t = stack.back();
        stack.pop_back();
        uint64_t k = (uint64_t(uint32_t(t.x)) << 32) | uint32_t(t.y);
        if (!seen.insert(k).second || world.ground(t.x, t.y) != from) continue;
        record(game, t);
        world.setGround(t.x, t.y, ground);
        ++filled;
        stack.push_back({t.x + 1, t.y});
        stack.push_back({t.x - 1, t.y});
        stack.push_back({t.x, t.y + 1});
        stack.push_back({t.x, t.y - 1});
    }
}

void Editor::undo(Game& game) {
    if (undo_.empty()) return;
    for (auto it = undo_.back().rbegin(); it != undo_.back().rend(); ++it) {
        game.world().setGround(it->tile.x, it->tile.y, it->ground);
        game.world().setObject(it->tile.x, it->tile.y, it->object);
    }
    undo_.pop_back();
}

void Editor::drawPalette(Game& game, const Assets& assets) {
    if (!active) return;
    const Content& content = game.content();
    ImGui::SetNextWindowPos({ImGui::GetIO().DisplaySize.x - 410, 40}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({400, 520}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Редактор світу (F2)", &active)) {
        ImGui::End();
        return;
    }
    const char* tools[] = {"Ґрунт", "Об'єкт", "Гумка", "Заливка", "Піпетка"};
    for (int i = 0; i < 5; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::RadioButton(tools[i], tool == (Tool)i)) tool = (Tool)i;
    }
    ImGui::SliderInt("Пензель", &brush, 1, 15);
    ImGui::SliderFloat("Швидкість камери", &cameraSpeed, 4, 60, "%.0f");
    ImGui::Checkbox("Зупинити час", &game.freezeTime);
    ImGui::TextDisabled("ЛКМ малює, Ctrl+Z скасовує (%d кроків)", (int)undo_.size());
    ImGui::TextDisabled("WASD рухає камеру, гравець стоїть");
    ImGui::Separator();

    float avail = ImGui::GetContentRegionAvail().x;
    int perRow = std::max(1, (int)(avail / 52));
    if (ImGui::CollapsingHeader("Ґрунти", ImGuiTreeNodeFlags_DefaultOpen)) {
        for (size_t i = 1; i < content.grounds.size(); ++i) {
            const GroundDef& g = content.grounds[i];
            const Sprite& s = assets.sprite(g.sprites.empty() ? g.id : g.sprites[0]);
            ImGui::PushID((int)i);
            if (spriteButton("g", s, 40, (tool == Tool::Ground || tool == Tool::Fill) && ground == i)) {
                ground = (GroundId)i;
                if (tool != Tool::Fill) tool = Tool::Ground;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (%s)", g.name.c_str(), g.id.c_str());
            ImGui::PopID();
            if ((i % perRow) != 0 && i + 1 < content.grounds.size()) ImGui::SameLine();
        }
    }
    if (ImGui::CollapsingHeader("Об'єкти", ImGuiTreeNodeFlags_DefaultOpen)) {
        for (size_t i = 1; i < content.objects.size(); ++i) {
            const ObjectDef& o = content.objects[i];
            ImGui::PushID(1000 + (int)i);
            if (spriteButton("o", assets.sprite(o.sprite), 40, tool == Tool::Object && object == i)) {
                object = (ObjectId)i;
                tool = Tool::Object;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (%s)", o.name.c_str(), o.id.c_str());
            ImGui::PopID();
            if ((i % perRow) != 0 && i + 1 < content.objects.size()) ImGui::SameLine();
        }
    }
    ImGui::End();
}
