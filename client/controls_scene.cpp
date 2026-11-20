// Settings -> Controls: every input action with its keys. Click a key (or Enter / A on a row) and
// press the new one; Esc cancels, Backspace removes it. The keys go to settings.lua (Input does it).
#include <algorithm>
#include <cmath>
#include <string>

#include "game_app.h"

using namespace px;

namespace {
constexpr float ROW_H = 14, CELL_W = 96, CELL_GAP = 4;
constexpr Color TEXT{214, 196, 170, 255}, DIM{150, 130, 110, 255}, GOLD{255, 210, 120, 255}, HEAD{236, 172, 72, 255};

const char* contextTitle(const std::string& context) {
    if (context.empty()) return "Усюди";
    if (context == "menu") return "Меню";
    if (context == "game") return "У світі";
    if (context == "editor") return "Редактор світу";
    return context.c_str();
}

// Columns: two keyboard / mouse keys and one gamepad input.
struct Column {
    Input::Device device;
    int index;
    const char* title;
};
constexpr Column COLUMNS[] = {
    {Input::Device::KeyboardMouse, 0, "Клавіша"},
    {Input::Device::KeyboardMouse, 1, "Ще одна"},
    {Input::Device::Gamepad, 0, "Геймпад"},
};
}  // namespace

class GameApp::ControlsScene : public Scene {
public:
    explicit ControlsScene(GameApp& app) : app_(app), input_(app.input) {}
    const char* name() const override { return "controls"; }
    const char* inputContext() const override { return "menu"; }
    bool overlay() const override { return true; }
    bool pausesBelow() const override { return false; }

    void onExit() override {
        input_.cancelCapture();
        app_.engine.saveSettings();
    }
    void update(float) override;
    void renderUi() override;

private:
    // A row of the list: a context heading (action == nullptr) or an action.
    struct Row {
        const Input::Action* action;
        std::string context;
    };
    std::vector<Row> rows() const;
    void startCapture(const Input::Action& a, const Column& c) {
        input_.capture(a.name, c.device, c.index);
        captureColumn_ = (int)(&c - COLUMNS);
        app_.audio.play("ui_click");
    }
    std::string fit(std::string s, float w) const;

    GameApp& app_;
    Input& input_;
    int selected_ = 0;   // index of an action in Input::actions()
    float scroll_ = 0;   // list offset in view pixels
    bool follow_ = false;  // scroll the selected row into view on the next draw
    int captureColumn_ = 0;  // where the key being waited for goes
    Vec2 lastMouse_;
};

void GameApp::openControls() { scenes.push<ControlsScene>(*this); }

std::vector<GameApp::ControlsScene::Row> GameApp::ControlsScene::rows() const {
    std::vector<Row> out;
    std::string context = "\x01";  // none yet
    for (const Input::Action& a : input_.actions()) {
        if (a.context != context) out.push_back({nullptr, context = a.context});
        out.push_back({&a, a.context});
    }
    return out;
}

void GameApp::ControlsScene::update(float) {
    if (!onTop() || input_.capturing()) return;
    int n = (int)input_.actions().size();
    if (n == 0) return;
    selected_ = std::clamp(selected_, 0, n - 1);
    if (input_.pressed("close")) {
        scenes().pop();
        return;
    }
    if (input_.pressed("menu_up")) selected_ = (selected_ + n - 1) % n, follow_ = true, app_.audio.play("ui_hover");
    if (input_.pressed("menu_down")) selected_ = (selected_ + 1) % n, follow_ = true, app_.audio.play("ui_hover");
    if (input_.pressed("menu_select")) {
        // The keyboard picks the first key column, a gamepad its own column.
        bool pad = input_.lastDevice() == Input::Device::Gamepad;
        startCapture(input_.actions()[selected_], COLUMNS[pad ? 2 : 0]);
    }
    scroll_ -= input_.wheel * ROW_H * 2;
}

std::string GameApp::ControlsScene::fit(std::string s, float w) const {
    if (s == "`") s = "~";
    if (app_.gfx.textWidth(s) <= w) return s;
    while (!s.empty() && app_.gfx.textWidth(s + ".") > w) {
        s.pop_back();
        while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();  // a whole UTF-8 letter
    }
    return s + ".";
}

