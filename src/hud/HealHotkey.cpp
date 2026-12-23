#include "pch.h"
#include "hud/HealHotkey.h"
#include "core/HealRules.h"
#include "hud/Gameplay.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Keybinds.h"
#include "hud/InputHandlers.h"
#include "lists/ItemSorter.h"

#include <RE/A/ActorEquipManager.h>
#include <RE/E/EffectArchetypes.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

namespace fusionhud::heal {
    namespace {
        using EffectFlag = RE::EffectSetting::EffectSettingData::Flag;

        bool IsStimpak(const RE::EffectSetting& base) { return base.data.archetype == RE::EffectArchetypes::ArchetypeID::kStimpak; }

        bool Heals(const RE::EffectSetting& base) {
            const auto& data = base.data;
            const bool health = data.archetype == RE::EffectArchetypes::ArchetypeID::kValueModifier &&
                                data.primaryAV == RE::ActorValue::GetSingleton()->health;
            return (health || IsStimpak(base)) && !data.flags.any(EffectFlag::kHostile, EffectFlag::kDetrimental, EffectFlag::kRecover);
        }
    }

    float Pending(RE::PlayerCharacter& player) {
        const auto* effects = player.GetActiveEffectList();
        if (!effects) return 0;
        using Flag = RE::ActiveEffect::Flags;
        float total{};
        for (const auto& active : effects->data) {
            // A stimpak's magnitude is a percent until the effect starts (kAppliedEffects), points a second after.
            if (!active || !active->effect || !active->effect->effectSetting || !active->flags.all(Flag::kAppliedEffects) ||
                active->flags.any(Flag::kInactive, Flag::kDispelled, Flag::kWornOff, Flag::kRemovedEffects))
                continue;
            const auto& base = *active->effect->effectSetting;
            if (Heals(base) && !base.data.flags.any(EffectFlag::kNoDuration))
                total += Remaining(active->magnitude, active->duration, active->elapsedSeconds);
        }
        return total;
    }

    float Healing(RE::AlchemyItem& item, RE::PlayerCharacter& player, float maximum, bool displayed) {
        if (item.IsPoison()) return 0;
        float total{};
        for (auto* effect : item.listOfEffects) {
            const auto* base = effect ? effect->effectSetting : nullptr;
            if (!base) continue;
            const auto& data = base->data;
            const bool stimpak = IsStimpak(*base);
            if (!Heals(*base) || !effect->conditions.IsTrue(&player, &player) || !base->conditions.IsTrue(&player, &player)) continue;
            float magnitude = effect->data.magnitude;
            float duration = data.flags.any(EffectFlag::kNoDuration) ? 0.0F : static_cast<float>(effect->data.duration);
            if (displayed) {
                RE::nsStatsMenuUtils::GetEffectDisplayInfo(&item, effect, magnitude, duration);
                // A stimpak's displayed magnitude already covers its duration.
                if (stimpak || data.flags.any(EffectFlag::kNoDuration)) duration = 0;
            }
            total += Restoration(magnitude, duration, stimpak, maximum);
        }
        return std::isfinite(total) ? total : 0;
    }

    namespace {
        std::atomic_bool g_loaded{};
        std::mutex g_useMutex;
        std::optional<Use> g_lastUse;
        std::atomic_uint64_t g_generation{};
        constexpr const char* kKeyID = "healKey";

        bool Enabled() { return settings::Effective()->GetBool("Heal", "bEnabled", true); }

        bool Available(int key) {
            return g_loaded && key && !pull::HealBlocked(key) && gameplay::InControl();
        }

        // True when it used an item.
        bool UseBest(int key) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* values = RE::ActorValue::GetSingleton();
            if (!Available(key) || !player || player->lifeState != 0 || !player->parentCell || !player->Get3D() || !player->inventoryList ||
                !values || !values->health || !values->rads)
                return false;
            const auto maximum =
                player->GetPermanentActorValue(*values->health) + player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, *values->health);
            if (!NeedsHealing(player->GetActorValue(*values->health), maximum, player->GetActorValue(*values->rads))) return false;

