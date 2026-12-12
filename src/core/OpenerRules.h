#pragma once

namespace fusionhud::opener {
    enum class State { Open, Pending, Failed };

    // Opener's waiting, with FusionUI's IsOpen and Open passed in (`ask` false: the request was refused). A refusal is
    // asked again: a modal closing this frame (a message box over a menu) gives up focus only when its queued close runs,
    // so the menu under it was refused for that frame. An accepted open is asked again too: a close queued before it can
    // run after it, and waiting on that lost open held a message box back for the whole wait. Failed stays Failed, still
    // asking, so a caller that steps on (the message boxes' stock fallback) does not flicker.
    struct Retry {
        static constexpr int kWaitFrames = 30;
        int frames{};

        template <class Ask>
        State Step(bool open, Ask&& ask) {
            if (open) {
                *this = {};
                return State::Open;
            }
            ask();
            if (frames < kWaitFrames) {
                ++frames;
                return State::Pending;
            }
            return State::Failed;
        }
    };
}
