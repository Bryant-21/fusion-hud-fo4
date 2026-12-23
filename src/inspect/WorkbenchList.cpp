#include "pch.h"
#include "inspect/BenchMode.h"
#include "repair/Repair.h"
#include "inspect/Inspect.h"
#include "inspect/GameCursor.h"
#include "inspect/Workbenches.h"
#include "messagebox/MessageBoxMenu.h"
#include "inspect/core/Card.h"
#include "inspect/core/WorkbenchRows.h"
#include "inspect/core/WorkbenchRules.h"
#include "inspect/core/ModEffects.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/Inventory.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/InputHandlers.h"
#include "hud/Keybinds.h"
#include "hud/ItemTint.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "hud/ItemIcons.h"
#include "core/InventoryRows.h"
#include "core/ItemMark.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lists/Typing.h"

#include <cctype>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>

namespace fusionhud::inspect {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;
        namespace screens = fusionui::screens;

        // ExamineMenu's stage is 1280 x 720; the overlay draws on the 1920 x 1080 one. shortcut: assumes the movie
        // fills a 16:9 screen, as the stats card's placement does; read the movie's viewport for other aspects.
        constexpr float kStageScale = 1.5F;
        // The top of ExamineMenu's item name: the bench's own top margin, which the extra perk cards keep too.
        constexpr float kPerkCardsTop = 90.0F;

        struct View {
            std::uint64_t revision{};
            float x{}, width{}, headingTop{};
            std::vector<std::string> headings;
            std::vector<screens::WorkbenchRow> rows;
            std::optional<screens::WorkbenchLayout> layout;
            bool moreAbove{}, moreBelow{};
            // The other styles' mod-slot list (ModSlotList_mc), drawn where it stands; the fo76 style's goes in its layout.
            std::vector<screens::WorkbenchRow> rightRows;
            float rightX{}, rightWidth{};
            std::vector<screens::ModEffect> modEffects;
            float iconScale{1};
            bool dividers{};
            std::string title, notice;
            std::string search, searchHint;
            bool searchShown{}, searching{};
            std::vector<screens::PerkCard> perkCards;
        };
        std::mutex g_mutex;
        View g_view;
        bool g_hidden{}, g_rightHidden{};

        // The repair confirm stands alone over the bench: the inventory and mod panels step aside until it closes.
        constexpr std::array<const char*, 11> kRepairCovered{"InventoryBase_mc", "InventoryList_mc", "InventoryBracketBase_mc",
                                                             "ModSlotBase_mc", "ModSlotBracketBase_mc", "ModBracketBase_mc",
                                                             "CurrentModsBase_mc", "ItemCardList_mc", "ComponentsBracketBase_mc",
                                                             "ItemSelectBracketBase_mc", "ModDescriptionBase_mc"};
        std::array<double, kRepairCovered.size()> g_repairAlpha{};
        bool g_repairCovered{};
        bool g_repairInput{true};  // the bench's own inputEventHandlingEnabled before the repair window took it

        // The fo76 style draws its own bench screen (screens::WorkbenchLayout) round the stock lists, which move
        // into its panels; the stock frames, title and description step aside for it.
        constexpr std::array<const char*, 8> kStockDecor{"InventoryBracketBase_mc", "ModSlotBracketBase_mc", "ModBracketBase_mc",
                                                         "ComponentsBracketBase_mc", "ItemSelectBracketBase_mc", "ItemName_tf",
                                                         "LegendaryItemDescription_tf", "ModDescriptionBase_mc"};
        struct Transform {
            double x, y, scaleX, scaleY;
        };
        std::map<std::string, Transform, std::less<>> g_placed;  // a moved stock list base's own transform, for Restore
        bool g_fo76Layout{};
        constexpr double kFo76RowPitch = screens::kWorkbenchRowPitch, kFo76TallRowPitch = 51.4;
        struct Grown {
            std::uint32_t rows;
            double border, scrollDown;
        };
        std::map<std::string, Grown, std::less<>> g_grown;  // a grown stock list's own row count and extents, for Restore

