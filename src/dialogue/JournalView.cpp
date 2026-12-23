#include "dialogue/JournalView.h"
#include "hud/UiText.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"

#include <algorithm>
#include <cfloat>
#include <string>
#include <utility>

namespace fusionhud::dialogue::journal {
    namespace {
        namespace theme = fusionui::modern::theme;
        namespace w = fusionui::modern::w;
        using i18n::Text;

        std::string Key(const Contact& contact) { return std::to_string(contact.name); }

        // The right stick and Page Up / Page Down read on while the D-pad stays on the people.
        void Scroll() {
            const float stick = ImGui::GetIO().DeltaTime * theme::Px(900), page = ImGui::GetWindowHeight() * 0.8F;
            float by = 0;
            if (ImGui::IsKeyDown(ImGuiKey_GamepadRStickDown)) by += stick;
            if (ImGui::IsKeyDown(ImGuiKey_GamepadRStickUp)) by -= stick;
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) by += page;
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) by -= page;
            if (by != 0) ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + by, 0.0F, ImGui::GetScrollMaxY()));
        }

        // The window's skin colours when it has one (Fallout 4, Fallout 76, ...), as the table beside it draws.
        struct Ink {
            ImU32 speaker, text, dim;
        };
        Ink InkNow() {
            if (w::skin::Active()) return {w::skin::P().accent, w::skin::P().text, w::skin::P().dim};
            return {theme::Accent, theme::Text, theme::Muted};
        }

        void Colored(std::string_view text, ImU32 color) {
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextUnformatted(text.data(), text.data() + text.size());
            ImGui::PopStyleColor();
        }
    }

    void View::Set(Journal journal) {
        journal_ = std::move(journal);
        Filter();
    }

    void View::Draw(bool loaded) {
        ImGui::SetCursorPos({theme::Px(24), theme::Px(20)});
        ImGui::BeginChild("fusionHudConversations", {-theme::Px(24), -theme::Px(16)});
        w::Title(Text("$FusionHUD_Conversations", "Conversations"));
        if (!loaded)
            w::EmptyState(Text("$FusionHUD_ConversationsNoGame", "No playthrough is loaded. Load a save to read the conversations you had in it."));
        else if (journal_.Conversations().empty())
            w::EmptyState(Text("$FusionHUD_ConversationsEmpty", "No conversations yet. What you and the people you talk to say is kept here, in each save."));
        else
            DrawJournal();
        ImGui::EndChild();
    }

    void View::Filter() {
        contacts_ = Contacts(journal_, query_.data());
        rows_ = nlohmann::json::array();
        for (const auto& contact : contacts_)
            rows_.push_back({{"key", Key(contact)},
                             {"name", std::string(journal_.NameOf(contact.name))},
                             {"last", DateText(journal_.Conversations()[contact.conversations.front()].date)}});
        if (std::ranges::none_of(contacts_, [&](const Contact& contact) { return Key(contact) == table_.selected; })) {
            table_.selected = contacts_.empty() ? std::string{} : Key(contacts_.front());
            top_ = true;
        }
    }

    void View::DrawJournal() {
        if (w::Search("##conversationSearch", query_.data(), query_.size(),
                      Text("$FusionHUD_ConversationsSearch", "Search people, places and lines").c_str(), -FLT_MIN))
            Filter();
        ImGui::Dummy({0, theme::Px(6)});
        if (contacts_.empty()) {
            w::EmptyState(Text("$FusionHUD_ConversationsNoMatch", "No one matches your search."));
            return;
        }
        const float listWidth = std::min(theme::Px(340), ImGui::GetContentRegionAvail().x * 0.4F);
        ImGui::BeginChild("##people", {listWidth, 0});
        static const std::array columns{w::Column{.label = "Name", .key = "name", .sortable = false},
                                        w::Column{.label = "Last spoken", .key = "last", .width = 104, .sortable = false}};
        const auto before = table_.selected;
        w::Table("##peopleTable", columns, rows_, table_, "key", 0, {}, ImGui::GetContentRegionAvail().y);
        if (table_.selected != before) top_ = true;
        ImGui::EndChild();
        ImGui::SameLine(0, theme::Px(16));
        ImGui::BeginChild("##exchange", {0, 0});
        if (std::exchange(top_, false)) ImGui::SetScrollY(0);
        Scroll();
        const auto contact = std::ranges::find_if(contacts_, [&](const Contact& each) { return Key(each) == table_.selected; });
        if (contact != contacts_.end()) DrawContact(*contact);
        ImGui::EndChild();
    }

    // shortcut: every line said with the picked person is laid out each frame; clip by conversation if a companion's
    // thousands of lines slow the page.
    void View::DrawContact(const Contact& contact) {
        w::Heading(journal_.NameOf(contact.name), static_cast<int>(contact.conversations.size()));
        const auto ink = InkNow();
        for (const auto index : contact.conversations) {
            const auto& conversation = journal_.Conversations()[index];
            ImGui::PushID(static_cast<int>(index));
            const auto date = DateText(conversation.date);
            const auto where = conversation.placeName.empty() ? date
                               : date.empty()                 ? conversation.placeName
                                                              : conversation.placeName + "  \xC2\xB7  " + date;
            ImGui::Dummy({0, theme::Px(8)});
            Colored(where, ink.dim);
            ImGui::Separator();
            ImGui::PushTextWrapPos(0.0F);
            for (const auto& line : conversation.lines) {
                // As the dialogue panel marks them: the speaker over the line, the player's own lines dimmed.
                Colored(journal_.NameOf(line.speaker), line.player ? ink.dim : ink.speaker);
                Colored(line.text, line.player ? ink.dim : ink.text);
                ImGui::Dummy({0, theme::Px(4)});
            }
            ImGui::PopTextWrapPos();
            ImGui::PopID();
        }
    }
}
