#pragma once
#include "hud/Providers.h"

namespace fusionhud::vendors {
    struct Service {
        std::string owner;
        std::string label;
    };

    inline Service Find(const void* vendor, std::string_view owner = {}) {
        if (!vendor) return {};
        for (const auto& entry : providers::Snapshot()) {
            if ((!owner.empty() && owner != entry.name) || !entry.provider.openVendorService) continue;
            const auto label = providers::Call<&FUSIONHUD_Provider::vendorServiceLabel>(entry, "vendorServiceLabel", vendor);
            if (label && *label && **label) return {entry.name, *label};
        }
        return {};
    }

    inline void Open(const void* vendor, std::string_view owner) {
        if (!vendor || owner.empty()) return;
        for (const auto& entry : providers::Snapshot()) {
            if (entry.name != owner) continue;
            providers::Call<&FUSIONHUD_Provider::openVendorService>(entry, "openVendorService", vendor);
            return;
        }
    }
}
