#include "hud/Magicka.h"
#include "hud/MagickaRules.h"
#include "hud/Providers.h"

#include <mutex>
#include <string>

namespace fusionhud::magicka {
    namespace {
        namespace rules = magickarules;

        struct Sampled {
            bool shown{};
            float fill{1};
            std::string value, label;
            std::optional<std::uint32_t> color;
            std::int32_t state{};
            std::uint32_t flash{};
        };
        std::mutex mutex;
        Sampled sampled;
        rules::Presenter presenter;  // UI thread

        std::optional<rules::Reading> ActorReading(RE::PlayerCharacter* player, const void* value) {
            const auto* form = static_cast<const RE::TESForm*>(value);
            if (!player || !form || form->GetFormType() != RE::ENUM_FORM_ID::kAVIF) return std::nullopt;
            const auto& info = *static_cast<const RE::ActorValueInfo*>(form);
            return rules::Reading{player->GetActorValue(info),
                                  player->GetPermanentActorValue(info) + player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, info)};
        }

        std::optional<rules::Reading> ReadingOf(RE::PlayerCharacter* player, const FUSIONHUD_Magicka& merged) {
            return rules::ReadingOf(merged, merged.set & FUSIONHUD_MAGICKA_ACTOR_VALUE ? ActorReading(player, merged.actorValue) : std::nullopt);
        }
    }

    void Sample(RE::PlayerCharacter* player, std::string_view setting) {
        const auto merged = rules::Merge(providers::Snapshot());
        Sampled next;
        const auto reading = ReadingOf(player, merged);
        next.shown = reading && rules::Enabled(rules::ParseSetting(setting), merged);
        if (reading) {
            next.fill = rules::Fill(*reading);
            next.value = rules::ValueText(*reading);
        }
        // Provider strings stay valid only until its next call: copy now.
        if (merged.set & FUSIONHUD_MAGICKA_LABEL && merged.label) next.label = merged.label;
        if (merged.set & FUSIONHUD_MAGICKA_COLOR) next.color = merged.color;
        if (merged.set & FUSIONHUD_MAGICKA_STATE) next.state = merged.state;
        if (merged.set & FUSIONHUD_MAGICKA_FLASH) next.flash = merged.flash;
        std::scoped_lock lock(mutex);
        sampled = std::move(next);
    }

    std::optional<fusionui::screens::hud::Magicka> FrameBar(float delta) {
        Sampled now;
        {
            std::scoped_lock lock(mutex);
            now = sampled;
        }
        if (!now.shown) {
            presenter = {};
            return std::nullopt;
        }
        const bool warning = now.state == FUSIONHUD_MAGICKA_WARNING;
        presenter.Advance(now.fill, now.flash, warning, delta);
        fusionui::screens::hud::Magicka bar{.fill = now.fill, .value = std::move(now.value), .label = std::move(now.label),
                                            .regenDelayed = now.state == FUSIONHUD_MAGICKA_REGEN_DELAY, .warning = warning,
                                            .pulse = presenter.Pulse(), .flashOpacity = presenter.FlashOpacity(), .alpha = presenter.Alpha()};
        if (now.color) bar.color = IM_COL32(*now.color >> 16 & 0xFF, *now.color >> 8 & 0xFF, *now.color & 0xFF, 255);
        return bar;
    }

    std::optional<std::string> Readout(RE::PlayerCharacter* player) {
        const auto merged = rules::Merge(providers::Snapshot());
        const auto reading = ReadingOf(player, merged);
        if (!reading || !rules::Enabled(rules::Setting::Auto, merged)) return std::nullopt;
        return rules::ReadoutText(merged.set & FUSIONHUD_MAGICKA_LABEL ? merged.label : nullptr, *reading);
    }

    void Clear() {
        std::scoped_lock lock(mutex);
        sampled = {};
    }
}
