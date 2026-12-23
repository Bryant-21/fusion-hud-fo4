#include "pch.h"
#include "hud/Rewards.h"
#include "hud/ItemIcons.h"
#include "hud/Overlay.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "transfer/Preview.h"
#include "fusionframework/Items.h"
#include "fusionframework/Translations.h"

namespace fusionhud::rewards {
    namespace {
        transfer::Preview preview;
        std::optional<std::uint32_t> previewed;
        std::pair<std::uint32_t, std::string> posted;

        // FO4's own "<item> added" from its AddItem message GMST.
        std::string Added(const std::string& line) {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting("sAddItemtoInventory") : nullptr;
            if (!setting || setting->GetType() != RE::Setting::SETTING_TYPE::kString || !setting->GetString().data()) return line;
            const std::string text{setting->GetString()};
            if (text.empty()) return line;
            if (const auto at = text.find("%s"); at != std::string::npos) return text.substr(0, at) + line + text.substr(at + 2);
            return line + " " + text;
        }

        // A "$KEY" header in the game's translation (Tales adds its own keys), else its English word.
        std::string Label(const std::string& header) {
            if (!header.starts_with('$')) return header;
            const auto text = fusionframework::translations::Translate(header);
            if (!text.empty() && text != header) return text;
            if (header == "$ITEMREWARD") return fusionhud::i18n::Text("$FusionHUD_Rewards", "REWARDS");
            if (header == "$NEW") return fusionhud::i18n::Text("$FusionHUD_RewardNew", "NEW!");
            return header.substr(1);
        }
    }

    Presentation Current() {
        return PresentationFor(settings::Effective()->GetString("Notifications", "sRewardPresentation", "auto"));
    }

    std::optional<hud::Reward> Advance(std::optional<hud::Reward> facts, bool gameplay, bool featured) {
        // An item reward without stars from its provider: FusionFramework's legendary answer (B21_Legendary, else the game's).
        if (facts && facts->kind == hud::RewardKind::Item && facts->stars <= 0) {
            auto legendary = fusionframework::items::Legendary(static_cast<const RE::TESBoundObject*>(facts->form),
                                                               static_cast<const RE::ExtraDataList*>(facts->extra));
            facts->stars = legendary.stars;
            if (facts->lines.empty())
                for (auto& line : legendary.effects) facts->lines.push_back(std::move(line.text));
        }
        auto shown = facts ? Present(std::move(*facts), Current(), featured) : Shown{};
        if (!shown.message.empty() && gameplay && posted != std::pair{facts->id, shown.message}) {
            posted = {facts->id, shown.message};
            RE::SendHUDMessage::ShowHUDMessage(Added(shown.message).c_str(), nullptr, false, false);
        }
        if (const auto art = settings::Effective()->GetString("Notifications", "sRewardItemArt", "model"); shown.model && art != "model") {
            if (art == "icon") {
                auto* item = static_cast<RE::TESBoundObject*>(const_cast<void*>(shown.banner->form));
                constexpr int kGrid = fusionframework::icons::kArmorIconSize;
                auto icon = itemicons::Find(itemicons::Key(*item, static_cast<const RE::ExtraDataList*>(shown.banner->extra)), kGrid);
                shown.banner->icon = itemicons::OrStandIn(std::move(icon.runs), item->formID, kGrid);
            }
            shown.banner->form = shown.banner->extra = nullptr;
            shown.model = false;
        }
        if (!shown.model) {
            if (previewed) preview.Close();
            previewed.reset();
        } else if (const auto slot = overlay::RewardModelSlot(); !gameplay || !slot) {
            preview.Hide();
        } else {
            auto* form = static_cast<RE::TESBoundObject*>(const_cast<void*>(shown.banner->form));
            if (previewed && *previewed != shown.banner->id) preview.Close();
            previewed = shown.banner->id;
            const auto place = PlaceModel(slot->box, slot->screenW, slot->screenH);
            preview.Show(form, static_cast<const RE::ExtraDataList*>(shown.banner->extra), place.x, place.y, "FusionHUDRewardPreview",
                         RE::UI_DEPTH_PRIORITY::kStandard3DModel, place.size);
            preview.Display();
        }
        if (shown.banner) shown.banner->header = Label(shown.banner->header);
        return std::move(shown.banner);
    }
}
