#pragma once
#include <optional>
#include <string>
#include <vector>

namespace fusionhud::sendsettler {
    struct Row {
        std::string name;
        bool enabled = true;
    };

    struct View {
        std::string title;     // empty when the caller turned the header off (a raid's target)
        std::string question;  // set while the picked settlement waits for its confirm
        std::vector<Row> rows;
        int selected = 0;
    };

    // Draw's answers besides a row's index; the confirm step answers with kConfirm or kCancel only.
    inline constexpr int kCancel = -1, kConfirm = -2;

    std::optional<int> Draw(const View& view, int& selected, bool armed);
}
