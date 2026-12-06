#include "pch.h"
#include "fnvui/FnvUi.h"
#include "core/FnvTiles.h"
#include "fnvui/core/FnvGameRules.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Paths.h"
#include "fusionpapyrus/Providers.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Paths.h"
#include "fusionui/Texture.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Providers.h"
#include "legends/Skills.h"
#include "styles/common/Book.h"

#include <RE/B/BSResourceNiBinaryStream.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace fusionhud::fnvui {
    namespace {
        constexpr float kStep = 35.0F;  // the book scroll bar's arrow step (book_vertical_scroll.xml user3)
        constexpr int kExitId = 31, kOkId = 1;
        constexpr auto kTextInputMenu = "NVSE\\plugins\\textinput\\texteditmenu.xml";

        // Through the engine's file system, so XML and textures inside a BA2 read like loose files.
        std::optional<std::string> ReadData(const std::string& path) {
            RE::BSResourceNiBinaryStream stream(path.c_str());
            if (!stream) return std::nullopt;
            std::string bytes;
            char buffer[1 << 16];
            while (const auto read = stream.binary_read(buffer, sizeof(buffer))) bytes.append(buffer, read);
            return bytes;
        }

        std::string Lower(std::string text) {
            std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        enum class Mode { None, BookXml, BookPlain, TextInput };
        struct Modal {
            Mode mode = Mode::None;
            std::string menu;  // the bridge menu drawn (BookXml, TextInput)
            book::View view;
            book::Reader reader;
            float scroll{};
            bool armed{};      // every close key was up since the open
            std::string title, text, udf;
            void (*done)(const char*, const char*){};
        };

        // Guards the bridge, the modal and FnvTiles' font table. Never held across fusionui::Open/Close.
        std::mutex g_mutex;
        Bridge g_bridge{ReadData};
        Modal g_modal;
        std::atomic<bool> g_hudShown{};

        // Render thread.
        std::unordered_map<std::string, std::optional<fusionui::Texture>> g_textures;

        const fusionui::Texture* TextureFor(ID3D11Device* d3d, const std::string& file) {
            auto key = Lower(file);
            std::ranges::replace(key, '/', '\\');
            auto [slot, fresh] = g_textures.try_emplace(key);
            if (fresh) {
                const auto bytes = ReadData("Textures\\" + key);
                if (bytes) slot->second = fusionui::LoadDds(d3d, std::as_bytes(std::span(bytes->data(), bytes->size())));
                if (!slot->second) spdlog::warn("fnv menus: texture {} not found", key);
            }
            return slot->second ? &*slot->second : nullptr;
        }

        struct Screen {
            float scale = 1.0F;
            ID3D11Device* d3d{};
            ImVec2 origin{};
            ImFont* font{};               // null: the context's font
            std::optional<ImU32> ink;     // the colour of tiles that keep FNV's default white (the terminal's green)
            ImVec2 P(float x, float y) const { return {origin.x + x * scale, origin.y + y * scale}; }
            ImFont* Font() const { return font ? font : ImGui::GetFont(); }
        };

        ImU32 Color(const DrawItem& item, const Screen& screen) {
            const auto alpha = static_cast<ImU32>(item.a) << IM_COL32_A_SHIFT;
            if (item.systemColor > 0) return (fusionui::common::HudColor() & 0x00FFFFFFU) | alpha;
            if (screen.ink && item.r == 255 && item.g == 255 && item.b == 255) return (*screen.ink & 0x00FFFFFFU) | alpha;
            return IM_COL32(item.r, item.g, item.b, item.a);
        }

        // FNV book HTML inside a text tile; returns the laid-out extent in FNV units.
        ImVec2 DrawHtml(ImDrawList& list, const Screen& screen, const DrawItem& item, ImU32 color) {
            auto* font = screen.Font();
            const float wrap = item.wrap > 0.0F ? item.wrap : 100000.0F;
            const float x0 = item.rect.x, y0 = item.rect.y;
            float y = y0, width = 0.0F;
            bool rowFilled = false;
            const auto alignX = [&](float w, int align) { return align == 2 ? x0 + (wrap - w) / 2 : align == 4 ? x0 + wrap - w : x0; };
            for (const auto& block : ParseHtml(item.text)) {
                switch (block.kind) {
                case HtmlBlock::Kind::Image: {
                    const float fit = block.w > wrap ? wrap / block.w : 1.0F;
                    const float w = block.w * fit, h = block.h * fit;
                    if (const auto* texture = TextureFor(screen.d3d, block.file)) {
                        const float x = alignX(w, block.align);
                        list.AddImage(texture->Id(), screen.P(x, y), screen.P(x + w, y + h), {0, 0}, {1, 1}, IM_COL32(255, 255, 255, item.a));
                    }
                    y += h;
                    width = std::max(width, w);
                    rowFilled = true;
                    break;
                }
                case HtmlBlock::Kind::Text: {
                    const float size = FontSize(block.font ? block.font : item.font) * item.zoom;
                    const auto extent = font->CalcTextSizeA(size * screen.scale, FLT_MAX, wrap * screen.scale, block.text.c_str());
                    const float w = extent.x / screen.scale;
                    list.AddText(font, size * screen.scale, screen.P(alignX(std::min(w, wrap), block.align), y), color, block.text.c_str(), nullptr,
                                 wrap * screen.scale);
                    y += extent.y / screen.scale;
                    width = std::max(width, w);
                    rowFilled = true;
                    break;
                }
                case HtmlBlock::Kind::Break:
                    if (!rowFilled) y += FontSize(item.font);
                    rowFilled = false;
                    break;
                }
            }
            return {width, y - y0};
        }

        void Draw(ImDrawList& list, const Screen& screen, std::vector<DrawItem>& items) {
            auto* font = screen.Font();
            for (auto& item : items) {
                const auto color = Color(item, screen);
                if (item.clip) list.PushClipRect(screen.P(item.clip->x, item.clip->y), screen.P(item.clip->x + item.clip->w, item.clip->y + item.clip->h), true);
                const auto& r = item.rect;
                if (item.kind == DrawItem::Kind::Image) {
                    const auto* texture = TextureFor(screen.d3d, item.file);
                    // FNV's solid faders have no FO4 texture of their own.
                    const bool fader = !texture && Lower(item.file).find("faders\\") != std::string::npos;
                    const auto tint = fader && Lower(item.file).find("black") != std::string::npos ? IM_COL32(0, 0, 0, item.a) : color;
                    if (texture || fader) {
                        ImVec2 corners[4]{{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
                        const float c = std::cos(item.angle), s = std::sin(item.angle);
                        for (auto& p : corners) {
                            const float dx = p.x - item.pivotX, dy = p.y - item.pivotY;
                            p = item.angle != 0.0F ? screen.P(item.pivotX + dx * c - dy * s, item.pivotY + dx * s + dy * c) : screen.P(p.x, p.y);
                        }
                        if (texture)
                            list.AddImageQuad(texture->Id(), corners[0], corners[1], corners[2], corners[3], {item.u0, item.v0}, {item.u1, item.v0},
                                              {item.u1, item.v1}, {item.u0, item.v1}, color);
                        else list.AddQuadFilled(corners[0], corners[1], corners[2], corners[3], tint);
                    }
                } else if (item.html) {
                    const auto extent = DrawHtml(list, screen, item, color);
                    item.tile->measuredW = extent.x, item.tile->measuredH = extent.y;
                } else {
                    const float size = FontSize(item.font) * item.zoom * screen.scale;
                    const float wrap = item.wrap * screen.scale;
                    list.AddText(font, size, screen.P(r.x, r.y), color, item.text.c_str(), nullptr, wrap);
                    const auto extent = font->CalcTextSizeA(size, FLT_MAX, wrap, item.text.c_str());
                    item.tile->measuredW = extent.x / screen.scale, item.tile->measuredH = extent.y / screen.scale;
                }
                if (item.clip) list.PopClipRect();
            }
        }

        // Under g_mutex.
        Screen BeginFrame(const fusionui::FrameContext& frame) {
            Screen screen{.scale = frame.height / 960.0F, .d3d = frame.d3d};
            g_bridge.screenH = 960.0F;
            g_bridge.screenW = 960.0F * frame.width / std::max(frame.height, 1.0F);
            g_bridge.NextFrame();
            return screen;
        }

        class HudLayer final : public fusionui::Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }
            void Draw(const fusionui::FrameContext& frame) override {
                if (!g_hudShown) return;
                std::lock_guard lock(g_mutex);
                auto* hud = g_bridge.Menu("HUDMainMenu");
                if (!hud || hud->children.empty()) return;
                const auto screen = BeginFrame(frame);
                auto items = g_bridge.Layout(*hud);
                fnvui::Draw(*ImGui::GetBackgroundDrawList(), screen, items);
            }
        };
        HudLayer g_hud;

        // FNV's terminal is a 4:3 screen 0.75 of the screen height (computers_menu.xml, FORenderedTerminal); its tiles
        // draw on a dark panel centred over Fallout 4's terminal, in a monospace face (FNV's terminal font is Monofonto).
        constexpr float kTerminalW = 960.0F, kTerminalH = 720.0F;
        constexpr ImU32 kTerminalInk = IM_COL32(26, 255, 128, 255);
        std::atomic<bool> g_terminalOpen{};
        std::unordered_map<std::string, std::string> g_barterTexts;  // lower-case FNV setting -> text; under g_mutex
        // A converted mod's fBarterBuyBase / fBarterSellBase over FNV's defaults, for this barter session only: [0] the
        // player's buys, [1] the player's sales.
        std::atomic<float> g_barterScale[2]{1.0F, 1.0F};

        float (*g_barterValue)(float, float, bool, void*){};
        float BarterValueHook(float value, float skill, bool playerSelling, void* vendor) {
            return core::ScaledBarterPrice(g_barterValue(value, skill, playerSelling, vendor), playerSelling, g_barterScale[0], g_barterScale[1]);
        }

        // Under g_mutex.
        bool AnyShown(Tile& root) {
            return std::ranges::any_of(root.children, [](const auto& child) { return g_bridge.Eval(*child, "visible").Number() != 0.0F; });
        }

        class TerminalLayer final : public fusionui::Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override {
                fusionui::fo4::InitContext();
                mono_ = fusionui::common::LoadFont(fusionui::AssetDir() / "fonts" / "ShareTechMono-Regular.ttf");
            }
            void Draw(const fusionui::FrameContext& frame) override {
                if (!g_terminalOpen) return;
                std::lock_guard lock(g_mutex);
                auto* root = g_bridge.Menu("ComputersMenu");
                g_bridge.NextFrame();
                if (!root || !AnyShown(*root)) return;
                const float scale = frame.height * 0.9F / kTerminalH;
                Screen screen{.scale = scale, .d3d = frame.d3d, .origin = {(frame.width - kTerminalW * scale) / 2, frame.height * 0.05F}, .font = mono_,
                              .ink = kTerminalInk};
                g_bridge.screenH = 960.0F;
                g_bridge.screenW = kTerminalW;
                auto& list = *ImGui::GetBackgroundDrawList();
                list.AddRectFilled(screen.P(0, 0), screen.P(kTerminalW, kTerminalH), IM_COL32(4, 12, 8, 240));
                list.PushClipRect(screen.P(0, 0), screen.P(kTerminalW, kTerminalH), true);
                auto items = g_bridge.Layout(*root);
                fnvui::Draw(list, screen, items);
                list.PopClipRect();
            }

        private:
            ImFont* mono_{};
        };
        TerminalLayer g_terminal;

        class MenuWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName == "TerminalMenu") {
                    g_terminalOpen = event.opening;
                    if (event.opening && !fusionui::IsOpen(g_terminal)) fusionui::Open(g_terminal);
                } else if (event.menuName == "BarterMenu") {
                    g_barterScale[0] = g_barterScale[1] = 1.0F;
                    if (event.opening) {
                        // FNV builds the barter menu's tiles and reads its settings anew each open; the mod's open handler
                        // (queued to Papyrus by this same event) sets them again.
                        std::lock_guard lock(g_mutex);
                        g_barterTexts.clear();
                        g_bridge.ForgetLoose("BarterMenu");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuWatch g_menuWatch;

        bool Pressed(std::initializer_list<ImGuiKey> keys) {
            return std::ranges::any_of(keys, [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); });
        }

        void AppendUtf8(std::string& out, unsigned int c) {
            if (c < 0x80) out += static_cast<char>(c);
            else if (c < 0x800) out += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
            else out += {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
        }

        void PopUtf8(std::string& text) {
            while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
            if (!text.empty()) text.pop_back();
        }

        class MenuLayer final : public fusionhud::Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }

            void Draw(const fusionui::FrameContext& frame) override {
                bool close = false;
                std::function<void()> submit;
                {
                    std::lock_guard lock(g_mutex);
                    auto& modal = g_modal;
                    const auto closeKeys = {ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_GamepadFaceRight};
                    // The press that opened the menu (activate, A) must not also close or confirm it.
                    const auto armKeys = {ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceDown, ImGuiKey_Enter,
                                          ImGuiKey_KeypadEnter, ImGuiKey_E};
                    if (!modal.armed) modal.armed = std::ranges::none_of(armKeys, [](ImGuiKey key) { return ImGui::IsKeyDown(key); });
                    const bool cancel = modal.armed && Pressed(closeKeys);
                    if (modal.mode == Mode::BookPlain) {
                        fusionui::fo4::BeginMenu("##fusionhud-fnvbook", 0.0F, fusionui::fo4::kFo76Stage);
                        close = book::Menu(modal.view, modal.reader) == book::Request::Exit;
                        fusionui::fo4::EndMenu();
                    } else if (auto* root = modal.mode == Mode::None ? nullptr : g_bridge.Menu(modal.menu)) {
                        const auto screen = BeginFrame(frame);
                        const auto mouse = ImGui::GetIO().MousePos;
                        const float mx = mouse.x / screen.scale, my = mouse.y / screen.scale;
                        g_bridge.Hover(*root, mx, my);
                        const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                        if (modal.mode == Mode::BookXml) {
                            float delta = -ImGui::GetIO().MouseWheel * kStep * 3.0F - frame.leftStickY * kStep * 0.5F;
                            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown)) delta += kStep;
                            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp)) delta -= kStep;
                            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) delta += kStep * 10.0F;
                            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) delta -= kStep * 10.0F;
                            // The scroll bar's maximum (user2) follows the text's laid-out height; the menu code sets its value.
                            if (auto* bar = Bridge::Find(*root, "book_scroll_bar")) {
                                const float maximum = std::max(0.0F, g_bridge.Eval(*bar, "user2").Number());
                                modal.scroll = std::clamp(modal.scroll + delta, 0.0F, maximum);
                                Bridge::SetTrait(*bar, "user7", Value::Num(modal.scroll));
                            }
                            close = cancel || (modal.armed && Pressed({ImGuiKey_E})) || (click && g_bridge.Hit(*root, mx, my, kExitId));
                        } else {
                            auto& io = ImGui::GetIO();
                            for (const auto c : io.InputQueueCharacters)
                                if (c >= 32 && modal.text.size() < 512) AppendUtf8(modal.text, c);
                            if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) PopUtf8(modal.text);
                            if (auto* input = Bridge::Find(*root, "TEM_InputText")) Bridge::SetTrait(*input, "string", Value::Str(modal.text + "_"));
                            close = cancel;
                            if ((modal.armed && Pressed({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_GamepadFaceDown})) || (click && g_bridge.Hit(*root, mx, my, kOkId))) {
                                close = true;
                                if (modal.done)
                                    submit = [done = modal.done, udf = modal.udf, text = modal.text] {
                                        F4SE::GetTaskInterface()->AddTask([=] { done(udf.c_str(), text.c_str()); });
                                    };
                            }
                        }
                        auto items = g_bridge.Layout(*root);
                        fnvui::Draw(*ImGui::GetBackgroundDrawList(), screen, items);
                    } else close = true;
                    if (close) modal = {};
                }
                if (submit) submit();
                if (close) fusionui::Close(*this);
            }
        };
        MenuLayer g_menu;

        bool OpenModal(Modal modal) {
            {
                std::lock_guard lock(g_mutex);
                g_modal = std::move(modal);
            }
            fusionui::Close(g_menu);
            if (fusionui::Open(g_menu)) return true;
            spdlog::warn("fnv menus: FusionUI refused the menu");
            std::lock_guard lock(g_mutex);
            g_modal = {};
            return false;
        }

        void KeepHudOpen() {
            if (!fusionui::IsOpen(g_hud)) fusionui::Open(g_hud);
        }

        // UIO (User Interface Organizer): each Data\uio\public\*.txt line "prefab.xml::menu" injects menus\prefabs\prefab.xml.
        void LoadUio() {
            std::error_code error;
            const auto folder = fusionframework::paths::GameRoot() / "Data" / "uio" / "public";
            for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                if (Lower(entry.path().extension().string()) != ".txt") continue;
                std::ifstream file(entry.path());
                for (std::string line; std::getline(file, line);) {
                    const auto split = line.find("::");
                    if (split == std::string::npos) continue;
                    auto menu = line.substr(split + 2);
                    std::erase_if(menu, [](unsigned char c) { return std::isspace(c); });
                    const auto prefab = "menus\\prefabs\\" + line.substr(0, split);
                    std::lock_guard lock(g_mutex);
                    const bool loaded = g_bridge.Inject(menu, prefab);
                    spdlog::info("fnv menus: UIO {} -> {}{}", prefab, menu, loaded ? "" : " (not found)");
                }
            }
        }

        const FusionPapyrus_MenuXml kTable{
            .size = sizeof(FusionPapyrus_MenuXml),
            .setFloat = [](const char* path, float value) {
                std::lock_guard lock(g_mutex);
                g_bridge.Set(path ? path : "", Value::Num(value));
            },
            .setString = [](const char* path, const char* value) {
                std::lock_guard lock(g_mutex);
                g_bridge.Set(path ? path : "", Value::Str(value ? value : ""));
            },
            .getFloat = [](const char* path) {
                std::lock_guard lock(g_mutex);
                g_bridge.NextFrame();
                return g_bridge.Get(path ? path : "").Number();
            },
            .inject = [](const char* menu, const char* file) {
                bool loaded{};
                {
                    std::lock_guard lock(g_mutex);
                    loaded = menu && file && g_bridge.Inject(menu, file);
                }
                if (!loaded) spdlog::warn("fnv menus: InjectUIXML {} {} not found", menu ? menu : "", file ? file : "");
                else KeepHudOpen();
                return loaded;
            },
            .isLoaded = [](const char* path) {
                std::lock_guard lock(g_mutex);
                return path && g_bridge.Loaded(path);
            },
            .showBook = [](const char* text) {
                const auto book = SplitBookText(text ? text : "");
                Modal modal;
                if (!book.menu.empty()) {
                    std::lock_guard lock(g_mutex);
                    if (auto* root = g_bridge.LoadMenu("menus\\" + book.menu)) {
                        Bridge::SetTrait(*root, "user2", Value::Str(book.html));
                        Bridge::SetTrait(*root, "user3", Value::Num(0.0F));  // no Take: the script hands the item over itself
                        modal.mode = Mode::BookXml;
                        modal.menu = root->name;
                    } else spdlog::warn("fnv menus: book menu menus\\{} not found; plain reader", book.menu);
                }
                if (modal.mode == Mode::None) {
                    modal.mode = Mode::BookPlain;
                    modal.view = {.text = StripHtml(book.html)};
                }
                return OpenModal(std::move(modal));
            },
            .showTextInput = [](const char* title, float width, float height, const char* udf, void (*done)(const char*, const char*)) {
                Modal modal{.mode = Mode::TextInput, .title = title ? title : "", .udf = udf ? udf : "", .done = done};
                {
                    std::lock_guard lock(g_mutex);
                    auto* root = g_bridge.LoadMenu(kTextInputMenu);
                    if (!root) {
                        spdlog::warn("fnv menus: {} not found; ShowTextInputMenu needs it", kTextInputMenu);
                        return false;
                    }
                    if (width > 0.0F) Bridge::SetTrait(*root, "user0", Value::Num(width));
                    if (height > 0.0F) Bridge::SetTrait(*root, "user1", Value::Num(height));
                    if (auto* label = Bridge::Find(*root, "TEM_TitleText")) Bridge::SetTrait(*label, "string", Value::Str(modal.title));
                    modal.menu = root->name;
                }
                return OpenModal(std::move(modal));
            },
            .setFontFile = [](std::int32_t font, const char* file) {
                const float size = FontSizeFromFile(file ? file : "");
                if (size <= 0.0F) return false;
                std::lock_guard lock(g_mutex);
                SetFontSize(font, size);
                return true;
            },
            .showLevelUp = [](std::int32_t) { return legends::skills::ShowLevelUp(); },
            .clickTile = [](const char* path) {
                std::lock_guard lock(g_mutex);
                g_bridge.NextFrame();
                return path && g_bridge.Click(path);
            },
            .unloadTile = [](const char* path) {
                std::lock_guard lock(g_mutex);
                return path && g_bridge.Unload(path);
            },
            .addTileFromTemplate = [](const char* parent, const char* templ, const char* name) {
                std::lock_guard lock(g_mutex);
                const bool added = parent && templ && g_bridge.AddFromTemplate(parent, templ, name ? name : "");
                if (!added) spdlog::warn("fnv menus: AddTileFromTemplate {} {} failed", parent ? parent : "", templ ? templ : "");
                return added;
            },
            .setMenuSetting = [](const char* setting, const char* value) {
                if (!setting) return;
                std::lock_guard lock(g_mutex);
                g_barterTexts[Lower(setting)] = value ? value : "";
            },
            .setBarterScale = [](bool sell, float scale) { g_barterScale[sell ? 1 : 0] = scale > 0.0F ? scale : 1.0F; },
            .getBarterScale = [](bool sell) { return g_barterScale[sell ? 1 : 0].load(); },
        };

        void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*) { g_hudShown = tick && tick->hudShown; }
    }

    void Install() {
        fusionui::Register(g_hud, {.name = "FusionHUDFnvMenus", .modal = false, .scaleWithResolution = false});
        fusionui::Register(g_terminal, {.name = "FusionHUDFnvTerminal", .modal = false, .scaleWithResolution = false});
        if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_menuWatch);
        if (!fusionframework::hooks::Install({ids::Barter::GetBarterValue, reinterpret_cast<void*>(&BarterValueHook),
                                              reinterpret_cast<void**>(&g_barterValue)},
                                             "fnv barter prices"))
            spdlog::warn("fnv menus: barter price hook unavailable; a converted mod's barter scale stays off");
        fusionui::Register(g_menu, {.name = "FusionHUDFnvMenu", .modal = true, .pausesGame = true, .scaleWithResolution = false,
                                    .capturesCharacters = true});
        FUSIONHUD_Provider provider{};
        provider.size = sizeof(provider);
        provider.name = "FusionHUD.FnvMenus";
        provider.advance = Advance;
        providers::Register(&provider);
        LoadUio();
        bool hasPrefabs{};
        {
            std::lock_guard lock(g_mutex);
            hasPrefabs = !g_bridge.Menu("HUDMainMenu")->children.empty();
        }
        if (hasPrefabs) KeepHudOpen();
        const bool provided = fusionpapyrus::providers::Provide(fusionpapyrus::providers::kMenuXml, &kTable);
        spdlog::info("fnv menus: {}", provided ? "MenuXml provider registered with FusionPapyrus" : "FusionPapyrus.dll not loaded");
    }

    bool TerminalShown() {
        if (!g_terminalOpen) return false;
        std::lock_guard lock(g_mutex);
        auto* root = g_bridge.Menu("ComputersMenu");
        return root && AnyShown(*root);
    }

    ImTextureID Texture(ID3D11Device* d3d, const std::string& file) {
        const auto* texture = file.empty() ? nullptr : TextureFor(d3d, file);
        return texture ? texture->Id() : ImTextureID{};
    }

    std::optional<std::string> BarterText(std::string_view setting) {
        const auto key = Lower(std::string(setting));
        std::lock_guard lock(g_mutex);
        if (const auto found = g_barterTexts.find(key); found != g_barterTexts.end()) return found->second;
        if (key == "sinventorycaps") {
            const auto label = g_bridge.Get("BarterMenu\\NOGLOW_BRANCH\\BM_CapsFlow\\BM_CapsLabel\\string");
            if (label.isString && !label.str.empty()) return label.str;
        }
        return std::nullopt;
    }
}
