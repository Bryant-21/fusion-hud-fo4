#include "pch.h"
#include "loading/LoadScreen.h"
#include "fusionframework/Paths.h"
#include "fusionframework/Task.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/Texture.h"
#include "hud/Client.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "styles/common/LoadScreen.h"
#include "fnvui/FnvGameData.h"

#include <d3d11.h>
#include <atomic>
#include <chrono>
#include <mutex>

// Threads: LoadingMenu advances on the loading screen's own thread while the main thread loads, Draw runs on the render
// thread, the player's name is read on the game thread between loads, the backdrop is pulled at the first advance.
// Each holds `mutex` only to copy the view or the backdrop.
namespace fusionhud::loading {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Clock = std::chrono::steady_clock;

        // The stock movie hides from its load; past this many advances without a native draw (FusionUI missing, device
        // lost) the stock screen shows again.
        constexpr std::uint32_t kDrawGrace = 60;

        std::mutex mutex;
        bool shown{};
        loadscreen::View view;
        Clock::time_point openedAt, tipAt;
        std::string playerName;  // game thread writes between loads
        pull::LoadBackdrop backdrop;
        bool newBackdrop{};
        // SetLoadScreenTexture's texture for the screen FO4 picked (LoadingMenu::artScreen), streamed by the engine. Kept
        // until the next one replaces it, so a frame still drawing it at close never sees it freed.
        RE::NiPointer<RE::NiTexture> scriptBackdrop;
        bool scriptShown{};
        std::atomic_bool hideModel{};
        std::atomic_bool covering{};  // advance thread writes; the title menu's images read it on the render thread
        std::atomic_uint draws{};
        std::atomic_uint closes{};  // LoadingMenu closings: the next advance starts a new session

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }
            void OnDeviceLost() override {
                texture_.Release();
                texture_ = {};
                const std::lock_guard lock(mutex);
                newBackdrop = !backdrop.rgba.empty() || !backdrop.path.empty();
            }
            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                loadscreen::View look;
                {
                    const std::lock_guard lock(mutex);
                    if (std::exchange(newBackdrop, false)) {
                        texture_.Release();
                        texture_ = {};
                        if (!backdrop.rgba.empty())
                            if (auto made = fusionui::CreateRgbaTexture(frame.d3d, static_cast<int>(backdrop.width),
                                                                        static_cast<int>(backdrop.height), backdrop.rgba.data()))
                                texture_ = *made;
                        if (!backdrop.path.empty()) {
                            if (auto made = fusionui::LoadDds(frame.d3d, fusionframework::paths::GameRoot() / "Data" / backdrop.path)) texture_ = *made;
                            else spdlog::warn("loading screen: {} did not load", backdrop.path);
                        }
                    }
                    if (!shown) return;
                    look = view;
                    if (scriptShown && scriptBackdrop) Backdrop(look, *scriptBackdrop);
                    const auto now = Clock::now();
                    look.seconds = std::chrono::duration<float>(now - openedAt).count();
                    look.tipSeconds = std::chrono::duration<float>(now - tipAt).count();
                }
                if (texture_ && !look.backdrop) {
                    look.backdrop = texture_.Id();
                    look.backdropWidth = static_cast<float>(texture_.width);
                    look.backdropHeight = static_cast<float>(texture_.height);
                }
                ImGui::GetIO().MouseDrawCursor = false;
                fusionui::fo4::BeginMenu("##fusionhud-loading", 0.0F, fusionui::fo4::kFo76Stage);
                loadscreen::Draw(look);
                fusionui::fo4::EndMenu();
                ++draws;
            }

        private:
            // BSGraphics::Texture starts with its shader resource view in OG and AE (as the workshop thumbnails read it).
            static void Backdrop(loadscreen::View& look, const RE::NiTexture& texture) {
                auto* srv = texture.rendererTexture ? *reinterpret_cast<ID3D11ShaderResourceView* const*>(texture.rendererTexture) : nullptr;
                ID3D11Resource* resource{};
                if (!srv) return;
                srv->GetResource(&resource);
                ID3D11Texture2D* texture2d{};
                if (resource && SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture2d)))) {
                    D3D11_TEXTURE2D_DESC desc{};
                    texture2d->GetDesc(&desc);
                    texture2d->Release();
                    look.backdrop = reinterpret_cast<ImTextureID>(srv);
                    look.backdropWidth = static_cast<float>(desc.Width);
                    look.backdropHeight = static_cast<float>(desc.Height);
                }
                if (resource) resource->Release();
            }

            fusionui::Texture texture_;
        } overlay;

        // Advance thread only.
        struct Session {
            std::uint32_t generation{};
            bool active{}, failed{}, hidden{}, screenRead{}, backdropAsked{};
            std::uint32_t advances{}, drawsAtOpen{};
            std::string tip;
        } session;

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }

        double Number(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsNumber() ? value.GetNumber() : 0.0;
        }

        // A stock field's text, translated; vanilla blanks its fields to " ", which reads empty.
        std::string FieldText(const Value& parent, const char* name) {
            Value field, value;
            if (!parent.IsObject() || !parent.GetMember(name, &field) || !field.IsObject() || !field.GetMember("text", &value) ||
                !value.IsString())
                return {};
            std::string text = value.GetString();
            if (text.starts_with('$')) text = fusionframework::translations::Translate(text);
            return text.find_first_not_of(" \r\n") == std::string::npos ? std::string{} : text;
        }

        // The AS3 document root answers to menuObj or root1, not always to "root".
        bool FindRoot(RE::IMenu& menu, Value& root, Value& text) {
            auto* movie = menu.uiMovie.get();
            if (menu.menuObj.IsDisplayObject() && menu.menuObj.GetMember("LeftText_mc", &text) && text.IsDisplayObject()) {
                root = menu.menuObj;
                return true;
            }
            for (const auto* path : {"root1", "root"})
                if (movie && movie->GetVariable(&root, path) && root.IsDisplayObject() && root.GetMember("LeftText_mc", &text) &&
                    text.IsDisplayObject())
                    return true;
            return false;
        }

        Look ReadLook(const Value& root, const Value& text) {
            Value tip, black;
            text.GetMember("LoadScreenText_tf", &tip);
            root.GetMember("BlackRect_mc", &black);
            return LookOf(Flag(tip, "visible"), Flag(black, "visible"));
        }

        void Stop(Value* root, const char* why) {
            if (why) spdlog::warn("loading screen: keeping the stock screen: {}", why);
            // Unconditional: MovieLoaded hid it before this session began.
            if (root) root->SetMember("visible", Value(true));
            session.failed = true;
            session.hidden = false;
            {
                const std::lock_guard lock(mutex);
                shown = false;
            }
            fusionui::Close(overlay);
        }

        void Sync(RE::IMenu& menu) {
            if (const auto generation = closes.load(); generation != session.generation) session = {.generation = generation};
            if (session.failed) return;
            if (!session.active && !Enabled()) {
                session.failed = true;
                return;
            }
            Value root, text;
            if (!FindRoot(menu, root, text)) return Stop(nullptr, "LeftText_mc not found (loading screen replacer?)");
            if (!session.active) {
                if (!fusionui::Available() || (!fusionui::IsOpen(overlay) && !fusionui::Open(overlay))) return Stop(&root, "FusionUI unavailable");
                session.active = true;
                session.drawsAtOpen = draws;
                hideModel = false;
                const std::lock_guard lock(mutex);
                backdrop = {};
                newBackdrop = true;
                view = {.playerName = playerName};
                openedAt = tipAt = Clock::now();
                shown = true;
            }
            if (++session.advances > kDrawGrace && draws == session.drawsAtOpen) return Stop(&root, "the native overlay has not drawn");

            Value meter, fill;
            text.GetMember("LevelMeter_mc", &meter);
            // Replacer movies can lack LevelMeter_mc; GetMember on undefined dereferences a null object interface.
            if (meter.IsObject()) meter.GetMember("Fill_mc", &fill);
            const auto look = ReadLook(root, text);
            // Once the screen is covered: the spinner alone (FO4 streaming cells over the world) never shows a backdrop, and
            // asking for one each time cost a frame drop (a provider may decode its image on the CPU). The show message
            // set loadLocation and the game's screen (PopulateLoadScreens); a provider choosing its own reads the same one.
            if (Covers(look) && !std::exchange(session.backdropAsked, true)) {
                auto fresh = pull::LoadScreenBackdrop(static_cast<RE::LoadingMenu&>(menu).loadLocation);
                if (fresh.hideModel && (!fresh.rgba.empty() || !fresh.path.empty())) hideModel = true;  // a script texture may have set it
                session.tip = fresh.text;
                const std::lock_guard lock(mutex);
                backdrop = std::move(fresh);
                newBackdrop = true;
            }
            const bool levelShown = look == Look::Full && Flag(meter, "visible");
            auto tip = session.tip.empty() ? FieldText(text, "LoadScreenText_tf") : session.tip;
            auto slide = FieldText(text, "VDSGText_tf");
            const auto level = levelShown ? ParseLevel(FieldText(text, "LevelText_tf")) : Level{};
            Value safeX, safeY;
            const bool safeArea = root.GetMember("SafeX", &safeX) && safeX.IsNumber() && root.GetMember("SafeY", &safeY) && safeY.IsNumber();
            const float progress = MeterFill(Flag(fill, "visible"), static_cast<float>(Number(fill, "width")),
                                             static_cast<float>(Number(meter, "width")), static_cast<float>(Number(meter, "scaleX")));
            {
                const std::lock_guard lock(mutex);
                if (tip != view.tip) tipAt = Clock::now();
                view.look = look;
                view.tip = std::move(tip);
                view.slide = std::move(slide);
                view.level = level;
                view.progress = progress;
                if (safeArea) {
                    view.safeX = static_cast<float>(safeX.GetNumber());
                    view.safeY = static_cast<float>(safeY.GetNumber());
                }
            }
            // Before the stock advance, so the advance captures the hide.
            if (!std::exchange(session.hidden, true)) root.SetMember("visible", Value(false));
        }

        REL::Relocation<void (*)(RE::IMenu*, float, std::uint64_t)> advance;

        // PopulateLoadScreens (on the menu's show message) picks artScreen; a converted script's texture for that screen
        // replaces the backdrop and its model.
        void ReadScriptTexture(const RE::LoadingMenu& menu) {
            if (session.screenRead || !session.active || session.failed || !menu.artScreen) return;
            session.screenRead = true;
            const auto path = fnvui::data::LoadScreenTexture(menu.artScreen->GetFormID());
            auto texture = path.empty() ? RE::NiPointer<RE::NiTexture>{} : fnvui::data::DemandTexture(path);
            if (!texture) return;
            hideModel = true;
            const std::lock_guard lock(mutex);
            scriptBackdrop = std::move(texture);
            scriptShown = true;
        }

        void Advance(RE::IMenu* menu, float delta, std::uint64_t time) {
            if (menu) {
                // Read for the stock screen too ([LoadScreen] off), which also draws under the title menu's images.
                Value root, text;
                covering = !FindRoot(*menu, root, text) || Covers(ReadLook(root, text));
                Sync(*menu);
            }
            if (menu) ReadScriptTexture(*static_cast<RE::LoadingMenu*>(menu));
            // A backdrop that hides the model: the stock advance would otherwise request that screen's NIF and render it.
            if (menu && hideModel && session.active && !session.failed) static_cast<RE::LoadingMenu*>(menu)->artScreen = nullptr;
            advance(menu, delta, time);
        }

        class Closed final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.opening || event.menuName != RE::LoadingMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
                ++closes;
                hideModel = false;
                covering = false;
                {
                    const std::lock_guard lock(mutex);
                    shown = false;
                    backdrop = {};
                    scriptShown = false;
                    newBackdrop = true;
                }
                fusionui::Close(overlay);
                return RE::BSEventNotifyControl::kContinue;
            }
        } closed;

        void ReadPlayerName() {
            if (fusionui::fo4::menurefs::IsOpen(RE::LoadingMenu::MENU_NAME)) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const char* name = player ? player->GetDisplayFullName() : nullptr;
            const std::lock_guard lock(mutex);
            playerName = name ? name : "";
        }
    }

    bool Enabled() { return settings::Effective()->GetBool("LoadScreen", "bEnabled", true); }

    bool Covering() { return covering; }

    void MovieLoaded(RE::IMenu& menu) {
        const bool enabled = Enabled();
        // LoadMovie already advanced and captured the stock movie, which can render before the first AdvanceMovie (the
        // loading thread renders as it goes): hide it in a new capture now. Sync shows it again if the native one fails.
        Value root, text;
        if (enabled && fusionui::Available() && menu.uiMovie && FindRoot(menu, root, text)) {
            root.SetMember("visible", Value(false));
            menu.uiMovie->Capture();
        }
    }

    void Install() {
        fusionui::Register(overlay, {.name = "FusionHUDLoadScreen", .modal = false, .pausesGame = false, .drawsDuringLoad = true});
        if (auto* ui = RE::UI::GetSingleton()) ui->GetEventSource<RE::MenuOpenCloseEvent>()->RegisterSink(&closed);
        REL::Relocation<std::uintptr_t> table{RE::VTABLE::LoadingMenu[0]};
        ArmAndWrite(table, 0x04, advance, Advance);
        fusionframework::task::Every(std::chrono::seconds(1), {}, ReadPlayerName);
        spdlog::info("loading screen: LoadingMenu hooked ([LoadScreen] bEnabled)");
    }
}
