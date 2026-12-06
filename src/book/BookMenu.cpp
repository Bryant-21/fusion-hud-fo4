#include "pch.h"
#include "book/BookMenu.h"
#include "styles/common/Book.h"
#include "GameIDs.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <mutex>
#include <optional>

namespace fusionhud::book {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "BookMenu";

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::uint64_t session{};
            View view;
            std::vector<Request> requests;  // from the render thread, run on the main thread
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{}, g_culled{};
        Opener g_opener;

        bool Enabled() { return settings::Effective()->GetBool("Books", "bEnabled", false); }

        bool Blocked() { return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>(); }

        // The engine's Take picks up the book reference it was opened from; a book read from an inventory has none.
        bool CanTake() {
            return !menurefs::IsOpen<RE::PipboyMenu>() && !menurefs::IsOpen<RE::ContainerMenu>() && !menurefs::IsOpen<RE::BarterMenu>();
        }

        template <class T>
        T& Member(RE::IMenu& menu, std::ptrdiff_t offset) {
            return *reinterpret_cast<T*>(reinterpret_cast<std::byte*>(&menu) + offset);
        }

        void CullBook(RE::IMenu& menu, bool culled) {
            if (culled == g_culled) return;
            if (auto* model = Member<RE::NiNode*>(menu, ids::Book::kBookModel)) model->SetAppCulled(culled);
            g_culled = culled;
        }

        // SetBookText leaves the whole book in the movie's reference field (ReferenceTextInstance.PageTextField).
        std::string BookText(const Value& menuObj) {
            Value holder, field, text;
            if (menuObj.GetMember("ReferenceTextInstance", &holder) && holder.IsObject() && holder.GetMember("PageTextField", &field) &&
                field.IsObject() && field.GetMember("text", &text) && text.IsString())
                return text.GetString();
            return {};
        }

        class Reader final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                View view;
                {
                    std::lock_guard lock(g_mutex);
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        reader_ = {};
                    }
                    view = g_shared.view;
                }
                if (view.text.empty()) return;
                fusionui::fo4::BeginMenu("##fusionhud-book", 0.0F, fusionui::fo4::kFo76Stage);
                const auto request = book::Menu(view, reader_);
                fusionui::fo4::EndMenu();
                if (request == Request::None) return;
                std::lock_guard lock(g_mutex);
                g_shared.requests.push_back(request);
            }

        private:
            std::uint64_t session_{};
            book::Reader reader_;
        };
        Reader g_reader;

        void Release(RE::IMenu* menu) {
            fusionui::Close(g_reader);
            if (menu) CullBook(*menu, false);
            buttonbar::OwnHints(kMenu, false);
            g_opener = {};
        }

        void Reset() {
            Release(nullptr);
            g_culled = false;
            g_menu = nullptr;
            g_skip = false;
            std::lock_guard lock(g_mutex);
            g_shared.view = {};
            g_shared.requests.clear();
        }

        void Run(RE::IMenu& menu, Request request) {
            using Release = bool (*)(RE::IMenu*, const RE::BSFixedString&);
            using Flip = void (*)(RE::IMenu*, bool);
            static REL::Relocation<Release> buttonRelease{ids::Book::OnButtonEventRelease};
            static REL::Relocation<Flip> flip{ids::Book::AnimatePageFlip};
            switch (request) {
            case Request::Previous:
            case Request::Next: flip(&menu, request == Request::Next); break;
            case Request::Take: buttonRelease(&menu, RE::BSFixedString("Accept")); break;
            case Request::Exit: buttonRelease(&menu, RE::BSFixedString("Cancel")); break;
            case Request::None: break;
            }
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject();
                if (g_skip) return;
                std::lock_guard lock(g_mutex);
                ++g_shared.session;
                spdlog::info("book: native reader over {}", kMenu);
            }
            if (g_skip) return;
            std::vector<Request> requests;
            {
                std::lock_guard lock(g_mutex);
                requests.swap(g_shared.requests);
            }
            for (const auto request : requests) Run(menu, request);

            View view{.text = BookText(menu.menuObj), .note = Member<bool>(menu, ids::Book::kNote), .canTake = CanTake()};
            const bool ready = !view.text.empty();
            {
                std::lock_guard lock(g_mutex);
                g_shared.view = std::move(view);
            }
            if (!ready || Blocked()) {
                fusionui::Close(g_reader);
                g_opener = {};
                return;
            }
            CullBook(menu, true);
            buttonbar::OwnHints(kMenu, true);
            if (g_opener.Step(g_reader) == Opener::State::Failed) {
                spdlog::warn("book: FusionUI could not open the reader; using the stock book");
                Release(&menu);
                g_skip = true;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_reader), g_opener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceBook(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_reader, {.name = "FusionHUDBook", .modal = true, .pausesGame = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::BookMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceBook);
        spdlog::info("book: hooked to BookMenu ([Books] bEnabled)");
    }
}
