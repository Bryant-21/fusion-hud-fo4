#include "pch.h"
#include "inspect/Inspect.h"
#include "inspect/GameCursor.h"
#include "inspect/Workbenches.h"
#include "messagebox/MessageBoxMenu.h"
#include "inspect/core/WorkbenchRows.h"
#include "inspect/core/ModEffects.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/Inventory.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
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
        };
        std::mutex g_mutex;
        View g_view;
        bool g_hidden{}, g_rightHidden{};

        // The Fallout 76 style draws its own bench screen (screens::WorkbenchLayout) round the stock lists, which move
        // into its panels; the stock frames, title and description step aside for it.
        constexpr std::array<const char*, 8> kStockDecor{"InventoryBracketBase_mc", "ModSlotBracketBase_mc", "ModBracketBase_mc",
                                                         "ComponentsBracketBase_mc", "ItemSelectBracketBase_mc", "ItemName_tf",
                                                         "LegendaryItemDescription_tf", "ModDescriptionBase_mc"};
        struct Transform {
            double x, y, scaleX, scaleY;
        };
        std::map<std::string, Transform, std::less<>> g_placed;  // a moved stock list base's own transform, for Restore
        bool g_fo76Layout{};
        // Ten rows fill the 360-tall centre panel in the fo76 style.
        constexpr double kFo76RowPitch = 36.0;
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

        // The highlighted mod's property changes (QCurrentModChoiceData) for the fo76 style's effects bar; weapons and
        // armor only.
        std::vector<screens::ModEffect> HighlightedModEffects(RE::ExamineMenu& menu) {
            if (!AdvancedModDescriptions() || *menu.inspectModeState != RE::ExamineMenu::INSPECT_MODE_STATE::kSelectNewMod) return {};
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
                properties.push_back(std::move(property));
            }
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
                if (local_.rows.empty() && !local_.layout && local_.rightRows.empty()) return cursor::Draw(frame);
                fusionui::fo4::BeginMenu("##fusionhud-workbench-list", 0.0F, fusionui::fo4::kFo76Stage);
                g_ink = fusionui::fo76::theme::MenuInk() | IM_COL32_A_MASK;
                screens::WorkbenchItems({.x = local_.x, .width = local_.width, .headingTop = local_.headingTop,
                                         .headings = local_.headings, .rows = local_.rows,
                                         .layout = local_.layout ? &*local_.layout : nullptr, .moreAbove = local_.moreAbove,
                                         .moreBelow = local_.moreBelow, .modEffects = local_.modEffects});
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

        // FO4's lists make their row clips once (6 inventory rows, 5 mod slots), fewer than the fo76 style's panels
        // hold. Adds the rest as BSScrollingList.SetNumListItems makes them and lengthens the border, which the list
        // reads as its height.
        void Grow(Scaleform::GFx::Movie& movie, const char* listName, Value& list, std::uint32_t rows) {
            const auto shown = static_cast<std::uint32_t>(Number(list, "numListItems"));
            auto border = Member(list, "border");
            Value first, type;
            const Value zero{0u};
            if (shown >= rows || !border.IsDisplayObject() || !list.Invoke("GetClipByIndex", &first, &zero, 1) || !first.IsDisplayObject())
                return;
            // "[class InvListEntry]": FO4's entry classes are top level, so CreateObject finds them by that name.
            auto constructor = Member(first, "constructor");
            if (!constructor.Invoke("toString", &type) || !type.IsString()) return;
            const std::string_view text = type.GetString();
            if (!text.starts_with("[class ") || !text.ends_with("]")) return;
            const std::string entryClass{text.substr(7, text.size() - 8)};
            auto holder = Member(first, "parent");
            const auto rollover = Member(list, "onEntryRollover"), press = Member(list, "onEntryPress");
            const double pitch = Number(first, "height") + Number(list, "verticalSpacing");
            auto made = shown;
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
            auto down = Member(list, "ScrollDown");
            const Grown was{shown, Number(border, "height"), Number(down, "y")};
            g_grown.try_emplace(listName, was);
            const double extra = pitch * (made - shown);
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
        void Place(RE::ExamineMenu& menu, const Value& root, const char* baseName, const char* listName, const screens::StageRect& target) {
            auto base = Member(menu.menuObj, baseName);
            auto list = Member(base, listName);
            if (list.IsDisplayObject())
                Grow(*menu.uiMovie, listName, list, static_cast<std::uint32_t>((target.y1 - target.y0) / kFo76RowPitch));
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
            const double scaleX = (target.x1 - target.x0) / kStageScale / width, scaleY = (target.y1 - target.y0) / kStageScale / local->height;
            base.SetMember("scaleX", Value{scaleX});
            base.SetMember("scaleY", Value{scaleY});
            base.SetMember("x", Value{target.x0 / kStageScale - parentX - left * scaleX});
            base.SetMember("y", Value{target.y0 / kStageScale - parentY - local->y * scaleY});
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

        void Restore(RE::ExamineMenu* menu) {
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

        screens::WorkbenchRow ReadRow(const Value& entry, Value& border, const Value& root, bool selected) {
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
            if (requirement) text += std::format(" {}/{}", have, need);
            const auto label = pull::LabelOf(text);
            auto split = workbench::SplitName(label.text);
            row.subtitle = std::move(split.subtitle);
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

        // The workbench's columns: weapons show damage and DPS, anything else armor; then weight, value and V/W.
        std::vector<lists::Sort> Columns(std::span<const lists::Stats> stats) {
            if (std::ranges::any_of(stats, [](const lists::Stats& row) { return row.damage >= 0; }))
                return {lists::Sort::Damage, lists::Sort::DPS, lists::Sort::Weight, lists::Sort::Value, lists::Sort::Ratio};
            return {lists::Sort::Armor, lists::Sort::Weight, lists::Sort::Value, lists::Sort::Ratio};
        }

        // ExamineMenu::CreateModdedInventoryItem reads entry i as stackedEntries[i].
        struct Stacks {
            std::vector<const RE::BGSInventoryItem*> items;
            std::vector<std::uint32_t> indices;
            std::vector<lists::Stats> stats;
        };
        Stacks ReadStacks(RE::ExamineMenu& menu, std::uint32_t entries, bool columns) {
            Stacks out;
            auto& inventory = menu.invInterface;
            if (inventory.entriesInvalid || entries != inventory.stackedEntries.size()) return out;
            const auto* source = RE::BGSInventoryInterface::GetSingleton();
            out.items.resize(entries);
            out.indices.resize(entries);
            out.stats.resize(entries);
            for (std::uint32_t i = 0; i < entries; ++i) {
                const auto& entry = inventory.stackedEntries[i];
                const auto* item = source ? source->RequestInventoryItem(entry.invHandle.id) : nullptr;
                if (!item || entry.stackIndex.empty()) continue;
                out.items[i] = item;
                out.indices[i] = reinterpret_cast<const RE::BSTSmallArray<std::uint16_t, 4>&>(entry.stackIndex)[0];
                if (columns) out.stats[i] = lists::StackStats(*item, out.indices[i], std::nullopt, menu.uiMovie.get());
            }
            return out;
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
                const auto tag = provided.art.empty() ? itemsorter::IconKey(sorted) : std::string{};
                if (!tag.empty()) item.iconRuns = itemicons::Find(tag).runs;
                else if (const auto icon = provided.art.empty() ? std::nullopt : pull::IconFor(provided.art); icon && !icon->pending) item.iconRuns = icon->runs;
                else item.iconRuns = itemicons::StackRuns(*object, extra);
                item.iconTint = options.iconColors ? itemtint::OfGlyph(itemsorter::GlyphOf(object, sorted)) : 0;
            }
            if (options.enabled)
                for (const auto column : columns) {
                    const auto& stats = stacks.stats[at];
                    item.cells.push_back(column == lists::Sort::Ratio
                                             ? fusionui::core::inventory::ValuePerWeight(static_cast<int>(stats.value), stats.weight)
                                             : lists::Cell(stats, column));
                }
        }

        struct ListRows {
            Value entries;
            std::vector<screens::WorkbenchRow> rows;
            std::vector<std::size_t> indices;
            float x{}, width{};
        };
        std::optional<ListRows> ReadRows(Value& list, Value& root) {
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
                out.rows.push_back(ReadRow(entry, border, root, itemIndex == selected));
                out.indices.push_back(static_cast<std::size_t>(itemIndex));
                if (out.rows.size() == 1)
                    if (const auto box = Bounds(border, root)) {
                        out.x = static_cast<float>(box->x) * kStageScale;
                        out.width = static_cast<float>(box->width) * kStageScale;
                    }
            }
            return out;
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
                const auto perks = Member(entry, "perkData");
                if (!perks.IsArray()) return std::nullopt;
                bool locked = false;
                for (std::uint32_t p = 0; p < perks.GetArraySize(); ++p) {
                    Value perk;
                    locked = locked || (perks.GetElement(p, &perk) && Flag(perk, "perkLocked"));
                }
                ++total;
                unlocked += locked ? 0 : 1;
            }
            return total > 0 ? std::optional{std::pair{unlocked, total}} : std::nullopt;
        }

        // The fo76 style's frame round the lists: the item's name and lines over the preview, the panels' headers (the
        // stock bracket labels), the unlock count of the mod list in view and the mode's corner plate.
        screens::WorkbenchLayout Layout(RE::ExamineMenu& menu, const ListRows& centre, bool inventory, const std::optional<ListRows>& right) {
            screens::WorkbenchLayout layout;
            const auto& obj = menu.menuObj;
            if (!menu.textEntry) {
                const auto title = pull::LabelOf(Text(Member(obj, "ItemName_tf"), "text"));
                layout.title = title.text;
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
            // CurrentModListEntry rows, 33.4 tall from 564.6, 35 apart: FO4's requirement rows are packed tighter than a
            // plate. shortcut: the drawn rows leave the stock hit boxes, which only the rarely used component picker clicks.
            if (right)
                for (std::size_t i = 0; i < right->rows.size(); ++i) {
                    auto row = right->rows[i];
                    row.top = 564.6F + 35.0F * static_cast<float>(i);
                    row.height = 33.4F;
                    if (row.top + row.height > screens::kWorkbenchRightRows.y1) break;
                    layout.rightRows.push_back(std::move(row));
                }
            return layout;
        }

        void Refresh(RE::ExamineMenu& menu) {
            // A confirm sits over the lists: a row the mouse crosses on the way to its buttons would roll the selection
            // over, and the bench builds or scraps whatever is selected when it is answered.
            if (menu.menuObj.IsObject())
                menu.menuObj.SetMember("mouseChildren",
                                       Value{!menurefs::IsOpen<RE::ExamineConfirmMenu>() && !menurefs::IsOpen<RE::MessageBoxMenu>()});
            auto list = StockList(menu);
            // The list clip also shows the mod slots; only the inventory's own list object reports an entry.
            Value selectedEntry;
            const bool inventory = menu.itemList.IsObject() && menu.itemList.GetMember("selectedEntry", &selectedEntry) &&
                                   selectedEntry.IsObject();
            // Every style draws every mode's lists; the Fallout 76 style also its own bench screen round them.
            const bool fo76 = style::Family() == fusionui::modern::theme::Family::Fallout76;
            ThemeMenuColors(menu, Enabled() ? g_ink.load() : 0);
            Value root;
            if (!Enabled() || menu.inspectMode || !list.IsDisplayObject() || Blocked() || !menu.uiMovie ||
                !menu.uiMovie->GetVariable(&root, "root")) {
                Restore(&menu);
                return;
            }
            if (!fo76) EndFo76Layout(&menu);
            else {
                g_fo76Layout = true;
                Place(menu, root, "InventoryBase_mc", "InventoryList_mc", screens::kWorkbenchCentreRows);
                Place(menu, root, "ModSlotBase_mc", "ModSlotList_mc", screens::kWorkbenchRightRows);
                Pin(menu, "PerkPanel0_mc", 1643.8, 574.4, 0.795);
                Pin(menu, "PerkPanel1_mc", 1643.8, 755.9, 0.795);
            }
            auto read = ReadRows(list, root);
            if (!read || (read->rows.empty() && !fo76)) {
                Restore(&menu);
                return;
            }
            View view;
            const auto options = lists::Settings();
            const auto stacks = inventory ? ReadStacks(menu, read->entries.GetArraySize(), options.enabled) : Stacks{};
            const auto columns = Columns(stacks.stats);
            if (inventory)
                for (std::size_t i = 0; i < read->rows.size(); ++i) Decorate(read->rows[i].item, stacks, read->indices[i], columns, options, menu);
            auto right = RightList(menu);
            auto rightRows = ReadRows(right, root);
            if (fo76) view.layout = Layout(menu, *read, inventory, rightRows);
            else if (rightRows && !rightRows->rows.empty()) {
                view.rightRows = std::move(rightRows->rows);
                view.rightX = rightRows->x;
                view.rightWidth = rightRows->width;
            }
            // The fo76 style's panel rows take its own width; the stock rows' boxes are wider than the panel.
            view.x = fo76 ? screens::kWorkbenchCentreRows.x0 : read->x;
            view.width = fo76 ? screens::kWorkbenchCentreRows.x1 - screens::kWorkbenchCentreRows.x0 : read->width;
            if (!read->indices.empty()) {
                view.moreAbove = read->indices.front() > 0;
                view.moreBelow = read->indices.back() + 1 < read->entries.GetArraySize();
            }
            view.rows = std::move(read->rows);
            view.modEffects = HighlightedModEffects(menu);
            if (std::ranges::any_of(view.rows, [](const auto& row) { return !row.item.cells.empty(); }))
                for (const auto column : columns) view.headings.emplace_back(lists::ColumnLabel(column));
            if (!view.rows.empty()) view.headingTop = view.rows.front().top - 16.0F * kStageScale;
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
        spdlog::info("workbench list: hooked to every workbench ([Workbench] bEnabled)");
    }
}
