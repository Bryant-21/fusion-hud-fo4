#include "pch.h"
#include "hud/HealHotkey.h"
#include "core/HealRules.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "pipboy/core/Keys.h"
#include "hud/InputHandlers.h"

#include <RE/A/ActorEquipManager.h>
#include <RE/C/ControlMap.h>
#include <RE/E/EffectArchetypes.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

namespace fusionhud::heal {
    namespace {
        namespace menurefs = fusionui::fo4::menurefs;

        std::atomic_bool g_loaded{};
        std::mutex g_useMutex;
        std::optional<Use> g_lastUse;
        std::atomic_uint64_t g_generation{};
        // D-pad Right uses the healing item, and its release then opens no Favorites (QuickkeyRelease).
        constexpr int kGamepadKey = std::to_underlying(RE::BS_BUTTON_CODE::kDPAD_Right);

        struct Binding {
            bool enabled{};
            int key{};
        };

        Binding Read() {
            const auto ini = settings::Effective();
            return {ini->GetBool("Heal", "bEnabled", true), pipboy::keys::ParseKey(ini->GetString("Heal", "sKey", "72,0"))};
        }

        bool Gameplay() {
            const auto* main = RE::Main::GetSingleton();
            const auto* ui = RE::UI::GetSingleton();
            const auto* map = RE::ControlMap::GetSingleton();
            const auto* controls = RE::PlayerControls::GetSingleton();
            auto* input = RE::BSInputEnableManager::GetSingleton();
            if (!main || !main->gameActive || main->freezeTime || !ui || !map || !controls || !input || ui->menuMode > 0 ||
                ui->itemMenuMode.load_unchecked() > 0 || menurefs::IsOpen("WorkshopMenu") || map->byTextEntryCount ||
                controls->blockPlayerInput)
                return false;
            {
                const RE::BSAutoReadLock lock{RE::UI::GetMenuMapRWLock()};
                for (const auto& [name, entry] : ui->menuMap) {
                    const auto& menu = entry.menu;
                    if (!menu || !menu->OnStack() || name == "HUDMenu" || name == "CursorMenu" || name == "ButtonBarMenu") continue;
                    if (menu->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kModal, RE::UI_MENU_FLAGS::kUsesMenuContext,
                                            RE::UI_MENU_FLAGS::kInventoryItemMenu, RE::UI_MENU_FLAGS::kUsesCursor))
                        return false;
                }
            }
            if (std::ranges::any_of(map->contextPriorityStack, [](const auto& active) {
                    using ID = RE::UserEvents::INPUT_CONTEXT_ID;
                    switch (active.get()) {
                    case ID::kBasicMenuNav:
                    case ID::kThumbNav:
                    case ID::kWorkshop:
                    case ID::kWorkshopAddendum:
                    case ID::kQuickContainerMenu:
                    case ID::kQuickContainerMenuPerk:
                    case ID::kMultiActivate:
                    case ID::kLockpick:
                    case ID::kVATS:
                    case ID::kVATSPlayback:
                    case ID::kSitWait:
                    case ID::kLooksMenu: return true;
                    default: return false;
                    }
                }))
                return false;
            using Flag = RE::UserEvents::USER_EVENT_FLAG;
            const std::uint32_t required = std::to_underlying(Flag::kMenu) | std::to_underlying(Flag::kMovement) |
                                           std::to_underlying(Flag::kLooking) | std::to_underlying(Flag::kActivate) |
                                           std::to_underlying(Flag::kFighting);
            const RE::BSAutoLock lock{input->cacheLock};
            return ((input->cachedInputUserEventsFlags.underlying() | input->forceEnableInputUserEventsFlags.underlying()) & required) ==
                   required;
        }

        bool Available(int key) {
            return g_loaded && key && !pull::HealBlocked(key) && Gameplay();
        }

        float Healing(RE::AlchemyItem& item, RE::PlayerCharacter& player, float maximum) {
            if (item.IsPoison()) return 0;
            const auto* values = RE::ActorValue::GetSingleton();
            float total{};
            for (const auto* effect : item.listOfEffects) {
                const auto* base = effect ? effect->effectSetting : nullptr;
                if (!base) continue;
                const auto& data = base->data;
                using Flag = RE::EffectSetting::EffectSettingData::Flag;
                using Archetype = RE::EffectArchetypes::ArchetypeID;
                const bool stimpak = data.archetype == Archetype::kStimpak;
                if ((!stimpak && (data.archetype != Archetype::kValueModifier || data.primaryAV != values->health)) ||
                    data.flags.any(Flag::kHostile, Flag::kDetrimental, Flag::kRecover) || !effect->conditions.IsTrue(&player, &player) ||
                    !base->conditions.IsTrue(&player, &player))
                    continue;
                total += Restoration(effect->data.magnitude, data.flags.any(Flag::kNoDuration) ? 0 : effect->data.duration, stimpak, maximum);
            }
            return std::isfinite(total) ? total : 0;
        }

        void UseBest(int key) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* values = RE::ActorValue::GetSingleton();
            if (!Available(key) || !player || player->lifeState != 0 || !player->parentCell || !player->Get3D() || !player->inventoryList ||
                !values || !values->health || !values->rads)
                return;
            const auto maximum =
                player->GetPermanentActorValue(*values->health) + player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, *values->health);
            if (!NeedsHealing(player->GetActorValue(*values->health), maximum, player->GetActorValue(*values->rads))) return;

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
                g_lastUse = Use{std::string(RE::TESFullName::GetFullName(*best.item)), std::max(best.count - 1, 0),
                                std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()};
            }
        }

        class Watch : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
                       (event->device == RE::INPUT_DEVICE::kKeyboard || event->device == RE::INPUT_DEVICE::kGamepad);
            }

            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event) return;
                const bool gamepad = event->device == RE::INPUT_DEVICE::kGamepad;
                const auto code = std::to_underlying(event->GetBSButtonCode());
                if (gamepad && code == kGamepadKey && event->QReleased()) {
                    if (release_.Stops()) const_cast<RE::ButtonEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    return;
                }
                if (gamepad && code == kGamepadKey && event->QJustPressed()) release_.Pressed(false);
                if (event->disabled || !event->QJustPressed() || event->handled == RE::InputEvent::HANDLED_RESULT::kStop) return;
                const auto binding = Read();
                const auto key = gamepad ? kGamepadKey : binding.key;
                if (code != key) return;
                const bool heals = binding.enabled && Available(key);
                if (gamepad) release_.Pressed(heals);
                if (!heals) return;
                const auto epoch = g_generation.load();
                if (auto* tasks = F4SE::GetTaskInterface())
                    tasks->AddTask([epoch, key] {
                        if (g_generation == epoch) UseBest(key);
                    });
            }

        private:
            QuickkeyRelease release_;  // input thread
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
            spdlog::info("heal hotkey: installed; key={}", Read().key);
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
