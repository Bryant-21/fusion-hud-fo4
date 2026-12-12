#pragma once
// The values characters have for BodySlide's morphs, and the meshes made with them. Main thread.
#include "looks/core/BodyMorphs.h"

#include <unordered_map>

namespace RE {
    class Actor;
    namespace BSScript {
        class IVirtualMachine;
    }
}
namespace F4SE {
    class SerializationInterface;
}

namespace fusionhud::looks::body::morphs {
    // kGameDataReady.
    void Install();

    // Not with LooksMenu, which morphs bodies itself, nor in power armour.
    bool CanMorph(const RE::Actor& actor);
    const MorphSliders& Sliders();

    // The functions of the BodyGen script, for other mods. None with LooksMenu, which has them.
    bool RegisterScript(RE::BSScript::IVirtualMachine* vm);

    // Of the character's sex.
    MorphValues ValuesOf(const RE::Actor& actor);
    // The 3D changes with Show.
    void SetValues(const RE::Actor& actor, MorphValues values);
    void Show(RE::Actor& actor);

    struct Body {
        std::string actor;  // form text
        MorphRecord record;
    };
    using Bodies = std::unordered_map<std::uint32_t, Body>;
    Bodies All();
    void Restore(const Bodies& bodies);
    // The woman's values, if she has any, for the player who becomes her.
    void Adopt(RE::Actor& player, const RE::Actor& woman);

    // Record 'MRPH' version 1 in Fusion HUD's co-save: EncodeMorphs' text.
    inline constexpr std::uint32_t kCosaveRecord = 'MRPH';
    void Save(const F4SE::SerializationInterface* serial);
    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void Revert();
    void AfterLoad();
}
