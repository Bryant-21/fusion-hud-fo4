#pragma once
#include "hud/RequirementRows.h"
#include "fusionui/screens/Inventory.h"
#if __has_include("fusionui/screens/RequirementCells.h")
#include "fusionui/screens/RequirementCells.h"
#include "hud/ItemIcons.h"
#endif
#include <iterator>

namespace fusionhud::inspect {
    using RequirementList = std::vector<fusionui::screens::StatRow>;

    inline RequirementList RequirementStats(const std::vector<pull::RequirementRow>& rows) {
        RequirementList stats;
        for (const auto& source : rows) {
            auto& row = stats.emplace_back();
            row.label = source.label;
#if __has_include("fusionui/screens/RequirementCells.h")
            std::string encoded(fusionui::requirements::prefix);
            bool valid = true;
#endif
            for (const auto& cell : source.cells) {
                if (!row.value.empty()) row.value += "  ";
                row.value += cell.text;
                if (cell.unmet) row.value += " (!)";
#if __has_include("fusionui/screens/RequirementCells.h")
                auto runs = cell.icon.empty() || cell.value.empty() ? itemicons::Runs{} : itemicons::Find(cell.icon, 64).runs;
                if (runs.empty() && !cell.value.empty() && !cell.fallbackIcon.empty())
                    runs = itemicons::Find(cell.fallbackIcon, 64).runs;
                valid = valid && fusionui::requirements::Append(encoded, runs.empty() ? cell.text : cell.value, cell.unmet, runs);
#endif
            }
#if __has_include("fusionui/screens/RequirementCells.h")
            if (valid) row.valueIcon = std::move(encoded);
#endif
        }
        return stats;
    }

    inline void PrependRequirements(fusionui::screens::Item& item, RequirementList rows) {
        item.stats.insert(item.stats.begin(), std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    }
}
