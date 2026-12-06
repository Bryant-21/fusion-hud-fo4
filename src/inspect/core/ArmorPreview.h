#pragma once
// An armor's preview is its world model, but the worn model is the ARMA in its addon list whose index matches the
// instance's addon index (OMOD property 7), so a mod that only changes that index previews as the stock item.
#include <cstdint>
#include <span>

namespace fusionhud::inspect::core {
    // `Entry` is TESObjectARMO::ArmorAddon: { index, armorAddon }. Null keeps the stock preview: the instance's index is
    // the armor's own, or it picks the same addon as the armor's own index, or no addon carries it.
    template <class Entry>
    auto SwappedAddon(std::span<const Entry> addons, std::uint16_t armorIndex, std::uint16_t instanceIndex) {
        using Addon = decltype(addons.front().armorAddon);
        // The last match, as ExamineMenu::ShowCurrent3D picks the attach point model.
        const auto pick = [&](std::uint16_t index) {
            Addon found{};
            for (const auto& entry : addons)
                if (entry.index == index) found = entry.armorAddon;
            return found;
        };
        if (instanceIndex == armorIndex) return Addon{};
        const auto worn = pick(instanceIndex);
        return worn != pick(armorIndex) ? worn : Addon{};
    }
}
