#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "pipboy/core/ItemClass.h"

namespace F4SE { class SerializationInterface; }
namespace RE { class TESBoundObject; class TESQuest; }
namespace fusionhud::pull { struct Hotkey; }

namespace fusionhud::pipboy {
    // PipboyMenu::Call forwards each display tab as its engine tab: the ITEM page keys fixed 7-entry tables by the engine
    // tab with no bounds check.
    namespace itemtabs {
        bool Install();
        bool Armed();
        // FusionHUD.registerInvLayout(ids, engineTabs): false (and the previous layout kept) when it is invalid.
        bool RegisterLayout(const std::vector<std::uint32_t>& ids, const std::vector<std::uint32_t>& engineTabs);
        void ClearLayout();
        // -1 with no layout registered.
        int DisplayTab();
        // The ITEM page's current tab is one a provider added.
        bool ProviderTabShown();
        bool RegisterDataLayout(const std::vector<std::uint32_t>& engineTabs);
        void ClearDataLayout();
        int DataDisplayTab();
        void BeforeLoad();
    }
    namespace itemclass {
        bool Install(bool classify);
        bool Armed();
        core::ItemFacts FactsOf(const RE::TESBoundObject* object);
    }
    namespace effecticons {
        bool Install();
    }
    namespace newitems {
        void RegisterSerialization();
        void Install(int limit);
        bool Armed();
        void BeforeLoad();
        std::vector<std::uint32_t> Recent();
    }
    namespace readmarks {
        // Record 'READ' version 1 in Fusion HUD's co-save ('FHUD'): core::readmarks::Encode's bytes.
        inline constexpr std::uint32_t kRecord = 'READ';
        inline constexpr std::uint32_t kVersion = 1;
        struct Look {
            bool enabled{};
            double alpha{1};
            std::string readSuffix, markedSuffix;
        };
        Look CurrentLook();
        // core::readmarks::State: 0 unread, 1 read, 2 marked.
        std::uint32_t StateOf(std::uint32_t formID);
        void AddHints(std::vector<pull::Hotkey>& hotkeys);
        bool Press(std::string_view id);
        void Install();
        void Save(const F4SE::SerializationInterface* serial);
        void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
        void Revert();
    }
    namespace tabs {
        // The movie also serves the item list, so it loads with tabsOn false and only the tabs stay vanilla.
        void Install(bool tabsOn, bool questTabsOn);
    }
    namespace questgames {
        struct Heading {
            std::uint32_t order;
            std::string name;  // a translation key, or the text itself
        };
        void Install();
        // The quest's group in the DATA lists; none while one game is loaded or [PipboyTabs] bQuestGames is off.
        std::optional<Heading> Of(const RE::TESQuest& quest);
    }
    namespace mapareas {
        void Install();
    }
    namespace paperdoll {
        void Install();
    }
    namespace magickareadout {
        void Install();
    }
    namespace providertabs {
        void Bind(Scaleform::GFx::Movie& movie, Scaleform::GFx::Value& code);
        void Install();
        // The keyboard keys and pad buttons (BS_BUTTON_CODE) the provider tab on screen takes; UI thread.
        std::vector<std::uint32_t> ShownKeys();
        std::vector<std::uint32_t> ShownPads();
    }
    namespace menuperformance {
        void Install();
    }
    namespace healpreview {
        void Install();
    }
    bool InstallItemCardInput();
    namespace hotkeys {
        void Install();
        void Reset();
    }
    namespace quickboy {
        struct ViewHint {
            bool visible{};
            std::string label, key;
            std::string padKey;  // set when a tap of the pad's View toggles the view, else empty
            std::uint32_t color{};
        };
        ViewHint UpdateViewHint(bool allowed);
        bool ToggleView();
        void InstallScreenColor();
        void Install();
        void BeforeLoad();
    }
}
