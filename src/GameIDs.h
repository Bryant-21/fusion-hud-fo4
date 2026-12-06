#pragma once

// Address Library IDs missing from upstream commonlibf4. OG IDs were bridged from the 1.10.155 PDB.
namespace fusionhud::ids {
    namespace ViewCaster {
        // ViewCasterBase::QActivatePickRef is what ActivateHandler::HandleEvent reads first.
        inline constexpr REL::VariantID Singleton{ 1261078, 4797738 };
        inline constexpr REL::VariantID QActivatePickRef{ 345895, 2219544 };
    }
    namespace Markers {
        // HUDFloatingQuestMarkers::UpdateFloatingQuestMarkers; AE inlines QuestMarker::SetCompassMarkerData (2220478) into it.
        inline constexpr REL::VariantID UpdateFloatingQuestMarkers{ 1041846, 2220476 };
        inline constexpr REL::VariantID SetCompassMarkerData{ 756668, 2220221 };
    }
    namespace Compass {
        // CalculateCompassMarkersFunctor::UpdateEnemyMarkers / ::CalculateCompassAngle, HUDMarkerUtils::
        // GetHostileEnemyMaxDistance and Actor::GetFactionFightReaction(Actor*).
        inline constexpr REL::VariantID UpdateEnemyMarkers{ 1005363, 2220618 };
        inline constexpr REL::VariantID CalculateCompassAngle{ 915287, 2220615 };
        inline constexpr REL::VariantID HostileEnemyMaxDistance{ 1475119, 2220612 };
        inline constexpr REL::VariantID FactionFightReaction{ 1417088, 2230089 };
    }
    namespace PipboyMenu {
        // s_CurrentTab[5]; OG located as s_CurrentPage+8 from PipboyMenu code, .data is unshifted 155->163.
        inline constexpr REL::VariantID CurrentTabPerPage{ 1506721, 4804317 };
        // PipboyMenu::Call (VTABLE::PipboyMenu[0] slot 1). OG from the 1.10.155 dev PDB, bridged to 1.10.163 by
        // .pdata index; cross-checked against an OG163 RTTI vtable dump of the same slot.
        inline constexpr REL::VariantID Call{ 160867, 4483005 };
        // s_StoredSelections int[7] and s_SortModePerTab uint32[7] (OG `StoredSelections` / `StoredSortMethods`).
        inline constexpr REL::VariantID StoredSelections{ 1126732, 2663704 };
        inline constexpr REL::VariantID SortModePerTab{ 782753, 4804267 };
        // PipboyInventoryData::PopulateComparisonInfoForSection(this, formType). OG 1.10.163 0xC0F980;
        // AE by bsim, confirmed on 1.11.240 0xB44F60 (same "%d" key and callers: Populate, equip ProcessEvent,
        // RepopulateItemCardOnSection).
        inline constexpr REL::VariantID PopulateComparisonInfoForSection{ 777739, 2225272 };
        // BSScaleformExternalTexture::SetTexture / ReleaseTexture: SetTexture registers the NiTexture with the image
        // loader under its name (img://<name>). OG 1.10.163 0x2114450 / 0x21143F0 (redb names); AE 1.11.240 0x1B1DE60 /
        // 0x1B1DDF0 (ReleaseTexture by bsim).
        inline constexpr REL::VariantID SetExternalTexture{ 119731, 2287494 };
        inline constexpr REL::VariantID ReleaseExternalTexture{ 651971, 2287493 };
    }
    // An empty NiTexture named for Scaleform's img:// and the BSGraphics::Texture behind it (Renderer::CreateEmptyTexture
    // (w, h)).
    namespace Renderer {
        inline constexpr REL::VariantID NiTextureCreateEmpty{ 1255534, 2270138 };
        inline constexpr REL::VariantID CreateEmptyTexture{ 1024513, 2276912 };
    }
    namespace PipboyInventoryUtils {
        // The workbench card's comparison rating (+3..-3) of two stat values.
        inline constexpr REL::VariantID GetComparisonDiff{ 1322834, 2225238 };
    }
    namespace Barter {
        // ContainerMenuBase::UpdateList_Helper.
        inline constexpr REL::VariantID UpdateInventoryRows{ 980079, 2222869 };
        // AiFormulas::GetBarterValue(float value, float barterSkill, bool playerSelling, TESObjectREFR* vendor): the
        // vendor's price multiplier; GamePlayFormulas::CalculateItemValue (reached by every barter row and trade) is
        // its only caller. OG 1.10.163 0x65CDC0, AE 1.11.240 0x6C9020.
        inline constexpr REL::VariantID GetBarterValue{ 984344, 2208969 };
    }
    namespace Inspect {
        // The generic ExamineMenu show(owner, invHandle, stackIndex, ...).
        inline constexpr REL::VariantID ShowInspectMenu{ 453340, 2223010 };
        // BGSInventoryInterface::SetPlayerHasTakenStack(const uint32_t& handleID, uint32_t stack): ~ExamineMenu's mark on a
        // featured stack. OG 1.10.163 0x1A3A70, AE 1.11.240 0x348190.
        inline constexpr REL::VariantID SetPlayerHasTakenStack{ 95528, 2194023 };
        // Interface3D::Renderer::RenderPrepassesAndMenus' (OG 0xae8110, AE 1.11.240 0xa3ce30) `call ImageSpaceManager::RenderEffect`
        // with (EFFECT_VATS_TARGET, initial target, final target) when highlight effect == 1: OG +0x5FC, AE 1.11.240 +0x5BC.
        inline constexpr std::ptrdiff_t kRendererHighlightCallOg = 0x5FC;
        inline constexpr std::ptrdiff_t kRendererHighlightCallAe = 0x5BC;
        // ImageSpaceEffectVatsTarget::UpdateParams' `call SetPixelConstant` for row 1 (burst, vscan, brightness, scanline
        // frequency) and row 2 (colour r, g, b, 1): OG +0x114 / +0x13B, AE 1.11.240 +0x169 / +0x190.
        inline constexpr std::ptrdiff_t kVatsTargetRow1CallOg = 0x114;
        inline constexpr std::ptrdiff_t kVatsTargetRow1CallAe = 0x169;
        inline constexpr std::ptrdiff_t kVatsTargetRow2CallOg = 0x13B;
        inline constexpr std::ptrdiff_t kVatsTargetRow2CallAe = 0x190;
        // Row 0 (texel size x, y), which the outline kernel's taps are spaced by: OG +0xBB, AE 1.11.240 +0x110.
        inline constexpr std::ptrdiff_t kVatsTargetRow0CallOg = 0xBB;
        inline constexpr std::ptrdiff_t kVatsTargetRow0CallAe = 0x110;
    }
    // PipboyInventoryMenu::SetQuickkey (539741/2224159) calls SetQuickkeyItem then QueueBufferedGeometry on both runtimes;
    // their ids are its callees there.
    namespace Favorites {
        inline constexpr REL::VariantID CanFavorite{ 223895, 2248743 };
        // The BSTArray<uint32_t> stack-list overload.
        inline constexpr REL::VariantID SetQuickkeyItem{ 1405302, 2248747 };
        inline constexpr REL::VariantID QueueBufferedGeometry{ 687288, 2248748 };
        // InventoryInterface::Handle's constructor (owner, item index) and release.
        inline constexpr REL::VariantID ConstructHandle{ 948534, 2194008 };
        inline constexpr REL::VariantID ReleaseHandle{ 1214840, 2194007 };
    }
    namespace InventoryPreview {
        // Inventory3DManager's constructor/destructor.
        inline constexpr REL::VariantID Construct{ 544927, 2249082 };
        inline constexpr REL::VariantID Destroy{ 1035292, 2249083 };
        // Inventory3DManager::RotateModel(const NiPoint2&).
        inline constexpr REL::VariantID RotateModel{ 1210026, 2249111 };
        // nsInventory3DManager::CalcWorldBound(NiAVObject*, NiBound&).
        inline constexpr REL::VariantID CalcWorldBound{ 780608, 2249129 };
        // Inventory3DManager::SetupItemForDisplay's bound pass: the lambda it hands BSVisit::TraverseScenegraphGeometries
        // (OG 1.10.163 0x128F200, AE 1.11.240 0x1062410).
        inline constexpr REL::VariantID SetupBoundGeometry{ 591076, 2249154 };
    }
    namespace PipboyInventoryData {
        inline constexpr REL::VariantID GetItemIconID{ 1423768, 2225248 };
    }
    namespace QuickBoy {
        // UIUtils mouse picking.
        inline constexpr REL::VariantID SetScreenGeometry{ 1458975, 2249729 };
        inline constexpr REL::VariantID PickScreen{ 315374, 2249730 };
        // Item projection only.
        inline constexpr REL::VariantID DrawModel{ 917134, 2222570 };
        inline constexpr REL::VariantID GetWorldPointFromScreenPoint{ 1329675, 2222554 };
        // CommonLib's OG 662519 is DisablePipboyShader (1.10.163 0xC21420; Enable is 0xC21240). Hooking it left Enable
        // live on OG: scanlines and the small target.
        inline constexpr REL::VariantID EnablePipboyShader{ 157921, 2225484 };
    }
    namespace Workshop {
        // Live RootNode and the stock affordability query.
        inline constexpr REL::VariantID RootNode{ 1421138, 0, 4797365 };
        inline constexpr REL::VariantID GetAvailableCount{ 1583245, 2195156 };
        // OG takes a menu node plus stored-count output; AE takes a recipe, workshop, repair flag and count output.
        inline constexpr REL::VariantID BuildCount{ 1457076, 2195563 };
        inline constexpr REL::VariantID GetStoredItemCount{ 7829, 2194993 };
        inline constexpr REL::VariantID UpdateRequirements{ 931840, 2225003 };
        inline constexpr REL::VariantID CreateNewReference{ 1042671, 2195118 };
        // CommonLib's AE id for Workshop::ToggleEditMode (2195130) is the workshop shader-colour helper beside it, so
        // it never left edit mode on AE. 2195138 flips bEditMode and destroys or creates the ghost on 1.11.221 and
        // 1.11.240, matching 155 20B090; OG 163 is 20B0A0.
        inline constexpr REL::VariantID ToggleEditMode{ 1243386, 2195138 };
        inline constexpr REL::VariantID GetBudgetFraction{ 1282871, 2194881 };
        inline constexpr REL::VariantID CancelActiveEdit{ 1160715, 2195151 };
        // Workshop::UpdateItemPositions(): MakeReferenceStatic on what CancelActiveEdit queued. JobListManager::
        // ActorAndCellUpdates runs it only while Workshop::QEnabled (155 1EEF70, OG 163 1EEF80, AE 240 37DF60).
        inline constexpr REL::VariantID UpdateItemPositions{ 920562, 2194901 };
        inline constexpr REL::VariantID ResetWorkshopInput{ 1078490, 2224988 };
        inline constexpr REL::VariantID GetWorkshopPickRef{ 706207, 2225011 };
        inline constexpr REL::VariantID HasActiveEditItem{ 549397, 2195149 };
        inline constexpr REL::VariantID NewItemMode{ 1206052, 2195218 };
        inline constexpr REL::VariantID RequestStorePlacementItem{ 494312, 4477212 };
        inline constexpr REL::VariantID IsPlacementItemWire{ 1285369, 2195221 };
        // While a wire is held, Workshop::Update snaps its end to hCurrentPowerConnection (the connector in view) when it
        // differs from hFirstPowerConnection (where the wire started).
        inline constexpr REL::VariantID CurrentPowerConnection{ 518280, 0, 4797239 };
        inline constexpr REL::VariantID FirstPowerConnection{ 1418848, 0, 4797240 };
        inline constexpr REL::VariantID ItemNeedsRepair{ 773277, 2195056 };
        inline constexpr REL::VariantID ItemCanBeRepaired{ 1305012, 2225019 };
        inline constexpr REL::VariantID RequestRepairItem{ 974466, 2195196 };
        // BSTextureDB::Demand(const char*, NiPointer<NiTexture>&, bool, bool, uint32_t, bool, bool, bool), as
        // TerminalMenu::SetDisplayImage calls it.
        inline constexpr REL::VariantID DemandTexture{ 1118864, 2274877 };
        // BSTextureDB::ExistsIn(const char*): PrepareName(path, "textures\\"), then the texture archives
        // (BSTextureStreamer::ExistsIn), the texture cache and SDirectory2 (loose files and other archives). OG 1.10.163
        // 0x1C97190 (redb name, PDB 155 0x1C97180); AE 1.11.240 0x17A46D0, the same three calls, called from
        // TESWaterSystem::AddWater on the water's environment map as OG's.
        inline constexpr REL::VariantID TextureExists{ 421736, 2274881 };
        // BGSConstructibleObject::GetMenuArt, the RecipeMenuArtMap lookup (155 2E7E20, OG 163 2E7E30; AE 240 42BAA0 picks
        // each workshop bar model with it).
        inline constexpr REL::VariantID GetMenuArt{ 1025891, 2197315 };
        // Workshop::WorkshopCanScrapRef(const TESObjectREFR&, bool aIgnoreInventory).
        inline constexpr REL::VariantID WorkshopCanScrapRef{ 431436, 2194959 };
        // Workshop::CollectScrapRewards(const TESObjectREFR&, BSScrapArray<BSTTuple<TESBoundObject*, uint32_t>>&): what
        // ScrapReference gives for a ref (ForEachScrapRewardItem); nothing under FreeBuild. Read-only (155
        // 1F4B80, OG 163 1F4B90, AE 240 384A40).
        inline constexpr REL::VariantID CollectScrapRewards{ 1583041, 2194960 };
        // PlayerCharacter::bGodMode: CreateNewReference skips its material check for it (a provider's failing ghost).
        inline constexpr REL::VariantID GodMode{ 806706, 2698645 };
        // Each body read on 155, OG 163, AE 221 and AE 240. Workshop::UpdatePlacementItemTransl(const NiPoint3&,
        // const ContextData&), MakeReferenceStatic(TESObjectREFR&), fItemZRotation and ExternalPlacementStatus (byte; 1 is
        // VALID_PLACEMENT).
        inline constexpr REL::VariantID UpdatePlacementItemTransl{ 1087215, 2195136 };
        inline constexpr REL::VariantID MakeReferenceStatic{ 641794, 2195055 };
        inline constexpr REL::VariantID ItemZRotation{ 348358, 0, 4797155 };
        inline constexpr REL::VariantID ExternalPlacementStatus{ 365920, 0, 4797146 };
        // TESObjectREFR::AddLock() returns the new zeroed REFR_LOCK; RemoveLock() also marks the save change.
        inline constexpr REL::VariantID AddLock{ 1303717, 2202646 };
        inline constexpr REL::VariantID RemoveLock{ 944514, 2202647 };
        // The spend PlaceCurrentReference runs: BGSConstructibleObject::RefHasRequiredItems(TESObjectREFR&, BSScrapArray*,
        // bool), GiveSpareChangeToPlayer, then RemoveItemFromWorkshopContainers(TESBoundObject*, uint32_t) per used item and
        // RefillSharedWorkshopContainer(), from hSharedWorkshopContainer. The static RefHasRequiredItems(BSTArray*,
        // TESObjectREFR&, BSScrapArray*, bool) is the member without its recipe.
        inline constexpr REL::VariantID RefHasRequiredItems{ 691618, 2197323 };
        inline constexpr REL::VariantID RefHasRequiredItemsList{ 107365, 2197320 };
        inline constexpr REL::VariantID GiveSpareChangeToPlayer{ 1266109, 2223089 };
        inline constexpr REL::VariantID RemoveItemFromWorkshopContainers{ 804418, 2195117 };
        inline constexpr REL::VariantID RefillSharedWorkshopContainer{ 957664, 2194977 };
        inline constexpr REL::VariantID SharedWorkshopContainer{ 1083072, 0, 4797256 };
        // The workshop highlight, as `anonymous namespace'::SetHightlightedItem (155 1FC6E0) builds it:
        // VatsEffectControl::Enable(bool debug, bool depthTestMask), AddTarget(const BSTSmartPointer<VatsEffectTarget>&),
        // ClearTargets(), and VatsEffectTarget(NiAVObject*) and its destructor on a 0xA8 game-heap block. redb names AE
        // 2194796 the destructor; AE SetHightlightedItem calls it as the constructor. Targets is a BSTArray.
        inline constexpr REL::VariantID VatsEnable{ 499745, 2194803 };
        inline constexpr REL::VariantID VatsAddTarget{ 126855, 2194806 };
        inline constexpr REL::VariantID VatsClearTargets{ 1415367, 2194809 };
        // VatsEffectControl::Disable(bool clearTargets) (155 1E8290, OG 163 1E82A0, AE 240 378DE0): what
        // SetSelectedEditItem runs when the pick changes and ToggleEditMode when it enters edit mode.
        inline constexpr REL::VariantID VatsDisable{ 845361, 2194804 };
        inline constexpr REL::VariantID VatsTargetConstruct{ 820921, 2194796 };
        inline constexpr REL::VariantID VatsTargetDestroy{ 1073050, 2194797 };
        inline constexpr REL::VariantID VatsTargets{ 385501, 0, 4797095 };
    }
    // EvaluateSpeechChallengeText(TESTopicInfo* info, uint8 button, TESTopicInfo* response, TESQuest*) builds each
    // button's text and queues DialogueMenuUtils::SetButtonText: OG from redb (1.10.163 0x2c6520), AE 1.11.240 0x4168e0,
    // the only caller of DialogueMenuUtils::SetButtonText there (same prompt / sDialogResponse* body).
    namespace Dialogue {
        inline constexpr REL::VariantID EvaluateSpeechChallengeText{ 1351129, 2196828 };

