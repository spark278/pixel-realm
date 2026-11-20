#include "debug/input_tab.h"

#include <imgui.h>

#include <string>

#include "platform/input.h"

namespace px {

void drawInputTab(Input& input) {
    ImGui::TextDisabled("Клік по клавіші чи + чекає нову: Esc — скасувати, Backspace — прибрати.");
    ImGui::TextDisabled("Зміни зберігаються в settings.lua.  Геймпадів: %d", input.gamepads());
    if (ImGui::Button("Скинути все")) input.resetAll();
    if (input.capturing()) {
        ImGui::SameLine();
        ImGui::TextColored({1.f, 0.8f, 0.3f, 1.f}, "Натисніть клавішу...");
        if (ImGui::IsWindowFocused()) ImGui::SetWindowFocus(nullptr);  // so the key reaches the game, not ImGui navigation
    }
    if (!ImGui::BeginTable("keys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Дія", ImGuiTableColumnFlags_WidthFixed, 160);
    ImGui::TableSetupColumn("Клавіші  |  геймпад");
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 60);
    ImGui::TableHeadersRow();
    std::string context = "\x01";
    for (const Input::Action& a : input.actions()) {
        ImGui::PushID(a.name.c_str());
        if (a.context != context) {
            context = a.context;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored({0.9f, 0.65f, 0.3f, 1.f}, "%s", context.empty() ? "усюди" : context.c_str());
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (input.capturing(a.name)) ImGui::TextColored({1.f, 0.8f, 0.3f, 1.f}, "%s ...", a.label.c_str());
        else ImGui::Text("%s", a.label.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", a.name.c_str());
        ImGui::TableNextColumn();
        bool waiting = input.capturing(a.name);
        if (waiting) ImGui::BeginDisabled();
        for (Input::Device device : {Input::Device::KeyboardMouse, Input::Device::Gamepad}) {
            if (device == Input::Device::Gamepad) ImGui::TextDisabled("|"), ImGui::SameLine();
            std::vector<std::string> keys = input.keys(a.name, device);
            for (int i = 0; i <= (int)keys.size(); ++i) {
                std::string text = i < (int)keys.size() ? keys[i] : "+";
                ImGui::PushID(i + (device == Input::Device::Gamepad ? 100 : 0));
                if (ImGui::SmallButton(text.c_str())) input.capture(a.name, device, i);
                ImGui::PopID();
                ImGui::SameLine();
            }
        }
        if (waiting) ImGui::EndDisabled();
        ImGui::NewLine();
        ImGui::TableNextColumn();
        if (a.changed() && ImGui::SmallButton("скинути")) input.resetKeys(a.name);
        ImGui::PopID();
    }
    ImGui::EndTable();
}

}  // namespace px
