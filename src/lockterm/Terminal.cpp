#include "pch.h"
#include "lockterm/LockTerm.h"
#include "GameIDs.h"
#include "client/ClientRuntime.h"
#include "fnvui/FnvUi.h"
#include "lockterm/Stock.h"
#include "lockterm/core/TerminalColor.h"
#include "styles/common/Terminal.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Keybinds.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "inspect/GameCursor.h"

#include <RE/B/BSScaleformExternalTexture.h>
#include <RE/I/Interface3D.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <mutex>

namespace fusionhud::lockterm {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        using Microsoft::WRL::ComPtr;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "TerminalMenu";
        constexpr std::string_view kButtons = "TerminalMenuButtons";
        // TerminalMenu.swf's stage; the monitor texture covers it at twice its units.
        constexpr double kStageW = 826, kStageH = 700;
        constexpr UINT kTextureScale = 2;
        constexpr auto kTextureName = "FusionHUD_Terminal";
        constexpr auto kLoaderName = "FusionHUD_TerminalScreen";

        REL::Relocation<Advance> g_advance;
        std::mutex g_mutex;
        terminal::View g_view;
        std::atomic<std::uint64_t> g_session{};

        std::atomic<bool> g_active{}, g_overUp{};  // our terminal runs; our screen over the menu is open

        // AdvanceMovie's thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        bool g_monitor{};  // [Terminals] sDisplay, read as the terminal opens
        bool g_plain{};    // on the monitor with [Terminals] bScreenEffect off
        bool g_effectOff{};  // the terminal renderer's post effect is ours to put back
        bool g_hidden{};
        double g_alpha = 1.0, g_buttonsAlpha = 1.0;
        Opener g_opener, g_cursorOpener;
        float g_charWidth{}, g_lineHeight{};  // the last cell measured, for a replaced movie whose fields hold no text yet

        bool Enabled() { return settings::Effective()->GetBool("Terminals", "bEnabled", true); }
        bool OnMonitor(bool openedInstantly) {
            return DrawsOnMonitor(settings::Effective()->GetString("Terminals", "sDisplay", "monitor"), openedInstantly);
        }
        bool ScreenEffect() { return settings::Effective()->GetBool("Terminals", "bScreenEffect", true); }
        // A Pip-Boy terminal draws through the Pip-Boy's screen, whose color is laid over it whatever the setting says.
        bool Plain(const RE::IMenu& menu) { return g_plain && menu.customRendererName == kMenu; }
        bool Instant() { return settings::Effective()->GetBool("Terminals", "bInstant", false); }

        using FurnitureActivate = bool (*)(RE::TESBoundObject*, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::TESBoundObject*, std::int32_t);
        FurnitureActivate g_furnitureActivate{};
        std::atomic<bool> g_openedInstantly{};

