#include "pch.h"
#include "hud/MessageFeed.h"
#include "hud/StatusHud.h"
#include "fusionframework/Translations.h"
#include "fusionui/fo4/MenuRefs.h"
#include "messagebox/core/MessageBox.h"

#include <mutex>

namespace fusionhud::messagefeed {
namespace {
// HUDMessagesModel, the same on 1.10.163, 1.10.984 and 1.11.x. It lives in the HUD data singleton's static buffer, so its
// address outlives a reset.
struct NoAlloc {};
using Waiting = RE::BSTObjectArena<RE::ShowHUDMessageEvent, NoAlloc, 8>;
static_assert(sizeof(Waiting) == 0x38);
constexpr std::size_t kShowSink = 0x08;
constexpr std::size_t kQuestMovie = 0x78;     // a quest's Vault Boy movie plays
constexpr std::size_t kFeaturedItem = 0xB0;   // two bools: a featured item's Vault Boy shows, and whether that is known
constexpr std::size_t kWaiting = 0x100, kWaitingLock = 0x138;
constexpr std::size_t kModes = 0x140;

using Show = RE::BSEventNotifyControl (*)(std::byte*, const RE::ShowHUDMessageEvent&, void*);
using Forget = RE::BSEventNotifyControl (*)(std::byte*, const RE::ClearHUDMessagesEvent&, void*);
Show originalShow{};
Forget originalForget{};
std::atomic<std::byte*> model{};
std::mutex mutex;
messages::Queue queue;
std::string added, removed;

messages::Message Read(const RE::ShowHUDMessageEvent& event)
{
    std::string text = event.messageText.c_str();
    if (text.starts_with('$')) text = fusionframework::translations::Translate(text);
    text = messagebox::CleanBody(messagebox::TextFromHtml(text));
    const bool keep = messages::NamesItem(text, added, removed);
    return {.text = std::move(text), .sound = event.soundName.c_str(), .radio = event.isRadioMessage, .keep = keep};
}

void Take()
{
    auto* base = model.load();
    if (!base) return;
    RE::BSAutoLock engine(*reinterpret_cast<RE::BSSpinLock*>(base + kWaitingLock));
    auto& waiting = *reinterpret_cast<Waiting*>(base + kWaiting);
    std::vector<RE::ShowHUDMessageEvent> commands;
    {
        const std::scoped_lock lock(mutex);
        for (const auto& event : waiting)
            if (messages::IsCommand(event.messageText.c_str())) commands.push_back(event);
            else queue.Add(Read(event));
    }
    if (commands.size() == waiting.size()) return;
    waiting.clear();
    // Back in the same order, under the queue's own lock, which its thread may take again.
    for (auto& command : commands) {
        command.canBeThrottled = false;
        originalShow(base + kShowSink, command, nullptr);
    }
}

bool HeldBack()
{
    const auto* base = model.load();
    if (!base) return false;
    const auto flag = [&](std::size_t offset) { return *reinterpret_cast<const bool*>(base + offset); };
    return flag(kQuestMovie) || (flag(kFeaturedItem) && flag(kFeaturedItem + 1)) ||
           !reinterpret_cast<const RE::HUDModes*>(base + kModes)->canBeVisible || fusionui::fo4::menurefs::IsOpen<RE::Console>();
}

// The game's own handler drops an empty message and a repeat within its throttle time first. A second Stimpak is no repeat:
// the queue counts it.
RE::BSEventNotifyControl OnShow(std::byte* sink, const RE::ShowHUDMessageEvent& event, void* source)
{
    const bool ours = statushud::DrawsMessages();
    auto passed = event;
    if (ours && Read(event).keep) passed.canBeThrottled = false;
    const auto result = originalShow(sink, passed, source);
    model = sink - kShowSink;
    if (ours) Take();
    return result;
}

RE::BSEventNotifyControl OnForget(std::byte* sink, const RE::ClearHUDMessagesEvent& event, void* source)
{
    Clear();
    return originalForget(sink, event, source);
}
}

void Install()
{
    if (originalShow) return;
    if (auto* settings = RE::GameSettingCollection::GetSingleton())
        for (const auto& [name, word] : {std::pair{"sAddItemtoInventory", &added}, std::pair{"sRemoveItemfromInventory", &removed}})
            if (const auto* setting = settings->GetSetting(name); setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString)
                *word = setting->GetString();
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::HUDMessagesModel[2]}, 1, originalForget, &OnForget);
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::HUDMessagesModel[1]}, 1, originalShow, &OnShow);
}

std::vector<messages::Row> Step(float seconds)
{
    Take();
    if (HeldBack()) return {};
    std::vector<std::string> sounds;
    std::vector<messages::Row> rows;
    {
        const std::scoped_lock lock(mutex);
        sounds = queue.Advance(seconds);
        rows.assign(queue.Rows().rbegin(), queue.Rows().rend());
    }
    for (const auto& sound : sounds) RE::UIUtils::PlayMenuSound(sound.c_str());
    return rows;
}

void HandBack()
{
    std::vector<messages::Message> left;
    {
        const std::scoped_lock lock(mutex);
        left = queue.Release();
    }
    for (const auto& message : left)
        RE::SendHUDMessage::ShowHUDMessage(messages::Caption(fusionui::padtext::Plain(message.text), message.count).c_str(),
                                           message.sound.empty() ? nullptr : message.sound.c_str(), false, false);
}

void Clear()
{
    const std::scoped_lock lock(mutex);
    queue.Clear();
}
}
