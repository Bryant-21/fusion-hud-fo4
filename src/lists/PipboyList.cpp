#include "pch.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "lists/ItemSorter.h"
#include "core/FolderRules.h"
#include "core/InventoryRows.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/LeftHand.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/InputHandlers.h"
#include "pipboy/Parts.h"

#include <array>
#include <atomic>
#include <mutex>

namespace fusionhud::pipboylist {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;

        constexpr const char* kFactoryPath = "root.FusionHUD.factory";
        std::atomic_uint64_t g_revision{1};  // moves when a row's own facts change without a repopulate (a lock)

        const RE::BGSInventoryItem::Stack* StackAt(const RE::BGSInventoryItem& item, std::uint32_t index) {
            const auto* stack = item.stackData.get();
            for (; stack && index; --index) stack = stack->nextStack.get();
            return stack;
        }

        bool Enabled(const lists::Options& options) { return options.enabled && options.pipboy; }

        lists::folders::Assigned FolderOf(const RE::TESBoundObject& object, const itemsorter::Row& sorted) {
            if (const auto id = sorted.tag.empty() ? std::string_view{} : itemsorter::GroupId(sorted.folder); !id.empty())
                return lists::folders::Assign(sorted.folder, id, lists::folders::Folder::None);
            std::vector<std::string_view> keywords;
            if (const auto* form = object.As<RE::BGSKeywordForm>())
                for (std::uint32_t i = 0; i < form->numKeywords; ++i)
                    if (const auto* keyword = form->keywords[i]; keyword && keyword->formEditorID.c_str()) keywords.emplace_back(keyword->formEditorID.c_str());
            return lists::folders::Assign(0, {}, lists::folders::BuiltIn(itemtint::GlyphOf(&object), keywords));
        }

        // ImU32 (red in the low byte) as the movie's 0xRRGGBB.
        std::uint32_t FlashRgb(std::uint32_t color) { return (color & 0xFF) << 16 | (color & 0xFF00) | (color >> 16 & 0xFF); }

        // The entry's own HandleID, first StackID and formID, as the game wrote them into the row.
        struct EntryStack {
            std::uint32_t handle{}, stack{}, formID{};
            bool valid{};
        };

