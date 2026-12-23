#pragma once
#include <optional>
#include <string>

namespace RE { class ButtonEvent; }

// Snap / Collide / Free placement modes for every workshop, in the stock menu and in ours.
namespace fusionhud::workshop::placement {
    // The engine hooks. At PostLoad, so a provider's own IsLocationValid or snap-collector detour, installed at data
    // ready, wraps ours and can still refuse a spot our mode allows.
    void InstallChecks();
    // The workshop watch, at data ready.
    void Install();
    // Main thread, every workshop menu frame.
    void Tick();
    // An object is being placed or held, so R / X cycle the mode instead of Scrap / Store.
    bool Cycling();
    // The workshop menu's button handler asks first, for both menus: true when the key was the mode key, press or release.
    bool TakeKey(const RE::ButtonEvent& button);
    // The next mode, with a HUD notice. The Options entry cycles whether or not an object is out.
    void Cycle();
    // The mode's name, empty outside a workshop or without the hooks.
    std::string ModeLabel();
    // The keyboard key's code and "Placement: <mode>" while Cycling().
    std::optional<std::pair<std::uint32_t, std::string>> Hint();
}
