#pragma once
#include <string>

namespace fusionhud::namecase {
    // UTF-8 in capitals for every script that has them. The engine's names and the C locale's toupper cover ASCII alone.
    std::string Upper(const std::string& text);
}