        // DialogueMenuUtils::DialogueMessageData (1.10.155 PDB, 0x40): every dialogue UI message's data. "DialogueSetButtonText"
        // carries the button, its text, the check difficulty (0-7) and whether it was said (DialogueMenu::ProcessMessage
        // reads these offsets on OG and AE alike).
        struct MessageData {
            std::byte base[0x18];  // IUIMessageData
            std::uint8_t button;
            std::byte pad19[7];
            const char* text;  // BSStringT<char>
            std::uint32_t textLength, textCapacity;
            RE::BSFixedString action;
            std::uint8_t difficulty;
            bool said;
        };
        static_assert(offsetof(MessageData, text) == 0x20);
        static_assert(offsetof(MessageData, action) == 0x30);
        static_assert(offsetof(MessageData, difficulty) == 0x38);
    }
    // BookMenu::OnButtonEventRelease(const BSFixedString&) takes "Accept" (pick the book up, close) and "Cancel" (close);
    // AnimatePageFlip(bool next) turns the movie's page with the note sound. AL ids from redb on 1.10.163 and
    // 1.11.221 / 1.11.240.
    namespace Book {
        inline constexpr REL::VariantID OnButtonEventRelease{ 523667, 2248506 };
        inline constexpr REL::VariantID AnimatePageFlip{ 1370308, 2248513 };
        // BookMenu members after GameMenuBase (0xE0): spBookModel and bNote (1.10.155 PDB; AE AnimatePageFlip reads +0x12B).
        inline constexpr std::ptrdiff_t kBookModel = 0x118;
        inline constexpr std::ptrdiff_t kNote = 0x12B;
    }
    // Its health model keeps the enemy meter's target through combat.
    inline constexpr REL::VariantID HUDDataModelSingleton{ 910584, 2694613, 4801904 };

