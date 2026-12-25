#include "pch.h"
#include "perks/PerkChartMenu.h"
#include "styles/common/PerkChart.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"

#include <atomic>
#include <chrono>
#include <format>
#include <mutex>
#include <unordered_map>

namespace fusionhud::perks {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        using Clock = std::chrono::steady_clock;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "LevelUpMenu";
        constexpr auto kRebuildInterval = std::chrono::milliseconds(250);
        // Menus that take LevelUpMenu over or sit on it: Tales' perk cards and legendary perks.
        constexpr std::array<std::string_view, 2> kTalesMenus{"B21PerkCardsMenu", "B21LegendaryPerksMenu"};

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::uint64_t revision{};
            View view;
            std::vector<Request> requests;
            Layer layer;
        };
        std::mutex g_mutex;
        Shared g_shared;

        // A perk's Vault Boy in the stock movie: its PerkClip<id> symbol (the chart's own), else the perk's SWF.
        struct Clip {
            Value clip;
            std::string url;              // set for a loaded SWF
            std::array<double, 4> bounds{};  // x y w h in the clip's units, once measured
            std::optional<Art> state;
            ImU32 tint{};
            int lastFrame{};
        };

        // The poster's two halves (PerkGrid.Background_mc / Overlay_mc), the engine's img:// textures.
        struct Poster {
            Value clip;
            std::array<Value, 2> halves;
            std::array<bool, 2> sized{};
        };

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{}, g_leased{}, g_dirty{true};
        Clock::time_point g_nextRebuild{};
        Opener g_opener;
        // The holder's children, bottom up: plates, poster, shades, Vault Boys (g_art), paper overlay.
        Value g_holder, g_plates, g_shades, g_art, g_wash;
        Poster g_back, g_over;
        std::vector<Plate> g_drawnPlates, g_drawnShades;
        std::unordered_map<std::uint32_t, Clip> g_clips;
        View g_view;

        bool Enabled() { return settings::Effective()->GetBool("PerkChart", "bEnabled", false); }

        bool Blocked() {
            if (menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>()) return true;
            return std::ranges::any_of(kTalesMenus, [](std::string_view name) { return menurefs::IsOpen(RE::BSFixedString{name}); });
        }

        // GetMember on a value that is not an object calls through a null interface (lockterm/Stock.h).
        double Number(const Value& object, const char* name, double fallback = 0) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : fallback;
        }
        int Int(const Value& object, const char* name) { return static_cast<int>(Number(object, name)); }
        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }
        std::string String(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : std::string{};
        }

        // The engine writes unmet requirements as <font color='#888888'>Level 12</font>; the chart draws plain text.
        std::string Plain(std::string text) { return text.find("</") == std::string::npos ? text : messagebox::TextFromHtml(text); }

        Chart ReadChart(const Value& menuObj) {
            Chart chart;
            Value grid, rows;
            if (!menuObj.GetMember("GridView_mc", &grid) || !grid.IsObject() || !grid.GetMember("gridEntries", &rows) || !rows.IsArray()) return chart;
            chart.rows.resize(rows.GetArraySize());
            if (const auto* values = RE::ActorValue::GetSingleton()) {
                const std::array<const RE::ActorValueInfo*, kSpecials> specials{values->strength, values->perception, values->endurance, values->charisma,
                                                                                values->intelligence, values->agility, values->luck};
                for (std::size_t i = 0; i < specials.size(); ++i)
                    if (const char* name = specials[i] ? specials[i]->GetFullName() : nullptr) chart.specials[i] = name;
            }
            for (std::uint32_t r = 0; r < rows.GetArraySize(); ++r) {
                Value row;
                if (!rows.GetElement(r, &row) || !row.IsArray()) continue;
                for (std::uint32_t c = 0; c < std::min<std::uint32_t>(row.GetArraySize(), kSpecials); ++c) {
                    Value item;
                    if (!row.GetElement(c, &item) || !item.IsObject()) continue;
                    auto& entry = chart.rows[r][c];
                    entry.id = static_cast<std::uint32_t>(Number(item, "clipName"));
                    entry.name = String(item, "text");
                    entry.description = Plain(String(item, "description"));
                    entry.rank = Int(item, "rank");
                    entry.maxRank = Int(item, "maxRank");
                    entry.displayRank = Int(item, "displayRank");
                    entry.displayMaxRank = Int(item, "displayMaxRank");
                    entry.level = Int(item, "level");
                    entry.available = Flag(item, "available");
                    entry.owned = Flag(item, "owned");
                }
            }
            return chart;
        }

        Texts ReadTexts() {
            const auto translate = [](std::string& out, const char* key) {
                if (auto text = fusionframework::translations::Translate(key); !text.empty() && text.front() != '$') out = std::move(text);
            };
            Texts texts;
            texts.choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose");
            texts.level = fusionhud::i18n::Text("$LEVEL", "LEVEL");
            texts.requiresLevel = fusionhud::i18n::Text("$FusionHUD_RequiresLevelLabel", "Requires: Level");
            translate(texts.confirm, "$ConfirmPerkSelect");
            translate(texts.lowRequirements, "$PerksLowReqs");
            translate(texts.prevRank, "$PREV PERK");
            translate(texts.nextRank, "$NEXT PERK");
            translate(texts.accept, "$ACCEPT");
            translate(texts.close, "$CLOSE");
            texts.hold = fusionhud::i18n::Text("$FusionHUD_HoldHint", "Hold");
            return texts;
        }

        // The pad buttons the chart leaves free (it takes A, B, LB / RB, LT / RT, the D-pad and the sticks' moves).
        std::uint32_t FreePad(std::uint32_t button) {
            using enum RE::BS_BUTTON_CODE;
            switch (static_cast<RE::BS_BUTTON_CODE>(button)) {
            case kXButton: return FUSIONUI_PAD_X;
            case kYButton: return FUSIONUI_PAD_Y;
            case kLStick: return FUSIONUI_PAD_LS;
            case kRStick: return FUSIONUI_PAD_RS;
            case kBack: return FUSIONUI_PAD_BACK;
            default: return FUSIONUI_PAD_COUNT;
            }
        }

        std::vector<ProviderHint> ProviderHints() {
            std::vector<ProviderHint> hints;
            std::vector<std::uint32_t> requested;
            for (auto& hotkey : pull::PipboyHotkeys())
                if (hotkey.flags & FUSIONHUD_HOTKEY_PERKCHART) {
                    requested.push_back(FreePad(hotkey.gamepad));
                    hints.push_back({std::move(hotkey.provider), std::move(hotkey.id), std::move(hotkey.key), std::move(hotkey.label),
                                     requested.back(), hotkey.keyboard, hotkey.gamepadHold, hotkey.enabled});
                }
            const auto pads = HintPads(requested);
            for (std::size_t i = 0; i < hints.size(); ++i)
                if (pads[i] != hints[i].pad) {
                    hints[i].pad = pads[i];
                    hints[i].hold = 0;
                }
            return hints;
        }

        void Rebuild(RE::IMenu& menu, Value& code) {
            g_view.chart = ReadChart(menu.menuObj);
            g_view.hints = ProviderHints();
            g_view.points = Int(menu.menuObj, "perkCount");
            Value xp;
            menu.uiMovie->CreateObject(&xp);
            if (code.Invoke("GetXPInfo", nullptr, &xp, 1)) {
                g_view.level = Int(xp, "level");
                const double max = Number(xp, "maxXP");
                g_view.xp = max > 0 ? static_cast<float>(std::clamp(Number(xp, "currXP") / max, 0.0, 1.0)) : 0.0F;
            }
            std::lock_guard lock(g_mutex);
            g_shared.view = g_view;
            ++g_shared.revision;
        }

        void Run(const Request& request, Value& code) {
            switch (request.kind) {
            case Request::Kind::Select: {
                const std::array<Value, 2> args{Value{request.id}, Value{static_cast<std::int32_t>(request.rank)}};
                code.Invoke("SelectPerk", args);
                spdlog::info("perk chart: picked perk {:08X} at rank {}", request.id, request.rank);
                g_dirty = true;
                break;
            }
            case Request::Kind::Sound: code.Invoke("PlaySound", std::array<Value, 1>{Value{request.sound.c_str()}}); break;
            case Request::Kind::PerkSound: code.Invoke("PlayPerkSound", std::array<Value, 1>{Value{request.id}}); break;
            case Request::Kind::StopPerkSound: code.Invoke("StopPerkSound"); break;
            case Request::Kind::RankInfo: {
                Value info;
                const std::array<Value, 2> args{Value{request.id}, Value{static_cast<double>(request.rank)}};
                code.Invoke("GetPerkInfoByRank", &info, args);
                g_view.infoId = request.id;
                g_view.infoRank = request.rank;
                g_view.info = info.IsString() ? Plain(info.GetString()) : std::string{};
                std::lock_guard lock(g_mutex);
                g_shared.view.infoId = g_view.infoId;
                g_shared.view.infoRank = g_view.infoRank;
                g_shared.view.info = g_view.info;
                ++g_shared.revision;
                break;
            }
            case Request::Kind::Close: code.Invoke("CloseMenu"); break;
            case Request::Kind::Hint: pull::PressHotkey(request.provider, request.hint); break;
            }
        }

        // The stock movie's under-layer: plates and Vault Boys on a clip over the hidden Menu_mc.
        Value Root(RE::IMenu& menu) {
            Value root;
            menu.menuObj.GetMember("parent", &root);
            return root;
        }

        void CreateHolder(RE::IMenu& menu) {
            Value root = Root(menu);
            if (!root.IsDisplayObject()) return;
            auto& movie = *menu.uiMovie;
            movie.CreateObject(&g_holder, "flash.display.MovieClip");
            movie.CreateObject(&g_plates, "flash.display.Shape");
            movie.CreateObject(&g_back.clip, "flash.display.MovieClip");
            movie.CreateObject(&g_shades, "flash.display.Shape");
            movie.CreateObject(&g_art, "flash.display.MovieClip");
            movie.CreateObject(&g_over.clip, "flash.display.MovieClip");
            for (auto* part : {&g_holder, &g_plates, &g_back.clip, &g_shades, &g_art, &g_over.clip})
                if (!part->IsDisplayObject()) return;
            g_holder.SetMember("mouseEnabled", Value{false});
            g_holder.SetMember("mouseChildren", Value{false});
            // PerkGrid's Overlay_mc: multiplied over the poster and its Vault Boys at 0.67.
            g_over.clip.SetMember("blendMode", Value{"multiply"});
            g_over.clip.SetMember("alpha", Value{0.671875});
            for (auto* part : {&g_plates, &g_back.clip, &g_shades, &g_art, &g_over.clip}) g_holder.Invoke("addChild", nullptr, part, 1);
            g_back.clip.SetMember("visible", Value{false});
            g_over.clip.SetMember("visible", Value{false});
            root.Invoke("addChild", nullptr, &g_holder, 1);

            // Available perks are washed out (PerkGrid.UnavailableFilter: AdjustColor saturation -51, brightness 67,
            // contrast -48), with the movie's own fl.motion.AdjustColor.
            Value adjust, matrix, filter;
            movie.CreateObject(&adjust, "fl.motion.AdjustColor");
            if (!adjust.IsObject()) return;
            adjust.SetMember("hue", Value{0});
            adjust.SetMember("saturation", Value{-51});
            adjust.SetMember("brightness", Value{67});
            adjust.SetMember("contrast", Value{-48});
            if (!adjust.Invoke("CalculateFinalFlatArray", &matrix) || !matrix.IsArray()) return;
            movie.CreateObject(&filter, "flash.filters.ColorMatrixFilter", &matrix, 1);
            if (!filter.IsObject()) return;
            movie.CreateArray(&g_wash);
            g_wash.PushBack(filter);
        }

        // The poster's textures load once the stock grid has its own (onTexturesRegistered / its loaders done).
        void LoadPoster(RE::IMenu& menu) {
            if (g_back.halves[0].IsDisplayObject()) return;
            Value grid, background;
            if (!menu.menuObj.GetMember("GridView_mc", &grid) || !grid.IsObject() || !grid.GetMember("Background_mc", &background) ||
                Int(background, "numChildren") < 2)
                return;
            const auto load = [&](Poster& poster, const std::array<const char*, 2>& urls) {
                for (std::size_t i = 0; i < 2; ++i) {
                    Value request;
                    const Value url{urls[i]};
                    menu.uiMovie->CreateObject(&request, "flash.net.URLRequest", &url, 1);
                    menu.uiMovie->CreateObject(&poster.halves[i], "flash.display.Loader");
                    if (!poster.halves[i].IsDisplayObject()) return;
                    poster.halves[i].Invoke("load", nullptr, &request, 1);
                    poster.clip.Invoke("addChild", nullptr, &poster.halves[i], 1);
                }
            };
            load(g_back, {"img://GridTop", "img://GridBottom"});
            load(g_over, {"img://OverlayTop", "img://OverlayBottom"});
        }

        // Each half scales to the poster's 2048 width; the bottom one starts at TOP_HEIGHT.
        void SizePoster(Poster& poster) {
            for (std::size_t i = 0; i < 2; ++i) {
                Value info;
                // A half LoadPoster has not made yet (no stock grid, or its textures not in) is undefined.
                if (poster.sized[i] || !poster.halves[i].IsDisplayObject() || !poster.halves[i].GetMember("contentLoaderInfo", &info) ||
                    !info.IsObject())
                    continue;
                const double width = Number(info, "width");
                if (Number(info, "bytesTotal") <= 0 || Number(info, "bytesLoaded") < Number(info, "bytesTotal") || width <= 0) continue;
                const Value scale{poster::kWidth / width};
                poster.halves[i].SetMember("scaleX", scale);
                poster.halves[i].SetMember("scaleY", scale);
                poster.halves[i].SetMember("y", Value{i == 0 ? 0.0 : static_cast<double>(poster::kTop)});
                poster.sized[i] = true;
            }
        }

        void Lease(RE::IMenu& menu) {
            if (std::exchange(g_leased, true)) return;
            menu.menuObj.SetMember("visible", Value{false});
            CreateHolder(menu);
            spdlog::info("perk chart: native {} style over {}", static_cast<int>(style::Family()), kMenu);
        }

        void ColorTransform(Value& clip, double r, double g, double b, double a) {
            Value transform, color;
            if (!clip.GetMember("transform", &transform) || !transform.GetMember("colorTransform", &color) || !color.IsObject()) return;
            color.SetMember("redMultiplier", Value{r});
            color.SetMember("greenMultiplier", Value{g});
            color.SetMember("blueMultiplier", Value{b});
            color.SetMember("alphaMultiplier", Value{a});
            transform.SetMember("colorTransform", color);
        }

        // The timeline a Vault Boy plays on: a chart symbol itself, a loaded SWF's root (the Loader's content).
        Value Timeline(Value& clip) {
            Value content;
            return clip.GetMember("content", &content) && content.IsDisplayObject() ? content : clip;
        }

        // PerkGrid.SetVBAnimState on the clip and its child clips: frame 1 still, frame 2 still, or playing from 2.
        void Animate(Value& clip, Art state) {
            const auto apply = [&](Value& target) {
                const Value frame{state == Art::Unavailable || Number(target, "totalFrames", 1) <= 1 ? 1 : 2};
                target.Invoke(state == Art::Owned ? "gotoAndPlay" : "gotoAndStop", nullptr, &frame, 1);
            };
            Value root = Timeline(clip);
            apply(root);
            const int count = Int(root, "numChildren");
            for (int i = 0; i < count; ++i) {
                Value child;
                const Value index{i};
                if (root.Invoke("getChildAt", &child, &index, 1) && child.HasMember("totalFrames")) apply(child);
            }
        }

        // The SWF a perk without a chart symbol plays: its own, else the first in its rank chain that names one.
        std::string PerkSwf(std::uint32_t id) {
            for (const auto* perk = RE::TESForm::GetFormByID<RE::BGSPerk>(id); perk; perk = perk->nextPerk)
                if (!perk->swfFile.empty()) return perk->swfFile.c_str();
            return {};
        }

        Clip* ClipFor(RE::IMenu& menu, std::uint32_t id) {
            if (const auto found = g_clips.find(id); found != g_clips.end()) return &found->second;
            Clip made;
            menu.uiMovie->CreateObject(&made.clip, std::format("PerkClip{:x}", id).c_str());
            if (!made.clip.IsDisplayObject()) {
                made.url = PerkSwf(id);
                if (!made.url.empty()) {
                    Value request;
                    const Value url{made.url.c_str()};
                    menu.uiMovie->CreateObject(&request, "flash.net.URLRequest", &url, 1);
                    menu.uiMovie->CreateObject(&made.clip, "flash.display.Loader");
                    if (made.clip.IsDisplayObject()) made.clip.Invoke("load", nullptr, &request, 1);
                    spdlog::info("perk chart: perk {:08X} plays {}", id, made.url);
                }
            }
            if (!made.clip.IsDisplayObject()) {
                made.url.clear();
                menu.uiMovie->CreateObject(&made.clip, "DefaultBoy");
            }
            if (!made.clip.IsDisplayObject()) return nullptr;
            made.clip.SetMember("visible", Value{false});
            g_art.Invoke("addChild", nullptr, &made.clip, 1);
            return &g_clips.emplace(id, std::move(made)).first->second;
        }

        // The art's extent: the cell frame (PerkAnimHolder.border) of a chart symbol, a loaded SWF's stage.
        bool Measure(Clip& clip) {
            if (clip.bounds[2] > 0 && clip.bounds[3] > 0) return true;
            if (!clip.url.empty()) {
                Value info;
                if (!clip.clip.GetMember("contentLoaderInfo", &info) || !info.IsObject() || Number(info, "bytesTotal") <= 0 ||
                    Number(info, "bytesLoaded") < Number(info, "bytesTotal"))
                    return false;
                clip.bounds = {0, 0, Number(info, "width"), Number(info, "height")};
            } else {
                Value border, bounds;
                const bool framed = clip.clip.GetMember("border", &border) && border.IsDisplayObject();
                Value& of = framed ? border : clip.clip;
                if (!of.Invoke("getBounds", &bounds, &clip.clip, 1) || !bounds.IsObject()) return false;
                clip.bounds = {Number(bounds, "x"), Number(bounds, "y"), Number(bounds, "width"), Number(bounds, "height")};
            }
            return clip.bounds[2] > 0 && clip.bounds[3] > 0;
        }

        template <class Local>
        void Fill(Value& shape, const std::vector<Plate>& plates, const Local& local) {
            Value graphics;
            if (!shape.GetMember("graphics", &graphics) || !graphics.IsObject()) return;
            graphics.Invoke("clear");
            for (const auto& plate : plates) {
                const auto box = plate.points.empty() ? local(plate.box) : std::nullopt;
                if (!box && plate.points.empty()) continue;
                const std::uint32_t rgb = (plate.color & 0xFF) << 16 | (plate.color >> 8 & 0xFF) << 8 | (plate.color >> 16 & 0xFF);
                graphics.Invoke("beginFill", std::array<Value, 2>{Value{rgb}, Value{(plate.color >> 24) / 255.0}});
                if (box) graphics.Invoke("drawRect", std::array<Value, 4>{Value{(*box)[0]}, Value{(*box)[1]}, Value{(*box)[2]}, Value{(*box)[3]}});
                const char* step = "moveTo";
                for (const auto& [x, y] : plate.points) {
                    if (const auto at = local({x, y, x + 1, y + 1})) {
                        graphics.Invoke(step, std::array<Value, 2>{Value{(*at)[0]}, Value{(*at)[1]}});
                        step = "lineTo";
                    }
                }
                graphics.Invoke("endFill");
            }
        }

        void ApplyLayer(RE::IMenu& menu, const Layer& layer, Value& code) {
            if (!g_holder.IsDisplayObject()) return;
            const auto rect = menu.uiMovie->GetVisibleFrameRect();
            const std::array visible{rect.x1, rect.y1, rect.x2, rect.y2};
            Value transform, matrix;
            if (!g_holder.GetMember("transform", &transform) || !transform.GetMember("concatenatedMatrix", &matrix) || !matrix.IsObject()) return;
            const std::array parent{Number(matrix, "a", 1), Number(matrix, "d", 1), Number(matrix, "tx"), Number(matrix, "ty")};
            const auto local = [&](const std::array<float, 4>& box) { return ToLocal(box, visible, layer.screenW, layer.screenH, parent); };

            if (layer.plates != g_drawnPlates) Fill(g_plates, g_drawnPlates = layer.plates, local);
            if (layer.shades != g_drawnShades) Fill(g_shades, g_drawnShades = layer.shades, local);

            const auto posterBox = layer.poster ? local(*layer.poster) : std::nullopt;
            if (posterBox) LoadPoster(menu);
            for (auto* poster : {&g_back, &g_over}) {
                poster->clip.SetMember("visible", Value{posterBox.has_value()});
                if (!posterBox) continue;
                SizePoster(*poster);
                poster->clip.SetMember("x", Value{(*posterBox)[0]});
                poster->clip.SetMember("y", Value{(*posterBox)[1]});
                poster->clip.SetMember("scaleX", Value{(*posterBox)[2] / poster::kWidth});
                poster->clip.SetMember("scaleY", Value{(*posterBox)[3] / poster::kHeight});
            }

            const auto family = style::Family();
            const bool monochrome = family == fusionui::modern::theme::Family::Fallout3 || family == fusionui::modern::theme::Family::NewVegas;
            std::vector<std::uint32_t> shown;
            for (const auto& art : layer.art) {
                auto* clip = ClipFor(menu, art.id);
                const auto box = local(art.box);
                if (!clip || !box || !Measure(*clip)) continue;
                const auto place = FitArt(*box, clip->bounds);
                if (!place) continue;
                if (clip->state != art.state || clip->tint != art.tint) {
                    if (clip->state != art.state) Animate(clip->clip, art.state);
                    const bool tinted = TintsArt(clip->url, monochrome);
                    const auto channel = [&](int shift) { return tinted ? (art.tint >> shift & 0xFF) / 255.0 : 1.0; };
                    const bool washed = art.state == Art::Available;
                    if (washed && g_wash.IsArray()) clip->clip.SetMember("filters", g_wash);
                    else {
                        Value none;
                        menu.uiMovie->CreateArray(&none);
                        clip->clip.SetMember("filters", none);
                    }
                    // Without the movie's AdjustColor a lighter alpha stands in for the wash.
                    ColorTransform(clip->clip, channel(0), channel(8), channel(16), washed && !g_wash.IsArray() ? 0.55 : 1.0);
                    clip->state = art.state;
                    clip->tint = art.tint;
                }
                // PerkGrid.onPerkSelectionAnimUpdate: an owned selection says its perk sound again at each loop's end.
                if (art.selected && art.state == Art::Owned) {
                    Value timeline = Timeline(clip->clip);
                    const int frame = Int(timeline, "currentFrame"), last = Int(timeline, "totalFrames");
                    if (last > 1 && frame == last && clip->lastFrame != last) code.Invoke("PlayPerkSound", std::array<Value, 1>{Value{art.id}});
                    clip->lastFrame = frame;
                }
                clip->clip.SetMember("x", Value{place->x});
                clip->clip.SetMember("y", Value{place->y});
                clip->clip.SetMember("scaleX", Value{place->scale});
                clip->clip.SetMember("scaleY", Value{place->scale});
                clip->clip.SetMember("visible", Value{true});
                shown.push_back(art.id);
            }
            for (auto& [id, clip] : g_clips)
                if (std::ranges::find(shown, id) == shown.end()) clip.clip.SetMember("visible", Value{false});
        }

        class Window final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                if (restart_.exchange(false)) state_ = {};
                {
                    std::lock_guard lock(g_mutex);
                    if (g_shared.revision != revision_) {
                        revision_ = g_shared.revision;
                        view_ = g_shared.view;
                    }
                }
                std::vector<Request> requests;
                Layer layer;
                fusionui::fo4::BeginMenu("##fusionhud-perk-chart", 0.0F, fusionui::fo4::kFo76Stage);
                Menu(view_, state_, requests, layer);
                fusionui::fo4::EndMenu();
                std::lock_guard lock(g_mutex);
                g_shared.requests.insert(g_shared.requests.end(), std::make_move_iterator(requests.begin()), std::make_move_iterator(requests.end()));
                g_shared.layer = std::move(layer);
            }

            // Main thread: the next frame starts a new menu's state.
            void Restart() { restart_ = true; }

        private:
            std::uint64_t revision_{};
            View view_;
            State state_;
            std::atomic<bool> restart_{};
        };
        Window g_window;

        void Release(RE::IMenu* menu) {
            fusionui::Close(g_window);
            g_opener = {};
            if (!std::exchange(g_leased, false)) return;
            g_clips.clear();
            g_drawnPlates.clear();
            if (menu && menu->menuObj.IsObject()) {
                if (Value root = Root(*menu); root.IsDisplayObject() && g_holder.IsDisplayObject()) root.Invoke("removeChild", nullptr, &g_holder, 1);
                menu->menuObj.SetMember("visible", Value{true});
            }
            g_holder = g_plates = g_shades = g_art = g_wash = Value{};
            g_back = {};
            g_over = {};
            g_drawnShades.clear();
            spdlog::info("perk chart: {} handed back to its movie", kMenu);
        }

        void Reset() {
            Release(g_menu);
            g_menu = nullptr;
            g_skip = false;
            g_dirty = true;
            g_view = {};
            std::lock_guard lock(g_mutex);
            g_shared.requests.clear();
            g_shared.layer = {};
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject() || !menu.uiMovie;
                if (g_skip) return;
                g_window.Restart();
                g_view.texts = ReadTexts();
            }
            if (g_skip) return;
            // Tales' perk cards hide the chart (menuCanBeVisible) for their own movie; it stays theirs.
            if (!menu.menuCanBeVisible || menurefs::IsOpen(RE::BSFixedString{kTalesMenus[0]})) {
                Release(&menu);
                return;
            }
            Value code;
            if (!menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject()) return;
            Lease(menu);

            std::vector<Request> requests;
            Layer layer;
            {
                std::lock_guard lock(g_mutex);
                requests = std::exchange(g_shared.requests, {});
                layer = g_shared.layer;
            }
            for (const auto& request : requests) Run(request, code);
            if (const auto now = Clock::now(); g_dirty || now >= g_nextRebuild) {
                g_dirty = false;
                g_nextRebuild = now + kRebuildInterval;
                Rebuild(menu, code);
            }
            ApplyLayer(menu, layer, code);

            if (Blocked()) {
                fusionui::Close(g_window);
                g_opener = {};
                return;
            }
            if (g_opener.Step(g_window) == Opener::State::Failed) {
                spdlog::warn("perk chart: FusionUI could not open the chart; using the stock one");
                Release(&menu);
                g_skip = true;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_window), g_opener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceLevelUp(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_window, {.name = "FusionHUDPerkChart", .modal = true, .pausesGame = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::LevelUpMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceLevelUp);
        spdlog::info("perk chart: hooked to LevelUpMenu ([PerkChart] bEnabled)");
    }
}
