#include "debug/dev_tools.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "core/job_system.h"
#include "core/log.h"
#include "core/profiler.h"
#include "core/resource_report.h"
#include "gfx/assets.h"
#include "platform/engine.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

namespace px {

bool DevTools::init(Engine& engine) {
    SDL_Window* window = engine.window.sdl();
    SDL_Renderer* renderer = engine.renderer.sdl();
    iniPath_ = engine.userPath("imgui.ini");
    jobs_ = &engine.jobs;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = iniPath_.c_str();  // window layout is remembered between runs
    ImGui::StyleColorsDark();

    float scale = SDL_GetWindowDisplayScale(window);
    if (scale <= 0) scale = 1;
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetStyle().WindowRounding = 4 * scale;

    // A system font with Cyrillic so Ukrainian text is readable in the tools (Windows, Linux, Android).
    const char* candidates[] = {"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                "/system/fonts/Roboto-Regular.ttf"};
    bool loaded = false;
    for (const char* path : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            // Latin, Cyrillic (with Ukrainian), dashes/quotes/ellipsis, arrows, №.
            static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0400, 0x052F, 0x2010, 0x2027, 0x2190, 0x2193, 0x2116, 0x2116, 0};
            loaded = io.Fonts->AddFontFromFileTTF(path, 16.f * scale, nullptr, ranges) != nullptr;
            if (loaded) break;
        }
    }
    if (!loaded) io.Fonts->AddFontDefault();

    ready_ = ImGui_ImplSDL3_InitForSDLRenderer(window, renderer) && ImGui_ImplSDLRenderer3_Init(renderer);
    if (!ready_) {
        Log::warn("Dev tools: ImGui backends failed to start");
        ImGui::DestroyContext();
    }
    return ready_;
}

void DevTools::shutdown() {
    onRendererLost();
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
}

void DevTools::onRendererLost() {
    if (!ready_) return;
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ready_ = false;
}

void DevTools::onRendererReady(Engine& engine) {
    ready_ = ImGui_ImplSDL3_InitForSDLRenderer(engine.window.sdl(), engine.renderer.sdl()) &&
             ImGui_ImplSDLRenderer3_Init(engine.renderer.sdl());
}

void DevTools::processEvent(const SDL_Event& e) {
    if (ready_) ImGui_ImplSDL3_ProcessEvent(&e);
}

void DevTools::beginFrame() {
    if (!ready_) return;
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

void DevTools::render(SDL_Renderer* renderer) {
    if (!ready_) return;
    if (showDemo) ImGui::ShowDemoWindow(&showDemo);
    ImGui::Render();
    ImGuiIO& io = ImGui::GetIO();
    SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_SetRenderScale(renderer, 1, 1);
}

bool DevTools::wantsKeyboard() const { return ready_ && ImGui::GetIO().WantCaptureKeyboard; }
bool DevTools::wantsMouse() const { return ready_ && ImGui::GetIO().WantCaptureMouse; }

// ---- the window and its tabs ----

void DevTools::addTab(const std::string& name, std::function<void()> draw) {
    for (Tab& t : tabs_)
        if (t.name == name) {
            t.draw = std::move(draw);
            return;
        }
    tabs_.push_back({name, std::move(draw)});
}

void DevTools::removeTab(const std::string& name) {
    std::erase_if(tabs_, [&](const Tab& t) { return t.name == name; });
}

void DevTools::openTab(const std::string& name) {
    open = true;
    select_ = name;
    if (name == CONSOLE) focusInput_ = true;
}

void DevTools::toggleTab(const std::string& name) {
    if (open && current_ == name) open = false;
    else openTab(name);
}

void DevTools::toggle() {
    open = !open;
    if (open && current_ == CONSOLE) focusInput_ = true;
}

void DevTools::setInput(const std::string& line) {
    std::snprintf(input_, sizeof input_, "%s", line.c_str());
    openTab(CONSOLE);
}

void DevTools::draw(float frameMs) {
    frameMs_ = frameMs;
    frameTimes_[frameIndex_++ % frameTimes_.size()] = frameMs;
    JobSystem::Stats jobs = jobs_ ? jobs_->stats() : JobSystem::Stats{};
    jobsWindowMs_ += frameMs;
    if (jobsWindowMs_ >= 1000.f) {
        jobsPerSec_ = (float)(jobs.done - jobsDone_) * 1000.f / jobsWindowMs_;
        jobsDone_ = jobs.done;
        jobsWindowMs_ = 0;
    }
    if (!ready_ || !open) return;
    ImGui::SetNextWindowPos({20, 20}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({780, 500}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Консоль##dev", &open)) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        auto tab = [&](const std::string& name, const std::function<void()>& body) {
            ImGuiTabItemFlags flags = select_ == name ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(name.c_str(), nullptr, flags)) {
                current_ = name;
                body();
                ImGui::EndTabItem();
            }
        };
        tab(CONSOLE, [this] { drawConsole(); });
        for (size_t i = 0; i < tabs_.size(); ++i) {
            Tab t = tabs_[i];  // a copy: a tab may add or remove tabs while it draws
            tab(t.name, t.draw);
        }
        tab(PERFORMANCE, [this] { drawPerformance(); });
        ImGui::EndTabBar();
    }
    select_.clear();
    ImGui::End();
}