    struct HudTargetHealthState {
        std::byte eventsAndTimer[0x98];
        std::uint32_t targetHandle;
        bool hasTarget;
        std::byte padding[3];
        std::uint32_t targetType;

        [[nodiscard]] std::uint32_t DisplayedHandle() const noexcept { return hasTarget && targetType != 3 ? targetHandle : 0; }
    };
    static_assert(offsetof(HudTargetHealthState, targetHandle) == 0x98);
    static_assert(offsetof(HudTargetHealthState, hasTarget) == 0x9C);
    static_assert(offsetof(HudTargetHealthState, targetType) == 0xA0);

    struct HudDataModelState {
        std::byte precedingModels[0x5C0];
        HudTargetHealthState health;
    };
    static_assert(offsetof(HudDataModelState, health) == 0x5C0);
}

// MainMenu copies sMainMenuMusic into this BSStaticStringT<260> before LoadMovie, so changing the INI alone is too late.
namespace fusionhud::ids::MainMenu {
    inline constexpr REL::VariantID MusicFilename{ 252365, 2701635 };
    inline constexpr REL::VariantID SetStaticString260{ 54180, 2189014 };
}

namespace fusionhud::ids::ItemLocks {
    inline constexpr REL::VariantID FindNextUniqueID{ 651603, 2200945 };
    // BSTEventSource<UniqueIDChange>: a stack's ExtraUniqueID moved (container transfer, merge).
    inline constexpr REL::VariantID UniqueIDChangeSource{ 43761, 2201881 };
    // PipboyInventoryData::RepopulateItem(const BGSInventoryItem*): rebuilds one item's Pip-Boy rows.
    inline constexpr REL::VariantID RepopulateItem{ 1262242, 2225280 };
}

