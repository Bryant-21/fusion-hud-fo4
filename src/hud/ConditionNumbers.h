#pragma once
#include "fusionframework/Config.h"

namespace fusionhud::settings {
    inline const char* ConditionAlignment(const fusionframework::config::Document& doc) {
        const auto value = doc.GetString("PipboyList", "sConditionNumberAlign", "center");
        return value == "left" ? "left" : value == "right" ? "right" : "center";
    }
}
