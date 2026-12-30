#include "pch.h"
#include "repair/Repair.h"
#include "inspect/BenchMode.h"
#include "lists/Typing.h"
#include "fusionui/screens/ConditionCards.h"
#include "inspect/Inspect.h"
#include "inspect/RequirementStats.h"
#include "inspect/GameCursor.h"
#include "inspect/Rename.h"
#include "inspect/Workbenches.h"
#include "legends/Skills.h"
#include "messagebox/MessageBoxMenu.h"
#include "inspect/core/Card.h"
#include "core/ItemMark.h"
#include "core/StockNotices.h"
#include "GameIDs.h"
#include "fusionframework/SurvivalFood.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/HintKeys.h"
#include "hud/InputHandlers.h"
#include "hud/Keybinds.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lockterm/Stock.h"
#include "pipboy/core/HotkeyPads.h"

#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <mutex>

namespace fusionhud::inspect {
    namespace {
        using namespace std::string_view_literals;
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;

        constexpr std::array<const char*, 5> kStockElements{"ItemCardList_mc", "CurrentModsBase_mc", "ItemName_tf",
                                                            "LegendaryItemDescription_tf", "ButtonHintBar_mc"};
        // The workbench keeps its lists; the stats card hugs the left edge (the card clamps its width to twice its centre)
        // and ends at 292 of 1280, clear of the stock list that starts near 308.
        constexpr float kWorkbenchCardX = 150.0F * 1.5F;
        // Its last row level with the stock list's sixth: rows 28 apart from 450.6, and the card's 12 margin.
        constexpr float kWorkbenchCardBottom = (450.6F + 28.0F * 6 + 12.0F) * 1.5F;

        // Reading the stock rows and the providers is only worth it for a while after a cheap key changes, while the
        // stock movie settles.
        std::string g_cheapKey;
        std::string g_signature;
        int g_settleFrames{};
        std::chrono::steady_clock::time_point g_nextCardCheck{};
        constexpr int kSettleFrames = 60;
        bool g_active{};
        bool g_suspended{};

        using HintText = InspectHintText;

        // What the overlay draws; written on the main thread, copied by the render thread on change.
        struct View {
            std::uint64_t revision{};
            bool workbench{};
            bool renaming{};
            float threshold{};
            fusionui::screens::Item item;
            std::vector<HintText> hints;
        };
        std::mutex g_mutex;
        View g_view;
        fusionui::screens::Item g_item;
        float g_threshold{};
        std::vector<HintText> g_hints;
        bool g_workbench{};
        bool g_renaming{};
        // Where the style framed the featured Vault Boy, in display pixels, and the display it was laid out on.
        std::optional<std::array<float, 6>> g_vaultBoyBox;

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
            // Native Equipment Condition's card script draws these beside its CND.
            if (const double rate = Member(row, "necWearRate", -1.0); rate >= 0.0) source.value += std::format(" (x{:.1f})", rate);
            if (Flag(row, "necFridge", false)) source.icon = "damage.cold";
            return source;
        }

        std::vector<SourceRow> ReadRows(const Value& info) {
            std::vector<SourceRow> rows;
            if (!info.IsArray()) return rows;
            for (std::uint32_t i = 0; i < info.GetArraySize(); ++i) {
                Value row;
                if (info.GetElement(i, &row) && row.IsObject()) rows.push_back(ReadRow(row));
            }
            KeepLastDescription(rows);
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
                if (!entries.GetElement(i, &entry) || !entry.IsObject()) continue;
                auto name = Text(entry, "text");
                if (name == "$None") name = lists::Text("$FusionHUD_OptNone", "None");
                mods.push_back(std::move(name));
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

        // Damage over time from an enchantment; FO4's own damage rows leave out effects hidden from the UI and every duration.
        void AddOverTime(const RE::EnchantmentItem* enchantment, std::vector<DamageOverTime>& out) {
            const auto* values = RE::ActorValue::GetSingleton();
            if (!enchantment || !values) return;
            const std::pair<const RE::ActorValueInfo*, int> types[]{{values->damageResistance, 1}, {values->poisonResistance, 2}, {values->fireResistance, 3},
                                                                    {values->energyResistance, 4}, {values->frostResistance, 5}, {values->radExposureResistance, 6}};
            for (const auto* effect : enchantment->listOfEffects) {
                const auto* setting = effect ? effect->effectSetting : nullptr;
                if (!setting || effect->data.duration < 1 || effect->data.magnitude <= 0 ||
                    !setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kDetrimental) ||
                    (setting->data.primaryAV != values->health && setting->data.archetype.get() != RE::EffectArchetypes::ArchetypeID::kDamage))
                    continue;
                const auto* resisted = setting->data.resistVariable;
                const auto type = std::ranges::find(types, resisted, &std::pair<const RE::ActorValueInfo*, int>::first);
                out.push_back({.damageType = resisted && type != std::end(types) ? type->second : kBleedDamageType, .perSecond = effect->data.magnitude,
                               .seconds = effect->data.duration});
            }
        }

        std::vector<DamageOverTime> OverTime(const RE::TESObjectWEAP& weapon, const RE::TESObjectWEAP::InstanceData& stats) {
            std::vector<DamageOverTime> out;
            AddOverTime(weapon.formEnchanting, out);
            if (stats.enchantments)
                for (const auto* enchantment : *stats.enchantments) AddOverTime(enchantment, out);
            const auto* projectile = stats.rangedData ? stats.rangedData->overrideProjectile : nullptr;
            if (const auto* explosion = projectile ? projectile->data.explosionType : nullptr) AddOverTime(explosion->formEnchanting, out);
            return out;
        }

