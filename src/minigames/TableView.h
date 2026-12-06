#pragma once
// Drawn from Legends' session snapshot (B21LegendsMinigamesAPI.h); returns what the player did for the client to send.
#include <nlohmann/json.hpp>

#include <array>
#include <string>

namespace fusionhud::minigames::view {
struct Intent {
    int action{};  // B21LOTW_MG_ACT_*, 0 none
    int a{}, b{}, c{}, d{};
    bool leave{};
};

struct State {
    int hand{}, target{}, row{}, spot{};
    enum class Pick { Hand, Play, Disband } pick = Pick::Hand;
    std::array<std::size_t, 3> shownStops{};
    float spin{};          // seconds of reel spin left
    std::string notice;
    float noticeAge{};
    int lastAction{};
};

// `refused`: the action Draw returned last frame was not allowed.
Intent Draw(const nlohmann::json& session, State& state, float deltaSeconds, bool armed, bool refused);
}
