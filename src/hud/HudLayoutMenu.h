#pragma once

namespace fusionhud::hudlayoutmenu {
void Register();
// Any thread; opens on the main thread.
void Open();
bool Editing();
}
