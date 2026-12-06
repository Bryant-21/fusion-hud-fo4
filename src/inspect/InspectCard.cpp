#include "pch.h"
#include "inspect/Inspect.h"
#include "inspect/GameCursor.h"
#include "inspect/Rename.h"
#include "inspect/Workbenches.h"
#include "messagebox/MessageBoxMenu.h"
#include "inspect/core/Card.h"
#include "core/ItemMark.h"
#include "GameIDs.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "lists/Lists.h"
#include "lists/Parts.h"

#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <mutex>

namespace fusionhud::inspect {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;

        constexpr std::array<const char*, 5> kStockElements{"ItemCardList_mc", "CurrentModsBase_mc", "ItemName_tf",
                                                            "LegendaryItemDescription_tf", "ButtonHintBar_mc"};
        // The workbench keeps its lists; the stats card hugs the left edge (the card clamps its width to twice its centre)
        // and ends at 292 of 1280, clear of the stock list that starts near 308; bottom 611 of 720 like FO4's.
        constexpr float kWorkbenchCardX = 150.0F * 1.5F;
        constexpr float kWorkbenchCardBottom = 611.0F * 1.5F;


        // Reading the stock rows and the providers is only worth it for a while after a cheap key changes, while the
        // stock movie settles.
        std::string g_cheapKey;
        std::string g_signature;
        int g_settleFrames{};
        constexpr int kSettleFrames = 60;
        bool g_active{};
        bool g_suspended{};

        using HintText = InspectHintText;

        // What the overlay draws; written on the main thread, copied by the render thread on change.
        struct View {
            std::uint64_t revision{};
            bool workbench{};
            bool renaming{};
            fusionui::screens::Item item;
            std::vector<HintText> hints;
        };
        std::mutex g_mutex;
        View g_view;
        fusionui::screens::Item g_item;
        std::vector<HintText> g_hints;
        bool g_workbench{};
        bool g_renaming{};

        std::string Translate(std::string_view key) { return fusionframework::translations::Translate(key); }

        double Number(const Value& value, double fallback) {
            if (value.IsNumber()) return value.GetNumber();
            if (value.IsInt()) return value.GetInt();
            if (value.IsUInt()) return value.GetUInt();
            return fallback;
        }

