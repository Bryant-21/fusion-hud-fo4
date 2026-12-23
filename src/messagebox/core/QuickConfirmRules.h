#pragma once
// [MessageBoxes] bQuickConfirm: which confirms answer "yes" by themselves. An engine confirm is known only by its
// callback's class, so a Papyrus Message.Show, another mod's box or a prompt not listed here always asks.
#include <string_view>

namespace fusionhud::messagebox::quick {
    enum class Prompt { Other, Trade, TakeAll, Build, ItemScrap, WorkshopScrap, WorkshopStore, WorkshopRepair };
    enum class Category { None, Trading, Workbench, Workshop };

    // An MSVC type descriptor's decorated name, ".?AVConfirmTradeCallback@nsBarterMenu@@", as its class and namespace.
    // The engine's anonymous-namespace callbacks carry a per-build hash ("?A0x71ed9cde"); that namespace reads as "?A".
    struct ClassName {
        std::string_view name, scope;
    };
    inline ClassName Split(std::string_view decorated) {
        if (!decorated.starts_with(".?AV") && !decorated.starts_with(".?AU")) return {};
        decorated.remove_prefix(4);
        const auto at = decorated.find('@');
        if (at == std::string_view::npos) return {};
        ClassName out{decorated.substr(0, at), {}};
        decorated.remove_prefix(at + 1);
        const auto end = decorated.find('@');
        if (end == std::string_view::npos || end == 0) return out;
        out.scope = decorated.substr(0, end);
        if (out.scope.starts_with("?A")) out.scope = "?A";
        // Nested deeper than one namespace: not one of the engine's own.
        if (!decorated.substr(end).starts_with("@@")) return {};
        return out;
    }

    inline Prompt Classify(std::string_view decorated) {
        struct Known {
            std::string_view name, scope;
            Prompt prompt;
        };
        static constexpr Known kKnown[]{
            {"ConfirmTradeCallback", "nsBarterMenu", Prompt::Trade},
            {"ConfirmTakeAllTheThingsCallback", "nsContainerMenu", Prompt::TakeAll},
            {"ModConfirmCallback", "?A", Prompt::Build},
            {"ScrapItemCallback", "?A", Prompt::ItemScrap},
            {"RequestScrapCallback", "Workshop", Prompt::WorkshopScrap},
            {"RequestStoreCallback", "Workshop", Prompt::WorkshopStore},
            {"RequestRepairCallback", "Workshop", Prompt::WorkshopRepair},
        };
        const auto split = Split(decorated);
        for (const auto& known : kKnown)
            if (split.name == known.name && split.scope == known.scope) return known.prompt;
        return Prompt::Other;
    }

    inline Category CategoryOf(Prompt prompt) {
        switch (prompt) {
            case Prompt::Trade:
            case Prompt::TakeAll: return Category::Trading;
            case Prompt::Build:
            case Prompt::ItemScrap: return Category::Workbench;
            case Prompt::WorkshopScrap:
            case Prompt::WorkshopStore:
            case Prompt::WorkshopRepair: return Category::Workshop;
            case Prompt::Other: break;
        }
        return Category::None;
    }

    struct Options {
        bool on{}, trading{true}, workbench{true}, workshop{true};
    };

    // What the confirm acts on, for the prompts that can't be undone.
    struct Facts {
        bool legendary{}, favorite{}, locked{};  // the stack a workbench scrap takes apart
        bool holdsItems{};                         // the settlement object a workshop scrap or store removes
        bool stealing{};                           // a Take All from what isn't the player's
    };

    inline bool Skips(Prompt prompt, const Options& options, const Facts& facts = {}) {
        if (!options.on) return false;
        switch (CategoryOf(prompt)) {
            case Category::Trading:
                if (!options.trading) return false;
                break;
            case Category::Workbench:
                if (!options.workbench) return false;
                break;
            case Category::Workshop:
                if (!options.workshop) return false;
                break;
            case Category::None: return false;
        }
        if (prompt == Prompt::TakeAll) return !facts.stealing;
        if (prompt == Prompt::ItemScrap) return !facts.legendary && !facts.favorite && !facts.locked;
        if (prompt == Prompt::WorkshopScrap || prompt == Prompt::WorkshopStore) return !facts.holdsItems;
        return true;
    }
}
