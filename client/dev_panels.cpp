// Tabs of the dev window (the console key, see DevTools): player inspector, world settings, content and
// sprite browsers, audio. And the console's suggestions: commands, then their arguments (items for give...).
#include <algorithm>
#include <cstdint>
#include <cctype>
#include <iterator>

#include "core/files.h"
#include "core/log.h"
#include "game_app.h"
#include "imgui.h"

using namespace px;

namespace {
ImTextureID texId(const Sprite& s) { return (ImTextureID)(intptr_t)s.texture->native(); }

void spriteImage(const Sprite& s, float maxSize, int frame = 0) {
    float scale = std::max(1.f, std::floor(std::min(maxSize / s.w, maxSize / s.h)));
    if (s.w * scale > maxSize || s.h * scale > maxSize) scale = std::min(maxSize / s.w, maxSize / s.h);
    Rect src = s.src(frame);
    ImVec2 uv0(src.x / s.texture->w(), src.y / s.texture->h()), uv1((src.x + src.w) / s.texture->w(), (src.y + src.h) / s.texture->h());
    ImGui::Image(texId(s), {s.w * scale, s.h * scale}, uv0, uv1);
}
}  // namespace

void GameApp::addDevTabs() {
    dev.addTab("Гравець", [this] { drawPlayerPanel(); });
    dev.addTab("Світ", [this] { drawWorldPanel(); });
    dev.addTab("Контент", [this] { drawContentPanel(); });
    dev.addTab("Спрайти", [this] { drawSpritesPanel(); });
    dev.addTab("Звук", [this] { drawAudioPanel(); });
    dev.onComplete = [this](const std::string& line) { return complete(line); };
}

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);  // ASCII ids; Cyrillic is compared as is
    return s;
}

// Prefix matches first, then the ones that only contain the text.
struct Matcher {
    std::vector<ConsoleSuggestion> prefix, inside;
    void add(const std::string& typed, const std::string& key, const std::string& alsoKey, ConsoleSuggestion s) {
        std::string k = lower(key), t = lower(typed);
        if (k.starts_with(t)) prefix.push_back(std::move(s));
        else if (k.find(t) != std::string::npos || (!alsoKey.empty() && alsoKey.find(typed) != std::string::npos))
            inside.push_back(std::move(s));
    }
    std::vector<ConsoleSuggestion> result() {
        prefix.insert(prefix.end(), std::make_move_iterator(inside.begin()), std::make_move_iterator(inside.end()));
        return std::move(prefix);
    }
};
}  // namespace

// Like the Source console: the command first, then its first argument (items for give, on/off...).
std::vector<ConsoleSuggestion> GameApp::complete(const std::string& line) {
    Matcher m;
    size_t space = line.find(' ');
    if (space == std::string::npos) {
        std::vector<Game::CommandInfo> all = {
            {"reload", "перезавантажити все (контент, скрипти, спрайти, звуки, клавіші)"},
            {"regen", "перегенерувати незмінені чанки"},
            {"save", "зберегти світ"},
            {"new", "new [seed] — новий світ"},
            {"zoom", "zoom <1-8>"},
            {"editor", "редактор світу (F2)"},
            {"shaders", "shaders on|off"},
            {"title", "вийти в головне меню"},
        };
        for (Game::CommandInfo& c : game_.commands())
            if (std::none_of(all.begin(), all.end(), [&](auto& a) { return a.name == c.name; })) all.push_back(std::move(c));
        std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.name < b.name; });
        for (const Game::CommandInfo& c : all) m.add(line, c.name, "", {c.name + " ", c.name, c.help});
        return m.result();
    }
    std::string cmd = line.substr(0, space), arg = line.substr(space + 1);
    if (arg.find(' ') != std::string::npos) return {};  // only the first argument is suggested
    if (cmd == "give") {
        const Content& c = game_.content();
        for (size_t i = 1; i < c.items.size(); ++i) {
            const ItemDef& d = c.items[i];
            m.add(arg, d.id, d.name, {"give " + d.id + " ", d.id, d.name, &assets.sprite(d.icon)});
        }
    } else if (cmd == "shaders") {
        m.add(arg, "on", "", {"shaders on", "on", "увімкнути (Vulkan)"});
        m.add(arg, "off", "", {"shaders off", "off", "вимкнути"});
    } else if (cmd == "zoom") {
        for (int z = 1; z <= 8; ++z) m.add(arg, std::to_string(z), "", {"zoom " + std::to_string(z), std::to_string(z), ""});
    } else if (cmd == "time") {
        const std::pair<const char*, const char*> hours[] = {{"6", "світанок"}, {"12", "полудень"}, {"18", "вечір"}, {"0", "північ"}};
        for (auto [h, hint] : hours) m.add(arg, h, hint, {std::string("time ") + h, h, hint});
    }
    return m.result();
}
void GameApp::drawPlayerPanel() {
    Player& p = game_.player();
    const Content& content = game_.content();
    ImGui::DragFloat2("Позиція", &p.pos.x, 0.1f);
    ImGui::SliderFloat("Здоров'я", &p.health, 0, 100);
    ImGui::SliderFloat("Ситість", &p.hunger, 0, 100);
    ImGui::Checkbox("Режим бога (без голоду)", &game_.godMode);
    ImGui::SeparatorText("Інвентар");
    for (int i = 0; i < HOTBAR_SIZE; ++i) {
        InventorySlot& s = p.slots[i];
        ImGui::PushID(i);
        if (s.item != NONE) spriteImage(assets.sprite(content.item(s.item).icon), 20);
        else ImGui::Dummy({20, 20});
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170);
        if (ImGui::BeginCombo("##item", s.item ? content.item(s.item).name.c_str() : "—")) {
            if (ImGui::Selectable("—", s.item == NONE)) s = {};
            for (size_t k = 1; k < content.items.size(); ++k)
                if (ImGui::Selectable(content.items[k].name.c_str(), s.item == k)) s = {(ItemId)k, std::max(1, s.count)};
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(70);
        if (ImGui::InputInt("##n", &s.count, 1, 10)) {
            s.count = std::clamp(s.count, 0, s.item ? content.item(s.item).stack : 0);
            if (s.count == 0) s = {};
        }
        ImGui::PopID();
    }
}

