#include "pch.h"
#include "hud/ButtonBar.h"
#include "menus/Menus.h"
#include "menus/core/MenuRules.h"
#include "GameIDs.h"
#include "core/MainMenuLayout.h"
#include "fusionframework/Busy.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Paths.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Texture.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/MainMenu.h"
#include "hud/Client.h"
#include "hud/EngineSettings.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "inspect/GameCursor.h"
#include "loading/LoadScreen.h"
#include "lockterm/Stock.h"
#include "styles/common/LoadScreen.h"
#include "styles/common/MenuPages.h"
#include "styles/common/MenuParts.h"
#include "styles/common/MessageBox.h"
#include "hud/InputHandlers.h"

#include <imgui.h>

#include <set>

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace fusionhud::menus {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace mm = fusionui::screens::mainmenu;
        namespace menurefs = fusionui::fo4::menurefs;

        // The stock movie is hidden from its load; past this many advances without a native draw (FusionUI missing, device
        // lost, client refused) the stock screen shows again.
        constexpr std::uint32_t kDrawGrace = 60;

        // A settings / save row the native page acted on; applied to the stock list on the UI thread.
        struct Action {
            int row = -1;
            int step = 0;  // 0: press the row; -1 / 1: step its value left / right
            std::optional<float> fraction;  // where the mouse dragged its slider
        };

        struct Image {
            std::uint32_t width{}, height{};
            std::vector<std::uint8_t> rgba;
        };

        std::mutex mutex;
        Screen screen{};
        bool titleMenu{};
        // A game started or loaded from the title: its images hide the stock movie's spinner, so they draw the style's own until
        // LoadingMenu covers them.
        std::optional<std::chrono::steady_clock::time_point> loadingSince;
        mm::List list;
        mm::SettingsPage settingsPage;
        std::optional<Action> pending;
        // The native page is a FusionUI overlay: it gets the pointer's position but no buttons or wheel (those go to a focused
        // modal), and the stock lists under it stop taking the mouse. The movie's stage hands them to its ImGui input instead.
        struct StageMouse {
            bool button{}, down{};
            float wheel{};
        };
        std::vector<StageMouse> stageMouse;
        Image shot;
        bool newShot{};
        std::vector<pull::MenuArt> titleArt;
        bool newTitleArt{};
        std::string titleBackground, titleLogo;  // a conversion's title images, paths under Data
        bool titleShade{};
        bool newTitleImages{};
        std::atomic_int hovered{-1};
        std::atomic_uint hoverMoves{};
        std::atomic_uint draws{};
        std::atomic_bool consoleOpen{};  // FusionUI draws over every game menu, so the title and its rows make way for the console
        menupages::Topics topicsPage;
        menupages::Credits creditsPage;
        messagebox::View confirmBox;      // the stock ConfirmPanel_mc's question and hint buttons, or RemapPrompt_mc's line alone; empty when none is asked
        std::atomic_int confirmHovered{-1};  // the box button under the pointer (render thread)
        std::atomic_int confirmSelected{0};
        // The stock bar's hints under a settings / save page, drawn by the page below its list (the mirror's place is inside
        // the tall lists); `stock` indexes the session's pageHintClips.
        std::vector<hintbar::Hint> pageHints;
        std::atomic<hintbar::StockPress> pageHintPressed{};
        // The menu's hints show the pad's glyphs once the pad was used since the menu opened, until a real key or a mouse button:
        // a moving mouse, a screenshot / F-key or a modifier never takes them away (FusionUI's device does on mouse travel).
        std::atomic_bool menuPad{};
        std::atomic<ImU32> logoInk{};  // the native menu's ink, read by the game thread for the stock logo

        std::string Translate(std::string_view key) { return fusionframework::translations::Translate(key); }

        std::filesystem::path DataPath(std::string_view relative) { return fusionframework::paths::GameRoot() / "Data" / relative; }

        // Render thread; Load runs under `mutex`.
        class TitleImages {
        public:
            bool Shown() const { return background_ || logo_; }

            void Release() {
                background_.Release();
                logo_.Release();
                background_ = {};
                logo_ = {};
            }

            void Load(const fusionui::FrameContext& frame) {
                Release();
                const auto load = [&](const std::string& path, fusionui::Texture& out) {
                    if (path.empty()) return;
                    if (auto texture = fusionui::LoadDds(frame.d3d, DataPath(path))) out = *texture;
                    else spdlog::warn("main menu: title image {} did not load", path);
                };
                load(titleBackground, background_);
                load(titleLogo, logo_);
                shade_ = titleShade;
            }

            void Draw(const mm::List& rows) {
                const auto display = ImGui::GetIO().DisplaySize;
                auto* canvas = fusionui::fo4::Canvas();
                // Every style's row boxes are stage units from the screen's left edge.
                const float px = fusionui::fo4::Px(1.0F);
                float left = std::numeric_limits<float>::max(), right = std::numeric_limits<float>::lowest();
                for (const auto& box : mm::RowBoxes(rows)) left = std::min(left, box.x0 * px), right = std::max(right, box.x1 * px);
                const bool rowsRight = RowsOnRight(left, right, display.x);
                if (background_)
                    if (const auto fit = fusionui::core::mainmenu::CoverRect(display.x, display.y, static_cast<float>(background_.width),
                                                                             static_cast<float>(background_.height))) {
                        canvas->AddImage(background_.Id(), {fit->x, fit->y},
                                         {fit->x + static_cast<float>(background_.width) * fit->scale, fit->y + static_cast<float>(background_.height) * fit->scale});
                        // FO3's background is mostly white: a dark side keeps the rows readable. On a near-black one it only bands.
                        const auto dark = IM_COL32(0, 0, 0, 170), clear = IM_COL32(0, 0, 0, 0);
                        if (shade_ && rowsRight) canvas->AddRectFilledMultiColor({display.x * 0.45F, 0}, display, clear, dark, dark, clear);
                        else if (shade_) canvas->AddRectFilledMultiColor({0, 0}, {display.x * 0.55F, display.y}, dark, clear, clear, dark);
                    }
                if (!logo_) return;
                const auto width = static_cast<float>(logo_.width), height = static_cast<float>(logo_.height);
                if (const auto beside = LogoBesideRows(left, right, display.x, display.y, px, width, height))
                    canvas->AddImage(logo_.Id(), {beside->x0, beside->y0}, {beside->x1, beside->y1});
                else canvas->AddImage(logo_.Id(), fusionui::fo4::Stage(660, 48), fusionui::fo4::Stage(1260, 48 + 600.0F * height / width));
            }

        private:
            fusionui::Texture background_, logo_;
            bool shade_{};
        } titleImages;

        // The title images draw in their own client: FusionUI stops drawing other overlays once a load starts, which showed
        // FO4's video and news until the loading screen drew. Registered first, so it draws under the rows and load screen.
        class Backdrop final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }
            void OnDeviceLost() override {
                titleImages.Release();
                const std::lock_guard lock(mutex);
                newTitleImages = !titleBackground.empty() || !titleLogo.empty();
            }
            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                if (consoleOpen) return;
                mm::List rows;
                std::optional<float> loadingSeconds;
                {
                    const std::lock_guard lock(mutex);
                    if (std::exchange(newTitleImages, false)) titleImages.Load(frame);
                    if (!TitleImagesDraw(screen, titleMenu, loading::Covering())) return;
                    rows = list;
                    if (loadingSince && screen == Screen::Title)
                        loadingSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - *loadingSince).count();
                }
                ImGui::GetIO().MouseDrawCursor = false;
                fusionui::fo4::BeginMenu("##fusionhud-title", 0.0F, fusionui::fo4::kFo76Stage);
                titleImages.Draw(rows);
                if (loadingSeconds && titleImages.Shown()) loadscreen::Draw({.look = loading::Look::SpinnerOnly, .seconds = *loadingSeconds});
                fusionui::fo4::EndMenu();
            }
        } backdrop;

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }
            void OnDeviceLost() override {
                shot_.Release();
                shot_ = {};
                ReleaseArt();
                titleImages.Release();
                const std::lock_guard lock(mutex);
                newTitleImages = !titleBackground.empty() || !titleLogo.empty();
                newTitleArt = !titleArt.empty();
                newShot = !shot.rgba.empty();
            }
            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                logoInk = fusionui::fo76::theme::MenuInk() | IM_COL32_A_MASK;
                if (consoleOpen) {
                    ++draws;
                    return;
                }
                Screen shown;
                bool title{};
                mm::List rows;
                mm::SettingsPage page;
                menupages::Topics topics;
                menupages::Credits credits;
                std::optional<std::vector<pull::MenuArt>> artToLoad;
                messagebox::View box;
                std::vector<hintbar::Hint> hints;
                {
                    const std::lock_guard lock(mutex);
                    shown = screen;
                    title = titleMenu;
                    rows = list;
                    box = confirmBox;
                    if (shown == Screen::Settings) page = settingsPage;
                    hints = pageHints;
                    // Queued input applies at ImGui's next frame, so a click lands where the pointer was when it happened.
                    // A press that closed the menu (Resume, Load) never sees its mouseUp; release it before the next press.
                    auto& io = ImGui::GetIO();
                    for (const auto& event : std::exchange(stageMouse, {})) {
                        if (!event.button) io.AddMouseWheelEvent(0.0F, event.wheel);
                        else {
                            if (event.down && io.MouseDown[ImGuiMouseButton_Left]) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                            io.AddMouseButtonEvent(ImGuiMouseButton_Left, event.down);
                        }
                    }
                    if (shown == Screen::Topics) topics = topicsPage;
                    if (shown == Screen::Credits) credits = creditsPage;
                    if (std::exchange(newTitleArt, false)) artToLoad = titleArt;
                    if (std::exchange(newTitleImages, false)) titleImages.Load(frame);
                    if (std::exchange(newShot, false)) {
                        shot_.Release();
                        shot_ = {};
                        if (!shot.rgba.empty())
                            if (auto made = fusionui::CreateRgbaTexture(frame.d3d, static_cast<int>(shot.width), static_cast<int>(shot.height),
                                                                        shot.rgba.data()))
                                shot_ = *made;
                    }
                }
                if (shot_ && page.category < 0) {
                    page.preview = shot_.Id();
                    page.previewWidth = static_cast<float>(shot_.width);
                    page.previewHeight = static_cast<float>(shot_.height);
                }
                if (artToLoad) LoadArt(frame, *artToLoad);
                // This overlay draws after the game's CursorMenu, so FusionUI's game-style pointer goes on top of the rows.
                ImGui::GetIO().MouseDrawCursor = shown != Screen::None && shown != Screen::Title && frame.device == fusionui::Device::KeyboardMouse;
                if (shown == Screen::None || shown == Screen::Title) return;
                // The client runtime sets the device again before this client's next frame.
                if (menuPad) fusionui::common::SetActiveDevice(static_cast<std::uint32_t>(fusionui::PromptDevice(fusionui::Device::Gamepad)));
                seconds_ += frame.deltaSeconds;
                fusionui::fo4::BeginMenu("##fusionhud-mainmenu", 0.0F, fusionui::fo4::kFo76Stage);
                if (shown != Screen::Credits && !title) titleImages.Draw(rows);
                if (shown == Screen::Credits) {
                    menupages::DrawCredits(credits);
                } else if (shown == Screen::Topics) {
                    // Stays on the last row the pointer moved to: Sync applies it to the stock list a frame later.
                    if (const auto result = menupages::DrawTopics(topics); result.hovered >= 0) {
                        hovered = result.hovered;
                        ++hoverMoves;
                    }
                } else if (shown == Screen::Settings) {
                    if (box.body.empty())
                        for (const auto& hint : hints) page.hints.push_back({hint.pad, hint.key.c_str(), hint.label.c_str(), hint.enabled, hint.flashing});
                    // No nav: the stock list keeps the keyboard and pad; the native page only reports the mouse.
                    const auto result = mm::DrawSettings(page, {});
                    if (result.hint >= 0 && static_cast<std::size_t>(result.hint) < hints.size()) pageHintPressed = hints[result.hint].Press();
                    if (result.selected != page.selected) {
                        hovered = result.selected;
                        ++hoverMoves;
                    }
                    std::optional<Action> action;
                    if (result.pressed >= 0) action = Action{result.pressed, 0};
                    else if (result.changed >= 0)
                        action = Action{result.changed, result.value > page.rows[static_cast<std::size_t>(result.changed)].value ? 1 : -1};
                    else if (result.slid >= 0) action = Action{result.slid, 0, result.fraction};
                    const std::lock_guard lock(mutex);
                    settingsPage.scroll = result.scroll;
                    if (action) pending = action;
                } else {
                    if (rows.selected != artRow_) artRow_ = rows.selected, artSince_ = seconds_;
                    for (auto& row : rows.rows)
                        if (const auto found = art_.find(std::string(ArtLabel(row.image))); found != art_.end())
                            row.art = Frame(found->second, seconds_ - artSince_);
                    const auto result = mm::DrawList(rows);
                    // Only a moving mouse selects: a still cursor must not undo keyboard selection.
                    if (result.hovered != hovered.exchange(result.hovered) || ImGui::GetIO().MouseDelta.y != 0.0F)
                        if (result.hovered >= 0) ++hoverMoves;
                }
                std::vector<fusionui::fo4::Hint> bar;
                for (const auto& hint : hints) bar.push_back({hint.pad, hint.key.c_str(), hint.label.c_str(), hint.enabled, hint.flashing});
                const auto drawBar = [&] {
                    if (const int clicked = bar.empty() ? -1 : fusionui::styles::controls::ScreenHints(bar, fusionui::fo76::theme::MenuInk()); clicked >= 0 && static_cast<std::size_t>(clicked) < hints.size())
                        pageHintPressed = hints[static_cast<std::size_t>(clicked)].Press();
                };
                if (box.body.empty() && shown != Screen::Settings && shown != Screen::Credits) drawBar();
                fusionui::fo4::EndMenu();
                // The box gets its own later window over a dim so the page under it never draws over it. Unarmed: this draw
                // never presses anything itself; the pointer and the pad reach the stock movie through ConfirmInput and StageClick.
                int under = -1;
                if (!box.body.empty()) {
                    fusionui::fo4::BeginMenu("##fusionhud-mainmenu-confirm", 0.6F, fusionui::fo4::kFo76Stage);
                    int selected = confirmSelected.load();
                    messagebox::Draw(box, selected, false, -1, &under);
                    if (under >= 0 && (ImGui::GetIO().MouseDelta.x != 0.0F || ImGui::GetIO().MouseDelta.y != 0.0F)) confirmSelected = under;
                    drawBar();
                    fusionui::fo4::EndMenu();
                }
                confirmHovered = under;
                ++draws;
            }

        private:
            struct LoadedArt {
                fusionui::Texture texture;
                pull::MenuArt art;
            };

            static mm::RowArt Frame(const LoadedArt& loaded, float seconds) {
                const auto& art = loaded.art;
                const auto cell = SheetCell(art.frames, art.columns, art.fps, art.loop, seconds);
                return {.texture = loaded.texture.Id(), .x = art.x, .y = art.y, .width = art.width, .height = art.height,
                        .uv0 = {cell.u0, cell.v0}, .uv1 = {cell.u1, cell.v1}};
            }

            void ReleaseArt() {
                for (auto& [label, art] : art_) art.texture.Release();
                art_.clear();
            }

            void LoadArt(const fusionui::FrameContext& frame, const std::vector<pull::MenuArt>& wanted) {
                ReleaseArt();
                for (const auto& art : wanted) {
                    auto texture = fusionui::LoadImageFile(frame.d3d, DataPath(art.path));
                    if (!texture) {
                        spdlog::warn("main menu: title art {} did not load ({}); keeping the icon", art.label, art.path);
                        continue;
                    }
                    art_.insert_or_assign(art.label, LoadedArt{*texture, art});
                }
            }

            fusionui::Texture shot_;
            std::map<std::string, LoadedArt> art_;
            float seconds_{}, artSince_{};
            int artRow_ = -1;
        } overlay;

        struct Movie {
            Value main, panel, list, rows;
        };

        bool FindMovie(RE::IMenu& menu, Movie& found) {
            auto* movie = menu.uiMovie.get();
            if (!movie) return false;
            Value& main = found.main;
            bool located = menu.menuObj.IsObject() && menu.menuObj.GetMember("MainPanel_mc", &found.panel) && found.panel.IsObject();
            if (located) main = menu.menuObj;
            for (const auto* path : {"root.Menu_mc", "root1.Menu_mc", "root", "root1"})
                if (!located && movie->GetVariable(&main, path) && main.IsObject() && main.GetMember("MainPanel_mc", &found.panel) &&
                    found.panel.IsObject())
                    located = true;
            return located && found.panel.GetMember("List_mc", &found.list) && found.list.IsObject() &&
                   found.list.GetMember("entryList", &found.rows) && found.rows.IsArray();
        }

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }

        int Int(const Value& object, const char* name, int fallback) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            if (value.IsInt()) return value.GetInt();
            if (value.IsUInt()) return static_cast<int>(value.GetUInt());
            if (value.IsNumber()) return static_cast<int>(value.GetNumber());
            return fallback;
        }

        double Number(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) ? NumberOf(value) : 0.0;
        }

        std::string Text(const Value& object, const char* name) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value) || !value.IsString()) return {};
            std::string text = value.GetString();
            return text.starts_with('$') ? Translate(text) : text;
        }

        // A stock text field's text, translated; blank (vanilla clears fields to " ") reads empty.
        std::string FieldText(const Value& field) {
            std::string text = Text(field, "text");
            return text.find_first_not_of(' ') == std::string::npos ? std::string{} : text;
        }

        Value Child(const Value& parent, std::initializer_list<const char*> path) {
            Value at = parent;
            for (const auto* name : path) {
                Value next;
                if (!at.IsObject() || !at.GetMember(name, &next)) return {};
                at = next;
            }
            return at;
        }

        void SetVisible(Value clip, bool visible) {
            if (clip.IsDisplayObject() || clip.IsObject()) clip.SetMember("visible", Value(visible));
        }

        MovieState ReadState(Movie& found, std::string& current, std::string& returnState) {
            MovieState state{.listFound = true};
            Value value, stage, focus;
            current = found.main.GetMember("currentState", &value) && value.IsString() ? value.GetString() : "";
            state.state = current;
            returnState = Text(Child(found.main, {"ConfirmPanel_mc"}), "returnType");
            state.returnState = returnState;
            state.panelVisible = Flag(found.panel, "visible");
            state.helpListVisible = Flag(Child(found.main, {"HelpPanel_mc", "HelpList_mc"}), "visible");
            state.focusInPanel = true;
            if (found.main.GetMember("stage", &stage) && stage.IsObject() && stage.GetMember("focus", &focus) && focus.IsDisplayObject()) {
                Value inside;
                const std::array args{focus};
                state.focusInPanel = found.panel.Invoke("contains", &inside, args) && inside.IsBoolean() && inside.GetBoolean();
            }
            return state;
        }

        void Press(Scaleform::GFx::Movie& movie, Value& listClip, int row) {
            listClip.SetMember("selectedIndex", Value(row));
            Value event;
            const std::array args{Value("BSScrollingList::itemPress"), Value(true), Value(true)};
            movie.CreateObject(&event, "flash.events.Event", args.data(), static_cast<std::uint32_t>(args.size()));
            const std::array dispatch{event};
            if (!event.IsObject() || !listClip.Invoke("dispatchEvent", nullptr, dispatch)) spdlog::warn("main menu: row press not dispatched");
        }

        void PressKey(Scaleform::GFx::Movie& movie, Value& listClip, std::uint32_t keyCode) {
            Value event;
            const std::array args{Value("keyDown"), Value(true), Value(false), Value(0u), Value(keyCode)};
            movie.CreateObject(&event, "flash.events.KeyboardEvent", args.data(), static_cast<std::uint32_t>(args.size()));
            const std::array call{event};
            if (!event.IsObject() || !listClip.Invoke("onKeyDown", nullptr, call)) spdlog::warn("main menu: settings step not dispatched");
        }

        // The stock slider's own drag (Option_Scrollbar.onThumbMouseMove) for the selected row: its clip takes the value and reports it.
        void Slide(Scaleform::GFx::Movie& movie, Value& listClip, float fraction) {
            Value entry, clip, event;
            const std::array args{Value("SettingsOptionItem::value_change"), Value(true), Value(true)};
            movie.CreateObject(&event, "flash.events.Event", args.data(), static_cast<std::uint32_t>(args.size()));
            const int at = listClip.GetMember("selectedEntry", &entry) ? Int(entry, "clipIndex", -1) : -1;
            const std::array index{Value(at)}, dispatch{event};
            if (at < 0 || !event.IsObject() || !listClip.Invoke("GetClipByIndex", &clip, index) || Int(clip, "itemIndex", -1) != Int(listClip, "selectedIndex", -2) ||
                !clip.SetMember("value", Value(static_cast<double>(fraction))) || !clip.Invoke("dispatchEvent", nullptr, dispatch))
                spdlog::warn("main menu: slider drag not dispatched");
        }

        // MainMenu.as's own sound calls (BGSCodeObj.PlayFocusSound): they work on the title screen, before any sound form
        // has loaded.
        void PlaySound(const Value& main, const char* call) {
            Value code;
            if (main.IsObject() && main.GetMember("BGSCodeObj", &code) && code.IsObject()) code.Invoke(call);
        }

        // FusionUI draws its own pointer over the native screens. The CursorMenu re-shows its arrow when menus refresh, so
        // the hide is re-applied every advance while a native screen draws.
        void SetGameCursorVisible(bool visible) { inspect::cursor::Cover(inspect::cursor::kMenus, !visible); }

        // FO4 .fos saves keep their screenshot after the header (ParseSaveShot); returned as RGBA.
        std::optional<Image> ReadSaveShot(const std::filesystem::path& file) {
            std::ifstream in(file, std::ios::binary);
            std::vector<std::uint8_t> head(4096);
            if (!in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size())) && in.gcount() <= 0) return std::nullopt;
            head.resize(static_cast<std::size_t>(in.gcount()));
            const auto layout = ParseSaveShot(head);
            if (!layout) return std::nullopt;
            std::vector<std::uint8_t> pixels(std::size_t{layout->width} * layout->height * layout->bytesPerPixel);
            in.clear();
            in.seekg(static_cast<std::streamoff>(layout->offset));
            if (!in.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()))) return std::nullopt;
            Image picture{layout->width, layout->height, {}};
            picture.rgba.resize(std::size_t{layout->width} * layout->height * 4);
            for (std::size_t i = 0, n = std::size_t{layout->width} * layout->height; i < n; ++i) {
                const auto* p = &pixels[i * layout->bytesPerPixel];
                picture.rgba[i * 4] = p[0], picture.rgba[i * 4 + 1] = p[1], picture.rgba[i * 4 + 2] = p[2], picture.rgba[i * 4 + 3] = 255;
            }
            return picture;
        }

        // Matched by position as the engine does: a row text is no file or location to compare ("[M] " prefix,
        // Quicksave / Exitsave label, cut at 30).
        std::string SaveFileNameOf(int row, bool saving) {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto at = manager ? SaveListIndex(row, manager->saveGameList.size(), saving) : std::nullopt;
            const auto* save = at ? manager->saveGameList[static_cast<std::uint32_t>(*at)] : nullptr;
            return save && save->fileName ? save->fileName : "";
        }

        std::filesystem::path SaveFilePath(const std::string& fileName) {
            const auto* local = RE::GetINISetting("sLocalSavePath:General");
            const std::string folder = local && local->GetType() == RE::Setting::SETTING_TYPE::kString && local->GetString().data()
                                           ? std::string(local->GetString()) : std::string("Saves\\");
            std::filesystem::path file = fusionframework::paths::LogDir().parent_path() / folder / fileName;
            if (file.extension() != ".fos") file += ".fos";
            return file;
        }

        struct Session {
            Scaleform::GFx::Movie* movie{};
        // Per open MainMenu / PauseMenu movie; reset when either closes.
            bool enabled{};  // [MainMenu] / [PauseMenu] bEnabled, read when the movie opens
            bool native{};   // the stock list is hidden and the native list draws
            bool warned{};
            bool failed{};  // the native list never drew: the stock list stays for this menu
            bool listening{};
            bool stockHidden{};  // kHiddenStock is hidden, from LoadMovie (HideAtLoad) or the first native advance
            std::uint32_t advances{}, drawsAtShow{};
            unsigned seenMoves{};
            Page page{};
            Value list;
            Value main;  // the stock MainMenu object, whose own confirm / cancel answer a box without readable stock hints
            // The save rows, each read once as the engine fills it (FillSaveRows): reading hundreds of saves every frame lagged.
            std::vector<mm::Setting> saveRows;
            std::uint32_t saveCount{};
            std::size_t saveFilled{};
            SaveShotWait shotWait;
            // Save screenshots are read off the game thread; a few finished ones stay for the menu's lifetime (a save can be
            // overwritten while the menu is open, so the cache does not outlive it).
            struct ShotLoader {
                std::optional<std::string> wanted;
                std::string loading;
                std::future<std::optional<Image>> future;
                std::vector<std::pair<std::string, Image>> cache;
                const Image* Find(const std::string& name) {
                    const auto it = std::ranges::find(cache, name, &std::pair<std::string, Image>::first);
                    if (it == cache.end()) return nullptr;
                    std::rotate(it, it + 1, cache.end());
                    return &cache.back().second;
                }
                void Store(std::string name, Image image) {
                    if (cache.size() >= 6) cache.erase(cache.begin());
                    cache.emplace_back(std::move(name), std::move(image));
                }
            } shots;
            bool hidConfirm{};  // ConfirmPanel_mc hidden for an accepted load; shown again if the load backs out
            bool confirming{};
            std::vector<Value> hints;  // the stock BSButtonHints the native confirm box's buttons stand for, in order
            std::vector<Value> pageHintClips;  // the stock BSButtonHints pageHints stand for
            // The last hints read for a page and confirm state, kept while the stock bar reads none (after an alt-tab its hints
            // were gone and no bar drew).
            std::vector<hintbar::Hint> keptHints;
            std::vector<Value> keptHintClips;
            std::pair<Page, bool> keptFor{};
            bool hearingValues{};
            std::vector<enginesettings::Row> engineRows;  // the rows appended to the stock options list, by fusionHudRow
            bool gated{};                       // a busy task or the data load holds some rows (GatedRow)
            bool busyLogged{};
            std::map<int, RowFlags> stockFlags;  // those rows' own flags, by MainMenu.as index, put back when it ends
        } session;
        Scaleform::GFx::Movie* hiddenAtLoad{};  // the movie HideAtLoad hid, for its session to show again

        // The stock lists stay in the movie with their input; only their look is hidden (alpha keeps visible, the
        // step-aside signal, intact) and their row clips stop taking the mouse, which the native rows hit-test instead.
        void HideStock(Movie& found, bool hide) {
            const Value alpha(hide ? 0.0 : 1.0);
            for (const auto* name : kHiddenStock) {
                Value clip;
                if (!found.main.GetMember(name, &clip) || !clip.IsDisplayObject()) continue;
                clip.SetMember("alpha", alpha);
                clip.SetMember("mouseChildren", Value(!hide));
            }
        }

        // MainMenu's bar redirects to ButtonBarMenu, which draws over the native page; hidden here, as buttonbar's ButtonBarMenu
        // hook is installed only at kGameDataReady (after the title menu) and left it showing in game too (logged alpha 1).
        // Shown again only outside sElements "on", where buttonbar keeps it hidden itself.
        void HideButtonBar(bool hide) {
            const auto bar = menurefs::Get(RE::BSFixedString("ButtonBarMenu"));
            if (!bar || !bar->menuObj.IsObject() || (!hide && settings::Elements() == config::Elements::On)) return;
            bar->menuObj.SetMember("alpha", Value(hide ? 0.0 : 1.0));
            // At alpha 0 Flash still hit-tests the stock hints; the native bar's clicks are the only ones.
            if (Value holder; bar->menuObj.GetMember("ButtonBarHolder_mc", &holder) && holder.IsDisplayObject())
                holder.SetMember("mouseChildren", Value(!hide));
        }

        std::vector<Value> Entries(const Value& listClip) {
            std::vector<Value> rows;
            Value entries;
            if (!listClip.IsObject() || !listClip.GetMember("entryList", &entries) || !entries.IsArray()) return rows;
            for (std::uint32_t i = 0, count = entries.GetArraySize(); i < count; ++i) {
                Value entry;
                entries.GetElement(i, &entry);
                rows.push_back(entry);
            }
            return rows;
        }

        // MainMenu.as onAcceptPress on a load's yes calls FinishLoadGame and empties ConfirmPanel_mc, but the state stays
        // SAVE_LOAD_CONFIRM_STATE and the save list stays up until the loading menu opens.
        bool LoadAccepted(const Movie& found) {
            if (Text(found.main, "currentState") != "SAVE_LOAD_CONFIRM_STATE" || Flag(Child(found.main, {"SaveLoadHolder_mc", "Panel_mc"}), "isSaving"))
                return false;
            return FieldText(Child(found.main, {"ConfirmPanel_mc", "Text_mc", "TextPulse_mc", "textField"})).empty();
        }

        mm::List CategoryList(const Value& listClip) {
            mm::List rows{.kind = mm::Kind::Pause, .selected = Int(listClip, "selectedIndex", -1)};
            for (const auto& entry : Entries(listClip))
                rows.rows.push_back({.label = Text(entry, "text"), .disabled = Flag(entry, "disabled"), .busy = Flag(entry, "waitingForLoad")});
            return rows;
        }

        // SaveLoadHolder_mc.Panel_mc: the selected save's details (vanilla's own text fields) in the left column.
        mm::SettingsPage SavePage(const Value& panel, const Value& listClip) {
            mm::SettingsPage page{.category = -1, .selected = Int(listClip, "selectedIndex", -1)};
            if (auto text = FieldText(Child(panel, {"PlayerInfo_tf"})); !text.empty()) {
                page.categories.push_back(std::move(text));
                // SaveLoadPanel.as writes the rest for a readable save alone: beside [New Save] or a damaged one they still hold
                // the last save's, or the movie's own sample text.
                if (const auto entry = Child(panel, {"List_mc", "selectedEntry"}); !Flag(entry, "corrupt") && !Flag(entry, "obsolete"))
                    for (const auto* name : {"LevelText_tf", "LocationText_tf", "SaveTime_tf"})
                        if (auto detail = FieldText(Child(panel, {name})); !detail.empty()) page.categories.push_back(std::move(detail));
            }
            if (const auto mods = Child(panel, {"ModsLoaded_tf"}); Flag(mods, "visible"))
                if (auto text = FieldText(mods); !text.empty()) page.categories.push_back(std::move(text));
            return page;
        }

        // A save as a read-only row; nothing while the engine has not filled the entry yet (SetLocationName gives it its text).
        std::optional<mm::Setting> SaveRow(const Value& entry) {
            Value text, playTime;
            if (!entry.GetMember("text", &text) || !text.IsString()) return std::nullopt;
            mm::Setting row{.label = Text(entry, "text"), .kind = mm::Setting::Kind::Info, .disabled = Flag(entry, "disabled")};
            if (entry.GetMember("playTime", &playTime) && playTime.IsString()) row.options = {PlayTimeText(playTime.GetString())};
            return row;
        }

        // CharacterSelectList_mc: one row per character (and Show All Saves); a press is the stock onAcceptPress, which opens
        // that character's saves. No categories, so the page draws its rows alone.
        mm::SettingsPage CharacterPage(const Value& listClip) {
            mm::SettingsPage page{.category = 0, .selected = Int(listClip, "selectedIndex", -1)};
            for (const auto& entry : Entries(listClip))
                page.rows.push_back({.label = Text(entry, "text"), .kind = mm::Setting::Kind::Info, .disabled = Flag(entry, "disabled")});
            return page;
        }

        // OptionsPanel_mc.Fader_mc.List_mc (FO4 OptionsList): each entry's movieType, options, value as SettingsOptionItem
        // reads them.
        mm::SettingsPage OptionsPage(const Value& categoryList, const Value& listClip) {
            const auto categories = CategoryList(categoryList);
            mm::SettingsPage page{.category = categories.selected, .selected = Int(listClip, "selectedIndex", -1)};
            for (const auto& row : categories.rows) page.categories.push_back(row.label);
            const bool fo76Ink = style::Scheme(style::Family()) == fusionui::fo76::theme::ColorScheme::Fo76;
            for (const auto& entry : Entries(listClip)) {
                mm::Setting row{.label = Text(entry, "text"), .disabled = Flag(entry, "disabled")};
                Value raw;
                if (fo76Ink && entry.GetMember("text", &raw) && raw.IsString() && HudColorOption(raw.GetString())) row.disabled = true;
                const double value = Number(entry, "value");
                switch (OptionKindOf(Int(entry, "movieType", -1))) {
                case OptionKind::Slider:
                    row.kind = mm::Setting::Kind::Slider;
                    row.fraction = static_cast<float>(value);
                    break;
                case OptionKind::Toggle:
                    row.kind = mm::Setting::Kind::Toggle;
                    row.value = value == 1.0 ? 1 : 0;
                    break;
                case OptionKind::Stepper: {
                    row.value = static_cast<int>(value);
                    Value options;
                    if (entry.GetMember("options", &options) && options.IsArray())
                        for (std::uint32_t i = 0, count = options.GetArraySize(); i < count; ++i) {
                            Value option;
                            options.GetElement(i, &option);
                            std::string text = option.IsString() ? option.GetString() : "";
                            row.options.push_back(text.starts_with('$') ? Translate(text) : text);
                        }
                    // Option_OptionStepper.index clamps to the last entry: Survival is difficulty 6 on the six-entry list.
                    if (!row.options.empty()) row.value = std::min(row.value, static_cast<int>(row.options.size()) - 1);
                    break;
                }
                case OptionKind::Unknown:
                    row.kind = mm::Setting::Kind::Info;
                    row.disabled = true;
                    break;
                }
                page.rows.push_back(std::move(row));
            }
            return page;
        }

        constexpr std::uint32_t kEngineRowId = 0xFB000000;  // far past the engine's own option ids

        // Fusion HUD's engine-setting rows join the stock options list as ordinary entries, so the stock list's own keys,
        // pad and the native rows' mouse steps reach them like any stock row. Re-added whenever the movie refills the list.
        void AppendEngineRows(Scaleform::GFx::Movie& movie, const Value& categoryList, Value& listClip) {
            const auto categories = Entries(categoryList);
            const int at = Int(categoryList, "selectedIndex", -1);
            Value text;
            if (at < 0 || static_cast<std::size_t>(at) >= categories.size() || !categories[static_cast<std::size_t>(at)].GetMember("text", &text) ||
                !text.IsString())
                return;
            const auto category = enginesettings::CategoryOf(text.GetString());
            static std::set<std::string> logged;
            if (!category && logged.insert(text.GetString()).second) spdlog::info("settings: no engine rows for category {}", text.GetString());
            Value entries;
            if (!category || !listClip.GetMember("entryList", &entries) || !entries.IsArray()) return;
            for (const auto& entry : Entries(listClip))
                if (entry.HasMember("fusionHudRow")) return;
            session.engineRows = enginesettings::Rows(*category);
            if (logged.insert(text.GetString()).second) {
                std::string labels;
                for (const auto& row : session.engineRows) labels += (labels.empty() ? "" : ", ") + std::string(row.definition.label);
                spdlog::info("settings: {} rows added to {}: {}", session.engineRows.size(), text.GetString(), labels);
            }
            for (std::size_t row = 0; row < session.engineRows.size(); ++row) {
                const auto& [definition, selected] = session.engineRows[row];
                Value entry, options;
                movie.CreateObject(&entry);
                const auto label = enginesettings::Shown(definition.label);
                entry.SetMember("text", Value(label.c_str()));
                entry.SetMember("movieType", Value(static_cast<std::uint32_t>(definition.control)));
                if (definition.control == enginesettings::Control::Stepper) {
                    movie.CreateArray(&options);
                    for (const auto& choice : definition.choices) options.PushBack(Value(enginesettings::Shown(choice.label).c_str()));
                    entry.SetMember("options", options);
                }
                entry.SetMember("ID", Value(kEngineRowId + static_cast<std::uint32_t>(row)));
                entry.SetMember("value", Value(static_cast<double>(selected)));
                entry.SetMember("fusionHudRow", Value(static_cast<std::uint32_t>(row)));
                entries.PushBack(entry);
            }
            if (!session.engineRows.empty()) listClip.Invoke("InvalidateData");
        }

        // SettingsOptionItem's value change, heard on the options list before it bubbles to MainMenu.onSettingsValueChange:
        // one of our rows is applied here and stopped, so the engine never sees an id it doesn't own.
        class EngineValueChanged final : public Scaleform::GFx::FunctionHandler {
        public:
            void Call(const Params& params) override {
                if (params.argCount < 1) return;
                Value event = params.args[0], list, item;
                if (!event.GetMember("currentTarget", &list) || !event.GetMember("target", &item)) return;
                const auto entries = Entries(list);
                const int index = Int(item, "itemIndex", -1);
                if (index < 0 || static_cast<std::size_t>(index) >= entries.size()) return;
                const int row = Int(entries[static_cast<std::size_t>(index)], "fusionHudRow", -1);
                if (row < 0) return;
                event.Invoke("stopPropagation");
                if (static_cast<std::size_t>(row) >= session.engineRows.size()) return;
                auto& [definition, selected] = session.engineRows[static_cast<std::size_t>(row)];
                const auto choice = enginesettings::ChoiceOf(definition, Int(item, "value", -1));
                if (!choice || *choice == selected) return;
                selected = *choice;
                enginesettings::Apply(definition.choices[*choice]);
            }
        };

        // FO4 InputMappingListEntry: "$" + text names the control; PCKeyName (keyboard) or buttonName (pad) its binding.
        mm::SettingsPage ControlsPage(const Value& categoryList, const Value& listClip) {
            const auto categories = CategoryList(categoryList);
            mm::SettingsPage page{.category = categories.selected, .selected = Int(listClip, "selectedIndex", -1), .controls = true};
            for (const auto& row : categories.rows) page.categories.push_back(row.label);
            for (const auto& entry : Entries(listClip)) {
                Value raw;
                const std::string name = entry.GetMember("text", &raw) && raw.IsString() ? raw.GetString() : "";
                std::string label = Translate("$" + name);
                if (label.starts_with('$')) label = name;
                std::string key = Text(entry, "PCKeyName");
                if (key.empty()) {
                    key = Text(entry, "buttonName");  // "Xenon_A", "PS3_X": the pad button after the platform prefix
                    if (const auto cut = key.find('_'); cut != std::string::npos) key = key.substr(cut + 1);
                }
                page.rows.push_back({.label = std::move(label), .kind = mm::Setting::Kind::Info, .options = {key.empty() ? "???" : key},
                                     .disabled = Flag(entry, "disabled")});
            }
            return page;
        }

        // HelpPanel_mc / InstalledContentPanel_mc: the stock topic list, and the title and text the stock movie fills in for
        // the selected topic (it does that itself when the selection moves). DLCPanel_mc: the add-ons, the selected one's
        // status line (INSTALLED / AVAILABLE ...) in place of a text.
        menupages::Topics TopicsPage(const Movie& found, Page page, const Value& listClip) {
            using Kind = menupages::Topics::Kind;
            menupages::Topics topics{.selected = Int(listClip, "selectedIndex", -1),
                                     .kind = page == Page::AddOns ? Kind::AddOns : page == Page::Help ? Kind::Help : Kind::InstalledContent};
            for (const auto& entry : Entries(listClip)) topics.rows.push_back({.label = Text(entry, "text"), .dim = Flag(entry, "disabled")});
            if (page == Page::AddOns) {
                const Value panel = Child(found.main, {"DLCPanel_mc"});
                if (topics.selected >= 0 && static_cast<std::size_t>(topics.selected) < topics.rows.size())
                    topics.title = topics.rows[static_cast<std::size_t>(topics.selected)].label;
                const Value status = Child(panel, {"DLCInstalledText_tf"});
                topics.note = Flag(status, "visible") ? FieldText(status) : std::string{};
                topics.noteDim = Number(status, "alpha") < 1.0;
                if (topics.rows.empty())
                    for (const auto* name : {"textField", "text_tf", "Text_tf"})
                        if (topics.empty = FieldText(Child(panel, {"EmptyWarning_mc", name})); !topics.empty.empty()) break;
                return topics;
            }
            const bool help = page == Page::Help;
            topics.wideList = !help;
            const Value text = Child(found.main, {help ? "HelpText" : "InstalledContentText"});
            topics.title = FieldText(Child(found.main, {help ? "HelpTitleText" : "InstalledContentTitleText"}));
            topics.body = messagebox::CleanBody(Text(text, "text"));
            const double last = Number(text, "maxScrollV");
            topics.scroll = last > 1.0 ? static_cast<float>((Number(text, "scrollV") - 1.0) / (last - 1.0)) : 0.0F;
            return topics;
        }

        // The engine draws a frosted plate behind each help and installed content text area (SetBackgroundVisible 2..5);
        // the native pages draw their own.
        void HideTopicPlates(const Value& main) {
            Value code;
            if (!main.GetMember("BGSCodeObj", &code) || !code.IsObject()) return;
            for (std::uint32_t plate = 2; plate <= 5; ++plate) {
                const std::array args{Value(plate), Value(false)};
                code.Invoke("SetBackgroundVisible", nullptr, args);
            }
        }

        // The stock hint bar's shown buttons (MainMenu's own bar, or ButtonBarMenu's when the bar is redirected there), in
        // the bar's order: CONFIRM / MAIN MENU, DESKTOP, CANCEL while a confirmation is asked.
        // `withAccept` also takes the hidden A hint: MainMenu.as UpdateButtons shows CONFIRM on the save list only for a keyboard,
        // and the pad's A still loads there.
        std::vector<Value> StockHints(const Value& main, bool withAccept = false) {
            std::vector<Value> hints;
            // numChildren is an AS3 int, which a Number-only read skipped: every bar read 0 hints in game.
            const auto children = [](const Value& clip, auto&& visit) { lockterm::stock::ForEachChild(clip, visit); };
            // BSButtonHintBar's ButtonHintBarInternal_mc is private, which native GetMember cannot read (stockHints read 0 in
            // game and every native confirm box was dropped); its hints are reached through the bar's children instead.
            const auto collect = [&](const Value& bar) {
                children(bar, [&](const Value& internal) {
                    children(internal, [&](const Value& hint) {
                        if (!lockterm::stock::HintVisible(hint) && !(withAccept && hintbar::GlyphPad(Text(hint, "ControllerButton")) == FUSIONUI_PAD_A)) return;
                        if (!Text(hint, "ButtonText").empty()) hints.push_back(hint);
                    });
                });
            };
            collect(Child(main, {"ButtonHintBar_mc"}));
            if (const auto bar = menurefs::Get(RE::BSFixedString("ButtonBarMenu")); hints.empty() && bar && bar->menuObj.IsObject())
                collect(Child(bar->menuObj, {"ButtonBarHolder_mc", "ButtonHintBar_mc"}));
            return hints;
        }

        messagebox::View ConfirmView(const Movie& found, std::string_view state, std::vector<Value>& hints) {
            const Value panel = Child(found.main, {"ConfirmPanel_mc"});
            // Asked by the state and its text, not ConfirmPanel_mc.visible: in game the panel read hidden for most of a load's
            // confirm and no box showed. Only a save in progress (onAcceptPress hides the panel for "Saving...") has no box.
            if (state == "SAVE_LOAD_CONFIRM_STATE" && !Flag(panel, "visible") && Flag(Child(found.main, {"SaveLoadHolder_mc", "Panel_mc"}), "isSaving"))
                return {};
            messagebox::View view{.body = messagebox::CleanBody(FieldText(Child(panel, {"Text_mc", "TextPulse_mc", "textField"})))};
            if (view.body.empty()) return {};
            if (state == "CONTINUE_CONFIRM_STATE")
                for (const auto& line : SavePage(Child(found.main, {"SaveLoadHolder_mc", "Panel_mc"}), {}).categories) view.body += "\n" + line;
            const auto bar = StockHints(found.main);
            std::vector<hintbar::StockHint> stock;
            for (const auto& clip : bar)
                stock.push_back({.text = Text(clip, "ButtonText"), .pcKey = Text(clip, "PCKey"), .controller = Text(clip, "ControllerButton")});
            for (const auto i : hintbar::ConfirmOrder(stock)) hints.push_back(bar[i]);
            for (const auto& hint : hints) {
                // ButtonText is the raw "$CONFIRM" key; one the translations lack reads without its "$".
                auto label = messagebox::CleanBody(Text(hint, "ButtonText"));
                view.buttons.push_back(label.starts_with('$') ? label.substr(1) : label);
            }
            // No readable stock hints: still ask, with the confirm and cancel MainMenu.as answers itself (StageClick calls them).
            if (view.buttons.empty())
                for (const auto* key : {"$CONFIRM", "$CANCEL"}) {
                    auto label = Translate(key);
                    view.buttons.push_back(label.starts_with('$') ? label.substr(1) : label);
                }
            return view;
        }

        int ConfirmButtons() { return session.hints.empty() ? 2 : static_cast<int>(session.hints.size()); }

        // A confirm box button: the stock hint's own click, so the movie answers as if its hint was clicked; without readable
        // hints, MainMenu.as's own accept / cancel.
        bool PressConfirm(int button) {
            if (!session.confirming || button < 0 || button >= ConfirmButtons()) return false;
            if (session.hints.empty()) {
                session.main.Invoke(button == 0 ? "onAcceptPress" : "onCancelPress");
            } else {
                const Value none;
                session.hints[static_cast<std::size_t>(button)].Invoke("onTextClick", nullptr, &none, 1);
            }
            return true;
        }

        class StageClick final : public Scaleform::GFx::FunctionHandler {
        public:
            void Call(const Params&) override {
                if (!session.native || !session.movie) return;
                if (PressConfirm(confirmHovered.load())) return;
                // Settings and save rows, scroll arrows and the hint bar take the press from ImGui (DrawSettings) a frame later;
                // only the plain lists press on mouse down. A press handled here never reaches ImGui, or it would land on
                // whatever is under the pointer once the box or list it answered has gone.
                if (!session.confirming && (session.page == Page::Main || session.page == Page::SettingsCategories)) {
                    const int row = hovered.load();
                    bool enabled;
                    {
                        const std::lock_guard lock(mutex);
                        enabled = row >= 0 && static_cast<std::size_t>(row) < list.rows.size() && !list.rows[static_cast<std::size_t>(row)].disabled;
                    }
                    if (enabled) return Press(*session.movie, session.list, row);
                }
                const std::lock_guard lock(mutex);
                stageMouse.push_back({.button = true, .down = true});
            }
        };

        class StageMouseInput final : public Scaleform::GFx::FunctionHandler {
        public:
            explicit StageMouseInput(bool wheel) : wheel_(wheel) {}
            void Call(const Params& params) override {
                if (!session.native) return;
                const int delta = wheel_ && params.argCount > 0 ? Int(params.args[0], "delta", 0) : 0;
                if (wheel_ && delta == 0) return;
                const std::lock_guard lock(mutex);
                if (wheel_) stageMouse.push_back({.wheel = delta > 0 ? 1.0F : -1.0F});
                else stageMouse.push_back({.button = true, .down = false});
            }

        private:
            bool wheel_;
        };

        // Set at kGameDataReady (Install); the title menu runs ~20 s before it, while TESDataHandler is still null.
        std::atomic<bool> dataReady{};

        // Gated on the stock entries themselves, so the stock keys, its mouse and the native rows' presses all meet
        // MainMenu.as's disabled check; the native rows read the flags back and draw the wait spinner.
        // A task that stopped moving lapses for the session (BusyLapsed); the warning names it for the player's log.
        bool BusyHolds(const std::optional<fusionframework::busy::Task>& task) {
            using Clock = std::chrono::steady_clock;
            static std::optional<Clock::time_point> since;
            static Clock::time_point movedAt;
            static std::tuple<std::string, std::string, std::uint32_t, std::uint32_t> last;
            static bool lapsed{};
            if (!task || lapsed) return since.reset(), false;
            const auto now = Clock::now();
            if (auto seen = std::tuple{task->owner, task->label, task->done, task->total}; !since || seen != last) {
                if (!since) since = now;
                last = std::move(seen);
                movedAt = now;
            }
            const auto seconds = [&](Clock::time_point from) { return std::chrono::duration<double>(now - from).count(); };
            if (!BusyLapsed(seconds(*since), seconds(movedAt))) return true;
            lapsed = true;
            spdlog::warn("main menu: {} has been busy ({}, {}/{}) for {:.0f} s, {:.0f} s without progress; CONTINUE, NEW and LOAD no longer wait",
                         task->owner, task->label, task->done, task->total, seconds(*since), seconds(movedAt));
            return false;
        }

        void GateStartRows(const Movie& found) {
            const auto task = fusionframework::busy::Active();
            const bool busy = BusyHolds(task), loading = !dataReady.load(), gating = busy || loading;
            if (!gating && !std::exchange(session.gated, false)) return;
            session.gated = gating;
            if (busy != std::exchange(session.busyLogged, busy)) {
                if (busy) spdlog::info("main menu: {} is busy ({}); CONTINUE, NEW and LOAD wait", task->owner, task->label);
                else spdlog::info("main menu: startup work done; CONTINUE, NEW and LOAD are back");
            }
            for (std::uint32_t i = 0, count = found.rows.GetArraySize(); i < count; ++i) {
                Value entry;
                found.rows.GetElement(i, &entry);
                const int index = Int(entry, "index", -1);
                if (!StartsGame(index) && !WaitsForData(index)) continue;
                const RowFlags now{Flag(entry, "disabled"), Flag(entry, "waitingForLoad")};
                // An entry not showing the wait is the movie's own (it rebuilt the list): keep its flags to put back.
                if (gating && now != GatedRow(index, now, busy, loading)) session.stockFlags[index] = now;
                const auto stock = session.stockFlags.find(index);
                if (stock == session.stockFlags.end()) continue;
                if (const auto shown = GatedRow(index, stock->second, busy, loading); shown != now) {
                    entry.SetMember("disabled", Value(shown.disabled));
                    entry.SetMember("waitingForLoad", Value(shown.waiting));
                }
            }
            if (!gating) session.stockFlags.clear();
        }

        void StopNative(Movie* found) {
            if (found && std::exchange(session.stockHidden, false)) {
                HideStock(*found, false);
                if (session.movie) session.movie->Capture();
            }
            if (session.native) SetGameCursorVisible(true), HideButtonBar(false);
            // A stock or mod page (MCM's BACK) puts its hints on the stock bar, which stays hidden while the menu owns them.
            for (const auto* name : {"MainMenu", "PauseMenu"}) buttonbar::OwnHints(name, false);
            session.native = false;
            session.page = Page::None;
            session.confirming = false;
            session.hints.clear();
            const std::lock_guard lock(mutex);
            screen = Screen::None;
            confirmBox = {};
        }

        struct CreditsState {
            std::size_t strings{};
            std::shared_ptr<const CreditsText> text;
        } creditsRead;

        constexpr double kCreditsWindowStart = 650;  // the stage y the stock starts new lines at, about

        bool FindCredits(RE::IMenu& menu, Value& root) {
            auto* movie = menu.uiMovie.get();
            Value strings;
            const auto has = [&](const Value& at) { return at.IsObject() && at.GetMember("CreditsStrings", &strings) && strings.IsArray(); };
            if (has(menu.menuObj)) return root = menu.menuObj, true;
            for (const auto* path : {"root.Menu_mc", "root1.Menu_mc", "root", "root1"})
                if (movie && movie->GetVariable(&root, path) && has(root)) return true;
            return false;
        }

        // CreditsMenu opens over the title menu's list. Its movie keeps the keys, the wheel and the end of the roll; the
        // native roll follows the stock one, whose container is hidden.
        void SyncCredits(RE::IMenu& menu) {
            if (!session.movie || !session.enabled || session.failed || !fusionui::Available()) return;
            Value root, strings, lines;
            if (!FindCredits(menu, root) || !root.GetMember("CreditsStrings", &strings) || !root.GetMember("CreditsLines", &lines) || !lines.IsArray())
                return;
            const std::size_t count = strings.GetArraySize();
            if (count == 0) return;
            if (count != creditsRead.strings) {
                std::vector<std::string> raw;
                raw.reserve(count);
                for (std::uint32_t i = 0; i < count; ++i) {
                    Value line;
                    strings.GetElement(i, &line);
                    raw.push_back(line.IsString() ? line.GetString() : "");
                }
                creditsRead = {count, std::make_shared<const CreditsText>(MakeCreditsText(raw))};
            }
            if (!fusionui::IsOpen(overlay) && !fusionui::Open(overlay)) return;
            double position = 0;
            for (std::uint32_t i = lines.GetArraySize(); i-- > 0;) {
                Value line;
                lines.GetElement(i, &line);
                if (!line.IsDisplayObject()) continue;
                position = CreditsIndex(static_cast<int>(i), Number(Child(root, {"CreditsContainer"}), "y") + Number(line, "y"),
                                        Number(line, "height"), kCreditsWindowStart);
                break;
            }
            SetVisible(Child(root, {"CreditsContainer"}), false);
            const std::lock_guard lock(mutex);
            creditsPage = {creditsRead.text, position};
            screen = Screen::Credits;
        }

        void ShowBackdrop(mm::Kind kind) {
            if (kind == mm::Kind::Title && !fusionui::IsOpen(backdrop)) fusionui::Open(backdrop);
        }

        void StepAside(mm::Kind kind, bool loading = false) {
            ShowBackdrop(kind);
            const std::lock_guard lock(mutex);
            screen = StepAsideScreen(kind == mm::Kind::Title);
            if (!loading) loadingSince.reset();
            else if (!loadingSince) loadingSince = std::chrono::steady_clock::now();
        }

        class Closed final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override;
        } closed;

        // While the native rows show, the game maps the pad's A to the "Click" user event (logged in game), which ClickHandler sends
        // as a mouse click at the hidden cursor instead of GFxConvertHandler's Enter; the stock list never saw the press. Put back
        // "Accept" so A reaches the stock list as Enter, the way the keyboard's Enter does, and no stray click lands.
        // Keys pressed while still playing with the pad (FusionUI's InputTranslate list): F-keys and PrintScreen, Windows / Apps,
        // modifiers, Pause and the lock keys, volume and media keys. FO4's keyboard idCodes are Win32 virtual keys.
        bool BystanderKey(std::uint32_t vk) {
            return (vk >= 0x70 && vk <= 0x87) || vk == 0x2C || vk == 0x5B || vk == 0x5C || vk == 0x5D || (vk >= 0x10 && vk <= 0x14) ||
                   (vk >= 0xA0 && vk <= 0xA5) || vk == 0x90 || vk == 0x91 || (vk >= 0xAD && vk <= 0xB7);
        }

        class PadAccept final : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                auto* button = event ? const_cast<RE::ButtonEvent*>(event->As<RE::ButtonEvent>()) : nullptr;
                if (!button) return false;
                const auto code = static_cast<std::uint32_t>(button->idCode);
                if (button->value > 0.0F) {
                    const auto device = button->device.get();
                    if (device == RE::INPUT_DEVICE::kGamepad) menuPad = true;
                    else if ((device == RE::INPUT_DEVICE::kKeyboard && !BystanderKey(code)) || (device == RE::INPUT_DEVICE::kMouse && code < 8))
                        menuPad = false;
                }
                if (button->device.get() != RE::INPUT_DEVICE::kGamepad) return false;
                // A press the box took keeps its release too, or the release would reach the page under it (A's Enter key-up
                // presses the save list's row again).
                if (held_.contains(code)) return true;
                if (session.native && session.confirming && button->value > 0.0F && button->heldDownSecs == 0.0F &&
                    (code == kUp || code == kDown || code == kA || code == kB))
                    return true;
                if (session.native && code == kA && button->strUserEvent == "Click") button->strUserEvent = "Accept";
                return false;
            }

            // A confirmation is answered here, not through the stock keys the pad may never produce under a mixed input mod:
            // up / down choose a box button, A presses it, B cancels.
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                auto* button = const_cast<RE::ButtonEvent*>(event);
                button->disabled = true;
                button->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                const auto code = static_cast<std::uint32_t>(button->idCode);
                if (button->value <= 0.0F) {
                    held_.erase(code);
                    return;
                }
                if (button->heldDownSecs != 0.0F) return;
                held_.insert(code);
                const int count = ConfirmButtons();
                if (code == kUp || code == kDown) confirmSelected = std::clamp(confirmSelected.load() + (code == kDown ? 1 : -1), 0, count - 1);
                else if (code == kA) PressConfirm(std::clamp(confirmSelected.load(), 0, count - 1));
                else if (code == kB) session.main.Invoke("onCancelPress");
            }

        private:
            static constexpr std::uint32_t kUp = 0x1, kDown = 0x2, kA = 0x1000, kB = 0x2000;
            std::set<std::uint32_t> held_;
        } padAccept;

        void Sync(RE::IMenu& menu, mm::Kind kind) {
            auto* movie = menu.uiMovie.get();
            if (!movie) return;
            if (session.movie != movie) {
                session = {.movie = movie,
                           .enabled = settings::Effective()->GetBool(kind == mm::Kind::Title ? "MainMenu" : "PauseMenu", "bEnabled", true),
                           .stockHidden = std::exchange(hiddenAtLoad, nullptr) == movie};
                hovered = -1;
                menuPad = fusionui::ActiveDevice() == fusionui::Device::Gamepad;
                {
                    const std::lock_guard lock(mutex);
                    titleMenu = kind == mm::Kind::Title;
                }
                // The UI exists by the first advance; registering here also covers the title menu before kGameDataReady.
                static const bool sinking = [] {
                    if (auto* ui = RE::UI::GetSingleton()) ui->GetEventSource<RE::MenuOpenCloseEvent>()->RegisterSink(&closed);
                    // Ahead of ClickHandler and GFxConvertHandler, which read the user event after it.
                    inputhandlers::RegisterFront(static_cast<RE::BSInputEventUser*>(&padAccept));
                    return true;
                }();
                (void)sinking;
            }
            if (session.failed || !session.enabled) return;
            // A load started from this menu: the loading screen comes up while the menu is still open; the stock list
            // stays hidden under it.
            if (menurefs::IsOpen<RE::LoadingMenu>()) return StepAside(kind, true);
            if (menurefs::IsOpen(RE::BSFixedString("CreditsMenu"))) {
                const std::lock_guard lock(mutex);
                if (screen != Screen::Credits) screen = Screen::None;
                return;
            }
            // MOD SETTINGS opened from the title menu draws over it: the native list steps aside (the stock one stays
            // hidden) so the mouse over the settings window does not move the list's selection. DearModdingUI's window draws
            // before FusionUI's overlays, so the list would cover it at the title and over the pause menu.
            if (menurefs::IsOpen(RE::BSFixedString("DearModdingUI_Menu")) ||
                (kind == mm::Kind::Title && (menurefs::IsOpen(RE::BSFixedString("FUSIONUI_CursorMenu")) ||
                                             menurefs::IsOpen(RE::BSFixedString("FUSIONUI_PauseCursorMenu"))))) {
                hovered = -1;
                session.seenMoves = hoverMoves;
                StepAside(kind);
                const std::lock_guard lock(mutex);
                pending.reset();
                return;
            }
            Movie found;
            const bool listFound = FindMovie(menu, found);
            if (listFound && LoadAccepted(found)) {
                SetVisible(Child(found.main, {"SaveLoadHolder_mc"}), false);
                SetVisible(Child(found.main, {"ConfirmPanel_mc"}), false);
                session.hidConfirm = true;
                return StepAside(kind, true);
            }
            // New and Continue end in MainMenu::ShowLoading's SetToLoading: the panel hides under the stock spinner and the state
            // stays MAIN_STATE until LoadingMenu opens, which waits for kGameDataReady when pressed before it.
            if (listFound && Flag(Child(found.main, {"Spinner_mc"}), "visible")) return StepAside(kind, true);
            {
                const std::lock_guard lock(mutex);
                loadingSince.reset();
            }
            if (listFound && std::exchange(session.hidConfirm, false)) SetVisible(Child(found.main, {"ConfirmPanel_mc"}), true);
            if (!listFound) {
                if (!std::exchange(session.warned, true))
                    spdlog::warn("main menu: MainPanel_mc.List_mc.entryList not found (menu replacer?); keeping the stock menu");
                StopNative(nullptr);
                return;
            }
            GateStartRows(found);
            std::string state, returnState;
            const Page page = PageOf(ReadState(found, state, returnState));
            const Value categories = Child(found.main, {"SettingsPanel_mc", "SettingsList_mc"});
            const Value savePanel = Child(found.main, {"SaveLoadHolder_mc", "Panel_mc"});
            Value pageList = page == Page::Main               ? found.list
                             : page == Page::SaveLoad           ? Child(savePanel, {"List_mc"})
                             : page == Page::Characters         ? Child(found.main, {"CharacterSelectList_mc"})
                             : page == Page::SettingsCategories ? categories
                             : page == Page::SettingsOptions    ? Child(found.main, {"OptionsPanel_mc", "Fader_mc", "List_mc"})
                             : page == Page::Controls           ? Child(found.main, {"ControlsPanel_mc", "Fader_mc", "List_mc"})
                             : page == Page::Help               ? Child(found.main, {"HelpPanel_mc", "HelpList_mc"})
                             : page == Page::InstalledContent   ? Child(found.main, {"InstalledContentPanel_mc", "InstalledContentList_mc"})
                             : page == Page::AddOns             ? Child(found.main, {"DLCPanel_mc", "List_mc"})
                                                                : Value{};
            const bool confirming = Confirming(state);
            if (page == Page::None || !pageList.IsObject()) {
                StopNative(&found);
                return;
            }
            if (page == Page::SettingsOptions) {
                if (!std::exchange(session.hearingValues, true)) {
                    Scaleform::Ptr<EngineValueChanged> handler{new EngineValueChanged};
                    Value callback;
                    movie->CreateFunction(&callback, handler.get());
                    const std::array args{Value("SettingsOptionItem::value_change"), callback};
                    pageList.Invoke("addEventListener", nullptr, args);
                }
                AppendEngineRows(*movie, categories, pageList);
            }
            mm::List rows{.kind = kind, .selected = Int(found.list, "selectedIndex", -1)};
            mm::SettingsPage form;
            menupages::Topics topics;
            const bool topicsShown = page == Page::Help || page == Page::InstalledContent || page == Page::AddOns;
            if (topicsShown) {
                topics = TopicsPage(found, page, pageList);
            } else if (page == Page::Main) {
                for (std::uint32_t i = 0, count = found.rows.GetArraySize(); i < count; ++i) {
                    Value entry;
                    found.rows.GetElement(i, &entry);
                    const int index = Int(entry, "index", -1);
                    const bool title = kind == mm::Kind::Title;
                    rows.rows.push_back({.label = Text(entry, "text"), .disabled = Flag(entry, "disabled"),
                                         .minor = title && SmallTitleRow(index), .busy = Flag(entry, "waitingForLoad"),
                                         .image = title ? std::string(TitleImage(index)) : std::string{}});
                }
            } else if (page == Page::SettingsCategories) {
                rows = CategoryList(pageList);
                rows.categories = true;
            } else if (page == Page::SaveLoad) {
                Value entries;
                const auto count = pageList.GetMember("entryList", &entries) && entries.IsArray() ? entries.GetArraySize() : 0u;
                const bool restart = session.page != Page::SaveLoad || count != session.saveCount;
                session.saveCount = count;
                session.saveFilled = FillSaveRows(session.saveRows, session.saveFilled, count, restart, mm::Setting{.kind = mm::Setting::Kind::Info},
                                                  [&](std::size_t i) {
                                                      Value entry;
                                                      entries.GetElement(static_cast<std::uint32_t>(i), &entry);
                                                      return SaveRow(entry);
                                                  });
                form = SavePage(savePanel, pageList);
                form.tallSaves = settings::Effective()->GetString("MainMenu", "sSaveList", "extended") != "vanilla";
                form.rows = session.saveRows;
            } else if (page == Page::Characters) {
                form = CharacterPage(pageList);
            } else {
                form = page == Page::Controls ? ControlsPage(categories, pageList) : OptionsPage(categories, pageList);
            }
            std::vector<Value> hints;
            auto box = confirming ? ConfirmView(found, state, hints) : messagebox::View{};
            if (!confirming)
                if (const Value prompt = Child(found.main, {"RemapPrompt_mc"}); Flag(prompt, "visible"))
                    box.body = messagebox::CleanBody(FieldText(Child(prompt, {"textField"})));
            const bool asking = confirming || !box.body.empty();
            if (confirming && !session.confirming) confirmSelected = 0;
            session.confirming = confirming;
            if (const auto pressed = pageHintPressed.exchange({}); pressed.stock >= 0 && static_cast<std::size_t>(pressed.stock) < session.pageHintClips.size()) {
                const Value none;
                session.pageHintClips[static_cast<std::size_t>(pressed.stock)].Invoke(pressed.Method(), nullptr, &none, 1);
            }
            std::vector<hintbar::Hint> barHints;
            session.pageHintClips.clear();
            {
                session.pageHintClips = StockHints(found.main, page == Page::SaveLoad);
                std::vector<hintbar::StockHint> stock;
                const auto raw = [](const Value& clip, const char* name) {
                    Value value;
                    return clip.GetMember(name, &value) && value.IsString() ? std::string(value.GetString()) : std::string{};
                };
                for (const auto& clip : session.pageHintClips) {
                    auto [controller, secondaryController] = lockterm::stock::PadNames(clip);
                    stock.push_back({.text = raw(clip, "ButtonText"), .pcKey = Text(clip, "PCKey"), .secondaryPcKey = Text(clip, "SecondaryPCKey"),
                                     .controller = std::move(controller), .secondaryController = std::move(secondaryController),
                                     .visible = true, .disabled = Flag(clip, "ButtonDisabled"), .secondaryDisabled = Flag(clip, "SecondaryButtonDisabled")});
                }
                barHints = hintbar::Mirror(stock, [](std::string_view key) { return Translate(key); });
                const std::pair hintState{page, confirming};
                if (!barHints.empty()) {
                    session.keptHints = barHints, session.keptHintClips = session.pageHintClips, session.keptFor = hintState;
                } else if (session.keptFor == hintState) {
                    barHints = session.keptHints;
                    session.pageHintClips = session.keptHintClips;
                }
            }
            buttonbar::OwnHints(menu.menuName.c_str(), true);
            session.hints = std::move(hints);
            const bool newPage = std::exchange(session.page, page) != page;
            if (newPage) hovered = -1, session.shotWait.save.reset();
            std::optional<Action> action;
            {
                const std::lock_guard lock(mutex);
                action = newPage ? std::nullopt : std::exchange(pending, std::nullopt);
                // The release of a press that closed or changed the page never came: a held button would drag the new page's sliders.
                if (newPage) pending.reset(), stageMouse.push_back({.button = true, .down = false});
                // The stock list ignores its input while it asks; the native rows do too.
                if (asking) action.reset();
                if (newPage && page != Page::SaveLoad) shot = {}, newShot = true;
                confirmBox = std::move(box);
                pageHints = std::move(barHints);
                if (topicsShown) {
                    topicsPage = std::move(topics);
                    screen = Screen::Topics;
                } else if (page == Page::SaveLoad || page == Page::Characters || page == Page::SettingsOptions || page == Page::Controls) {
                    form.scroll = newPage ? 0 : settingsPage.scroll;
                    settingsPage = std::move(form);
                    screen = Screen::Settings;
                } else {
                    list = std::move(rows);
                    screen = Screen::List;
                }
            }
            session.list = pageList;
            session.main = found.main;
            // FusionUI's host may start only at kGameDataReady, after the first title menu has opened: the stock menu
            // stays until then.
            if (!fusionui::Available()) {
                StopNative(&found);
                return;
            }
            if (!fusionui::IsOpen(overlay) && !fusionui::Open(overlay)) {
                spdlog::warn("main menu: FusionUI unavailable; keeping the stock menu");
                session.failed = true;
                StopNative(&found);
                return;
            }
            ShowBackdrop(kind);
            if (!session.native) {
                session.native = true;
                session.advances = 0;
                session.drawsAtShow = draws;
                Value stage;
                if (!std::exchange(session.listening, true) && found.main.GetMember("stage", &stage) && stage.IsObject()) {
                    Scaleform::Ptr<StageClick> handler{new StageClick};
                    Value callback;
                    movie->CreateFunction(&callback, handler.get());
                    const std::array args{Value("mouseDown"), callback};
                    stage.Invoke("addEventListener", nullptr, args);
                    for (const bool wheel : {false, true}) {
                        Scaleform::Ptr<StageMouseInput> input{new StageMouseInput(wheel)};
                        Value inputCallback;
                        movie->CreateFunction(&inputCallback, input.get());
                        const std::array inputArgs{Value(wheel ? "mouseWheel" : "mouseUp"), inputCallback};
                        stage.Invoke("addEventListener", nullptr, inputArgs);
                    }
                }
            }
            if (++session.advances > kDrawGrace && draws == session.drawsAtShow) {
                spdlog::warn("main menu: the native menu has not drawn; showing the stock menu");
                session.failed = true;
                StopNative(&found);
                return;
            }
            // Hidden from the first advance, not the first native draw: waiting showed the stock pause menu for a frame or
            // two. This runs after the stock advance captured the frame, so the first hide captures again or that frame
            // renders the stock list. StopNative shows it again if the native menu never draws.
            HideStock(found, true);
            HideButtonBar(true);
            if (!std::exchange(session.stockHidden, true)) movie->Capture();
            if (page == Page::Help || page == Page::InstalledContent) HideTopicPlates(found.main);
            if (draws != session.drawsAtShow) SetGameCursorVisible(false);
            // MainMenu.as InitList leaves the title / pause list unselected on a keyboard / mouse platform, where the stock
            // list's A presses nothing and up does not move: until the mouse hovered a row, the pad seemed dead.
            if (!asking && Int(pageList, "selectedIndex", -1) < 0) {
                std::vector<bool> disabled;
                for (const auto& entry : Entries(pageList)) disabled.push_back(Flag(entry, "disabled"));
                if (const int first = fusionui::core::mainmenu::StepSelection(-1, 0, disabled); first >= 0)
                    pageList.SetMember("selectedIndex", Value(first));
            }
            if (const auto moves = hoverMoves.load(); moves != session.seenMoves) {
                session.seenMoves = moves;
                const int row = hovered.load();
                // Writing selectedIndex skips the stock rollover, which is what played the focus sound.
                if (!asking && row >= 0 && row != Int(pageList, "selectedIndex", -1)) {
                    pageList.SetMember("selectedIndex", Value(row));
                    PlaySound(found.main, "PlayFocusSound");
                }
            }
            if (page == Page::SaveLoad) {
                const auto fileName = SaveFileNameOf(Int(pageList, "selectedIndex", -1), Flag(savePanel, "isSaving"));
                auto& loader = session.shots;
                if (session.shotWait.Ready(fileName, std::chrono::steady_clock::now())) loader.wanted = fileName;
                if (loader.wanted) {
                    const Image* hit = loader.wanted->empty() ? nullptr : loader.Find(*loader.wanted);
                    if (loader.wanted->empty() || hit) {
                        const std::lock_guard lock(mutex);
                        shot = hit ? *hit : Image{};
                        newShot = true;
                        loader.wanted.reset();
                    } else if (!loader.future.valid()) {
                        loader.loading = *loader.wanted;
                        loader.future = std::async(std::launch::async, [file = SaveFilePath(loader.loading)] { return ReadSaveShot(file); });
                    } else if (loader.future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        auto read = loader.future.get();
                        if (!read) spdlog::warn("main menu: no screenshot read from {}", loader.loading);
                        loader.Store(loader.loading, read ? std::move(*read) : Image{});
                    }
                }
            }
            if (!action) return;
            // Through the stock list's own handlers, as its keys would: a press loads / saves (SaveLoadPanel.onListItemPress),
            // OptionsList toggles a checkbox on press and steps steppers and sliders on left / right.
            pageList.SetMember("selectedIndex", Value(action->row));
            if (page == Page::SaveLoad || page == Page::Characters || page == Page::Controls) return Press(*movie, pageList, action->row);
            if (action->fraction) return Slide(*movie, pageList, *action->fraction);
            const auto entries = Entries(pageList);
            if (action->step == 0 || static_cast<std::size_t>(action->row) >= entries.size()) return;
            if (OptionKindOf(Int(entries[static_cast<std::size_t>(action->row)], "movieType", -1)) == OptionKind::Toggle)
                pageList.Invoke("onListItemPressed");
            else
                PressKey(*movie, pageList, action->step < 0 ? 37u : 39u);  // Keyboard.LEFT / RIGHT
        }

        REL::Relocation<void (*)(RE::IMenu*, float, std::uint64_t)> advanceMain, advancePause, advanceCredits;

        Scaleform::GFx::Movie* newsHiddenIn{};
        Scaleform::GFx::Movie* logoTintedIn{};

        // The stock movie draws the news whether or not the native menu is on. Alpha, as the message comes off the network
        // after the menu opens and SetMotd then shows its clip.
        void SyncNews(RE::IMenu& menu) {
            auto* movie = menu.uiMovie.get();
            const bool hide = settings::Effective()->GetBool("MainMenu", "bHideNews", true);
            if (!movie || hide == (newsHiddenIn == movie)) return;
            Movie found;
            FindMovie(menu, found);
            Value clip;
            if (!found.main.IsObject() || !found.main.GetMember("MessageOfTheDay_mc", &clip) || !clip.IsDisplayObject()) return;
            clip.SetMember("alpha", Value(hide ? 0.0 : 1.0));
            movie->Capture();
            newsHiddenIn = hide ? movie : nullptr;
        }

        // The stock Bethesda logo stays in the movie; the engine tints it the HUD colour, so it takes the style's ink as the rows do.
        void TintLogo(RE::MainMenu& menu) {
            static ImU32 applied{};
            const ImU32 ink = logoInk;
            if (!ink || (logoTintedIn == menu.uiMovie.get() && applied == ink)) return;
            for (auto* target : menu.shaderFXObjects) {
                Value name;
                if (!target || !target->IsDisplayObject() || !target->GetMember("name", &name) || !name.IsString() ||
                    std::string_view(name.GetString()) != "BethesdaLogo_mc")
                    continue;
                target->CreateAndSetFiltersToColor(RE::NiColor{(ink & 0xFF) / 255.0F, (ink >> 8 & 0xFF) / 255.0F, (ink >> 16 & 0xFF) / 255.0F}, 1.0F);
                logoTintedIn = menu.uiMovie.get();
                applied = ink;
                return;
            }
        }

        void AdvanceMain(RE::IMenu* menu, float delta, std::uint64_t time) {
            advanceMain(menu, delta, time);
            if (!menu) return;
            SyncNews(*menu);
            if (session.native) TintLogo(static_cast<RE::MainMenu&>(*menu));
            Sync(*menu, mm::Kind::Title);
        }

        void AdvancePause(RE::IMenu* menu, float delta, std::uint64_t time) {
            advancePause(menu, delta, time);
            if (menu) Sync(*menu, mm::Kind::Pause);
        }

        void AdvanceCredits(RE::IMenu* menu, float delta, std::uint64_t time) {
            advanceCredits(menu, delta, time);
            if (menu) SyncCredits(*menu);
        }

        // LoadMovie advanced and captured the stock movie before the menu's first AdvanceMovie: hide the stock lists in a
        // new capture so that frame never renders them. Sync shows them again if the native menu does not take over.
        void HideAtLoad(RE::IMenu& menu, mm::Kind kind) {
            Movie found;
            if (!menu.uiMovie || !settings::Effective()->GetBool(kind == mm::Kind::Title ? "MainMenu" : "PauseMenu", "bEnabled", true) ||
                !FindMovie(menu, found))
                return;
            HideStock(found, true);
            menu.uiMovie->Capture();
            hiddenAtLoad = menu.uiMovie.get();
        }

        RE::BSStaticStringT<260>& CachedMusic() {
            static REL::Relocation<RE::BSStaticStringT<260>*> filename{ids::MainMenu::MusicFilename};
            return *filename;
        }

        bool SetCachedMusic(const char* path) {
            using SetString = bool (*)(RE::BSStaticStringT<260>*, const char*, std::uint64_t);
            static REL::Relocation<SetString> set{ids::MainMenu::SetStaticString260};
            return set(&CachedMusic(), path, 0);
        }

        // The settings the provider's music changed, put back when MainMenu closes. Main thread.
        struct Music {
            RE::Setting* file{};
            char* oldFile{};
            std::string value, oldCached;
            RE::Setting* volume{};
            std::uint32_t oldVolume{};
            RE::Setting* fade{};
            std::uint32_t oldFade{};
            RE::Setting* play{};
            bool oldPlay{};
        } music;

        void RestoreMusic() {
            if (music.file) {
                music.file->SetString(music.oldFile);
                SetCachedMusic(music.oldCached.c_str());
            }
            if (music.volume) music.volume->SetUInt(music.oldVolume);
            if (music.fade) music.fade->SetUInt(music.oldFade);
            if (music.play) music.play->SetBinary(music.oldPlay);
            music = {};
        }

        RE::Setting* IniSetting(const char* name, RE::Setting::SETTING_TYPE type) {
            auto* setting = RE::GetINISetting(name);
            return setting && setting->GetType() == type ? setting : nullptr;
        }

        void ApplyMusic(const pull::MenuMedia& media) {
            RestoreMusic();
            if (media.music.empty()) return;
            if (auto* file = IniSetting("sMainMenuMusic:General", RE::Setting::SETTING_TYPE::kString)) {
                music.file = file;
                music.oldFile = const_cast<char*>(file->GetString().data());
                music.oldCached = CachedMusic().data() ? CachedMusic().data() : "";
                music.value = MusicSetting(media.music);
                // MainMenu has already copied the INI by LoadMovie; the cached copy is what plays.
                if (!SetCachedMusic(music.value.c_str())) {
                    spdlog::warn("main menu: could not set the cached music file; keeping the stock theme");
                    music.file = nullptr;
                    RestoreMusic();
                    return;
                }
                file->SetString(music.value.data());
                spdlog::info("main menu: provider music {}", music.value);
            } else spdlog::warn("main menu: sMainMenuMusic unavailable; keeping the stock theme");
            if ((music.volume = IniSetting("uMainMenuMusicAttnmB:General", RE::Setting::SETTING_TYPE::kUInt))) {
                music.oldVolume = music.volume->GetUInt();
                music.volume->SetUInt(MusicAttenuation(music.oldVolume, media.musicVolume));
            }
            if (media.musicFadeMs >= 0 && (music.fade = IniSetting("uMainMenuMusicFadeTimeMS:General", RE::Setting::SETTING_TYPE::kUInt))) {
                music.oldFade = music.fade->GetUInt();
                music.fade->SetUInt(static_cast<std::uint32_t>(media.musicFadeMs));
            }
            if (media.musicVolume <= 0.0F && (music.play = IniSetting("bPlayMainMenuMusic:General", RE::Setting::SETTING_TYPE::kBinary))) {
                music.oldPlay = music.play->GetBinary();
                music.play->SetBinary(false);
            }
        }

        // The provider's video for MainMenuLoop.bk2 (an absolute path), read on Bink's thread.
        std::mutex videoMutex;
        std::string video;

        using BinkOpenFn = void* (*)(const char*, std::uint32_t);
        BinkOpenFn binkOpen{};

        bool IsMenuLoop(std::string_view path) {
            constexpr std::string_view loop = "mainmenuloop.bk2";
            return path.size() >= loop.size() &&
                   std::ranges::equal(path.substr(path.size() - loop.size()), loop, [](char a, char b) { return (a | 0x20) == b; });
        }

        void* BinkOpenHook(const char* path, std::uint32_t flags) {
            std::string replacement;
            if (path && IsMenuLoop(path)) {
                const std::lock_guard lock(videoMutex);
                replacement = video;
            }
            if (!replacement.empty()) {
                if (auto* movie = binkOpen(replacement.c_str(), flags)) return movie;
                spdlog::warn("main menu: Bink did not open {}; playing the stock video", replacement);
            }
            return binkOpen(path, flags);
        }

        // Installed at the first MainMenu load, after every plugin's load-time Bink hooks, so this one runs first and a
        // provider's own BinkOpen hook (another Bink runtime) receives the replacement path.
        void HookBink() {
            static bool tried{};
            if (std::exchange(tried, true)) return;
            auto* module = ::GetModuleHandleW(L"bink2w64.dll");
            const auto target = module ? reinterpret_cast<std::uintptr_t>(::GetProcAddress(module, "BinkOpen")) : 0;
            if (!target || !fusionframework::hooks::Install({target, reinterpret_cast<void*>(&BinkOpenHook), reinterpret_cast<void**>(&binkOpen)},
                                                           "main menu video"))
                spdlog::warn("main menu: BinkOpen unavailable; provider videos stay off");
        }

        void ApplyMedia() {
            const auto media = pull::MainMenuMedia();
            ApplyMusic(media);
            if (!media.video.empty()) HookBink();
            {
                const std::lock_guard lock(videoMutex);
                // Bink opens ANSI paths: a game folder the code page cannot hold plays the stock video.
                video = media.video.empty() ? std::string{} : fusionframework::paths::AnsiName(DataPath(media.video));
            }
            const std::lock_guard lock(mutex);
            if (media.art != titleArt) {
                titleArt = media.art;
                newTitleArt = true;
            }
            if (media.background != titleBackground || media.logo != titleLogo) {
                titleBackground = media.background;
                titleLogo = media.logo;
                titleShade = media.shadeRows;
                newTitleImages = true;
            }
        }

        // BSScaleformManager::LoadMovie: OG ends at the background alpha, AE adds the 16:9 clamp flag; forwarded untouched.
        using LoadMovieFn = bool (*)(RE::BSScaleformManager*, RE::IMenu&, Scaleform::Ptr<Scaleform::GFx::Movie>&, const char*, const char*,
                                     RE::BSScaleformManager::ScaleModeType, float, bool);
        LoadMovieFn loadMovie{};

        bool LoadMovieHook(RE::BSScaleformManager* manager, RE::IMenu& menu, Scaleform::Ptr<Scaleform::GFx::Movie>& movie, const char* name,
                           const char* objectPath, RE::BSScaleformManager::ScaleModeType scaleMode, float backgroundAlpha, bool clampTo16x9) {
            const bool loaded = loadMovie(manager, menu, movie, name, objectPath, scaleMode, backgroundAlpha, clampTo16x9);
            if (loaded && name && std::strcmp(name, "MainMenu") == 0) {
                ApplyMedia();
                newsHiddenIn = nullptr;
                logoTintedIn = nullptr;
                SyncNews(menu);
                HideAtLoad(menu, mm::Kind::Title);
            }
            if (loaded && name && std::strcmp(name, "PauseMenu") == 0) HideAtLoad(menu, mm::Kind::Pause);
            if (loaded && name && std::strcmp(name, "LoadingMenu") == 0) loading::MovieLoaded(menu);
            return loaded;
        }

        RE::BSEventNotifyControl Closed::ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) {
            if (event.menuName == RE::Console::MENU_NAME) consoleOpen = event.opening;
            if (event.opening) return RE::BSEventNotifyControl::kContinue;
            // The load is in, or backed out to the title, whose next advance shows the menu again: the title's images never
            // draw over the world.
            if (event.menuName == RE::LoadingMenu::MENU_NAME) {
                {
                    const std::lock_guard lock(mutex);
                    if (titleMenu) screen = Screen::None;
                }
                fusionui::Close(backdrop);
                return RE::BSEventNotifyControl::kContinue;
            }
            if (event.menuName == "CreditsMenu") {
                creditsRead = {};
                const std::lock_guard lock(mutex);
                creditsPage = {};
                if (screen == Screen::Credits) screen = Screen::None;
                return RE::BSEventNotifyControl::kContinue;
            }
            if (event.menuName != "MainMenu" && event.menuName != "PauseMenu") return RE::BSEventNotifyControl::kContinue;
            if (event.menuName == "MainMenu") {
                RestoreMusic();
                const std::lock_guard lock(videoMutex);
                video.clear();
            }
            if (session.native) SetGameCursorVisible(true), HideButtonBar(false);
            session = {};
            hovered = -1;
            {
                const std::lock_guard lock(mutex);
                screen = Screen::None;
            }
            fusionui::Close(overlay);
            fusionui::Close(backdrop);
            return RE::BSEventNotifyControl::kContinue;
        }
    }

    void InstallEarly() {
        // Overlays draw in registration order: the backdrop under the rows, and under the load screen (kGameDataReady).
        fusionui::Register(backdrop, {.name = "FusionHUDTitleBackdrop", .modal = false, .pausesGame = false, .drawsDuringLoad = true,
                                      .opensAtTitle = true});
        fusionui::Register(overlay, {.name = "FusionHUDMainMenu", .modal = false, .pausesGame = false, .opensAtTitle = true,
                                     .showsOverPauseMenu = true});
        REL::Relocation<std::uintptr_t> main{RE::VTABLE::MainMenu[0]};
        ArmAndWrite(main, 0x04, advanceMain, AdvanceMain);
        if (!fusionframework::hooks::Install({RE::ID::BSScaleformManager::LoadMovie, reinterpret_cast<void*>(&LoadMovieHook),
                                              reinterpret_cast<void**>(&loadMovie)},
                                             "main menu media"))
            spdlog::warn("main menu: LoadMovie unavailable; provider music, video and art stay off");
    }

    void Install() {
        dataReady = true;
        REL::Relocation<std::uintptr_t> pause{RE::VTABLE::PauseMenu[0]};
        ArmAndWrite(pause, 0x04, advancePause, AdvancePause);
        REL::Relocation<std::uintptr_t> creditsMenu{RE::VTABLE::CreditsMenu[0]};
        ArmAndWrite(creditsMenu, 0x04, advanceCredits, AdvanceCredits);
        spdlog::info("main menu: title and pause menus hooked ([MainMenu] / [PauseMenu] bEnabled)");
    }
}
