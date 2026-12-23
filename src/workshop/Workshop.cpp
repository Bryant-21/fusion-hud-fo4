#include "pch.h"
#include "workshop/Workshop.h"
#include "lists/Typing.h"
#include "workshop/SendSettler.h"
#include "workshop/Catalog.h"
#include "workshop/Clean.h"
#include "workshop/Icons.h"
#include "workshop/Modify.h"
#include "workshop/OutsidePanels.h"
#include "workshop/Pieces.h"
#include "workshop/Placement.h"
#include "workshop/WorkshopPull.h"
#include "workshop/core/RefusalRules.h"
#include "GameIDs.h"
#include "core/PathText.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/WorkshopJournal.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Texture.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Keybinds.h"
#include "hud/Overlay.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "lockterm/Stock.h"
#include "transfer/Preview.h"
#include "lists/ItemSorter.h"

#include <RE/C/ControlMap.h>
#include <RE/I/IMessageBoxCallback.h>
#include <RE/M/MessageMenuManager.h>
#include <RE/I/Interface3D.h>
#include <RE/N/NiTexture.h>
#include <RE/W/WorkshopMenu.h>

#include <filesystem>
#include <fstream>

#include <imgui.h>

#include <array>
#include <atomic>
#include <chrono>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

// The stock menu's own input handler is chained, so the engine keeps deciding when the workshop takes input (message
// boxes, tutorials) and forwarding a key is calling the original.
namespace fusionhud::workshop {
    namespace {
        using Clock = std::chrono::steady_clock;
        using Value = Scaleform::GFx::Value;
        namespace fo4 = fusionui::fo4;
        namespace menurefs = fusionui::fo4::menurefs;
        namespace provided = pull::workshop;

        fusionframework::workshop::journal::Scenery* Scenery() {
            using Get = fusionframework::workshop::journal::Scenery* (*)();
            static const auto get = reinterpret_cast<Get>(::GetProcAddress(::GetModuleHandleW(L"FusionFramework.dll"), "FusionFramework_GetWorkshopSceneryV1"));
            return get ? get() : nullptr;
        }

        constexpr const char* kItemBar = "WorkshopMenu3D";
        constexpr const char* kRenderer = "FusionHUDWorkshopPreview";
        constexpr const char* kTalesMenu = "B21TFACampBuildMenu";
        constexpr auto kRefresh = std::chrono::milliseconds(250);
        // 1024 BC7 128px thumbnails are about 22 MB; past that, tiles show the placeholder.
        constexpr std::size_t kMaxThumbnails = 1024;

        std::atomic_bool g_active{};
        RE::ObjectRefHandle g_workshop;

        // Queued by the stock menu's input handler (main thread) for the next AdvanceMovie.
        struct Press {
            std::optional<Key> key;
            std::string provider, hint;
        };
        struct InputView {
            // panel: a Store / Scrap or Options panel or a list asks, and takes the arrows from the build camera.
            bool leased{}, passInput{}, modify{}, editing{}, hidden{}, blocked{}, covered{}, panel{};
            std::vector<Hint> hints;
            std::vector<StockButton> stock;
        };
        std::mutex g_inputMutex;
        std::vector<Press> g_presses;
        InputView g_inputView;
        bool g_gamepad{};
        Repeat g_repeat;
        // FO4's AlternateControlsKey (Shift) is down: the stock menu holds movement off and the movement keys navigate.
        bool g_navigating{};
        CloseGuard g_closeGuard;
        std::chrono::steady_clock::time_point g_closeArmed;
        // Stock buttons whose press went to the stock menu, so their release follows it there.
        std::vector<std::string> g_toStock;
        // Buttons pressed while the menu took them.
        std::vector<std::pair<RE::INPUT_DEVICE, std::int32_t>> g_pressedHere;

        // Read by the overlay on the render thread.
        struct View {
            std::uint64_t revision{};
            camp::Model model;
            std::vector<std::string> thumbFiles, variantThumbFiles;
            Refusal refusal;
            Clock::time_point refusedAt;
        };
        std::mutex g_viewMutex;
        View g_view;
        bool g_clearThumbnails{};
        std::atomic<float> g_displayWidth{}, g_displayHeight{};
        CardGeometry g_card;
        fusionui::core::camp::NavShape g_shape;
        bool g_cardExpandable{};
        float g_cardScrollLimit{};

        // UI thread.
        struct Session {
            RE::WorkshopMenu* menu{};  // identity only
            bool opened{}, leased{}, failed{}, itemBarHidden{}, stockShown{}, dirty{true}, gamepad{};
            Value visible;
            int misses{};
            Clock::time_point next{}, panelsNext{};
            bool modify{}, fo76Style{}, topHidden{};
            CategoryKey build, open;
            Filter filter{Filter::All};
            std::unordered_map<std::string, std::string> choices;
            std::unordered_map<std::string, std::string> flagged;
            engine::Tree tree;
            std::uint64_t treeGeneration{};
            std::vector<Category> folderCategories;
            std::unordered_map<const void*, std::uint32_t> recipeEntries;
            MenuData data;
            UiState ui;
            provided::Frame frame;
            engine::EditTarget target;
            std::uint32_t entry{kNoEntry};
            std::string tile;
            const void* preview{};
            const RE::TESForm* unbuildable{};
            Refusal refusal;
            Clock::time_point refusedAt;
            std::unordered_map<std::string, RE::NiPointer<RE::NiTexture>> textures;
            transfer::Preview preview3D;
            RE::TESBoundObject* previewObject{};
            fusionhud::Opener opener;
        };
        Session g_session;

        enum class Cost { Read, Tiles, Draw, Preview, Bake };
        constexpr const char* kCostNames[]{"read", "tiles", "draw", "preview", "bake"};
        struct CostTotal {
            std::int64_t total{}, worst{};  // microseconds
            int calls{};
        };
        std::mutex g_costMutex;  // Draw runs on the render thread, the rest on the main thread
        CostTotal g_costs[std::size(kCostNames)];

        class Timed {
        public:
            explicit Timed(Cost cost) : cost_(static_cast<std::size_t>(cost)) {}
            ~Timed() {
                const auto spent = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start_).count();
                std::lock_guard lock(g_costMutex);
                auto& total = g_costs[cost_];
                total.total += spent;
                total.worst = std::max(total.worst, spent);
                ++total.calls;
            }
            Timed(const Timed&) = delete;
            Timed& operator=(const Timed&) = delete;

        private:
            std::size_t cost_;
            Clock::time_point start_{Clock::now()};
        };

        void LogCosts(bool leased) {
            static Clock::time_point last{}, since{};
            static std::int64_t worstFrame{};
            static int frames{};
            const auto now = Clock::now();
            if (!leased || last == Clock::time_point{} || now - last > std::chrono::seconds(1)) {
                // A pause or the console stops the menu's advance; that gap is not a slow frame.
                last = since = now;
                worstFrame = frames = 0;
                std::lock_guard lock(g_costMutex);
                for (auto& total : g_costs) total = {};
                if (!leased) last = {};
                return;
            }
            worstFrame = std::max(worstFrame, std::chrono::duration_cast<std::chrono::microseconds>(now - last).count());
            ++frames;
            last = now;
            if (now - since < std::chrono::seconds(1)) return;
            // Only a second that hitched: logged every second, a long build filled the log.
            constexpr std::int64_t kHitchMicroseconds = 100'000;
            const bool hitched = worstFrame >= kHitchMicroseconds;
            std::string line = hitched ? std::format("workshop frame costs ({} frames, worst frame {:.1f} ms):", frames, worstFrame / 1000.0) : std::string{};
            {
                std::lock_guard lock(g_costMutex);
                for (std::size_t i = 0; i < std::size(g_costs); ++i) {
                    if (hitched)
                        line += std::format(" {} {}x {:.1f} ms (worst {:.1f})", kCostNames[i], g_costs[i].calls, g_costs[i].total / 1000.0,
                                            g_costs[i].worst / 1000.0);
                    g_costs[i] = {};
                }
            }
            if (hitched) spdlog::info("{}", line);
            since = now;
            worstFrame = frames = 0;
        }

        bool Enabled() {
            static bool value{true};
            static Clock::time_point next{};
            if (const auto now = Clock::now(); now >= next) {
                value = settings::Effective()->GetBool("Workshop", "bEnabled", true);
                next = now + std::chrono::seconds(1);
            }
            return value;
        }

        std::string Translate(std::string_view key, std::string_view english) {
            auto text = fusionframework::translations::Translate(key);
            return text.empty() || text == key ? std::string(english) : text;
        }

        std::string KeyName(std::uint32_t key) {
            if (!key) return "?";
            const auto scan = MapVirtualKeyExW(key, MAPVK_VK_TO_VSC_EX, GetKeyboardLayout(0));
            const auto parameter = static_cast<LONG>((scan & 0xFF) << 16 | (scan & 0xFF00 ? 1 << 24 : 0));
            char name[128]{};
            if (GetKeyNameTextA(parameter, name, sizeof(name))) return name;
            return std::to_string(key);
        }

        std::uint32_t MappedKey(std::string_view event, bool gamepad) {
            const auto* map = RE::ControlMap::GetSingleton();
            if (!map) return RE::ControlMap::kInvalid;
            const auto device = gamepad ? RE::INPUT_DEVICE::kGamepad : RE::INPUT_DEVICE::kKeyboard;
            auto key = map->GetMappedKey(event, device, RE::UserEvents::INPUT_CONTEXT_ID::kWorkshop);
            if (key == RE::ControlMap::kInvalid) key = map->GetMappedKey(event, device);
            return key;
        }

        std::string NameOf(std::string_view event, bool gamepad) {
            auto key = MappedKey(event, gamepad);
            if (key == RE::ControlMap::kInvalid && !gamepad && event == "Accept") key = MappedKey("Activate", false);
            // The workshop context has no YButton: SPACE and the pad's Y are its Jump (TakeButton reads them as YButton).
            if (key == RE::ControlMap::kInvalid && event == "YButton") key = MappedKey("Jump", gamepad);
            if (key == RE::ControlMap::kInvalid) return {};
            if (!gamepad) return KeyName(key);
            const auto button = key & 0xFFFF;
            return button == 0x1000 ? "A" : button == 0x2000 ? "B" : button == 0x4000 ? "X" : button == 0x8000 ? "Y" : button == 0x100 ? "LB"
                 : button == 0x200  ? "RB" : button == 0x40 ? "LS" : button == 0x80 ? "RS" : button == 9 ? "LT" : button == 10 ? "RT" : "";
        }

        bool ModifyOnQ() { return settings::Effective()->GetBool("Workshop", "bModifyOnQ", true); }
        bool Preview3D() { return settings::Effective()->GetBool("Workshop", "bPreview", true); }
        bool RefusalReasons() { return settings::Effective()->GetBool("Workshop", "bRefusalReasons", true); }

        void (*g_holdDistance)(const RE::Workshop::ContextData&, bool, float){};
        bool (*g_freeMove)(const RE::Workshop::ContextData&){};
        bool g_pulling{};

        // FO4 undoes a distance step whose point on the look line is under the ground, whichever way it went, so an object
        // out past that point could not be pulled back either. Nearer is always allowed.
        bool FreeMove(const RE::Workshop::ContextData& context) { return g_freeMove(context) || g_pulling; }

        // Each wheel notch and adjusting stick move while our menu is on; with it off FO4's own reach holds. The reach is
        // lent to the engine for this step only: Workshop::Update also starts a new object at twice its radius up to
        // fMaxPushAwayDistance, so a raised setting starts large objects past the ground in view.
        void HoldDistance(const RE::Workshop::ContextData& context, bool push, float gain) {
            auto* gameSettings = RE::GameSettingCollection::GetSingleton();
            auto* max = gameSettings ? gameSettings->GetSetting("fMaxPushAwayDistance") : nullptr;
            static auto* step = RE::GetINISetting("fItemHoldDistantSpeed:Workshop");
            if (!max || !step || !Enabled()) return g_holdDistance(context, push, gain);
            static REL::Relocation<RE::NiPoint3*> held{ids::Workshop::PlacementItemTranslLS};
            const float stockMax = max->GetFloat(), stockStep = step->GetFloat(), before = held->y;
            const auto wanted = static_cast<float>(std::clamp(settings::Effective()->GetFloat("Workshop", "fMaxGrabDistance", 6144.0), 1024.0, 16384.0));
            const float scale = HoldStepScale(before, stockMax, wanted);
            max->SetFloat(std::max(stockMax, wanted));
            step->SetFloat(stockStep * scale);
            g_pulling = !push;
            g_holdDistance(context, push, gain);
            // A long step the ground or the build area refused may still have room for FO4's own.
            if (push && scale > 1.0F && held->y == before) {
                step->SetFloat(stockStep);
                g_holdDistance(context, push, gain);
            }
            g_pulling = false;
            max->SetFloat(stockMax);
            step->SetFloat(stockStep);
        }