void GameApp::drawWorldPanel() {
    World& w = game_.world();
    ImGui::Text("Seed: %u", w.seed());
    ImGui::Text("Чанків: %d (змінених %d)", (int)w.loadedChunks(), (int)w.modifiedChunks());
    const WorldRenderer::Stats& st = world_.stats();
    ImGui::Text("Блоки ґрунту: %d на екрані, %d у кеші, %d зібрано зараз", st.blocksDrawn, st.blocksCached, st.blocksBuilt);
    ImGui::Text("Окремих тайлів: %d, об'єктів: %d", st.looseTiles, st.objects);
    ImGui::Text("Спрайтів у шарі глибини: %d (відсічено %d), викликів малювання: %d", st.sprites.sprites, st.sprites.culled,
                st.sprites.drawCalls);
    ImGui::Text("Чанків у черзі генерації: %d", (int)w.pendingChunks());
    ImGui::Text("Атлас: %d сторінок", assets.atlasPages());
    float t = game_.timeOfDay() * 24.f;
    if (ImGui::SliderFloat("Година", &t, 0, 24, "%.1f")) game_.setTimeOfDay(t / 24.f);
    ImGui::Checkbox("Зупинити час", &game_.freezeTime);
    int z = engine.renderer.zoom();
    if (ImGui::SliderInt("Зум", &z, 1, 8)) engine.setZoom(z);
    ImGui::SeparatorText("Новий світ");
    ImGui::InputInt("Seed", &newSeed_);
    if (ImGui::Button("Створити світ з цим seed")) onCommand("new " + std::to_string((unsigned)newSeed_));
    ImGui::SameLine();
    if (ImGui::Button("Випадковий")) onCommand("new");
    if (ImGui::Button("Перегенерувати незмінені чанки")) onCommand("regen");
    ImGui::TextDisabled("Корисно після редагування content/worldgen.lua");
    ImGui::SeparatorText("Дії");
    if (ImGui::Button("Перезавантажити все")) onCommand("reload");
    ImGui::SameLine();
    if (ImGui::Button("Зберегти (F5)")) onCommand("save");
    ImGui::Checkbox("Гаряче перезавантаження", &watcher.enabled);
    ImGui::SameLine();
    ImGui::Checkbox("Редактор світу (F2)", &editor_.active);
    ImGui::TextDisabled("Дані: %s", Files::root().c_str());
}

