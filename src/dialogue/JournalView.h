#pragma once
#include "dialogue/core/JournalRules.h"
#include "fusionui/modern/Widgets.h"

#include <array>
#include <cstdint>
#include <vector>

namespace fusionhud::dialogue::journal {
    // The Conversations page's body: the people talked to on the left, the one picked's conversations on the right,
    // newest first. Engine-free, so the preview draws it too; it draws only the copy it was given.
    class View {
    public:
        void Set(Journal journal);
        // `loaded`: a playthrough is loaded (not the title menu).
        void Draw(bool loaded);

    private:
        void Filter();
        void DrawJournal();
        void DrawContact(const Contact& contact);

        Journal journal_;
        std::vector<Contact> contacts_;
        nlohmann::json rows_ = nlohmann::json::array();
        fusionui::modern::TableState table_{.sortKey = ""};
        std::array<char, 128> query_{};
        bool top_{};
    };
}
