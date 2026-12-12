#pragma once
#include <array>

namespace fusionhud::looks::framing {
    // Frames of plain third person before stepping in: the game's own camera idle may still be starting.
    inline constexpr int kSettleFrames = 30;

    struct Scene {
        bool editsPlayer = false;
        bool seated = false;       // the mirror, barber and surgeon frame a seated player themselves
        bool thirdPerson = false;
    };

    constexpr int SettledFrames(const Scene& scene, int frames) {
        return scene.editsPlayer && !scene.seated && scene.thirdPerson ? frames + 1 : 0;
    }

    struct Pose {
        std::array<std::array<float, 3>, 3> rotate{};  // rows: the camera's axes in the player's space
        std::array<float, 3> translate{};
    };

    // Fallout4.esm's ElevatorFaceCamera shot, from the head's place so that a crouched player is framed too.
    constexpr Pose FacePose(const std::array<float, 3>& head) {
        return {{{{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}}}, {head[0], head[1] + 50.7F, head[2] + 0.9F}};
    }

    // Fallout4.esm's ElevatorBodyCamera shot.
    constexpr Pose BodyPose() {
        return {{{{-1, 0, 0}, {0, -0.999655F, 0.026251F}, {0, 0.026251F, 0.999655F}}}, {1.0F, 124.85F, 84.88F}};
    }
}