        Value RowOf(Scaleform::GFx::Movie& movie, std::uint32_t nodeID, const EntryStack& own, const lists::Options& options) {
            Value row;
            const auto node = lists::PipboyNodeOf(nodeID);
            auto copy = node ? lists::ItemCopy(node->handle) : std::nullopt;
            const auto* stack = copy && copy->object == node->object ? StackAt(*copy, node->stackIndex) : nullptr;
            std::uint32_t stackIndex = node ? node->stackIndex : 0;
            // No row the hook saw: the entry's own handle and stack, never a guess, or the row stays plain.
            if (!stack && own.valid && (copy = lists::ItemCopy(own.handle)) && copy->object && copy->object->formID == own.formID)
                stack = StackAt(*copy, stackIndex = own.stack);
            const auto* item = copy ? &*copy : nullptr;
            if (static std::atomic<bool> logged{}; !logged.exchange(true) && own.valid && (!node || !item || item->object != node->object))
                spdlog::warn("Pip-Boy list: node {} ({:08X}) {}; read from the entry's own handle: {}", nodeID, own.formID,
                             node ? "points at another item or stack" : "was never seen by the row hook", stack ? "ok" : "no stack");
            if (!stack) return row;
            movie.CreateObject(&row);
            auto* object = item->object;
            const auto* extra = stack->extra.get();
            const char* shown = item->GetDisplayFullName(stackIndex);
            const auto sorted = itemsorter::Of(object, shown ? shown : "");
            auto* player = RE::PlayerCharacter::GetSingleton();
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), object, extra, player, nullptr, stackIndex, 0,
                                                FUSIONHUD_LIST_PIPBOY};
            const auto provided = pull::ItemRowOf(subject);
            if (options.icons) {
                // No render request here: rows are read for the whole list; listIcon asks for the rows on screen.
                const auto tagIcon = provided.art.empty() ? itemsorter::IconKey(object, sorted) : std::string{};
                const auto key = !tagIcon.empty() ? tagIcon : provided.art.empty() ? itemicons::Key(*object, extra, false) : provided.art;
                row.SetMember("icon", Value(key.c_str()));
                row.SetMember("iconForm", Value(object->formID));
                // [General] sIconColors: the category colour as 0xRRGGBB; none keeps the row's ink.
                if (const auto tint = itemtint::Colored() ? itemtint::OfGlyph(itemsorter::GlyphOf(object, sorted)) : 0)
                    row.SetMember("tint", Value(FlashRgb(tint)));
            }
            row.SetMember("stars", Value(provided.stars));
            row.SetMember("leftHand", Value(fusionhud::InLeftHand(object, *stack)));
            if (!options.pipboy) return row;  // the stock list, with icons, the right stars and the left-hand mark
            row.SetMember("locked", Value(itemlocks::Locked(object, extra)));
            row.SetMember("levelLocked", Value(provided.levelLocked));
            row.SetMember("unique", Value(provided.unique));
            row.SetMember("quest", Value(const_cast<RE::BGSInventoryItem*>(item)->IsQuestObject(stackIndex)));
            row.SetMember("key", Value(object->Is(RE::ENUM_FORM_ID::kKEYM)));
            row.SetMember("readMark", Value(pipboy::readmarks::StateOf(object->formID)));
            // [ItemSorter]: the FIS category the list sorts by first; the movie strips the tag from the shown name itself,
            // only when it is one of FIS's tags (`tagged`).
            row.SetMember("group", Value(sorted.group));
            row.SetMember("tagged", Value(!itemsorter::NameTag(shown ? shown : "").empty()));
            if (const auto folder = FolderOf(*object, sorted); !folder.name.empty()) {
                row.SetMember("folder", Value(folder.name.c_str()));
                row.SetMember("folderOrder", Value(folder.order));
            }
            if (object->Is(RE::ENUM_FORM_ID::kKEYM)) row.SetMember("baseName", Value(std::string(RE::TESFullName::GetFullName(*object)).c_str()));
            if (options.favoriteNumbers) row.SetMember("favoriteKey", Value(lists::FavoriteKey(extra).c_str()));
            if (const auto rad = options.radBadge ? lists::RadBadge(object) : 0) row.SetMember("rad", Value(FlashRgb(rad)));
            {
                auto stats = lists::StackStats(*item, stackIndex, provided.weight, &movie);
                lists::SetCount(stats, stack->count);
                Value keys, cells;
                movie.CreateArray(&keys);
                movie.CreateArray(&cells);
                for (std::size_t sort = 0; sort < lists::kColumns.size(); ++sort) {
                    const auto column = static_cast<lists::Sort>(sort);
                    const bool numeric = column >= lists::Sort::Weight;
                    const auto key = numeric ? lists::Key(stats, column) : -1.0;
                    keys.PushBack(Value(std::isfinite(key) ? key : 1e300));
                    const auto cell = !numeric ? std::string{}
                                      : column == lists::Sort::Ratio
                                          ? fusionui::core::inventory::ValuePerWeight(static_cast<int>(stats.value), stats.weight)
                                          : lists::Cell(stats, column);
                    cells.PushBack(Value(cell.c_str()));
                }
                row.SetMember("keys", keys);
                row.SetMember("cells", cells);
            }
            return row;
        }

        class RowsHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (!params.retVal || !params.movie) return;
                *params.retVal = Value();
                if (params.argCount < 1 || !params.args[0].IsArray()) return;
                const auto number = [](const Value& v) { return v.IsNumber() ? v.GetNumber() : v.IsUInt() ? v.GetUInt() : v.IsInt() ? v.GetInt() : -1; };
                const auto options = lists::Settings();
                Value rows;
                params.movie->CreateArray(&rows);
                for (std::uint32_t i = 0; i < params.args[0].GetArraySize(); ++i) {
                    Value id;
                    params.args[0].GetElement(i, &id);
                    Value entry, part;
                    EntryStack own;
                    if (params.argCount > 1 && params.args[1].IsArray() && params.args[1].GetElement(i, &entry) && entry.IsArray() && entry.GetArraySize() == 3) {
                        double values[3]{};
                        for (std::uint32_t k = 0; k < 3; ++k) values[k] = entry.GetElement(k, &part) ? number(part) : -1;
                        own = {static_cast<std::uint32_t>(values[0]), static_cast<std::uint32_t>(values[1]), static_cast<std::uint32_t>(values[2]),
                               values[0] >= 0 && values[1] >= 0 && values[2] > 0};
                    }
                    const double node = number(id);
                    rows.PushBack(node >= 0 ? RowOf(*params.movie, static_cast<std::uint32_t>(node), own, options) : Value());
                }
                *params.retVal = rows;
            }
        } g_rows;

        class OptionsHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (!params.retVal || !params.movie) return;
                const auto options = lists::Settings();
                const auto order = lists::StartOrder(lists::Scope::Pipboy);
                // Item Lists stays on for quick loot there.
                const bool stock = settings::Elements() == config::Elements::Hud;
                Value out;
                params.movie->CreateObject(&out);
                out.SetMember("enabled", Value(Enabled(options)));
                out.SetMember("iconsOnly", Value(!stock && options.enabled && !options.pipboy && (options.icons || fusionhud::LeftHandFull())));
                out.SetMember("icons", Value(options.icons));
                out.SetMember("search", Value(options.search));
                out.SetMember("sort", Value(static_cast<std::uint32_t>(order.sort)));
                out.SetMember("descending", Value(order.descending));
                out.SetMember("pageSize", Value(static_cast<std::uint32_t>(options.pageSize)));
                out.SetMember("folders", Value(options.folders));
                out.SetMember("foldersLast", Value(options.foldersLast));
                // Read tracking: rows carry readMark (1 read, 2 marked); a read row draws at readAlpha.
                const auto read = pipboy::readmarks::CurrentLook();
                out.SetMember("readMarks", Value(read.enabled));
                out.SetMember("readAlpha", Value(read.alpha));
                out.SetMember("readSuffix", Value(read.readSuffix.c_str()));
                out.SetMember("markedSuffix", Value(read.markedSuffix.c_str()));
                // [ItemSorter]: names lose their FIS tag ("[10mm] ") and component list; rows carry `group`.
                const auto sorter = itemsorter::Settings();
                out.SetMember("stripTags", Value(!stock && sorter.enabled && !sorter.showTags));
                // Rows refetch when this moves: a lock toggled, Icon Colors, rad badges or favourite keys switched.
                out.SetMember("revision", Value(static_cast<double>(g_revision.load()) + (itemtint::Colored() ? 0.5 : 0) +
                                                (options.radBadge ? 0.25 : 0) + (options.favoriteNumbers ? 0.125 : 0)));
                Value columns, names;
                params.movie->CreateArray(&columns);
                params.movie->CreateArray(&names);
                for (std::size_t sort = 0; sort < lists::kSortCount; ++sort) {
                    columns.PushBack(Value(options.columns[sort]));
                    names.PushBack(Value(options.names[sort].c_str()));
                }
                out.SetMember("columns", columns);
                out.SetMember("names", names);
                out.SetMember("dividers", Value(options.dividers));
                out.SetMember("iconScale", Value(static_cast<double>(options.iconScale)));
                // Only the icons still waiting are asked again when this moves (a render finished), never every row.
                out.SetMember("iconRevision", Value(static_cast<double>(itemicons::Revision())));
                *params.retVal = out;
            }
        } g_options;

        double NumberOf(const Value& value) {
            return value.IsNumber() ? value.GetNumber() : value.IsUInt() ? value.GetUInt() : value.IsInt() ? value.GetInt() : -1;
        }

        void RequestIcon(double nodeID) {
            if (nodeID < 0) return;
            const auto node = lists::PipboyNodeOf(static_cast<std::uint32_t>(nodeID));
            const auto item = node ? lists::ItemCopy(node->handle) : std::nullopt;
            const auto* stack = item && item->object == node->object ? StackAt(*item, node->stackIndex) : nullptr;
            if (stack) itemicons::Key(*item->object, stack->extra.get());
        }

        // listIcon(key, form, node): [x, y, length, alpha, color, ...] on the 64 grid (color 0xFFRRGGBB, 0 the row's
        // ink). One value past the last whole run marks a stand-in: the movie asks again when a render finishes.
        class IconHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (!params.retVal || !params.movie) return;
                *params.retVal = Value();
                if (params.argCount < 1 || !params.args[0].IsString()) return;
                auto found = itemicons::Find(params.args[0].GetString(), 64);
                if (!found.known) return;
                if (found.pending) {
                    // An icon library still converting needs no render of the item.
                    if (const std::string_view key = params.args[0].GetString(); params.argCount > 2 && !key.starts_with("fhl:") && !key.starts_with("fil:"))
                        RequestIcon(NumberOf(params.args[2]));
                    const double id = params.argCount > 1 ? NumberOf(params.args[1]) : -1;
                    if (id > 0) found.runs = itemicons::ListRuns(static_cast<std::uint32_t>(id), true);
                    if (found.runs.empty()) return;
                }
                // The movie opens one Scaleform fill per stretch of equal colour and alpha.
                std::ranges::stable_sort(found.runs, {}, [](const auto& run) { return std::pair{run.color, run.alpha}; });
                Value runs;
                params.movie->CreateArray(&runs);
                for (const auto& run : found.runs) {
                    runs.PushBack(Value(run.x));
                    runs.PushBack(Value(run.y));
                    runs.PushBack(Value(run.length));
                    runs.PushBack(Value(run.alpha));
                    runs.PushBack(Value(run.color));
                }
                if (found.pending) runs.PushBack(Value(0.0));
                *params.retVal = runs;
            }
        } g_icon;

        // itemCondition(nodeID): the ITEM card's CND meter, a provider's condition (0..2) else its freshness; -1 none.
        class ConditionHandler : public Scaleform::GFx::FunctionHandler {
            bool threshold;
        public:
            explicit ConditionHandler(bool marker) : threshold(marker) {}
            void Call(const Params& params) override {
                if (!params.retVal) return;
                *params.retVal = Value(-1.0);
                if (params.argCount < 1 || !params.args[0].IsNumber() || params.args[0].GetNumber() < 0) return;
                const auto node = lists::PipboyNodeOf(static_cast<std::uint32_t>(params.args[0].GetNumber()));
                const auto item = node ? lists::ItemCopy(node->handle) : std::nullopt;
                const auto* stack = item && item->object == node->object ? StackAt(*item, node->stackIndex) : nullptr;
                if (!stack) return;
                const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), item->object, stack->extra.get(), RE::PlayerCharacter::GetSingleton(),
                                                    nullptr, node->stackIndex, 0, FUSIONHUD_LIST_PIPBOY};
                const auto provided = pull::ItemRowOf(subject);
                if (threshold) {
                    // PipboyTabs expects a left-relative notch on a right-aligned meter.
                    const double t = provided.conditionThreshold;
                    *params.retVal = Value(provided.condition && t > 0 && t < 1 ? 1.0 - t : 0.0);
                    return;
                }
                *params.retVal = Value(static_cast<double>(provided.condition.value_or(provided.freshness.value_or(-1.0F))));
            }
        } g_condition(false), g_threshold(true);

        // itemCardRows(nodeID): [{text, value}] the ITEM card's [ItemLists] bCard* rows; its DPS row is the movie's own.
        class CardRowsHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (!params.retVal || !params.movie) return;
                *params.retVal = Value();
                if (params.argCount < 1 || !params.args[0].IsNumber() || params.args[0].GetNumber() < 0) return;
                const auto options = lists::Settings();
                if (!Enabled(options)) return;
                const auto node = lists::PipboyNodeOf(static_cast<std::uint32_t>(params.args[0].GetNumber()));
                const auto item = node ? lists::ItemCopy(node->handle) : std::nullopt;
                const auto* stack = item && item->object == node->object ? StackAt(*item, node->stackIndex) : nullptr;
                if (!stack) return;
                const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), item->object, stack->extra.get(), RE::PlayerCharacter::GetSingleton(),
                                                    nullptr, node->stackIndex, 0, FUSIONHUD_LIST_PIPBOY};
                const auto stats = lists::StackStats(*item, node->stackIndex, pull::ItemRowOf(subject).weight, params.movie);
                Value rows;
                params.movie->CreateArray(&rows);
                for (const auto& line : lists::CardExtras(options, stats, item->object, true)) {
                    Value row;
                    params.movie->CreateObject(&row);
                    row.SetMember("text", Value(line.label.c_str()));
                    row.SetMember("value", Value(line.value.c_str()));
                    rows.PushBack(row);
                }
                *params.retVal = rows;
            }
        } g_cardRows;

        class RememberHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (params.argCount < 2 || !params.args[0].IsNumber() || !params.args[1].IsBoolean()) return;
                const auto sort = params.args[0].GetNumber();
                if (sort < 0 || sort > static_cast<double>(lists::Sort::Speed)) return;
                lists::RememberOrder(lists::Scope::Pipboy, {static_cast<lists::Sort>(static_cast<unsigned>(sort)), params.args[1].GetBoolean()});
            }
        } g_remember;

        // Calls the tab movie's list method on the UI thread.
        void Invoke(const char* method, std::string text = {}, bool flag = false) {
            F4SE::GetTaskInterface()->AddUITask([method, text = std::move(text), flag] {
                auto* ui = RE::UI::GetSingleton();
                auto menu = ui ? menurefs::Get<RE::PipboyMenu>() : nullptr;
                Value factory;
                if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&factory, kFactoryPath) || !factory.IsObject() ||
                    !factory.HasMember(method))
                    return;
                Value args[]{Value(text.c_str()), Value(flag)};
                factory.Invoke(method, nullptr, args, 2);
            });
        }

        bool InventoryFocused() {
            auto* ui = RE::UI::GetSingleton();
            auto menu = ui ? menurefs::Get<RE::PipboyMenu>() : nullptr;
            Value page, components;
            return menu && menu->OnStack() && !menu->disableInputCounter && !menu->showingModalMessage && !menu->pipboyHiddenByAnotherMenu &&
                   !menurefs::IsOpen<RE::ExamineMenu>() && !menurefs::IsOpen<RE::MessageBoxMenu>() && !menurefs::IsOpen<RE::PauseMenu>() &&
                   !menurefs::IsOpen<RE::Console>() && menu->menuObj.IsObject() && menu->menuObj.GetMember("CurrentPage", &page) &&
                   page.IsObject() && page.HasMember("ComponentList_mc");
        }

        std::mutex g_queryMutex;
        std::string g_query;

        void Remember(std::string query) {
            std::lock_guard lock(g_queryMutex);
            g_query = std::move(query);
        }

        class SearchStartHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                std::string text = params.argCount > 0 && params.args[0].IsString() ? params.args[0].GetString() : "";
                Remember(text);
                lists::typing::Start(lists::typing::Target::Pipboy, std::move(text), [](const std::string& query, bool done) {
                    Remember(query);
                    Invoke("listQuery", query, done);
                });
            }
        } g_searchStart;

        class SearchStopHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params&) override { lists::typing::Stop(lists::typing::Target::Pipboy); }
        } g_searchStop;

        class Keys : public RE::BSInputEventUser, public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton; }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || event->disabled || !event->QJustPressed() || event->device != RE::INPUT_DEVICE::kKeyboard) return;
                if (const auto code = event->GetBSButtonCode(); code == RE::BS_BUTTON_CODE::kHome || code == RE::BS_BUTTON_CODE::kEnd) {
                    if (Jump(code == RE::BS_BUTTON_CODE::kEnd)) const_cast<RE::ButtonEvent*>(event)->disabled = true;
                    return;
                }
                if (event->GetBSButtonCode() != RE::BS_BUTTON_CODE::kQ) return;
                if (lists::typing::Active(lists::typing::Target::Pipboy) || !Enabled(lists::Settings()) || !InventoryFocused()) return;
                Invoke("listNextSort");
                const_cast<RE::ButtonEvent*>(event)->disabled = true;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == RE::PipboyMenu::MENU_NAME) {
                    lists::typing::Stop(lists::typing::Target::Pipboy);
                    Remember({});  // the next Pip-Boy's list starts unfiltered
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_keys;

        bool LeaveFolder() {
            const auto options = lists::Settings();
            if (!Enabled(options) || !options.folders || !options.folderBack || lists::typing::Active(lists::typing::Target::Pipboy) || !InventoryFocused())
                return false;
            auto menu = menurefs::Get<RE::PipboyMenu>();
            Value factory, left;
            return menu && menu->uiMovie && menu->uiMovie->GetVariable(&factory, kFactoryPath) && factory.IsObject() &&
                   factory.Invoke("listFolderBack", &left, nullptr, 0) && left.IsBoolean() && left.GetBoolean();
        }

        // Ahead of every other handler: the game's own close takes the key before the menu does. The press's repeats
        // and release go with it.
        class FolderBack : public RE::BSInputEventUser {
            std::uint32_t held_{};
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                const auto* button = event ? event->As<RE::ButtonEvent>() : nullptr;
                const auto code = button ? button->GetBSButtonCode() : RE::BS_BUTTON_CODE::kTab;
                return button && ((code == RE::BS_BUTTON_CODE::kTab && button->device == RE::INPUT_DEVICE::kKeyboard) || code == RE::BS_BUTTON_CODE::kBButton);
            }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                auto* button = const_cast<RE::ButtonEvent*>(event);
                const auto code = static_cast<std::uint32_t>(button->GetBSButtonCode());
                if (held_ == code) {
                    if (!button->QPressed()) held_ = 0;
                } else if (button->disabled || !button->QJustPressed() || !LeaveFolder()) {
                    return;
                } else {
                    held_ = code;
                }
                button->disabled = true;
                button->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            }
        } g_folderBack;
    }

    void Bind(Scaleform::GFx::Movie& movie, Value& code) {
        const std::array<std::pair<const char*, Scaleform::GFx::FunctionHandler*>, 9> calls{{{"listRows", &g_rows},
                                                                                       {"listOptions", &g_options},
                                                                                       {"listIcon", &g_icon},
                                                                                       {"listRemember", &g_remember},
                                                                                       {"itemCondition", &g_condition},
                                                                                       {"itemConditionThreshold", &g_threshold},
                                                                                       {"itemCardRows", &g_cardRows},
                                                                                       {"listSearchStart", &g_searchStart},
                                                                                       {"listSearchStop", &g_searchStop}}};
        for (const auto& [name, handler] : calls) {
            Value function;
            movie.CreateFunction(&function, handler);
            code.SetMember(name, function);
        }
    }

    void Touch() { ++g_revision; }

    bool SearchAvailable() {
        const auto options = lists::Settings();
        return Enabled(options) && options.search && !lists::typing::Active(lists::typing::Target::Pipboy) && InventoryFocused();
    }

    bool HasQuery() {
        std::lock_guard lock(g_queryMutex);
        return !g_query.empty();
    }

    void Search(bool pad) {
        if (!SearchAvailable()) return;
        if (HasQuery()) {
            Remember({});
            Invoke("listQuery", {}, true);
            return;
        }
        if (pad) lists::typing::ExpectPad(lists::typing::Target::Pipboy);
        Invoke("listSearchBegin");
    }

    bool Jump(bool toEnd) {
        if (lists::typing::Active(lists::typing::Target::Pipboy) || !InventoryFocused()) return false;
        Invoke("listJump", {}, toEnd);
        return true;
    }

    void Install() {
        lists::typing::OnShortcut(lists::typing::Target::Pipboy, [] {
            const auto options = lists::Settings();
            if (!Enabled(options) || !options.search || !InventoryFocused()) return false;
            Invoke("listSearchBegin");
            return true;
        });
        inputhandlers::Register(&g_keys);
        inputhandlers::RegisterFront(&g_folderBack);
        if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_keys);
        spdlog::info("Pip-Boy list: icons, columns, sort and search served to the tab movie ([PipboyList] bListEnhancements)");
    }

    void BeforeLoad() {
        lists::typing::Stop(lists::typing::Target::Pipboy);
        Remember({});
    }
}
