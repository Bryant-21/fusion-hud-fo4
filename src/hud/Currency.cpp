#include "pch.h"
#include "hud/Currency.h"

#include <array>
#include <atomic>
#include <mutex>

namespace fusionhud::currency {
    namespace {
        constexpr std::uint32_t kCaps = 0x0000000F;              // Fallout4.esm Caps001
        constexpr std::uint32_t kCapsReceive = 0x001F985B;       // Fallout4.esm ITMBottlecapsBarterReceive
        constexpr std::uint32_t kPlayer = 0x00000014;
        constexpr const char* kCapsIcon = "currency.caps.hud";
        constexpr float kDisappearAt = 37.0F / 30.0F;

        Queue queue;
        std::mutex mutex;
        std::atomic_bool loaded{}, enabled{true}, installed{};
        std::atomic_uint64_t generation{};
        RE::TESBoundObject* caps{};
        const void* capsSound{};
        std::uint32_t capsBalance{};

        std::uint32_t Count(const RE::TESBoundObject* item) {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            if (!inventory || !item) return 0;
            RE::BSAutoReadLock lock{inventory->rwLock};
            for (const auto& entry : inventory->data)
                if (entry.object == item) return entry.GetCount();
            return 0;
        }

        class Audio {
        public:
            ~Audio() { Clear(); }
            void Clear() {
                for (auto& sound : sounds_) {
                    if (sound.IsValid()) sound.Stop();
                    sound = {};
                }
                sequence_ = 0;
                faded_ = paused_ = false;
            }
            void Update(const std::optional<Award>& award, bool gameplay) {
                if (!gameplay) {
                    if (!paused_)
                        for (auto& sound : sounds_) if (sound.IsValid() && sound.IsPlaying()) sound.Pause();
                    paused_ = true;
                    return;
                }
                if (!award) { Clear(); return; }
                if (sequence_ != award->sequence) {
                    Clear();
                    sequence_ = award->sequence;
                    Play(0, award->appear);
                }
                if (paused_) {
                    for (auto& sound : sounds_) if (sound.IsValid() && sound.IsPaused()) sound.Play();
                    paused_ = false;
                }
                if (!faded_ && award->elapsed >= kDisappearAt) {
                    faded_ = true;
                    Play(1, award->disappear);
                }
            }

        private:
            void Play(unsigned cue, const void* descriptor) {
                auto* audio = RE::BSAudioManager::GetSingleton();
                auto* sound = static_cast<RE::BGSSoundDescriptorForm*>(const_cast<void*>(descriptor));
                if (audio && sound && audio->GetSoundHandle(sounds_[cue], sound, 0.0F, 0x10)) sounds_[cue].Play();
            }
            std::array<RE::BSSoundHandle, 2> sounds_;
            std::uint32_t sequence_{};
            bool faded_{}, paused_{};
        };
        Audio audio;

        class InventorySink : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event,
                                                  RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
                if (!loaded || !caps || event.baseObjectFormID != caps->formID || event.oldContainerFormID == event.newContainerFormID ||
                    (event.oldContainerFormID != kPlayer && event.newContainerFormID != kPlayer))
                    return RE::BSEventNotifyControl::kContinue;
                // The event comes before the count moves; the task reads it after.
                const auto epoch = generation.load();
                F4SE::GetTaskInterface()->AddTask([epoch] {
                    if (!loaded || generation != epoch) return;
                    const auto balance = Count(caps);
                    std::lock_guard lock(mutex);
                    if (enabled) queue.Change({kCapsIcon, capsBalance, balance, 0, 0, capsSound});
                    capsBalance = balance;
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install() {
        if (installed) return;
        auto* events = RE::TESContainerChangedEvent::GetEventSource();
        if (!events || !F4SE::GetTaskInterface()) return;
        caps = RE::TESForm::GetFormByID<RE::TESBoundObject>(kCaps);
        capsSound = RE::TESForm::GetFormByID<RE::BGSSoundDescriptorForm>(kCapsReceive);
        if (!capsSound) spdlog::warn("currency popups: ITMBottlecapsBarterReceive (Fallout4.esm 1F985B) is missing; caps show silently");
        static InventorySink sink;
        events->RegisterSink(&sink);
        installed = true;
        spdlog::info("currency popups: player caps listener registered");
    }

    void BeforeLoad() {
        loaded = false;
        ++generation;
        {
            std::lock_guard lock(mutex);
            queue.Clear();
        }
        if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([] { audio.Clear(); });
    }

    void AfterLoad() {
        if (!installed) return;
        BeforeLoad();
        {
            std::lock_guard lock(mutex);
            capsBalance = Count(caps);
        }
        loaded = true;
    }

    void SetEnabled(bool on) {
        if (enabled.exchange(on) == on || on) return;
        std::lock_guard lock(mutex);
        queue.Clear();
    }

    void Report(const Award& award, bool separate) {
        if (!loaded || !enabled) return;
        std::lock_guard lock(mutex);
        if (separate) queue.Grant(award);
        else queue.Change(award);
    }

    std::optional<fusionui::screens::hud::CurrencyUpdate> AdvanceHUD(float delta, bool gameplay) {
        std::optional<Award> award;
        {
            std::lock_guard lock(mutex);
            award = queue.Advance(delta, loaded && gameplay);
        }
        audio.Update(award, loaded && gameplay);
        if (!award) return std::nullopt;
        return fusionui::screens::hud::CurrencyUpdate{award->icon, static_cast<int>(award->before),
                                                      static_cast<int>(award->after) - static_cast<int>(award->before), award->elapsed};
    }
}