        // In place of TESFurniture::Activate (walk-up, sit package, furniture camera). The menu's close only exits the
        // furniture the player occupies, so a player who never sat is left standing where they were.
        bool EnterTerminal(RE::TESBoundObject* terminal, RE::TESObjectREFR* ref, RE::TESObjectREFR* activator, RE::TESBoundObject* object,
                           std::int32_t count) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!ref || !player || !OpensInstantly(Enabled(), Instant(), activator == player))
                return g_furnitureActivate(terminal, ref, activator, object, count);
            // TESFurniture::Activate's own companion cue, on top of the terminal one BGSTerminal::Activate already sent.
            if (auto* process = player->currentProcess)
                process->ProcessGreet(player, RE::DIALOGUE_TYPE::kMiscellaneous, RE::DIALOGUE_SUBTYPE::kMisc_Player_Activate_Furniture, ref,
                                      nullptr, false, false, false, false);
            g_openedInstantly = true;
            // A member taking (this, ref); CommonLib's static one-argument Show would pass the ref as `this`.
            static REL::Relocation<void (*)(RE::TESBoundObject*, RE::TESObjectREFR*)> show{RE::ID::BGSTerminal::Show};
            show(terminal, ref);
            spdlog::info("terminal: {:08X} opened where the player stands ([Terminals] bInstant)", ref->GetFormID());
            return true;
        }

        void InstallInstant() {
            static REL::Trampoline trampoline{"FusionHUD_InstantTerminal"};
            const auto site = REL::Relocation<std::uintptr_t>{RE::ID::BGSTerminal::Activate}.address() + (REX::FModule::IsRuntimeOG() ? 0x3F2 : 0x4BC);
            const auto expected = REL::Relocation<std::uintptr_t>{ids::Terminal::FurnitureActivate}.address();
            if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8 || site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1) != expected) {
                spdlog::error("terminal: BGSTerminal::Activate differs from the verified runtimes; [Terminals] bInstant does nothing");
                return;
            }
            g_furnitureActivate = reinterpret_cast<FurnitureActivate>(expected);
            trampoline.create(16);
            trampoline.write_call<5>(site, &EnterTerminal);
        }

        // A world terminal's renderer is named after the menu and kept from one terminal to the next (InitMenu gives it
        // PE_PIPBOY once, when it makes it): its scanlines, flicker and Pip-Boy tint. A Pip-Boy terminal draws through
        // the Pip-Boy's renderer, which stays alone.
        void SetScreenEffect(bool on) {
            if (on != g_effectOff) return;
            auto* renderer = RE::Interface3D::Renderer::GetByName(RE::BSFixedString(kMenu));
            if (!renderer) return;
            using PostEffect = RE::Interface3D::PostEffect;
            renderer->Offscreen_SetPostEffect(on ? PostEffect::kPipboy : PostEffect::kNone);
            g_effectOff = !on;
        }

        // Holotape programs and image pages stay the stock movie's. A converted FNV mod's own terminal tiles draw over the
        // stock movie, whose keys reach the mod's key handlers.
        bool StockPage(Mode mode) {
            return fnvui::TerminalShown() || mode == Mode::Holotape || mode == Mode::Image || menurefs::IsOpen<RE::TerminalHolotapeMenu>();
        }

        bool StepAside(Mode mode) {
            return StockPage(mode) || menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        bool Animating(Value menuObj) {
            Value result;
            return menuObj.Invoke("IsTextAnimating", &result) && result.IsBoolean() && result.GetBoolean();
        }

        // ShowHackingHighlight placed the highlight's text field 2 units up and left of the character it starts on, in
        // DisplayText_tf's own coordinates (SetDisplayMode moves the field onto the highlight clips' origin).
        terminal::Highlight ReadHighlight(const Value& menuObj, Value display, const char* clip) {
            terminal::Highlight highlight;
            const auto holder = stock::Member(menuObj, clip);
            if (!holder.IsDisplayObject() || !stock::Flag(holder, "visible")) return highlight;
            const auto field = stock::Member(holder, "HackingHighlightText_tf");
            highlight.text = stock::String(field, "text");
            const Value point[]{Value(stock::Number(field, "x") + 4), Value(stock::Number(field, "y") + 6)};
            Value index;
            if (display.IsDisplayObject() && display.Invoke("getCharIndexAtPoint", &index, point, 2) && index.IsNumber())
                highlight.index = static_cast<int>(index.GetNumber());
            else if (index.IsInt())
                highlight.index = index.GetInt();
            return highlight;
        }

        struct Place {
            double x{}, y{}, sx = 1, sy = 1;

            static Place Of(const Value& clip) {
                return {stock::Number(clip, "x"), stock::Number(clip, "y"), stock::Number(clip, "scaleX", 1), stock::Number(clip, "scaleY", 1)};
            }
            Place Then(const Place& child) const { return {x + child.x * sx, y + child.y * sy, sx * child.sx, sy * child.sy}; }
            terminal::Spot Spot() const { return {static_cast<float>(x), static_cast<float>(y)}; }
        };

        terminal::Spot SpotOf(const Place& base, const Value& owner, const char* name) {
            return base.Then(Place::Of(stock::Member(owner, name))).Spot();
        }

        // The advance of a character cell in a field, in the field's own units; 0 while it holds nothing to measure.
        float CellWidth(const Value& menuObj, const char* name) {
            auto field = stock::Member(menuObj, name);
            if (!field.IsDisplayObject()) return 0;
            const auto probe = FindCellProbe(stock::String(field, "text"));
            const Value character{probe.index};
            Value bounds;
            if (probe.index < 0 || !field.Invoke("getCharBoundaries", &bounds, &character, 1)) return 0;
            return static_cast<float>(stock::Number(bounds, "width") / probe.cells);
        }

        // Every stock piece's place on the movie's stage (TerminalBase_mc sits on the main timeline).
        terminal::Geometry ReadGeometry(const Value& menuObj) {
            terminal::Geometry g;
            const auto base = Place::Of(menuObj);
            g.header = SpotOf(base, menuObj, "HeaderText_tf");
            g.welcome = SpotOf(base, menuObj, "WelcomeText_tf");
            g.display = SpotOf(base, menuObj, "DisplayText_tf");
            g.prompt = SpotOf(base, menuObj, "ResponsePrompt_tf");
            g.response = SpotOf(base, menuObj, "ResponseText_tf");
            g.log = SpotOf(base, menuObj, "ResponseLog_tf");
            g.attempts = SpotOf(base, menuObj, "HackingAttempts_tf");

            auto display = stock::Member(menuObj, "DisplayText_tf");
            const Value first{0};
            Value metrics;
            // A menu page can leave DisplayText_tf blank. The prompt has the same face and size, and always its ">".
            for (const auto* name : {"DisplayText_tf", "ResponsePrompt_tf"})
                if (const float width = CellWidth(menuObj, name); width > 0) {
                    g_charWidth = width * static_cast<float>(base.sx);
                    break;
                }
            if (display.IsDisplayObject() && display.Invoke("getLineMetrics", &metrics, &first, 1) && stock::Number(metrics, "height") > 0)
                g_lineHeight = static_cast<float>((stock::Number(metrics, "height") + stock::Number(metrics, "leading")) * base.sy);
            g.charWidth = g_charWidth;
            g.lineHeight = g_lineHeight;

            const auto cursor = stock::Member(menuObj, "BlinkingCursor_mc");
            g.cursor = base.Then(Place::Of(cursor)).Spot();
            g.cursorWidth = static_cast<float>(stock::Number(cursor, "width") * base.sx);
            g.cursorHeight = static_cast<float>(stock::Number(cursor, "height") * base.sy);
            g.cursorShown = stock::Flag(cursor, "visible", true);

            constexpr std::array guesses{"HackingGuess1_mc", "HackingGuess2_mc", "HackingGuess3_mc", "HackingGuess4_mc", "HackingGuess5_mc"};
            for (std::size_t i = 0; i < guesses.size(); ++i) {
                const auto clip = stock::Member(menuObj, guesses[i]);
                g.guesses[i] = base.Then(Place::Of(clip)).Spot();
                g.guessWidth = static_cast<float>(stock::Number(clip, "width") * base.sx);
                g.guessHeight = static_cast<float>(stock::Number(clip, "height") * base.sy);
            }

            auto list = stock::Member(menuObj, "MenuItemList_mc");
            if (!list.IsDisplayObject() || !stock::Flag(list, "visible")) return g;
            const auto listPlace = base.Then(Place::Of(list));
            for (std::size_t i = 0; i < 2; ++i) {
                const auto arrow = stock::Member(list, i == 0 ? "ScrollUp" : "ScrollDown");
                const auto at = listPlace.Then(Place::Of(arrow));
                g.scroll[i] = {static_cast<float>(at.x + stock::Number(arrow, "width") * listPlace.sx / 2), static_cast<float>(at.y)};
                g.scrollShown[i] = arrow.IsDisplayObject() && stock::Flag(arrow, "visible");
            }
            // BSScrollingList's EntryHolder_mc is protected and unnamed, so its clips come through GetClipByIndex; the holder
            // is never moved, so they sit in the list's own units. Each holds the entry index it shows.
            for (std::uint32_t i = 0; i < 64; ++i) {
                Value clip;
                const Value clipIndex{i};
                if (!list.Invoke("GetClipByIndex", &clip, &clipIndex, 1) || !clip.IsDisplayObject()) break;
                // An unused clip holds int.MAX_VALUE.
                const auto index = stock::Number(clip, "itemIndex", -1);
                if (!stock::Flag(clip, "visible") || index < 0 || index >= std::numeric_limits<int>::max()) continue;
                const auto at = listPlace.Then(Place::Of(clip));
                const auto borderClip = stock::Member(clip, "border");
                const auto border = at.Then(Place::Of(borderClip));
                auto field = stock::Member(clip, "textField");
                const auto text = at.Then(Place::Of(field));
                Value format;
                if (field.IsDisplayObject() && field.Invoke("getTextFormat", &format))
                    g.rowSpacing = static_cast<float>(stock::Number(format, "letterSpacing") * at.sx);
                g.rows.push_back({static_cast<float>(border.y), static_cast<float>(text.y), static_cast<int>(index)});
                g.rowHeight = static_cast<float>(stock::Number(clip, "height") * listPlace.sy);
                g.rowX = static_cast<float>(border.x);
                g.rowWidth = static_cast<float>(stock::Number(borderClip, "width") * at.sx);
                g.rowTextX = static_cast<float>(text.x);
            }
            std::ranges::sort(g.rows, {}, &terminal::Row::y);
            return g;
        }

        terminal::View Read(RE::TerminalMenu& menu) {
            const auto& menuObj = menu.menuObj;
            terminal::View view;
            view.session = g_session.load();
            view.mode = static_cast<Mode>(menu.mode.underlying());
            view.header = stock::FieldText(menuObj, "HeaderText_tf");
            view.welcome = stock::FieldText(menuObj, "WelcomeText_tf");
            const auto display = stock::Member(menuObj, "DisplayText_tf");
            view.display = stock::FieldText(menuObj, "DisplayText_tf");
            view.prompt = stock::Flag(stock::Member(menuObj, "ResponsePrompt_tf"), "visible");
            view.response = stock::FieldText(menuObj, "ResponseText_tf");
            for (auto& line : SplitLines(stock::FieldText(menuObj, "ResponseLog_tf")))
                if (!Trim(line).empty()) view.log.push_back(std::move(line));
            view.attempts = stock::Flag(stock::Member(menuObj, "HackingAttempts_tf"), "visible");
            view.attemptsText = stock::FieldText(menuObj, "HackingAttempts_tf");
            for (const auto* clip : {"HackingGuess1_mc", "HackingGuess2_mc", "HackingGuess3_mc", "HackingGuess4_mc", "HackingGuess5_mc"})
                view.guesses += stock::Flag(stock::Member(menuObj, clip), "visible") ? 1 : 0;
            if (view.mode == Mode::Hack) {
                view.highlights[0] = ReadHighlight(menuObj, display, "HackingHighlight1_mc");
                view.highlights[1] = ReadHighlight(menuObj, display, "HackingHighlight2_mc");
            }

            const auto list = stock::Member(menuObj, "MenuItemList_mc");
            if (list.IsDisplayObject() && stock::Flag(list, "visible")) {
                const auto entries = stock::Member(list, "entryList");
                for (std::uint32_t i = 0; entries.IsArray() && i < entries.GetArraySize(); ++i) {
                    Value entry;
                    if (!entries.GetElement(i, &entry) || !entry.IsObject()) continue;
                    Value finished;
                    const bool done = entry.GetMember("isFinished", &finished) && finished.IsBoolean() && finished.GetBoolean();
                    view.entries.push_back({stock::String(entry, "text"), done});
                }
                view.selected = static_cast<int>(stock::Number(list, "selectedIndex", -1));
                view.listReady = !stock::Flag(list, "disableInput", true);
            }
            view.animating = Animating(menuObj);

            // TerminalButtons: Exit (Back once a sub-menu is open) and the holotape button, in that order.
            auto hints = stock::ButtonBarHints();
            if (hints.empty())
                if (const auto buttons = menurefs::Get(RE::BSFixedString(kButtons)); buttons && buttons->menuObj.IsObject())
                    hints = stock::Hints(stock::Member(buttons->menuObj, "ButtonHintBar_mc"));
            if (!hints.empty() && !hints[0].label.empty()) {
                view.backLabel = stock::Shown(hints[0]);
                if (!hints[0].key.empty()) view.backKey = hints[0].key;
            }
            if (hints.size() > 1) {
                view.holotape = hints[1].visible && !hints[1].label.empty();
                view.holotapeEnabled = hints[1].enabled;
                view.holotapeLabel = stock::Shown(hints[1]);
            }
            if (g_monitor) view.geometry = ReadGeometry(menuObj);
            view.screenEffect = !Plain(menu);
            view.color = OwnColor(*settings::Effective());
            return view;
        }

        // The UI thread, as the stock movie's own button handlers would have run.
        void Run(const terminal::Outcome& outcome, std::uint64_t session) {
            if (session != g_session.load()) return;
            const auto menu = menurefs::Get<RE::TerminalMenu>();
            if (!menu || !menu->menuObj.IsObject()) return;
            auto& menuObj = menu->menuObj;
            auto code = stock::Member(menuObj, "BGSCodeObj");
            if (!code.IsObject()) return;
            const auto mode = static_cast<Mode>(menu->mode.underlying());
            if (outcome.select >= 0) {
                auto list = stock::Member(menuObj, "MenuItemList_mc");
                if (list.IsDisplayObject()) list.SetMember("selectedIndex", Value(outcome.select));
            }
            if (outcome.hoverIndex >= 0 && mode == Mode::Hack) {
                const Value args[]{Value(static_cast<std::uint32_t>(outcome.hoverIndex)), Value(static_cast<std::uint32_t>(std::max(outcome.hoverLine, 0)))};
                code.Invoke("SelectHackingWord", nullptr, args, 2);
            }
            if (outcome.accept) {
                if (Animating(menuObj)) {
                    menuObj.Invoke("FinishAnimatingText");
                } else if (mode == Mode::List) {
                    // The stock list's ITEM_PRESS: the menu reads the list's selectedIndex.
                    auto list = stock::Member(menuObj, "MenuItemList_mc");
                    if (!stock::Flag(list, "disableInput", true) && stock::Number(list, "selectedIndex", -1) >= 0) code.Invoke("OnMenuItemSelect");
                } else if (mode != Mode::WaitingForPapyrus) {
                    // Hacking picks, login, pages and images all answer the menu's own Accept release.
                    menu->OnButtonEventRelease(RE::BSFixedString("Accept"));
                }
            }
            if (outcome.holotape) code.Invoke("HolotapeActivate");
            if (outcome.back) {
                // TerminalMenu::HandleEvent arms Cancel on its press; the release then backs out a level or closes.
                menu->cancelPressRegistered = true;
                menu->OnButtonEventRelease(RE::BSFixedString("Cancel"));
            }
        }

        class Screen final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                terminal::View view;
                {
                    std::lock_guard lock(g_mutex);
                    view = g_view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-terminal", 0.0F, fusionui::fo4::kFo76Stage);
                const auto outcome = terminal::Draw(view, state_);
                fusionui::fo4::EndMenu();
                if (outcome.select < 0 && outcome.hoverIndex < 0 && !outcome.accept && !outcome.back && !outcome.holotape) return;
                if (const auto* tasks = F4SE::GetTaskInterface())
                    tasks->AddUITask([outcome, session = view.session] { Run(outcome, session); });
            }

        private:
            terminal::State state_;
        };
        Screen g_screen;

        // The monitor screen's own context, the movie's stage over the whole surface texture.
        class MonitorView final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext&) override {
                terminal::View view;
                {
                    std::lock_guard lock(g_mutex);
                    view = g_view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-terminal-monitor", 0.0F, {static_cast<float>(kStageW), static_cast<float>(kStageH)});
                terminal::DrawMonitor(view);
                fusionui::fo4::EndMenu();
            }
        };

        // On the monitor the game's arrow stays in the HUD colour; this covers it with FusionUI's in the ink or the own color.
        class CursorOverlay final : public Client {
        public:
            void Draw(const fusionui::FrameContext& frame) override {
                std::optional<std::uint32_t> color;
                {
                    std::lock_guard lock(g_mutex);
                    color = g_view.color;
                }
                inspect::cursor::Draw(frame, color ? IM_COL32(*color >> 16 & 0xFF, *color >> 8 & 0xFF, *color & 0xFF, 255) : 0);
            }
        };
        CursorOverlay g_cursor;

        // Draws MonitorView into the texture the movie shows as img://FusionHUD_Terminal, as FusionMap fills the Pip-Boy's
        // world map. A non-modal client: the stock menu keeps the input.
        class Surface final : public fusionui::Client {
        public:
            static Surface& Get() {
                // The engine's image loader keeps the texture to process shutdown.
                static auto* surface = new Surface;
                return *surface;
            }

            // Game thread: the texture and its img:// name, made on the first terminal and kept for the session.
            bool Prepare() {
                std::lock_guard lock(mutex_);
                if (texture_ || tried_) return texture_ != nullptr;
                tried_ = true;
                auto* data = RE::BSGraphics::GetRendererData();
                if (!data) return false;
                auto* renderer = reinterpret_cast<RE::BSGraphics::Renderer*>(reinterpret_cast<std::byte*>(data) - offsetof(RE::BSGraphics::Renderer, data));
                using CreateNi = RE::NiTexture* (*)(const RE::BSFixedString&, bool, bool);
                using CreateNative = RE::BSGraphics::Texture* (*)(RE::BSGraphics::Renderer*, UINT, UINT);
                static REL::Relocation<CreateNi> createNi{ids::Renderer::NiTextureCreateEmpty};
                static REL::Relocation<CreateNative> createNative{ids::Renderer::CreateEmptyTexture};
                static REL::Relocation<bool (*)(RE::BSScaleformExternalTexture*, RE::NiTexture*)> setTexture{ids::PipboyMenu::SetExternalTexture};
                RE::NiPointer<RE::NiTexture> texture{createNi(RE::BSFixedString(kTextureName), false, false)};
                if (!texture) return false;
                texture->rendererTexture = createNative(renderer, static_cast<UINT>(kStageW) * kTextureScale, static_cast<UINT>(kStageH) * kTextureScale);
                // BSGraphics::Texture starts with its SRV (FusionMap docs/PIPBOY_MAP.md).
                auto* srv = texture->rendererTexture ? *reinterpret_cast<ID3D11ShaderResourceView**>(texture->rendererTexture) : nullptr;
                ComPtr<ID3D11Resource> resource;
                if (srv) srv->GetResource(&resource);
                if (!resource || FAILED(resource.As(&destination_)) || !setTexture(&holder_, texture.get())) {
                    spdlog::warn("terminal: no monitor texture; using the full-screen terminal");
                    destination_.Reset();
                    return false;
                }
                texture_ = std::move(texture);
                spdlog::info("terminal: monitor texture img://{} ready", kTextureName);
                return true;
            }

            void Draw(const fusionui::FrameContext& frame) override {
                std::lock_guard lock(mutex_);
                if (!destination_) return;
                D3D11_TEXTURE2D_DESC desc{};
                destination_->GetDesc(&desc);
                if (!target_) {
                    auto targetDesc = desc;
                    targetDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                    if (FAILED(frame.d3d->CreateTexture2D(&targetDesc, nullptr, &target_)) ||
                        FAILED(frame.d3d->CreateRenderTargetView(target_.Get(), nullptr, &targetView_))) {
                        spdlog::error("terminal: cannot create the monitor render target");
                        target_.Reset();
                        targetView_.Reset();
                        destination_.Reset();
                        return;
                    }
                }
                ID3D11RenderTargetView* previous[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
                ComPtr<ID3D11DepthStencilView> depth;
                frame.context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, previous, &depth);
                auto* view = targetView_.Get();
                frame.context->OMSetRenderTargets(1, &view, nullptr);
                constexpr float clear[]{0, 0, 0, 1};
                frame.context->ClearRenderTargetView(view, clear);
                FUSIONUI_Frame output{};
                output.size = sizeof(output);
                output.displayWidth = static_cast<float>(desc.Width);
                output.displayHeight = static_cast<float>(desc.Height);
                output.deltaSeconds = frame.deltaSeconds;
                output.cursorX = output.cursorY = -1.0F;
                output.activeDevice = static_cast<std::uint32_t>(frame.device);
                const auto hud = ImGui::ColorConvertU32ToFloat4(fusionui::common::HudColor());
                output.hudColor = ImGui::ColorConvertFloat4ToU32({hud.z, hud.y, hud.x, 1.0F});  // 0xAARRGGBB
                output.device = frame.d3d;
                output.context = frame.context;
                runtime_.Render(output);
                frame.context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, previous, depth.Get());
                for (auto* previousView : previous)
                    if (previousView) previousView->Release();
                frame.context->CopyResource(destination_.Get(), target_.Get());
            }

            void OnDeviceLost() override {
                std::lock_guard lock(mutex_);
                runtime_.DeviceLost();
                targetView_.Reset();
                target_.Reset();
            }

        private:
            Surface() = default;

            MonitorView view_;
            fusionui::client::ClientRuntime runtime_{view_, "FusionHUDTerminalMonitor", false, false};
            std::mutex mutex_;
            RE::BSScaleformExternalTexture holder_{};
            RE::NiPointer<RE::NiTexture> texture_;
            ComPtr<ID3D11Texture2D> destination_, target_;
            ComPtr<ID3D11RenderTargetView> targetView_;
            bool tried_{};
        };

        // The surface as an img:// Loader over the movie's whole stage, above the stock pieces; the mouse passes through to
        // them, so the stock list and hacking board keep their own hit tests. False while the movie can't take it yet.
        bool ShowOnMonitor(RE::IMenu& menu, bool shown) {
            if (!menu.uiMovie) return false;
            Value root;
            if (!menu.uiMovie->GetVariable(&root, "root") || !root.IsDisplayObject()) return false;
            Value loader;
            const Value name{kLoaderName};
            if (!root.Invoke("getChildByName", &loader, &name, 1) || !loader.IsDisplayObject()) {
                if (!shown) return true;
                menu.uiMovie->CreateObject(&loader, "flash.display.Loader");
                if (!loader.IsDisplayObject()) return false;
                loader.SetMember("name", name);
                loader.SetMember("mouseEnabled", Value(false));
                loader.SetMember("mouseChildren", Value(false));
                const std::string url = std::string("img://") + kTextureName;
                const Value address{url.c_str()};
                Value request;
                menu.uiMovie->CreateObject(&request, "flash.net.URLRequest", &address, 1);
                if (!loader.Invoke("load", nullptr, &request, 1) || !root.Invoke("addChild", nullptr, &loader, 1)) return false;
            }
            if (stock::Flag(loader, "visible", true) != shown) loader.SetMember("visible", Value(shown));
            // The bitmap arrives a frame or two later at the texture's own size.
            const auto content = stock::Member(loader, "content");
            if (const auto width = stock::Number(content, "width"); content.IsDisplayObject() && width > 0 && stock::Number(loader, "scaleX", 1) == 1) {
                loader.SetMember("scaleX", Value(kStageW / width));
                loader.SetMember("scaleY", Value(kStageH / stock::Number(content, "height", kStageH)));
            }
            return true;
        }

        void SetStockShown(RE::IMenu& menu, bool shown) {
            if (shown != g_hidden) return;
            const auto buttons = menurefs::Get(RE::BSFixedString(kButtons));
            if (!shown) {
                g_alpha = stock::Number(menu.menuObj, "alpha", 1.0);
                g_buttonsAlpha = buttons && buttons->menuObj.IsObject() ? stock::Number(buttons->menuObj, "alpha", 1.0) : 1.0;
            }
            // The movie keeps running (its typing timer, the hacking board) at alpha 0; the mouse leaves it alone.
            menu.menuObj.SetMember("alpha", Value(shown ? g_alpha : 0.0));
            menu.menuObj.SetMember("mouseChildren", Value(shown));
            if (buttons && buttons->menuObj.IsObject()) buttons->menuObj.SetMember("alpha", Value(shown ? g_buttonsAlpha : 0.0));
            buttonbar::OwnHints(kMenu, !shown);
            g_hidden = !shown;
        }

        void CloseMonitor() {
            fusionui::Close(Surface::Get());
            fusionui::Close(g_cursor);
            inspect::cursor::Cover(inspect::cursor::kTerminal, false);
            SetScreenEffect(true);
            g_opener = {};
            g_cursorOpener = {};
        }

        void Reset() {
            fusionui::Close(g_screen);
            CloseMonitor();
            if (g_menu && g_hidden && g_menu->menuObj.IsObject()) SetStockShown(*g_menu, true);
            else buttonbar::OwnHints(kMenu, false);
            g_hidden = false;
            g_menu = nullptr;
            g_skip = false;
            g_monitor = false;
            g_plain = false;
            g_active = g_overUp = false;
        }

        // On the monitor the stock menu stays up with its own hints and input; only its stage is drawn over.
        void RefreshMonitor(RE::TerminalMenu& menu, Mode mode) {
            const bool shown = mode != Mode::Init && !StockPage(mode);
            if (!ShowOnMonitor(menu, shown) || !shown) return CloseMonitor();
            if (g_opener.Step(Surface::Get()) == Opener::State::Failed) {
                spdlog::warn("terminal: FusionUI could not draw the monitor screen; using the stock terminal");
                ShowOnMonitor(menu, false);
                CloseMonitor();
                g_skip = true;
                return;
            }
            // The stock pages (holotape programs, images) keep the effect: they are the movie's own text.
            SetScreenEffect(!Plain(menu));
            // The game's arrow goes only once ours is up; the CursorMenu re-shows it, so the hide is re-applied every frame.
            inspect::cursor::Cover(inspect::cursor::kTerminal, g_cursorOpener.Step(g_cursor) == Opener::State::Open);
        }

        void Refresh(RE::TerminalMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject();
                const bool instant = g_openedInstantly.exchange(false);
                g_monitor = !g_skip && OnMonitor(instant) && Surface::Get().Prepare();
                g_plain = g_monitor && !ScreenEffect();
                ++g_session;
                if (!g_skip) spdlog::info("terminal: native screen {} {}", g_monitor ? "on the monitor of" : "over", kMenu);
            }
            g_active = !g_skip;
            g_overUp = false;
            if (g_skip) return;
            auto view = Read(menu);
            const auto mode = view.mode;
            {
                std::lock_guard lock(g_mutex);
                g_view = std::move(view);
            }
            if (g_monitor) return RefreshMonitor(menu, mode);
            if (StepAside(mode)) {
                fusionui::Close(g_screen);
                g_opener = {};
                SetStockShown(menu, true);
                return;
            }
            SetStockShown(menu, false);
            // RegisterTerminalElements has not picked the first mode yet.
            if (mode == Mode::Init) return;
            const auto opened = g_opener.Step(g_screen);
            g_overUp = opened == Opener::State::Open;
            if (opened == Opener::State::Failed) {
                spdlog::warn("terminal: FusionUI could not open the screen; using the stock terminal");
                fusionui::Close(g_screen);
                SetStockShown(menu, true);
                g_skip = true;
                g_active = false;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) {
                    fusionui::Close(g_screen);
                    fusionui::Close(g_cursor);
                    inspect::cursor::Cover(inspect::cursor::kTerminal, false);
                    g_opener = {};
                    g_cursorOpener = {};
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void (*g_button)(RE::BSInputEventUser*, const RE::ButtonEvent*){};

        // TerminalMenu::OnButtonEventRelease plays the holotape on XButton; the Keybindings key replaces it. Our screen over
        // the menu reads that key itself, the monitor and the stock pages read it here.
        void ButtonTerminal(RE::BSInputEventUser* user, const RE::ButtonEvent* event) {
            if (g_active && event) {
                if (const auto menu = menurefs::Get<RE::TerminalMenu>(); menu && !g_overUp && keybinds::Pressed(*event, "terminalHolotapeKey"))
                    menu->OnButtonEventRelease(RE::BSFixedString("XButton"));
                if (event->QUserEvent() == "XButton") return;
            }
            g_button(user, event);
        }

        void AdvanceTerminal(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*static_cast<RE::TerminalMenu*>(menu));
        }
    }

    void InstallTerminal() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_screen, {.name = "FusionHUDTerminal", .modal = true, .pausesGame = false});
        fusionui::Register(Surface::Get(), {.name = "FusionHUDTerminalMonitor", .modal = false, .padPointer = false, .scaleWithResolution = false});
        fusionui::Register(g_cursor, {.name = "FusionHUDTerminalCursor", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::TerminalMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceTerminal);
        ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::TerminalMenu[1]}, 0x08, g_button, ButtonTerminal);
        InstallInstant();
        spdlog::info("terminal: hooked to TerminalMenu ([Terminals] bEnabled)");
    }
}
