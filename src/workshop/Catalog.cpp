#include "pch.h"
#include "workshop/Catalog.h"
#include "GameIDs.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/UiText.h"
#include "lists/ItemSorter.h"

#include <RE/E/ExtraAliasInstanceArray.h>
#include <RE/E/ExtraLeveledCreature.h>
#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/W/WorkshopMenu.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <unordered_map>

namespace fusionhud::workshop::engine {
    namespace {
        namespace menurefs = fusionui::fo4::menurefs;

        Node& Root() {
            static REL::Relocation<Node*> root{ids::Workshop::RootNode};
            return *root;
        }

        std::string Label(const Node& node) {
            for (const auto* form : {static_cast<RE::TESForm*>(node.filterKeyword), node.form,
                                     node.recipe ? node.recipe->GetCreatedItem() : nullptr})
                if (form)
                    if (const auto name = RE::TESFullName::GetFullName(*form); !name.empty()) return std::string(name);
            return fusionhud::i18n::Text("$FusionHUD_Objects", "Objects");
        }

        Node* ResolvePath(std::span<const std::uint32_t> path) {
            auto* node = &Root();
            for (const auto index : path) {
                if (index >= node->children.size() || !node->children[index]) return nullptr;
                node = node->children[index].get();
            }
            return node;
        }

        // The tree builder checks each recipe against its category's keyword, or none under
        // WorkshopMiscItemKeyword; ordinary leaves store no keyword.
        bool CanShow(const Node& node) {
            auto* category = node.parent ? node.parent->filterKeyword : nullptr;
            return RE::Workshop::WorkshopCanShowRecipe(node.recipe, category) || RE::Workshop::WorkshopCanShowRecipe(node.recipe, nullptr);
        }

        std::uint32_t Available(std::uint32_t row, std::uint32_t column) {
            static REL::Relocation<bool (*)(std::uint32_t&, std::uint32_t, std::uint32_t)> getCount{ids::Workshop::GetAvailableCount};
            std::uint32_t count{};
            return getCount(count, row, column) ? count : 0;
        }

        bool GodMode() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->IsGodMode();
        }

        // God mode builds without the recipe's perks, as Workshop::GetAvailableCount has it.
        bool PassesConditions(RE::BGSConstructibleObject& recipe) { return GodMode() || recipe.PlayerPassesConditions(); }

        void ToggleWorkshopEditMode(const RE::Workshop::ContextData& context) {
            static REL::Relocation<void (*)(const RE::Workshop::ContextData&)> toggle{ids::Workshop::ToggleEditMode};
            toggle(context);
        }

        // The game passes its BSPointerHandle by address; CommonLib's wrapper passes the handle itself, which the game
        // read as a pointer, which crashes when placing a wire.
        void SelectEditItem(const RE::ObjectRefHandle& handle) {
            static REL::Relocation<void (*)(const RE::ObjectRefHandle*)> select{RE::ID::Workshop::SetSelectedEditItem};
            select(&handle);
        }

        std::uint32_t BuildCount(const Node& node, std::uint32_t& stored) {
            if (REX::FModule::IsRuntimeOG()) {
                static REL::Relocation<std::uint32_t (*)(const Node&, std::uint32_t&)> count{ids::Workshop::BuildCount};
                return count(node, stored);
            }
            if (RE::Workshop::FreeBuild() || GodMode()) return 999;
            // The workbench itself lacks what the player carries and the supply lines bring, which building also spends.
            static REL::Relocation<RE::ObjectRefHandle*> shared{ids::Workshop::SharedWorkshopContainer};
            const auto workshop = shared->get();
            if (!workshop) return 0;
            static REL::Relocation<void (*)(const RE::BGSConstructibleObject&, const RE::NiPointer<RE::TESObjectREFR>&, bool, std::uint32_t&)> count{
                ids::Workshop::BuildCount};
            std::uint32_t available{};
            count(*node.recipe, workshop, false, available);
            if (node.form) stored = StoredCount(node.form);
            return available + stored;
        }