void GameApp::drawContentPanel() {
    const Content& c = game_.content();
    if (ImGui::Button("Перезавантажити контент і скрипти")) {
        game_.reloadContent();
        game_.reloadScripts();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(або просто збережи .lua файл)");
    if (!game_.lastError().empty()) ImGui::TextWrapped("Помилка: %s", game_.lastError().c_str());

    if (ImGui::BeginTabBar("content")) {
        if (ImGui::BeginTabItem("Предмети")) {
            for (size_t i = 1; i < c.items.size(); ++i) {
                const ItemDef& d = c.items[i];
                ImGui::PushID((int)i);
                spriteImage(assets.sprite(d.icon), 24);
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::Text("%s  (%s)", d.name.c_str(), d.id.c_str());
                ImGui::TextDisabled("стак %d%s%s", d.stack, d.food ? ", їжа" : "", d.tool.empty() ? "" : (", інструмент: " + d.tool).c_str());
                ImGui::EndGroup();
                ImGui::SameLine(ImGui::GetContentRegionMax().x - 90);
                if (ImGui::SmallButton("+1")) game_.addItem((ItemId)i, 1);
                ImGui::SameLine();
                if (ImGui::SmallButton("+10")) game_.addItem((ItemId)i, 10);
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Об'єкти")) {
            for (size_t i = 1; i < c.objects.size(); ++i) {
                const ObjectDef& d = c.objects[i];
                spriteImage(assets.sprite(d.sprite), 32);
                ImGui::SameLine();
                ImGui::Text("%s (%s)\nhp %d%s, дроп: %s %d-%d%s", d.name.c_str(), d.id.c_str(), d.hp, d.solid ? ", твердий" : "",
                            c.item(d.drop).id.c_str(), d.dropMin, d.dropMax, d.light.radius > 0 ? ", світиться" : "");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Ґрунти")) {
            for (size_t i = 1; i < c.grounds.size(); ++i) {
                const GroundDef& d = c.grounds[i];
                for (auto& s : d.sprites) {
                    spriteImage(assets.sprite(s), 32);
                    ImGui::SameLine();
                }
                ImGui::Text("%s (%s)%s", d.name.c_str(), d.id.c_str(), d.walkable ? "" : ", непрохідний");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Рецепти")) {
            for (size_t i = 0; i < c.recipes.size(); ++i) {
                const RecipeDef& r = c.recipes[i];
                std::string cost;
                for (auto [item, n] : r.cost) cost += std::to_string(n) + " " + c.item(item).name + "  ";
                ImGui::BulletText("%s x%d  ←  %s", c.item(r.result).name.c_str(), r.count, cost.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Біоми")) {
            for (const BiomeDef& b : c.biomes)
                ImGui::BulletText("%s: %s, висота %.2f-%.2f, вологість %.2f-%.2f, шарів об'єктів %d", b.id.c_str(),
                                  c.ground(b.ground).id.c_str(), b.heightMin, b.heightMax, b.moistureMin, b.moistureMax,
                                  (int)b.layers.size());
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void GameApp::drawSpritesPanel() {
    ImGui::InputTextWithHint("##filter", "фільтр", spriteFilter_, sizeof spriteFilter_);
    ImGui::SameLine();
    if (ImGui::Button("Перезавантажити")) assets.loadSprites();
    ImGui::TextDisabled("Заміни PNG у data/sprites — гра підхопить за секунду");
    ImGui::BeginChild("grid");
    float avail = ImGui::GetContentRegionAvail().x;
    int perRow = std::max(1, (int)(avail / 76)), n = 0;
    assets.sprites().forEach([&](const std::string& id, const Sprite& s) {
        if (spriteFilter_[0] && id.find(spriteFilter_) == std::string::npos) return;
        if (n++ % perRow) ImGui::SameLine();
        ImGui::BeginGroup();
        spriteImage(s, 64, s.frameAt(time()));
        ImGui::TextDisabled("%.10s", id.c_str());
        ImGui::EndGroup();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\n%s\n%dx%d, кадрів %d, foot (%d, %d)", id.c_str(), s.file.c_str(), s.w, s.h, s.frames, s.footX, s.footY);
    });
    ImGui::EndChild();
}

void GameApp::drawAudioPanel() {
    ImGui::SliderFloat("Загальна", &audio.masterVolume, 0, 1);
    ImGui::SliderFloat("Ефекти", &audio.sfxVolume, 0, 1);
    ImGui::SliderFloat("Музика", &audio.musicVolume, 0, 1);
    ImGui::SeparatorText("Звуки");
    for (const std::string& id : audio.soundIds()) {
        ImGui::PushID(id.c_str());
        if (ImGui::SmallButton(">")) audio.play(id);
        ImGui::SameLine();
        ImGui::TextUnformatted(id.c_str());
        ImGui::PopID();
    }
}