// ---- console ----

namespace {
void drawIcon(const Sprite& s, float size) {
    if (!s.texture || !s.texture->valid() || s.w <= 0 || s.h <= 0) {
        ImGui::Dummy({size, size});
        return;
    }
    float scale = std::min(size / s.w, size / s.h);
    Rect src = s.src(0);
    float tw = (float)s.texture->w(), th = (float)s.texture->h();
    ImVec2 pos = ImGui::GetCursorPos();
    ImGui::SetCursorPos({pos.x + (size - s.w * scale) / 2, pos.y + (size - s.h * scale) / 2});
    ImGui::Image((ImTextureID)(intptr_t)s.texture->native(), {s.w * scale, s.h * scale}, {src.x / tw, src.y / th},
                 {(src.x + src.w) / tw, (src.y + src.h) / th});
    ImGui::SetCursorPos(pos);
    ImGui::Dummy({size, size});
}
}  // namespace

int DevTools::inputCallback(ImGuiInputTextCallbackData* data) {
    auto* self = static_cast<DevTools*>(data->UserData);
    auto replace = [&](const std::string& text) {
        data->DeleteChars(0, data->BufTextLen);
        data->InsertChars(0, text.c_str());
    };
    int n = (int)self->suggestions_.size();
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        if (n > 0) replace(self->suggestions_[std::max(0, self->selected_)].line);
        return 0;
    }
    if (data->EventFlag != ImGuiInputTextFlags_CallbackHistory) return 0;
    bool up = data->EventKey == ImGuiKey_UpArrow;
    // While walking the history, arrows keep walking it; otherwise they pick a suggestion.
    if (self->historyPos_ < 0 && n > 0) {
        self->selected_ = up ? (self->selected_ <= 0 ? n - 1 : self->selected_ - 1) : (self->selected_ + 1) % n;
        return 0;
    }
    int h = (int)self->history_.size();
    if (h == 0) return 0;
    if (up) self->historyPos_ = self->historyPos_ < 0 ? h - 1 : std::max(0, self->historyPos_ - 1);
    else if (self->historyPos_ >= 0) self->historyPos_ = self->historyPos_ + 1 >= h ? -1 : self->historyPos_ + 1;
    replace(self->historyPos_ >= 0 ? self->history_[self->historyPos_] : "");
    self->suggestedFor_ = self->historyPos_ >= 0 ? self->history_[self->historyPos_] : "";
    self->suggestions_.clear();  // no list over a line taken from the history
    self->selected_ = -1;
    return 0;
}

void DevTools::updateSuggestions() {
    if (suggestedFor_ == input_) return;
    suggestedFor_ = input_;
    historyPos_ = -1;  // typed by hand: the arrows walk the suggestions again
    selected_ = -1;
    suggestions_.clear();
    if (onComplete && input_[0]) suggestions_ = onComplete(input_);
}

// The list under the command line (above it when there is no room below), like the Source console.
void DevTools::drawSuggestions(float x, float y) {
    if (suggestions_.empty()) return;
    const int MAX_ROWS = 12;
    int n = (int)suggestions_.size();
    int rows = std::min(n, MAX_ROWS);
    int first = std::clamp(selected_ - rows / 2, 0, n - rows);  // keeps the selected row in view
    const float icon = ImGui::GetTextLineHeight();
    const ImGuiStyle& style = ImGui::GetStyle();
    float height = (rows + 1) * (icon + style.ItemSpacing.y) + style.WindowPadding.y * 2;
    float below = y + ImGui::GetFrameHeight() + 2;
    bool fits = below + height <= ImGui::GetIO().DisplaySize.y;
    ImGui::SetNextWindowPos({x, fits ? below : y - 2}, ImGuiCond_Always, {0, fits ? 0.f : 1.f});
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    ImGui::Begin("##suggestions", nullptr, flags);
    for (int i = first; i < first + rows; ++i) {
        const ConsoleSuggestion& s = suggestions_[i];
        bool sel = i == selected_;
        if (s.icon) drawIcon(*s.icon, icon);
        else ImGui::Dummy({icon, icon});
        ImGui::SameLine();
        if (sel) ImGui::TextColored({1.f, 0.85f, 0.35f, 1.f}, "%s", s.label.c_str());
        else ImGui::TextUnformatted(s.label.c_str());
        if (!s.hint.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", s.hint.c_str());
        }
    }
    if (n > rows) ImGui::TextDisabled("… ще %d   ↑↓ вибір, Tab — вставити", n - rows);
    else ImGui::TextDisabled("↑↓ вибір, Tab — вставити");
    ImGui::End();
}