// OG bridged from 1.10.155 by .pdata index, NG/AE from 1.11.221; the model offsets verified on 1.10.155 and 1.11.221.
namespace fusionhud::ids::QuickLoot {
    inline constexpr REL::VariantID UpdateInventoryInterface{ 1259532, 2221646 };
    inline constexpr REL::VariantID TakeSelectedItem{ 1401485, 2221653 };
    inline constexpr REL::VariantID OnActivate{ 1283890, 2221649 };
    // HUDQuickContainerDataModel::PopulateItemList(BSTSmallArray<InventoryItemDisplayData, 5>&) and the per-row Flash data.
    inline constexpr REL::VariantID PopulateItemList{ 793418, 2221647 };
    inline constexpr REL::VariantID PopulateFlashData{ 651629, 2222614 };
    // InventoryUserUIInterfaceEntry's displayed count (merged stacks).
    inline constexpr REL::VariantID EntryCount{ 495310, 2222601 };
}

// Its other ids are QuickLoot::EntryCount and Favorites::ReleaseHandle (InventoryInterface::Handle's destructor).
namespace fusionhud::ids::AreaLoot {
    inline constexpr REL::VariantID ContainerMenu_TransferItem{ 552046, 2248607 };
    // InventoryInterface::Handle(const ObjectRefHandle&, TESBoundObject*).
    inline constexpr REL::VariantID InventoryHandle_ctor{ 1494676, 2194003 };
    inline constexpr REL::VariantID ExtraDataList_CompareForUI{ 744864, 2190100 };
    inline constexpr REL::VariantID InventoryUserUIUtils_IsValidItem{ 1567424, 2222621 };
}

