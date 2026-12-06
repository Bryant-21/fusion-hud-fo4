#pragma once
namespace RE {
    class ExamineMenu;
}

namespace fusionhud::inspect::rename {
    bool CanRename(RE::ExamineMenu& menu);
    void Start();
    void Install();
}
