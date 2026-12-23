#pragma once
#include "hud/DamageNumbersState.h"

#include <vector>

namespace fusionhud::damage {
struct Number {
    Point world;
    int value;
    bool bonus;
    bool resisted;
    float age;
    std::uint32_t id;
};

void Install();
void SetEnabled(bool enabled);
bool Enabled();
void Clear();
// Any thread.
std::vector<Number> Numbers();
}
