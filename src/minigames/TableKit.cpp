#include "minigames/TableKit.h"
#include "fusionui/Texture.h"
#include "fusionui/fo76/Theme.h"
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_map>

namespace fusionhud::minigames::table {
using namespace menuparts;

namespace {
ID3D11Device* g_device{};
std::filesystem::path g_root;
// Render thread only. A path that failed stays empty, so a missing file is tried once.
std::unordered_map<std::string, fusionui::Texture> g_textures;

constexpr std::array<const char*, 6> kSuitGlyphs{"", "H", "S", "D", "C", "*"};
}

void Begin(ID3D11Device* device, const std::filesystem::path& dataRoot)
{
    g_device = device;
    g_root = dataRoot;
}

void Release()
{
    for (auto& [path, texture] : g_textures) texture.Release();
    g_textures.clear();
}

ImTextureID Image(std::string_view path, float* aspect)
{
    if (path.empty() || !g_device) return ImTextureID{};
    auto [found, inserted] = g_textures.try_emplace(std::string(path));
    if (inserted)
        if (auto texture = fusionui::LoadDds(g_device, g_root / std::filesystem::path(std::string(path)))) found->second = *texture;
    if (!found->second) return ImTextureID{};
    if (aspect) *aspect = static_cast<float>(found->second.width) / static_cast<float>(std::max(found->second.height, 1));
    return found->second.Id();
}

std::string RankName(int rank)
{
    switch (rank) {
    case 1: return "A";
    case 12: return "J";
    case 13: return "Q";
    case 14: return "K";
    case 15: return fusionhud::i18n::Text("$FusionHUD_Joker", "Joker");
    default: return std::to_string(rank);
    }
}

std::string SuitName(int suit)
{
    switch (std::clamp(suit, 0, 5)) {
    case 1: return fusionhud::i18n::Text("$FusionHUD_Hearts", "Hearts");
    case 2: return fusionhud::i18n::Text("$FusionHUD_Spades", "Spades");
    case 3: return fusionhud::i18n::Text("$FusionHUD_Diamonds", "Diamonds");
    case 4: return fusionhud::i18n::Text("$FusionHUD_Clubs", "Clubs");
    case 5: return fusionhud::i18n::Text("$FusionHUD_Joker", "Joker");
    default: return {};
    }
}

void Card(float x, float y, float w, const CardFace& card, CardLook look, bool ring, float alpha)
{
    const float h = CardHeight(w);
    const auto ink = fusionui::fo76::theme::MenuInk();
    const auto& path = look == CardLook::Face ? card.face : card.back;
    if (const auto image = Image(path)) {
        kit::Canvas()->AddImage(image, At(x, y), At(x + w, y + h), {0, 0}, {1, 1}, IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)));
    } else {
        Box(x, y, w, h, Fade(IM_COL32(18, 18, 18, 255), alpha));
        kit::Canvas()->AddRect(At(x, y), At(x + w, y + h), Fade(ink, alpha), Px(3), 0, Px(1.5F));
        if (look == CardLook::Face) {
            const bool red = card.suit == 1 || card.suit == 3;
            const auto color = Fade(red ? IM_COL32(230, 90, 70, 255) : ink, alpha);
            Text(x + 5, y + 4, w * 0.24F, RankName(card.rank), color, Align::Left, true);
            Text(x + w / 2, y + h / 2 - w * 0.18F, w * 0.32F, kSuitGlyphs[static_cast<std::size_t>(std::clamp(card.suit, 0, 5))], color, Align::Center, true);
        } else {
            for (float inset = 6; inset < w / 2; inset += 6)
                kit::Canvas()->AddRect(At(x + inset, y + inset), At(x + w - inset, y + h - inset), Fade(ink, 0.25F * alpha), 0, 0, Px(1));
        }
    }
    if (ring) kit::Canvas()->AddRect(At(x - 3, y - 3), At(x + w + 3, y + h + 3), ink, Px(4), 0, Px(2.5F));
}

void Chips(float x, float y, int amount, ImU32 ink)
{
    if (amount <= 0) return;
    const int stack = std::clamp(amount / 25 + 1, 1, 6);
    for (int i = 0; i < stack; ++i) {
        const float cy = y - static_cast<float>(i) * 4;
        kit::Canvas()->AddEllipseFilled(At(x, cy), {Px(16), Px(7)}, IM_COL32(150, 30, 30, 255));
        kit::Canvas()->AddEllipse(At(x, cy), {Px(16), Px(7)}, ink, 0, 0, Px(1.5F));
    }
    const float top = y - static_cast<float>(stack - 1) * 4;
    Text(x, top - 8, 12, std::to_string(amount), IM_COL32(255, 255, 255, 255), Align::Center, true);
}

void InfoBox(float x, float y, std::span<const InfoRow> rows, ImU32 ink)
{
    constexpr float kWidth = 300, kPitch = 30;
    const float height = 16 + kPitch * static_cast<float>(rows.size());
    frames::Panel(x, y - height, kWidth, height, ink, true);
    float rowY = y - height + 8;
    for (const auto& row : rows) {
        const float textY = TextTop(rowY, kPitch, 18);
        Text(x + 14, textY, 18, row.label, ink, Align::Left, true);
        Text(x + kWidth - 14, textY, 18, row.value, ink, Align::Right, true);
        rowY += kPitch;
    }
}

bool Pressed(ImGuiKey key, ImGuiKey pad)
{
    return (key != ImGuiKey_None && ImGui::IsKeyPressed(key, false)) || (pad != ImGuiKey_None && ImGui::IsKeyPressed(pad, false));
}
}
