#pragma once
#include "messagebox/core/MessageBox.h"
#include "fusionui/screens/InventoryModals.h"

#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::messagebox {
    // FO4's ConfirmQuestion_tf is one field: its first line asks, the rest becomes the subtitle (ConfirmSubtitle_mc).
    struct Question {
        std::string question, subtitle;
    };
    inline Question SplitQuestion(std::string_view text) {
        const auto clean = CleanBody(text);
        const auto end = clean.find('\n');
        if (end == std::string::npos) return {clean, {}};
        return {clean.substr(0, end), CleanBody(std::string_view(clean).substr(end + 1))};
    }

    // The panel's hints from the stock bar's labels, in the bar's order: accept first, cancel last when the confirm has
    // one (a repair failure has none), the two alternates between.
    struct PanelLabels {
        std::string confirm, alt, alt2, cancel;
    };
    inline PanelLabels PanelButtons(const std::vector<std::string>& labels, bool cancellable) {
        PanelLabels out;
        if (labels.empty()) return out;
        out.confirm = labels.front();
        const bool cancel = cancellable && labels.size() > 1;
        if (cancel) out.cancel = labels.back();
        const std::size_t middle = labels.size() - (cancel ? 1 : 0);
        if (middle > 1) out.alt = labels[1];
        if (middle > 2) out.alt2 = labels[2];
        return out;
    }

    // A press: 0 accept, 1 cancel, 2 / 3 the alternates (the message box's numbering, extended).
    inline int PressIndex(fusionui::screens::RepairPress press) {
        using P = fusionui::screens::RepairPress;
        return press == P::Confirm ? 0 : press == P::Cancel ? 1 : press == P::Alt ? 2 : press == P::Alt2 ? 3 : -1;
    }
    // The press as the confirm's BGSCodeObj function (ConfirmPanel's names; FO4's panel has only the first two).
    inline std::string_view PressFunction(int press) {
        static constexpr std::string_view kNames[]{"onAcceptPress", "onCancelPress", "onAltPress", "onAltPress2"};
        return press >= 0 && press < 4 ? kNames[press] : std::string_view{};
    }

    // How many of those the confirm answers: kNames from the front, as far as `has` finds them.
    template <class F>
    std::size_t Answers(F&& has) {
        int count = 0;
        while (!PressFunction(count).empty() && has(PressFunction(count))) ++count;
        return static_cast<std::size_t>(count);
    }
    // The confirm's own labels, or `fallback` (confirm, cancel) when there are none or more than it answers: those are
    // another bar's, and a press on one would close nothing and leave the box dead.
    inline std::vector<std::string> ConfirmLabels(std::vector<std::string> labels, std::size_t answers, std::vector<std::string> fallback) {
        return labels.empty() || labels.size() > answers ? fallback : labels;
    }

    struct Panel {
        Question question;
        std::vector<fusionui::screens::ConfirmSource> sources;
        PanelLabels labels;
    };
    // The modal for screens::ConfirmPanel; it points into `panel`, which must outlive it.
    inline fusionui::screens::RepairModal PanelModal(const Panel& panel) {
        const auto label = [](const std::string& text) { return text.empty() ? nullptr : text.c_str(); };
        return {.header = panel.question.question, .subtitle = panel.question.subtitle, .before = -1.0F, .sources = panel.sources,
                .confirm = panel.labels.confirm.c_str(), .alt = label(panel.labels.alt), .alt2 = label(panel.labels.alt2),
                .cancel = label(panel.labels.cancel)};
    }
}