            struct Candidate {
                RE::AlchemyItem* item;
                std::uint32_t stack;
                std::int32_t count;
            };
            std::vector<Candidate> candidates;
            {
                const RE::BSAutoReadLock lock{player->inventoryList->rwLock};
                for (const auto& entry : player->inventoryList->data) {
                    auto* item = entry.object ? entry.object->As<RE::AlchemyItem>() : nullptr;
                    if (!item) continue;
                    std::uint32_t id{};
                    std::int32_t count{};
                    std::optional<std::uint32_t> first;
                    for (auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get(), ++id) {
                        if (stack->count <= 0) continue;
                        if (!first) first = id;
                        count += stack->count;
                    }
                    if (first) candidates.push_back({item, *first, count});
                }
            }
            Candidate best{};
            float bestHealing{};
            for (const auto candidate : candidates) {
                const auto amount = Healing(*candidate.item, *player, maximum);
                if (amount > bestHealing ||
                    (amount > 0 && amount == bestHealing && best.item && candidate.item->GetFormID() < best.item->GetFormID())) {
                    best = candidate;
                    bestHealing = amount;
                }
            }
            if (auto* equip = RE::ActorEquipManager::GetSingleton(); best.item && equip) {
                // Forced equip bypasses the item-use idle and consumes immediately.
                const auto immediate = equip->EquipObject(player, RE::BGSObjectInstance{best.item, nullptr}, best.stack, 1, nullptr, false,
                                                          false, true, false, false);
                spdlog::debug("heal hotkey: use {:08X}, base healing {:.1f}, immediate={}", best.item->GetFormID(), bestHealing, immediate);
                std::scoped_lock lock(g_useMutex);
                g_lastUse = Use{itemsorter::Of(nullptr, RE::TESFullName::GetFullName(*best.item)).name, std::max(best.count - 1, 0),
                                std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()};
                return true;
            }
            return false;
        }

        QuickkeyRelease g_release;

        class Watch : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
                       (event->device == RE::INPUT_DEVICE::kKeyboard || event->device == RE::INPUT_DEVICE::kGamepad);
            }

            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event) return;
                // The pad button's release then opens no Favorites (QuickkeyRelease, D-pad Right by default).
                const bool pad = event->device == RE::INPUT_DEVICE::kGamepad && keybinds::Is(*event, kKeyID);
                const int key = std::to_underlying(event->GetBSButtonCode());
                if (pad && event->QReleased()) {
                    if (g_release.Stops()) const_cast<RE::ButtonEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    return;
                }
                if (pad && !event->QJustPressed() && g_release.Spent()) {
                    const_cast<RE::ButtonEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    return;
                }
                if (pad && event->QJustPressed()) g_release.Pressed(false);
                if (event->disabled || !event->QJustPressed() || event->handled == RE::InputEvent::HANDLED_RESULT::kStop) return;
                if (!pad && !keybinds::Is(*event, kKeyID)) return;
                const bool heals = Enabled() && Available(key);
                if (pad) g_release.Pressed(heals);
                if (!heals) return;
                const auto epoch = g_generation.load();
                if (auto* tasks = F4SE::GetTaskInterface())
                    tasks->AddTask([epoch, key] { g_release.Ran(g_generation == epoch && UseBest(key)); });
            }
        };
    }

    std::optional<Use> LastUse() {
        std::scoped_lock lock(g_useMutex);
        return g_lastUse;
    }

    void Install() {
        static Watch watch;
        static bool installed{};
        if (installed) return;
        if (RE::MenuControls::GetSingleton()) {
            inputhandlers::Register(&watch);
            installed = true;
            spdlog::info("heal hotkey: installed; key={}", keybinds::KeyName(kKeyID));
        }
    }

    void BeforeLoad() {
        g_loaded = false;
        ++g_generation;
    }

    void AfterLoad() {
        ++g_generation;
        g_loaded = true;
    }
}
