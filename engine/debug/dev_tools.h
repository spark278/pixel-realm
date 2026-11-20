#pragma once
#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "platform/subsystem.h"

struct ImGuiInputTextCallbackData;

namespace px {

class JobSystem;
struct ResourceReport;
struct Sprite;

// One line of the console's suggestion list (Tab accepts it).
struct ConsoleSuggestion {
    std::string line;                // the whole input after accepting, e.g. "give berry "
    std::string label;               // what the list shows, e.g. "berry"
    std::string hint;                // greyed text after it, e.g. "Ягоди"
    const Sprite* icon = nullptr;    // drawn in front of the label
};

// Dear ImGui integration plus the engine's dev window: ONE window, opened with the console key,
// with tabs. The first tab is the console (log + command line with suggestions), then the engine's
// keys tab (Engine adds it: debug/input_tab.h), the last one is
// performance (frame time graph, job system, resources, profiler scopes); a game adds its own tabs
// in between with addTab. Off (AppConfig::devTools, headless): every call does nothing and the
// game's onDevUi is not called, so ImGui never runs.
//
// Console keys: Enter runs the line, Tab takes the selected (or first) suggestion, Up/Down walk the
// suggestions while there are some and the history otherwise.
class DevTools : public Subsystem {
public:
    static constexpr const char* CONSOLE = "Консоль";
    static constexpr const char* PERFORMANCE = "Продуктивність";
    static constexpr const char* KEYS = "Клавіші";  // added by the engine (debug/input_tab.h), first after the console

    const char* name() const override { return "dev tools"; }
    bool needsWindow() const override { return true; }
    bool init(Engine& engine) override;  // window layout is kept in <user folder>/imgui.ini
    void shutdown() override;
    // Renderer switch: the ImGui backends are rebuilt around the new renderer.
    void onRendererLost() override;
    void onRendererReady(Engine& engine) override;

    // ---- engine side: ImGui's frame (Engine::beginFrame / drawDevTools) ----
    void processEvent(const SDL_Event& e);
    void beginFrame();
    void render(SDL_Renderer* renderer);

    // An ImGui window has the keyboard / the mouse: the game should ignore them (Input does).
    bool wantsKeyboard() const;
    bool wantsMouse() const;

    // The dev window with every tab; frame times are recorded even while it is closed.
    void draw(float frameMs);

    // A tab between the console and performance, in the order added; the same name replaces it.
    // `draw` fills the tab's content (no ImGui::Begin/End of its own).
    void addTab(const std::string& name, std::function<void()> draw);
    void removeTab(const std::string& name);
    void openTab(const std::string& name);    // opens the window on that tab
    void toggleTab(const std::string& name);  // the same, or closes the window when it already shows that tab
    const std::string& currentTab() const { return current_; }
    void toggle();  // the console key: open (focusing the command line) or close
    void setInput(const std::string& line);  // fills the command line (and opens the console tab)

    std::function<void(const std::string&)> onCommand;
    // Suggestions for the command line as typed so far (a game's commands, their arguments).
    std::function<std::vector<ConsoleSuggestion>(const std::string&)> onComplete;
    // Filled by the engine: what the resources table of the performance tab shows (only while visible).
    std::function<ResourceReport()> resources;
    int drawCalls = 0;  // filled by the engine every frame: Graphics::drawCalls()
    bool open = false;
    bool showDemo = false;
    std::string consoleHint = "help — список команд; Tab — доповнити; будь-який рядок Lua теж працює";

private:
    struct Tab {
        std::string name;
        std::function<void()> draw;
    };
    static int inputCallback(ImGuiInputTextCallbackData* data);
    void drawConsole();
    void drawPerformance();
    void drawSuggestions(float inputX, float inputY);
    void updateSuggestions();

    bool ready_ = false;
    const JobSystem* jobs_ = nullptr;
    uint64_t jobsDone_ = 0;  // at the start of the current second
    float jobsWindowMs_ = 0, jobsPerSec_ = 0, frameMs_ = 0;
    std::string iniPath_;
    char input_[512] = {};
    std::string suggestedFor_;  // the input the suggestions were made for
    std::vector<ConsoleSuggestion> suggestions_;
    int selected_ = -1;  // in suggestions_, -1: none yet (Tab takes the first)
    std::vector<std::string> history_;
    int historyPos_ = -1;
    uint64_t seenLog_ = 0;
    bool focusInput_ = false;
    std::vector<Tab> tabs_;
    std::string current_ = CONSOLE, select_;  // select_: switch to this tab on the next draw
    std::vector<float> frameTimes_ = std::vector<float>(180, 0.f);
    size_t frameIndex_ = 0;
};

}  // namespace px
