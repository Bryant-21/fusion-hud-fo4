#pragma once
// The stock FavoritesMenu stays open underneath as the input and lifecycle host with its movie hidden; the engine's own
// useQuickkey uses a slot. The wheel layout keeps sWheels named wheels whose slots swap into the engine's quickkeys
// (co-save record 'FWHL'; wheel 1 starts with the slots the standard layout shows).
#include <cstdint>

namespace F4SE {
    class SerializationInterface;
}

namespace fusionhud::favorites {
    inline constexpr std::uint32_t kWheelsRecord = 'FWHL';
    inline constexpr std::uint32_t kWheelsVersion = 1;
    // Each wheel's pairs (a right-hand weapon and a left-hand item in one slot), with any number of wheels.
    inline constexpr std::uint32_t kPairsRecord = 'FCMB';
    inline constexpr std::uint32_t kPairsVersion = 1;
    // Fusion HUD's co-save callbacks (pipboy/NewItems.cpp owns the registration) for the wheels' names, slots and pairs.
    void SaveWheels(const F4SE::SerializationInterface* serial);
    void LoadWheels(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void LoadPairs(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void RevertWheels();

    // kGameDataReady: wraps FavoritesMenu's factory, routes its input and registers the overlay.
    void Install();
    // kPreLoadGame.
    void BeforeLoad();
    void AfterLoad();
}
