#pragma once
// No engine types: the style page (styles/common/Looks.cpp) draws a View and returns Actions; the main thread
// (looks/LooksMenu.cpp) turns each Action into the stock codeobj calls.
#include <array>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace fusionhud::looks {
    // LooksMenuUtils::EditMode: Game.ShowRaceMenu's mode. Haircut is the barber, BodyMod the surgeon.
    enum class EditMode : std::uint8_t { Chargen, Remake, Haircut, BodyMod };

    enum class Tab : std::uint8_t { Presets, Face, Hair, Body, Extras };

    // The codeobj's feature kinds (GetFeatureData / GetStepperMax): what a Choose action picks from.
    enum class Feature : std::uint8_t { Hair, HairColor, Beard, Eyes, Extras, SkinTone, Morphs };

    // BGSHeadPart::HeadPartType values a region can edit (FacialBoneRegions[].headPart).
    enum class HeadPart : std::int8_t { None = -1, Eyes = 2, Hair = 3, FacialHair = 4, Teeth = 8 };

    inline constexpr std::uint32_t kNoRegion = 0xFFFFFFFF;

    // One GetFeatureData row: the engine's localised text ("$None" / "$Default" already resolved) and whether it is on.
    struct Entry {
        std::string text;
        bool applied = false;
        std::uint32_t color = 0;  // hair colour / skin tone swatch in IM_COL32 order (0xAABBGGRR); alpha 0: none
    };

    struct Choices {
        std::vector<Entry> entries;
        int selected = -1;
    };

    // One sculpt axis of a region (FacialBoneRegions[].axisArray). `slider` axes go through ChangeBoneRegionMorphSlider,
    // the others through ChangeBoneRegionAxis; both take `axis` and a value in [-1, 1].
    struct Axis {
        std::uint32_t button = 0;  // the movie's ControlAxes: 0 move X, 1 move Y, 2 slide Z, 3 rotate, 6 scale
        std::uint32_t axis = 0;    // BGSCharacterMorph::Axis
        bool slider = false;
        float value = 0.0F;
    };

    // One facial bone region (FacialBoneRegions[actor][i]).
    struct Region {
        std::uint32_t id = kNoRegion;
        std::string name;
        std::uint32_t banterFlavor = 0;
        std::vector<Axis> axes;
        int presetCount = 0;
        int presetIndex = -1;
        float presetIntensity = -1.0F;  // -1: none or unsupported
        bool presetsSupportIntensity = false;
        bool customization = false;  // presets are a face-part customization group (lip, eye, cheek colour ...), not a morph group
        std::string presetGroup;
        HeadPart headPart = HeadPart::None;
    };

    // One face extra (scar, dirt, paint ...): intensity 0 is not applied; an applied on/off-only extra reads 1.
    struct Extra {
        std::string name;
        float intensity = 0.0F;
        int colorCount = 0;               // 0 / 1: no colour choice
        std::uint32_t color = 0;          // the palette index (GetDetailColor / SetDetailColor)
        std::vector<std::uint32_t> palette;  // colorCount swatches in IM_COL32 order; alpha 0: no colour form
    };

    struct ExtraGroup {
        std::string name;
        std::vector<Extra> entries;
    };

    // Weight as the weight triangle shows it: a point in [0, 1]^2 (ComputeWeightPoint / ConvertWeightToTriangleCoord).
    struct WeightPoint {
        float x = 0.0F, y = 0.0F;
    };

    struct View {
        EditMode editMode = EditMode::Chargen;
        Tab tab = Tab::Presets;
        bool female = false;
        bool canChangeSex = false;  // Chargen only (the movie's AllowChangeSex)
        bool spouseSwap = false;    // V111: ChangeSex swaps the edited actor (player / spouse), not the sex
        std::string race;
        std::vector<std::string> characterPresets;  // the race's preset NPCs (characterPresetCount)
        int characterPreset = -1;                   // GetLastCharacterPreset
        std::vector<std::string> savedPresets;      // preset files under LooksPresets/
        Choices hair, hairColor, beard, eyes, skinTone;
        std::vector<ExtraGroup> extras;
        std::vector<Region> regions;
        std::uint32_t hoveredRegion = kNoRegion;   // the engine's pick under the cursor
        std::uint32_t selectedRegion = kNoRegion;  // the page's region; region-dependent calls use this one
        Choices regionPresets;                     // morph presets / customization entries of selectedRegion
        bool sculpting = false;
        WeightPoint weight;
        std::string name;
        bool wantsName = false;      // an alternate start asks for a name
        bool loading = false;        // menuObj.loading: FaceGen is regenerating
        bool enableControls = true;  // menuObj.enableControls
        bool dirty = false;          // menuObj.dirty
        bool gamepadConnected = false;  // LooksMenu::ShouldHandleEvent then drops mouse moves: no stock right-drag turn
        bool confirmReady() const { return !loading && enableControls; }
    };

    // Randomize's parts, in the order they apply.
    namespace part {
        enum : std::uint32_t {
            kCharacterPreset = 1u << 0,
            kHair = 1u << 1,
            kBeard = 1u << 2,
            kEyes = 1u << 3,
            kHairColor = 1u << 4,
            kSkinTone = 1u << 5,
            kMorphs = 1u << 6,
            kCustomization = 1u << 7,
            kSculpt = 1u << 8,
            kExtras = 1u << 9,
            kWeight = 1u << 10,
            kAll = (1u << 11) - 1,
        };
    }
    using Parts = std::uint32_t;

    namespace action {
        struct SetTab { Tab tab; };
        struct SelectCharacterPreset { int index; };  // CommitCharacterPresetChange
        // Hair / Beard / Eyes: head part; HairColor; SkinTone; Morphs: the selected region's preset or customization entry.
        struct Choose { Feature feature; int index; };
        struct SetIntensity { float value; };  // the selected region's preset intensity, 0.01-1
        // Extras: intensity 0 clears. preview: the engine's single temporary detail (the hover look); intensity 0 drops it.
        struct SetExtra { int group; int index; float intensity; bool preview = false; };
        struct SetExtraColor { int group; int index; std::uint32_t color; };  // color: a palette index
        struct ClearExtras {};
        struct Hover { float x, y; };  // back-buffer pixels over the 3D area: MoveSculptCursor
        struct SelectRegion { std::uint32_t id; };
        // MoveHead, or MoveAroundBody on the Body tab, at the stock mouse speeds: a drag in back-buffer pixels, right / down
        // positive. Only drags the stock handler does not turn with itself: it already turns on the right stick, and on a
        // right drag while no gamepad is connected.
        struct Turn { float yaw, pitch; };
        struct Sculpting { bool active; };   // SetSculptMode around a drag, with its undo / save point
        struct SculptAxis { std::uint32_t region; std::uint32_t axis; bool slider; float value; };
        struct SetWeight { WeightPoint point; };
        struct CommitName { std::string name; };
        struct ChangeSex {};
        struct Randomize { Parts parts; bool wild = false; };
        struct SavePreset { std::string name; };
        struct LoadPreset { std::string name; };
        struct DeletePreset { std::string name; };
        struct Undo {};
        struct Confirm {};
        struct Cancel {};
    }

    using Action = std::variant<action::SetTab, action::SelectCharacterPreset, action::Choose, action::SetIntensity, action::SetExtra,
                                action::SetExtraColor, action::ClearExtras, action::Hover, action::SelectRegion, action::Turn, action::Sculpting,
                                action::SculptAxis, action::SetWeight, action::CommitName, action::ChangeSex, action::Randomize,
                                action::SavePreset, action::LoadPreset, action::DeletePreset, action::Undo, action::Confirm, action::Cancel>;

    // A form by plugin and plugin-local id, with its index in the chargen list as the fallback when the plugin is gone.
    struct FormRef {
        std::string plugin;
        std::uint32_t id = 0;
        int index = -1;
        bool empty() const { return plugin.empty() && index < 0; }
    };

    struct Preset {
        FormRef race;
        bool female = false;
        struct HeadPartRef {
            int type = 0;  // BGSHeadPart::HeadPartType
            FormRef form;
        };
        std::vector<HeadPartRef> headParts;  // unique types only
        FormRef hairColor;
        FormRef complexion;
        struct Morph {
            std::uint32_t key = 0;  // slider / preset unique id (morphSliderValues)
            float value = 0.0F;
        };
        std::vector<Morph> morphs;
        struct RegionTransform {
            std::uint32_t region = 0;  // facialBoneRegionSliderValues
            std::array<float, 3> position{}, rotation{}, scale{};  // BGSCharacterMorph::Transform: three NiPoint3
        };
        std::vector<RegionTransform> regions;
        std::array<float, 5> bodyMorphs{};  // head, upper torso, arms, lower torso, legs
        std::array<float, 3> weight{};      // thin, muscular, fat
        struct Tint {
            std::uint32_t id = 0;     // template entry unique id (idLink)
            int value = 0;            // 0-100
            std::uint32_t color = 0;  // palette entries only
            int swatch = -1;
        };
        std::vector<Tint> tints;
    };
}