        WeaponStats StatsOf(const RE::TESObjectWEAP& weapon, const RE::TESObjectWEAP::InstanceData& stats) {
            return {.apCost = stats.attackActionPointCost,
                    .capacity = stats.ammoCapacity,
                    .automatic = stats.flags.all(RE::WEAPON_FLAGS::kAutomatic),
                    .usesAmmo = stats.ammo != nullptr,
                    .holdToCharge = stats.flags.all(RE::WEAPON_FLAGS::kHoldInputToPower),
                    .fullPowerSeconds = stats.fullPowerSeconds,
                    .chargeBonus = stats.minPowerPerShot,
                    .projectiles = stats.rangedData && stats.ammo ? std::max<int>(stats.rangedData->numProjectiles, 1) : 1,
                    .overTime = OverTime(weapon, stats)};
        }

        // ExamineMenu::UpdateItemCard builds both sides of its comparison this way.
        std::optional<WeaponStats> ModdedStats(RE::TESObjectWEAP& weapon, const RE::BGSObjectInstanceExtra* mods) {
            RE::BSTSmartPointer<RE::TBO_InstanceData> data;
            if (mods) mods->CreateBaseInstanceData(weapon, data);
            if (!data) return std::nullopt;
            return StatsOf(weapon, *static_cast<const RE::TESObjectWEAP::InstanceData*>(data.get()));
        }