        Keys KeysFor(bool gamepad) {
            auto keys = DefaultKeys(gamepad);
            // OnButtonEvent reads the workshop's Jump as YButton.
            const std::pair<const char*, std::string*> events[]{
                {"Accept", &keys.accept}, {"Cancel", &keys.cancel}, {"RShoulder", &keys.tag}, {"XButton", &keys.x}, {"Jump", &keys.y},
                {"CloseMenu", &keys.exit}};
            for (const auto& [event, name] : events)
                if (auto key = NameOf(event, gamepad); !key.empty()) *name = std::move(key);
            // Unbound keys keep their default label.
            const auto bound = [&](const char* id, std::string& name) {
                if (gamepad) {
                    if (const auto* pad = PadHintName(keybinds::Pad(id))) name = pad;
                } else if (auto key = keybinds::KeyName(id); !key.empty()) name = std::move(key);
            };
            bound("workshopModeKey", keys.mode);
            bound("workshopOptionsKey", keys.options);
            if (!gamepad)
                if (auto previous = keybinds::KeyName("workshopPrevCategoryKey"), next = keybinds::KeyName("workshopNextCategoryKey");
                    !previous.empty() && !next.empty())
                    keys.categories = previous + "/" + next;
            if (!gamepad)
                keys.navigate = NavigateKeys(NameOf("AlternateControlsKey", false),
                                             {NameOf("Forward", false), NameOf("StrafeLeft", false), NameOf("Back", false), NameOf("StrafeRight", false)});
            return keys;
        }

        std::unordered_map<std::string, std::string> Labels() {
            std::unordered_map<std::string, std::string> labels;
            for (const auto* key : {"$BUILD", "$MODIFY", "$SELECT", "$MOVE", "$PLACE", "$REPAIR", "$ATTACH WIRE", "$SCRAP", "$STORE", "$CANCEL",
                                    "$EXIT", "$CATEGORIES", "$TAG FOR SEARCH", "$OPTIONS", "$None", "$Place", "$Select", "$Delete",
                                    "$WNPC_Command", "$WNPC_Move", "$WNPC_Caravan", "$Assign", "$Go", "$CONNECT INPUT", "$CONNECT OUTPUT"}) {
                auto text = fusionframework::translations::Translate(key);
                if (!text.empty() && text != key) labels.emplace(key, std::move(text));
            }
            return labels;
        }

        std::string GameSetting(std::string_view name) {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting(name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString ? std::string(setting->GetString()) : std::string{};
        }

        RE::TESObjectREFR* WorkshopRef() { return g_workshop.get().get(); }

        // The buttons the stock bar shows: Workshop's own ButtonBackground_mc, or ButtonBarMenu's bar when redirected there.
        std::vector<StockButton> StockButtons(const Value& menuObj) {
            namespace stock = lockterm::stock;
            auto hints = stock::Hints(stock::Member(menuObj, "ButtonBackground_mc"));
            if (std::ranges::none_of(hints, &stock::Hint::visible)) hints = stock::ButtonBarHints();
            std::vector<StockButton> buttons;
            for (const auto& hint : hints) {
                const auto slot = hint.visible ? StockSlot(hint.label) : std::nullopt;
                if (!slot) continue;
                buttons.push_back({*slot, hint.label, hint.key, hint.enabled});
            }
            return buttons;
        }

        // A thumbnail the engine streams, archives included (how TerminalMenu::SetDisplayImage loads one).
        ImTextureID EngineThumbnail(const std::string& path) {
            if (path.empty()) return {};
            auto& textures = g_session.textures;
            auto found = textures.find(path);
            if (found == textures.end()) {
                if (textures.size() >= kMaxThumbnails) return {};
                using Demand = std::uint32_t (*)(const char*, RE::NiPointer<RE::NiTexture>&, bool, bool, std::uint32_t, bool, bool, bool);
                static REL::Relocation<Demand> demand{ids::Workshop::DemandTexture};
                RE::NiPointer<RE::NiTexture> texture;
                if (demand(path.c_str(), texture, true, false, 0, false, false, true) != 0) texture.reset();
                found = textures.emplace(path, std::move(texture)).first;
            }
            // BSGraphics::Texture starts with its shader resource view in OG and NG/AE.
            const auto* texture = found->second.get();
            return reinterpret_cast<ImTextureID>(texture && texture->rendererTexture ? *reinterpret_cast<void* const*>(texture->rendererTexture) : nullptr);
        }

        std::string BlockingMenu() {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return {};
            const RE::BSAutoReadLock lock{RE::UI::GetMenuMapRWLock()};
            std::string covering;
            for (const auto& [name, entry] : ui->menuMap) {
                const auto* menu = entry.menu.get();
                if (!menu || !menu->OnStack()) continue;
                const std::string_view view(name.c_str());
                if (!BlocksWorkshop(view, menu->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kUsesMenuContext,
                                                               RE::UI_MENU_FLAGS::kUsesCursor)))
                    continue;
                if (!OnlyCoversWorkshop(view)) return std::string(view);
                covering = view;
            }
            return covering;
        }

        // Strings and the edit target the state points at live here until the next call.
        struct StateText {
            std::string category, tile;
            RE::NiPointer<RE::TESObjectREFR> target;
        };
        FUSIONHUD_WorkshopState StateOf(StateText& text) {
            const auto& s = g_session;
            FUSIONHUD_WorkshopState state{};
            state.size = sizeof(state);
            state.workshop = WorkshopRef();
            state.modify = s.modify;
            if (s.open.kind == CategoryKey::Kind::Provider) {
                text.category = s.open.id;
                text.tile = s.tile;
                state.category = text.category.c_str();
                state.tile = text.tile.empty() ? nullptr : text.tile.c_str();
            }
            if (s.entry < s.tree.recipes.size()) {
                const auto& entry = s.tree.recipes[s.entry];
                state.recipe = entry.recipe;
                state.object = entry.object;
                state.node = entry.node;
                state.buildable = engine::AvailableSelected() && engine::Budget() < 1;
            }
            text.target = s.target.ref.get();
            if (text.target && text.target->IsDeleted()) text.target.reset();
            state.target = text.target.get();
            state.holding = s.target.holding;
            state.wire = s.target.wire;
            state.unbuildable = s.unbuildable;
            state.gamepad = s.gamepad;
            return state;
        }

        const engine::Entry* SelectedEntry() {
            const auto& s = g_session;
            return s.entry < s.tree.recipes.size() ? &s.tree.recipes[s.entry] : nullptr;
        }

        std::string_view BuildBlocker(const engine::Entry* entry) {
            if (!entry) return "nothing selected";
            if (!entry->placementSupported) return "this variant cannot be placed";
            if (!engine::SelectedNodeMatches(*entry)) return "workshop selection differs from the menu";
            if (!engine::AvailableSelected()) return "not enough materials, or the recipe's conditions fail (perk)";
            if (!(engine::Budget() < 1)) return "the workshop budget is full";
            if (engine::ModifyMode()) return "workshop is in edit mode";
            if (!engine::SelectedRecipeMatches(*entry)) return "no placement preview for the selection";
            return {};
        }

