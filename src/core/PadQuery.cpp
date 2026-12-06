#include "core/PadQuery.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <utility>

namespace fusionhud::padquery {
    namespace {
        constexpr std::uint32_t kXInputB = 0x2000;  // FO4 gamepad ButtonEvent idCodes are XInput button masks
    }

    void State::Start(Target target, std::string text) {
        target_ = target;
        text_ = std::move(text);
        pad_ = std::exchange(padNext_, Target::None) == target;
    }

    bool State::Set(std::string text) {
        if (target_ == Target::None) return false;
        text_ = std::move(text);
        return true;
    }

    std::optional<std::string> State::Finish(bool clear) {
        padNext_ = Target::None;
        if (target_ == Target::None) return std::nullopt;
        if (clear) text_.clear();
        target_ = Target::None;
        pad_ = false;
        return text_;
    }

    bool State::CancelsOn(std::uint32_t pad) const { return Pad() && pad == kXInputB; }

    Frame DrawField(std::string& text) {
        const auto& io = ImGui::GetIO();
        // In the top band, so the keyboard docks to the lower half and leaves the list's search field and first rows in view.
        ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5F, io.DisplaySize.y * 0.1F});
        // Hidden by its colours, not by style alpha: ImGui skips every item of a window begun at alpha 0, so the field
        // would never go active.
        for (const auto colour : {ImGuiCol_Text, ImGuiCol_FrameBg, ImGuiCol_Border, ImGuiCol_TextSelectedBg, ImGuiCol_InputTextCursor,
                                  ImGuiCol_NavCursor})
            ImGui::PushStyleColor(colour, IM_COL32(0, 0, 0, 0));
        ImGui::Begin("##fusionhud-pad-search", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_AlwaysAutoResize);
        if (ImGui::GetActiveID() != ImGui::GetID("##query")) ImGui::SetKeyboardFocusHere();
        char buffer[65]{};
        text.copy(buffer, sizeof(buffer) - 1);
        Frame frame;
        ImGui::SetNextItemWidth(200.0F);
        frame.done = ImGui::InputText("##query", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);
        frame.cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (ImGui::IsItemEdited()) {
            text = buffer;
            frame.edited = true;
        }
        ImGui::End();
        ImGui::PopStyleColor(6);
        return frame;
    }
}
