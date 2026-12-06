#pragma once

namespace fusionhud::inputhandlers {
    // Edits land just before the game's next walk of the handlers array.
    void Register(RE::BSInputEventUser* user);
    void RegisterFront(RE::BSInputEventUser* user);
    void RegisterBefore(RE::BSInputEventUser* user, RE::BSInputEventUser* before, const char* missing);
}