        // FO4's perk panel rows (UpdateRequirements' perkData): the stock movie gives perkData a setter only, so its rules
        // are repeated here. Each HasPerk condition's perk names the chain's first rank with the condition's rank counted
        // from it; the row is red until the perk is owned.
        void AddPerkRows(const RE::BGSConstructibleObject& recipe, std::vector<camp::CardRow>& rows) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (const auto* item = recipe.conditions.head; item; item = item->next) {
                auto* perk = item->data.functionData.function == RE::SCRIPT_OUTPUT::kScript_HasPerk
                                 ? static_cast<RE::BGSPerk*>(item->data.functionData.param[0])
                                 : nullptr;
                if (!perk) continue;
                const RE::BGSPerk* first = perk;
                for (const auto* rank = perk; rank->nextPerk; rank = rank->nextPerk)
                    if (rank->data.level > rank->nextPerk->data.level) {
                        first = rank->nextPerk;
                        break;
                    }
                std::uint32_t level = 1;
                for (const auto* rank = first; rank->nextPerk && rank != perk; rank = rank->nextPerk) ++level;
                rows.push_back({.label = std::format("{} {}", RE::TESFullName::GetFullName(*first), level),
                                .missing = !player || player->GetPerkRank(perk) == 0});
            }
        }

        struct Material {
            std::string name;
            std::optional<MaterialCounts> counts;
        };

        std::vector<Material> Materials(RE::WorkshopMenu& stock, const engine::Entry& entry) {
            std::vector<Material> rows;
            if (!entry.placementSupported || !engine::CardMatchesSelection(entry)) return rows;
            static REL::Relocation<void (*)(RE::WorkshopMenu*, bool)> update{ids::Workshop::UpdateRequirements};
            // Stock lists materials only when Workshop::GetRecipe(highlighted object) is the selected recipe, and GetRecipe
            // keeps one recipe per base, the last loaded; with nothing highlighted, stock lists the selected recipe.
            auto* highlighted = RE::Workshop::GetPlacementItem();
            const auto held = *highlighted;
            *highlighted = {};
            update(&stock, false);
            *highlighted = held;
            Value list;
            if (!stock.menuObj.GetMember("requirements", &list) || !list.IsArray()) return rows;
            for (std::uint32_t i = 0; i < list.GetArraySize(); ++i) {
                Value item, label, count;
                if (!list.GetElement(i, &item) || !item.GetMember("text", &label) || !label.IsString()) continue;
                item.GetMember("counts", &count);
                rows.push_back({MaterialName(label.GetString()), count.IsString() ? ParseMaterialCounts(count.GetString()) : std::nullopt});
            }
            return rows;
        }

        std::vector<camp::CardRow> RequirementRows(RE::WorkshopMenu& stock, const engine::Entry& entry) {
            std::vector<camp::CardRow> rows;
            if (!engine::CardMatchesSelection(entry)) return rows;
            // FO4 shows a recipe's perks apart from its materials, first and without a count.
            AddPerkRows(*entry.recipe, rows);
            // Tag for Search marks components (FavoritesManager), matched to the stock rows by name as TagForSearch does.
            auto* favorites = RE::FavoritesManager::GetSingleton();
            const auto tagged = [&](std::string_view name) {
                if (!favorites || !entry.recipe->requiredItems) return false;
                for (const auto& item : *entry.recipe->requiredItems) {
                    auto* object = item.first ? item.first->As<RE::TESBoundObject>() : nullptr;
                    if (object && RE::TESFullName::GetFullName(*object) == name) return favorites->IsComponentFavorite(object);
                }
                return false;
            };
            for (const auto& material : Materials(stock, entry)) {
                camp::CardRow row{.label = itemsorter::Stripped(material.name), .tagged = tagged(material.name)};
                if (material.counts) {
                    row.value = std::format("{}/{}", material.counts->available, material.counts->required);
                    row.missing = material.counts->available < material.counts->required;
                }
                rows.push_back(std::move(row));
            }
            return rows;
        }

        void TagForSearch(RE::WorkshopMenu& stock, const engine::Entry& entry) {
            auto* favorites = RE::FavoritesManager::GetSingleton();
            if (!entry.recipe || !entry.recipe->requiredItems || !favorites) return;
            const auto materials = Materials(stock, entry);
            std::vector<std::pair<RE::TESBoundObject*, TagComponent>> components;
            for (const auto& item : *entry.recipe->requiredItems) {
                auto* object = item.first ? item.first->As<RE::TESBoundObject>() : nullptr;
                const auto name = object ? RE::TESFullName::GetFullName(*object) : std::string_view{};
                if (name.empty()) continue;
                const auto row = std::ranges::find(materials, name, &Material::name);
                components.push_back({object, {favorites->IsComponentFavorite(object), row == materials.end() || !row->counts ? 0 : row->counts->available,
                                               item.second.i}});
            }
            std::vector<TagComponent> states;
            for (const auto& [object, state] : components) states.push_back(state);
            const auto action = NextTagAction(states);
            for (const auto& [object, state] : components)
                if (ShouldToggle(action, state)) favorites->ToggleComponentFavorite(object);
            if (action != TagAction::None) RE::UIUtils::PlayMenuSound("UIMenuOK");
        }

        Tile RecipeTile(std::uint32_t index, const RecipeFacts& facts, const provided::Recipe& extra) {
            const auto& entry = g_session.tree.recipes[index];
            Tile tile{.key = {index, {}}, .label = extra.label.value_or(entry.label), .state = StateOf(facts)};
            tile.thumbnail = EngineThumbnail(extra.thumbnail);
            if (!tile.thumbnail) tile.thumbnailFile = extra.thumbnailFile;
            return tile;
        }

        // Asked only for tiles near the selection: describing and baking a whole build mod's tab stalled the menu.
        std::string PictureFile(const Tile& tile) {
            const auto& recipes = g_session.tree.recipes;
            if (tile.thumbnail || !tile.thumbnailFile.empty() || !tile.key.id.empty() || tile.key.entry >= recipes.size()) return tile.thumbnailFile;
            return icons::Thumbnail(recipes[tile.key.entry].recipe, recipes[tile.key.entry].object);
        }

        std::vector<Tile> FolderTiles(const std::vector<std::uint32_t>& folder) {
            const Timed timed(Cost::Tiles);
            auto& s = g_session;
            struct Shown {
                std::uint32_t index;
                RecipeFacts facts;
                provided::Recipe extra;
            };
            std::vector<Shown> page;
            std::vector<std::uintptr_t> groups;
            const auto [first, last] = modify::PrefixSpan(s.tree.recipes, folder, &engine::Entry::path);
            for (auto i = static_cast<std::uint32_t>(first); i < last; ++i) {
                const auto& entry = s.tree.recipes[i];
                if (!engine::Within(entry, folder)) continue;
                auto extra = provided::RecipeOf(entry.node, entry.recipe, entry.object);
                if (extra.hide) continue;
                auto facts = engine::Facts(entry, WorkshopRef(), s.filter == Filter::Buildable);
                facts.learned = extra.learned.value_or(true);
                if (!MatchesFilter(facts, s.filter)) continue;
                const void* group = extra.variantGroup ? extra.variantGroup : entry.node->sourceFormListRecipe;
                groups.push_back(reinterpret_cast<std::uintptr_t>(group));
                page.push_back({i, facts, std::move(extra)});
            }
            std::vector<Tile> tiles;
            for (const auto& group : GroupRecipes(groups)) {
                const auto& lead = page[group.lead];
                auto tile = RecipeTile(lead.index, lead.facts, lead.extra);
                if (group.members.size() > 1) {
                    const auto* list = s.tree.recipes[lead.index].node->sourceFormListRecipe;
                    const auto* created = list ? list->GetCreatedItem() : nullptr;
                    const auto name = !lead.extra.variantGroupName.empty() ? std::string_view(lead.extra.variantGroupName)
                                      : created ? RE::TESFullName::GetFullName(*created) : std::string_view{};
                    tile.group = name.empty() ? tile.label : std::string(name);
                    for (const auto member : group.members) tile.variants.push_back(RecipeTile(page[member].index, page[member].facts, page[member].extra));
                    tile.state = GroupState(tile.variants);
                }
                tiles.push_back(std::move(tile));
            }
            return tiles;
        }

        std::uint32_t EntryOfRecipe(const void* recipe) {
            const auto found = recipe ? g_session.recipeEntries.find(recipe) : g_session.recipeEntries.end();
            return found != g_session.recipeEntries.end() ? found->second : kNoEntry;
        }

        std::vector<Tile> ProviderTiles(const FUSIONHUD_WorkshopState& state, const CategoryKey& key, std::vector<provided::Tile>& raw) {
            const Timed timed(Cost::Tiles);
            auto& s = g_session;
            raw = provided::Tiles(state, key.provider, key.id);
            std::vector<Tile> tiles;
            for (const auto& row : raw) {
                const auto entry = EntryOfRecipe(row.recipe);
                Tile tile{.key = {entry, row.id}, .label = row.label, .state = static_cast<camp::TileState>(row.state), .action = row.action};
                if (entry != kNoEntry) {
                    auto facts = engine::Facts(s.tree.recipes[entry], WorkshopRef(), true);
                    tile.state = StateOf(facts);
                }
                tile.thumbnail = EngineThumbnail(row.thumbnail);
                if (!tile.thumbnail) tile.thumbnailFile = row.thumbnailFile;
                tiles.push_back(std::move(tile));
            }
            return tiles;
        }

        bool Contains(const std::vector<Category>& categories, const CategoryKey& key) {
            return std::ranges::any_of(categories, [&](const Category& category) {
                return category.key == key || std::ranges::any_of(category.subs, [&](const auto& sub) { return sub.key == key; });
            });
        }

        std::string Lowered(std::string text) {
            for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        const std::unordered_map<std::string, std::string>& CategoryIcons() {
            static const auto icons = [] {
                std::unordered_map<std::string, std::string> map;
                std::vector<std::filesystem::path> files;
                std::error_code error;
                for (const auto& entry : pathtext::Entries("Data/F4SE/Plugins/FusionHUD/WorkshopIcons"))
                    if (entry.is_regular_file(error) && Lowered(pathtext::Utf8(entry.path().extension())) == ".json") files.push_back(entry.path());
                std::ranges::sort(files);
                for (const auto& path : files) {
                    std::ifstream in(path, std::ios::binary);
                    const auto file = nlohmann::json::parse(in, nullptr, false);
                    if (file.is_discarded()) spdlog::warn("workshop icons: {} is not JSON; skipped", pathtext::Utf8(path.filename()));
                    else ReadCategoryIcons(file, map);
                }
                if (!map.empty()) spdlog::info("workshop icons: {} category icons from {} files", map.size(), files.size());
                return map;
            }();
            return icons;
        }

        std::string FolderIcon(const RE::BGSKeyword* keyword, const std::string& label) {
            if (!keyword) return ModdedCategoryIcon(label);
            const auto key = modify::Identity(keyword);
            const auto formKey = Lowered(std::format("{:06X}:{}", key.object, key.plugin));
            const std::string editorID = keyword->formEditorID.c_str() ? keyword->formEditorID.c_str() : "";
            const auto& overrides = CategoryIcons();
            for (const auto& name : {Lowered(editorID), formKey})
                if (const auto found = overrides.find(name); !name.empty() && found != overrides.end() &&
                    (KnownIconKey(found->second) || fusionui::icons::HasArt(found->second)))
                    return found->second;
            if (!(keyword->GetFormID() >> 24)) return CategoryIconKey(keyword->GetFormID());
            return ModdedCategoryIcon(editorID.empty() ? formKey : editorID);
        }

        std::vector<Category> FolderCategories() {
            auto& s = g_session;
            std::vector<Category> categories;
            std::vector<bool> hidden(s.tree.folders.size());
            std::vector<provided::Category> decorations(s.tree.folders.size());
            for (std::size_t i = 0; i < s.tree.folders.size(); ++i) {
                const auto& folder = s.tree.folders[i];
                if (folder.parent != UINT32_MAX && hidden[folder.parent]) {
                    hidden[i] = true;
                    continue;
                }
                decorations[i] = provided::CategoryOf(folder.node, folder.node->filterKeyword);
                hidden[i] = decorations[i].hide;
            }
            for (std::size_t i = 0; i < s.tree.folders.size(); ++i) {
                const auto& folder = s.tree.folders[i];
                if (folder.parent != UINT32_MAX || hidden[i]) continue;
                const auto* keyword = folder.node->filterKeyword;
                const auto icon = FolderIcon(keyword, folder.label);
                Category category{.key = {CategoryKey::Kind::Folder, folder.path},
                                  .label = decorations[i].label.value_or(folder.label),
                                  .icon = decorations[i].icon.value_or(icon)};
                for (std::size_t j = 0; j < s.tree.folders.size(); ++j) {
                    const auto& child = s.tree.folders[j];
                    if (hidden[j] || child.path.size() <= folder.path.size() || !std::equal(folder.path.begin(), folder.path.end(), child.path.begin()))
                        continue;
                    category.subs.push_back({{CategoryKey::Kind::Folder, child.path}, decorations[j].label.value_or(child.label), {}});
                }
                categories.push_back(std::move(category));
            }
            return categories;
        }

        std::vector<Category> ReadCategories(const std::vector<provided::ProviderCategory>& extra) {
            auto& s = g_session;
            std::vector<Category> categories;
            const auto add = [&](bool first) {
                for (const auto& category : extra)
                    if (category.modify == s.modify && category.first == first)
                        categories.push_back({.key = {CategoryKey::Kind::Provider, {}, category.provider, category.id},
                                              .label = category.label,
                                              .icon = category.icon.empty() ? "camp.category.misc" : category.icon,
                                              .enabled = category.enabled});
            };
            if (s.modify) {
                categories.push_back({.key = {CategoryKey::Kind::Edit}, .label = Translate("$EDIT", "EDIT"), .icon = "camp.category.edit"});
                add(true);
                add(false);
                return categories;
            }
            add(true);
            if (s.folderCategories.empty()) s.folderCategories = FolderCategories();
            categories.insert(categories.end(), s.folderCategories.begin(), s.folderCategories.end());
            add(false);
            return categories;
        }

        void RefreshTree() {
            auto& s = g_session;
            if (!s.tree.recipes.empty() && s.treeGeneration == engine::TreeGeneration()) return;
            s.treeGeneration = engine::TreeGeneration();
            s.tree = engine::ReadTree();
            s.folderCategories.clear();
            s.recipeEntries.clear();
            for (std::uint32_t i = 0; i < s.tree.recipes.size(); ++i) s.recipeEntries.emplace(s.tree.recipes[i].recipe, i);
        }

        bool Read(RE::WorkshopMenu& stock) {
            auto& s = g_session;
            RefreshTree();
            if (s.tree.recipes.empty() || s.tree.folders.empty()) return false;
            // The engine idles in edit mode at entry and on unaffordable recipes, so it can't define Build / Modify; an
            // object picked up in Build (a provider's blueprint placement excepted) is Modify's.
            const bool placingBlueprint = s.frame.blueprintBudget && *s.frame.blueprintBudget >= 0;
            if (!s.modify && engine::EditingObject() && !placingBlueprint) {
                s.modify = true;
                s.open = {CategoryKey::Kind::Edit};
            } else if (s.modify && s.open.kind == CategoryKey::Kind::Edit && !engine::ModifyMode()) {
                engine::SetModifyMode(true, s.frame.unbuildableGhost);
            }
            // As in FO4, a recipe's ghost is out only while the item row is picked from; on the categories the
            // crosshair picks placed objects.
            const bool picking = !s.modify && s.ui.nav.focus != camp::Focus::Categories;
            if (!s.modify && !picking && !engine::ModifyMode() && !placingBlueprint) engine::SetModifyMode(true, s.frame.unbuildableGhost);
            StateText text;
            auto state = StateOf(text);
            const auto extra = provided::Categories(state);
            auto categories = ReadCategories(extra);
            if (!Contains(categories, s.open)) {
                s.open = s.modify ? CategoryKey{CategoryKey::Kind::Edit} : !categories.empty() ? categories.front().key : CategoryKey{};
                if (!s.modify && Contains(categories, s.build)) s.open = s.build;
            }
            if (!s.modify) s.build = s.open;
            for (auto& category : categories)
                if (category.key.kind == CategoryKey::Kind::Folder) category = LevelOf(category, s.open);

            std::vector<Tile> items;
            std::vector<provided::Tile> raw;
            s.entry = kNoEntry;
            s.preview = nullptr;
            const bool providerCategory = s.open.kind == CategoryKey::Kind::Provider;
            if (s.open.kind == CategoryKey::Kind::Folder) {
                items = FolderTiles(s.open.path);
                s.tile.clear();
                const auto selectedIn = [&](const Tile& tile) { return tile.key.entry < s.tree.recipes.size() && engine::SelectedNodeMatches(s.tree.recipes[tile.key.entry]); };
                for (const auto& tile : items) {
                    if (selectedIn(tile)) s.entry = tile.key.entry;
                    for (const auto& variant : tile.variants)
                        if (selectedIn(variant)) s.entry = variant.key.entry;
                }
                if (s.entry == kNoEntry && picking)
                    for (const auto& tile : items)
                        if (engine::SelectRecipe(s.tree.recipes[tile.key.entry], s.frame.unbuildableGhost)) {
                            s.entry = tile.key.entry;
                            break;
                        }
            } else if (providerCategory) {
                items = ProviderTiles(state, s.open, raw);
                const auto key = s.open.provider + '\n' + s.open.id;
                auto& choice = s.choices[key];
                auto& flagged = s.flagged[key];
                const auto mark = std::ranges::find_if(raw, &provided::Tile::selected);
                if (mark != raw.end() && mark->id != flagged) choice = mark->id;
                flagged = mark != raw.end() ? mark->id : std::string{};
                if (std::ranges::none_of(raw, [&](const provided::Tile& row) { return row.id == choice; }))
                    choice = mark != raw.end() ? mark->id : raw.empty() ? std::string{} : raw.front().id;
                s.tile = choice;
                if (const auto found = std::ranges::find(raw, choice, &provided::Tile::id); found != raw.end()) {
                    s.preview = found->preview;
                    s.entry = EntryOfRecipe(found->recipe);
                    if (s.entry != kNoEntry && picking && !engine::SelectedNodeMatches(s.tree.recipes[s.entry]) &&
                        !engine::SelectRecipe(s.tree.recipes[s.entry], s.frame.unbuildableGhost))
                        s.entry = kNoEntry;
                }
            } else {
                s.tile.clear();
            }
            s.target = s.modify ? engine::ReadEditTarget(WorkshopRef()) : engine::EditTarget{};

            state = StateOf(text);
            const auto* entry = SelectedEntry();
            s.unbuildable = nullptr;
            if (entry && picking && s.frame.unbuildableGhost && entry->placementSupported && engine::SelectedNodeMatches(*entry) &&
                !(engine::AvailableSelected() && engine::Budget() < 1))
                s.unbuildable = entry->object;
            state.unbuildable = s.unbuildable;
            s.frame = provided::FrameOf(state);
            // Coming back to the item row, or after a Modify scrap, the workshop is in edit mode under Build, and only
            // picking another recipe makes the ghost again.
            if (entry && picking && engine::ModifyMode() && !engine::EditingObject() && engine::SelectedNodeMatches(*entry) && !placingBlueprint)
                engine::RefreshSelectedPlacement(entry->placementSupported, s.frame.unbuildableGhost);

            MenuData data;
            data.modify = s.modify;
            data.open = s.open;
            data.providerCategory = providerCategory;
            data.categories = std::move(categories);
            data.items = std::move(items);
            data.selected = providerCategory ? TileKey{s.entry, s.tile} : TileKey{s.entry, {}};
            data.filter = s.filter;
            data.gamepad = fusionui::PromptDevice(s.gamepad ? fusionui::Device::Gamepad : fusionui::Device::KeyboardMouse) == fusionui::Device::Gamepad;
            data.keys = KeysFor(data.gamepad);
            data.modifyOnQ = ModifyOnQ();
            data.stock = StockButtons(stock.menuObj);
            // With a ghost out FO4 picks no actor, so its bar keeps Build's keys whoever stands in the crosshair.
            const auto settler = !s.modify && StockOnlyButton(data.stock, Slot::A) ? engine::ReadEditTarget(WorkshopRef()) : engine::EditTarget{};
            data.labels = Labels();
            data.budget = engine::Budget();
            if (s.frame.budget) std::tie(data.budget, data.budgetStored) = *s.frame.budget;
            else data.settlement = engine::ReadSettlement(WorkshopRef());
            data.blueprintBudget = s.frame.blueprintBudget.value_or(-1.0F);
            const auto blocker = BuildBlocker(entry);
            data.canBuild = !s.modify && entry && blocker.empty() && !s.frame.blocker;
            data.message = s.frame.message ? *s.frame.message : s.frame.blocker ? *s.frame.blocker : std::string{};
            // From the build camera FO4 labels a settler Move and Scrap like an object.
            const bool outOfReach = s.target.settler && !s.target.holding && !StockOnlyButton(data.stock, Slot::A);
            data.target = (s.target.id != 0 && !outOfReach) || settler.settler;
            data.targetName = s.target.label;
            data.holding = s.target.holding;
            data.wire = s.target.wire;
            data.canWire = s.target.canWire;
            data.canRepair = s.target.canRepair;
            data.canClean = settings::Effective()->GetBool("Workshop", "bCleanWorkshop", true) && data.settlement && !data.holding && !modify::Placing() && !clean::Running();
            data.cleanQuestion = clean::Asking();
            if (auto progress = clean::Progress(); !progress.empty()) data.message = std::move(progress);
            data.cyclesPlacement = placement::Cycling();
            data.placement = placement::ModeLabel();
            data.passInput = s.frame.passInput;
            data.cameraDot = s.frame.cameraDot;
            data.help = {s.frame.helpTop, s.frame.helpBottom};
            data.hostHints = s.frame.hostHints.value_or(true);
            data.listTitle = s.frame.listTitle;
            data.list = s.frame.list;
            for (const auto& hint : s.frame.hints) {
                Hint shown{hint.provider, hint.id, hint.event, hint.key, hint.gamepad, hint.label, hint.keyboard, hint.enabled};
                if (shown.key.empty()) shown.key = !hint.event.empty() ? NameOf(hint.event, data.gamepad) : hint.keyboard ? KeyName(hint.keyboard) : "";
                if (data.gamepad && shown.gamepad.empty() && !hint.event.empty()) shown.gamepad = NameOf(hint.event, true);
                data.hints.push_back(std::move(shown));
            }
            // No event, so the hint only labels its key; the placement input hook takes the press.
            if (auto mode = placement::Hint(); mode && data.list.empty())
                if (const auto* pad = PadHintName(keybinds::Pad("placementCycleKey")); mode->first || pad)
                    data.hints.push_back({.key = mode->first ? KeyName(mode->first) : "", .gamepad = pad ? pad : "", .label = std::move(mode->second), .enabled = true});

            const bool editCard = s.modify && s.open.kind == CategoryKey::Kind::Edit;
            if (auto* world = Scenery()) {
                world->building = !editCard;
                if (editCard && world->ref && !placingBlueprint && !engine::EditingObject()) {
                    data.scenery = world->ref;
                    if (data.CanScrapScenery()) data.targetName = world->label;
                }
            }
            auto& card = data.card;
            std::vector<camp::CardRow> assigned, requirements, inputs, produces, scrap;
            const auto supplyLine = data.Label("$WNPC_Caravan", "Supply Line");
            if (settler.settler) {
                card.name = settler.label;
                assigned = AssignmentRows(*settler.settler, supplyLine);
            } else if (editCard) {
                if (s.target.id) {
                    card.name = s.target.label;
                    if (s.target.built) card.built = std::to_string(s.target.built);
                    card.stored = static_cast<int>(s.target.stored);
                    if (s.target.settler) assigned = AssignmentRows(*s.target.settler, supplyLine);
                    if (text.target)
                        for (auto& [component, count] : engine::ScrapRewards(*text.target))
                            scrap.push_back({.label = std::move(component), .value = std::to_string(count)});
                }
            } else if (entry) {
                card.name = entry->label;
                for (const auto& tile : data.items) {
                    if (tile.key.entry == s.entry) card.name = tile.label;
                    for (const auto& variant : tile.variants)
                        if (variant.key.entry == s.entry) card.name = variant.label;
                }
                card.stored = static_cast<int>(engine::StoredCount(entry->object));
                requirements = RequirementRows(stock, *entry);
                const auto ratings = engine::RatingsOf(*entry);
                if (const auto power = PowerRequired(ratings))
                    inputs.push_back({.icon = "camp.category.power", .label = GameSetting("sWorkshopRatingPower"), .value = std::to_string(power)});
                for (const auto& row : ProducedRows(ratings))
                    produces.push_back({.icon = row.power ? "camp.category.power" : "", .label = GameSetting(row.setting), .value = row.amount});
                if (!entry->placementSupported && data.message.empty()) data.message = fusionhud::i18n::Text("$FusionHUD_UnsupportedBuildVariant", "This variant can't be placed.");
            } else if (providerCategory) {
                if (const auto found = std::ranges::find(raw, s.tile, &provided::Tile::id); found != raw.end()) card.name = found->label;
            }
            // Build's providers describe the selected recipe, not the settler in view.
            const auto extraCard = settler.settler ? provided::Card{} : provided::CardOf(state);
            if (extraCard.name) card.name = *extraCard.name;
            if (extraCard.banner) card.banner = *extraCard.banner;
            if (extraCard.description) card.description = *extraCard.description;
            if (extraCard.built) card.built = *extraCard.built;
            if (extraCard.stored) card.stored = *extraCard.stored;
            if (extraCard.requirements) requirements.clear();
            for (const auto& row : extraCard.rows) {
                auto& section = row.section == 0 ? requirements : row.section == 1 ? inputs : produces;
                section.push_back({.icon = row.icon, .label = row.label, .value = row.value, .missing = row.missing});
            }
            if (!card.name.empty()) {
                card.sections.push_back({fusionhud::i18n::Text("$FusionHUD_AssignedTo", "Assigned To:"), std::move(assigned)});
                card.sections.push_back({fusionhud::i18n::Text("$FusionHUD_BuildRequirements", "Build Requirements:"), std::move(requirements), true});
                card.sections.push_back({fusionhud::i18n::Text("$FusionHUD_InputRequirements", "Input Requirements:"), std::move(inputs)});
                card.sections.push_back({Translate("$Produces", "Produces:"), std::move(produces)});
                card.sections.push_back({fusionhud::i18n::Text("$FusionHUD_ScrapReturns", "Scrapping Returns:"), std::move(scrap)});
            }
            if (editCard && !CardHasContent(card)) card = {};
            if (data.CanScrapScenery() && card.name.empty()) card.name = data.targetName;
            {
                std::lock_guard lock(g_viewMutex);
                data.cardExpandable = g_cardExpandable;
            }
            s.data = std::move(data);
            return true;
        }

        // Stock WorkshopMenu plays these around its own PlaceCurrentReference call, so calling it directly is silent.
        void PlayPlacementSound(const engine::Entry& entry, bool placed) {
            if (!placed) return RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
            auto* audio = RE::BSAudioManager::GetSingleton();
            RE::BSSoundHandle handle;
            if (entry.recipe && entry.recipe->putdownSound && audio && audio->GetSoundHandle(handle, entry.recipe->putdownSound, 0.0F, 0x10))
                handle.Play();
            else RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownGeneric");
        }

        void Notify(std::int32_t action, const std::string& provider = {}, const std::string& id = {}, std::uint32_t value = 0) {
            StateText text;
            provided::Action(StateOf(text), action, provider, id, value);
        }

        std::string ProviderOfTile() { return g_session.open.kind == CategoryKey::Kind::Provider ? g_session.open.provider : std::string{}; }

        void Refuse(RE::WorkshopMenu& stock, const engine::Entry& entry, bool placeFailed = false) {
            auto& s = g_session;
            if (!RefusalReasons() || !engine::SelectedNodeMatches(entry) || engine::ModifyMode()) return;
            RefusalFacts facts{.placeable = entry.placementSupported, .available = engine::AvailableSelected() != 0, .placeFailed = placeFailed};
            if (entry.recipe) {
                std::vector<camp::CardRow> perks;
                AddPerkRows(*entry.recipe, perks);
                for (auto& row : perks)
                    if (row.missing) facts.missingPerks.push_back(std::move(row.label));
            }
            for (auto& material : Materials(stock, entry))
                if (material.counts) facts.materials.push_back({std::move(material.name), material.counts->available, material.counts->required});
            if (!(engine::Budget() < 1)) facts.budgetFull = GameSetting("sWorkshopCanBuildNoMore");
            if (s.frame.blocker) facts.provider = *s.frame.blocker;
            s.refusal = RefusalOf(facts);
            s.refusedAt = Clock::now();
        }

        void Perform(RE::WorkshopMenu& stock, const Request& request) {
            auto& s = g_session;
            const auto ignore = [&](std::string_view reason) { spdlog::info("workshop: request {} ignored: {}", static_cast<int>(request.act), reason); };
            switch (request.act) {
                case Act::Exit:
                    spdlog::info("workshop: leaving the workshop");
                    engine::ExitWorkshop();
                    break;
                case Act::Mode: {
                    const bool modify = request.value == 1;
                    if (!engine::SetModifyMode(modify, s.frame.unbuildableGhost)) return ignore("the workshop did not switch mode");
                    s.modify = modify;
                    s.open = modify ? CategoryKey{CategoryKey::Kind::Edit} : s.build;
                    s.ui.nav = {};
                    s.ui.panel = Panel::None;
                    spdlog::info("workshop: {} mode", modify ? "Modify" : "Build");
                    break;
                }
                case Act::Category:
                    s.open = request.category;
                    if (!s.modify) s.build = s.open;
                    if (s.open.kind == CategoryKey::Kind::Provider) Notify(FUSIONHUD_WORKSHOP_CATEGORY, s.open.provider, s.open.id);
                    // Modify's Edit wants the workshop in edit mode; a provider's list may stage its own ghost.
                    if (s.modify && s.open.kind == CategoryKey::Kind::Edit && !engine::ModifyMode()) engine::SetModifyMode(true, s.frame.unbuildableGhost);
                    break;
                case Act::Select:
                    if (!request.tile.id.empty()) {
                        s.choices[s.open.provider + '\n' + s.open.id] = request.tile.id;
                        s.tile = request.tile.id;
                        Notify(FUSIONHUD_WORKSHOP_SELECT, ProviderOfTile(), request.tile.id);
                    }
                    if (request.tile.entry < s.tree.recipes.size() && !s.modify &&
                        !engine::SelectRecipe(s.tree.recipes[request.tile.entry], s.frame.unbuildableGhost))
                        return ignore("the workshop could not select the recipe");
                    break;
                case Act::Place: {
                    if (request.tile.entry >= s.tree.recipes.size()) return ignore("not a recipe");
                    const auto& entry = s.tree.recipes[request.tile.entry];
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!player || !player->parentCell) return ignore("player has no cell");
                    if (const auto blocker = BuildBlocker(&entry); !blocker.empty()) {
                        Refuse(stock, entry);
                        return ignore(blocker);
                    }
                    if (s.frame.blocker) {
                        Refuse(stock, entry);
                        return ignore(*s.frame.blocker);
                    }
                    const RE::Workshop::ContextData context(player);
                    const bool built = RE::Workshop::PlaceCurrentReference(context);
                    spdlog::info("workshop: {} {}", built ? "placed" : "the workshop refused to place", entry.label);
                    PlayPlacementSound(entry, built);
                    if (built) {
                        s.refusal = {};
                        engine::RefreshSelectedPlacement(entry.placementSupported, s.frame.unbuildableGhost);
                        Notify(FUSIONHUD_WORKSHOP_PLACED);
                    } else {
                        Refuse(stock, entry, true);
                    }
                    break;
                }
                case Act::Activate: Notify(FUSIONHUD_WORKSHOP_ACTIVATE, ProviderOfTile(), request.tile.id); break;
                case Act::Filter:
                    s.filter = static_cast<Filter>(std::min<std::uint32_t>(request.value, static_cast<std::uint32_t>(Filter::Unknown)));
                    break;
                case Act::Tag: {
                    const auto* ref = s.modify && s.target.id ? RE::TESForm::GetFormByID<RE::TESObjectREFR>(s.target.id) : nullptr;
                    const auto* base = ref ? engine::RecipeBase(*ref) : nullptr;
                    const auto built = std::ranges::find_if(s.tree.recipes, [&](const engine::Entry& entry) { return base && entry.object == base; });
                    if (const auto* entry = s.modify ? (built != s.tree.recipes.end() ? &*built : nullptr) : SelectedEntry()) TagForSearch(stock, *entry);
                    break;
                }
                case Act::ListAccept: Notify(FUSIONHUD_WORKSHOP_LIST_ACCEPT, s.frame.listProvider, {}, request.value); break;
                case Act::ListCancel: Notify(FUSIONHUD_WORKSHOP_LIST_CANCEL, s.frame.listProvider); break;
                case Act::Placement: placement::Cycle(); break;
                case Act::ScrapScenery:
                    if (auto* world = Scenery(); world && world->Request(request.value)) break;
                    return ignore("the highlighted scenery changed");
                case Act::CleanAsk:
                    if (!s.data.canClean || !WorkshopRef()) return ignore("Clean Workshop is not offered now");
                    if (clean::Ask(*WorkshopRef()).Total()) {
                        s.ui.panel = Panel::Clean;
                        s.ui.panelRow = 0;
                    }
                    break;
                case Act::CleanStart: clean::Start(); break;
                case Act::ModifyAccept:
                case Act::ModifyRepair:
                case Act::ModifyWire:
                case Act::ModifyStore:
                case Act::ModifyScrap:
                case Act::ModifyCancel:
                    if (request.act == Act::ModifyStore && !s.data.CanStore()) return ignore("the stock bar offers no Store for it");
                    if (!engine::PerformEdit(request.act, s.target, WorkshopRef())) return ignore("the workshop refused the edit");
                    break;
            }
            s.dirty = true;
        }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }
            void OnDeviceLost() override { Release(); }
            void Draw(const fusionui::FrameContext& frame) override {
                const Timed timed(Cost::Draw);
                g_displayWidth = frame.width;
                g_displayHeight = frame.height;
                fusionui::icons::Load(frame.d3d);
                View view;
                {
                    std::lock_guard lock(g_viewMutex);
                    view = g_view;
                    if (std::exchange(g_clearThumbnails, false)) Release();
                }
                if (view.revision == 0) return;
                if (thumbnails_.size() > kMaxThumbnails / 2) KeepOnly(view);
                const auto shown = MessageShown(view.refusal, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - view.refusedAt).count(),
                                                view.model.message, overlay::Messages());
                view.model.message = shown.text;
                view.model.messageTitle = shown.title;
                view.model.messageAlpha = shown.alpha;
                // Its own hint bar takes the same place.
                if (sendsettler::Showing()) view.model.hints.clear();
                for (std::size_t i = 0; i < view.model.items.size() && i < view.thumbFiles.size(); ++i)
                    if (!view.model.items[i].thumbnail && !view.thumbFiles[i].empty()) view.model.items[i].thumbnail = Thumbnail(frame.d3d, view.thumbFiles[i]);
                for (std::size_t i = 0; i < view.model.variants.size() && i < view.variantThumbFiles.size(); ++i)
                    if (!view.model.variants[i].thumbnail && !view.variantThumbFiles[i].empty())
                        view.model.variants[i].thumbnail = Thumbnail(frame.d3d, view.variantThumbFiles[i]);
                fo4::BeginMenu("##fusionhud-workshop", 0.0F, fo4::kFo76Stage);
                camp::Menu(view.model, {});
                const auto layout = camp::LayoutFor(frame.width, frame.height);
                const auto [left, right] = camp::CardSpan(layout, view.model.cardExpanded);
                const float bottom = view.model.card.name.empty() ? 30.0F : camp::CardBottom(view.model.card, view.model.cardExpanded);
                const bool expandable = camp::CardExpandable(view.model.card);
                const float scrollLimit = camp::CardScrollLimit(view.model.card);
                view.model.variantsMinimized = false;
                auto shape = camp::ShapeOf(view.model);
                {
                    std::lock_guard lock(g_viewMutex);
                    g_card = {left, right, bottom, layout.hintTop, layout.preview, layout.left, layout.card};
                    g_cardExpandable = expandable;
                    g_cardScrollLimit = scrollLimit;
                    g_shape = std::move(shape);
                }
                fo4::EndMenu();
            }

        private:
            ImTextureID Thumbnail(ID3D11Device* device, const std::string& file) {
                if (const auto found = thumbnails_.find(file); found != thumbnails_.end()) return found->second.Id();
                if (thumbnails_.size() >= kMaxThumbnails || failed_.contains(file)) return {};
                auto texture = fusionui::LoadDds(device, pathtext::FromUtf8(file));
                if (!texture) {
                    // Draw asks for every tile without a texture each frame; don't re-read a bad file from disk until the next lease.
                    failed_.insert(file);
                    return {};
                }
                return thumbnails_.emplace(file, *texture).first->second.Id();
            }
            // Scrolling through a build mod's thousands of objects would fill the cache and leave the rest without pictures.
            void KeepOnly(const View& view) {
                std::unordered_set<std::string_view> shown(view.thumbFiles.begin(), view.thumbFiles.end());
                shown.insert(view.variantThumbFiles.begin(), view.variantThumbFiles.end());
                std::erase_if(thumbnails_, [&](auto& cached) {
                    if (shown.contains(cached.first)) return false;
                    cached.second.Release();
                    return true;
                });
            }
            void Release() {
                for (auto& [file, texture] : thumbnails_) texture.Release();
                thumbnails_.clear();
                failed_.clear();
            }
            std::unordered_map<std::string, fusionui::Texture> thumbnails_;
            std::unordered_set<std::string> failed_;
        };

        Overlay& Window() {
            static Overlay overlay;
            return overlay;
        }

        panels::Style MenuStyle() {
            using Family = fusionui::modern::theme::Family;
            if (g_session.fo76Style) return panels::Style::Fallout76;
            switch (style::Family()) {
                case Family::Fallout4: return panels::Style::Fallout4;
                case Family::Skyrim: return panels::Style::Skyrim;
                case Family::Starfield: return panels::Style::Starfield;
                case Family::Fallout3:
                case Family::NewVegas: return panels::Style::Fallout3;
                default: return panels::Style::Fallout76;
            }
        }

        void Publish() {
            auto& s = g_session;
            View view;
            view.model = BuildModel(s.data, s.ui);
            if (s.topHidden) HideTopRow(view.model, MenuStyle() != panels::Style::Fallout76);
            view.refusal = s.refusal;
            view.refusedAt = s.refusedAt;
            const auto focused = static_cast<std::size_t>(s.ui.nav.item), variant = static_cast<std::size_t>(s.ui.nav.variant);
            view.thumbFiles.resize(s.data.items.size());
            for (auto [i, last] = NearTiles(s.data, s.ui); i < last; ++i) {
                const auto& tile = s.data.items[i];
                view.thumbFiles[i] = PictureFile(i == focused && variant < tile.variants.size() ? tile.variants[variant] : tile);
            }
            if (focused < s.data.items.size() && s.data.items[focused].variants.size() > 1)
                for (const auto& member : s.data.items[focused].variants) view.variantThumbFiles.push_back(PictureFile(member));
            {
                std::lock_guard lock(g_viewMutex);
                view.revision = g_view.revision + 1;
                g_view = std::move(view);
            }
            std::lock_guard lock(g_inputMutex);
            g_inputView.modify = s.data.modify;
            g_inputView.editing = s.data.Editing();
            g_inputView.passInput = s.data.passInput;
            g_inputView.panel = s.ui.panel != Panel::None || !s.data.list.empty();
            g_inputView.hints = s.data.hints;
            g_inputView.stock = s.data.stock;
        }

        void HideItemBar() {
            auto* bar = RE::Interface3D::Renderer::GetByName(kItemBar);
            if (bar && bar->enabled) {
                bar->Disable();
                g_session.itemBarHidden = true;
            }
        }

        // Stepped aside, the stock movie and its 3D item bar show; WorkshopMenu re-enables the bar on every menu stack
        // change, so while the menu draws it is hidden every update.
        void ShowStock(RE::WorkshopMenu& menu, bool show) {
            auto& s = g_session;
            if (std::exchange(s.stockShown, show) != show && !s.visible.IsUndefined())
                menu.menuObj.SetMember("visible", show ? s.visible : Value(false));
            if (!show) return HideItemBar();
            if (auto* bar = std::exchange(s.itemBarHidden, false) ? RE::Interface3D::Renderer::GetByName(kItemBar) : nullptr) bar->Enable();
        }

        void ClosePreview() {
            g_session.preview3D.Close();
            g_session.previewObject = nullptr;
        }

        void SetLeased(bool leased, bool hidden = false, bool blocked = false, bool covered = false) {
            g_active = leased;
            if (auto* world = Scenery()) world->leased = leased;
            std::lock_guard lock(g_inputMutex);
            g_inputView.leased = leased;
            g_inputView.hidden = hidden;
            g_inputView.blocked = blocked;
            if (std::exchange(g_inputView.covered, covered) && !covered) {
                g_closeGuard.Arm();
                g_closeArmed = std::chrono::steady_clock::now();
            }
            if (!leased) {
                g_presses.clear();
                g_toStock.clear();
                g_pressedHere.clear();
            }
        }

        void Release(RE::WorkshopMenu* menu) {
            auto& s = g_session;
            ClosePreview();
            panels::PutBack();
            s.topHidden = false;
            fusionui::Close(Window());
            s.opener = {};
            if (std::exchange(s.opened, false)) Notify(FUSIONHUD_WORKSHOP_CLOSE);
            if (!std::exchange(s.leased, false)) return;
            SetLeased(false);
            buttonbar::OwnHints(RE::WorkshopMenu::MENU_NAME, false);
            if (menu && menu->menuObj.IsObject() && !s.visible.IsUndefined()) menu->menuObj.SetMember("visible", s.visible);
            if (auto* bar = s.itemBarHidden ? RE::Interface3D::Renderer::GetByName(kItemBar) : nullptr) bar->Enable();
            s.itemBarHidden = false;
            s.visible = Value();
            s.textures.clear();
            spdlog::info("workshop: handed back to the stock menu");
        }

        void Lease(RE::WorkshopMenu& menu) {
            auto& s = g_session;
            s.leased = true;
            s.stockShown = false;
            if (menu.menuObj.GetMember("visible", &s.visible)) menu.menuObj.SetMember("visible", Value(false));
            {
                std::lock_guard lock(g_viewMutex);
                g_clearThumbnails = true;
                g_card = {};
                g_shape = {};
                g_cardExpandable = false;
                g_cardScrollLimit = 0;
            }
            SetLeased(true);
            spdlog::info("workshop: native menu over WorkshopMenu");
        }

        void ResetSession(RE::WorkshopMenu* menu) {
            ClosePreview();
            auto& s = g_session;
            s.fo76Style = settings::Effective()->GetBool("Workshop", "bFo76Style", true);
            camp::SetFo76Style(s.fo76Style);
            s.menu = menu;
            s.opened = s.leased = s.failed = s.itemBarHidden = false;
            s.dirty = true;
            s.visible = Value();
            s.misses = 0;
            s.next = {};
            s.modify = false;
            s.build = s.open = {};
            s.choices.clear();
            s.flagged.clear();
            s.tree = {};
            s.folderCategories.clear();
            s.recipeEntries.clear();
            s.data = {};
            s.ui = {};
            s.frame = {};
            s.target = {};
            s.entry = kNoEntry;
            s.tile.clear();
            s.preview = nullptr;
            s.unbuildable = nullptr;
            s.textures.clear();
            s.opener = {};
            SetLeased(false);
        }

        void UpdatePreview() {
            const Timed timed(Cost::Preview);
            auto& s = g_session;
            CardGeometry card;
            {
                std::lock_guard lock(g_viewMutex);
                card = g_card;
            }
            const float width = g_displayWidth, height = g_displayHeight;
            RE::TESBoundObject* object{};
            if (const auto* entry = SelectedEntry(); entry && !s.modify)
                if (const auto* form = icons::Pictured(entry->recipe, entry->object)) object = const_cast<RE::TESForm*>(form)->As<RE::TESBoundObject>();
            if (!object && s.preview) object = static_cast<RE::TESBoundObject*>(const_cast<void*>(s.preview));
            const auto area = object && Preview3D() && fusionui::Available() ? PreviewArea(s.data, s.ui, width, height, card) : std::nullopt;
            if (!area) {
                ClosePreview();
                return;
            }
            if (object != s.previewObject) {
                ClosePreview();
                s.previewObject = object;
            }
            const auto [left, top, right, bottom] = *area;
            const auto size = 0.85F * std::min(bottom - top, (right - left) * width / height);
            s.preview3D.Show(object, nullptr, (left + right) / 2, (top + bottom) / 2, kRenderer, RE::UI_DEPTH_PRIORITY::kPauseMenu, size);
            s.preview3D.Display();
        }

        bool MoveOutsidePanels() {
            const auto& s = g_session;
            CardGeometry card;
            {
                std::lock_guard lock(g_viewMutex);
                card = g_card;
            }
            if (card.right <= card.left) return false;  // not drawn yet
            const float width = g_displayWidth, height = g_displayHeight;
            panels::Menu menu{.style = MenuStyle(),
                              .screenWidth = width / std::min(width / 1280, height / 720), .listShift = card.listShift / 1.5F, .cardShift = card.cardShift / 1.5F,
                              .expanded = s.ui.cardExpanded, .modify = s.data.modify, .cameraHelp = s.data.passInput && !s.data.help.empty()};
            if (const auto& area = card.preview; area && Preview3D()) menu.preview = panels::Box{(*area)[0] / 1.5F, (*area)[1] / 1.5F, (*area)[2] / 1.5F, (*area)[3] / 1.5F};
            return panels::MoveAside(menu, width, height);
        }

        std::string Shown(Value& clip) {
            Value visible, alpha;
            const bool on = clip.GetMember("visible", &visible) && visible.IsBoolean() && visible.GetBoolean();
            return std::format("{}@{:.2f}", on ? "shown" : "hidden", clip.GetMember("alpha", &alpha) && alpha.IsNumber() ? alpha.GetNumber() : -1.0);
        }

        // HUDFramework parents every widget into the stock compass bar, so a widget shows only while that whole chain does.
        std::string HudFrameworkWidgets() {
            const auto hud = menurefs::Get("HUDMenu");
            Value root, framework, container, bottom, compass, bar;
            if (!hud || !hud->menuObj.IsObject() || !hud->menuObj.GetMember("HUDFramework", &framework) || !framework.IsDisplayObject()) return "absent";
            root = hud->menuObj;
            std::string line = std::format("HUDMenu {}", Shown(root));
            if (root.GetMember("BottomCenterGroup_mc", &bottom) && bottom.GetMember("CompassWidget_mc", &compass) && compass.GetMember("CompassBar_mc", &bar))
                line += std::format(", BottomCenterGroup_mc {}, CompassWidget_mc {}, CompassBar_mc {}", Shown(bottom), Shown(compass), Shown(bar));
            if (!framework.GetMember("widgetContainer", &container) || !container.IsDisplayObject()) return line + ", no widget container";
            line += std::format(", widgets {}:", Shown(container));
            Value count;
            const auto widgets = !container.GetMember("numChildren", &count) ? 0U : count.IsInt() ? static_cast<std::uint32_t>(count.GetInt()) : count.IsNumber() ? static_cast<std::uint32_t>(count.GetNumber()) : 0U;
            for (std::uint32_t i = 0; i < widgets; ++i) {
                Value child, name;
                const Value index{i};
                if (!container.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) continue;
                line += std::format(" {} {}", child.GetMember("name", &name) && name.IsString() ? name.GetString() : "?", Shown(child));
            }
            return line;
        }

        // What else hides FO4's resource panel or a HUDFramework widget in workshop mode, once per visit.
        void LogVisit(RE::WorkshopMenu& menu) {
            // A second in, so FO4 has set the panel for this settlement.
            static RE::WorkshopMenu *seen{}, *logged{};
            static Clock::time_point since{};
            auto* ref = WorkshopRef();
            if (std::exchange(seen, &menu) != &menu) since = Clock::now();
            if (!ref || logged == &menu || Clock::now() - since < std::chrono::seconds(1)) return;
            logged = &menu;
            Value food, shown;
            const bool panel = menu.menuObj.GetMember("HappinessFoodBase_mc", &food) && food.IsDisplayObject() && food.GetMember("visible", &shown) &&
                               shown.IsBoolean() && shown.GetBoolean();
            const auto* hide = RE::TESForm::GetFormByID<RE::ActorValueInfo>(0x249E91);  // Fallout4.esm WorkshopHideHappinessBarAV
            spdlog::info("workshop: at {:08X} with our menu {}: FO4's resource panel {}, WorkshopHideHappinessBarAV {}; HUDFramework {}", ref->GetFormID(),
                         Enabled() ? "on" : "off (FO4's menu runs untouched)", panel ? "shown" : "hidden", hide ? ref->GetActorValue(*hide) : -1.0F,
                         HudFrameworkWidgets());
        }

        void Update(RE::WorkshopMenu& menu) {
            auto& s = g_session;
            if (s.menu != &menu) ResetSession(&menu);
            if (!RE::UI::GetSingleton() || !menu.menuObj.IsObject() || !menu.uiMovie || !menu.initialized) return;
            LogVisit(menu);
            if (!Enabled() || s.failed || !WorkshopRef() || menurefs::IsOpen(kTalesMenu)) {
                Release(&menu);
                return;
            }
            RefreshTree();
            // A mod that places one thing of its own opens the workshop on a workbench with that one recipe and drives the
            // stock menu itself (Baka Power Armor Storage).
            if (s.tree.recipes.size() == 1) {
                spdlog::info("workshop: {:08X} offers one recipe, another mod's placement; the stock menu keeps it", WorkshopRef()->GetFormID());
                s.failed = true;
                Release(&menu);
                return;
            }
            // Providers hear of the session before their first callback.
            if (!std::exchange(s.opened, true)) Notify(FUSIONHUD_WORKSHOP_OPEN);
            // Keys first, against the data they were pressed on.
            std::vector<Press> presses;
            {
                std::lock_guard lock(g_inputMutex);
                presses.swap(g_presses);
                s.gamepad = g_gamepad;
            }
            for (const auto& press : presses) {
                if (!s.leased) break;
                if (!press.hint.empty()) {
                    Notify(FUSIONHUD_WORKSHOP_HINT, press.provider, press.hint);
                    s.dirty = true;
                    continue;
                }
                {
                    std::lock_guard lock(g_viewMutex);
                    s.ui.layout = g_shape;
                    s.ui.cardScrollLimit = g_cardScrollLimit;
                }
                const auto requests = workshop::Press(s.data, s.ui, *press.key);
                if (static int logged{}; *press.key == Key::Accept && logged < 60) {
                    ++logged;
                    spdlog::info("workshop accept: modify {}, focus {}, entry set {}, {} request(s), first act {}", s.modify,
                                 std::to_underlying(s.ui.nav.focus), s.entry != kNoEntry, requests.size(),
                                 requests.empty() ? -1 : static_cast<int>(std::to_underlying(requests.front().act)));
                }
                for (const auto& request : requests) Perform(menu, request);
                s.dirty = true;
            }
            if (s.ui.panel != Panel::Clean) clean::Drop();
            const auto now = Clock::now();
            if (s.dirty || now >= s.next) {
                const Timed timed(Cost::Read);
                s.dirty = false;
                s.next = now + kRefresh;
                if (Read(menu)) {
                    s.misses = 0;
                    Sync(s.ui, s.data);
                    if (!s.leased) Lease(menu);
                    Publish();
                } else if (s.leased && ++s.misses >= 3) {
                    spdlog::error("workshop: the workshop tree is unavailable; the stock menu returns");
                    s.failed = true;
                    Release(&menu);
                    return;
                }
            }
            if (!s.leased) return;
            const auto blocking = BlockingMenu();
            const bool covered = !blocking.empty() && OnlyCoversWorkshop(blocking);
            static std::string lastBlocking;
            if (blocking != lastBlocking) {
                if (!blocking.empty())
                    spdlog::info("workshop: {} is over the workshop; the menu {}", blocking, covered ? "stays under it" : "steps aside");
                else
                    spdlog::info("workshop: {} closed; the menu takes input again", lastBlocking);
                lastBlocking = blocking;
            }
            const bool hidden = s.frame.hide;
            const auto presence = Present(!blocking.empty() && !covered, hidden);
            SetLeased(true, hidden, !blocking.empty() && !covered, covered);
            buttonbar::OwnHints(RE::WorkshopMenu::MENU_NAME, presence.ownHints);
            ShowStock(menu, presence.stockVisible);
            if (!presence.native) {
                ClosePreview();
                panels::PutBack();
                s.topHidden = false;
                fusionui::Close(Window());
                s.opener = {};
                return;
            }
            if (s.opener.Step(Window()) == Opener::State::Failed) {
                spdlog::warn("workshop: FusionUI could not open the menu; the stock menu returns");
                s.failed = true;
                Release(&menu);
                return;
            }
            if (fusionui::IsOpen(Window())) {
                UpdatePreview();
                if (now >= s.panelsNext) {
                    s.panelsNext = now + kRefresh;
                    const bool hide = MoveOutsidePanels();
                    if (std::exchange(s.topHidden, hide) != hide) {
                        s.dirty = true;
                        spdlog::info("workshop: our top row {} Sim Settlements 2's headquarters bar", hide ? "gives way to" : "is back after");
                    }
                }
            }
        }

        // Main thread.
        std::optional<Key> KeyOf(const RE::ButtonEvent& event, std::string_view name) {
            if (keybinds::Is(event, "workshopPrevCategoryKey")) return Key::PreviousCategory;
            if (keybinds::Is(event, "workshopNextCategoryKey")) return Key::NextCategory;
            if (keybinds::Is(event, "workshopOptionsKey")) return Key::Options;
            if (keybinds::Is(event, "workshopModeKey"))
                return event.device == RE::INPUT_DEVICE::kKeyboard && ModifyOnQ() && !StockOnlyButton(g_inputView.stock, Slot::RB) ? Key::Tag : Key::Mode;
            if (keybinds::Is(event, "workshopTagKey")) return Key::Tag;
            if (name == "Accept" || name == "Activate") return Key::Accept;
            if (name == "Cancel") return Key::Cancel;
            if (name == "RShoulder") return Key::Tag;
            if (name == "LShoulder") return Key::PreviousCategory;
            if (name == "XButton") return Key::X;
            if (name == "YButton") return Key::Y;
            if (name == "CloseMenu") return Key::Close;
            return std::nullopt;
        }

        std::optional<Key> DirectionOf(const RE::ButtonEvent& event, std::string_view name) {
            if (event.device == RE::INPUT_DEVICE::kKeyboard) {
                switch (event.idCode) {
                    case VK_UP: return Key::Up;
                    case VK_DOWN: return Key::Down;
                    case VK_LEFT: return Key::Left;
                    case VK_RIGHT: return Key::Right;
                    default: return g_navigating ? MovementDirection(name) : std::nullopt;
                }
            }
            if (event.device == RE::INPUT_DEVICE::kGamepad) {
                switch (event.idCode) {
                    case 0x0001: return Key::Up;
                    case 0x0002: return Key::Down;
                    case 0x0004: return Key::Left;
                    case 0x0008: return Key::Right;
                    default: break;
                }
            }
            if (name == "Up") return Key::Up;
            if (name == "Down") return Key::Down;
            if (name == "Left") return Key::Left;
            if (name == "Right") return Key::Right;
            return std::nullopt;
        }

        bool TakeButton(const RE::ButtonEvent& event) {
            std::lock_guard lock(g_inputMutex);
            const auto& view = g_inputView;
            const std::string_view raw(event.QRawUserEvent().c_str());
            // The stock menu always gets both edges, even under a message box: its release gives the player movement back.
            if (raw == "AlternateControlsKey") {
                if (event.QJustPressed()) {
                    g_navigating = true;
                    // A key already down to walk starts no repeat, as in the stock menu; it has to be pressed again.
                    g_repeat.next = std::numeric_limits<float>::infinity();
                } else if (event.QReleased()) g_navigating = false;
                return false;
            }
            if (!view.leased) return false;
            // Under a message box the workshop's keys reach neither menu, so the stock one can't move our place.
            if (view.covered) return true;
            const bool closingKey = (event.device == RE::INPUT_DEVICE::kGamepad && event.idCode == 0x1000) ||
                                    (event.device == RE::INPUT_DEVICE::kKeyboard && (event.idCode == VK_RETURN || event.idCode == 'E')) ||
                                    (event.device == RE::INPUT_DEVICE::kMouse && event.idCode == 0);
            const auto sinceArm = std::chrono::duration<float>(std::chrono::steady_clock::now() - g_closeArmed).count();
            if (g_closeGuard.Swallow(closingKey, event.QPressed(), event.QHeldDownSecs(), sinceArm)) return true;
            // FO4's workshop input context has no YButton: SPACE and the pad's Y arrive as Jump, and as YButton only while
            // FO4's workshop pushes its addendum context for a wire or power connection in view.
            const std::string_view name = raw == "Jump" ? "YButton" : raw;
            const bool switches = view.editing || (event.device == RE::INPUT_DEVICE::kKeyboard && ModifyOnQ());
            const auto key = KeyOf(event, name);
            const bool modeKey = key == Key::Mode || (switches && name == "RShoulder");
            const bool flyKey = view.panel || (key && FlyModeKey(modeKey ? Key::Mode : *key, view.editing));
            if (view.hidden || view.blocked || (view.passInput && !flyKey)) return false;
            g_gamepad = event.device == RE::INPUT_DEVICE::kGamepad;
            if (name == "RotateLeft" || name == "RotateRight" || name == "RTrigger" || name == "LTrigger") return false;
            if (const auto direction = DirectionOf(event, name)) {
                if (event.QPressed() && g_repeat.Step(event.QJustPressed(), event.QHeldDownSecs())) g_presses.push_back({*direction});
                return true;
            }
            // The Send Settler list Move and Supply Line open takes their release; the next press is a new one.
            if (event.QJustPressed()) std::erase(g_toStock, name);
            if (const auto found = std::ranges::find(g_toStock, name); found != g_toStock.end()) {
                if (event.QReleased()) {
                    g_toStock.erase(found);
                    g_session.dirty = true;  // the stock bar turns over on this press
                }
                return false;
            }
            const auto slot = SlotOfEvent(name);
            // A Modify provider's X (Blueprint's Select Structure) must not fall through to the stock Scrap.
            const auto route = slot && !view.panel ? RouteOf(view.stock, view.editing || view.modify, *slot) : Route::Ours;
            if (route == Route::Stock) {
                if (!event.QReleased()) g_toStock.emplace_back(name);
                return false;
            }
            if (route == Route::Swallow) return true;
            // The menu acts as a key comes up, so its release can't reach the game afterwards. One already down when the
            // menu opened is not for it: holding View enters workshop mode, and View is also Exit.
            const std::pair button{event.device.get(), event.idCode};
            if (event.QJustPressed()) g_pressedHere.push_back(button);
            if (!event.QReleased() || !std::erase(g_pressedHere, button)) return true;
            const std::uint32_t keyboard = event.device == RE::INPUT_DEVICE::kKeyboard ? event.idCode : 0;
            const auto pad = [&]() -> std::string_view {
                if (event.device != RE::INPUT_DEVICE::kGamepad) return {};
                switch (event.idCode) {
                    case 0x1000: return "A"; case 0x2000: return "B"; case 0x4000: return "X"; case 0x8000: return "Y";
                    case 0x0100: return "LB"; case 0x0200: return "RB"; case 0x0040: return "LS"; case 0x0080: return "RS";
                    case 0x0020: return "Back"; case 0x0010: return "Start"; default: return {};
                }
            }();
            if (const auto* hint = MatchHint(view.hints, name, keyboard, pad)) {
                g_presses.push_back({std::nullopt, hint->provider, hint->id});
                return true;
            }
            // SPACE is Jump on the keyboard; only the pad's Y tags in Build.
            if (name == "YButton" && !view.modify && event.device != RE::INPUT_DEVICE::kGamepad) return true;
            if (key) g_presses.push_back({modeKey ? Key::Mode : *key});
            return true;
        }

        // The stock menu's own flags, the same on OG and AE: adjusting, its LB-held vertical axis, and a stick reset.
        std::uint8_t* AdjustFlags(RE::BSInputEventUser* user) { return reinterpret_cast<std::uint8_t*>(user) + 1050; }

        void SetAdjusting(RE::BSInputEventUser* user, bool on) {
            static REL::Relocation<void (*)(bool)> input{ids::Workshop::SetWorkshopAdjustInputMode};
            static REL::Relocation<void (*)(const RE::Workshop::ContextData&, bool)> mode{ids::Workshop::SetAdjustmentMode};
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return;
            input(on);
            mode(RE::Workshop::ContextData(player), on);
            auto* flags = AdjustFlags(user);
            flags[0] = on;
            flags[1] = 0;
            if (!on) flags[2] = 1;
        }

        // Stock FO4 holds Accept a quarter second over a held or new object to adjust it, and its release places
        // nothing; our menu takes Accept, so it switches the stock mode itself. True when the stock handler gets the event.
        std::optional<bool> Adjust(RE::BSInputEventUser* user, const RE::ButtonEvent& event) {
            const std::string_view name(event.QRawUserEvent().c_str());
            {
                std::lock_guard lock(g_inputMutex);
                if (!g_inputView.leased) return std::nullopt;
            }
            const bool adjusting = AdjustFlags(user)[0];
            // The stock menu only turns the wheel into the held or new object's distance (its height while adjusting).
            if (name == "ZoomIn" || name == "ZoomOut") {
                static int logged{};
                if (logged < 40 && event.QJustPressed()) {
                    ++logged;
                    static REL::Relocation<bool (*)()> holding{ids::Workshop::HasActiveEditItem};
                    static REL::Relocation<bool (*)()> newItem{ids::Workshop::NewItemMode};
                    static REL::Relocation<RE::NiPoint3*> held{ids::Workshop::PlacementItemTranslLS};
                    spdlog::info("workshop wheel: {} to the stock menu (holding {}, new item {}, adjusting {}, distance {:.0f})", name, holding(),
                                 newItem(), adjusting, held->y);
                }
                return true;
            }
            if (adjusting && name == "LShoulder") return true;
            if (name != "Accept" && name != "Activate") return std::nullopt;
            if (adjusting) {
                if (event.QReleased()) SetAdjusting(user, false);
                return false;
            }
            if (event.QReleased() || event.QHeldDownSecs() <= 0.25F) return std::nullopt;
            {
                std::lock_guard lock(g_inputMutex);
                const auto& view = g_inputView;
                if (!view.leased || view.hidden || view.blocked || view.covered || view.passInput) return std::nullopt;
            }
            static REL::Relocation<bool (*)()> holding{ids::Workshop::HasActiveEditItem};
            static REL::Relocation<bool (*)()> newItem{ids::Workshop::NewItemMode};
            if (!holding() && !newItem()) return std::nullopt;
            SetAdjusting(user, true);
            return false;
        }

        struct Hooks {
            static inline REL::Relocation<RE::UI_MESSAGE_RESULTS (*)(RE::WorkshopMenu*, RE::UIMessage&)> message;
            static inline REL::Relocation<void (*)(RE::WorkshopMenu*, float, std::uint64_t)> advance;
            static inline REL::Relocation<void (*)(RE::WorkshopMenu*)> removed;
            static inline REL::Relocation<void (*)(RE::WorkshopMenu*)> preDisplay;
            static inline REL::Relocation<void (*)(RE::BSInputEventUser*, const RE::ButtonEvent*)> button;
            static inline REL::Relocation<void (*)(RE::BSInputEventUser*, const RE::ThumbstickEvent*)> thumbstick;
            static inline REL::Relocation<void (*)(RE::BSInputEventUser*, const RE::MouseMoveEvent*)> mouseMove;
            static inline REL::Relocation<bool (*)(RE::BSInputEventUser*, const RE::InputEvent*)> autoMove;

            // The stock menu sends itself this when the crosshair's pick changes, which a new ghost does. Its handler checks
            // the recipe's perks in god mode too and takes the ghost down; the rest of it redraws the hidden stock card.
            static RE::UI_MESSAGE_RESULTS Message(RE::WorkshopMenu* menu, RE::UIMessage& sent) {
                static const RE::BSFixedString updateButtons{"Update Buttons"};
                const auto* data = *sent.type == RE::UI_MESSAGE_TYPE::kUserEvent ? static_cast<const RE::BSUIMessageData*>(sent.QData()) : nullptr;
                if (data && data->fixedString == updateButtons && g_session.menu == menu && g_session.leased && engine::GodModeWaivesSelected()) {
                    menu->UpdateButtonText();
                    return RE::UI_MESSAGE_RESULTS::kHandled;
                }
                const bool buttons = data && data->fixedString == updateButtons;
                const auto result = message(menu, sent);
                // A settler came into view or left it: a press before the next timed read would go by what was there. Not
                // with a ghost out, where the read itself can make the next ghost and with it this message.
                if (buttons && g_session.menu == menu && g_session.leased && engine::ModifyMode() &&
                    !StockOnlyButton(StockButtons(menu->menuObj), Slot::A) != !StockOnlyButton(g_session.data.stock, Slot::A))
                    g_session.dirty = true;
                return result;
            }
            static void Advance(RE::WorkshopMenu* menu, float delta, std::uint64_t time) {
                advance(menu, delta, time);
                placement::Tick();
                Update(*menu);
                clean::Tick(WorkshopRef());
                modify::Tick(delta);
                LogCosts(g_session.menu == menu && g_session.leased);
            }
            // Thumbnails render offscreen here, between the menu's update and its draw.
            static void PreDisplay(RE::WorkshopMenu* menu) {
                preDisplay(menu);
                if (g_session.menu == menu) {
                    const Timed timed(Cost::Bake);
                    icons::Tick();
                }
            }
            static void Remove(RE::WorkshopMenu* menu) {
                if (g_session.menu == menu) {
                    icons::Stop();
                    clean::Stop();
                    Release(menu);
                    ResetSession(nullptr);
                }
                {
                    std::lock_guard lock(g_inputMutex);
                    g_navigating = false;
                }
                removed(menu);
            }
            // Diagnostic for a report that E doesn't build: where the menu's build keys go.
            static void LogBuildKey(const RE::ButtonEvent* event, std::string_view path) {
                static int logged{};
                if (!event || logged >= 60 || (!event->QJustPressed() && !event->QReleased())) return;
                const auto device = event->device.get();
                const auto id = event->idCode;
                if (!((device == RE::INPUT_DEVICE::kKeyboard && (id == 'E' || id == VK_RETURN)) ||
                      (device == RE::INPUT_DEVICE::kGamepad && id == 0x1000) || (device == RE::INPUT_DEVICE::kMouse && id == 0)))
                    return;
                ++logged;
                std::lock_guard lock(g_inputMutex);
                const auto& view = g_inputView;
                spdlog::info("workshop build key: device {} id {:#x} '{}' {} -> {} (leased {}, hidden {}, blocked {}, covered {}, fly {})",
                             std::to_underlying(device), id, event->QRawUserEvent().c_str(), event->QJustPressed() ? "down" : "up", path,
                             view.leased, view.hidden, view.blocked, view.covered, view.passInput);
            }
            static void Button(RE::BSInputEventUser* user, const RE::ButtonEvent* event) {
                // A layer name is being typed: the keys are the text, not the menu's.
                if (event && event->device == RE::INPUT_DEVICE::kKeyboard && lists::typing::Active(lists::typing::Target::Workshop)) {
                    LogBuildKey(event, "typing");
                    return;
                }
                if (event && !engine::SendingButton() && placement::TakeKey(*event)) {
                    LogBuildKey(event, "placement");
                    return;
                }
                if (event && !engine::SendingButton()) {
                    if (const auto stock = Adjust(user, *event)) {
                        LogBuildKey(event, *stock ? "adjust, stock" : "adjust");
                        if (*stock) button(user, event);
                        return;
                    }
                    if (TakeButton(*event)) {
                        LogBuildKey(event, "ours");
                        return;
                    }
                }
                LogBuildKey(event, engine::SendingButton() ? "stock (sent)" : "stock");
                button(user, event);
            }
            // The right stick turns a held object; the left one walks, and must not move the hidden bar unless it adjusts.
            static void Thumbstick(RE::BSInputEventUser* user, const RE::ThumbstickEvent* event) {
                bool taken{};
                {
                    std::lock_guard lock(g_inputMutex);
                    taken = g_inputView.leased && (g_inputView.covered || (!g_inputView.passInput && !AdjustFlags(user)[0] && event &&
                                                                            event->idCode != RE::ThumbstickEvent::kRight));
                    if (g_inputView.leased && event) g_gamepad = true;
                }
                if (!taken) thumbstick(user, event);
            }
            static void MouseMove(RE::BSInputEventUser* user, const RE::MouseMoveEvent* event) {
                {
                    std::lock_guard lock(g_inputMutex);
                    g_gamepad = false;
                }
                mouseMove(user, event);
            }
            // The player's handlers see a key before the menus do, and Auto-Move (X by default) marks its key handled: X
            // walks the player and never reaches the menu's Options.
            static bool AutoMove(RE::BSInputEventUser* user, const RE::InputEvent* event) {
                const auto* press = event ? event->As<RE::ButtonEvent>() : nullptr;
                if (press && press->device == RE::INPUT_DEVICE::kKeyboard && keybinds::Is(*press, "workshopOptionsKey")) {
                    std::lock_guard lock(g_inputMutex);
                    if (g_inputView.leased && !g_inputView.hidden && !g_inputView.blocked) return false;
                }
                return autoMove(user, event);
            }
            static void Install() {
                REL::Relocation<std::uintptr_t> menu{RE::WorkshopMenu::VTABLE[0]};
                ArmAndWrite(menu, 0x03, message, Message);
                ArmAndWrite(menu, 0x04, advance, Advance);
                ArmAndWrite(menu, 0x05, preDisplay, PreDisplay);
                ArmAndWrite(menu, 0x0C, removed, Remove);
                REL::Relocation<std::uintptr_t> input{RE::WorkshopMenu::VTABLE[1]};
                ArmAndWrite(input, 0x04, thumbstick, Thumbstick);
                ArmAndWrite(input, 0x06, mouseMove, MouseMove);
                ArmAndWrite(input, 0x08, button, Button);
                ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::AutoMoveHandler[0]}, 0x01, autoMove, AutoMove);
            }
        };

        // WorkshopMenu stops advancing under the pause menu and console, so Update's blocking check never runs; it reopens after.
        class PauseWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME) && g_session.menu) {
                    ClosePreview();
                    fusionui::Close(Window());
                    g_session.opener = {};
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_pauseWatch;

        class ModeWatch final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event, RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override {
                g_workshop = event.start && event.workshop ? event.workshop->GetHandle() : RE::ObjectRefHandle{};
                engine::WorkshopModeChanged();
                if (event.start) modify::SyncSessionEffects();
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_modeWatch;
    }

    bool Active() { return g_active; }

    bool MenuShown() { return fusionui::IsOpen(Window()); }

    bool Blocked() { return !BlockingMenu().empty(); }

    bool PanelOpen() {
        std::lock_guard lock(g_inputMutex);
        return g_inputView.leased && g_inputView.panel;
    }

    void SwitchMode() {
        std::lock_guard lock(g_inputMutex);
        if (!g_inputView.leased || g_inputView.covered || g_inputView.hidden || g_inputView.blocked) return;
        g_gamepad = true;
        g_presses.push_back({Key::Mode});
    }

    void Install() {
        if (!RE::UI::GetSingleton()) return;
        fusionui::Register(Window(), {.name = "FusionHUDWorkshop", .modal = false, .pausesGame = false, .padPointer = false});
        RE::Workshop::RegisterForWorkshopModeEvent(&g_modeWatch);
        RE::UI::GetSingleton()->RegisterSink<RE::MenuOpenCloseEvent>(&g_pauseWatch);
        Hooks::Install();
        const std::array holdHooks{
            fusionframework::hooks::Hook{ids::Workshop::UpdateItemHoldDistance, reinterpret_cast<void*>(&HoldDistance), reinterpret_cast<void**>(&g_holdDistance)},
            fusionframework::hooks::Hook{ids::Workshop::CheckFreeMovePosition, reinterpret_cast<void*>(&FreeMove), reinterpret_cast<void**>(&g_freeMove)}};
        fusionframework::hooks::Install(holdHooks, "workshop held object reach");
        modify::Install();
        placement::Install();
        spdlog::info("workshop: hooked to WorkshopMenu ([Workshop] bEnabled)");
    }

    RE::TESObjectREFR* modify::Workbench() { return WorkshopRef(); }
}

