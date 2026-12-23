#pragma once
// Main thread.
#include "looks/core/BodyRecords.h"

#include <map>

namespace RE {
    class Actor;
    class BGSHeadPart;
    class TESNPC;
}
namespace F4SE {
    class SerializationInterface;
}

namespace fusionhud::looks::body {
    // kGameDataReady.
    void Install();

    // An address inside a game function, and whether the instruction there calls `target`.
    std::uintptr_t Site(REL::VariantID function, std::ptrdiff_t og, std::ptrdiff_t ae);
    bool Calls(std::uintptr_t site, std::uintptr_t target);

    // Its DLL, which works on characters even without its plugin.
    bool LooksMenuRuns();
    // Its menu too.
    bool LooksMenuInstalled();
    bool CbbeInstalled();

    bool CanUndress(const RE::Actor& actor);
    bool Undressed();
    // Hides what the actor wears without unequipping it: nothing reaches the inventory or the save.
    void Undress(RE::Actor& actor);
    void Dress();

    void Rebuild(const RE::TESNPC& npc);

    struct SkinChoice {
        std::string id, name;
    };
    std::vector<SkinChoice> SkinChoices(const RE::TESNPC& npc);
    // Any thread.
    bool HasSkin(const RE::TESNPC& npc, std::string_view id);
    struct EyeChoice {
        RE::BGSHeadPart* part;
        std::string name;
    };
    std::vector<EyeChoice> EyeChoices(const RE::TESNPC& npc);
    std::string SkinOf(const RE::TESNPC& npc);
    // An empty id takes the skin off. The 3D changes with the next rebuild.
    void SetSkin(RE::TESNPC& npc, const std::string& id);
    // Any thread.
    bool WearsSkinFace(const RE::TESNPC& npc);
    // Any thread. A race's own head, with its own skin painted on: the character's makeup and face shapes are for a human one.
    bool WearsWholeHead(const RE::TESNPC& npc);

    bool HasOrigins();
    std::string OriginOf(const RE::TESNPC& npc);
    const origins::Look* OriginLook(const RE::TESNPC& npc);
    // An empty key takes it off; the same key again fits what the character has put on since. Without `tone` the tone
    // stays. The 3D changes with the next rebuild.
    void SetOrigin(RE::TESNPC& npc, const std::string& key, std::optional<origins::Tone> tone = {});
    std::vector<RE::BGSHeadPart*> OriginParts(const RE::TESNPC& npc, int type, const std::vector<RE::BGSHeadPart*>& list);
    void Refit(const RE::TESNPC& npc, Preset& preset);
    // Those of the character's race included, unless `listed`.
    origins::Parts PartsOf(const RE::TESNPC& npc, bool listed = false);
    void SetParts(RE::TESNPC& npc, const origins::Parts& parts);
    // -1 for none.
    int HeadOf(const RE::TESNPC& npc);
    std::uint32_t WearHead(RE::TESNPC& npc, std::size_t head);

    // Changes entries in place: FaceGen reads the arrays on its own thread. `add`: an entry the character lacks is added.
    void WriteTint(RE::TESNPC& npc, std::uint16_t id, std::uint32_t color, std::optional<float> value, bool add);

    bool CanShape(const RE::Actor& actor);
    Sliders SlidersOf(const RE::TESNPC& npc);
    // The 3D changes with the next rebuild.
    void SetSliders(RE::TESNPC& npc, const RE::Actor& actor, const Sliders& sliders);

    struct OverlayChoice {
        std::string id;
        OverlayEntry entry;
    };
    bool CanOverlay();
    std::vector<OverlayChoice> OverlayChoices(const RE::TESNPC& npc);
    // Of the character's sex. The 3D changes with the next rebuild.
    std::vector<PlacedOverlay> OverlaysOf(const RE::TESNPC& npc);
    void SetOverlays(const RE::TESNPC& npc, std::vector<PlacedOverlay> overlays);
    // A script's, of either sex, each with its handle. Of the actor alone, if others share its NPC; none unless CanOverlay.
    std::vector<PlacedOverlay> OverlaysOf(const RE::Actor& actor, bool female);
    // The handle of the last, -1 for none.
    int SetOverlays(const RE::Actor& actor, bool female, std::vector<PlacedOverlay> overlays);
    bool IsOverlay(std::string_view id, bool female);
    void ClearOverlays();
    void RebuildOverlays(RE::Actor& actor);
    // Shows changed colours, places and sizes without a rebuild.
    void TuneOverlays(const RE::TESNPC& npc);

    using Records = std::map<std::uint32_t, Record>;
    const Records& All();
    // Gives a character whose skin is off the body `record` holds, its face already being the one that goes with it.
    void Adopt(RE::TESNPC& npc, const RE::Actor& actor, const Record& record);
    void Restore(const Records& records);

    // Record 'BODY' version 1 in Fusion HUD's co-save: Encode's text.
    inline constexpr std::uint32_t kCosaveRecord = 'BODY';
    void Save(const F4SE::SerializationInterface* serial);
    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void Revert();
    void AfterLoad();
}
