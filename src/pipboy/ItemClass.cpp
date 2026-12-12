#include "pch.h"
#include "fusionframework/FormLookup.h"
#include "hud/Pull.h"
#include "lists/Lists.h"
#include "pipboy/Parts.h"
#include "pipboy/core/ItemClass.h"

#include <MinHook.h>
#include <atomic>
#include <string_view>

// The one post-hook on PipboyInventoryData::InitializeItem, shared by the filter bits and the providers' pipboyRow.
// PopulateItemCardInfo is inlined on AE 1.11.221 and is not a valid site. NEW is not classified here: the tab movie
// applies it from the recency list.
namespace fusionhud::pipboy::itemclass {
namespace {
using InitializeItemFn = void (*)(RE::PipboyInventoryData*, const RE::BGSInventoryItem*, const RE::BGSInventoryItem::Stack*,
                                  RE::PipboyObject*, const RE::InventoryInterface::Handle*, std::uint32_t);

constexpr const char* kFilterMember = "filterFlag";

struct Keywords {
    RE::BGSKeyword* food{};
    RE::BGSKeyword* drink{};
    RE::BGSKeyword* nukaCola{};
    RE::BGSKeyword* chem{};
    RE::BGSKeyword* powerArmor{};
};

InitializeItemFn g_original{};
Keywords g_keywords;
bool g_armed = false;
bool g_classify = false;
std::atomic<bool> g_warnedMissing{false};
std::atomic<bool> g_loggedScan{false};

bool HasKeyword(const RE::TESForm* form, const RE::BGSKeyword* keyword)
{
    const auto* keywordForm = form ? form->As<RE::BGSKeywordForm>() : nullptr;
    return keyword && keywordForm && keywordForm->HasKeywordID(keyword->formID);
}

core::ItemFacts Facts(const RE::TESBoundObject* object)
{
    core::ItemFacts facts;
    if (const auto* armor = object->As<RE::TESObjectARMO>()) {
        facts.isArmor = true;
        facts.bipedSlots = armor->bipedModelData.bipedObjectSlots;
        facts.isPowerArmor = HasKeyword(armor, g_keywords.powerArmor) || pull::PipboyItemPowerArmor(object);
    }
    if (const auto* alchemy = object->As<RE::AlchemyItem>()) {
        facts.isAlchemy = true;
        facts.isFood = alchemy->IsFood();
        facts.hasFoodKeyword = HasKeyword(alchemy, g_keywords.food);
        facts.hasDrinkKeyword = HasKeyword(alchemy, g_keywords.drink);
        facts.hasNukaColaKeyword = HasKeyword(alchemy, g_keywords.nukaCola);
        facts.hasChemKeyword = HasKeyword(alchemy, g_keywords.chem);
    }
    return facts;
}

// The engine interns the PipboyObject member keys as BSFixedStringCS statics, so the pointer compare inside GetMember
// can miss even though the member is present. Fall back to a scan of memberMap.
RE::PipboyValue* FindFilterFlag(RE::PipboyObject* object)
{
    if (auto* direct = object->GetMember<RE::PipboyValue*>(RE::BSFixedString{kFilterMember})) return direct;
    for (const auto& entry : object->memberMap) {
        if (entry.first.c_str() && std::string_view{entry.first.c_str()} == kFilterMember) {
            if (!g_loggedScan.exchange(true)) spdlog::info("Pip-Boy tabs: filterFlag reached by member scan, not by GetMember");
            return entry.second;
        }
    }
    return nullptr;
}

void OrFilterBits(RE::PipboyObject* object, std::uint32_t bits)
{
    auto* value = FindFilterFlag(object);
    if (!value || value->GetType() != RE::PipboyValue::SERIALIZATION_DATA_TYPE::kUint32) {
        if (!g_warnedMissing.exchange(true)) spdlog::warn("Pip-Boy tabs: filterFlag member not reachable; ARMOR and FOOD/DRINK stay empty");
        return;
    }
    auto* primitive = static_cast<RE::PipboyPrimitiveValue<std::uint32_t>*>(value);
    if ((primitive->m_value & bits) == bits) return;
    primitive->m_value |= bits;
    for (auto* dirty = value; dirty; dirty = dirty->m_parent) {
        dirty->m_isDirtyGame = true;
        dirty->m_isDirtyToCompanion = true;
    }
}

void InitializeItemHook(RE::PipboyInventoryData* self, const RE::BGSInventoryItem* item, const RE::BGSInventoryItem::Stack* stack,
                        RE::PipboyObject* object, const RE::InventoryInterface::Handle* handle, std::uint32_t stackIndex)
{
    g_original(self, item, stack, object, handle, stackIndex);
    if (!item || !item->object || !object) return;
    if (g_classify)
        if (const auto bits = core::ClassifyBits(Facts(item->object))) OrFilterBits(object, bits);
    lists::ObservePipboyRow(item, stack, object, handle, stackIndex);
    pull::PipboyRow({sizeof(FUSIONHUD_PipboyRow), self, item, stack, object, handle, stackIndex});
}
}

bool Install(bool classify)
{
    g_classify = classify;
    if (g_armed) return true;
    if (!RE::TESDataHandler::GetSingleton()) {
        spdlog::error("Pip-Boy tabs: no TESDataHandler; item classification unavailable");
        return false;
    }
    const auto keyword = [](RE::TESFormID id) { return fusionframework::forms::LookupForm<RE::BGSKeyword>(id, "Fallout4.esm"); };
    g_keywords = {keyword(0x055ECC), keyword(0x0F4AEC), keyword(0x249F30), keyword(0x0F4AE7), keyword(0x04D8A1)};
    if (!g_keywords.food || !g_keywords.drink || !g_keywords.nukaCola)
        spdlog::warn("Pip-Boy tabs: ObjectTypeFood/Drink/NukaCola missing; FOOD/DRINK falls back to the ALCH food flag");

    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        spdlog::error("Pip-Boy tabs: MinHook initialization failed: {}", MH_StatusToString(init));
        return false;
    }
    const REL::Relocation<std::uintptr_t> target{RE::ID::PipboyInventoryData::InitializeItem};
    auto* address = reinterpret_cast<void*>(target.address());
    const auto created = MH_CreateHook(address, reinterpret_cast<void*>(InitializeItemHook), reinterpret_cast<void**>(&g_original));
    if (created != MH_OK) {
        spdlog::error("Pip-Boy tabs: InitializeItem hook unavailable: {}", MH_StatusToString(created));
        return false;
    }
    const auto enabled = MH_EnableHook(address);
    if (enabled != MH_OK) {
        MH_RemoveHook(address);
        spdlog::error("Pip-Boy tabs: InitializeItem hook enable failed: {}", MH_StatusToString(enabled));
        return false;
    }
    g_armed = true;
    spdlog::info("Pip-Boy rows: hook ready (tab classification {})", classify ? "on" : "off");
    return true;
}

bool Armed() { return g_armed; }

core::ItemFacts FactsOf(const RE::TESBoundObject* object) { return object ? Facts(object) : core::ItemFacts{}; }
}
