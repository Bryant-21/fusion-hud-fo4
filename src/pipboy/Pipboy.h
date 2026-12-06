#pragma once
#include <cstdint>

namespace fusionhud::pipboy {
    void Load();
    void Install();
    void BeforeLoad();
    void AfterLoad(bool newGame);
    std::uint32_t NewItems(std::uint32_t* out, std::uint32_t capacity);
}
