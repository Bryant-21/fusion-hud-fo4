#pragma once

#include "hud/CompassRelationRules.h"
#include <cstdint>

namespace fusionhud::compass {
void Install();
void Configure(Options options);
// Sample thread.
void SampleTeam();
const char* MarkerLook(std::uint32_t handle);
}