        // The menu re-reads every tile a few times a second, and each uncached count scans the workshop's shared
        // container per component (Workshop::GetBuildCount); a count moves only when materials do. Stored
        // counts change without a container event, so a cached count also expires after a couple of seconds.
        std::atomic<std::uint64_t> materialsGeneration{1};
        // Only the player's and this workshop's containers count; on large load orders other containers (settlers, NPC
        // loot, scripts) change many times a second. Supply-linked workshops are left to the expiry.
        class MaterialsWatch final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
                constexpr std::uint32_t kPlayer = 0x14;
                const auto workshop = workshopID.load(std::memory_order_relaxed);
                const auto counts = [&](std::uint32_t id) { return id && (id == kPlayer || id == workshop); };
                if (counts(event.oldContainerFormID) || counts(event.newContainerFormID)) materialsGeneration.fetch_add(1, std::memory_order_relaxed);
                return RE::BSEventNotifyControl::kContinue;
            }
            std::atomic<std::uint32_t> workshopID{};
        };

        std::uint32_t CachedBuildCount(const Node& node, RE::TESObjectREFR* workshop, std::uint32_t& stored) {
            static MaterialsWatch watch;
            static const bool watching = [] {
                auto* source = RE::TESContainerChangedEvent::GetEventSource();
                if (source) source->RegisterSink(&watch);
                return source != nullptr;
            }();
            struct Cached {
                const RE::BGSConstructibleObject* recipe;
                std::uint64_t generation;
                std::chrono::steady_clock::time_point expires;
                std::uint32_t count, stored;
            };
            static std::unordered_map<const Node*, Cached> cache;
            if (const auto id = workshop ? workshop->GetFormID() : 0; watch.workshopID.load(std::memory_order_relaxed) != id) {
                watch.workshopID.store(id, std::memory_order_relaxed);
                materialsGeneration.fetch_add(1, std::memory_order_relaxed);
            }
            const auto now = std::chrono::steady_clock::now();
            const auto generation = materialsGeneration.load(std::memory_order_relaxed);
            if (const auto found = cache.find(&node); watching && found != cache.end() && found->second.recipe == node.recipe &&
                                                      found->second.generation == generation && now < found->second.expires) {
                stored = found->second.stored;
                return found->second.count;
            }
            const auto count = BuildCount(node, stored);
            // Sized for a whole tree: big build mods add tens of thousands of nodes, and a smaller cap emptied the cache
            // every refresh under the Buildable filter.
            if (cache.size() > 65536) cache.clear();
            // Spread over 2-3 s so an open folder's tiles don't all recount in the same refresh.
            const auto expires = now + std::chrono::milliseconds(2000 + std::hash<const Node*>{}(&node) % 1000);
            cache.insert_or_assign(&node, Cached{node.recipe, generation, expires, count, stored});
            return count;
        }

        Entry EntryOf(Node& node, const std::vector<std::uint32_t>& path) {
            Entry entry{.path = path, .node = &node, .recipe = node.recipe};
            entry.object = node.form ? node.form : node.recipe->GetCreatedItem();
            entry.placementSupported = entry.object && entry.object->As<RE::TESBoundObject>() && !(node.sourceFormListRecipe && !node.form);
            entry.label = Label(node);
            return entry;
        }

        bool NewItemMode() {
            static REL::Relocation<bool (*)()> query{ids::Workshop::NewItemMode};
            return query();
        }
        bool HoldingEditItem() {
            static REL::Relocation<bool (*)()> query{ids::Workshop::HasActiveEditItem};
            return query();
        }
        bool Wiring() {
            static REL::Relocation<bool (*)()> query{ids::Workshop::IsPlacementItemWire};
            return query();
        }

        // CommonLib's input events are novtable, so a constructed one has none: the stock handler's QUserEvent() call
        // jumps through stack garbage. The game's vtable id is the same on OG and AE.
        thread_local bool sending{};

        void WorkshopButton(RE::WorkshopMenu& menu, const char* name) {
            const struct Sending {
                Sending() { sending = true; }
                ~Sending() { sending = false; }
            } scope;
            RE::ButtonEvent event;
            static REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::ButtonEvent[0]};
            *reinterpret_cast<std::uintptr_t*>(&event) = vtable.address();
            event.device = RE::INPUT_DEVICE::kKeyboard;
            event.eventType = RE::INPUT_EVENT_TYPE::kButton;
            event.strUserEvent = name;
            event.value = 1;
            menu.OnButtonEvent(&event);
            event.value = 0;
            event.heldDownSecs = 0.01F;
            menu.OnButtonEvent(&event);
        }

        RE::NiPointer<RE::TESObjectREFR> EditReference(RE::WorkshopMenu& menu) {
            // A held wire's target is the connector its end snapped to.
            if (Wiring()) {
                static REL::Relocation<RE::ObjectRefHandle*> current{ids::Workshop::CurrentPowerConnection};
                static REL::Relocation<RE::ObjectRefHandle*> first{ids::Workshop::FirstPowerConnection};
                return *current != *first ? current->get() : nullptr;
            }
            if (HoldingEditItem()) return RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
            // Stock Modify grabs, stores and scraps Workshop::hPlacementItem, the highlighted object; the activate pick
            // below is only for settlers.
            if (auto highlighted = RE::Workshop::GetPlacementItem()->get()) return highlighted;
            static REL::Relocation<RE::TESObjectREFR* (*)(RE::WorkshopMenu*)> pick{ids::Workshop::GetWorkshopPickRef};
            return RE::NiPointer<RE::TESObjectREFR>(pick(&menu));
        }

        RE::BGSKeyword* WorkshopItemKeyword() {
            static auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x054BA6);
            return keyword;
        }

        bool Editable(RE::TESObjectREFR& ref, RE::TESObjectREFR* workshop) {
            if (!workshop || !ref.parentCell || !ref.parentCell->IsAttached() || ref.IsDisabled()) return false;
            // The settlement's own scrappable clutter and walls aren't linked to any workshop; only another workshop's items are out.
            if (const auto* owner = ref.GetLinkedRef(WorkshopItemKeyword()); owner && owner != workshop) return false;
            return RE::Workshop::IsLocationWithinBuildableArea(*workshop, ref.GetPosition());
        }

        // Placed items link to the workshop with WorkshopItemKeyword, so its reverse links list every copy of a base.
        std::uint32_t BuiltCount(const RE::TESForm& base, RE::TESObjectREFR* workshop) {
            auto* keyword = WorkshopItemKeyword();
            auto* children = workshop && workshop->extraList ? workshop->extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
            if (!keyword || !children) return 0;
            std::uint32_t count{};
            for (const auto& child : children->linkedChildren) {
                if (child.keyword != keyword) continue;
                const auto ref = child.REFR.get();
                if (ref && !ref->IsDisabled() && RecipeBase(*ref) == &base) ++count;
            }
            return count;
        }

        // CommonLib has no ExtraOwnership, and its GetOwner names an owning reference only by its base. The same on OG and AE.
        struct ExtraOwnership : RE::BSExtraData {
            RE::TESForm* owner;     // a base actor or faction; null when a reference owns it
            RE::TESFormID ownerRef;
            bool noCrime;
        };
        static_assert(sizeof(ExtraOwnership) == 0x28);

        const ExtraOwnership* OwnershipOf(const RE::TESObjectREFR& object) {
            return object.extraList ? static_cast<const ExtraOwnership*>(object.extraList->GetByType(RE::EXTRA_DATA_TYPE::kOwnership)) : nullptr;
        }

        // WorkshopWorkObject: crops, guard posts, stores and the rest a settler is assigned to.
        bool IsWorkObject(const RE::TESObjectREFR& object) {
            static auto* const keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x020592);
            return keyword && object.HasKeyword(keyword);
        }

        // As WorkshopObjectScript::GetAssignedActor and IsFactionOwner. Not TESObjectREFR::IsAnOwner: that says yes to
        // everything while the settler is being commanded.
        bool Owns(const RE::Actor& settler, const ExtraOwnership& object, bool bed) {
            if (object.ownerRef) return object.ownerRef == settler.GetFormID();
            if (const auto* npc = settler.GetNPC(); npc && object.owner == npc) return npc->IsUnique();
            const auto* faction = bed && object.owner ? object.owner->As<RE::TESFaction>() : nullptr;
            return faction && settler.IsInFaction(faction);
        }

        // WorkshopParent's CaravanActors alias: its scripts leave the supply line's links and values on a settler taken off it.
        bool OnSupplyLine(const RE::TESObjectREFR& settler) {
            constexpr RE::TESFormID kWorkshopParent = 0x02058E;
            constexpr std::uint32_t kCaravanActors = 44;
            auto* aliases = settler.extraList ? settler.extraList->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
            if (!aliases) return false;
            const RE::BSAutoReadLock lock{aliases->aliasArrayLock};
            return std::ranges::any_of(aliases->aliasArray, [](const RE::BGSRefAliasInstanceData& entry) {
                return entry.quest && entry.quest->GetFormID() == kWorkshopParent && entry.alias && entry.alias->aliasID == kCaravanActors;
            });
        }

        // None for an actor that takes no orders (brahmin, children).
        std::optional<Assignment> AssignmentOf(RE::TESObjectREFR& ref, RE::TESObjectREFR* workshop) {
            static auto* const allowCommand = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x12818F);
            static auto* const caravanEnd = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x066EAF);
            static auto* const robot = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x12723F);  // WorkshopRatingPopulationRobots
            const auto* settler = ref.As<RE::Actor>();
            const auto* values = RE::ActorValue::GetSingleton();
            auto* children = workshop && workshop->extraList ? workshop->extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
            if (!settler || !values || !values->resourceBed || !children || !allowCommand || !ref.HasKeyword(allowCommand)) return std::nullopt;
            Assignment result{.sleeps = !robot || ref.GetBaseActorValue(*robot) <= 0};
            for (const auto& child : children->linkedChildren) {
                if (child.keyword != WorkshopItemKeyword()) continue;
                const auto object = child.REFR.get();
                if (!object || object->IsDisabled() || object->IsDeleted() || object->As<RE::Actor>()) continue;
                const auto* owner = OwnershipOf(*object);
                if (!owner) continue;
                const bool bed = object->GetBaseActorValue(*values->resourceBed) > 0;
                if ((!bed && !IsWorkObject(*object)) || !Owns(*settler, *owner, bed)) continue;
                const char* name = object->GetDisplayFullName();
                (bed ? result.beds : result.work).push_back(itemsorter::Stripped(name ? name : ""));
            }
            if (OnSupplyLine(ref)) {
                const auto* marker = caravanEnd ? ref.GetLinkedRef(caravanEnd) : nullptr;
                const auto* location = marker ? marker->GetCurrentLocation() : nullptr;
                result.supplyLine = location ? std::string(RE::TESFullName::GetFullName(*location)) : std::string{};
            }
            return result;
        }

        // None for an object that takes no worker.
        std::optional<std::string> WorkerOf(const RE::TESObjectREFR& object) {
            if (object.As<RE::Actor>() || !IsWorkObject(object)) return std::nullopt;
            const auto* extra = OwnershipOf(object);
            if (!extra) return std::string{};
            const char* name{};
            if (auto* settler = RE::TESForm::GetFormByID<RE::TESObjectREFR>(extra->ownerRef)) name = settler->GetDisplayFullName();
            else if (const auto* npc = extra->owner ? extra->owner->As<RE::TESNPC>() : nullptr; npc && npc->IsUnique()) name = npc->GetFullName();
            return itemsorter::Stripped(name ? name : "");
        }

        // Unbuildable ghosts: CreateNewReference makes a ghost only when the workshop holds the materials or
        // in god mode, which changes nothing else there; PlaceCurrentReference checks the materials again when it spends.
        class MaterialsWaived {
        public:
            explicit MaterialsWaived(bool waive) {
                static REL::Relocation<bool*> godMode{ids::Workshop::GodMode};
                if (waive && !*godMode) *(flag_ = godMode.get()) = true;
            }
            ~MaterialsWaived() {
                if (flag_) *flag_ = false;
            }
            MaterialsWaived(const MaterialsWaived&) = delete;
            MaterialsWaived& operator=(const MaterialsWaived&) = delete;

        private:
            bool* flag_{};
        };

        bool MenuReady(const menurefs::Ref<RE::WorkshopMenu>& menu) { return menu && menu->OnStack() && menu->initialized; }
    }

    Tree ReadTree() {
        Tree result;
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        if (!MenuReady(menu)) return result;
        std::vector<std::uint32_t> path;
        std::function<void(Node&, std::uint32_t)> visit = [&](Node& node, std::uint32_t parent) {
            if (node.children.empty()) {
                if (node.recipe) result.recipes.push_back(EntryOf(node, path));
                return;
            }
            if (!path.empty()) {
                const auto id = static_cast<std::uint32_t>(result.folders.size());
                result.folders.push_back({path, parent, Label(node), &node});
                parent = id;
            }
            for (std::uint32_t i = 0; i < node.children.size(); ++i) {
                if (!node.children[i]) continue;
                path.push_back(i);
                visit(*node.children[i], parent);
                path.pop_back();
            }
        };
        visit(Root(), UINT32_MAX);
        return result;
    }

    namespace {
        std::atomic<std::uint64_t> treeGeneration{1};
    }
    std::uint64_t TreeGeneration() { return treeGeneration.load(std::memory_order_relaxed); }
    void WorkshopModeChanged() { treeGeneration.fetch_add(1, std::memory_order_relaxed); }

    Node* Resolve(const Entry& entry) {
        auto* node = ResolvePath(entry.path);
        return node && node->recipe && node->recipe == entry.recipe ? node : nullptr;
    }

    bool Within(const Entry& entry, const std::vector<std::uint32_t>& folder) {
        return entry.path.size() > folder.size() && std::equal(folder.begin(), folder.end(), entry.path.begin());
    }

    const RE::TESForm* RecipeBase(const RE::TESObjectREFR& ref) {
        const auto* leveled = ref.extraList ? ref.extraList->GetByType<RE::ExtraLeveledCreature>() : nullptr;
        return leveled && leveled->originalBase ? leveled->originalBase : static_cast<const RE::TESForm*>(ref.GetObjectReference());
    }

    std::uint32_t StoredCount(const RE::TESForm* object) {
        static REL::Relocation<std::uint32_t (*)(const RE::TESForm&)> getStored{ids::Workshop::GetStoredItemCount};
        return object ? getStored(*object) : 0;
    }

    RecipeFacts Facts(const Entry& entry, RE::TESObjectREFR* workshop, bool queryCosts) {
        RecipeFacts facts{.placementSupported = entry.placementSupported};
        auto* node = Resolve(entry);
        if (!node) return facts;
        std::uint32_t column{};
        const auto* selected = RE::Workshop::GetSelectedWorkshopMenuNode(node->row, column);
        facts.affordabilityKnown = queryCosts || (selected && selected->parent == node->parent);
        std::uint32_t stored{};
        facts.buildable = facts.placementSupported && facts.affordabilityKnown &&
                          CachedBuildCount(*node, workshop, stored) > 0 &&
                          (stored || PassesConditions(*node->recipe));
        return facts;
    }

    std::uint32_t AvailableCount(const Entry& entry) {
        const auto* node = Resolve(entry);
        if (!node) return 0;
        std::uint32_t stored{};
        const auto count = BuildCount(*node, stored);
        return stored || PassesConditions(*node->recipe) ? count : 0;
    }

    bool StageReplacement(const Entry& entry) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        auto* node = Resolve(entry);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!MenuReady(menu) || NewItemMode() || EditingObject() || !node || !CanShow(*node) || !player || !player->parentCell) return false;
        auto* parent = &Root();
        for (const auto index : entry.path) {
            for (auto& child : parent->children)
                if (child) child->selected = false;
            parent = parent->children[index].get();
            parent->selected = true;
        }
        *RE::Workshop::GetCurrentRow() = node->row;
        ToggleWorkshopEditMode(RE::Workshop::ContextData(player));
        // The toggle makes the ghost in hPlacementItem; Workshop::Update copies it to the current placement data only on
        // its next pass, so SelectedRecipeMatches would still see none here.
        const auto ghost = RE::Workshop::GetPlacementItem()->get();
        return NewItemMode() && SelectedNodeMatches(entry) && ghost && RecipeBase(*ghost) == entry.object;
    }

    bool SelectRecipe(const Entry& entry, bool waive) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        auto* node = Resolve(entry);
        if (!MenuReady(menu) || menu->inEditMode || EditingObject() || !node || !CanShow(*node)) return false;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->parentCell) return false;
        auto* parent = &Root();
        for (const auto index : entry.path) {
            for (auto& child : parent->children)
                if (child) child->selected = false;
            parent = parent->children[index].get();
            parent->selected = true;
        }
        *RE::Workshop::GetCurrentRow() = node->row;
        // In edit mode the placement item is the highlighted world object, which can share the recipe's object.
        if (ModifyMode() || !SelectedRecipeMatches(entry)) RefreshSelectedPlacement(entry.placementSupported, waive);
        menu->UpdateButtonText();
        return true;
    }

    bool SelectedNodeMatches(const Entry& entry) {
        const auto* node = Resolve(entry);
        std::uint32_t column{};
        return node && RE::Workshop::GetSelectedWorkshopMenuNode(*RE::Workshop::GetCurrentRow(), column) == node;
    }

    bool SelectedRecipeMatches(const Entry& entry) {
        const auto placement = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
        return entry.placementSupported && SelectedNodeMatches(entry) && placement && RecipeBase(*placement) == entry.object;
    }

    bool CardMatchesSelection(const Entry& entry) {
        // An unaffordable recipe leaves the engine in edit mode, where the stock card describes the highlighted object.
        const auto placement = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
        return SelectedNodeMatches(entry) && (!placement || RecipeBase(*placement) == entry.object);
    }

    const RE::ActorValueInfo* HappinessBonus() {
        static auto* setting = RE::TESForm::GetFormByID<RE::BGSDefaultObject>(0x249F0A);  // WorkshopBonusHappiness_DO
        return setting ? setting->GetForm<RE::ActorValueInfo>() : nullptr;
    }

    // The stock card reads these through a temporary reference, which falls back to the base object's property sheet.
    Ratings RatingsOf(const Entry& entry) {
        Ratings ratings;
        const auto* sheet = entry.object ? RE::fallout_cast<const RE::BGSPropertySheet*>(entry.object) : nullptr;
        const auto* values = RE::ActorValue::GetSingleton();
        if (!sheet || !sheet->properties || !values) return ratings;
        const auto* happiness = HappinessBonus();
        for (const auto& property : *sheet->properties) {
            const auto* form = property.first;
            const auto value = property.second.f;
            if (!form) continue;
            if (form == values->powerRequired) ratings.powerRequired = value;
            else if (form == values->powerGenerated) ratings.powerGenerated = value;
            else if (form == values->resourceFood) ratings.food = value;
            else if (form == values->resourceWater) ratings.water = value;
            else if (form == values->resourceSafety) ratings.safety = value;
            else if (form == happiness) ratings.happiness = value;
        }
        return ratings;
    }

    // A placed object's own values, as the stock card reads them: scripts set them too (Sim Settlements 2's plots).
    Ratings RatingsOf(const RE::TESObjectREFR& ref) {
        const auto* values = RE::ActorValue::GetSingleton();
        if (!values) return {};
        const auto read = [&](const RE::ActorValueInfo* value) { return value ? ref.GetActorValue(*value) : 0.0F; };
        return {read(values->powerRequired), read(values->powerGenerated), read(values->resourceFood),
                read(values->resourceWater), read(values->resourceSafety), read(HappinessBonus())};
    }

    bool SendingButton() { return sending; }

    bool ModifyMode() { return !NewItemMode() || Wiring(); }

    bool EditingObject() { return Wiring() || (HoldingEditItem() && !NewItemMode()); }

    // The stock UpdateButtons handler (WorkshopMenu::ProcessMessage) puts the workshop in edit mode when the
    // selection is unaffordable, or none of it is stored and its recipe conditions fail; counting either as available
    // would fight it. It checks the conditions in god mode too, so it is kept from a pick GodModeWaivesSelected() names.
    std::uint32_t AvailableSelected() {
        const auto row = *RE::Workshop::GetCurrentRow();
        std::uint32_t column{};
        const auto* node = RE::Workshop::GetSelectedWorkshopMenuNode(row, column);
        if (!node) return 0;
        const bool stored = node->form && StoredCount(node->form);
        return !node->recipe || stored || PassesConditions(*node->recipe) ? Available(row, column) : 0;
    }

    bool GodModeWaivesSelected() {
        std::uint32_t column{};
        const auto* node = RE::Workshop::GetSelectedWorkshopMenuNode(*RE::Workshop::GetCurrentRow(), column);
        return GodMode() && !ModifyMode() && node && node->recipe && !node->recipe->PlayerPassesConditions();
    }

    float Budget() {
        static REL::Relocation<float (*)()> get{ids::Workshop::GetBudgetFraction};
        return get();
    }

    std::optional<Settlement> ReadSettlement(RE::TESObjectREFR* workshop) {
        const auto* values = RE::ActorValue::GetSingleton();
        if (!workshop || !values) return std::nullopt;
        // Read as the Pip-Boy's workshop page does (PipboyWorkshopData::Populate, Workshop::GetPopulation /
        // GetHappiness): population is the base value of WorkshopPopulation_DO, happiness is WorkshopHappiness_DO's
        // value, not the ActorValue singleton's resourceHappiness slot. Beds are a base value too (Workshop::GetBeds): the
        // current one is only the sheltered beds.
        static auto* const population = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x12723E);       // WorkshopRatingPopulation
        static auto* const robots = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x12723F);           // WorkshopRatingPopulationRobots
        static auto* const happinessValue = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x129157);   // WorkshopRatingHappiness
        static auto* const happinessTarget = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x127238);  // WorkshopRatingHappinessTarget
        const auto read = [&](RE::ActorValueInfo* value) { return value ? workshop->GetActorValue(*value) : 0.0F; };
        const float happiness = read(happinessValue);
        return Settlement{population ? workshop->GetBaseActorValue(*population) : 0.0F, read(values->resourceFood), read(values->resourceWater), read(values->powerGenerated),
                          read(values->resourceSafety), values->resourceBed ? workshop->GetBaseActorValue(*values->resourceBed) : 0.0F, happiness,
                          happinessTarget ? read(happinessTarget) : happiness,
                          robots ? workshop->GetBaseActorValue(*robots) : 0.0F};
    }

    // The stock menu calls CheckAndSetItemForPlacement only when a pick's affordability differs from the last one
    // (HandleEvent); calling it on every pick sends every second affordable pick into edit mode.
    void RefreshSelectedPlacement(bool supported, bool waive) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!MenuReady(menu) || menu->inEditMode || EditingObject() || !player || !player->parentCell) return;
        const RE::Workshop::ContextData context(player);
        const bool buildable = AvailableSelected() && Budget() < 1;
        const MaterialsWaived waived(supported && !buildable && waive);
        // Not editing, so edit mode is exactly ModifyMode(). Leaving it creates the selected ghost; entering destroys it.
        switch (PlacementFor(supported && (buildable || waive), ModifyMode())) {
            case PlacementStep::Toggle: ToggleWorkshopEditMode(context); break;
            case PlacementStep::Recreate: {
                static REL::Relocation<void (*)(const RE::Workshop::ContextData&, bool)> create{ids::Workshop::CreateNewReference};
                create(context, false);
                break;
            }
            case PlacementStep::Keep: break;
        }
    }

    EditTarget ReadEditTarget(RE::TESObjectREFR* workshop) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        if (!menu || !menu->OnStack() || (NewItemMode() && !Wiring())) return {};
        const auto ref = EditReference(*menu);
        EditTarget target;
        target.wire = Wiring();
        target.holding = target.wire || HoldingEditItem();
        if (!ref || !Editable(*ref, workshop)) return target;
        target.id = ref->GetFormID();
        target.ref = ref->GetHandle();
        if (const auto* object = RecipeBase(*ref)) {
            target.label = RE::TESFullName::GetFullName(*object);
            target.built = BuiltCount(*object, workshop);
            target.stored = StoredCount(object);
        }
        if (target.settler = AssignmentOf(*ref, workshop); target.settler) {
            // A leveled settler's recipe base is its nameless list.
            if (const char* name = ref->GetDisplayFullName(); name && *name) target.label = name;
            target.built = target.stored = 0;
        } else target.worker = WorkerOf(*ref);
        target.canWire = !target.holding && RE::PowerUtils::ItemIsPowerConnection(ref.get());
        static REL::Relocation<bool (*)(const RE::TESObjectREFR*)> needsRepair{ids::Workshop::ItemNeedsRepair};
        static REL::Relocation<bool (*)(const RE::TESObjectREFR*)> canRepair{ids::Workshop::ItemCanBeRepaired};
        target.canRepair = !target.holding && needsRepair(ref.get()) && canRepair(ref.get());
        return target;
    }

    std::vector<std::pair<std::string, std::uint32_t>> ScrapRewards(const RE::TESObjectREFR& ref) {
        using Rewards = RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>>;
        static REL::Relocation<void (*)(const RE::TESObjectREFR&, Rewards&)> collect{ids::Workshop::CollectScrapRewards};
        Rewards rewards;
        collect(ref, rewards);
        std::vector<std::pair<std::string, std::uint32_t>> rows;
        for (const auto& reward : rewards)
            if (reward.first && reward.second) rows.emplace_back(itemsorter::Stripped(RE::TESFullName::GetFullName(*reward.first)), reward.second);
        return rows;
    }

    bool SetModifyMode(bool modify, bool waive) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!MenuReady(menu) || !player || !player->parentCell) return false;
        if (Wiring()) WorkshopButton(*menu, "Cancel");
        static REL::Relocation<void (*)(RE::WorkshopMenu*)> reset{ids::Workshop::ResetWorkshopInput};
        reset(menu.get());
        if (!modify) {
            // Reset drops the Modify pick (hPlacementItem) without SetSelectedEditItem's un-highlight, and leaving edit
            // mode clears it only when a ghost gets made; otherwise the old outline stays over the Build preview.
            static REL::Relocation<void (*)(bool)> unhighlight{ids::Workshop::VatsDisable};
            unhighlight(true);
            std::uint32_t column{};
            const auto* node = RE::Workshop::GetSelectedWorkshopMenuNode(*RE::Workshop::GetCurrentRow(), column);
            RefreshSelectedPlacement(node && node->recipe, waive);
        }
        menu->UpdateButtonText();
        return modify ? !NewItemMode() && !EditingObject() : !EditingObject();
    }

    bool PerformEdit(Act act, const EditTarget& expected, RE::TESObjectREFR* workshop) {
        const auto menu = menurefs::Get<RE::WorkshopMenu>(RE::WorkshopMenu::MENU_NAME);
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto current = ReadEditTarget(workshop);
        if (!menu || !menu->OnStack() || !player || !player->parentCell || (NewItemMode() && !expected.wire) || current.id != expected.id ||
            current.holding != expected.holding || current.wire != expected.wire)
            return false;
        const RE::Workshop::ContextData context(player);
        if (act == Act::ModifyCancel) {
            if (!expected.holding) return false;
            if (expected.wire) WorkshopButton(*menu, "Cancel");
            else {
                static REL::Relocation<void (*)(const RE::Workshop::ContextData&)> cancel{ids::Workshop::CancelActiveEdit};
                cancel(context);
            }
            menu->UpdateButtonText();
            return true;
        }
        const auto ref = EditReference(*menu);
        if (!expected.id || !ref || ref->GetFormID() != expected.id || !Editable(*ref, workshop)) return false;
        switch (act) {
            case Act::ModifyAccept:
                if (expected.wire) {
                    static REL::Relocation<RE::ObjectRefHandle*> sourceHandle{ids::Workshop::FirstPowerConnection};
                    const auto source = sourceHandle->get();
                    if (!source || source == ref || !Editable(*source, workshop) || !RE::PowerUtils::ItemIsPowerConnection(source.get()) ||
                        !RE::PowerUtils::ItemIsPowerConnection(ref.get()))
                        return false;
                    WorkshopButton(*menu, "YButton");
                } else WorkshopButton(*menu, "Accept");
                break;
            case Act::ModifyWire:
                if (!current.canWire) return false;
                SelectEditItem(ref->GetHandle());
                WorkshopButton(*menu, "YButton");
                break;
            case Act::ModifyRepair: {
                if (!current.canRepair) return false;
                SelectEditItem(ref->GetHandle());
                static REL::Relocation<bool (*)(const RE::Workshop::ContextData&)> repair{ids::Workshop::RequestRepairItem};
                repair(context);
                break;
            }
            case Act::ModifyStore: {
                if (expected.wire) return false;
                if (!expected.holding) SelectEditItem(ref->GetHandle());
                static REL::Relocation<void (*)(const RE::Workshop::ContextData&)> store{ids::Workshop::RequestStorePlacementItem};
                store(context);
                break;
            }
            case Act::ModifyScrap: {
                // Scrapping is immediate. Stock XButton asks in ExamineConfirmMenu, whose accept is this sequence; it then
                // switches the workshop to placing the selected recipe, which Modify must not do.
                if (expected.wire) return false;
                static REL::Relocation<bool (*)(const RE::TESObjectREFR&, bool)> canScrap{ids::Workshop::WorkshopCanScrapRef};
                if (!canScrap(*ref, false)) return false;
                if (expected.holding) {
                    static REL::Relocation<void (*)(const RE::Workshop::ContextData&)> cancel{ids::Workshop::CancelActiveEdit};
                    cancel(context);
                }
                auto scrapped = ref;
                static REL::Relocation<void (*)(const RE::Workshop::ContextData&, RE::NiPointer<RE::TESObjectREFR>&, void*)> scrap{
                    RE::ID::Workshop::ScrapReference};
                scrap(context, scrapped, nullptr);
                RE::BSUIMessageData::SendUIStringMessage(RE::WorkshopMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kUserEvent, "ItemScrapped");
                RE::UIUtils::PlayMenuSound("UIWorkshopModeItemScrapGeneric");
                break;
            }
            default: return false;
        }
        menu->UpdateButtonText();
        return true;
    }

    void ExitWorkshop() {
        // Stock CloseMenu cancels a held object first (HandleEvent). Left to ProcessExitWorkshop, the cancel
        // queues the collision restore after the workshop is off, where nothing drains it, leaving the object walk-through.
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (HoldingEditItem() && player && player->parentCell) {
            static REL::Relocation<void (*)(const RE::Workshop::ContextData&)> cancel{ids::Workshop::CancelActiveEdit};
            cancel(RE::Workshop::ContextData(player));
            static REL::Relocation<void (*)()> restore{ids::Workshop::UpdateItemPositions};
            restore();
        }
        RE::Workshop::RequestExitWorkshop(true);
    }
}
