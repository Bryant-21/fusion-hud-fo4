#include "pch.h"
#include "dialogue/Journal.h"
#include "favorites/Favorites.h"
#include "lists/Parts.h"
#include "looks/Body.h"
#include "looks/BodyMorphs.h"
#include "pipboy/Parts.h"
#include "pipboy/core/NewItemTracker.h"
#include "workshop/Modify.h"

#include <mutex>

// Fusion HUD's co-save ('FHUD'): record 'NEWI' here; its callbacks also carry the favorites wheels, the item locks
// ('ILCK', lists/Parts.h), the read items ('READ', ReadMarks.cpp), the characters' bodies ('BODY', looks/Body.h) and the
// conversations ('CONV', dialogue/Journal.h).
namespace fusionhud::pipboy::newitems {
namespace {
using Tracker = core::NewItemTracker;
constexpr std::uint32_t kPlayer = 0x14;
constexpr std::uint32_t kUniqueID = 'FHUD';
constexpr std::uint32_t kRecord = 'NEWI';
constexpr std::uint32_t kVersion = 1;

Tracker g_tracker;
std::mutex g_mutex;
std::uint32_t g_limit = core::kDefaultNewItemCount;
bool g_installed = false;

class AcquireSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event,
                                          RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
    {
        if (event.newContainerFormID != kPlayer || event.oldContainerFormID == kPlayer || !event.baseObjectFormID)
            return RE::BSEventNotifyControl::kContinue;
        std::lock_guard lock(g_mutex);
        g_tracker.Acquired(event.baseObjectFormID);
        return RE::BSEventNotifyControl::kContinue;
    }
};

void Save(const F4SE::SerializationInterface* serial)
{
    std::vector<std::uint32_t> formIDs;
    {
        std::lock_guard lock(g_mutex);
        formIDs = g_tracker.Encode();
    }
    const auto count = static_cast<std::uint32_t>(formIDs.size());
    if (!serial->OpenRecord(kRecord, kVersion) || !serial->WriteRecordData(&count, sizeof(count)) ||
        (count && !serial->WriteRecordData(formIDs.data(), static_cast<std::uint32_t>(count * sizeof(std::uint32_t)))))
        spdlog::error("Pip-Boy tabs: could not save the new item list");
    fusionhud::favorites::SaveWheels(serial);
    fusionhud::itemlocks::Save(serial);
    fusionhud::workshop::modify::Save(serial);
    readmarks::Save(serial);
    fusionhud::looks::body::Save(serial);
    fusionhud::looks::body::morphs::Save(serial);
    fusionhud::dialogue::journal::Save(serial);
}

void LoadRecords(const F4SE::SerializationInterface* serial)
{
    std::uint32_t type{}, version{}, length{};
    while (serial->GetNextRecordInfo(type, version, length)) {
        if (type == fusionhud::favorites::kWheelsRecord) {
            fusionhud::favorites::LoadWheels(serial, version, length);
            continue;
        }
        if (type == fusionhud::favorites::kPairsRecord) {
            fusionhud::favorites::LoadPairs(serial, version, length);
            continue;
        }
        if (type == fusionhud::itemlocks::kRecord) {
            fusionhud::itemlocks::Load(serial, version, length);
            continue;
        }
        if (fusionhud::workshop::modify::LoadRecord(serial, type, version, length)) continue;
        if (type == readmarks::kRecord) {
            readmarks::Load(serial, version, length);
            continue;
        }
        if (type == fusionhud::looks::body::kCosaveRecord) {
            fusionhud::looks::body::Load(serial, version, length);
            continue;
        }
        if (type == fusionhud::looks::body::morphs::kCosaveRecord) {
            fusionhud::looks::body::morphs::Load(serial, version, length);
            continue;
        }
        if (type == fusionhud::dialogue::journal::kRecord) {
            fusionhud::dialogue::journal::Load(serial, version, length);
            continue;
        }
        if (type != kRecord) continue;
        std::uint32_t count = 0;
        if (version != kVersion || length < sizeof(count) || serial->ReadRecordData(&count, sizeof(count)) != sizeof(count) ||
            count > Tracker::kCapacity || length != sizeof(count) + count * sizeof(std::uint32_t)) {
            spdlog::error("Pip-Boy tabs: invalid new item record; the list is reset");
            continue;
        }
        std::vector<std::uint32_t> formIDs(count);
        if (count && serial->ReadRecordData(formIDs.data(), static_cast<std::uint32_t>(count * sizeof(std::uint32_t))) !=
                         count * sizeof(std::uint32_t)) {
            spdlog::error("Pip-Boy tabs: truncated new item record; the list is reset");
            continue;
        }
        std::vector<std::uint32_t> resolved;
        for (const auto formID : formIDs)
            if (const auto current = serial->ResolveFormID(formID); current && *current) resolved.push_back(*current);
        std::lock_guard lock(g_mutex);
        g_tracker = Tracker::Decode(resolved);
    }
}

void Revert(const F4SE::SerializationInterface*)
{
    {
        std::lock_guard lock(g_mutex);
        g_tracker.Clear();
    }
    fusionhud::favorites::RevertWheels();
    fusionhud::itemlocks::Revert();
    fusionhud::workshop::modify::Revert();
    readmarks::Revert();
    fusionhud::looks::body::Revert();
    fusionhud::looks::body::morphs::Revert();
    fusionhud::dialogue::journal::Revert();
}
}

void RegisterSerialization()
{
    auto* serial = F4SE::GetSerializationInterface();
    if (!serial) {
        spdlog::error("Pip-Boy tabs: no serialization interface; the NEW list is not saved");
        return;
    }
    serial->SetUniqueID(kUniqueID);
    serial->SetSaveCallback(Save);
    serial->SetLoadCallback(LoadRecords);
    serial->SetRevertCallback(Revert);
}

void Install(int limit)
{
    if (g_installed) return;
    g_limit = core::ClampNewItemCount(limit);
    auto* source = RE::TESContainerChangedEvent::GetEventSource();
    if (!source) {
        spdlog::error("Pip-Boy tabs: no TESContainerChangedEvent source; the NEW tab stays empty");
        return;
    }
    static AcquireSink sink;
    source->RegisterSink(&sink);
    g_installed = true;
    spdlog::info("Pip-Boy tabs: new item tracking registered");
}

bool Armed() { return g_installed; }

void BeforeLoad()
{
    std::lock_guard lock(g_mutex);
    g_tracker.Clear();
}

std::vector<std::uint32_t> Recent()
{
    std::lock_guard lock(g_mutex);
    return g_tracker.Recent(g_limit);
}
}
