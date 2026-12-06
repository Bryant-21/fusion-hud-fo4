#pragma once
#include "sleepwait/core/SleepWait.h"

#include <string>

namespace fusionhud::sleepwait {
    // The day dial above the menu ([SleepWait] sDayDial): Auto is the full face on Starfield and the half dial elsewhere.
    enum class Dial { Auto, Half, Full, Off };

    struct View {
        bool sleeping = false;
        bool waiting = false;
        float now = 12.0F;
        float anchor = 12.0F;  // the day strip's left edge: now, or where the wait began
        int waitHours = 0;
        int remaining = 0;
        std::string date;
        DayLight light;
        Dial dial = Dial::Auto;
    };

    enum class Outcome { None, Accept, Cancel };

    Outcome Menu(const View& view, Picker& picker);
}