// OG 1.10.163 / AE ids from redb; "AE inferred" ids come from sequential id order plus a matching decomp signature:
// re-check before relying on them. InitializeBoneRegions is CommonLib's RE::LooksMenu::LoadCharacterParameters;
// BGSChargenUtils instances / current index and RE::LooksMenu::currentRegionID / lastRegionID are CommonLib's too.
namespace fusionhud::ids::LooksMenu {
    inline constexpr REL::VariantID CommitCharacterPresetChange{ 36640, 2223352 };  // (LooksMenu*, uint preset)
    inline constexpr REL::VariantID ChangeHeadPart{ 1520095, 2223357 };             // (LooksMenu*, HeadPartType, uint) -> bool
    inline constexpr REL::VariantID ChangePresetIntensity{ 1240279, 2223358 };      // (LooksMenu*, uint region, float)
    inline constexpr REL::VariantID MoveAroundBody{ 639497, 2223361 };              // (LooksMenu*, float)
    inline constexpr REL::VariantID MoveHead{ 1423371, 2223362 };                   // (LooksMenu*, float dYaw, float dPitch)
    inline constexpr REL::VariantID MoveSculptCursor{ 187054, 2223363 };            // (LooksMenu*, float x, float y), back-buffer px
    inline constexpr REL::VariantID EditMode{ 1372328, 4803939 };          // uint32: 0 Chargen, 1 Remake, 2 Haircut, 3 BodyMod
    inline constexpr REL::VariantID Target1{ 56248, 4803940 };             // Actor*: the edited actor
    inline constexpr REL::VariantID Target2{ 275717, 4803941 };            // Actor*: the V111 spouse
    inline constexpr REL::VariantID PickFaceType{ 1129753, 4803951 };      // uint32: 0 none, 1 hair, 2 face, 3 eyes
    inline constexpr REL::VariantID PickedRegionMask{ 1376745, 2663654 };  // uint32, -1 = none
    inline constexpr REL::VariantID CursorLocation{ 210316, 2663658 };     // NiPoint2, back-buffer px
}
namespace fusionhud::ids::ChargenUtils {
    inline constexpr REL::VariantID GetWeight{ 948158, 2227272 };
    inline constexpr REL::VariantID SetWeight{ 243433, 2227273 };
    inline constexpr REL::VariantID ConvertWeightToTriangleCoord{ 1345474, 2227275 };
    inline constexpr REL::VariantID SetComplexion{ 319852, 2227285 };  // Chargen / Remake only
}
// SPECIALMenuEvent::NameChangedEvent's source.
namespace fusionhud::ids::CharacterCreation {
    inline constexpr REL::VariantID NameEvents{ 1479302, 2224489 };
}
namespace fusionhud::ids::PowerArmorGeometry {
    inline constexpr REL::VariantID UpdatePowerArmorHUD{ 1511766, 2248874 };
}

// The Pip-Boy inventory's static PipboyInventoryMenu::ReadItem(TESBoundObject*, handle, stack, bool& consumed) and
// ::PlayHolotape(TESBoundObject*). OG from the 1.10.155 PDB names matched in 1.10.163; OG 1.10.163 and AE 1.11.240 from
// redb (decompiled: the same members, AE inlines HidePowerArmorGeometry; AE checked against OG by decompile, same body,
// adjacent ids).
namespace fusionhud::ids::ReadMarks {
    inline constexpr REL::VariantID ReadItem{ 1273528, 2224168 };
    inline constexpr REL::VariantID PlayHolotape{ 634650, 2224169 };
}
