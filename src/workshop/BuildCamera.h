#pragma once

namespace RE { class TESObjectREFR; }

namespace fusionhud::workshop::camera {
bool Install();
void Reset();
void BeforeSave();
bool Toggle();
bool Overhead();
bool IsActive();
bool ToggleControls();
bool MenuControlsActive();
void UseCameraControls();
}