        // A perk does the work of some effects ("+2% XP gain for 2 hours."), whose own number is zero: their text says it better.
        void DescribeZeroEffects(const RE::AlchemyItem& aid, std::vector<SourceRow>& rows) {
            if (std::erase_if(rows, [](const SourceRow& row) { return row.duration > 0 && row.number == 0.0; }) == 0) return;
            for (const auto* effect : aid.listOfEffects) {
                const auto* setting = effect ? effect->effectSetting : nullptr;
                if (!setting || effect->data.magnitude != 0 || setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
                const std::string text{setting->magicItemDescription.c_str()};
                if (text.empty() || text.find_first_of("$%<") == 0 || std::ranges::contains(rows, text, &SourceRow::text)) continue;
                rows.push_back({.text = text, .description = true});
            }
        }

        std::string Describe(RE::TESDescription& about, const RE::TESForm* form) {
            RE::BSString text;
            about.GetDescription(text, form);
            std::string out{text.c_str() ? text.c_str() : ""};
            std::erase(out, '\t');
            const auto first = out.find_first_not_of(" \r\n"), last = out.find_last_not_of(" \r\n");
            return first == std::string::npos ? std::string{} : out.substr(first, last - first + 1);
        }

        // ExamineMenu's FeaturedItemVaultboy_mc (a VaultBoyImageLoader) while it plays: its brackets give way to the
        // style's frame, which the card draws at kInspectVaultBoyBox, and the movie moves into it.
        bool FeaturedVaultBoy(RE::ExamineMenu& menu) {
            Value clip, image, parent, transform, matrix, alignment;
            if (!menu.inspectMode || !menu.menuObj.GetMember("FeaturedItemVaultboy_mc", &clip) || !clip.IsDisplayObject() ||
                !Flag(clip, "visible", false) || Member(clip, "alpha", 0.0) <= 0 || !clip.GetMember("VaultBoyImageInternal_mc", &image) ||
                Member(image, "numChildren", 0.0) <= 0)
                return false;
            if (Flag(clip, "bShowBrackets", false)) clip.SetMember("bShowBrackets", Value{false});
            std::optional<std::array<float, 6>> box;
            {
                std::lock_guard lock(g_mutex);
                box = g_vaultBoyBox;
            }
            if (!box || !menu.uiMovie || !clip.GetMember("parent", &parent) || !parent.GetMember("transform", &transform) ||
                !transform.GetMember("concatenatedMatrix", &matrix) || !matrix.IsObject())
                return true;
            const auto visible = menu.uiMovie->GetVisibleFrameRect();
            const bool centered = clip.GetMember("ClipAlignment", &alignment) && alignment.IsString() && std::string_view{alignment.GetString()} == "Center";
            // A little inside the frame.
            const float inset = ((*box)[2] - (*box)[0]) * 0.06F;
            const auto place = notices::PlaceVaultBoy({(*box)[0] + inset, (*box)[1] + inset, (*box)[2] - inset, (*box)[3] - inset},
                                                      {visible.x1, visible.y1, visible.x2, visible.y2}, (*box)[4], (*box)[5],
                                                      {Member(matrix, "a", 0.0), Member(matrix, "d", 0.0), Member(matrix, "tx", 0.0), Member(matrix, "ty", 0.0)},
                                                      Member(clip, "maxClipHeight", 0.0),
                                                      Member(clip, "questAnimStageWidth", 550.0) / Member(clip, "questAnimStageHeight", 400.0), centered);
            if (!place) return true;
            clip.SetMember("x", Value{place->x});
            clip.SetMember("y", Value{place->y});
            clip.SetMember("scaleX", Value{place->scaleX});
            clip.SetMember("scaleY", Value{place->scaleY});
            return true;
        }

        // Survival's food and water come from a script, so FO4's card has no rows for them.
        void AddSustenance(const RE::AlchemyItem& aid, std::vector<SourceRow>& rows) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->GetDifficultyLevel() < RE::DifficultyLevel::kSurvival) return;
            const auto any = [&](std::initializer_list<RE::TESFormID> ids) {
                return std::ranges::any_of(ids, [&](RE::TESFormID id) {
                    const auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(id);
                    return keyword && aid.HasKeyword(keyword);
                });
            };
            const auto stage = [&](RE::TESFormID id) {
                const auto* value = RE::TESForm::GetFormByID<RE::ActorValueInfo>(id);
                return value ? static_cast<int>(player->GetActorValue(*value)) : 0;
            };
            const int converted = fusionframework::survivalfood::Value(aid.GetFormID());
            const auto change = SustenanceOf({.price = converted >= 0 ? converted : static_cast<int>(std::max(lists::FormStats(aid, nullptr).value, 0.0)),
                                              .food = any({0x055ECC}),
                                              .hungers = any({0x249F7A}),
                                              .quenches = any({0x055ECB, 0x000884}),
                                              .parches = any({0x10C416, 0x0F4AE7, 0x0F4AEB, 0x000883}),
                                              .cola = any({0x249F30}),
                                              .hungerStage = stage(0x000855),
                                              .thirstStage = stage(0x000868)});
            for (const auto& [label, amount] : {std::pair{kFood, change.food}, std::pair{kWater, change.water}})
                if (amount) rows.push_back({.text = std::string(label), .value = std::format("{:+}", amount)});
        }

        void ReadFacts(RE::TESBoundObject& object, const RE::ExtraDataList* list, CardInput& input) {
            const auto* data = InstanceData(object, list);
            input.kind = ItemKind::kOther;
            if (auto* weapon = object.As<RE::TESObjectWEAP>()) {
                const auto* stats = data ? static_cast<const RE::TESObjectWEAP::InstanceData*>(data) : &weapon->weaponData;
                input.kind = ItemKind::kWeapon;
                input.weapon = StatsOf(*weapon, *stats);
                input.keywords = KeywordNames(stats->keywords);
            } else if (auto* armor = object.As<RE::TESObjectARMO>()) {
                const auto* stats = data ? static_cast<const RE::TESObjectARMO::InstanceData*>(data) : &armor->armorData;
                input.keywords = KeywordNames(stats->keywords);
                const bool power = std::ranges::find(input.keywords, "ArmorTypePower") != input.keywords.end();
                input.kind = power ? ItemKind::kPowerArmor : ItemKind::kArmor;
            } else if (const auto* aid = object.As<RE::AlchemyItem>()) {
                DescribeZeroEffects(*aid, input.rows);
                AddSustenance(*aid, input.rows);
            }
        }

        // At the workbench `weapon` is the previewed mod set and `compareWeapon` the item as it was.
        void ReadFacts(RE::ExamineMenu& menu, RE::TESBoundObject& object, CardInput& input, const RE::TBO_InstanceData* preview) {
            ReadFacts(object, menu.GetItemExtraDataList(), input);
            auto* weapon = object.As<RE::TESObjectWEAP>();
            // GetItemExtraDataList is the inventory stack, not the preview the engine's rows describe.
            if (!weapon || menu.inspectMode || workbenches::IsRecipeBench(menu)) return;
            if (preview) input.weapon = StatsOf(*weapon, *static_cast<const RE::TESObjectWEAP::InstanceData*>(preview));
            input.compareWeapon = ModdedStats(*weapon, menu.GetInitialObjectInstanceExtra());
        }

        std::optional<WeaponStats> EquippedWeapon() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return std::nullopt;
            RE::BGSObjectInstance equipped{nullptr, nullptr};
            player->GetEquippedItem(&equipped, RE::BGSEquipIndex{0});
            auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon) return std::nullopt;
            return StatsOf(*weapon, equipped.instanceData ? *static_cast<const RE::TESObjectWEAP::InstanceData*>(equipped.instanceData.get())
                                                 : weapon->weaponData);
        }

        std::vector<std::pair<int, double>> DamageByType(const RE::BGSInventoryItem& item, const RE::BGSInventoryItem::Stack* stack) {
            RE::BSScrapArray<RE::BSTTuple<std::uint32_t, float>> source;
            RE::PipboyInventoryUtils::FillDamageTypeInfo(item, stack, source);
            std::vector<std::pair<int, double>> damage;
            for (const auto& type : source) damage.emplace_back(static_cast<int>(type.first), type.second);
            return damage;
        }

        // The damage of the item as it was, by damage type: what ExamineMenu::UpdateItemCard compares the preview with.
        std::vector<std::pair<int, double>> OriginalDamage(RE::ExamineMenu& menu) {
            const auto index = menu.GetSelectedIndex();
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            if (menu.inspectMode || !inventory || menu.invInterface.entriesInvalid || index >= menu.invInterface.stackedEntries.size()) return {};
            const auto& entry = menu.invInterface.stackedEntries[index];
            const auto* item = inventory->RequestInventoryItem(entry.invHandle.id);
            if (!item || !item->object || !item->object->Is(RE::ENUM_FORM_ID::kWEAP) || entry.stackIndex.empty()) return {};
            const auto* stack = item->stackData.get();
            for (auto i = reinterpret_cast<const RE::BSTSmallArray<std::uint16_t, 4>&>(entry.stackIndex)[0]; stack && i; --i) stack = stack->nextStack.get();
            if (!stack) return {};
            return DamageByType(*item, stack);
        }

        // The damage by type FO4's transfer and barter cards compare a weapon with: a thrown weapon's against the equipped
        // thrown one, any other's against the equipped weapon. All zero with none equipped.
        std::vector<std::pair<int, double>> EquippedDamage(const RE::TESObjectWEAP& weapon) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList) return {};
            const auto thrown = [](const RE::TESObjectWEAP& of) {
                const auto type = of.weaponData.type.get();
                return type == RE::WEAPON_TYPE::kGrenade || type == RE::WEAPON_TYPE::kMine;
            };
            RE::BGSInventoryItem equipped{};
            {
                RE::BSAutoReadLock lock{player->inventoryList->rwLock};
                for (const auto& item : player->inventoryList->data) {
                    const auto* other = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
                    if (!other || thrown(*other) != thrown(weapon)) continue;
                    for (auto stack = item.stackData; stack; stack = stack->nextStack)
                        if (stack->IsEquipped()) {
                            equipped.object = item.object;
                            equipped.stackData = stack;
                        }
                }
            }
            return equipped.object ? DamageByType(equipped, equipped.stackData.get()) : std::vector<std::pair<int, double>>{{0, 0.0}};
        }

        // Changes whenever the workbench previews another mod set; the engine's rows need not change with it.
        std::string PreviewKey(RE::ExamineMenu& menu) {
            std::string key;
            auto* mods = menu.inspectMode ? nullptr : menu.GetObjectInstanceExtra();
            if (mods && mods->values)
                for (const auto& attached : mods->GetIndexData()) key += std::format("{:08X}{},", attached.objectID, attached.disabled);
            return key;
        }

        // AP cost and charge rows compare through the engine's own thresholds; AP cost and charge time reverse the
        // arguments because lower is better.
        void RateDerivedRows(Card& card) {
            using Compare = int (*)(float, float);
            static REL::Relocation<Compare> compare{ids::PipboyInventoryUtils::GetComparisonDiff};
            for (auto& row : card.rows) {
                for (auto& part : row.parts)
                    if (row.label == "$dmg" && part.number && part.originalValue)
                        part.diffRating = compare(static_cast<float>(*part.number), static_cast<float>(*part.originalValue));
                if (!row.originalValue || (row.label != kApCost && row.label != kChargeTime && row.label != kChargeBonus)) continue;
                const float original = static_cast<float>(*row.originalValue);
                const float current = static_cast<float>(*row.originalValue + row.difference);
                row.diffRating = row.label == kChargeBonus ? compare(current, original) : compare(original, current);
            }
        }

        void SetStockVisible(RE::ExamineMenu& menu, bool visible) {
            for (const auto* name : kStockElements) {
                if (!visible && !menu.inspectMode && std::string_view{name} != "ItemCardList_mc") continue;
                Value element;
                if (!menu.menuObj.GetMember(name, &element) || !element.IsDisplayObject()) continue;
                // The stock hint bar shows itself only while it holds hints; shown empty, its two brackets draw as a small box.
                if (visible && std::string_view{name} == "ButtonHintBar_mc") element.Invoke("SetIsDirty");
                else element.SetMember("visible", Value{visible});
            }
        }

        template <class F>
        void ForEachChild(Value& clip, F&& visit) {
            Value count;
            if (!clip.IsDisplayObject() || !clip.GetMember("numChildren", &count)) return;
            for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(Number(count, 0)); ++i) {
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
                        if (!lockterm::stock::HintVisible(hint)) return;
                        if (const auto label = Text(hint, "ButtonText"); !label.empty()) {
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
            buttonbar::SetExtraHints({{itemlocks::LockKeyName(), label, keybinds::Pad("lockItemKey"), true, 0}},
                                     [](int) { F4SE::GetTaskInterface()->AddUITask([] { ToggleLock(); }); });
        }

        // Main thread.
        constexpr int kProviderHintSlot = 3;
        std::vector<pull::InspectHint> g_benchHints;
        void BenchProviderHints(std::vector<pull::InspectHint> hints) {
            if (hints == g_benchHints) return;
            g_benchHints = std::move(hints);
            std::vector<hintbar::ExtraHint> shown;
            for (const auto& hint : g_benchHints)
                shown.push_back({hint.key, HintLabel(hint.label, Translate), hintbar::NamedPad(hint.gamepad), hint.enabled, static_cast<int>(shown.size())});
            buttonbar::SetExtraHints(std::move(shown), [](int index) {
                if (static_cast<std::size_t>(index) >= g_benchHints.size() || !g_benchHints[index].enabled) return;
                F4SE::GetTaskInterface()->AddUITask([hint = g_benchHints[index]] { pull::PressInspectHint(hint.provider, hint.id); });
            }, kProviderHintSlot);
        }

        // The hints whose key and pad button the host reads, as RE::BS_BUTTON_CODE.
        struct ReadHint {
            std::string provider, id;
            std::uint32_t key{}, pad{};
        };
        std::vector<ReadHint> g_readHints;  // under g_mutex

        hintkeys::MenuLetters g_letters;

        void ClearBenchHints() {
            benchActive = benchAlternate = false;
            benchView = {};
            BenchLockHint(nullptr);
            BenchProviderHints({});
            std::lock_guard lock(g_mutex);
            g_readHints.clear();
            g_letters.Sample({});
        }

        // Main thread: the stack changes only there. Whether a menu that takes input sits over this one; the stack goes from back
        // to front.
        bool Covered(const RE::ExamineMenu& menu) {
            bool over = false;
            for (const auto& other : RE::UI::GetSingleton()->menuStack) {
                if (!other) continue;
                if (other.get() == &menu) over = true;
                else if (over && other->menuName != "HUDMenu"sv && other->menuName != "ButtonBarMenu"sv && other->menuName != "CursorMenu"sv &&
                         other->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kModal, RE::UI_MENU_FLAGS::kUsesMenuContext,
                                              RE::UI_MENU_FLAGS::kInventoryItemMenu))
                    return true;
            }
            return false;
        }

        // What both use on a pad. Beside it Inspect takes RB and View for the next item, and a bench X and Y.
        constexpr std::array kScreenPads{FUSIONUI_PAD_A, FUSIONUI_PAD_B, FUSIONUI_PAD_LB, FUSIONUI_PAD_START,
                                         FUSIONUI_PAD_DPAD_UP, FUSIONUI_PAD_DPAD_DOWN, FUSIONUI_PAD_DPAD_LEFT, FUSIONUI_PAD_DPAD_RIGHT};

        // Settles which of the providers' hints the host reads here (hintkeys::Winners); one that loses its key is left to the
        // mouse. `own` are Fusion HUD's.
        std::vector<ReadHint> AssignKeys(std::vector<pull::InspectHint>& hints, const std::vector<hintbar::ExtraHint>& own,
                                         const RE::ExamineMenu& menu, bool alternate) {
            if (std::ranges::none_of(hints, &pull::InspectHint::keyboard)) return {};
            const bool bench = !menu.inspectMode;
            auto keys = hintkeys::MenuKeys();
            // Inspect uses V for rename. Keep actual screen bindings reserved below.
            if (!bench && ActivateCode() != 'T') std::erase(keys, static_cast<std::uint32_t>('T'));
            // Q filters recipes only in the mod list. Visible stock and extension hints still take priority.
            if (bench && ActivateCode() != 'Q') std::erase(keys, static_cast<std::uint32_t>('Q'));
            std::vector<std::uint32_t> pads(kScreenPads.begin(), kScreenPads.end());
            // The triggers zoom in Inspect and move the camera at the power armor and robot benches.
            if (!bench || !(workbenches::IsExamineMenu(menu) || workbenches::IsRecipeBench(menu)))
                pads.append_range(std::array{FUSIONUI_PAD_LT, FUSIONUI_PAD_RT});
            if (bench) {
                if (alternate) {
                    const auto activate = ActivateCode();
                    keys.push_back(activate);
                    keys.push_back(SecondaryCode(activate));
                    keys.push_back('E');
                }
                for (const auto& key : buttonbar::StockKeys()) keys.push_back(hintkeys::KeyOf(key));
                pads.append_range(buttonbar::StockPads());
                pads.append_range(std::array{FUSIONUI_PAD_X, FUSIONUI_PAD_Y});
            } else pads.append_range(std::array{FUSIONUI_PAD_RB, FUSIONUI_PAD_BACK});
            for (const auto& hint : own) {
                keys.push_back(hintkeys::KeyOf(hint.key));
                pads.push_back(hint.pad);
            }
            std::vector<hintkeys::Claim> keyClaims, padClaims;
            for (const auto& hint : hints) {
                const bool reads = hint.keyboard != 0;
                const auto pad = hintbar::NamedPad(hint.gamepad);
                keyClaims.push_back({hint.provider, reads ? hint.keyboard : hintkeys::KeyOf(hint.key), reads});
                padClaims.push_back({hint.provider, pad == hintbar::kNoPad ? 0 : pipboy::hotkeypads::FromGlyph(pad), reads});
            }
            for (auto& pad : pads) pad = pipboy::hotkeypads::FromGlyph(pad);
            const auto keyWinners = hintkeys::Winners(keyClaims, keys), padWinners = hintkeys::Winners(padClaims, pads);
            std::vector<ReadHint> read;
            for (std::size_t i = 0; i < hints.size(); ++i) {
                auto& hint = hints[i];
                if (!hint.keyboard) continue;
                ReadHint reads{hint.provider, hint.id, hint.keyboard, padClaims[i].code};
                if (!keyWinners[i].empty()) {
                    hintkeys::LogClash(hint.provider, hint.id, hint.key, keyWinners[i]);
                    hint.key = hintkeys::kClick;
                    reads.key = 0;
                }
                if (!padWinners[i].empty()) {
                    hintkeys::LogClash(hint.provider, hint.id, hint.gamepad, padWinners[i]);
                    hint.gamepad.clear();
                    reads.pad = 0;
                }
                if (hint.enabled) read.push_back(std::move(reads));
            }
            return read;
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
                                 hintbar::Pad({.text = label, .pcKey = pcKey, .controller = lockterm::stock::PadNames(hint).first}),
                                 !Flag(hint, "ButtonDisabled", false)});
            });
            if (stock.empty()) stock = DefaultInspectHints(menu.inspectingSingleItem, menu.inspectingFeaturedItem);
            return MergeInspectHints(stock, added, Translate);
        }

        void PressStockHint(const std::string& label) {
            // Exit's stock button does not leave Inspect when clicked from here; this is what Tab sends the menu.
            if (label == "$EXIT") {
                auto menu = menurefs::Get<RE::ExamineMenu>();
                if (!menu || menu->textEntry || !menu->menuObj.IsObject()) return;
                menu->menuObj.Invoke("ProcessUserEvent", nullptr, std::array{Value{"Cancel"}, Value{false}});
                return;
            }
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
            g_view.threshold = g_threshold;
            g_view.hints = g_hints;
            ++g_view.revision;
        }

        // The card's Vault Boy frame in display pixels; kInspectVaultBoyBox is in 720-line units on this 1080-line stage.
        void PublishVaultBoyBox(bool shown) {
            std::optional<std::array<float, 6>> box;
            if (shown) {
                const auto* frame = fusionui::screens::kInspectVaultBoyBox;
                const auto min = fusionui::fo4::Stage(frame[0] * 1.5F, frame[1] * 1.5F);
                const auto max = fusionui::fo4::Stage((frame[0] + frame[2]) * 1.5F, (frame[1] + frame[3]) * 1.5F);
                const auto display = ImGui::GetIO().DisplaySize;
                box = std::array{min.x, min.y, max.x, max.y, display.x, display.y};
            }
            std::lock_guard lock(g_mutex);
            g_vaultBoyBox = box;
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
                PublishVaultBoyBox(local_.item.iconKey == fusionui::screens::kInspectVaultBoy);
                int clicked = -1;
                // The fo76 style's bench (WorkbenchList.cpp) has its own ITEM STATS place.
                if (local_.workbench && style::Family() == fusionui::modern::theme::Family::Fallout76)
                    fusionui::screens::ItemCard(local_.item, 457.2F, 929.8F, fusionui::screens::CardLook::Inspect, local_.threshold);
                else if (local_.workbench) fusionui::screens::ItemCard(local_.item, kWorkbenchCardX, kWorkbenchCardBottom, fusionui::screens::CardLook::Inspect, local_.threshold);
                else if (local_.renaming) {
                    // The stock rename types into ItemName_tf; the card's own title steps aside meanwhile.
                    auto item = local_.item;
                    item.name.clear();
                    clicked = fusionui::screens::InspectCard(item, hints, local_.threshold);
                } else clicked = fusionui::screens::InspectCard(local_.item, hints, local_.threshold);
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

        void HideCard(RE::ExamineMenu* menu) {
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

        void Hide(RE::ExamineMenu* menu) {
            ClearBenchHints();
            HideCard(menu);
        }

        // The card re-reads its item when it comes back (a provider's repair changes condition).
        void Suspend() {
            ClearBenchHints();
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

        void AddCardExtras(fusionui::screens::Item& item, const RE::TESBoundObject* object) {
            const auto options = lists::Settings();
            if (!options.enabled) return;
            lists::Stats stats;
            stats.weight = item.weight >= 0 ? item.weight : -1;
            stats.value = item.value >= 0 ? item.value : -1;
            const bool hasDps = std::ranges::any_of(item.stats, [](const fusionui::screens::StatRow& stat) { return stat.label == "DPS"; });
            for (auto& row : lists::CardExtras(options, stats, object, hasDps))
                item.stats.push_back({.label = std::move(row.label), .value = std::move(row.value)});
        }

        std::atomic_bool g_originalBench{};  // [Workbench] bUseOriginalMenus, read with Enabled()

        // Item presses bubble from the stock list to onModButton, independently of keyboard events.
        class BenchItemPress final : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (!benchAlternate || !params.argCount || !params.args[0].IsObject()) return;
                auto event = params.args[0];
                event.Invoke("stopImmediatePropagation");
                if (benchView.primaryEnabled && !repair::Showing() && !Blocked())
                    pull::PressInspectHint(benchView.provider, "bench.primary");
            }
        } g_benchPress;
        bool g_listening{};

        // The settled hints whose keys work from this frame on.
        void ReadKeys(const RE::ExamineMenu& menu, std::vector<ReadHint> read, bool blocked) {
            if (blocked || menu.textEntry || menu.virtualKeyboardPendingEvt || !menu.inputEventHandlingEnabled || Covered(menu)) read.clear();
            hintkeys::MenuLetters::Keys assigned, fire;
            if (!repair::Showing() && hintkeys::MenuLetters::Allowed() &&
                !lists::typing::Active(lists::typing::Target::Workbench))
                for (const auto& hint : read)
                    if (hint.key >= 'A' && hint.key <= 'Z') assigned.set(hint.key);
            std::vector<ReadHint> fallback;
            {
                std::lock_guard lock(g_mutex);
                fire = g_letters.Sample(assigned);
                if (fire.any())
                    for (const auto& hint : read)
                        if (hint.key < fire.size() && fire[hint.key]) fallback.push_back(hint);
                g_readHints = std::move(read);
            }
            for (const auto& hint : fallback) {
                spdlog::info("inspect key fallback {}: {} {}", static_cast<char>(hint.key), hint.provider, hint.id);
                pull::PressInspectHint(hint.provider, hint.id);
            }
        }

        void Refresh(RE::ExamineMenu& menu) {
            if (!RE::UI::GetSingleton() || !Enabled() || (!menu.inspectMode && g_originalBench) || !menu.menuObj.IsObject() ||
                !menu.itemList.IsObject()) {
                Hide(&menu);
                return;
            }
            // A modal takes input ownership while its underlying workbench view stays visible.
            if (benchAlternate && !menu.inspectMode && workbenches::IsExamineMenu(menu) && repair::Showing()) {
                SetStockVisible(menu, false);
                std::lock_guard lock(g_mutex);
                g_readHints.clear();
                g_letters.Sample({});
                return;
            }
            // The bench's CURRENT MODS card would show round a provider's repair window.
            if (!menu.inspectMode && workbenches::IsExamineMenu(menu) && repair::Showing()) {
                Hide(&menu);
                return;
            }
            auto* object = menu.GetCurrentObj();
            if (!CardItem(menu, object)) {
                if (menu.inspectMode) {
                    Hide(&menu);
                    return;
                }
                HideCard(&menu);
                benchActive = benchAlternate = false;
                benchView = {};
                BenchLockHint(nullptr);
                const bool blocked = Blocked();
                auto hints = blocked ? std::vector<pull::InspectHint>{} : pull::BenchHintsOf(menu);
                ReadKeys(menu, AssignKeys(hints, buttonbar::ExtraHintsBeside(kProviderHintSlot), menu, false), blocked);
                BenchProviderHints(std::move(hints));
                return;
            }
            g_active = true;
            bool changed = std::exchange(g_workbench, !menu.inspectMode) != !menu.inspectMode;

            const auto subject = Subject(menu);
            auto frame = pull::InspectFrameOf(subject);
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
            const auto now = std::chrono::steady_clock::now();
            if (g_settleFrames > 0 || (!blocked && now >= g_nextCardCheck)) {
                if (g_settleFrames > 0) --g_settleFrames;
                g_nextCardCheck = now + std::chrono::milliseconds(250);
                auto rows = ReadRows(info);
                auto mods = ReadMods(menu.menuObj);
                RE::BSTSmartPointer<RE::TBO_InstanceData> preview;
                auto cardSubject = subject;
                if (subject.workbench && !workbenches::IsRecipeBench(menu)) {
                    if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
                        if (auto* mods = menu.GetObjectInstanceExtra()) mods->CreateBaseInstanceData(*weapon, preview);
                        cardSubject.previewInstance = preview.get();
                    }
                }
                auto extra = pull::InspectItemOf(cardSubject);
                const bool deltas = !menu.inspectMode && AdvancedModDescriptions();
                auto signature = std::format("{:016x}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}", SourceSignature(title, rows, mods), previewKey,
                                             menu.inspectMode, static_cast<int>(*menu.inspectModeState), extra.stars,
                                             extra.condition.value_or(-1.0F), extra.setItem, extra.setActive, extra.chargeScale,
                                             extra.effects.size(), extra.unique, deltas);
                for (const auto& effect : extra.effects) signature += std::format("\n{}\t{}\t{}", effect.stars, effect.name, effect.text);
                auto requirements = RequirementStats(extra.requirements);
                for (const auto& row : requirements)
                    signature += std::format("\n{}:{}{}:{}{}:{}", row.label.size(), row.label, row.value.size(), row.value,
                                             row.valueIcon.size(), row.valueIcon);
                if (signature != g_signature || g_threshold != extra.conditionThreshold) {
                    g_signature = std::move(signature);
                    if (!menu.inspectMode && workbenches::IsRecipeBench(menu)) ClearComparison(rows);
                    else CompareDamage(rows, OriginalDamage(menu));
                    auto label = pull::LabelOf(title);
                    label.text = itemsorter::Of(nullptr, label.text).name;
                    CardInput input{.title = label.text, .rows = std::move(rows), .modNames = std::move(mods)};
                    ReadFacts(menu, *object, input, preview.get());
                    input.stars = itemmark::Merge(label.stars, false, extra.stars, false).stars;
                    for (auto& effect : extra.effects) input.effects.push_back({std::move(effect.name), std::move(effect.text), effect.stars});
                    if (extra.condition) input.condition = *extra.condition;
                    input.setItem = extra.setItem;
                    input.setActive = extra.setActive;
                    for (auto* weapon : {&input.weapon, &input.compareWeapon})
                        if (*weapon) (*weapon)->chargeBonus *= extra.chargeScale;
                    input.fireRateMult = lists::FireRateMult();
                    auto card = BuildCard(input);
                    RateDerivedRows(card);
                    fusionui::screens::Item item;
                    item.name = label.text;
                    item.unique = label.unique || extra.unique;
                    ApplyCard(item, card, Translate, deltas);
                    PrependRequirements(item, std::move(requirements));
                    if (item.mods.empty())
                        if (auto [header, text] = Grant(*object); !text.empty()) {
                            item.typeLine = std::move(header);
                            item.description = std::move(text);
                        }
                    AddCardExtras(item, object);
                    g_item = std::move(item);
                    g_threshold = extra.conditionThreshold;
                    changed = true;
                }
            }
            if (std::exchange(g_renaming, menu.textEntry) != menu.textEntry) changed = true;
            const char* vaultBoy = FeaturedVaultBoy(menu) ? fusionui::screens::kInspectVaultBoy : "";
            if (g_item.iconKey != vaultBoy) {
                g_item.iconKey = vaultBoy;
                changed = true;
            }
            std::vector<pull::InspectHint> extraHints;
            if (const auto stack = menu.inspectMode && itemlocks::Installed() ? itemlocks::ExamineStack(menu) : std::nullopt)
                extraHints.push_back({.provider = "FusionHUD", .id = "lock", .key = itemlocks::LockKeyName(), .gamepad = std::string(keybinds::PadName("lockItemKey")),
                                      .label = itemlocks::Locked(stack->object, stack->extra) ? lists::Text("$FusionHUD_Unlock", "Unlock")
                                                                                              : lists::Text("$FusionHUD_Lock", "Lock"),
                                      .enabled = true});
            if (rename::CanRename(menu))
                extraHints.push_back({.provider = "FusionHUD", .id = "rename", .key = keybinds::KeyName("renameItemKey"), .gamepad = std::string(keybinds::PadName("renameItemKey")),
                                      .label = lists::Text("$RENAME", "Rename"), .enabled = true});
            BenchLockHint(blocked ? nullptr : &menu);
            auto provided = std::move(frame.hints);
            if (!menu.inspectMode) {
                std::erase_if(provided, [](const pull::InspectHint& hint) { return !hint.workbench; });
                provided.append_range(pull::BenchHintsOf(menu));
            }
            auto own = buttonbar::ExtraHintsBeside(kProviderHintSlot);
            if (menu.inspectMode) {
                own.clear();
                for (const auto& hint : extraHints) own.push_back({hint.key, hint.label, hintbar::NamedPad(hint.gamepad)});
            }
            auto read = AssignKeys(provided, own, menu, !frame.bench.provider.empty());
            benchActive = !menu.inspectMode && workbenches::IsExamineMenu(menu) && !blocked && !Covered(menu) &&
                          !menu.textEntry && !menu.virtualKeyboardPendingEvt && menu.inputEventHandlingEnabled && !repair::Showing();
            benchView = benchActive ? std::move(frame.bench) : pull::BenchMode{};
            benchAlternate = !benchView.provider.empty();
            if (benchAlternate) {
                if (!g_listening && menu.uiMovie) {
                    Value handler;
                    menu.uiMovie->CreateFunction(&handler, &g_benchPress);
                    const Value args[]{Value{"BSScrollingList::itemPress"}, handler, Value{true}};
                    g_listening = menu.menuObj.Invoke("addEventListener", nullptr, args, 3);
                }
                provided.push_back({benchView.provider, "bench.primary", ActivateLabel(), "Xenon_A", benchView.primary, benchView.primaryEnabled, true, 0});
                provided.push_back({benchView.provider, "bench.secondary", SecondaryLabel(), "Xenon_Y", benchView.secondary, benchView.secondaryEnabled, true, 0});
            }
            ReadKeys(menu, std::move(read), blocked);
            extraHints.insert_range(extraHints.begin(), provided);
            BenchProviderHints(blocked || menu.inspectMode ? std::vector<pull::InspectHint>{} : std::move(provided));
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

        // Input may come between two frames, so it asks again for what can change in between.
        class Keys final : public RE::BSInputEventUser {
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
                       (event->device == RE::INPUT_DEVICE::kKeyboard || event->device == RE::INPUT_DEVICE::kGamepad);
            }
            // `disabled` says nothing here: the Examine menu sets it on every key it has no use for.
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || !event->QJustPressed()) return;
                const auto code = static_cast<std::uint32_t>(event->GetBSButtonCode());
                ReadHint pressed;
                {
                    std::lock_guard lock(g_mutex);
                    const auto found = std::ranges::find_if(g_readHints, [&](const ReadHint& hint) { return code && (hint.key == code || hint.pad == code); });
                    if (found == g_readHints.end() || !g_letters.Event(code)) return;
                    pressed = *found;
                }
                if (hintkeys::Typing() || Blocked() || repair::Showing()) return;
                if (code >= 'A' && code <= 'Z' && (!hintkeys::MenuLetters::Allowed() ||
                    lists::typing::Active(lists::typing::Target::Workbench))) return;
                F4SE::GetTaskInterface()->AddUITask([pressed = std::move(pressed)] { pull::PressInspectHint(pressed.provider, pressed.id); });
            }
        };
        Keys g_keys;

        class BenchKeys final : public RE::BSInputEventUser {
            uint32_t held{};
            bool heldAlternate{};
            bool ShouldHandleEvent(const RE::InputEvent* e) override {
                return e && e->eventType == RE::INPUT_EVENT_TYPE::kButton &&
                       (e->device == RE::INPUT_DEVICE::kKeyboard || e->device == RE::INPUT_DEVICE::kGamepad);
            }
            void OnButtonEvent(const RE::ButtonEvent* e) override {
                const auto code = static_cast<uint32_t>(e->GetBSButtonCode());
                if (!code) return;
                const bool heldKey = held == code;
                if (!heldKey && (!benchActive || !e->QJustPressed() || hintkeys::Typing() || Blocked() || repair::Showing())) return;
                const auto activate = ActivateCode();
                const bool alt = benchAlternate;
                const bool primary = code == activate || code == VK_RETURN || code == static_cast<uint32_t>(RE::BS_BUTTON_CODE::kAButton);
                const bool tools = code == SecondaryCode(activate) || code == static_cast<uint32_t>(RE::BS_BUTTON_CODE::kYButton);
                if (!heldKey) {
                    if (e->device == RE::INPUT_DEVICE::kKeyboard && (GetAsyncKeyState(VK_CONTROL) & 0x8000)) return;
                    // Without a provider's view the stock workbench keeps its own keys.
                    if (!alt || !(primary || tools || code == 'E')) return;
                    held = code;
                    heldAlternate = alt;
                }
                auto* button = const_cast<RE::ButtonEvent*>(e);
                button->disabled = true;
                button->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                if (!e->QReleased()) return;
                held = 0;
                if (heldAlternate != alt || !benchActive || (!primary && !tools) || hintkeys::Typing() || Blocked() || repair::Showing()) return;
                F4SE::GetTaskInterface()->AddUITask([alt, primary] {
                    auto menu = menurefs::Get<RE::ExamineMenu>();
                    if (!menu || !benchActive || alt != benchAlternate || menu->textEntry || !menu->inputEventHandlingEnabled ||
                        menu->inspectMode || Covered(*menu) || repair::Showing()) return;
                    if (primary ? benchView.primaryEnabled : benchView.secondaryEnabled)
                        pull::PressInspectHint(benchView.provider, primary ? "bench.primary" : "bench.secondary");
                });
            }
        } g_benchKeys;

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && workbenches::IsWorkbench(event.menuName)) {
                    buttonbar::OwnHints(RE::ExamineMenu::MENU_NAME, false);
                    ClearBenchHints();
                    cursor::Cover(cursor::kCard, false);
                    g_active = false;
                    g_listening = false;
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

    FUSIONHUD_InspectSubject Subject(RE::ExamineMenu& menu) {
        return {sizeof(FUSIONHUD_InspectSubject), &menu, menu.GetCurrentObj(), menu.GetItemExtraDataList(), !menu.inspectMode,
                nullptr, 0, 0, 1};
    }

    fusionui::screens::Item StackCard(const Value& cardInfo, const FUSIONHUD_InspectSubject& subject, std::string_view title, int count, float& threshold) {
        auto* object = static_cast<RE::TESBoundObject*>(const_cast<void*>(subject.object));
        const auto extra = pull::InspectItemOf(subject);
        threshold = extra.conditionThreshold;
        const auto label = pull::LabelOf(std::string(title));
        CardInput input{.title = label.text, .rows = ReadRows(cardInfo), .count = std::max(count, 1)};
        if (object) ReadFacts(*object, static_cast<const RE::ExtraDataList*>(subject.extra), input);
        if (input.weapon) input.compareWeapon = EquippedWeapon();
        if (const auto* weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr) CompareDamage(input.rows, EquippedDamage(*weapon));
        input.stars = itemmark::Merge(label.stars, false, extra.stars, false).stars;
        for (const auto& effect : extra.effects) input.effects.push_back({effect.name, effect.text, effect.stars});
        if (extra.condition) input.condition = *extra.condition;
        input.setItem = extra.setItem;
        input.setActive = extra.setActive;
        for (auto* weapon : {&input.weapon, &input.compareWeapon})
            if (*weapon) (*weapon)->chargeBonus *= extra.chargeScale;
        input.fireRateMult = lists::FireRateMult();
        auto card = BuildCard(input);
        RateDerivedRows(card);
        fusionui::screens::Item item;
        item.name = label.text;
        item.unique = label.unique || extra.unique;
        ApplyCard(item, card, [](std::string_view key) { return fusionframework::translations::Translate(key); });
        PrependRequirements(item, RequirementStats(extra.requirements));
        return item;
    }

    // The perk, spell or skill the book teaches, else the featured-item message its pickup shows (a bobblehead's).
    std::pair<std::string, std::string> Grant(RE::TESBoundObject& object) {
        constexpr std::int8_t kTeaches = 0x01 | 0x04 | 0x10;  // OBJ_BOOK flags: advance actor value, add spell, add perk
        std::string title, text;
        if (const auto* book = object.As<RE::TESObjectBOOK>(); book && (book->data.flags & kTeaches) && book->data.teaches.perk) {
            auto* taught = reinterpret_cast<RE::TESForm*>(book->data.teaches.perk);
            title = RE::TESFullName::GetFullName(*taught);
            if (auto* about = taught->As<RE::TESDescription>()) text = Describe(*about, taught);
        }
        if (text.empty())
            if (auto* featured = object.As<RE::BGSFeaturedItemMessage>(); featured && featured->featuredItemMessage)
                text = Describe(*featured->featuredItemMessage, featured->featuredItemMessage);
        return {std::move(title), std::move(text)};
    }

    bool Enabled() {
        static std::atomic_bool value{true};
        static std::atomic<std::int64_t> next{};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        if (now >= next) {
            const auto config = settings::Effective();
            value = config->GetBool("InspectCard", "bEnabled", true);
            g_originalBench = config->GetBool("Workbench", "bUseOriginalMenus", false);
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
        inputhandlers::RegisterFront(&g_benchKeys);
        inputhandlers::Register(&g_keys);
        spdlog::info("inspect card: hooked to every workbench ([InspectCard] bEnabled)");
    }
}
