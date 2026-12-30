#include "pch.h"
#include "inspect/Inspect.h"
#include "inspect/core/ArmorPreview.h"
#include "hud/Settings.h"

#include <unordered_map>

namespace fusionhud::inspect {
    namespace {
        // ExamineMenu::ShowCurrent3D queues the preview with Inventory3DManager::QueueLoad3D(moddedInventoryItem, 0,
        // nullptr): Display then loads itemBase through the manager's temp ref, whose Load3D builds an armor's world
        // model whatever its addon index. This hands the queue an armor whose own world model shows the worn addon.
        std::string Lower(std::string_view path) {
            std::string lower(path);
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return lower;
        }

        // An armor whose default addon wears this mesh and that has a world model (the converted Pipboy2 has none; its
        // Mk VII and paint skins carry PipBoy2000_InventoryObject.nif). A temporary STAT with the model drew nothing in
        // game. Only the default addon counts: FO4's Pip-Boy lists the 2000 addon at index 1 beside its own world
        // model. A donor whose look takes several addons is skipped.
        std::size_t AddonsAt(const RE::TESObjectARMO& armor, std::uint16_t index) {
            return static_cast<std::size_t>(std::ranges::count(armor.modelArray, index, &RE::TESObjectARMO::ArmorAddon::index));
        }

        const RE::TESObjectARMO* DonorFor(const RE::BGSModelMaterialSwap& worn) {
            static const auto donors = [] {
                std::unordered_map<std::string, const RE::TESObjectARMO*> map;
                auto* data = RE::TESDataHandler::GetSingleton();
                if (!data) return map;
                for (const auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                    if (armor->worldModel[0].model.empty() || AddonsAt(*armor, armor->armorData.index) != 1) continue;
                    for (const auto& entry : armor->modelArray) {
                        if (entry.index != armor->armorData.index || !entry.armorAddon) continue;
                        for (const auto& biped : entry.armorAddon->bipedModel) {
                            if (biped.model.empty()) continue;
                            // Prefer a donor without its own material swap: the others are paint skins.
                            auto& donor = map[Lower(biped.GetModel())];
                            if (!donor || (donor->worldModel[0].swapForm && !armor->worldModel[0].swapForm)) donor = armor;
                        }
                    }
                }
                return map;
            }();
            const auto found = donors.find(Lower(worn.GetModel()));
            return found != donors.end() ? found->second : nullptr;
        }

        // The instance's addon index the way ShowCurrent3D reads it. CommonLib's CreateBaseInstanceData needs values
        // AND an item index; the engine's needs either, so ApplyMods is called with the engine's test.
        std::uint16_t InstanceIndex(RE::ExamineMenu& menu, const RE::TESObjectARMO& armor) {
            RE::BSTSmartPointer<RE::TBO_InstanceData> data;
            if (const auto* extra = menu.GetObjectInstanceExtra(); extra && (extra->values || extra->itemIndex != 0xFFFF))
                armor.ApplyMods(data, extra);
            return data ? static_cast<RE::TESObjectARMO::InstanceData*>(data.get())->index : armor.armorData.index;
        }

        // A donor shows the worn mesh alone. Backpack skins share a few strap meshes and are an attached part's model, so
        // one showed as whichever item also wears those straps. Fusion Framework swaps their world model instead.
        bool HasAttachedModel(RE::ExamineMenu& menu) {
            const auto* extra = menu.GetObjectInstanceExtra();
            if (!extra || !extra->values) return false;
            return std::ranges::any_of(extra->GetIndexData(), [](const auto& entry) {
                const auto* mod = entry.disabled ? nullptr : RE::TESForm::GetFormByID<RE::BGSMod::Attachment::Mod>(entry.objectID);
                return mod && !mod->model.empty();
            });
        }

        void SwapQueuedModel(RE::ExamineMenu& menu) {
            auto& manager = menu.inv3DModelManager;
            auto* armor = menu.moddedInventoryItem.object ? menu.moddedInventoryItem.object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor) return;
            if (!manager.queueShowItem || manager.itemBase != armor || settings::MenuStandby()) {
                spdlog::info("armor preview: {:08X} not queued (queue {} base {})", armor->GetFormID(), manager.queueShowItem,
                              manager.itemBase == armor);
                return;
            }
            if (HasAttachedModel(menu)) return;
            const auto instanceIndex = InstanceIndex(menu, *armor);
            const auto* addon = core::SwappedAddon<RE::TESObjectARMO::ArmorAddon>(
                {armor->modelArray.data(), armor->modelArray.size()}, armor->armorData.index, instanceIndex);
            auto* player = RE::PlayerCharacter::GetSingleton();
            spdlog::info("armor preview: {:08X} index {} -> {} addon {:08X}", armor->GetFormID(), armor->armorData.index, instanceIndex,
                          addon ? addon->GetFormID() : 0);
            if (!addon || !player || AddonsAt(*armor, instanceIndex) != 1) return;
            // TESObjectARMA::GetBipedModel: female falls back to the male model when it has none.
            const auto& worn = addon->bipedModel[player->GetSex() == RE::SEX::kFemale && !addon->bipedModel[1].model.empty() ? 1 : 0];
            auto* donor = DonorFor(worn);
            spdlog::info("armor preview: worn '{}' -> {:08X}", worn.GetModel(), donor ? donor->GetFormID() : 0);
            if (donor) manager.itemBase = const_cast<RE::TESObjectARMO*>(donor);
        }

        struct ShowCurrent3D {
            static inline REL::Relocation<void (*)(RE::ExamineMenu*)> original;
            static void Thunk(RE::ExamineMenu* menu) {
                original(menu);
                SwapQueuedModel(*menu);
            }
        };
    }

    void InstallArmorPreview() {
        // PowerArmorModMenu and RobotModMenu have their own ShowCurrent3D; CookingMenu shares this one but has no armor.
        ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::ExamineMenu[0]}, 0x1D, ShowCurrent3D::original, ShowCurrent3D::Thunk);
        spdlog::info("armor preview: workbench previews show the addon the instance's addon index picks");
    }
}
