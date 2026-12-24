#include "pch.h"
#include "book/BookMenu.h"
#include "styles/common/Book.h"
#include "GameIDs.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Texture.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "looks/core/MeshMorph.h"

#include <RE/B/BSGeometry.h>
#include <RE/B/BSLightingShaderMaterialBase.h>
#include <RE/B/BSShaderProperty.h>
#include <RE/B/BSVisit.h>

#include <d3d11.h>
#include <wrl/client.h>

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
            RE::NiPointer<RE::NiTexture> sheet;
            std::vector<Request> requests;  // from the render thread, run on the main thread
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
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

        // The model can arrive some frames after the text.
        void CullBook(RE::IMenu& menu, bool culled) {
            if (auto* model = Member<RE::NiNode*>(menu, ids::Book::kBookModel); model && model->GetAppCulled() != culled) model->SetAppCulled(culled);
        }

        // SetBookText leaves the whole book in the movie's reference field (ReferenceTextInstance.PageTextField).
        std::string BookText(const Value& menuObj) {
            Value holder, field, text;
            if (menuObj.GetMember("ReferenceTextInstance", &holder) && holder.IsObject() && holder.GetMember("PageTextField", &field) &&
                field.IsObject() && field.GetMember("text", &text) && text.IsString())
                return text.GetString();
            return {};
        }

        // The paper in the note's own model: its texture, the part of it the page covers and where the text starts.
        std::pair<Sheet, RE::NiPointer<RE::NiTexture>> ReadSheet(RE::IMenu& menu) {
            std::pair<Sheet, RE::NiPointer<RE::NiTexture>> sheet;
            auto* model = Member<RE::NiNode*>(menu, ids::Book::kBookModel);
            if (!model) return sheet;
            RE::BSVisit::TraverseScenegraphGeometries(model, [&](RE::BSGeometry* geometry) {
                using Vertex = RE::BSGraphics::Vertex;
                constexpr std::int32_t kLighting = 8;
                const auto* shape = geometry->IsTriShape();
                const auto* shader = static_cast<RE::BSShaderProperty*>(geometry->properties[1].get());
                const auto* drawn = static_cast<const RE::BSGraphics::TriShape*>(geometry->rendererData);
                const auto* vertices = drawn ? drawn->vertexBuffer : nullptr;
                auto desc = geometry->vertexDesc;
                if (!shape || !std::string_view(geometry->name.c_str()).starts_with("Base Page1") || !shader || shader->QShader() != kLighting ||
                    !shader->material || shader->material->GetType() != RE::BSShaderMaterial::Type::kLighting || !desc.HasFlag(Vertex::Flags::VF_UV) ||
                    !vertices || !vertices->data || vertices->invalidCpuData || vertices->dataSize < std::size_t{shape->numVertices} * desc.GetSize())
                    return RE::BSVisitControl::kContinue;
                const auto& texture = static_cast<const RE::BSLightingShaderMaterialBase*>(shader->material)->diffuseTexture;
                if (!texture || !texture->rendererTexture) return RE::BSVisitControl::kContinue;
                ImVec2 low{FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX};
                const auto* at = static_cast<const std::byte*>(vertices->data) + desc.GetAttributeOffset(Vertex::Attribute::VA_TEXCOORD0);
                for (std::size_t i = 0; i < shape->numVertices; ++i, at += desc.GetSize()) {
                    std::array<std::uint16_t, 2> half;
                    std::memcpy(&half, at, sizeof(half));
                    const ImVec2 uv{looks::body::FromHalf(half[0]), looks::body::FromHalf(half[1])};
                    low = {std::min(low.x, uv.x), std::min(low.y, uv.y)};
                    high = {std::max(high.x, uv.x), std::max(high.y, uv.y)};
                }
                constexpr float kMovieHeight = 475;  // Book.swf's stage, which the game lays over the whole sheet
                sheet = {{.cutout = geometry->GetAlphaProperty() != nullptr,
                          .topLeft = low,
                          .bottomRight = high,
                          .textTop = static_cast<float>(Member<std::uint32_t>(menu, ids::Book::kTextOffsetY)) / kMovieHeight},
                         texture};
                return RE::BSVisitControl::kStop;
            });
            return sheet;
        }

        DXGI_FORMAT WithoutSrgb(DXGI_FORMAT format) {
            switch (format) {
            case DXGI_FORMAT_BC1_UNORM_SRGB: return DXGI_FORMAT_BC1_UNORM;
            case DXGI_FORMAT_BC2_UNORM_SRGB: return DXGI_FORMAT_BC2_UNORM;
            case DXGI_FORMAT_BC3_UNORM_SRGB: return DXGI_FORMAT_BC3_UNORM;
            case DXGI_FORMAT_BC7_UNORM_SRGB: return DXGI_FORMAT_BC7_UNORM;
            case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
            default: return format;
            }
        }

        // The engine samples it as sRGB, and the UI draws what it samples unchanged: dark paper under dark ink.
        fusionui::Texture PlainCopy(ID3D11Device* d3d, const RE::NiTexture& texture) {
            using Microsoft::WRL::ComPtr;
            // BSGraphics::Texture starts with its shader resource view in OG and NG/AE.
            auto* engine = *reinterpret_cast<ID3D11ShaderResourceView* const*>(texture.rendererTexture);
            ComPtr<ID3D11Resource> source;
            ComPtr<ID3D11Texture2D> picture, copy;
            if (engine) engine->GetResource(&source);
            if (!source || FAILED(source.As(&picture))) return {};
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            engine->GetDesc(&view);
            D3D11_TEXTURE2D_DESC desc{};
            picture->GetDesc(&desc);
            view.Format = desc.Format = WithoutSrgb(view.Format);
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = desc.MiscFlags = 0;
            fusionui::Texture made{.width = static_cast<int>(desc.Width), .height = static_cast<int>(desc.Height)};
            if (FAILED(d3d->CreateTexture2D(&desc, nullptr, &copy)) || FAILED(d3d->CreateShaderResourceView(copy.Get(), &view, &made.srv))) return {};
            ComPtr<ID3D11DeviceContext> context;
            d3d->GetImmediateContext(&context);
            context->CopyResource(copy.Get(), source.Get());
            return made;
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
                        if (sheet_) sheet_.Release();
                        sheet_ = {};
                    }
                    view = g_shared.view;
                    if (g_shared.sheet && !sheet_) sheet_ = PlainCopy(frame.d3d, *g_shared.sheet);
                }
                if (view.text.empty()) return;
                if (sheet_) {
                    const ImVec2 size{view.sheet.bottomRight.x - view.sheet.topLeft.x, view.sheet.bottomRight.y - view.sheet.topLeft.y};
                    view.sheet.image = sheet_.Id();
                    view.sheet.aspect = size.x * static_cast<float>(sheet_.width) / (size.y * static_cast<float>(sheet_.height));
                }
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
            fusionui::Texture sheet_;
        };
        Reader g_reader;

        void Release(RE::IMenu* menu) {
            fusionui::Close(g_reader);
            if (menu) {
                CullBook(*menu, false);
                menu->menuFlags.reset(RE::UI_MENU_FLAGS::kUsesCursor);
            }
            buttonbar::OwnHints(kMenu, false);
            g_opener = {};
        }

        void Reset() {
            Release(nullptr);
            g_menu = nullptr;
            g_skip = false;
            std::lock_guard lock(g_mutex);
            g_shared.view = {};
            g_shared.sheet.reset();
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
            // A note with nothing written on it is a picture (a map, a flyer): the game's own view shows it.
            const bool ready = !Trim(view.text).empty();
            auto [sheet, texture] = ready && view.note ? ReadSheet(menu) : std::pair<Sheet, RE::NiPointer<RE::NiTexture>>{};
            view.sheet = sheet;
            {
                std::lock_guard lock(g_mutex);
                g_shared.sheet = std::move(texture);
                g_shared.view = std::move(view);
            }
            if (!ready || Blocked()) {
                fusionui::Close(g_reader);
                g_opener = {};
                return;
            }
            CullBook(menu, true);
            // The game takes "a cursor is up" from the topmost menu, and BookMenu lies over FusionUI's. With no cursor up it
            // holds the mouse in the middle half of the screen.
            menu.menuFlags.set(RE::UI_MENU_FLAGS::kUsesCursor);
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
