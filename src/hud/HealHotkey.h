#pragma once
// A provider can claim the key briefly through FUSIONHUD_Provider::healBlocked (Tales while fishing).

#include <optional>
#include <string>

namespace fusionhud::heal {
    // `at` is steady-clock seconds. Any thread.
    struct Use {
        std::string name;
        int left{};
        double at{};
    };
    std::optional<Use> LastUse();
    void Install();
    void BeforeLoad();
    void AfterLoad();
}
