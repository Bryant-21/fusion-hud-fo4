#include "fusionframework/icons/RenderRules.h"
#include "core/InventoryArt.h"
#include "inspect/core/Card.h"
#include <cassert>

int main(int argc, char** argv) {
    using namespace fusionhud::inspect;
    namespace icons = fusionframework::icons;
    CardInput input{};
    input.kind = ItemKind::kOther;
    input.rows = {{}, {.text = " \t"}, {.text = "$wt", .value = "0.5"}, {.text = "Group", .value = "0"}};
    auto card = BuildCard(input);
    card.effects.push_back({"  ", 0, true});
    card.rows.push_back({.kind = RowKind::kAmmo, .value = "24"});
    fusionui::screens::Item item;
    ApplyCard(item, card, {});
    assert(item.description.empty() && item.weight == 0.5F);
    assert(item.stats.size() == 2 && item.stats[0].value == "0");
    assert(item.stats[1].labelIcon == "stat.ammo");

    const auto dir = argc > 1 ? argv[1] : "../FusionFramework/ui/assets/icons";
    const auto art = fusionhud::itemicons::LoadInventoryArt(dir, "fo76");
    assert(art.contains("item.type.ammo"));
    assert(art.contains("item.type.holotape"));
    const std::filesystem::path root(dir);
    std::ifstream json(root / "fo76.json");
    std::ostringstream index;
    index << json.rdbuf();
    const auto atlas = fusionui::kit::ParseIconAtlas(index.str());
    assert(atlas);
    std::ifstream dds(root / atlas->texture, std::ios::binary);
    std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>{dds}, {});
    auto image = fusionhud::images::DecodeDds(bytes);
    assert(image && image->width == atlas->width && image->height == atlas->height);
    const auto rect = atlas->icons.at("item.type.ammo").shape;
    const int left = std::lround(rect.u0 * image->width), top = std::lround(rect.v0 * image->height);
    std::array<int, 128 * 128> mask{};
    for (const auto& run : art.at("item.type.ammo"))
        std::fill_n(mask.begin() + 128 * run.y + run.x, run.length, run.alpha);
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
            assert(mask[y * 128 + x] == image->pixels[4 * ((top + y) * image->width + left + x) + 3]);
    assert(!fusionhud::images::DecodeDdsRegion(bytes, image->width, 0, 1, 1));
    assert(!fusionhud::images::DecodeDdsRegion(std::span(bytes).first(100), 0, 0, 1, 1));
    const auto ammo = icons::Downsample(art.at("item.type.ammo"), icons::kArmorIconSize);
    std::array<int, icons::kListIconSize> coverage{};
    for (const auto& run : ammo) {
        assert(run.y >= 0 && run.y < icons::kListIconSize);
        assert(run.x >= 0 && run.length > 0 && run.x + run.length <= icons::kListIconSize);
        coverage[run.y] += run.length;
    }
    assert(std::ranges::any_of(coverage, [](int n) { return n > 0; }));
    assert(fusionhud::itemicons::LoadInventoryArt(dir, "fo4").contains("item.type.ammo"));
    assert(fusionhud::itemicons::LoadInventoryArt("missing-atlas", "fo76").empty());
    icons::RenderedIcons cache;
    const icons::Triangle face{{{0, 0, 0}, {1, 0, 0}, {0, 1, 1}}};
    auto full = icons::Rasterize({face});
    auto list = icons::Downsample(full, icons::kWidth);
    assert(!list.empty());
    for (int i = 0; i < 70; ++i) cache.Done(std::to_string(i), full);
    assert(!cache.Wanted("0") && *cache.OnGrid("0", icons::kListIconSize) == list);
    assert(!cache.OnGrid("0", icons::kArmorIconSize) && cache.Wanted("0"));
}
