#include "pch.h"
#include "sleepwait/WaitKey.h"
#include "GameIDs.h"
#include "hud/Gameplay.h"
#include "hud/InputHandlers.h"
#include "hud/Keybinds.h"

namespace fusionhud::sleepwait {
    namespace {
        constexpr const char* kKeyID = "waitKey";

        void Refuse() {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* text = settings ? settings->GetSetting("sNoWaitDefault") : nullptr;
            if (text) RE::SendHUDMessage::ShowHUDMessage(text->GetString().data(), "UIMenuCancel", true, true);
        }

        // Game thread.
        void OpenWait() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->lifeState != 0 || !player->parentCell || !player->Get3D() || !gameplay::InControl(true)) return;
            // The game never asks about these two, as a chair rules them out: a seat in a vehicle or on a mount, and a conversation.
            const auto* topics = RE::MenuTopicManager::GetSingleton();
            if (player->DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || (topics && topics->menuOpen)) return Refuse();

            // The chair does not ask for the in-air refusal; this does.
            static REL::Relocation<bool (*)(RE::PlayerCharacter*, RE::TESObjectREFR*, bool, bool)> canPassTime{ids::SleepWait::CanPassTime};
            if (!canPassTime(player, nullptr, true, true)) return;
            static REL::Relocation<void (*)(const RE::ObjectRefHandle&, bool)> toggle{ids::SleepWait::ToggleOpenSleepWaitMenu};
            toggle(RE::ObjectRefHandle{}, false);
        }

        class Watch : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton;
            }

            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || event->disabled || event->handled == RE::InputEvent::HANDLED_RESULT::kStop || !keybinds::Pressed(*event, kKeyID)) return;
                if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask(OpenWait);
            }
        };
    }

    void InstallWaitKey() {
        static Watch watch;
        inputhandlers::Register(&watch);
        spdlog::info("wait key: installed; key={}", keybinds::KeyName(kKeyID));
    }
}