void GameApp::ControlsScene::renderUi() {
    Graphics& gfx = app_.gfx;
    MenuStyle& style = app_.style_;
    int viewW = app_.viewW(), viewH = app_.viewH();
    gfx.fillRect({0, 0, (float)viewW, (float)viewH}, {6, 4, 8, 160});
    Rect panel{0, 0, std::min(viewW - 16.f, 470.f), std::min(viewH - 16.f, 420.f)};
    panel.x = std::round((viewW - panel.w) / 2), panel.y = std::round((viewH - panel.h) / 2);
    style.panel(panel);
    const std::string title = "Керування";
    style.goldText(std::round(panel.x + (panel.w - gfx.textWidth(title, 2)) / 2), panel.y + 10, title, 2);

    float cellsX = panel.x + panel.w - 10 - 3 * CELL_W - 2 * CELL_GAP;
    auto cellX = [&](int c) { return cellsX + c * (CELL_W + CELL_GAP); };
    float headY = panel.y + 34;
    gfx.text(panel.x + 12, headY, "Дія", DIM);
    for (int c = 0; c < 3; ++c) gfx.text(std::round(cellX(c) + (CELL_W - gfx.textWidth(COLUMNS[c].title)) / 2), headY, COLUMNS[c].title, DIM);

    // The list, scrolled inside its own area.
    Rect area{panel.x + 6, headY + 12, panel.w - 12, panel.h - (headY + 12 - panel.y) - MenuStyle::BUTTON_H - 26};
    std::vector<Row> list = rows();
    float contentH = list.size() * ROW_H;
    if (follow_) {
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].action == &input_.actions()[selected_]) {
                float top = i * ROW_H - (i > 0 && !list[i - 1].action ? ROW_H : 0);  // keep its heading in view
                scroll_ = std::clamp(scroll_, i * ROW_H + ROW_H - area.h, top);
            }
        follow_ = false;
    }
    scroll_ = std::clamp(scroll_, 0.f, std::max(0.f, contentH - area.h));
    bool interactive = onTop() && !input_.capturing();
    const auto& actions = input_.actions();
    bool mouseMoved = std::abs(input_.mouseView.x - lastMouse_.x) + std::abs(input_.mouseView.y - lastMouse_.y) > 0.5f;
    gfx.setClip(area);
    for (size_t i = 0; i < list.size(); ++i) {
        float y = std::round(area.y + i * ROW_H - scroll_);
        if (y + ROW_H < area.y || y > area.y + area.h) continue;
        const Row& row = list[i];
        if (!row.action) {
            gfx.text(panel.x + 12, y + 4, contextTitle(row.context), HEAD);
            gfx.fillRect({panel.x + 12 + gfx.textWidth(contextTitle(row.context)) + 6, y + 8, cellX(2) + CELL_W - panel.x - 18 - gfx.textWidth(contextTitle(row.context)), 1}, {90, 62, 36, 255});
            continue;
        }
        const Input::Action& a = *row.action;
        int index = (int)(row.action - actions.data());
        Rect rowRect{area.x, y, area.w, ROW_H};
        bool inArea = style.ui.hovered(area);
        // Hovering selects only when the mouse moves, so a resting cursor never fights the keyboard.
        if (interactive && inArea && style.ui.hovered(rowRect) && mouseMoved) selected_ = index;
        if (index == selected_) gfx.fillRect({area.x + 2, y, area.w - 4, ROW_H - 1}, {60, 38, 22, 150});
        gfx.text(panel.x + 16, y + 3, fit(a.label, cellsX - panel.x - 20), a.changed() ? GOLD : TEXT);
        for (int c = 0; c < 3; ++c) {
            Rect cell{cellX(c), y + 1, CELL_W, ROW_H - 2};
            std::vector<std::string> keys = input_.keys(a.name, COLUMNS[c].device);
            bool waiting = input_.capturing(a.name) && captureColumn_ == c;
            std::string text = COLUMNS[c].index < (int)keys.size() ? keys[COLUMNS[c].index] : "";
            if (waiting) text = std::fmod(app_.time(), 0.8f) < 0.4f ? "?" : "";
            bool hot = interactive && inArea && style.ui.hovered(cell);
            bool lit = hot || waiting;
            gfx.fillRect(cell, lit ? Color{70, 44, 24, 240} : Color{24, 17, 14, 225});
            gfx.rect(cell, lit ? HEAD : Color{90, 62, 36, 255});
            std::string shown = fit(text, CELL_W - 6);
            gfx.text(std::round(cell.x + (CELL_W - gfx.textWidth(shown)) / 2), cell.y + 2, shown, waiting ? GOLD : TEXT);
            if (hot && input_.mouseClicked) startCapture(a, COLUMNS[c]);
        }
    }
    gfx.resetClip();
    lastMouse_ = input_.mouseView;
    if (contentH > area.h) {  // scroll bar
        float h = std::max(12.f, area.h * area.h / contentH), t = scroll_ / (contentH - area.h);
        gfx.fillRect({area.x + area.w - 2, area.y + (area.h - h) * t, 2, h}, {170, 120, 60, 200});
    }

    // Footer: what to press, reset and back.
    float fy = area.y + area.h + 4;
    std::string hint = input_.capturing() ? "Натисніть нову клавішу:  Esc — скасувати,  Backspace — прибрати"
                                          : "Клік по клавіші — змінити.  Колесо — гортати.";
    if (input_.capturing() && std::fmod(app_.time(), 1.f) < 0.25f) hint.clear();
    gfx.text(std::round(panel.x + (panel.w - gfx.textWidth(hint)) / 2), fy, hint, input_.capturing() ? GOLD : DIM);
    float bw = 150, by = panel.y + panel.h - MenuStyle::BUTTON_H - 6;
    if (style.button({std::round(panel.x + panel.w / 2 - bw - 6), by, bw, MenuStyle::BUTTON_H}, "Скинути все", false, interactive)) {
        input_.resetAll();
        app_.audio.play("ui_click");
    }
    if (style.button({std::round(panel.x + panel.w / 2 + 6), by, bw, MenuStyle::BUTTON_H}, "Назад", false, interactive)) scenes().pop();
}