        double Number(const Value& object, const char* name, double fallback = 0) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            if (value.IsNumber()) return value.GetNumber();
            if (value.IsInt()) return value.GetInt();
            if (value.IsUInt()) return value.GetUInt();
            return fallback;
        }

        std::string Text(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : "";
        }

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }

        bool Enabled() {
            static std::atomic_bool value{true};
            static std::atomic<std::int64_t> next{};
            const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
            if (now >= next) {
                value = settings::Effective()->GetBool("Workbench", "bEnabled", true);
                next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)).count();
            }
            return value;
        }

        double EnchantmentDamage(const RE::EnchantmentItem& enchantment) {
            // As PipboyInventoryUtils::FillDamageTypeInfo counts it.
            double damage{};
            for (const auto* effect : enchantment.listOfEffects) {
                const auto* setting = effect ? effect->effectSetting : nullptr;
                if (setting && setting->data.resistVariable && !setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI))
                    damage += effect->data.magnitude;
            }
            return damage;
        }

        // The highlighted mod's property changes (QCurrentModChoiceData) for the fo76 style's effects bar; weapons and
        // armor only.
        std::vector<screens::ModEffect> HighlightedModEffects(RE::ExamineMenu& menu) {
            if (!AdvancedModDescriptions()) return {};
            auto* object = menu.GetCurrentObj();
            const bool armor = object && object->Is(RE::ENUM_FORM_ID::kARMO);
            if (!object || (!armor && !object->Is(RE::ENUM_FORM_ID::kWEAP))) return {};
            const auto* choice = menu.QCurrentModChoiceData();
            // The union holds a recipe's object at the cooking station.
            const auto* mod = choice ? choice->mod : nullptr;
            if (!mod || !mod->Is(RE::ENUM_FORM_ID::kOMOD)) return {};
            // Mod::GetData has no AE address; the Container base holds the same property list (PipboyModels.cpp).
            RE::BGSMod::Container::Data data{};
            static_cast<const RE::BGSMod::Container&>(*mod).GetData(&data);
            std::vector<ModProperty> properties;
            // Damage by type and from enchantments, as the stats card counts it.
            double added{};
            for (std::uint32_t i = 0; data.propertyMods && i < data.propertyModCount; ++i) {
                using Type = RE::BGSMod::Property::TYPE;
                const auto& source = data.propertyMods[i];
                ModProperty property{.target = source.target, .op = static_cast<std::uint32_t>(source.op), .type = static_cast<std::uint32_t>(source.type)};
                if (source.type == Type::kInt) property.value = source.data.mm.min.i;
                else if (source.type == Type::kFloat) property.value = source.data.mm.min.f;
                else if (source.type == Type::kForm && source.data.form) property.name = RE::TESFullName::GetFullName(*source.data.form);
                else if (source.type == Type::kPair) {
                    property.value = source.data.fv.value;
                    // A damage type is named by its resistance's actor value.
                    const RE::TESForm* form = RE::TESForm::GetFormByID(source.data.fv.formID);
                    if (const auto* type = form ? form->As<RE::BGSDamageType>() : nullptr) form = type->data.resistance;
                    if (form) property.name = RE::TESFullName::GetFullName(*form);
                }
                if (!armor && source.op == RE::BGSMod::Property::OP::kAdd) {
                    const auto target = static_cast<RE::BGSMod::Property::WEAPON>(source.target);
                    if (target == RE::BGSMod::Property::WEAPON::kDamageTypes && source.type == Type::kPair) added += property.value;
                    const auto* enchantment = target == RE::BGSMod::Property::WEAPON::kEnchantments && source.type == Type::kForm && source.data.form ?
                                                  source.data.form->As<RE::EnchantmentItem>() : nullptr;
                    if (enchantment) added += EnchantmentDamage(*enchantment);
                }
                properties.push_back(std::move(property));
            }
            if (added > 0) properties.push_back({.target = static_cast<std::uint32_t>(RE::BGSMod::Property::WEAPON::kAttackDamage), .op = static_cast<std::uint32_t>(RE::BGSMod::Property::OP::kAdd),
                                                 .type = static_cast<std::uint32_t>(RE::BGSMod::Property::TYPE::kFloat), .value = added});
            return ModEffects(armor, properties);
        }

        // The ink the lists last drew with (render thread); the stock movie and perk cards take it on the menu's advance.
        std::atomic<ImU32> g_ink{};
        // The movie and ink ThemeMenuColors last applied; a workbench closing forgets them.
        const void* g_tintedMovie{};
        ImU32 g_tintedInk{};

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
                if (fusionhud::repair::Showing() || (local_.rows.empty() && !local_.layout && local_.rightRows.empty() && local_.notice.empty() && !local_.searchShown &&
                    local_.perkCards.empty()))
                    return cursor::Draw(frame);
                fusionui::fo4::BeginMenu("##fusionhud-workbench-list", 0.0F, fusionui::fo4::kFo76Stage);
                g_ink = fusionui::fo76::theme::MenuInk() | IM_COL32_A_MASK;
                screens::WorkbenchItems({.x = local_.x, .width = local_.width, .headingTop = local_.headingTop, .title = local_.title,
                                         .headings = local_.headings, .rows = local_.rows,
                                         .layout = local_.layout ? &*local_.layout : nullptr, .moreAbove = local_.moreAbove,
                                         .moreBelow = local_.moreBelow, .modEffects = local_.modEffects, .iconScale = local_.iconScale,
                                         .columnDividers = local_.dividers, .search = local_.searchShown ? &local_.search : nullptr,
                                         .searchHint = local_.searchHint, .searchActive = local_.searching, .notice = local_.notice,
                                         .perkCards = local_.perkCards});
                if (!local_.rightRows.empty())
                    screens::WorkbenchItems({.x = local_.rightX, .width = local_.rightWidth, .rows = local_.rightRows});
                fusionui::fo4::EndMenu();
                cursor::Draw(frame);
            }

        private:
            View local_;
        };
        Overlay g_overlay;

        // The stock rows stay as the input layer: at alpha 0 Flash still hit-tests them, so mouse, pad, scrolling and
        // the engine's selection are untouched.
        void SetRowsAlpha(Value& list, double alpha) {
            const auto count = static_cast<std::uint32_t>(Number(list, "numListItems"));
            for (std::uint32_t i = 0; i < count; ++i) {
                Value row;
                const Value index{i};
                if (list.Invoke("GetClipByIndex", &row, &index, 1) && row.IsDisplayObject()) row.SetMember("alpha", Value{alpha});
            }
        }

        Value StockList(RE::ExamineMenu& menu) {
            Value base, list;
            if (menu.menuObj.IsObject() && menu.menuObj.GetMember("InventoryBase_mc", &base) && base.IsDisplayObject())
                base.GetMember("InventoryList_mc", &list);
            return list;
        }

        Value Member(const Value& object, const char* name) {
            Value value;
            if (object.IsObject()) object.GetMember(name, &value);
            return value;
        }

        Value RightList(RE::ExamineMenu& menu) { return Member(Member(menu.menuObj, "ModSlotBase_mc"), "ModSlotList_mc"); }

        struct Box {
            double x, y, width, height;
        };
        std::optional<Box> Bounds(Value& clip, const Value& space) {
            Value bounds;
            Value target = space;
            if (!clip.IsDisplayObject() || !clip.Invoke("getBounds", &bounds, &target, 1) || !bounds.IsObject()) return std::nullopt;
            const Box box{Number(bounds, "x"), Number(bounds, "y"), Number(bounds, "width"), Number(bounds, "height")};
            return box.width > 0 && box.height > 0 ? std::optional{box} : std::nullopt;
        }

        // A base's own art (InventoryBase_mc's Brackets_mc, ModSlotBase_mc's SlotsLabel_tf) would stretch with the move; only
        // its list `keep` stays. Null `keep`: every child.
        void SetChildrenAlpha(Value& base, const char* keep, double alpha) {
            const auto count = static_cast<std::uint32_t>(Number(base, "numChildren"));
            for (std::uint32_t i = 0; i < count; ++i) {
                Value child;
                const Value index{i};
                if (base.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject() && (!keep || Text(child, "name") != keep))
                    child.SetMember("alpha", Value{alpha});
            }
        }

        // FO4's lists make their row clips once, fewer than the fo76 style's panels hold. The list reads its border as
        // its height.
        void Grow(Scaleform::GFx::Movie& movie, const char* listName, Value& list, std::uint32_t rows) {
            const auto shown = static_cast<std::uint32_t>(Number(list, "numListItems"));
            auto border = Member(list, "border");
            Value first, type;
            const Value zero{0u};
            if (shown == rows || !border.IsDisplayObject() || !list.Invoke("GetClipByIndex", &first, &zero, 1) || !first.IsDisplayObject())
                return;
            auto down = Member(list, "ScrollDown");
            const auto& was = g_grown.try_emplace(listName, Grown{shown, Number(border, "height"), Number(down, "y")}).first->second;
            rows = std::max(rows, was.rows);
            if (rows == shown) return;
            auto holder = Member(first, "parent");
            const double pitch = Number(first, "height") + Number(list, "verticalSpacing");
            auto made = shown;
            if (rows < shown) {
                for (auto count = static_cast<std::uint32_t>(Number(holder, "numChildren")); count-- > rows;) {
                    const Value index{count};
                    holder.Invoke("removeChildAt", nullptr, &index, 1);
                }
                made = rows;
            }
            // "[class InvListEntry]": FO4's entry classes are top level, so CreateObject finds them by that name.
            auto constructor = Member(first, "constructor");
            if (!constructor.Invoke("toString", &type) || !type.IsString()) return;
            const std::string_view text = type.GetString();
            if (!text.starts_with("[class ") || !text.ends_with("]")) return;
            const std::string entryClass{text.substr(7, text.size() - 8)};
            const auto rollover = Member(list, "onEntryRollover"), press = Member(list, "onEntryPress");
            for (; made < rows; ++made) {
                Value clip;
                movie.CreateObject(&clip, entryClass.c_str());
                if (!clip.IsDisplayObject()) break;
                clip.SetMember("iPlatform", Member(first, "iPlatform"));
                clip.SetMember("clipIndex", Value{made});
                const Value over[2]{Value{"mouseOver"}, rollover}, click[2]{Value{"click"}, press};
                clip.Invoke("addEventListener", nullptr, over, 2);
                clip.Invoke("addEventListener", nullptr, click, 2);
                holder.Invoke("addChild", nullptr, &clip, 1);
            }
            if (made == shown) return;
            const double extra = pitch * (static_cast<double>(made) - was.rows);
            border.SetMember("height", Value{was.border + extra});
            if (down.IsDisplayObject()) down.SetMember("y", Value{was.scrollDown + extra});
            list.SetMember("numListItems", Value{made});
            list.Invoke("InvalidateData");
        }

        void Shrink(Value& list, const Grown& was) {
            Value first;
            const Value zero{0u};
            if (!list.Invoke("GetClipByIndex", &first, &zero, 1) || !first.IsDisplayObject()) return;
            auto holder = Member(first, "parent");
            for (auto count = static_cast<std::uint32_t>(Number(holder, "numChildren")); count-- > was.rows;) {
                const Value index{count};
                holder.Invoke("removeChildAt", nullptr, &index, 1);
            }
            if (auto border = Member(list, "border"); border.IsDisplayObject()) border.SetMember("height", Value{was.border});
            if (auto down = Member(list, "ScrollDown"); down.IsDisplayObject()) down.SetMember("y", Value{was.scrollDown});
            list.SetMember("numListItems", Value{was.rows});
            list.Invoke("InvalidateData");
        }

        // Moves and scales the stock list base `baseName` so its rows fill `target` (1920 x 1080 stage units), grown to
        // the fo76 style's row count. Width and height scale apart: the stock rows are only the input layer, at alpha
        // 0. Every frame, after the stock advance: the stock timeline animates the bases.
        void Place(RE::ExamineMenu& menu, const Value& root, const char* baseName, const char* listName, const screens::StageRect& target,
                   double pitch = kFo76RowPitch) {
            auto base = Member(menu.menuObj, baseName);
            auto list = Member(base, listName);
            if (list.IsDisplayObject()) Grow(*menu.uiMovie, listName, list, static_cast<std::uint32_t>((target.y1 - target.y0) / pitch + 0.01));
            auto frame = Member(list, "border");
            if (!frame.IsDisplayObject()) frame = list;
            const auto local = Bounds(frame, base), now = Bounds(frame, root);
            if (!base.IsDisplayObject() || !local || !now) return;
            const Transform current{Number(base, "x"), Number(base, "y"), Number(base, "scaleX", 1), Number(base, "scaleY", 1)};
            g_placed.try_emplace(baseName, current);
            SetChildrenAlpha(base, listName, 0.0);
            // A row's box is wider than the list's border (FO4's are 350 against 277); the rows are what the panel holds.
            Value row, rowBorder;
            const Value first{0u};
            std::optional<Box> rowBox;
            if (list.Invoke("GetClipByIndex", &row, &first, 1) && row.IsDisplayObject() && row.GetMember("border", &rowBorder))
                rowBox = Bounds(rowBorder, base);
            const double left = rowBox ? std::min(rowBox->x, local->x) : local->x;
            const double width = rowBox ? std::max(rowBox->x + rowBox->width, local->x + local->width) - left : local->width;
            // Where the base's parent sits on the stage; shortcut: assumes that parent is unscaled, as ExamineMenu's root is.
            const double parentX = now->x - (current.x + local->x * current.scaleX), parentY = now->y - (current.y + local->y * current.scaleY);
            const double scaleX = (target.x1 - target.x0) / kStageScale / width;
            // The list's border is taller than its rows, so the rows set the height: `pitch` apart, the first one at the top.
            const double rowPitch = rowBox ? (Number(row, "height") + Number(list, "verticalSpacing")) * Number(list, "scaleY", 1) : 0;
            const double top = rowPitch > 0 ? rowBox->y : local->y;
            const double scaleY = rowPitch > 0 ? pitch / kStageScale / rowPitch : (target.y1 - target.y0) / kStageScale / local->height;
            base.SetMember("scaleX", Value{scaleX});
            base.SetMember("scaleY", Value{scaleY});
            base.SetMember("x", Value{target.x0 / kStageScale - parentX - left * scaleX});
            base.SetMember("y", Value{target.y0 / kStageScale - parentY - top * scaleY});
        }

        // Puts a stock clip at a place in the fo76 layout (x, y in BaseInstance and scale, 1920 x 1080 stage units).
        void Pin(RE::ExamineMenu& menu, const char* name, double x, double y, double scale) {
            auto clip = Member(menu.menuObj, name);
            if (!clip.IsDisplayObject()) return;
            g_placed.try_emplace(name, Transform{Number(clip, "x"), Number(clip, "y"), Number(clip, "scaleX", 1), Number(clip, "scaleY", 1)});
            clip.SetMember("x", Value{x / kStageScale});
            clip.SetMember("y", Value{y / kStageScale});
            clip.SetMember("scaleX", Value{scale});
            clip.SetMember("scaleY", Value{scale});
        }

        // FO4 draws the bench movie in the gameplay HUD colour (RegisterMenuComponents: CreateAndSetFiltersToHUD on its
        // FXExamineMenu, a render-time colour multiplier) and the required-perk cards (PerkPanel0_mc / PerkPanel1_mc) on a
        // shaded background of that colour / fShadedBackgroundDimFactor. Both take the lists' ink: the movie as a custom
        // colour and the cards' background as a custom background (types 7 and 4, which ApplyColorUpdateEvent leaves
        // alone). 0 gives them back to the HUD colour.
        void ThemeMenuColors(RE::ExamineMenu& menu, ImU32 ink) {
            auto* root = menu.filterHolder.get();
            if (!root || !menu.uiMovie || (menu.uiMovie.get() == g_tintedMovie && ink == g_tintedInk)) return;
            const RE::NiColor color{(ink & 0xFF) / 255.0F, (ink >> 8 & 0xFF) / 255.0F, (ink >> 16 & 0xFF) / 255.0F};
            if (ink) root->CreateAndSetFiltersToColor(color, 1.0F);
            else root->CreateAndSetFiltersToHUD(RE::HUDColorTypes::kGameplayHUDColor, 1.0F);
            const auto* dim = RE::GetINISetting("fShadedBackgroundDimFactor:Interface");
            const float factor = dim ? dim->GetFloat() : 0.0F;
            for (auto* target : root->shaderFXObjects) {
                Value name;
                if (!target || !target->IsDisplayObject() || !target->GetMember("name", &name) || !name.IsString()) continue;
                if (const std::string_view panel = name.GetString(); panel != "PerkPanel0_mc" && panel != "PerkPanel1_mc") continue;
                // BackgroundColorTypes 1 is the gameplay HUD colour EnableShadedBackground started them with.
                if (!ink) target->EnableShadedBackground(static_cast<RE::HUDColorTypes>(1), 1.0F);
                else if (factor > 0) {
                    target->backgroundColorType = static_cast<RE::HUDColorTypes>(4);
                    target->shaderFX.backgroundColor = {color.r / factor, color.g / factor, color.b / factor, 0.0F};
                }
            }
            g_tintedMovie = menu.uiMovie.get();
            g_tintedInk = ink;
        }

        // alpha, not visible: the stock code toggles visibility itself (the cooking menu hides its inventory bracket).
        void SetDecorAlpha(RE::ExamineMenu& menu, double alpha) {
            for (const auto* name : kStockDecor)
                if (auto clip = Member(menu.menuObj, name); clip.IsDisplayObject())
                    // The stock rename types into ItemName_tf; it stays while the player types.
                    clip.SetMember("alpha", Value{menu.textEntry && std::string_view{name} == "ItemName_tf" ? 1.0 : alpha});
        }

        void EndFo76Layout(RE::ExamineMenu* menu) {
            if (!std::exchange(g_fo76Layout, false)) return;
            buttonbar::SetWorkbenchPlace(false);
            if (menu) {
                for (const auto& [name, transform] : g_placed)
                    if (auto base = Member(menu->menuObj, name.c_str()); base.IsDisplayObject()) {
                        base.SetMember("x", Value{transform.x});
                        base.SetMember("y", Value{transform.y});
                        base.SetMember("scaleX", Value{transform.scaleX});
                        base.SetMember("scaleY", Value{transform.scaleY});
                        SetChildrenAlpha(base, nullptr, 1.0);
                    }
                for (const auto& [name, was] : g_grown) {
                    auto list = name == "InventoryList_mc" ? StockList(*menu) : RightList(*menu);
                    if (list.IsDisplayObject()) Shrink(list, was);
                }
                SetDecorAlpha(*menu, 1.0);
                if (auto right = RightList(*menu); right.IsDisplayObject()) SetRowsAlpha(right, 1.0);
            }
            g_placed.clear();
            g_grown.clear();
        }

        enum class ListMode { Other, Inventory, Mods };
        ListMode Mode(RE::ExamineMenu& menu) {
            if (menu.inspectMode || !menu.menuObj.IsObject()) return ListMode::Other;
            if (Flag(menu.menuObj, "inventoryLevel")) return ListMode::Inventory;
            return Flag(menu.menuObj, "autoBuild") ? ListMode::Mods : ListMode::Other;
        }

        bool Cooking(const RE::ExamineMenu& menu) { return workbenches::IsRecipeBench(menu); }

        struct BenchOptions {
            bool search{}, craftableOnly{}, modSubtitles{};
            int perkCards{};
        };
        BenchOptions ReadOptions() {
            const auto config = settings::Effective();
            return {config->GetBool("Workbench", "bSearch", true), config->GetBool("Workbench", "bCraftableOnly", false),
                    config->GetBool("Workbench", "bModSubtitles", true), static_cast<int>(config->GetInt("Workbench", "iPerkCards", 6))};
        }

        using Target = lists::typing::Target;
        std::mutex g_queryMutex;
        std::string g_query;  // typed on the input thread
        // The player's craftable-only toggle lasts the game session; until the first, each visit starts as the setting.
        std::atomic_int g_craftableToggle{-1};
        // What the bench in view allows, for the input thread.
        std::atomic_bool g_searchable{}, g_modsMode{}, g_craftableShown{};
        std::atomic<std::int64_t> g_searchEnded{};
        // Main thread.
        ListMode g_lastMode{};
        double g_lastItemFilter{};
        std::vector<Value> g_hiddenEntries;

        std::int64_t Now() { return std::chrono::steady_clock::now().time_since_epoch().count(); }

        std::string Query() {
            std::lock_guard lock(g_queryMutex);
            return g_query;
        }

        void SetQuery(std::string text) {
            std::lock_guard lock(g_queryMutex);
            g_query = std::move(text);
        }

        bool CraftableOnly(const BenchOptions& options) {
            const int toggle = g_craftableToggle;
            return toggle < 0 ? options.craftableOnly : toggle != 0;
        }

        bool StartSearch(bool pad) {
            if (!g_searchable || lists::typing::Active(Target::Workbench)) return false;
            if (pad) lists::typing::ExpectPad(Target::Workbench);
            lists::typing::Start(Target::Workbench, Query(), [](const std::string& text, bool done) {
                SetQuery(text);
                if (done) g_searchEnded = Now();
            });
            return true;
        }

        void ToggleCraftable() {
            if (g_modsMode) g_craftableToggle = g_craftableShown ? 0 : 1;
        }

        // Search's keyboard key is the typing shortcut's (lists/Typing.cpp); its pad button (L3) and Craftable Only (View) are
        // free on the bench outside inspect.
        class Keys final : public RE::BSInputEventUser {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton; }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                using Key = RE::BS_BUTTON_CODE;
                if (!event) return;
                const auto key = event->GetBSButtonCode();
                // A typed search ends on the press of Enter, Tab or Escape; the bench acts on Accept's release.
                if (event->QReleased() && (key == Key::kEnter || key == Key::kTab || key == Key::kEscape) &&
                    Now() - g_searchEnded < std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::milliseconds(500)).count()) {
                    const_cast<RE::ButtonEvent*>(event)->disabled = true;
                    return;
                }
                if (event->disabled || !event->QJustPressed() || lists::typing::Active(Target::Workbench)) return;
                bool handled = event->device == RE::INPUT_DEVICE::kGamepad && keybinds::Is(*event, "listSearchKey") && StartSearch(true);
                if (!handled && keybinds::Is(*event, "workbenchCraftableKey") && g_modsMode) {
                    ToggleCraftable();
                    handled = true;
                }
                if (handled) const_cast<RE::ButtonEvent*>(event)->disabled = true;
            }
        };
        Keys g_keys;

        void SetHints(bool searchable, bool mods, bool craftable) {
            std::vector<hintbar::ExtraHint> hints;
            if (searchable && !lists::typing::Active(Target::Workbench))
                hints.push_back({keybinds::KeyName("listSearchKey"), lists::Text("$FusionHUD_Search", "Search"), keybinds::Pad("listSearchKey"), true, 0});
            if (mods)
                hints.push_back({keybinds::KeyName("workbenchCraftableKey"), craftable ? lists::Text("$FusionHUD_LayoutShowAll", "Show all") : lists::Text("$FusionHUD_CraftableOnly", "Craftable Only"),
                                 keybinds::Pad("workbenchCraftableKey"), true, 1});
            constexpr auto press = +[](int index) {
                if (index == 0) StartSearch(false);
                else ToggleCraftable();
            };
            const bool any = !hints.empty();
            buttonbar::SetExtraHints(std::move(hints), any ? press : nullptr, 1);
        }

        bool PerkLocked(const Value& entry) {
            const auto perks = Member(entry, "perkData");
            for (std::uint32_t p = 0; perks.IsArray() && p < perks.GetArraySize(); ++p) {
                Value perk;
                if (perks.GetElement(p, &perk) && Flag(perk, "perkLocked")) return true;
            }
            return false;
        }

        workbench::ModRow ModFlags(const Value& entry) {
            return {.fitted = Number(entry, "equipState") > 0 || Flag(entry, "currentMod"), .looseMod = Flag(entry, "hasLooseMod"),
                    .enabled = Flag(entry, "enabled"), .hasRequired = Flag(entry, "hasRequired"), .perkLocked = PerkLocked(entry)};
        }

        workbench::RowText EntryText(const Value& entry, bool descriptions) {
            auto row = workbench::SplitName(pull::LabelOf(Text(entry, "text")).text);
            if (descriptions) row.subtitle = workbench::JoinSubtitle(row.subtitle, Text(entry, "description"));
            return row;
        }

        // The stock list hides an entry whose filterFlag shares no bit with its itemFilter, and always shows one without.
        // A hidden entry keeps its own flag in fusionFilterFlag (-1: it had none).
        constexpr auto kOwnFlag = "fusionFilterFlag";
        constexpr auto kHeld = "fusionFilterHeld";

        bool HiddenHere(const Value& entry) { return entry.HasMember(kOwnFlag) && Number(entry, "filterFlag", -1) == 0; }

        void Hide(Value& entry) {
            if (!entry.HasMember(kOwnFlag)) {
                Value own{-1};
                if (entry.HasMember("filterFlag")) entry.GetMember("filterFlag", &own);
                entry.SetMember(kOwnFlag, own);
            }
            entry.SetMember("filterFlag", Value{0});
        }

        void Unhide(Value& entry) {
            Value own;
            if (entry.GetMember(kOwnFlag, &own)) entry.SetMember("filterFlag", own);
        }

        std::optional<std::uint32_t> OwnFlag(const Value& entry) {
            const double own = Number(entry, entry.HasMember(kOwnFlag) ? kOwnFlag : "filterFlag", -1);
            if (own == -1 || (!entry.HasMember(kOwnFlag) && !entry.HasMember("filterFlag"))) return std::nullopt;
            return static_cast<std::uint32_t>(static_cast<std::int64_t>(own));
        }

        struct FilterInputs {
            std::string query;
            bool craftable{}, descriptions{};
            ListMode mode{};
            double itemFilter{};
            std::uint32_t size{};
            bool operator==(const FilterInputs&) const = default;
        };
        FilterInputs g_lastPass;
        std::int64_t g_nextPass{};
        constexpr auto kPassed = "fusionFilterPassed";  // on the first and last entry: a rebuilt list lacks it

        // Hides what the search and the craftable filter leave out through the stock list's own filter, so the entry
        // indices the engine reads for the selection and the build stay its own.
        void Filter(RE::ExamineMenu& menu, Value& list, ListMode mode, const BenchOptions& options, bool descriptions) {
            auto filterer = Member(list, "filterer");
            if (mode != g_lastMode || (mode == ListMode::Inventory && Number(filterer, "itemFilter") != g_lastItemFilter)) {
                lists::typing::Stop(Target::Workbench);
                SetQuery({});
                g_lastMode = mode;
                g_lastItemFilter = Number(filterer, "itemFilter");
            }
            const auto query = options.search ? Query() : std::string{};
            const bool craftable = mode == ListMode::Mods && CraftableOnly(options);
            const bool active = mode != ListMode::Other && (!query.empty() || craftable);
            Value entries;
            if ((!active && g_hiddenEntries.empty()) || !list.GetMember("entryList", &entries) || !entries.IsArray()) return;
            if (active && mode == ListMode::Mods && Number(filterer, "itemFilter") == 0) {
                // Mod entries carry no filterFlag and their list no itemFilter: one matching every bit lets an entry this
                // filter shows again pass.
                filterer.SetMember("itemFilter", Value{-1});
                if (auto own = Member(menu.modChoiceList, "filterer"); own.IsObject()) own.SetMember("itemFilter", Value{-1});
            }
            const auto filter = static_cast<std::uint32_t>(static_cast<std::int64_t>(Number(filterer, "itemFilter")));
            const auto size = entries.GetArraySize();
            const auto passed = [&](std::uint32_t i) {
                Value entry;
                return entries.GetElement(i, &entry) && entry.IsObject() && Flag(entry, kPassed);
            };
            FilterInputs inputs{query, craftable, descriptions, mode, Number(filterer, "itemFilter"), size};
            // shortcut: an entry the engine edits in place (craftable after a build) is re-checked within half a second;
            // hook the list's InvalidateData if that lag shows.
            if (inputs == g_lastPass && (size == 0 || (passed(0) && passed(size - 1))) && Now() < g_nextPass) return;
            g_lastPass = std::move(inputs);
            g_nextPass = Now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::milliseconds(500)).count();
            for (const auto i : {0u, size - 1}) {
                Value entry;
                if (size && entries.GetElement(i, &entry) && entry.IsObject()) entry.SetMember(kPassed, Value{true});
            }
            const auto visible = std::make_unique<bool[]>(size);
            bool changed = false;
            // Rebuilt from this list each pass: a list the bench rebuilt (after each craft) leaves its old entries behind.
            std::vector<Value> held;
            for (std::uint32_t i = 0; i < size; ++i) {
                Value entry;
                if (!entries.GetElement(i, &entry) || !entry.IsObject()) continue;
                if (Flag(entry, kHeld)) held.push_back(entry);
                const auto own = OwnFlag(entry);
                if (own && (*own & filter) == 0) continue;
                const auto text = query.empty() ? workbench::RowText{} : EntryText(entry, descriptions);
                const bool want = !active || workbench::Shown(text.name + " " + text.subtitle, query, craftable, craftable ? ModFlags(entry) : workbench::ModRow{});
                visible[i] = want;
                const bool hidden = HiddenHere(entry);
                if (want && hidden) Unhide(entry);
                else if (!want && !hidden) {
                    Hide(entry);
                    if (!Flag(entry, kHeld)) {
                        entry.SetMember(kHeld, Value{true});
                        held.push_back(entry);
                    }
                } else continue;
                changed = true;
            }
            g_hiddenEntries = std::move(held);
            if (!active) {
                for (auto& entry : g_hiddenEntries) {
                    Unhide(entry);
                    entry.SetMember(kHeld, Value{false});
                }
                g_hiddenEntries.clear();
            }
            if (!changed) return;
            // The stock reselects by row clip after InvalidateData; the entry the player had is the one to keep.
            Value restore;
            list.GetMember("restoreListIndex", &restore);
            list.SetMember("restoreListIndex", Value{false});
            list.Invoke("InvalidateData");
            list.SetMember("restoreListIndex", restore);
            const std::span<const bool> shown(visible.get(), size);
            const auto selected = static_cast<std::int64_t>(Number(list, "selectedIndex", -1));
            if (selected < 0 || selected >= static_cast<std::int64_t>(size) || !shown[static_cast<std::size_t>(selected)]) {
                const auto next = workbench::Reselect(shown, static_cast<std::size_t>(std::max<std::int64_t>(selected, 0)));
                list.SetMember("selectedIndex", Value{next ? static_cast<int>(*next) : -1});
            } else {
                const auto rank = static_cast<std::size_t>(std::count(shown.begin(), shown.begin() + selected, true));
                const auto scroll = static_cast<std::size_t>(Number(list, "scrollPosition"));
                const auto to = workbench::ScrollTo(rank, scroll, static_cast<std::size_t>(Number(list, "numListItems")));
                if (to != scroll) list.SetMember("scrollPosition", Value{static_cast<std::uint32_t>(to)});
            }
        }

        // Main thread; the bench's movie owns the clips.
        struct ExtraCard {
            Value clip, loader;
            std::uint32_t perk{};
        };
        const void* g_cardMovie{};
        Value g_cardHolder;
        std::vector<ExtraCard> g_cards;

        void HideExtraCards() {
            if (g_cardHolder.IsDisplayObject()) g_cardHolder.SetMember("visible", Value{false});
        }

        void DropExtraCards() {
            g_cards.clear();
            g_cardHolder = Value{};
            g_cardMovie = nullptr;
        }

        // shortcut: the backdrop is a flat fill of the stock card's shade (the HUD colour / fShadedBackgroundDimFactor,
        // through the movie's colour filter), not the stock shader's own background; match it to a stock card in game.
        ExtraCard MakeCard(Scaleform::GFx::Movie& movie, const Box& local, const Value& stockLoader) {
            ExtraCard card;
            Value backdrop, graphics;
            movie.CreateObject(&card.clip, "flash.display.MovieClip");
            movie.CreateObject(&card.loader, "PerkLoaderClip");
            movie.CreateObject(&backdrop, "flash.display.Shape");
            if (!card.clip.IsDisplayObject() || !card.loader.IsDisplayObject() || !backdrop.IsDisplayObject()) return {};
            if (backdrop.GetMember("graphics", &graphics) && graphics.IsObject()) {
                const auto* dim = RE::GetINISetting("fShadedBackgroundDimFactor:Interface");
                const double factor = dim && dim->GetFloat() > 1 ? dim->GetFloat() : 1;
                const auto grey = static_cast<std::uint32_t>(std::lround(255 / factor));
                const Value fill[2]{Value{grey << 16 | grey << 8 | grey}, Value{1.0}};
                const Value rect[4]{Value{local.x}, Value{local.y}, Value{local.width}, Value{local.height}};
                graphics.Invoke("beginFill", nullptr, fill, 2);
                graphics.Invoke("drawRect", nullptr, rect, 4);
                graphics.Invoke("endFill");
            }
            card.clip.Invoke("addChild", nullptr, &backdrop, 1);
            if (stockLoader.IsDisplayObject())
                for (const auto* name : {"x", "y", "scaleX", "scaleY"}) card.loader.SetMember(name, Member(stockLoader, name));
            // ExamineMenu.UpdatePerks' scale for the stock cards' Vault Boys.
            card.loader.SetMember("clipScale", Value{0.39});
            card.clip.Invoke("addChild", nullptr, &card.loader, 1);
            g_cardHolder.Invoke("addChild", nullptr, &card.clip, 1);
            return card;
        }

        std::vector<screens::PerkCard> ExtraPerkCards(RE::ExamineMenu& menu, const Value& root, bool fo76, int setting) {
            const auto perks = Member(Member(menu.modChoiceList, "selectedEntry"), "perkData");
            const int count = perks.IsArray() ? workbench::PerkCards(setting, perks.GetArraySize()) : 0;
            auto first = Member(menu.menuObj, "PerkPanel0_mc"), second = Member(menu.menuObj, "PerkPanel1_mc");
            const auto local = Bounds(first, first), secondLocal = Bounds(second, second);
            const auto a = Bounds(first, root), b = Bounds(second, root);
            // The fo76 screen places the stock cards too, at any count.
            if ((!fo76 && count <= workbench::kStockPerkCards) || !local || !secondLocal || !a || !b || !menu.uiMovie) {
                HideExtraCards();
                return {};
            }
            const auto stage = [](const Box& box) {
                return workbench::Box{static_cast<float>(box.x * kStageScale), static_cast<float>(box.y * kStageScale),
                                      static_cast<float>(box.width * kStageScale), static_cast<float>(box.height * kStageScale)};
            };
            auto one = stage(*a), two = stage(*b);
            if (fo76) {
                // From the panels' top down to the hint bar.
                one.y = 519.7F;
                one.w = std::max(one.w, two.w);
                one.h = std::max(one.h, two.h);
                two.y = one.y + one.h + 10.0F;
            }
            const int placed = std::max(count, workbench::kStockPerkCards);
            const auto places = fo76 ? workbench::PerkCardPlaces(one, two, placed, {1625.0F, 519.7F, 285.0F, 480.0F})
                                     : workbench::PerkCardsAbove(one, two, placed, kPerkCardsTop);
            if (places.boxes.size() != static_cast<std::size_t>(placed)) return {};
            const double scale = Number(first, "scaleX", 1) * places.scale;
            const auto origin = [&](const workbench::Box& box, const Box& bounds) {
                return std::pair{box.x / kStageScale - bounds.x * scale, box.y / kStageScale - bounds.y * scale};
            };
            if (fo76) {
                const auto [x0, y0] = origin(places.boxes[0], *local);
                const auto [x1, y1] = origin(places.boxes[1], *secondLocal);
                Pin(menu, "PerkPanel0_mc", x0 * kStageScale, y0 * kStageScale, scale);
                Pin(menu, "PerkPanel1_mc", x1 * kStageScale, y1 * kStageScale, scale);
            }
            if (count <= workbench::kStockPerkCards) {
                HideExtraCards();
                return {};
            }
            if (g_cardMovie != menu.uiMovie.get()) {
                DropExtraCards();
                g_cardMovie = menu.uiMovie.get();
            }
            if (!g_cardHolder.IsDisplayObject()) {
                menu.uiMovie->CreateObject(&g_cardHolder, "flash.display.MovieClip");
                if (!g_cardHolder.IsDisplayObject()) return {};
                menu.menuObj.Invoke("addChild", nullptr, &g_cardHolder, 1);
            }
            g_cardHolder.SetMember("visible", Value{true});
            const auto part = [&](const char* name) {
                auto clip = Member(first, name);
                return Bounds(clip, first);
            };
            const auto requirementPart = part("Requires_tf"), namePart = part("PerkName_tf"), lockPart = part("PerkLock_mc");
            const auto stockLoader = Member(first, "PerkLoaderClip_mc");
            const float k = static_cast<float>(scale * kStageScale);
            std::vector<screens::PerkCard> cards;
            for (int i = workbench::kStockPerkCards; i < count; ++i) {
                const auto at = static_cast<std::size_t>(i - workbench::kStockPerkCards);
                if (at >= g_cards.size()) g_cards.push_back(MakeCard(*menu.uiMovie, *local, stockLoader));
                auto& card = g_cards[at];
                Value perk;
                if (!card.clip.IsDisplayObject() || !perks.GetElement(static_cast<std::uint32_t>(i), &perk)) continue;
                if (const auto id = static_cast<std::uint32_t>(Number(perk, "perkID")); id != card.perk) {
                    card.perk = id;
                    const auto path = std::format("Components/Vaultboys/Perks/PerkClip_{:x}", id);
                    const Value url{path.c_str()};
                    card.loader.Invoke("SWFLoad", nullptr, &url, 1);
                }
                const auto& box = places.boxes[static_cast<std::size_t>(i)];
                const auto [x, y] = origin(box, *local);
                card.clip.SetMember("x", Value{x});
                card.clip.SetMember("y", Value{y});
                card.clip.SetMember("scaleX", Value{scale});
                card.clip.SetMember("scaleY", Value{scale});
                card.clip.SetMember("visible", Value{true});
                const auto inCard = [&](const std::optional<Box>& rect) {
                    if (!rect) return screens::StageRect{};
                    return screens::StageRect{box.x + static_cast<float>(rect->x - local->x) * k, box.y + static_cast<float>(rect->y - local->y) * k,
                                              box.x + static_cast<float>(rect->x + rect->width - local->x) * k,
                                              box.y + static_cast<float>(rect->y + rect->height - local->y) * k};
                };
                const auto rank = static_cast<int>(Number(perk, "perkRank"));
                cards.push_back({.name = Text(perk, "perkName"),
                                 .requirement = rank > 0 ? std::format("{} {}", lists::Text("$Req:", "Req:"), rank) : std::string{},
                                 .locked = Flag(perk, "perkLocked"),
                                 .box = {box.x, box.y, box.x + box.w, box.y + box.h},
                                 .nameBox = inCard(namePart),
                                 .requirementBox = inCard(requirementPart),
                                 .lockBox = inCard(lockPart)});
            }
            for (auto at = static_cast<std::size_t>(count - workbench::kStockPerkCards); at < g_cards.size(); ++at)
                if (g_cards[at].clip.IsDisplayObject()) g_cards[at].clip.SetMember("visible", Value{false});
            return cards;
        }

        void Restore(RE::ExamineMenu* menu) {
            g_searchable = g_modsMode = false;
            buttonbar::SetExtraHints({}, nullptr, 1);
            HideExtraCards();
            if (fusionui::IsOpen(g_overlay)) fusionui::Close(g_overlay);
            EndFo76Layout(menu);
            if (!std::exchange(g_hidden, false)) return;
            cursor::Cover(cursor::kList, false);
            if (!menu) return;
            if (auto list = StockList(*menu); list.IsDisplayObject()) SetRowsAlpha(list, 1.0);
            if (auto right = RightList(*menu); std::exchange(g_rightHidden, false) && right.IsDisplayObject()) SetRowsAlpha(right, 1.0);
        }

        bool Blocked() {
            // The native boxes draw above the list, so it stays; only a stock box would sit under it.
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() ||
                   (menurefs::IsOpen<RE::MessageBoxMenu>() && !messagebox::Showing()) ||
                   (menurefs::IsOpen<RE::ExamineConfirmMenu>() && !messagebox::ExamineConfirmShowing());
        }

        screens::WorkbenchRow ReadRow(const Value& entry, Value& border, const Value& root, bool selected, bool descriptions) {
            screens::WorkbenchRow row{.selected = selected};
            Value bounds;
            Value target = root;
            if (border.IsDisplayObject() && border.Invoke("getBounds", &bounds, &target, 1) && bounds.IsObject()) {
                row.top = static_cast<float>(Number(bounds, "y")) * kStageScale;
                row.height = static_cast<float>(Number(bounds, "height")) * kStageScale;
            }
            auto text = Text(entry, "text");
            // A requirement row: InvListEntry adds what the player has of what it needs.
            const double have = Number(entry, "accountedFor", -1), need = Number(entry, "requiredCount", -1);
            const bool requirement = have >= 0 && need >= 0;
            if (requirement) text = std::format("{} {}/{}", itemsorter::Stripped(text), have, need);
            const auto label = pull::LabelOf(text);
            auto split = workbench::SplitName(label.text);
            row.subtitle = descriptions ? workbench::JoinSubtitle(split.subtitle, Text(entry, "description")) : std::move(split.subtitle);
            auto& item = row.item;
            item.name = std::move(split.name);
            item.count = static_cast<int>(Number(entry, "count", 1));
            item.equipped = Number(entry, "equipState") > 0;
            item.favorite = Flag(entry, "favorite");
            // ModListEntry's taggedIcon_mc: a requirement tagged for search; the mod list keeps its own flag, which T toggles.
            item.tagged = Flag(entry, "taggedForSearch") || Flag(entry, "modTaggedForSearch");
            const auto mark = itemmark::Merge(label.stars, label.unique, 0, false, Flag(entry, "isLegendary"));
            item.unique = mark.unique;
            item.legendaryStars = mark.stars;
            // InvListEntry fades a row's text unless it is enabled, has what it needs or is equipped.
            // A requirement row carries neither flag: it is met when the player has enough.
            item.disabled = requirement ? have < need : !(Flag(entry, "enabled") || Flag(entry, "hasRequired") || item.equipped);
            return row;
        }

        // ExamineMenu::CreateModdedInventoryItem reads entry i as stackedEntries[i].
        struct Stacks {
            std::vector<std::optional<RE::BGSInventoryItem>> items;  // lists::ItemCopy's
            std::vector<std::uint32_t> indices;
            std::vector<lists::Stats> stats;
        };
        Stacks ReadStacks(RE::ExamineMenu& menu, std::uint32_t entries, bool columns) {
            Stacks out;
            auto& inventory = menu.invInterface;
            if (inventory.entriesInvalid || entries != inventory.stackedEntries.size()) return out;
            out.items.resize(entries);
            out.indices.resize(entries);
            out.stats.resize(entries);
            for (std::uint32_t i = 0; i < entries; ++i) {
                const auto& entry = inventory.stackedEntries[i];
                auto item = lists::ItemCopy(entry.invHandle.id);
                if (!item || entry.stackIndex.empty()) continue;
                out.indices[i] = reinterpret_cast<const RE::BSTSmallArray<std::uint16_t, 4>&>(entry.stackIndex)[0];
                if (columns) out.stats[i] = lists::StackStats(*item, out.indices[i], std::nullopt, menu.uiMovie.get());
                out.items[i] = std::move(item);
            }
            return out;
        }

        void AddCells(screens::Item& item, const lists::Stats& stats, std::span<const lists::Sort> columns) {
            for (const auto column : columns)
                item.cells.push_back(column == lists::Sort::Ratio ? fusionui::core::inventory::ValuePerWeight(static_cast<int>(stats.value), stats.weight)
                                                                  : lists::Cell(stats, column));
        }

        void Decorate(screens::Item& item, const Stacks& stacks, std::size_t at, std::span<const lists::Sort> columns,
                      const lists::Options& options, RE::ExamineMenu& menu) {
            if (at >= stacks.items.size() || !stacks.items[at] || !stacks.items[at]->object) return;
            const auto& source = *stacks.items[at];
            auto* object = source.object;
            const auto* stack = source.stackData.get();
            for (auto index = stacks.indices[at]; stack && index; --index) stack = stack->nextStack.get();
            const auto* extra = stack ? stack->extra.get() : nullptr;
            item.locked = itemlocks::Locked(object, extra);
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), object, extra, menu.inventorySource.get().get(), nullptr,
                                                stacks.indices[at], 0, FUSIONHUD_LIST_WORKBENCH};
            const auto provided = pull::ItemRowOf(subject);
            const auto mark = itemmark::Merge(item.legendaryStars, item.unique, provided.stars, provided.unique);
            item.legendaryStars = mark.stars;
            item.unique = mark.unique;
            if (object->Is(RE::ENUM_FORM_ID::kKEYM)) item.name = lists::KeyName(item.name, RE::TESFullName::GetFullName(*object));
            if (!options.enabled) return;
            if (options.icons) {
                // [ItemSorter]: SplitName already drops the row's tag; the stack's own name still carries it.
                const char* shown = source.GetDisplayFullName(stacks.indices[at]);
                const auto sorted = itemsorter::Of(object, shown ? shown : "");
                const auto tag = provided.art.empty() ? itemsorter::IconKey(object, sorted) : std::string{};
                if (!tag.empty()) item.iconRuns = itemicons::Find(tag).runs;
                else if (const auto icon = provided.art.empty() ? std::nullopt : pull::IconFor(provided.art); icon && !icon->pending) item.iconRuns = icon->runs;
                else item.iconRuns = itemicons::StackRuns(*object, extra);
                item.iconTint = options.iconColors ? itemtint::OfGlyph(itemsorter::GlyphOf(object, sorted)) : 0;
            }
            if (options.enabled) AddCells(item, stacks.stats[at], columns);
        }

        struct ListRows {
            Value entries;
            std::vector<screens::WorkbenchRow> rows;
            std::vector<std::size_t> indices;
            float x{}, width{};
        };
        std::optional<ListRows> ReadRows(Value& list, Value& root, bool descriptions = false) {
            ListRows out;
            if (!list.IsDisplayObject() || !list.GetMember("entryList", &out.entries) || !out.entries.IsArray()) return std::nullopt;
            const auto selected = static_cast<std::int64_t>(Number(list, "selectedIndex", -1));
            const auto count = static_cast<std::uint32_t>(Number(list, "numListItems"));
            for (std::uint32_t i = 0; i < count; ++i) {
                Value row, entry, border;
                const Value index{i};
                if (!list.Invoke("GetClipByIndex", &row, &index, 1) || !row.IsDisplayObject() || !Flag(row, "visible")) continue;
                const auto itemIndex = static_cast<std::int64_t>(Number(row, "itemIndex", -1));
                if (itemIndex < 0 || !out.entries.GetElement(static_cast<std::uint32_t>(itemIndex), &entry) || !entry.IsObject() ||
                    !row.GetMember("border", &border))
                    continue;
                out.rows.push_back(ReadRow(entry, border, root, itemIndex == selected, descriptions));
                out.indices.push_back(static_cast<std::size_t>(itemIndex));
                if (out.rows.size() == 1)
                    if (const auto box = Bounds(border, root)) {
                        out.x = static_cast<float>(box->x) * kStageScale;
                        out.width = static_cast<float>(box->width) * kStageScale;
                    }
            }
            return out;
        }

        void AddUnlistedEffects(RE::ExamineMenu& menu, ListRows& list) {
            auto& rows = list.rows;
            if (rows.empty()) return;
            std::vector<std::string> names;
            for (std::uint32_t i = 0; i < list.entries.GetArraySize(); ++i)
                if (Value entry; list.entries.GetElement(i, &entry)) names.push_back(Text(entry, "text"));
            std::vector<Effect> effects;
            for (auto& effect : pull::InspectItemOf(Subject(menu)).effects) effects.push_back({std::move(effect.name), {}, effect.stars});
            const float pitch = rows.size() > 1 ? rows[1].top - rows[0].top : rows[0].height + 1.6F;
            for (auto& line : UnlistedEffects(names, effects)) {
                screens::WorkbenchRow row{.top = rows.back().top + pitch, .height = rows.back().height};
                if (row.top + row.height > screens::kWorkbenchRightRows.y1) break;
                row.item.name = std::move(line.text);
                row.item.legendaryStars = line.stars;
                rows.push_back(std::move(row));
            }
        }

        std::string Trimmed(std::string text) {
            while (!text.empty() && (text.back() == ':' || std::isspace(static_cast<unsigned char>(text.back())))) text.pop_back();
            return text;
        }

        void AddLines(std::string_view text, std::vector<screens::Effect>& lines) {
            for (const auto part : std::views::split(text, '\n')) {
                auto line = Trimmed(std::string(std::string_view(part.begin(), part.end())));
                if (const auto start = line.find_first_not_of(" \r\t"); start != std::string::npos) lines.push_back({line.substr(start)});
            }
        }

        // A mod list's entries carry perkData (ExamineMenu.UpdatePerks); a mod is unlocked when none of its perks is locked.
        std::optional<std::pair<int, int>> UnlockedMods(const Value& entries) {
            if (!entries.IsArray()) return std::nullopt;
            int unlocked = 0, total = 0;
            for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                Value entry;
                if (!entries.GetElement(i, &entry)) continue;
                if (!Member(entry, "perkData").IsArray()) return std::nullopt;
                ++total;
                unlocked += PerkLocked(entry) ? 0 : 1;
            }
            return total > 0 ? std::optional{std::pair{unlocked, total}} : std::nullopt;
        }

        // The fo76 style's frame round the lists: the item's name and lines over the preview, the panels' headers (the
        // stock bracket labels), the unlock count of the mod list in view and the mode's corner plate.
        screens::WorkbenchLayout Layout(RE::ExamineMenu& menu, const ListRows& centre, bool inventory, bool modsMode,
                                        const std::optional<ListRows>& right) {
            screens::WorkbenchLayout layout;
            const auto& obj = menu.menuObj;
            if (!menu.textEntry) {
                const auto title = pull::LabelOf(Text(Member(obj, "ItemName_tf"), "text"));
                layout.title = itemsorter::Of(nullptr, title.text).name;
                layout.stars = title.stars;
            }
            AddLines(Text(Member(obj, "LegendaryItemDescription_tf"), "text"), layout.lines);
            AddLines(Text(Member(Member(obj, "ModDescriptionBase_mc"), "ModDescription_tf"), "text"), layout.lines);
            const auto centreMods = UnlockedMods(centre.entries);
            const auto mods = centreMods ? centreMods : right ? UnlockedMods(right->entries) : std::nullopt;
            const char* bracket = inventory ? "InventoryBracketBase_mc" : centreMods ? "ModBracketBase_mc" : "ModSlotBracketBase_mc";
            layout.corner = std::string_view{menu.menuName.c_str()} == "CookingMenu" ? lists::Text("$CRAFT", "Craft") : lists::Text("$MODIFY", "Modify");
            layout.header = Trimmed(Text(Member(Member(obj, bracket), "Label_tf"), "text"));
            if (layout.header.empty()) layout.header = layout.corner;
            // KnownModsInfo_tf, hidden while crafting.
            if (mods && std::string_view{menu.menuName.c_str()} != "CookingMenu") layout.unlocked = std::format("{} [{}/{}]", lists::Text("$FusionHUD_ModsUnlocked", "Mods Unlocked"), mods->first, mods->second);
            layout.rightHeader = Trimmed(Text(Member(Member(obj, "ModSlotBase_mc"), "SlotsLabel_tf"), "text"));
            layout.rightX = screens::kWorkbenchRightRows.x0;
            layout.rightWidth = screens::kWorkbenchRightRows.x1 - screens::kWorkbenchRightRows.x0;
            if (right)
                for (std::size_t i = 0; i < right->rows.size(); ++i) {
                    auto row = right->rows[i];
                    row.top = screens::kWorkbenchRightRows.y0 + screens::kWorkbenchRowPitch * static_cast<float>(i);
                    row.height = screens::kWorkbenchRowPitch;
                    if (row.top + row.height > screens::kWorkbenchRightRows.y1) break;
                    layout.rightRows.push_back(std::move(row));
                }
            // The selected mod's or recipe's required perks follow its components, a locked one in the unavailable colour.
            const auto perks = modsMode ? Member(Member(menu.modChoiceList, "selectedEntry"), "perkData") : Value{};
            for (std::uint32_t p = 0; perks.IsArray() && p < perks.GetArraySize(); ++p) {
                Value perk;
                const float top = screens::kWorkbenchRightRows.y0 + screens::kWorkbenchRowPitch * static_cast<float>(layout.rightRows.size());
                if (!perks.GetElement(p, &perk) || top + screens::kWorkbenchRowPitch > screens::kWorkbenchRightRows.y1) continue;
                const auto rank = static_cast<int>(Number(perk, "perkRank"));
                screens::WorkbenchRow row{.top = top, .height = screens::kWorkbenchRowPitch};
                row.item.name = rank > 0 ? std::format("{} {}", Text(perk, "perkName"), rank) : Text(perk, "perkName");
                row.item.disabled = Flag(perk, "perkLocked");
                layout.rightRows.push_back(std::move(row));
            }
            return layout;
        }

        // Levels the right list's rows with the centre list's, from the line nearest the stock place: FO4 moves the list down
        // under a mod's description. A list that would not fit (another mod's menu) stays where it is.
        void Level(std::vector<screens::WorkbenchRow>& right, const std::vector<screens::WorkbenchRow>& centre, std::size_t lines) {
            if (right.empty() || centre.empty()) return;
            const float top = centre.front().top, height = centre.front().height;
            const float pitch = centre.size() > 1 ? centre[1].top - top : height;
            if (pitch <= 0) return;
            const float first = std::max(0.0F, std::round((right.front().top - top) / pitch));
            if (first + static_cast<float>(right.size()) > static_cast<float>(lines + 1)) return;
            for (std::size_t i = 0; i < right.size(); ++i) {
                right[i].top = top + pitch * (first + static_cast<float>(i));
                right[i].height = height;
            }
        }

        workbench::Made MadeKind(const RE::TESBoundObject* object) {
            if (!object) return workbench::Made::Other;
            if (object->Is(RE::ENUM_FORM_ID::kALCH)) return workbench::Made::Aid;
            if (object->Is(RE::ENUM_FORM_ID::kWEAP)) return workbench::Made::Weapon;
            return object->Is(RE::ENUM_FORM_ID::kARMO) ? workbench::Made::Armor : workbench::Made::Other;
        }

        // List entry i is modChoiceArray[i].
        std::vector<lists::Sort> DecorateRecipes(RE::ExamineMenu& menu, ListRows& read, const lists::Options& options) {
            const auto& choices = menu.modChoiceArray;
            if (!options.enabled || choices.size() != read.entries.GetArraySize()) return {};
            std::vector<const RE::TESBoundObject*> made(choices.size());
            std::vector<workbench::Made> kinds(choices.size());
            for (std::uint32_t i = 0; i < choices.size(); ++i) {
                // The union holds the recipe's object at a recipe bench.
                const auto* created = choices[i].recipe ? choices[i].recipe->createdItem : nullptr;
                made[i] = created ? created->As<RE::TESBoundObject>() : choices[i].object;
                kinds[i] = MadeKind(made[i]);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto columns = workbench::Columns(workbench::Majority(kinds), player != nullptr, options.columns);
            for (std::size_t r = 0; r < read.rows.size(); ++r) {
                const auto* object = read.indices[r] < made.size() ? made[read.indices[r]] : nullptr;
                if (!object) continue;
                auto stats = lists::FormStats(*object, nullptr);
                const auto aid = lists::AidEffects(object);
                stats.health = aid.health;
                stats.rads = aid.rads;
                if (player) stats.count = player->GetInventoryObjectCount(object);
                AddCells(read.rows[r].item, stats, columns);
            }
            return columns;
        }

        void CoverForRepair(RE::ExamineMenu& menu) {
            const bool cover = fusionhud::repair::Showing() && !menu.inspectMode && menu.menuObj.IsObject();
            const bool changed = cover != g_repairCovered;
            if (!cover && !changed) return;
            g_repairCovered = cover;
            // The window reads keys itself; the bench would also move its selection on the arrows under it.
            if (changed) {
                if (cover) g_repairInput = menu.inputEventHandlingEnabled;
                else menu.inputEventHandlingEnabled = g_repairInput;
            }
            if (cover) menu.inputEventHandlingEnabled = false;
            // Every frame while covered: the fo76 layout's decor pass and the stock mode code set these alphas too.
            for (std::size_t i = 0; i < kRepairCovered.size(); ++i)
                if (auto clip = Member(menu.menuObj, kRepairCovered[i]); clip.IsDisplayObject()) {
                    if (cover && changed) g_repairAlpha[i] = Number(clip, "alpha", 1.0);
                    clip.SetMember("alpha", Value{cover ? 0.0 : g_repairAlpha[i]});
                }
        }

        void Refresh(RE::ExamineMenu& menu) {
            CoverForRepair(menu);
            // A confirm sits over the lists: a row the mouse crosses on the way to its buttons would roll the selection
            // over, and the bench builds or scraps whatever is selected when it is answered.
            if (menu.menuObj.IsObject())
                menu.menuObj.SetMember("mouseChildren",
                                       Value{!fusionhud::repair::Showing() && !menurefs::IsOpen<RE::ExamineConfirmMenu>() && !menurefs::IsOpen<RE::MessageBoxMenu>()});
            auto list = StockList(menu);
            // The list clip also shows the mod slots; only the inventory's own list object reports an entry.
            Value selectedEntry;
            const bool inventory = menu.itemList.IsObject() && menu.itemList.GetMember("selectedEntry", &selectedEntry) &&
                                   selectedEntry.IsObject();
            // Every style draws every mode's lists; the fo76 style also its own bench screen round them.
            const bool fo76 = style::Family() == fusionui::modern::theme::Family::Fallout76;
            ThemeMenuColors(menu, Enabled() ? g_ink.load() : 0);
            const auto bench = ReadOptions();
            const auto mode = Enabled() && list.IsDisplayObject() ? Mode(menu) : ListMode::Other;
            const bool descriptions = bench.modSubtitles && mode == ListMode::Mods && !Cooking(menu);
            if (list.IsDisplayObject()) Filter(menu, list, mode, bench, descriptions);
            Value root;
            if (!Enabled() || menu.inspectMode || !list.IsDisplayObject() || Blocked() || !menu.uiMovie ||
                !menu.uiMovie->GetVariable(&root, "root")) {
                Restore(&menu);
                return;
            }
            if (!fo76) EndFo76Layout(&menu);
            else {
                g_fo76Layout = true;
                Place(menu, root, "InventoryBase_mc", "InventoryList_mc", screens::kWorkbenchCentreRows, descriptions ? kFo76TallRowPitch : kFo76RowPitch);
                Place(menu, root, "ModSlotBase_mc", "ModSlotList_mc", screens::kWorkbenchRightRows);
                Pin(menu, "PerkPanel0_mc", 1643.8, 574.4, 0.795);
                Pin(menu, "PerkPanel1_mc", 1643.8, 755.9, 0.795);
            }
            const auto query = bench.search && mode != ListMode::Other ? Query() : std::string{};
            const bool searching = lists::typing::Active(Target::Workbench);
            const bool craftable = mode == ListMode::Mods && CraftableOnly(bench);
            auto read = ReadRows(list, root, descriptions);
            if (!read || (read->rows.empty() && !fo76 && query.empty() && !searching && !craftable)) {
                Restore(&menu);
                return;
            }
            g_searchable = bench.search && mode != ListMode::Other;
            g_modsMode = mode == ListMode::Mods;
            g_craftableShown = craftable;
            SetHints(g_searchable, g_modsMode, craftable);
            View view;
            const auto options = lists::Settings();
            const auto stacks = inventory ? ReadStacks(menu, read->entries.GetArraySize(), options.enabled) : Stacks{};
            const auto made = std::ranges::any_of(stacks.stats, [](const lists::Stats& row) { return row.damage >= 0; }) ? workbench::Made::Weapon : workbench::Made::Armor;
            auto columns = workbench::Columns(made, false, options.columns);
            if (inventory)
                for (std::size_t i = 0; i < read->rows.size(); ++i) Decorate(read->rows[i].item, stacks, read->indices[i], columns, options, menu);
            else if (mode == ListMode::Mods && Cooking(menu)) columns = DecorateRecipes(menu, *read, options);
            auto right = RightList(menu);
            auto rightRows = ReadRows(right, root);
            // The right list is read-only at every bench: FO4 turns its selection off, but not at the recipe benches.
            if (rightRows)
                for (auto& row : rightRows->rows) row.selected = false;
            if (inventory && rightRows && workbenches::IsExamineMenu(menu)) AddUnlistedEffects(menu, *rightRows);
            if (fo76) view.layout = Layout(menu, *read, inventory, mode == ListMode::Mods, rightRows);
            else if (rightRows && !rightRows->rows.empty()) {
                Level(rightRows->rows, read->rows, static_cast<std::size_t>(Number(list, "numListItems")));
                view.rightRows = std::move(rightRows->rows);
                view.rightX = rightRows->x;
                view.rightWidth = rightRows->width;
            }
            if (inventory && benchAlternate && workbenches::IsExamineMenu(menu)) {
                auto& rows = view.layout ? view.layout->rightRows : view.rightRows;
                if (view.layout) {
                    view.layout->corner = benchView.corner;
                    view.layout->rightHeader = benchView.header;
                }
                const float first = view.layout || rows.empty() ? 564.6F : rows.front().top;
                const float height = view.layout || rows.empty() ? 33.4F : rows.front().height;
                rows.clear();
                const auto step = (std::min)(height + 1.6F, (screens::kWorkbenchRightRows.y1 - first) /
                    static_cast<float>((std::max)(std::size_t{1}, benchView.rows.size())));
                for (const auto& line : benchView.rows) {
                    auto& row = rows.emplace_back();
                    row.top = first + step * static_cast<float>(rows.size() - 1);
                    row.height = (std::min)(height, step);
                    row.item.name = line.name;
                    row.item.disabled = line.missing;
                    row.item.tagged = line.tagged;
                }
            }
            // The fo76 style's panel rows take its own width; the stock rows' boxes are wider than the panel.
            view.x = fo76 ? screens::kWorkbenchCentreRows.x0 : read->x;
            view.width = fo76 ? screens::kWorkbenchCentreRows.x1 - screens::kWorkbenchCentreRows.x0 : read->width;
            if (!read->indices.empty()) {
                view.moreAbove = read->indices.front() > 0;
                view.moreBelow = read->indices.back() + 1 < read->entries.GetArraySize();
            }
            view.rows = std::move(read->rows);
            // Not inspectModeState: FO4 never sets kSelectNewMod.
            if (mode == ListMode::Mods) view.modEffects = HighlightedModEffects(menu);
            if (std::ranges::any_of(view.rows, [](const auto& row) { return !row.item.cells.empty(); }))
                for (const auto column : columns) view.headings.emplace_back(lists::ColumnLabel(column, options.names));
            if (options.enabled) {
                view.iconScale = options.iconScale;
                view.dividers = options.dividers;
            }
            if (fo76) view.headingTop = screens::kWorkbenchCentreRows.y0 - 16.0F * kStageScale;
            else if (!view.rows.empty()) view.headingTop = view.rows.front().top - 16.0F * kStageScale;
            else if (auto border = Member(list, "border"); const auto box = Bounds(border, root)) {
                view.x = static_cast<float>(box->x) * kStageScale;
                view.width = static_cast<float>(box->width) * kStageScale;
                view.headingTop = static_cast<float>(box->y) * kStageScale;
            }
            if (craftable) view.title = lists::Text("$FusionHUD_CraftableOnly", "Craftable Only");
            if (craftable && view.rows.empty()) view.notice = lists::Text("$FusionHUD_NothingCraftable", "Nothing here can be crafted.");
            view.search = query;
            view.searchHint = lists::Text("$FusionHUD_SearchHint", "Search...");
            view.searching = searching;
            view.searchShown = searching || !query.empty();
            view.perkCards = mode == ListMode::Mods ? ExtraPerkCards(menu, root, fo76, bench.perkCards) : std::vector<screens::PerkCard>{};
            if (view.perkCards.empty()) HideExtraCards();
            {
                std::lock_guard lock(g_mutex);
                view.revision = g_view.revision + 1;
                g_view = std::move(view);
            }
            if (!fusionui::IsOpen(g_overlay) && !fusionui::Open(g_overlay)) {
                spdlog::warn("workbench list: FusionUI overlay unavailable; using the stock list");
                Restore(&menu);
                return;
            }
            // Stock AS re-shows recycled rows; hiding after the original advance wins the frame.
            SetRowsAlpha(list, 0.0);
            if (fo76) {
                if (right.IsDisplayObject()) SetRowsAlpha(right, 0.0);
                SetDecorAlpha(menu, 0.0);
                buttonbar::SetWorkbenchPlace(true);
            } else if (const bool drawn = !g_view.rightRows.empty(); drawn || g_rightHidden) {
                // A list that emptied shows its stock rows again (none to show).
                SetRowsAlpha(right, drawn ? 0.0 : 1.0);
                g_rightHidden = drawn;
            }
            cursor::Cover(cursor::kList, true);
            g_hidden = true;
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && workbenches::IsWorkbench(event.menuName)) {
                    if (std::exchange(g_hidden, false)) cursor::Cover(cursor::kList, false);
                    EndFo76Layout(nullptr);
                    fusionui::Close(g_overlay);
                    g_tintedMovie = nullptr;
                    lists::typing::Stop(Target::Workbench);
                    SetQuery({});
                    g_lastMode = ListMode::Other;
                    g_repairCovered = false;
                    g_hiddenEntries.clear();
                    DropExtraCards();
                    g_searchable = g_modsMode = false;
                    buttonbar::SetExtraHints({}, nullptr, 1);
                }
                // The workbench stops advancing under the pause menu and console, so Blocked() never runs; the next advance
                // reopens the list and covers the game's arrow again, which that menu needs meanwhile (the list's own is gone).
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) {
                    fusionui::Close(g_overlay);
                    cursor::Cover(cursor::kList, false);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool AdvancedModDescriptions() {
        static std::atomic_bool value{true};
        static std::atomic<std::int64_t> next{};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        if (now >= next) {
            value = settings::Effective()->GetBool("Workbench", "bAdvancedModDescriptions", true);
            next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)).count();
        }
        return value;
    }

    void InstallWorkbenchList() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDWorkbenchList", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        workbenches::HookAdvance<Refresh>();
        inputhandlers::Register(&g_keys);
        lists::typing::OnShortcut(Target::Workbench, [] { return StartSearch(false); });
        spdlog::info("workbench list: hooked to every workbench ([Workbench] bEnabled; search Ctrl+F / left stick, craftable only Q / View)");
    }
}
