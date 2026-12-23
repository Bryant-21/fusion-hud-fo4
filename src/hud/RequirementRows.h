#pragma once
#include "fusionhud/Abi.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fusionhud::pull {
    struct RequirementCell {
        std::string text, value, icon;
        bool unmet;
        std::string fallbackIcon;
    };
    struct RequirementRow {
        std::string label;
        std::vector<RequirementCell> cells;
    };

    // Commit the row only after its provider returns successfully.
    template <class Call>
    void CollectRequirements(const FUSIONHUD_InspectSubject& subject, std::vector<RequirementRow>& rows, Call&& call) {
        auto card = subject;
        card.requirementTag = 0;
        card.requirementSink = nullptr;
        std::optional<RequirementRow> pending;
        const FUSIONHUD_RequirementSink sink{
            &pending, [](void* host, const char* label, const FUSIONHUD_RequirementCell* first,
                         const FUSIONHUD_RequirementCell* second) -> int32_t {
                auto& answer = *static_cast<std::optional<RequirementRow>*>(host);
                if (answer || !label || !*label || !first) return 0;
                RequirementRow row{label, {}};
                for (auto* cell : {first, second}) {
                    if (!cell) break;
                    if (!FUSIONHUD_HAS(FUSIONHUD_RequirementCell, cell, unmet) || !cell->text || !*cell->text) return 0;
                    row.cells.push_back({cell->text, cell->value ? cell->value : "", cell->icon ? cell->icon : "", cell->unmet != 0,
                                         FUSIONHUD_HAS(FUSIONHUD_RequirementCell, cell, fallbackIcon) && cell->fallbackIcon ? cell->fallbackIcon : ""});
                }
                answer = std::move(row);
                return 1;
            }};
        if (subject.object) {
            card.requirementTag = FUSIONHUD_REQUIREMENT_ROWS_V1;
            card.requirementSink = &sink;
        }
        call(card);
        if (pending) rows.push_back(std::move(*pending));
    }
}
