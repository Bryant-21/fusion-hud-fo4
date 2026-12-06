#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fusionhud::skyrim {
struct Node {
    std::string name, description;
    float x{}, y{};
    std::vector<std::uint32_t> children;
    int rank{}, maxRank{};
    float requiredSkill{};
    bool eligible{};
};
struct Skill {
    std::string name, description;
    float value{}, base{}, experience{}, threshold{};
    int legendary{};
    bool canMakeLegendary{};
    std::vector<Node> nodes;  // node 0 is the root (no perk)
};
struct Character {
    int level{};
    float experience{}, threshold{};
    int perkPoints{}, pendingLevelUps{};
};
struct Data {
    Character character;
    std::vector<Skill> skills;
};

enum class Screen { LevelUp, Skills, Tree };
enum { kHealth = 0, kMagicka = 1, kStamina = 2 };  // B21NF_ATTRIBUTE_*

struct State {
    Screen screen{};
    int skill{};
    int attribute{kHealth};
    int node = -1;    // the tree's selected node, -1 picks a first one
    bool fromList{};  // the tree's Back returns to the list instead of closing
    bool confirmLegendary{};
};

struct Intent {
    int attribute = -1;
    int perk = -1;
    bool legendary{};
    bool close{};
};

// `armed`: input counts (not the press that opened it); `busy`: a submit is still settling, nothing new is offered.
Intent Draw(const Data& data, State& state, bool armed, bool busy);
}
