#pragma once
#include "core/PadQuery.h"

#include <functional>
#include <string>

namespace fusionhud::lists::typing {
    using Target = padquery::Target;
    using Changed = std::function<void(const std::string& text, bool done)>;

    void Start(Target target, std::string text, Changed changed);
    void ExpectPad(Target target);
    void Stop(Target target);
    bool Active(Target target);
    void OnShortcut(Target target, std::function<bool()> open);
    void Install();
}
