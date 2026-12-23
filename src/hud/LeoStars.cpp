#include "pch.h"
#include "hud/LeoStars.h"
#include "core/LegendaryCount.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Items.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::leostars {
    namespace {
        using Mod = RE::BGSMod::Attachment::Mod;
        constexpr std::uint32_t kLegendaryModFlag = 0x10, kModCollectionFlag = 0x80;
        constexpr std::uint16_t kNoIndex = 0xFFFF;
        // After B21_Legendary's reader (order 100), which answers for every item while it is loaded.
        constexpr std::int32_t kReaderOrder = 200;

        // Typed attach-point index of LEO's ap_Legendary_2..5; written once at kGameDataReady, before the reader.
        std::array<std::uint16_t, 4> g_tiers{kNoIndex, kNoIndex, kNoIndex, kNoIndex};

        int ExtraSlot(std::uint16_t attachPoint) {
            const auto at = std::ranges::find(g_tiers, attachPoint);
            return at == g_tiers.end() ? 0 : static_cast<int>(at - g_tiers.begin()) + 2;
        }

        // From the packed property block: Mod::GetData is inlined on AE (no address).
        bool HasProperties(const Mod& mod) {
            const auto* block =
                static_cast<const RE::BGSMod::Container&>(mod).GetBlock(static_cast<std::uint8_t>(RE::BGSMod::Property::BLOCKIDS::kPMOD)).first;
            return block && block->size > 0;
        }

        std::int32_t Read(const RE::TESBoundObject*, const RE::ExtraDataList* extra, fusionframework::items::LegendaryEffectSink sink,
                          void* context) {
            const auto* instance = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
            if (!instance || !instance->values) return -1;
            std::vector<legendarycount::Attached> facts;
            std::vector<Mod*> mods;
            for (const auto& attached : instance->GetIndexData()) {
                auto* mod = attached.disabled ? nullptr : RE::TESForm::GetFormByID<Mod>(attached.objectID);
                if (!mod || (mod->formFlags & kModCollectionFlag)) continue;
                facts.push_back({ExtraSlot(mod->attachPoint.keywordIndex), (mod->formFlags & kLegendaryModFlag) != 0, HasProperties(*mod)});
                mods.push_back(mod);
            }
            const auto stars = legendarycount::Stars(facts);
            if (stars < 0 || !sink) return stars;
            std::vector<std::pair<int, Mod*>> lines;
            bool first = false;
            for (std::size_t i = 0; i < facts.size(); ++i)
                if (const int slot = legendarycount::StarSlot(facts[i]); slot > 1 || (slot == 1 && !std::exchange(first, true)))
                    lines.emplace_back(slot, mods[i]);
            std::ranges::stable_sort(lines, {}, &std::pair<int, Mod*>::first);
            for (const auto& [slot, mod] : lines) {
                RE::BSString text;
                mod->TESDescription::GetDescription(text, mod);
                const char* name = mod->GetFullName();
                if (!name) name = "";
                sink(context, {name, text.c_str() && *text.c_str() ? text.c_str() : name, slot});
            }
            return stars;
        }
    }

    void Install() {
        const auto* leo = fusionframework::forms::LoadedFile("Dank_LEO.esp");
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!leo || !data) return;
        // By EditorID inside LEO's file (keywords keep theirs at runtime): LEO's local ids are not a contract.
        constexpr std::array<std::string_view, 4> kTiers{"ap_Legendary_2", "ap_Legendary_3", "ap_Legendary_4", "ap_Legendary_5"};
        for (const auto* keyword : data->GetFormArray<RE::BGSKeyword>()) {
            if (!keyword || keyword->GetFile(0) != leo) continue;
            for (std::size_t i = 0; i < kTiers.size(); ++i)
                if (keyword->formEditorID == kTiers[i]) g_tiers[i] = RE::BGSKeyword::GetIndexForTypedKeyword(keyword, RE::KeywordType::kAttachPoint);
        }
        if (std::ranges::contains(g_tiers, kNoIndex)) {
            spdlog::warn("LEO stars: Dank_LEO.esp is loaded without its ap_Legendary_2..5 attach points; items keep the game's one star");
            return;
        }
        if (!fusionframework::items::AddLegendaryReader(kReaderOrder, Read)) {
            spdlog::error("LEO stars: FusionFramework refused the legendary reader");
            return;
        }
        spdlog::info("LEO stars: counting Dank_LEO.esp's tier 2-5 legendary effects (B21_Legendary's count wins when it is loaded)");
    }
}
