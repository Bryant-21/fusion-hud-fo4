#pragma once
// Without FusionPapyrus (or an older one) every call answers "nothing set".
#include <cstdint>
#include <string>
#include <vector>

namespace fusionhud::fnvui::data {
    std::string LoadScreenTexture(std::uint32_t loadScreen);  // "" for none
    std::string MapMarkerIcon(std::uint32_t markerRef);       // "" for none
    std::uint32_t MapMarkerReputation(std::uint32_t markerRef);  // the converted REPU's fame ActorValue; 0 for none
    std::int32_t DisabledControlsHudFlags();                  // -1: never set
    std::vector<std::uint32_t> RefMapMarkers();

    // A texture the engine streams (archives included), as BSTextureDB::Demand loads it; `path` is a New Vegas path
    // under Data\Textures. Null when it does not load. Named after its path, so Scaleform's img:// can find it.
    RE::NiPointer<RE::NiTexture> DemandTexture(const std::string& path);
}
