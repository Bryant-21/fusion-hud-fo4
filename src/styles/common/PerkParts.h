#pragma once
#include "styles/common/MenuParts.h"
#include "styles/common/PerkChart.h"

#include <format>

namespace fusionhud::perks::parts {
    using namespace menuparts;

    struct Frame {
        const View& view;
        State& state;
        Layer& layer;
        ImU32 ink{};
        const Entry* selected{};
        std::vector<Slot> slots;
        std::vector<std::pair<int, std::array<float, 4>>> tabs;
        int hint = -1;
        const char* sound{};
        std::vector<std::array<float, 4>> covers;

        void Place(Cell cell, Rect box) { slots.push_back({cell, box.x, box.y, box.width, box.height}); }
        // A panel over the chart: the mouse there reaches no perk under it.
        void Cover(Rect box) { covers.push_back({box.x, box.y, box.width, box.height}); }
        void Backdrop(ImU32 color) {
            if (view.preview) kit::Canvas()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, color);
            else layer.plates.push_back({{0, 0, layer.screenW, layer.screenH}, color});
        }
        // FO4's poster textures in `box`; the desktop preview has no textures, so the style draws a stand-in.
        void Poster(Rect box) {
            if (!view.preview) layer.poster = Pixels(box);
        }
        void Shade(Rect box, ImU32 color) {
            if (view.preview) Box(box.x, box.y, box.width, box.height, color);
            else layer.shades.push_back({Pixels(box), color});
        }
        void Tab(int col, Rect box) { tabs.push_back({col, {box.x, box.y, box.width, box.height}}); }
        void TabKeys(float left, float right, float y, float size) const {
            const auto draw = [&](float x, std::string_view key, std::uint32_t pad) {
                if (fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD) fusionui::common::PadGlyph(kit::Canvas(), At(x, y), Px(size / 2), pad, ink);
                else Text(x, TextTop(y - size, size * 2, size, false), size, FamilyNow() == Family::Fallout76 ? std::format("{})", key) : std::string(key), ink, Align::Center, false);
            };
            draw(left, "Z", FUSIONUI_PAD_LT);
            draw(right, "C", FUSIONUI_PAD_RT);
        }
        static std::array<float, 4> Pixels(Rect box) {
            const auto a = At(box.x, box.y), b = At(box.x + box.width, box.y + box.height);
            return {a.x, a.y, b.x, b.y};
        }
        // A fill the stock movie draws under this frame, so the Vault Boys on it stay visible.
        void Plate(Rect box, ImU32 color) {
            if (view.preview) Box(box.x, box.y, box.width, box.height, color);
            else layer.plates.push_back({Pixels(box), color});
        }
        void Shape(std::span<const ImVec2> points, ImU32 color) {
            if (points.size() < 3) return;
            std::vector<ImVec2> pixels;
            for (const auto& p : points) pixels.push_back(At(p.x, p.y));
            if (view.preview) {
                kit::Canvas()->AddConcavePolyFilled(pixels.data(), static_cast<int>(pixels.size()), color);
                return;
            }
            perks::Plate plate{.color = color};
            for (const auto& p : pixels) plate.points.push_back({p.x, p.y});
            layer.plates.push_back(std::move(plate));
        }
        void Art(const Entry& entry, Rect box, ImU32 tint) {
            if (!view.preview) {
                layer.art.push_back({entry.id, Pixels(box), ArtOf(entry), tint, selected && selected->id == entry.id});
                return;
            }
            const auto ink = Fade(tint, entry.owned ? 1.0F : entry.available ? 0.6F : 0.3F);
            const float cx = box.x + box.width / 2, s = std::min(box.width, box.height);
            auto* canvas = kit::Canvas();
            canvas->AddCircle(At(cx, box.y + s * 0.34F), Px(s * 0.17F), ink, 24, Px(1.5F));
            canvas->PathArcTo(At(cx, box.y + s * 0.9F), Px(s * 0.3F), 3.14159F, 6.28318F, 16);
            canvas->PathStroke(ink, 0, Px(1.5F));
            Line(cx + s * 0.3F, box.y + s * 0.62F, cx + s * 0.4F, box.y + s * 0.42F, ink, 1.5F);
        }
    };

    // LevelUpMenu.UpdateSelectionText.
    struct Info {
        std::string name, text, requirements, notice;
        int stars{}, filled{};
        bool starOnOffer{};
    };
    inline Info InfoOf(const Frame& f) {
        Info info;
        const auto* entry = f.selected;
        if (!entry) return info;
        const auto& ranks = f.state.ranks;
        const bool browsed = ranks.viewing && f.view.infoId == entry->id && f.view.infoRank == ranks.RankIndex(*entry);
        auto parts = Split(browsed ? f.view.info : entry->description);
        info.name = entry->name;
        info.text = std::move(parts.text);
        if (entry->displayRank != entry->displayMaxRank || ranks.viewing) info.requirements = std::move(parts.requirements);
        if (f.state.confirming) info.notice = f.view.texts.confirm;
        else if (ImGui::GetTime() < f.state.errorUntil) info.notice = f.view.texts.lowRequirements;
        if (entry->displayMaxRank > 1) {
            info.stars = entry->displayMaxRank;
            info.filled = ranks.Filled(*entry);
            info.starOnOffer = !ranks.viewing && entry->available && f.view.points > 0;
        }
        return info;
    }

    inline void StarGlyph(float cx, float cy, float radius, Star star, ImU32 ink) {
        std::array<ImVec2, 10> points;
        for (int i = 0; i < 10; ++i) {
            const float angle = -1.5708F + static_cast<float>(i) * 0.6283F;
            const float r = i % 2 == 0 ? radius : radius * 0.45F;
            points[static_cast<std::size_t>(i)] = At(cx + std::cos(angle) * r, cy + std::sin(angle) * r);
        }
        auto* canvas = kit::Canvas();
        if (star == Star::Empty) {
            canvas->AddPolyline(points.data(), 10, Fade(ink, 0.6F), ImDrawFlags_Closed, Px(1));
            return;
        }
        const float alpha = star == Star::Available ? 0.45F + 0.4F * static_cast<float>(0.5 + 0.5 * std::sin(ImGui::GetTime() * 5)) : 1.0F;
        canvas->AddConcavePolyFilled(points.data(), 10, Fade(ink, alpha));
    }
    inline void StarRow(float cx, float cy, float radius, int count, int filled, bool onOffer, ImU32 ink) {
        const float pitch = radius * 2.3F;
        for (int i = 0; i < count; ++i)
            StarGlyph(cx + (static_cast<float>(i) - (count - 1) / 2.0F) * pitch, cy, radius, StarAt(i, filled, onOffer, 1), ink);
    }

    inline void ScreenTitle(float x, float top, float height, std::string_view title, ImU32 ink) {
        const bool gold = FamilyNow() == Family::Fallout76;
        const auto color = gold ? Fade(fusionui::fo76::theme::Hud(fusionui::fo76::theme::Gold), static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) : ink;
        Text(x, TextTop(top, height, 24), 24, Caption(std::string(title)), color, Align::Left, true);
    }

    enum Hint { HintChoose, HintClose, HintPrev, HintNext, HintProvider };  // HintProvider + i: view.hints[i]
    // ACCEPT / CHOOSE (N), CLOSE, PREV RANK, NEXT RANK (LevelUpMenu.SetButtons), then the providers' hints.
    inline int HintBar(Frame& f, ImU32 ink) {
        const auto& t = f.view.texts;
        const bool confirming = f.state.confirming;
        const auto choose = confirming ? Caption(t.accept) : std::format("{} ({})", Caption(t.choose), f.view.points);
        const auto close = Caption(t.close), prev = Caption(t.prevRank), next = Caption(t.nextRank);
        std::vector<fusionui::fo4::Hint> hints;
        if (confirming || f.view.points > 0)
            hints.push_back({FUSIONUI_PAD_A, "Enter", choose.c_str(), confirming || ChooseEnabled(f.selected, f.view.points, f.state.ranks)});
        hints.push_back({FUSIONUI_PAD_B, "Tab", close.c_str()});
        hints.push_back({FUSIONUI_PAD_LB, "Ctrl", prev.c_str(), f.state.ranks.CanPrev(f.selected)});
        hints.push_back({FUSIONUI_PAD_RB, "Alt", next.c_str(), f.state.ranks.CanNext(f.selected)});
        const int stock = static_cast<int>(hints.size());
        const bool gamepad = fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
        std::vector<std::string> labels;
        labels.reserve(f.view.hints.size());
        for (const auto& hint : f.view.hints) {
            labels.push_back(Caption(gamepad && hint.hold > 0 ? t.hold + " " + hint.label : hint.label));
            hints.push_back({hint.pad, hint.key.c_str(), labels.back().c_str(), hint.enabled && !confirming});
        }
        const int clicked = ScreenHints(hints, ink);
        if (clicked < 0) return -1;
        if (clicked >= stock) return HintProvider + (clicked - stock);
        return clicked + (stock == 4 ? 0 : 1);
    }

    void Fo4Chart(Frame& f);
    void Fo76Cards(Frame& f);
    void SkyrimTrees(Frame& f);
    void StarfieldSkills(Frame& f);
    void ClassicList(Frame& f);
}
