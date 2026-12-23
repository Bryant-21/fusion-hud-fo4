#pragma once
// Blueprints and RECENT ride in Fusion HUD's co-save.
namespace F4SE { class SerializationInterface; }

namespace fusionhud::workshop::modify {
    // kGameDataReady, after workshop::Install.
    void Install();
    void Tick(float seconds);
    void BeforeLoad();
    void BeforeSave();
    void Save(const F4SE::SerializationInterface* serial);
    // True when the record was Modify's (blueprints 'WBPS', recent builds 'WRCT').
    bool LoadRecord(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
    void Revert();
    // The undo history's size from [Workshop] bUndo, as each workshop visit starts it.
    void RecordUndo();
    // Each workshop visit's start: the menu may have been turned off since the effects were last set.
    void SyncSessionEffects();
}