void DevTools::drawConsole() {
    if (ImGui::SmallButton("Очистити")) Log::clear();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", consoleHint.c_str());

    float footer = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("log", {0, -footer}, ImGuiChildFlags_Borders);
    for (const LogLine& line : Log::lines()) {
        ImVec4 color = line.level == LogLevel::Error  ? ImVec4(1.f, 0.45f, 0.4f, 1.f)
                       : line.level == LogLevel::Warn ? ImVec4(1.f, 0.85f, 0.4f, 1.f)
                                                      : ImVec4(0.85f, 0.85f, 0.85f, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(line.text.c_str());
        ImGui::PopStyleColor();
    }
    uint64_t v = Log::version();
    if (v != seenLog_) {
        seenLog_ = v;
        ImGui::SetScrollHereY(1.f);
    }
    ImGui::EndChild();

    updateSuggestions();
    ImGui::SetNextItemWidth(-1);
    if (focusInput_) {
        ImGui::SetKeyboardFocusHere();
        focusInput_ = false;
    }
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGuiInputTextFlags flags =
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion;
    if (ImGui::InputText("##cmd", input_, sizeof input_, flags, inputCallback, this)) {
        std::string line = input_;
        input_[0] = 0;
        if (!line.empty()) {
            Log::info("> {}", line);
            history_.push_back(line);
            historyPos_ = -1;
            if (onCommand) onCommand(line);
        }
        ImGui::SetKeyboardFocusHere(-1);
    }
    bool typing = ImGui::IsItemActive() || ImGui::IsItemFocused();
    updateSuggestions();
    if (typing) drawSuggestions(at.x, at.y);
}

// ---- performance ----

void DevTools::drawPerformance() {
    float worst = *std::max_element(frameTimes_.begin(), frameTimes_.end());
    ImGui::Text("FPS %.0f   кадр %.2f мс   гірший %.2f мс", ImGui::GetIO().Framerate, frameMs_, worst);
    ImGui::PlotLines("##frames", frameTimes_.data(), (int)frameTimes_.size(), (int)(frameIndex_ % frameTimes_.size()),
                     nullptr, 0.f, 33.f, {-1, 60});
    JobSystem::Stats jobs = jobs_ ? jobs_->stats() : JobSystem::Stats{};
    ImGui::Text("Задачі: потоків %d, у черзі %d, виконуються %d, %.0f/с", jobs.workers, jobs.queued, jobs.running,
                jobsPerSec_);
    ImGui::Text("Виклики малювання: %d", drawCalls);
    if (!Profiler::tracyBuilt()) ImGui::TextDisabled("Tracy: не зібрано (ENGINE_TRACY=OFF)");
    else if (!Profiler::tracyOn()) ImGui::TextDisabled("Tracy: вимкнено (запуск з --tracy)");
    else if (Profiler::tracyConnected()) ImGui::Text("Tracy: підключено");
    else ImGui::Text("Tracy: чекає на tools/tracy/tracy-profiler.exe");
    ImGui::Checkbox("ImGui demo", &showDemo);
    if (ImGui::CollapsingHeader("Ресурси", ImGuiTreeNodeFlags_DefaultOpen) &&
        ImGui::BeginTable("resources", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        ResourceReport report = resources ? resources() : ResourceReport{};
        auto mb = [](size_t bytes) { return bytes / (1024.0 * 1024.0); };
        ImGui::TableSetupColumn("Що");
        ImGui::TableSetupColumn("шт.");
        ImGui::TableSetupColumn("ОЗП, МБ");
        ImGui::TableSetupColumn("GPU, МБ");
        ImGui::TableHeadersRow();
        size_t cpu = 0, gpu = 0;
        for (const ResourceReport::Line& l : report.lines) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(l.name.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d", l.count);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", mb(l.cpuBytes));
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", mb(l.gpuBytes));
            cpu += l.cpuBytes, gpu += l.gpuBytes;
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("Разом");
        ImGui::TableNextColumn();
        ImGui::TableNextColumn();
        ImGui::Text("%.2f", mb(cpu));
        ImGui::TableNextColumn();
        ImGui::Text("%.2f", mb(gpu));
        ImGui::EndTable();
        if (report.loading > 0) ImGui::Text("Декодується у фоні: %d файл(ів)", report.loading);
    }
    if (ImGui::BeginTable("scopes", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Ділянка");
        ImGui::TableSetupColumn("мс");
        ImGui::TableHeadersRow();
        for (const Profiler::Entry& e : Profiler::entries()) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(e.name);
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", e.avgMs);
        }
        ImGui::EndTable();
    }
}

}  // namespace px