        double Member(const Value& object, const char* name, double fallback) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) ? Number(value, fallback) : fallback;
        }

        std::string Text(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : "";
        }

        bool Flag(const Value& object, const char* name, bool fallback) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() ? value.GetBoolean() : fallback;
        }

        std::string ValueText(const Value& row) {
            Value value;
            if (!row.GetMember("value", &value)) return "";
            if (value.IsString()) return value.GetString();
            const double number = Number(value, std::numeric_limits<double>::quiet_NaN());
            if (std::isnan(number)) return "";
            const double scale = Flag(row, "scaleWithDuration", false) ? Member(row, "duration", 1.0) : 1.0;
            return FormatStockValue(number * scale, static_cast<int>(Member(row, "precision", -1.0)), Flag(row, "showAsPercent", false));
        }

        SourceRow ReadRow(const Value& row) {
            SourceRow source{.text = Text(row, "text"),
                             .id = Text(row, "id"),
                             .value = ValueText(row),
                             .difference = Member(row, "difference", 0.0),
                             .diffRating = static_cast<int>(Member(row, "diffRating", 0.0)),
                             .precision = static_cast<int>(Member(row, "precision", 0.0)),
                             .damageType = static_cast<int>(Member(row, "damageType", -1.0)),
                             .displayType = static_cast<int>(Member(row, "displayType", -1.0)),
                             .fillPct = Member(row, "fillPct", -1.0),
                             .showValue = Flag(row, "showValue", true),
                             .valueText = Text(row, "valueText"),
                             .description = Flag(row, "showAsDescription", false),
                             .duration = Member(row, "duration", 0.0)};
            Value value;
            if (const double original = Member(row, "originalValue", std::numeric_limits<double>::quiet_NaN()); std::isfinite(original))
                source.originalValue = original;
            if (row.GetMember("value", &value) && !value.IsString())
                if (const double number = Number(value, std::numeric_limits<double>::quiet_NaN()); !std::isnan(number)) source.number = number;
            Value components;
            if (row.GetMember("components", &components) && components.IsArray()) {
                for (std::uint32_t i = 0; i < components.GetArraySize(); ++i) {
                    Value part;
                    if (components.GetElement(i, &part) && part.IsObject())
                        source.components.push_back({.text = Text(part, "text"),
                                                     .count = static_cast<int>(Member(part, "count", 1.0)),
                                                     .favorite = static_cast<int>(Member(part, "favorite", 0.0)),
                                                     .taggedForSearch = Flag(part, "taggedForSearch", false)});
                }
            }
            Value box;
            if (row.GetMember("leftBox", &box) && box.IsObject()) {
                source.leftTag = Text(box, "tag");
                source.leftValue = Text(box, "value");
            }
            if (row.GetMember("rightBox", &box) && box.IsObject()) {
                source.rightTag = Text(box, "tag");
                source.rightValue = Text(box, "value");
            }
            return source;
        }

        std::vector<SourceRow> ReadRows(const Value& info) {
            std::vector<SourceRow> rows;
            if (!info.IsArray()) return rows;
            for (std::uint32_t i = 0; i < info.GetArraySize(); ++i) {
                Value row;
                if (info.GetElement(i, &row) && row.IsObject()) rows.push_back(ReadRow(row));
            }
            return rows;
        }

        Value CardInfo(const Value& menuObj) {
            Value card, info;
            if (menuObj.GetMember("ItemCardList_mc", &card) && card.IsObject()) card.GetMember("InfoObj", &info);
            return info;
        }

        std::vector<std::string> ReadMods(const Value& menuObj) {
            std::vector<std::string> mods;
            Value list, entries;
            if (!menuObj.GetMember("CurrentModsListObject", &list) || !list.IsObject() || !list.GetMember("entryList", &entries) ||
                !entries.IsArray())
                return mods;
            for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                Value entry;
                if (entries.GetElement(i, &entry) && entry.IsObject()) mods.push_back(Text(entry, "text"));
            }
            return mods;
        }

        std::vector<std::string> KeywordNames(const RE::BGSKeywordForm* form) {
            std::vector<std::string> names;
            for (std::uint32_t i = 0; form && i < form->numKeywords; ++i) {
                const auto* keyword = form->keywords[i];
                const char* name = keyword ? keyword->formEditorID.c_str() : nullptr;
                if (name && *name) names.emplace_back(name);
            }
            return names;
        }

        // Instance data carries the attached mods' changes; items without it use the base form's.
        const RE::TBO_InstanceData* InstanceData(const RE::TESBoundObject& object, const RE::ExtraDataList* list) {
            if (const auto* modified = list ? list->GetByType<RE::ExtraInstanceData>() : nullptr; modified && modified->data)
                return modified->data.get();
            return object.GetBaseInstanceData();
        }

        WeaponStats StatsOf(const RE::TESObjectWEAP::InstanceData& stats) {
            return {.apCost = stats.attackActionPointCost,
                    .capacity = stats.ammoCapacity,
                    .automatic = stats.flags.all(RE::WEAPON_FLAGS::kAutomatic),
                    .usesAmmo = stats.ammo != nullptr,
                    .holdToCharge = stats.flags.all(RE::WEAPON_FLAGS::kHoldInputToPower),
                    .fullPowerSeconds = stats.fullPowerSeconds,
                    .chargeBonus = stats.minPowerPerShot};
        }

        // ExamineMenu::UpdateItemCard builds both sides of its comparison this way.
        std::optional<WeaponStats> ModdedStats(RE::TESObjectWEAP& weapon, const RE::BGSObjectInstanceExtra* mods) {
            RE::BSTSmartPointer<RE::TBO_InstanceData> data;
            if (mods) mods->CreateBaseInstanceData(weapon, data);
            if (!data) return std::nullopt;
            return StatsOf(*static_cast<const RE::TESObjectWEAP::InstanceData*>(data.get()));
        }

        void ReadFacts(RE::TESBoundObject& object, const RE::ExtraDataList* list, CardInput& input) {
            const auto* data = InstanceData(object, list);
            input.kind = ItemKind::kOther;
            if (auto* weapon = object.As<RE::TESObjectWEAP>()) {
                const auto* stats = data ? static_cast<const RE::TESObjectWEAP::InstanceData*>(data) : &weapon->weaponData;
                input.kind = ItemKind::kWeapon;
                input.weapon = StatsOf(*stats);
                input.keywords = KeywordNames(stats->keywords);
            } else if (auto* armor = object.As<RE::TESObjectARMO>()) {
                const auto* stats = data ? static_cast<const RE::TESObjectARMO::InstanceData*>(data) : &armor->armorData;
                input.keywords = KeywordNames(stats->keywords);
                const bool power = std::ranges::find(input.keywords, "ArmorTypePower") != input.keywords.end();
                input.kind = power ? ItemKind::kPowerArmor : ItemKind::kArmor;
            }
        }

        // At the workbench `weapon` is the previewed mod set and `compareWeapon` the item as it was.
        void ReadFacts(RE::ExamineMenu& menu, RE::TESBoundObject& object, CardInput& input) {
            ReadFacts(object, menu.GetItemExtraDataList(), input);
            auto* weapon = object.As<RE::TESObjectWEAP>();
            // GetItemExtraDataList is the inventory stack, not the preview the engine's rows describe.
            if (!weapon || menu.inspectMode) return;
            if (auto preview = ModdedStats(*weapon, menu.GetObjectInstanceExtra())) input.weapon = preview;
            input.compareWeapon = ModdedStats(*weapon, menu.GetInitialObjectInstanceExtra());
        }

        std::optional<WeaponStats> EquippedWeapon() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return std::nullopt;
            RE::BGSObjectInstance equipped{nullptr, nullptr};
            player->GetEquippedItem(&equipped, RE::BGSEquipIndex{0});
            auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon) return std::nullopt;
            return StatsOf(equipped.instanceData ? *static_cast<const RE::TESObjectWEAP::InstanceData*>(equipped.instanceData.get())
                                                 : weapon->weaponData);
        }

        // Changes whenever the workbench previews another mod set; the engine's rows need not change with it.
        std::string PreviewKey(RE::ExamineMenu& menu) {
            std::string key;
            auto* mods = menu.inspectMode ? nullptr : menu.GetObjectInstanceExtra();
            if (mods && mods->values)
                for (const auto& attached : mods->GetIndexData()) key += std::format("{:08X}{},", attached.objectID, attached.disabled);
            return key;
        }

        FUSIONHUD_InspectSubject Subject(RE::ExamineMenu& menu) {
            return {sizeof(FUSIONHUD_InspectSubject), &menu, menu.GetCurrentObj(), menu.GetItemExtraDataList(), !menu.inspectMode};
        }

        // AP cost and charge rows compare through the engine's own thresholds; AP cost and charge time reverse the
        // arguments because lower is better.
        void RateDerivedRows(Card& card) {
            for (auto& row : card.rows) {
                if (!row.originalValue || (row.label != kApCost && row.label != kChargeTime && row.label != kChargeBonus)) continue;
                using Compare = int (*)(float, float);
                static REL::Relocation<Compare> compare{ids::PipboyInventoryUtils::GetComparisonDiff};
                const float original = static_cast<float>(*row.originalValue);
                const float current = static_cast<float>(*row.originalValue + row.difference);
                row.diffRating = row.label == kChargeBonus ? compare(current, original) : compare(original, current);
            }
        }

        void SetStockVisible(RE::ExamineMenu& menu, bool visible) {
            for (const auto* name : kStockElements) {
                if (!visible && !menu.inspectMode && std::string_view{name} != "ItemCardList_mc") continue;
                Value element;
                if (menu.menuObj.GetMember(name, &element) && element.IsDisplayObject()) element.SetMember("visible", Value{visible});
            }
        }

        template <class F>
        void ForEachChild(Value& clip, F&& visit) {
            Value count;
            if (!clip.IsDisplayObject() || !clip.GetMember("numChildren", &count) || !count.IsNumber()) return;
            for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(count.GetNumber()); ++i) {
                Value child;
                const Value index{i};
                if (clip.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) visit(child);
            }
        }

        // ExamineMenu keeps its hint data private; its own ButtonHintBar_mc, or ButtonBarMenu's when the bar is redirected
        // there, draws one BSButtonHint per hint with public getters. Visit each one the bar shows.
        template <class F>
        void ForEachStockHint(F&& visit) {
            const auto visitBar = [&](Value hints) {
                bool any{};
                ForEachChild(hints, [&](Value& inner) {
                    ForEachChild(inner, [&](Value& hint) {
                        if (const auto label = Text(hint, "ButtonText"); !label.empty() && Flag(hint, "ButtonVisible", false)) {
                            any = true;
                            visit(hint, label);
                        }
                    });
                });
                return any;
            };
            Value own, holder, redirected;
            if (const auto examine = menurefs::Get<RE::ExamineMenu>();
                examine && examine->menuObj.IsObject() && examine->menuObj.GetMember("ButtonHintBar_mc", &own) && visitBar(own))
                return;
            const auto bar = menurefs::Get("ButtonBarMenu");
            if (bar && bar->menuObj.IsObject() && bar->menuObj.GetMember("ButtonBarHolder_mc", &holder) && holder.IsDisplayObject() &&
                holder.GetMember("ButtonHintBar_mc", &redirected))
                visitBar(redirected);
        }

        void ToggleLock() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::ExamineMenu>() : nullptr;
            if (const auto stack = menu && player ? itemlocks::ExamineStack(*menu) : std::nullopt)
                itemlocks::ToggleStack(*player, stack->object, stack->stackIndex);
        }

        bool g_benchLock{};
        void BenchLockHint(const RE::ExamineMenu* menu) {
            auto* examine = const_cast<RE::ExamineMenu*>(menu);
            const auto stack = examine && !examine->inspectMode && itemlocks::Installed() ? itemlocks::ExamineStack(*examine) : std::nullopt;
            if (!stack) {
                if (std::exchange(g_benchLock, false)) buttonbar::SetExtraHints({}, nullptr);
                return;
            }
            g_benchLock = true;
            const auto label = itemlocks::Locked(stack->object, stack->extra) ? lists::Text("$FusionHUD_Unlock", "Unlock") : lists::Text("$FusionHUD_Lock", "Lock");
            buttonbar::SetExtraHints({{"L", label, FUSIONUI_PAD_RS, true, 0}},
                                     [](int) { F4SE::GetTaskInterface()->AddUITask([] { ToggleLock(); }); });
        }

        std::vector<HintText> ReadHints(const RE::ExamineMenu& menu, const std::vector<pull::InspectHint>& extra) {
            std::vector<HintText> added;
            for (const auto& hint : extra)
                added.push_back({PadButton(hint.gamepad), hint.key, HintLabel(hint.label, Translate), hint.enabled, hint.provider, hint.id});
            std::vector<StockInspectHint> stock;
            ForEachStockHint([&](Value& hint, const std::string& label) {
                // ControllerButton is the pad glyph's font letter while a pad is in use; the keyboard's key ("W" is not D-pad Up) otherwise.
                const auto pcKey = Text(hint, "PCKey");
                stock.push_back({label, std::string(BareKey(pcKey)),
                                 hintbar::Pad({.text = label, .pcKey = pcKey, .controller = Text(hint, "ControllerButton")}),
                                 !Flag(hint, "ButtonDisabled", false)});
            });
            if (stock.empty()) stock = DefaultInspectHints(menu.inspectingSingleItem, menu.inspectingFeaturedItem);
            return MergeInspectHints(stock, added, Translate);
        }

        void PressStockHint(const std::string& label) {
            ForEachStockHint([&](Value& hint, const std::string& text) {
                if (text != label) return;
                const Value event;
                hint.Invoke("onTextClick", nullptr, &event, 1);
            });
        }

        void Publish() {
            std::lock_guard lock(g_mutex);
            g_view.workbench = g_workbench;
            g_view.renaming = g_renaming;
            g_view.item = g_item;
            g_view.hints = g_hints;
            ++g_view.revision;
        }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                {
                    std::lock_guard lock(g_mutex);
                    if (g_view.revision != local_.revision) local_ = g_view;
                }
                if (local_.revision == 0) return cursor::Draw(frame);
                std::vector<fusionui::screens::Hint> hints;
                hints.reserve(local_.hints.size());
                for (const auto& hint : local_.hints) hints.push_back({hint.pad, hint.key.c_str(), hint.label.c_str(), hint.enabled});
                fusionui::fo4::BeginMenu("##fusionhud-inspect-card", 0.0F, fusionui::fo4::kFo76Stage);
                int clicked = -1;
                // The Fallout 76 style's bench (WorkbenchList.cpp) has its own ITEM STATS place.
                if (local_.workbench && style::Family() == fusionui::modern::theme::Family::Fallout76)
                    fusionui::screens::ItemCard(local_.item, 457.2F, 929.8F, fusionui::screens::CardLook::Inspect);
                else if (local_.workbench) fusionui::screens::ItemCard(local_.item, kWorkbenchCardX, kWorkbenchCardBottom);
                else if (local_.renaming) {
                    // The stock rename types into ItemName_tf; the card's own title steps aside meanwhile.
                    auto item = local_.item;
                    item.name.clear();
                    clicked = fusionui::screens::InspectCard(item, hints);
                } else clicked = fusionui::screens::InspectCard(local_.item, hints);
                fusionui::fo4::EndMenu();
                cursor::Draw(frame);
                if (clicked < 0 || clicked >= static_cast<int>(local_.hints.size())) return;
                const auto& hint = local_.hints[clicked];
                if (!hint.enabled || hint.id.empty()) return;
                F4SE::GetTaskInterface()->AddUITask([provider = hint.provider, id = hint.id] {
                    if (provider.empty()) PressStockHint(id);
                    else if (provider != "FusionHUD") pull::PressInspectHint(provider, id);
                    else if (id == "rename") rename::Start();
                    else ToggleLock();
                });
            }

        private:
            View local_;
        };
        Overlay g_overlay;

        void Hide(RE::ExamineMenu* menu) {
            BenchLockHint(nullptr);
            if (!std::exchange(g_active, false)) return;
            fusionui::Close(g_overlay);
            buttonbar::OwnHints(RE::ExamineMenu::MENU_NAME, false);
            cursor::Cover(cursor::kCard, false);
            g_signature.clear();
            g_cheapKey.clear();
            if (menu && menu->menuObj.IsObject()) {
                SetStockVisible(*menu, true);
                menu->menuObj.Invoke("RepositionCurrentModsList");
            }
        }

        // The card re-reads its item when it comes back (a provider's repair changes condition).
        void Suspend() {
            BenchLockHint(nullptr);
            fusionui::Close(g_overlay);
            buttonbar::OwnHints(RE::ExamineMenu::MENU_NAME, false);
            cursor::Cover(cursor::kCard, false);
            g_suspended = true;
        }

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() ||
                   (menurefs::IsOpen<RE::MessageBoxMenu>() && !messagebox::Showing()) ||
                   (menurefs::IsOpen<RE::ExamineConfirmMenu>() && !messagebox::ExamineConfirmShowing());
        }

        // At the weapon / armor bench only weapons and armor get the native stats card (its list also holds junk to
        // scrap); the other benches' items are all theirs: power armor, the robot, recipes.
        bool CardItem(const RE::ExamineMenu& menu, const RE::TESBoundObject* object) {
            if (!object) return false;
            if (menu.inspectMode || !workbenches::IsExamineMenu(menu)) return true;
            return object->GetFormType() == RE::ENUM_FORM_ID::kWEAP || object->GetFormType() == RE::ENUM_FORM_ID::kARMO;
        }

        void Refresh(RE::ExamineMenu& menu) {
            if (!RE::UI::GetSingleton() || !Enabled() || !menu.menuObj.IsObject() || !menu.itemList.IsObject()) {
                Hide(&menu);
                return;
            }
            auto* object = menu.GetCurrentObj();
            if (!CardItem(menu, object)) {
                Hide(&menu);
                return;
            }
            g_active = true;
            bool changed = std::exchange(g_workbench, !menu.inspectMode) != !menu.inspectMode;

            const auto subject = Subject(menu);
            const auto frame = pull::InspectFrameOf(subject);
            const bool blocked = Blocked() || frame.hide;
            if (!blocked && std::exchange(g_suspended, false)) g_cheapKey.clear();
            Value nameField;
            menu.menuObj.GetMember("ItemName_tf", &nameField);
            const auto title = Text(nameField, "text");
            const auto* device = RE::BSInputDeviceManager::GetSingleton();
            const auto previewKey = PreviewKey(menu);
            const auto info = CardInfo(menu.menuObj);
            const auto cheapKey = std::format("{}:{}:{}:{}:{}:{}:{}:{}", static_cast<const void*>(object), menu.modStack, previewKey,
                                              menu.inspectMode, static_cast<int>(*menu.inspectModeState),
                                              device && device->IsGamepadConnected(), info.IsArray() ? info.GetArraySize() : 0u, title);
            if (cheapKey != g_cheapKey || g_signature.empty()) {
                g_cheapKey = cheapKey;
                g_settleFrames = kSettleFrames;
            }
            if (g_settleFrames > 0) {
                --g_settleFrames;
                auto rows = ReadRows(info);
                auto mods = ReadMods(menu.menuObj);
                auto extra = pull::InspectItemOf(subject);
                const bool deltas = !menu.inspectMode && AdvancedModDescriptions();
                auto signature = std::format("{:016x}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}", SourceSignature(title, rows, mods), previewKey,
                                             menu.inspectMode, static_cast<int>(*menu.inspectModeState), extra.stars,
                                             extra.condition.value_or(-1.0F), extra.setItem, extra.setActive, extra.chargeScale,
                                             extra.effects.size(), extra.unique, deltas);
                for (const auto& effect : extra.effects) signature += std::format("\n{}\t{}\t{}", effect.stars, effect.name, effect.text);
                if (signature != g_signature) {
                    g_signature = std::move(signature);
                    const auto label = pull::LabelOf(title);
                    CardInput input{.title = label.text, .rows = std::move(rows), .modNames = std::move(mods)};
                    ReadFacts(menu, *object, input);
                    input.stars = itemmark::Merge(label.stars, false, extra.stars, false).stars;
                    for (auto& effect : extra.effects) input.effects.push_back({std::move(effect.name), std::move(effect.text), effect.stars});
                    if (extra.condition) input.condition = *extra.condition;
                    input.setItem = extra.setItem;
                    input.setActive = extra.setActive;
                    for (auto* weapon : {&input.weapon, &input.compareWeapon})
                        if (*weapon) (*weapon)->chargeBonus *= extra.chargeScale;
                    auto card = BuildCard(input);
                    RateDerivedRows(card);
                    fusionui::screens::Item item;
                    item.name = label.text;
                    item.unique = label.unique || extra.unique;
                    ApplyCard(item, card, Translate, deltas);
                    g_item = std::move(item);
                    changed = true;
                }
            }
            if (std::exchange(g_renaming, menu.textEntry) != menu.textEntry) changed = true;
            auto extraHints = frame.hints;
            if (const auto stack = menu.inspectMode && itemlocks::Installed() ? itemlocks::ExamineStack(menu) : std::nullopt)
                extraHints.push_back({.provider = "FusionHUD", .id = "lock", .key = "L", .gamepad = "Xenon_R3",
                                      .label = itemlocks::Locked(stack->object, stack->extra) ? lists::Text("$FusionHUD_Unlock", "Unlock")
                                                                                              : lists::Text("$FusionHUD_Lock", "Lock"),
                                      .enabled = true});
            if (rename::CanRename(menu))
                extraHints.push_back({.provider = "FusionHUD", .id = "rename", .key = "V", .gamepad = "Xenon_Y",
                                      .label = lists::Text("$RENAME", "Rename"), .enabled = true});
            BenchLockHint(blocked ? nullptr : &menu);
            auto hints = menu.inspectMode ? ReadHints(menu, extraHints) : std::vector<HintText>{};
            if (hints != g_hints) {
                g_hints = std::move(hints);
                changed = true;
            }
            // Stock AS re-shows these on every refresh; hiding after the original advance wins the frame.
            SetStockVisible(menu, false);
            Value field;
            if (menu.textEntry && menu.menuObj.GetMember("ItemName_tf", &field) && field.IsDisplayObject())
                field.SetMember("visible", Value{true});
            if (changed) Publish();
            if (blocked) {
                Suspend();
                return;
            }
            if (!fusionui::IsOpen(g_overlay) && !fusionui::Open(g_overlay)) {
                spdlog::warn("inspect card: FusionUI overlay unavailable; using the stock Inspect screen");
                Hide(&menu);
                return;
            }
            buttonbar::OwnHints(RE::ExamineMenu::MENU_NAME, menu.inspectMode);
            cursor::Cover(cursor::kCard, true);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && workbenches::IsWorkbench(event.menuName)) {
                    buttonbar::OwnHints(RE::ExamineMenu::MENU_NAME, false);
                    BenchLockHint(nullptr);
                    cursor::Cover(cursor::kCard, false);
                    g_active = false;
                    g_suspended = false;
                    g_signature.clear();
                    g_cheapKey.clear();
                    fusionui::Close(g_overlay);
                }
                // The overlay draws above every menu; the pause menu and console would sit under it.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) Suspend();
                return RE::BSEventNotifyControl::kContinue;
            }
        };

    }

    fusionui::screens::Item StackCard(const Value& cardInfo, const FUSIONHUD_InspectSubject& subject, std::string_view title, int count) {
        auto* object = static_cast<RE::TESBoundObject*>(const_cast<void*>(subject.object));
        const auto extra = pull::InspectItemOf(subject);
        const auto label = pull::LabelOf(std::string(title));
        CardInput input{.title = label.text, .rows = ReadRows(cardInfo), .count = std::max(count, 1)};
        if (object) ReadFacts(*object, static_cast<const RE::ExtraDataList*>(subject.extra), input);
        if (input.weapon) input.compareWeapon = EquippedWeapon();
        input.stars = itemmark::Merge(label.stars, false, extra.stars, false).stars;
        for (const auto& effect : extra.effects) input.effects.push_back({effect.name, effect.text, effect.stars});
        if (extra.condition) input.condition = *extra.condition;
        input.setItem = extra.setItem;
        input.setActive = extra.setActive;
        for (auto* weapon : {&input.weapon, &input.compareWeapon})
            if (*weapon) (*weapon)->chargeBonus *= extra.chargeScale;
        auto card = BuildCard(input);
        RateDerivedRows(card);
        fusionui::screens::Item item;
        item.name = label.text;
        item.unique = label.unique || extra.unique;
        ApplyCard(item, card, [](std::string_view key) { return fusionframework::translations::Translate(key); });
        return item;
    }

    bool Enabled() {
        static std::atomic_bool value{true};
        static std::atomic<std::int64_t> next{};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        if (now >= next) {
            value = settings::Effective()->GetBool("InspectCard", "bEnabled", true);
            next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)).count();
        }
        return value;
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || !F4SE::GetTaskInterface()) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDInspectCard", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        workbenches::HookAdvance<Refresh>();
        spdlog::info("inspect card: hooked to every workbench ([InspectCard] bEnabled)");
    }
}