namespace fusionhud::keybinds {
    void RegisterWorkshopKeys() {
        using i18n::Text;
        const std::vector<std::string> workshop{"Workshop"};
        const auto inWorkshop = Text("$FusionHUD_KeyInWorkshopWhen", "In workshop mode.");
        const auto [cycle, cycleMods] = CarriedKey("Workshop", "sPlacementKey", "82,0");
        Add({"placementCycleKey", Text("$FusionHUD_OptCyclePlacement", "Cycle Placement Mode"), cycle, cycleMods, FUSIONUI_PAD_X, workshop,
             Text("$FusionHUD_KeyCyclePlacementWhen", "Workshop mode, placing or holding an object, with placement checks on.")});
        const auto [undo, undoMods] = CarriedKey("Workshop", "sUndoKey", "90,0");
        Add({"workshopUndoKey", Text("$FusionHUD_OptUndoKey", "Undo"), undo, undoMods, kNoPad, workshop,
             Text("$FusionHUD_KeyUndoWhen", "Undo / Redo on; in workshop mode.")});
        const auto [redo, redoMods] = CarriedKey("Workshop", "sRedoKey", "89,0");
        Add({"workshopRedoKey", Text("$FusionHUD_OptRedoKey", "Redo"), redo, redoMods, kNoPad, workshop,
             Text("$FusionHUD_KeyUndoWhen", "Undo / Redo on; in workshop mode.")});
        const auto [clone, cloneMods] = CarriedKey("Workshop", "sCloneKey", "67,0");
        Add({"workshopCloneKey", Text("$FusionHUD_OptCloneKey", "Clone"), clone, cloneMods, kNoPad, workshop,
             Text("$FusionHUD_KeyCloneWhen", "Clone Objects on; in Modify, holding or looking at an object.")});
        const auto cameraWhen = Text("$FusionHUD_KeyBuildCameraWhen", "Build Camera on; in workshop mode.");
        const auto [camera, cameraMods] = CarriedKey("Workshop", "sBuildCameraKey", "119,0");
        Add({"buildCameraKey", Text("$FusionHUD_OptToggleBuildCamera", "Toggle Build Camera"), camera, cameraMods, FUSIONUI_PAD_BACK, workshop, cameraWhen});
        Add({"buildCameraAltKey", Text("$FusionHUD_KeyBuildCameraAlt", "Toggle Build Camera (Second Key)"), 'V', 0, kNoPad, workshop, cameraWhen});
        const auto [sky, skyMods] = CarriedKey("Workshop", "sBuildSkyCameraKey", "120,0");
        Add({"buildSkyCameraKey", Text("$FusionHUD_OptOverheadBuildCamera", "Overhead Build Camera"), sky, skyMods, kNoPad, workshop, cameraWhen});
        const auto [controls, controlsMods] = CarriedKey("Workshop", "sBuildCameraControlsKey", "121,0");
        Add({"buildCameraControlsKey", Text("$FusionHUD_OptBuildCameraMenuControls", "Build Camera / Menu Controls"), controls, controlsMods,
             FUSIONUI_PAD_LS, workshop, Text("$FusionHUD_KeyBuildCameraControlsWhen", "The build camera is on.")});
        const auto flying = Text("$FusionHUD_KeyBuildCameraMoveWhen", "The build camera is on and has the controls. Hold.");
        Add({"buildCameraRiseKey", Text("$FusionHUD_KeyBuildCameraRise", "Build Camera Rise"), VK_MENU, 0, FUSIONUI_PAD_DPAD_UP, workshop, flying});
        Add({"buildCameraFallKey", Text("$FusionHUD_KeyBuildCameraFall", "Build Camera Fall"), VK_CONTROL, 0, FUSIONUI_PAD_DPAD_DOWN, workshop, flying});
        Add({"buildCameraFastKey", Text("$FusionHUD_KeyBuildCameraFast", "Build Camera Speed"), 0, 0, FUSIONUI_PAD_DPAD_RIGHT, workshop,
             Text("$FusionHUD_KeyBuildCameraFastWhen", "The build camera is on and has the controls. The keyboard uses your Sprint key.")});
        Add({"workshopModeKey", Text("$FusionHUD_KeyWorkshopMode", "Build / Modify"), 'M', 0, FUSIONUI_PAD_RS, workshop,
             Text("$FusionHUD_KeyWorkshopModeWhen", "The workshop menu. With Q Switches Build / Modify on, the keyboard key tags for search.")});
        Add({"workshopPrevCategoryKey", Text("$FusionHUD_KeyWorkshopPrevCategory", "Previous Category"), 'Z', 0, kNoPad, workshop, inWorkshop});
        Add({"workshopNextCategoryKey", Text("$FusionHUD_KeyWorkshopNextCategory", "Next Category"), 'C', 0, kNoPad, workshop, inWorkshop});
        Add({"workshopOptionsKey", Text("$FusionHUD_KeyWorkshopOptions", "Workshop Options"), 'X', 0, kNoPad, workshop, inWorkshop});
        Add({"workshopTagKey", Text("$FusionHUD_KeyWorkshopTag", "Tag for Search"), 'T', 0, kNoPad, workshop, inWorkshop});
        Add({"workshopGrowSelectionKey", Text("$FusionHUD_GrowSelection", "Grow Selection"), 'T', 0, FUSIONUI_PAD_RB, workshop,
             Text("$FusionHUD_KeyGrowSelectionWhen", "Modify's blueprint selection, with objects selected.")});
    }
}
