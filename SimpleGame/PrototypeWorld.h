#pragma once
#include "ItemArt.h"
#include "GameSound.h"
#include "WorldLayout.h"
#include "DayLighting.h"
#include "PlayerAnimation.h"
#include "PlayerWeapons.h"

#include <array>
#include <cstdint>
#include <memory>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "SceneGraph.h"
#include "AssetDevelopment.h"
#include "FacilityCatalog.h"
#include "BackgroundMesh.h"

class Renderer;
struct RenderStageProfile;
namespace ModularBuildings { struct Visibility; }
namespace Background { namespace AlleySurface { struct Profile; } }

class PrototypeWorld
{
public:
	void Resize(int width,int height);
	PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight);
	PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight, uint32_t seed,
        WorldContent::LayoutVersion layout=WorldContent::LayoutVersion::WalkableDistricts,bool expandPopulation=true);
	~PrototypeWorld();
	uint32_t GetWorldSeed() const { return m_WorldSeed; }
    std::array<int,2> BackgroundPilotLocation() const { return {{m_BackgroundPilotX,m_BackgroundPilotY}}; }
    void FocusBackgroundPilot();
    void SetBackgroundReferenceLook(bool enabled) { m_BackgroundReferenceLook=enabled; }
    void EnableBackgroundPrefetch();

	void Update(float deltaTime);
	std::string GetMonitoringJson() const;
	void PublishMonitoringSnapshot();
	void Render(float elapsedSeconds,RenderStageProfile* profile=nullptr);
	std::array<float,4> GetFrameProfilePositions() const { return {{m_PlayerX,m_PlayerY,m_CameraX,m_CameraY}}; }
	void SetMoveKey(int direction, bool pressed);
    void SetRunKey(bool pressed) { m_RunHeld=pressed; }
	void Interact(bool conversationOnly=false,bool includeNearbyLoot=true);
    void ContextAction();
    bool HomeLayoutOpen() const {return m_HomeLayoutOpen;}
    void InteractAt(float screenX,float screenY,bool aid=false);
    void OfferFirstAid(int resident=-1);
	struct InteractionFocus { float x=0,y=0,width=0; };
    std::wstring GetInteractionPrompt(InteractionFocus* focus=nullptr) const;
    const std::wstring& RenderedPrompt() const { return m_RenderedPrompt; }
	void HelpResident(bool parts=false);
    void EatCrop(int food=5);
    void ToggleFlashlight();
    void ToggleSleep(int furnitureIndex=-1);
    void OpenHomeLayout();
    bool SelectHomeSite(int index,bool clear=false);
    void StartAtHome();
    void PlanSleep(int option);
    bool AdvanceFrame(float seconds);
    bool CraftInProgress() const {return m_Recipe>=0;}
    bool IsSleeping() const { return m_Sleeping; }
    bool IsIncapacitated() const { return m_Health<=0.f; }
    void ExchangeCrop(bool request);
    void UseSite(bool chooseBarterItem=false);
	void ShareKnowledge();
	void PioneerKnowledge();
	void ShowVillage();
    void DealWithResident(bool apologize,bool offerWater);
	void BroadcastSignal();
	void InspectFacility();
	void GatherResource(int requestedSupply=-1);
	void ShowResources();
	void StoreResources();
    void InspectLocker(bool take=false,bool restore=false);
	void CraftGatheringTool();
    void ShowWorkshopGuide();
    void OperatePoweredWorkshop();
    void DrillBedrock();
    GameSound::Mask TakeSoundEvents() { return m_Sounds.drain(); }
    GameSound::Scene SoundScene() const;
    void ServiceWaterPump();
    std::array<std::wstring,3> PumpGuide() const;
    bool GuideOngoing() const {
        return m_Sleeping || m_Bleeding || m_Recipe>=0 || !m_Destination.name.empty() ||
            m_Thirst<kLowNeed || m_Satiety<kLowNeed;
    }
    void BlockSupplyGuard();
    void CraftCropCrate();
    void SelectProductionCrate();
    void TeachCropCrate();
    void UseCropCrate();
    bool SaveGame(const std::wstring& path,bool automatic=false);
    static std::unique_ptr<PrototypeWorld> LoadGame(const std::wstring& path,Renderer* renderer,int width,int height);
    struct Notice {int minute;std::wstring text;};
    const std::vector<Notice>& Notices() const {return m_Notices;}
    void ReportLoadFailure();

	void StudyFacility();
	void ReceiveMorse();
	void ShowJournal();
    void ShowRequestJournal();
    void ShowSettlement();
    void ShowCityHistory();
    void ShowFieldJournal();
    void ShowInvestigation(int action=0);
    void PreviousInvestigationPage();
    bool Investigating() const {return m_Investigating;}
    bool Comparing() const {return m_Comparing;}
    void ShowMemorial(bool bury=false);
	void ShowLocation();
	void NextDialoguePage();
    bool PickupNotice() const {return m_PickupNotice;}
    bool LastDialoguePage() const {return m_DialoguePage+1>=m_DialoguePages.size();}
    size_t DialoguePage() const {return m_DialoguePage+1;}
    size_t DialoguePageCount() const {return m_DialoguePages.size();}
    bool HasDialoguePages() const { return m_ConversingResident>=0 || m_DialoguePages.size()>1; }
	void DismissDialogue();
	std::array<int,6> GetHudValues() const;
	const std::wstring& GetEquipmentText() const;
    void QuickCollect(bool includeNearbyLoot=true);
    void CollectFocusedLoot();
    struct BagEntry { int item,count,stored; std::wstring action; bool lowCondition=false; };
    enum MapKind { Landmark, Residence, Neighbor, WaterSource, Survey, Shuttle };
    struct MapPlace {
        float x,y,metres;
        std::wstring name,address;
        MapKind kind=Landmark;
        int site=-1; // Building identity is independent of the navigation point at its entrance.
    };
    struct StreetMap {
        static constexpr int Width=504, Height=324, Rows=6;
        std::vector<unsigned> pixels;
        std::vector<MapPlace> places;
        std::vector<MapPlace> records; // Unfiltered discoveries for map picking during a search.
        std::vector<int> buildingAt;
        int first=0;
        float tileScale=1.f;
        bool choosing=false;
        float x=0.f,y=0.f;
    };
    struct MiniMap {
        static constexpr int Width=200,Height=114;
        std::vector<unsigned> pixels;
        std::vector<MapPlace> places;
        float x=0,y=0;
        float scale=2.35f,originX=0,originY=0;
    };
    struct TripPlan {
        MapPlace destination{};
        std::wstring notice;
        int metres=0,walk=0;
        bool ready=false;
    };
    bool TransitOpen() const {return m_Boarding>=0 && m_MapOpen;}
    bool Riding() const {return m_Riding>=0;}
    const TripPlan& TransitPlan() const {return m_Trip;}
    int TransitRange() const;
    int CellsInBag() const;
    void SearchTransit(const std::wstring& address);
    void SelectTransit(int row);
    enum class MapZoom { Nearby,World,In,Out,Fit,Refresh };
    void ShowTransitMap(MapZoom zoom);
    bool MapCanvasOpen() const {return m_MapOpen && (!TransitOpen() || m_StreetMap.choosing);}
    void MoveMap(float du,float dv);
    void ZoomMapAt(float u,float v,float steps);
    void CenterMap();
    void SelectMapPoint(float u,float v);
    void ClearTransitPin();
    void ChargeTransit();
    void DepartTransit();
    void StopTransit();
    bool UpdateMiniMap();
    const MiniMap& LocalMap() const {return m_MiniMap;}
    const MapPlace& Destination() const {return m_Destination;}
    void OpenStreetMap();
    void ChangeMapPage(int step);
    void SelectMapPlace(int row);
    const StreetMap& MapView() const {return m_StreetMap;}
    struct VitalSample {int hour;std::array<int,6> values;};
    const std::vector<VitalSample>& VitalLog() const {return m_VitalLog;}
    float StaminaLimit() const;
    float WorldSeconds() const {return m_WorldSeconds;}
    DayLighting::Weather CurrentWeather() const {return DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds);}
    bool VitalsOpen() const {return m_VitalsOpen;}
    void OpenVitals();
    bool MapOpen() const {return m_MapOpen;}
    bool BagOpen() const { return m_BagOpen; }
    struct TradeRow {int item,stock,selected,need;};
    static constexpr int TradeRows=8;
    bool ResidentMenuOpen() const {return m_ResidentPanel!=0;}
    bool ExchangeOpen() const {return m_ResidentPanel==2;}
    void OpenResidentMenu(int resident,bool exchange=false);
    void ResidentAction(int choice);
    TradeRow TradeLine(int row,bool take) const;
    void ChangeOffer(int row,bool take,int delta);
    std::wstring TradeAdvice() const;
    bool ConfirmOffer();
    bool CanOfferTeaching() const;
    bool TeachingOffered() const {return m_TeachOffer;}
    void ToggleTeachingOffer();
    bool BackpackEquipped() const { return m_BackpackState==BackpackState::Worn; }
    bool BackpackBusy() const;
    void ToggleBackpack();
    const std::vector<BagEntry>& BagItems() const { return m_BagItems; }
    void CycleBagFilter();
    const wchar_t* BagFilterName() const;
    bool FilteringBag() const {return m_BagFilter!=0;}
    int BagPage() const { return m_BagPage; }
    void ScrollBag(int delta);
    struct StorageRow {int item,count; std::wstring detail;};
    struct StorageShelf {
        static constexpr int Rows=5;
        std::vector<StorageRow> items;
        int page=0,total=0;
        int Pages() const {return (std::max)(1,(int(items.size())+Rows-1)/Rows);}
    };
    void OpenStorage(int focusItem=-1);
    bool StorageOpen() const { return m_BagOpen && m_StorageOpen; }
    const StorageShelf& Shelf(bool stored) const {return m_Shelves[stored];}
    void TurnShelf(bool stored,int delta);
    void TransferStorage(bool stored,int item,bool whole);
    void TransferQuantity(bool stored,int item,int quantity);
    void UseBagSlot(int slot);
    void DropBagSlot(int slot);
    void RepairBagSlot(int slot);
    void BeginPlacement(int slot);
    void DragBagSlot(int slot,int destination);
    void HoldBagSlot(int slot);
    static int HouseholdRecipeCount();
    void OpenCrafting();
    void SelectRecipe(int index,bool favorite=false);
    bool CraftingOpen() const { return m_CraftingOpen; }
    struct RecipeEntry {
        int item=-1;
        bool ready=false,favorite=false;
        std::wstring caption;
    };
    const std::array<RecipeEntry,3>& RecipeRows() const { return m_RecipeRows; }
    int CraftPage() const { return m_CraftPage; }
    int FavoriteCraftItem() const;
    void CycleCrafting();
    void CancelCrafting();
    bool LightOn() const { return m_FlashlightOn; }
    int Outfit() const { return m_Outfit; }
    unsigned BagRevision() const { return m_BagRevision; }
    const std::wstring& BagResult() const { return m_BagResult; }
    int FeedbackItem() const { return m_FeedbackItem; }
	void Pickup();
	bool AimAt(float screenX,float screenY,bool held);
    void CancelAim() { m_Aiming=false; }
    bool InCombat() const { return m_InCombat; }
    void EndCombat() { m_InCombat=false;CancelAim(); }
    bool SelectCombat();
    void PointCombat(float x,float y,bool attack);
    bool Aiming() const { return m_Aiming; }
	void RangedAttack();
	void Reload();
	const std::wstring& GetDialogueText() const;
	bool IsInspectionPanel() const { return m_InspectionPanel; }

private:
	bool ValidPersonalState() const;
    template<class Archive> bool ArchiveProgress(Archive& archive);
    template<class Archive> bool ArchiveInventoryRange(Archive& archive,int first,int last);
    template<class Archive> bool ArchiveFarming(Archive& archive);
    template<class Archive> bool ArchivePowerSystems(Archive& archive);
    template<class Archive> bool ArchiveOreOrders(Archive& archive);
    template<class Archive> bool ArchiveSuccession(Archive& archive);
    template<class Archive> bool ArchiveHomeVisits(Archive& archive);
    template<class Archive> bool ArchiveHomeLayout(Archive& archive);
    template<class Archive> bool ArchiveHousehold(Archive& archive);
    template<class Archive> bool ArchiveGear(Archive& archive);
    template<class Archive> bool ArchiveJobs(Archive& archive);
    template<class Archive> bool ArchiveSocial(Archive& archive);
	friend struct WorldTerrainTests;
	friend struct WorldExplorationTests;
    struct InteriorTarget {
        int model=-1, x=0, y=0, facingX=0, facingY=-1, index=-1;
        bool facility=false;
    };
	using WalkTile=std::array<int,2>;
    enum class ResidentRest { Awake, Returning, Entering, Sleeping, ToSofa, Sitting, LeavingBed, LeavingSofa };
    enum class CropStage { Empty, Sprouting, Growing };
    enum class CropAction { Plant, Wait, Water, Harvest };
    struct CropPlot { CropStage stage=CropStage::Empty; float readyAt=0.f; };
    enum class SocialEvent {
        None, Greeting, Reunion, SmallTalk, Interrupted, Refused, Surplus, Food, Water, Material,
        Trade, Teaching, Trespass, Repaid, Apology, SharedMeal, Witness, Request, Promise, Fulfilled,
        Broken, Cooperative, Treated, Theft, Restitution, Rumor, Count
    };
    struct Encounter {
        SocialEvent event=SocialEvent::None;
        int item=-1, change=0;
        float at=-1.f;
    };
    struct SocialMemory {
        // The original relationship field holds personal liking. These values have
        // independent effects: skill earns respect but cannot erase a breach of trust.
        int trust=0,closeness=0,respect=0,caution=0,gratitude=0,grievance=0,dependence=0,reputation=0,mood=0;
        float agedAt=0.f,lastTalk=-1.f,lastReward=-1.f,lastTrade=-1.f,lastRefusal=-1.f,lastApology=-1.f;
        int lastItem=-1,lastGiftCount=0;
        float lastGift=-1.f;
        int requestedItem=-1;
        float promisedUntil=-1.f;
        int cropDebt=0;
        std::array<Encounter,5> history{};
    };
    struct PeerMemory {
        int liking=0;
        SocialMemory social;
    };
    // Sparse, directed memories. A former player remains a separate person on succession.
    std::map<std::pair<int,int>,PeerMemory> m_PeerMemories;
	struct AttackTrace {
        float x=0,y=0,dx=0,dy=0,length=0,start=-10.f;
        int guard=-1;
        bool blocked=false;
    };
    struct ResidentNpc
	{
		float worldX;
		float worldY;
		bool isLegacy;
		int village=0;
		int role=0;
		int relationship=0;
        SocialMemory social;
		int personalKnowledge=0;
		int workDone=0;
        float machineRecovery=0.f, gaitPhase=0.f, stepDistance=0.f;
        float threatWait=0.f;
        int retreatGuard=-1;
        int facing=0;
        bool walking=false, running=false;
        int carriedCrops=0, workDestination=-1;
        int jobSite=-1, jobTask=0;
        float jobProgress=0.f, nextShift=0.f;
        std::array<int,17> belongings{};
        std::array<int,17> homeSupplies{};
        float hydration=100.f, health=100.f;
        float dryTime=0.f, hungryTime=0.f, woundAge=0.f, nextAidCheck=0.f;
        float diedAt=-1.f;
        int deathCause=0;
        bool interred=false, replaced=false;
        PlayerWeapons weapons;
        AttackTrace shot;
        int gearSite=-1;
        float nextGearCheck=0.f;
        float mournUntil=0.f;
        int lostFriend=-1;
        bool wasPlayer=false, warnedIntruder=false;
        bool IsAutonomous() const { return !wasPlayer && health>0.f; }
        int drinkingWater=0, homeWater=0, waterToCarry=0, waterOutlet=-1;
        int supplySite=-1, supplyItem=-1;
        std::array<float,17> supplyRetryAt{};
        int home=-1, field=-1, foodSupply=-1, meals=0, personalCrates=0, pantry=0;
        CropPlot cropPlot;
        bool hasCropSeed=false;
        static constexpr float MealHunger=DayLighting::SecondsPerDay/2.f;
        float hunger=0.f;
        int mealsToday=0;
        int car=-1;
        float nextRideCheck=0.f;
        int activity=0;
        float activityStart=-10.f;
        float fatigue=0.f, restThreshold=70.f;
        int generosity=50;
        ResidentRest rest=ResidentRest::Awake;
        float nextFoodRequestAt=0.f, nextMaterialRequestAt=0.f;
        int missingItem=-1,thefts=0;
        bool theftWitnessed=false,noticedLoss=false;
        // Derived from the seed, home district and stable resident ID.
        bool addressKnown=false;
        int market=-1;
        float cropDue=-1.f;
        bool debtOverdue=false;
        float nextMarketCheck=0.f,lastMarketVisit=-1.f;
        bool goingToMarket=false;
        float nextEncounter=0.f;
        float nextBarterCheck=0.f; // transient, no persisted obligation
        std::vector<WalkTile> workRoute; // Next waypoint is at the back.
        int crateWorkshop=-1;
        bool crateOrderPending=false;
		float goalX=0.f,goalY=0.f;
		float rethinkAt=0.f;
		std::vector<std::string> knownNews;
        InteriorTarget interior;
        float elevation=0.f;
        int floor=0;
        bool usesBuildingSurface=false;
	};
	struct Village {
		int city=0,hubX=0,hubY=0,food=3,materials=0,improvements=0;
		int square=-1,storage=-1,kitchen=-1;
        int cropBox=-1, cropField=-1;
	};

	struct LootItem
	{
		int type;
		float worldX;
		float worldY;
		bool collected;
	};

	static const int kWorldExtent = WorldContent::kMapExtent;
	static const int kWorldSide = kWorldExtent * 2 + 1;
    bool CompactLayout() const { return m_Layout!=WorldContent::LayoutVersion::Original; }
    int PlayableExtentX() const { return m_Layout>=WorldContent::LayoutVersion::Rebuild?WorldContent::kRebuildExtent:CompactLayout()?WorldContent::kPlayableExtentX:kWorldExtent; }
    int PlayableExtentY() const { return m_Layout>=WorldContent::LayoutVersion::Rebuild?WorldContent::kRebuildExtent:CompactLayout()?WorldContent::kPlayableExtentY:kWorldExtent; }
	enum class Terrain : unsigned char { Road, Bridge, Ruin, Rubble, Chasm, Water, Forest, Field, Mountain };
	struct City { int x, y, radius, firstDistrict, districtCount; };
    struct HarvestStock {
        int resourceTaken=0;
        float resourceReadyAt=0.f;
        // Front pickup and up to four distinct storage locations.
        std::array<int,5> collected{};
    };
    struct NeighborhoodWater {
        WalkTile access;
        int district;
        int residents=0;
        HarvestStock stock;
        WalkTile serviceAnchor{}; // Original catchment for fixed save-slot ordering.
        bool placed=false;
    };
    struct BuildingParcel {
        int x,y,facingX,facingY,roadDistance,appearance,zone,damage; // appearance is a WorldContent facility type ID
        WorldContent::DevelopmentStage developmentStage = WorldContent::DevelopmentStage::Ruined;
        int district=0,number=0;
        unsigned architectureSeed=0;
        int model=-1;
        HarvestStock stock;
        bool inspected=false,studied=false;
        int crateCount=0,storedCrops=0;
    };
    struct DoorMotion {
        InteriorTarget target;
        float progress=0.f;
        bool opening=false;
        float direction=1.f; // Outward by default, locked until fully closed.
    };
    struct MovementLocation {
        float x,y,elevation;
        int floor;
        bool usesBuildingSurface;
        InteriorTarget interior;
    };
    struct RoomSupply { CameraProjection::Point feet; float x,y; int item; bool harvest=false; int fixture=-1; };
    struct RoomDecor {
        float x,y,z,w,d;
        int asset;
        int scatter=-1;
        float scatterX=0,scatterY=0;
    };
    mutable int m_DecorKey=-1,m_ProductionDesk=-1;
    struct Placement {int asset;float x,y;};
    std::map<std::pair<int,int>,Placement> m_Placements;
    int m_PlaceItem=-1,m_MoveDecor=-1,m_PlaceRoom=-1;
    bool CanMoveDecor(int index) const;
    bool PlaceAt(float x,float y);
    void PutDown(int item,const MovementLocation& location);
    bool GroundClear(float x,float y,MovementLocation& ground,bool individual) const;
    bool HasBenchOutput(int item) const;
    bool CanCollectBenchOutput(int item) const;
    void CollectBenchOutput(int item);
    mutable std::vector<RoomDecor> m_Decor;
    const std::vector<RoomDecor>& RoomDecorations() const;
    int RoomKey() const;
    void PrepareRoom() const;
    void BuildRoom(const InteriorTarget& room,int floorId,int key,bool occupied,bool starter,
        std::vector<RoomDecor>& decor,std::vector<RoomSupply>& supplies,
        std::vector<int>& fixtures,int& productionDesk) const;
    struct RestRoute {
        RoomDecor furniture{};
        std::vector<CameraProjection::Point> steps;
    };
    struct HomeRoutes { RestRoute bed,sofa; };
    std::map<int,HomeRoutes> m_HomeRoutes;
    const HomeRoutes& RoutesForHome(int address);
    bool FollowRestRoute(ResidentNpc& npc,const RestRoute& route,bool leaving);
    bool DrawRestingPerson(const RoomDecor& furniture,int clothing,int injury,unsigned pick);
    bool CanReachFurniture(int index,float range) const;
    int NearbyRestFurniture() const;
    bool FindBedApproach(CameraProjection::Point& localFeet) const;
    void InteractFurniture(int index);
    static const char* ResidentGivenName(int index);
    std::wstring HouseDoorPrompt(const InteriorTarget& target,bool open) const;
    mutable std::vector<RoomSupply> m_SupplyCache;
    std::unordered_map<int,unsigned> m_TakenSupplies;
    int SupplyKey() const;
    const std::vector<RoomSupply>& RoomSupplies() const;
    unsigned TakenSupplies() const;
    int NearbySupply(int requested=-1) const;
    bool CanClickSupply(int index) const;
    bool CanClickResident(int index) const;
    bool CanClickWater() const;
    void TalkToResident(int npc);
    void UseDoor(const InteriorTarget& target);
    std::string SupplyStatus() const;
    void CollectSupply(int index);
    InteriorTarget m_Interior;
    std::unordered_map<unsigned,DoorMotion> m_InteriorDoors;
    int m_PlayerFloor=0;
    float m_PlayerElevation=0.f;
    bool m_PlayerUsesBuildingSurface=false;
    bool AtInteriorDoor() const;
    InteriorTarget FindInteriorEntrance(bool includeApproach=false,int requested=-1) const;
    static CameraProjection::Point InteriorLocalPosition(const InteriorTarget& target,float x,float y,float elevation);
    float DoorProgress(bool facility,int index) const;
    float DoorPose(bool facility,int index) const;
    float DoorDirection(const InteriorTarget& target) const;
    bool IsInteriorDoorOpen(bool facility,int index) const;
    bool DoorSweepBlocked(const InteriorTarget& target,float from,float to) const;
    void AdvanceDoors(float deltaTime);
    bool TryMoveCharacter(MovementLocation& location,float x,float y,const InteriorTarget& nearby) const;
    bool TryMovePlayer(float x,float y,const InteriorTarget& nearby);
    bool TryMoveResident(ResidentNpc& npc,float x,float y,const InteriorTarget& nearby);
    bool BackpackSurfaceMatches(const MovementLocation& location,const MovementLocation& surface) const;
    bool TraceBackpackPath(float x,float y,MovementLocation& result) const;
    bool FindBackpackPlacement();
    bool FindGroundPlacement(MovementLocation& destination,int& orientation,bool individual) const;
    bool BackpackWithinReach() const;
    bool CanUseBackpack() const;
    bool RequireBackpack();
    bool TryPickUpBackpack();
    bool BackpackOnGround() const;
    float UpdateBackpack(float deltaTime);
    void FaceBackpackForAction();
    float BackpackRenderElevation() const;
    std::string InteriorLocationText() const;
    ModularBuildings::Visibility BuildingVisibility(int model,int index,bool facility) const;
    float PlayerRenderElevation() const;
    struct BridgeSpan {
        float corners[8];
        bool approach;
        bool vehicle;
        unsigned char shoulderSides; // high side, low side across the bridge axis
    };
    struct StreetPropSpec {
        int layer,quadrant;
        float width,height,size;
        bool mirror;
        float lengthRadius,widthRadius;
        int futureKind=-1;
    };
	Terrain GetTerrain(int x, int y) const {
		if(x<=-kWorldExtent+2 || x>=kWorldExtent-2 || y<=-kWorldExtent+2 || y>=kWorldExtent-2)
			return Terrain::Rubble;
		return m_Terrain.empty()?GetBaseTerrain(x,y):m_Terrain[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
	}
	Terrain GetBaseTerrain(int x, int y) const;
    bool BridgeApproachPavingAt(int x,int y) const;
	float RiverCenterAt(int x) const;
	float RiverHalfWidthAt(int x) const;
    float RiverCenterSmooth(float x) const;
    float RiverHalfWidthSmooth(float x) const;
    float RiverBankClearance(float x,float y) const;
    bool IsRiverWater(float x,float y) const;
    void ReserveRiverRoadEnds();
	enum class SignCondition { Readable, Damaged, Missing };
	struct Facility
	{
		int x, y, district, number, type;
        WorldContent::DevelopmentStage developmentStage = WorldContent::DevelopmentStage::Ruined;
		SignCondition signCondition = SignCondition::Readable;
		bool exteriorClues = true;
		bool exteriorObserved = false;
		bool signRead = false;
		bool inspected = false;
		bool reported = false;
		bool studied = false;
		int inspections = 0;
		int crateCount=0, storedCrops=0;
        bool bedrockMined=false;
        bool formerMarket=false;
        CropPlot playerCropPlot;
        bool seedCacheTaken=false;
        bool powerRestored=false;
        float powerChargeDay=-1.f;
        int powerChargesToday=0;
        const char* annexRecord=nullptr;
        const char* ResearchMaterial() const {
            if(annexRecord) return annexRecord;
            return formerMarket?"옛 장터의 거래·검수 장부":WorldContent::kSites[type].material;
        }
        HarvestStock stock;
        unsigned architectureSeed=0;
	};
	struct ResourceRule { int item, stock, amount; float renewal; bool tool; };
	ResourceRule ResourceFor(int type) const;
    int AvailableHarvest(HarvestStock& site,const ResourceRule& rule);
    void TakeHarvest(HarvestStock& site,const ResourceRule& rule,int amount);
	std::string ResourceStatus(const HarvestStock& site,const ResourceRule& rule) const;
	int ResourceLoad() const;
	using PlayerInventory=std::array<int,ItemArt::Count>;
    struct Lot { float age; int count; };
    struct Condition : std::array<float,ItemArt::Count> {
        Condition() : std::array<float,ItemArt::Count>{} {}
        // Only identical ages share a row. Earliest expiry is always first.
        std::map<int,std::vector<Lot>> lots;
        void Sync(int item,int count);
        void Add(int item,int count,float age);
        void Move(int item,int count,int amount,Condition* to=nullptr);
        void Advance(int item,int& count,float elapsed);
    };
    using LockerCondition=std::map<int,Condition>;
    Condition m_Age{};
    LockerCondition m_StoredAge,m_CrateAge;
    template<class Archive> bool ArchiveLots(Archive& archive);
    float m_LastAging=0.f;
    void AgeSupplies(float dt);
    float SleepEfficiency() const;
    static float ShelfDays(int item);
    void TransferAge(int site,int item,bool deposit,int amount);
    void TransferCondition(Condition& storage,int count,int item,bool deposit,int amount);
    template<class Archive> bool ArchiveDetails(Archive& archive);
	PlayerInventory m_Resources{};
    using PersonalLockers=std::unordered_map<int,PlayerInventory>;
    static constexpr int kPickLife=24,kDrillLife=16,kDropLimit=512;
    int m_ToolUses=kPickLife,m_DrillUses=kDrillLife;
    using LampStorage=std::unordered_map<int,std::vector<float>>;
    std::vector<float> m_SpareLamps;
    LampStorage m_LockerLamps;
    std::vector<float> RemoveLamps(int count);
    void ReceiveLamps(std::vector<float>& source,int count);
    struct DroppedObject {
        MovementLocation location{};
        int id=0,item=-1;
        float charge=0.f,age=0.f;
    };
    std::vector<DroppedObject> m_Dropped;
    int m_NextDrop=1;
    bool CanCollectDrop(const DroppedObject& object) const;
    bool CollectDrop(int id=-1);
    float LoadFactor(float* kg=nullptr,float* litres=nullptr) const;
    struct Remains {
        std::vector<float> lamps;
        LampStorage lockerLamps;
        Condition age{};
        LockerCondition storedAge;
        int toolUses=kPickLife,drillUses=kDrillLife;
        int resident=-1;
        MovementLocation body{}, bag{};
        bool hadBackpack=false, gatheringTool=false, drill=false;
        PlayerWeapons weapons;
        PlayerInventory items{};
        PersonalLockers lockers;
        std::array<int,5> knowledge{};
        int discovery=0;
        bool morse=false, english=false;
        std::vector<int> studiedSites;
        std::vector<std::pair<int,CropPlot>> plots;
    };
    std::vector<Remains> m_Remains;
    int m_ControlledResident=-1;
    bool m_WorldEnded=false;
    bool m_HasDrill=false;
    int FindSuccessor() const;
    std::vector<int> m_ArrivalSources;
    float m_NextVacancyCheck=0.f;
    void AppendResident(int source);
    bool FillVacancy(bool advance);
    void ResolvePlayerDeath();
    enum DeathReason { UnknownDeath, GuardInjury, Dehydration, Starvation, Infection };
    void ApplyResidentHit(int resident,float damage);
    void FinishResidentDeath(int resident,DeathReason reason);
    void UpdateResidentHealth(int resident,float dt);
    bool SeekResidentAid(int resident);
    void MoveResidentPossessions(ResidentNpc& npc,PlayerInventory& items,PersonalLockers& lockers);
    bool IsPlayersHome(int site) const;
    struct NearbyRemains { int index=-1; bool body=false; bool bag=false; };
    NearbyRemains FindNearbyRemains(int requested=-1) const;
    bool CanVisitMemorial(int index) const;
    void InspectMemorial(int index);
    bool RecoverRemains(int requested=-1);
	std::array<std::array<int,17>,29> m_DistrictStores{};
    int WorkshopDistrict() const;
	bool KnowsCropCratePlan() const;
	int m_CrateWorkshop=-1;
    static constexpr int kCrateWood=4;
    static constexpr int kResidentStorageLimit=120;
    static constexpr float kResidentWalkSpeed=.35f;
    static constexpr float kHydrationLoss=.12f, kWaterRecovery=32.f;
    // Initial values for the survival playtest.
    static constexpr float kLowNeed=20.f, kHighFatigue=75.f, kFatiguedStaminaCap=60.f;
    static constexpr float kWoundRestSeconds=DayLighting::SecondsPerHour;
    static constexpr float kBleedingPerSecond=6.f/DayLighting::SecondsPerHour;
    static constexpr float kSleepHealingPerSecond=2.f/DayLighting::SecondsPerHour;
    float PhysicalEffort(float base) const;
    void ApplyPlayerDamage(float amount);
    // A round trip within this range costs less hydration than one serving.
    static constexpr int kNeighborhoodWaterRange=40;
    bool m_HasGatheringTool = false;
	float m_WorldSeconds = 0.f;
    // Retain sub-frame time once the float clock resolution exceeds a frame.
    double m_ClockRemainder=0.;
    void AdvanceClock(float dt) {
        const double target=double(m_WorldSeconds)+dt+m_ClockRemainder;
        m_WorldSeconds=float(target);
        m_ClockRemainder=target-m_WorldSeconds;
    }
	struct MonitorEvent { unsigned id; int city; float time; std::string type, message; int district; };
	void RecordMonitorEvent(int city, const std::string& type, const std::string& message, int district=-1);
	int MonitoringDistrictAt(float x, float y, int city=-1) const;
	static int MonitoringDistrictAt(const std::array<City,10>& cities, WorldContent::LayoutVersion layout, float x, float y, int city=-1);
	int MonitoringCityForDistrict(int district) const;
	static int MonitoringCityForDistrict(const std::array<City,10>& cities, int district);
	static std::string MonitoringCityName(int firstDistrict);
    struct Monitor {
        struct Snapshot;
        Monitor();
        ~Monitor();
        void Record(int city,int district,float time,const std::string& type,const std::string& message);
        Snapshot Capture(const PrototypeWorld& world) const;
        void Publish(const PrototypeWorld& world);
        static constexpr int HistoryLimit=48;
        struct News {float time;std::string message;};
        std::array<std::vector<News>,10> history;
        std::string RecentChanges(int city,int limit=4) const;
    private:
        struct Map;
        struct Publisher;
        std::vector<MonitorEvent> events;
        unsigned eventId=0;
        mutable std::shared_ptr<Map> map;
        std::unique_ptr<Publisher> publisher;
    };
    Monitor m_Monitor;
	float m_GatherReadyAt = 0.f;
    int m_Gesture=0;
    float m_GestureEnd=0.f;
    float m_GestureDuration=.72f;
    unsigned m_ActionTake=0;
    void Gesture(int kind) {
        m_Gesture=kind;
        m_GestureDuration=kind==PlayerMotion::Sip?1.16f:kind==PlayerMotion::Bowl?1.34f:
            kind==14 || kind==PlayerMotion::Bite?1.02f:kind==5?.96f:.72f;
        m_GestureEnd=m_WorldSeconds+m_GestureDuration;
        if(kind==5) m_Sounds.emit(GameSound::Cue::Wrap);
        if(kind==2 || kind==14 || kind==PlayerMotion::Bite) ++m_ActionTake;
    }
    void ConsumeFeedback(int item);
    // Facility indices retain their save IDs. Ordinary addresses follow the facility range.
    struct WorkSite {
        int x,y,type,district;
        WalkTile access;
        bool inspected;
        int& crateCount;
        int& storedCrops;
        HarvestStock& stock;
    };
    WorkSite GetWorkSite(int index);
    bool SiteInspected(int index) const;
    int CurrentWorkSite() const;
    int HomeResident(int address) const;
    static constexpr int EmptyCar=-1, PlayerPassenger=-2, RelocatingCar=-3;
    static constexpr float CellRange=4000.f, MaxChargeRange=16000.f, TransitSpeed=22.f;
    struct PublicCar {
        WalkTile tile{},direction{{0,-1}},destination{};
        int passenger=EmptyCar;
        int turnState=0; // Entry lane permissions retained across in-junction replanning.
        float rangeMetres=CellRange,progress=0.f;
        bool stopping=false;
        float speed=0.f,retry=0.f,blockedFor=0.f;
        float clearanceDelay=0.f;
        bool oppositeStop=false;
        // Recomputed from all active routes before anyone moves this tick.
        float pace=TransitSpeed;
        float wheelAngle=0.f; // Visual phase only, frozen when parked.
        WalkTile incoming{};
        std::array<WalkTile,16> history{}; // Recent step directions, newest first.
        bool yielding=false,waitingForCar=false;
        std::vector<WalkTile> route; // next road cell is at the back
        float X() const {return tile[0]+direction[0]*progress;}
        float Y() const {return tile[1]+direction[1]*progress;}
    };
    struct CarPose {float x,y,dx,dy,steering=0.f;};
    float TransitCurves(const PublicCar& car,CarPose* pose) const;
    CarPose TransitPose(const PublicCar& car) const;
    int TransitSignal(const PublicCar& car) const;
    bool OuterLane(WalkTile p) const;
    void AddTrafficSound(GameSound::Scene& scene) const;
    float m_NextPedestrianCue=0.f;
    int m_LastSignalBeat=-1;
    std::vector<PublicCar> m_Cars;
    int m_Boarding=-1,m_Riding=-1;
    TripPlan m_Trip{};
    std::vector<WalkTile> m_TripRoute;
    std::vector<std::wstring> m_TransitAddresses;
    // One byte per cell, derived from the same cross-sections used by the road renderer.
    enum Traffic { East=1,West=2,North=4,South=8,Flow=15,Divider=16,Crossing=32,Junction=64,Curb=128 };
    std::vector<unsigned char> m_Traffic;
    int TrafficAt(WalkTile p) const;
    void BuildTraffic();
    int TurnState(WalkTile from,WalkTile to,int state) const;
    int MergeClearance(WalkTile from,WalkTile to,int side) const;
    bool TrafficStep(WalkTile from,WalkTile to) const;
    WalkTile LaneHeading(WalkTile p) const;
    std::vector<int> m_DrivingCars;
    void CoordinateTransit();
    float PedestrianDistance(const PublicCar& car) const;
    int BlockingCar(WalkTile tile,int except) const;
    void InitializeTransit();
    bool MotorRoad(WalkTile tile) const;
    bool CarAt(WalkTile tile,int except) const;
    enum class RouteMode { Live, Shortest, Relocate };
    bool ParkingNear(WalkTile site,int except,WalkTile& stop,bool ignoreTraffic=false) const;
    bool RelocateParkedCar(int index);
    bool OppositeDropOff(int index);
    void ClearTransitLanes(float dt);
    std::vector<WalkTile> DriveRoute(int car,WalkTile destination,int limit,bool nearestCurb=false,const WalkTile* startOverride=nullptr,RouteMode mode=RouteMode::Live) const;
    void AlignParkedCar(int index);
    int NearbyCar() const;
    bool CanBoard(int car) const;
    void BoardCar(int car);
    void PlanTrip(const MapPlace& place);
    void UpdateTransit(float dt);
    void ReleaseCar(int index,bool arrived);
    void TryResidentRide(int resident);
    template<class Archive> bool ArchiveTransit(Archive& a);
    int HomeAddress(const InteriorTarget& target) const;
    int PlayerHome() const;
    void AssignStarterHome();
    bool CanHost(const ResidentNpc& resident) const;
    bool RequestHomeEntry(int address,int owner);
    void RequestGuestStorage(int owner);
    void CheckHomeTrespass();
    void ClearGuestAccess();
    void CycleHomePolicy();
    void FindHomeVisitor();
    bool UpdateHomeVisitor(ResidentNpc& visitor);
    bool HandleHomeVisitor(bool trade,bool chooseBarterItem=false);
    void FinishHomeVisit();
    bool PlayerCanReach(const ResidentNpc& resident) const;
    enum class HomeUse { Storage, Rest, Work, Count };
    struct HomeSpot { CameraProjection::Point feet{}; int floor=-1; };
    std::array<HomeSpot,size_t(HomeUse::Count)> m_HomeSpots{};
    bool m_HomeLayoutOpen=false;
    bool HasHomeSpot(HomeUse use) const;
    bool CanUseHomeSpot(HomeUse use) const;
    bool IsValidHomeSpot(const InteriorTarget& home,const HomeSpot& spot) const;
    static const char* HomeUseName(HomeUse use);
    std::string HomeSpotDirections(HomeUse use) const;
    int InventoryLockerSite() const;
    bool CanStoreAt(int site) const;
    bool NearStorage() const;
    struct Container {
        int asset=-1;
        PlayerInventory items{};
        Condition age;
        std::vector<float> lamps;
    };
    using BoxKey=std::pair<int,int>; // floor address and stable decoration index
    std::map<BoxKey,Container> m_Containers;
    BoxKey m_OpenBox{-1,-1};
    PlayerInventory m_VisibleFinds{};
    mutable std::vector<int> m_LootFixtures;
    int NearbyContainer() const;
    void OpenContainer(int index);
    bool StorageAccessible() const;
    bool FridgePowered() const;
    static bool FridgeItem(int item);
    int HarvestAt(const HarvestStock& stock,const ResourceRule& rule,int slot) const;
    PlayerInventory ContainerFinds(int index);
    int TakeFind(int item,int requested);
    template<class Archive> bool ArchiveContainers(Archive& a);
    template<class Archive> bool ArchiveFoodStack(Archive& a,Condition& age,int item,int count);
    int MoveStock(int site,int item,bool deposit,int requested);
    void RefreshStorage(int focusItem=-1);
    StorageShelf m_Shelves[2];
    bool m_StorageOpen=false;
    static int SocialBound(int value,int low=-100);
    static void Remember(SocialMemory& s,SocialEvent event,int item,float time,int change);
    static const char* SocialItemName(int item);
    static const char* SocialEventText(SocialEvent event);
    static bool TrustedForPrivacy(const ResidentNpc& npc);
    int ResidentNeed(int resident,int item) const;
    int CurrentRequest(int resident) const;
    std::string SocialSummary(int resident,bool details) const;
    void UpdateSocial(int resident);
    void RememberPlayer(int resident,SocialEvent event,int item,int change);
    void ObserveSocialAction(int resident,int impact);
    void RecordConversation(int resident);
    int TransferToResident(int resident,int item);
    void RecordTeaching(int resident,bool job);
    void RecordTrade(int resident,int item);
    void ChangeSocialIdentity(int successor);
    void ShareAidMemory(int requester,int donor,int item);
    void RememberExchange(int first,int second,int firstReceived,int secondReceived);
    bool CanBuyMeal(int requester,int donor) const;
    bool TryBarterReserve(int buyer);
    bool TryLocalExchange(int index);
    void AssignMarketVenues();
    bool VisitMarket(int index);
    void MeetNeighbor(int first,int second);
    bool TryClaimDrop(int index);
    bool EstateAddress(int address) const;
    bool NearLocker() const;
    bool TakeEstateStock(int address,bool take);
    void ChangePrivateStock(int owner,bool take,bool restore);
    bool TryShareWorkMaterial(int requester,int item);
    void ConsiderStorageProject(int index);
    std::string ResidentTaskNote(int index) const;
    std::string RequestSourceHint(int item);
    bool CanTalkToResident(int resident) const;
    int FindResidentForAction() const;
    void FaceResidentTowardPlayer(ResidentNpc& resident);
    void ReconsiderResidentWork(int resident);
    enum class HomePolicy { ByPermission, Open, Restricted };
    enum class HomeVisit { Approaching, Waiting, Invited, Inside, Leaving };
    struct HomeVisitor {
        int resident=-1, home=-1;
        HomeVisit stage=HomeVisit::Approaching;
        float until=0.f;
        std::vector<WalkTile> route;
        int wantedItem=-1;
    };
    void PlaceStarterObjects();
    bool StarterItemsVisible() const;
    bool StarterObjectsClear(float x,float y,float halfWidth,float halfDepth) const;
    bool InStarterReach(float x,float y) const;
    float m_StarterElevation=0.f;
    CameraProjection::Point m_CachePosition{};
    bool m_StarterPlaced=false;
    int m_StarterHome=-1, m_GuestHome=-1;
    bool m_GuestEntered=false, m_GuestBed=false, m_TrespassReported=false;
    HomePolicy m_HomePolicy=HomePolicy::ByPermission;
    HomeVisitor m_HomeVisitor;
    float m_NextHomeVisit=0.f;
    std::string WorkSiteAddress(int index) const;
    void RegisterCropBox(int index,bool select=false);
    PersonalLockers m_PlayerLockers;
    void InitializeResidentFood(size_t first);
    void PlaceNeighborhoodWater(size_t first);
    int WaterOutletAddress(size_t index) const { return int(m_Facilities.size()+m_Buildings.size()+index); }
    NeighborhoodWater* WaterOutletAt(int address);
    WalkTile WorkAccess(int address);
    ResourceRule WaterOutletRule(const NeighborhoodWater& outlet) const;
    int TakeNeighborhoodWater(NeighborhoodWater& outlet,int capacity);
    void PlaceOutletFixtures();
    bool OutdoorOutletSpot(WalkTile p) const;
    int ReachableOutlet(int exact=-1) const;
    bool TryFillWaterFromOutlet(int exact=-1);
    std::vector<NeighborhoodWater> m_NeighborhoodWater;
    static constexpr float kBenchDuration=2.f;
    enum JobTask { LeavingShop, MakeCrate, MakeShaft, MakeDrill, RefineOre };
    void UpdateResidentRoutine(size_t index,float dt);
    bool WorkshopSafe(int site);
    bool AtProductionBench(ResidentNpc& npc,int site,int task,float dt);
    bool LeaveWorkshop(ResidentNpc& npc);
    void EatResidentMeal(ResidentNpc& npc);
    bool UpdateResidentRest(ResidentNpc& npc);
    InteriorTarget HomeEntrance(int address) const;
    InteriorTarget ResidentHomeEntrance(const ResidentNpc& npc) const { return HomeEntrance(npc.home); }
    void WalkResidentThroughDoor(ResidentNpc& npc,const InteriorTarget& target,bool entering);
    int ResidentAffinity(int first,int second) const;
    static bool HasPersonalBond(const PeerMemory& memory);
    bool TryShareResidentMeal(int requester);
    bool CanShareResidentMeal(int requester,int donor) const;
    bool UpdateFoodWork(ResidentNpc& npc);
    bool UpdateResidentFarm(ResidentNpc& npc);
    CropAction NextCropAction(const CropPlot& plot) const;
    void WaterCropPlot(CropPlot& plot,const ResourceRule& rule);
    std::string CropPlotStatus(const CropPlot& plot) const;
    bool TendPlayerCrop();
    bool HasResidentPowerOrder(int resident) const;
    static bool IsBarterItem(int item);
    const char* BarterRefusal(int resident,int item) const;
    int ChooseBarterItem(int resident,int after=-1,bool preferWorkSupplies=false) const;
    bool BarterWithResident(int resident,bool chooseItem,int visitorRequest=-1);
    void ShowBarterOffer(int resident,int item);
    bool CompleteBarter(int resident,int item);
    struct PendingBarter { int resident=-1,item=-1; };
    PendingBarter m_PendingBarter;
    int m_ResidentPanel=0;
    bool m_TeachOffer=false;
    std::array<int,TradeRows> m_TradeBalance{};
    std::wstring ReviewOffer(bool& accepted) const;
    int TradePrice(int resident,int item) const;
    int* TradeStorage(ResidentNpc& resident,int item);
    int TradeAvailable(int resident,int item) const;
    bool UpdateResidentWater(ResidentNpc& npc);
    bool ObtainResidentMaterial(ResidentNpc& npc,int item,int needed);
    bool GatherResidentSupply(ResidentNpc& npc,int item);
    bool FindResidentSupplyRoute(ResidentNpc& npc,int item);
    int ResidentSupplyAvailable(int address,int item);
    bool StoreResidentSurplus(ResidentNpc& npc,bool poweredOrder);
    std::array<std::vector<int>,17> m_ResidentSupplySites;
    std::vector<int> m_PistolSites,m_AmmoSites;
    static CameraProjection::Point WorkshopBench(int model);
    bool AtWorkStation(ResidentNpc& npc,int destination);
    enum class WorkshopStage { Idle, ShaftOrdered, ShaftReady, Powered, DrillReady, DrillCollected };
    enum class OreOrder { None, Pending, Ready };
    struct CityWorkshop {
        int site=-1, worker=-1;
        WorkshopStage stage=WorkshopStage::Idle;
        bool heard=false;
        int cellOwner=-1;
        OreOrder oreOrder=OreOrder::None;
    };
    std::array<CityWorkshop,10> m_CityWorkshops{};
    void AssignCityWorkshops();
    int PlayerCity() const;
    int WorkshopCityAt(int site) const;
    bool HasDrill() const;
    static constexpr int kWorkshopMaterialCost=1;
    static constexpr int kOreBatchSize=2;
    bool CanOperateWorkSite(int site);
    bool UsePlayerWorkshop();
    void RefineOreDirectly(CityWorkshop& shop);
    void OrderOreRefining(CityWorkshop& shop,int speaker=-1);
    void CollectRefinedOre(CityWorkshop& shop);
    void UpdateOreOrder(ResidentNpc& npc,CityWorkshop& shop,float dt);
    void SettleOreOrder(CityWorkshop& shop,PlayerInventory& destination);
    bool ActivateWorkshop(CityWorkshop& shop,bool usePlayerShaft);
    void FinishWorkshopDrill(CityWorkshop& shop,bool player);
    int RemainingPowerCharges(const Facility& site) const;
    std::string PowerStationNote(const Facility& site) const;
    bool UsePowerStation(bool allowRepair=true);
    void UpdatePoweredWork(ResidentNpc& npc,CityWorkshop& shop,float dt);
    std::string PoweredWorkshopNote(int city) const;
    void FinishResidentWork(ResidentNpc& npc);
    mutable std::unordered_map<uint64_t,int> m_OutdoorStepCosts;
    WalkTile ResidentRouteStart(const ResidentNpc& npc) const;
    struct DistrictGuard;
    std::vector<WalkTile> VillagePath(WalkTile start,WalkTile goal,int margin=20,
        const DistrictGuard* avoid=nullptr,bool pedestrian=false) const;
    int PedestrianCost(WalkTile from,WalkTile to) const;
    void ClearResidentLane(ResidentNpc& npc);
    std::vector<WalkTile> ResidentWorkPath(const ResidentNpc& npc,WalkTile start,WalkTile goal) const;
    void InitializeVillageWalk();
    void PlaceWaterStation();
    bool NearWaterPoint() const;
    int m_LocalWorkshop=-1,m_LocalField=-1,m_LocalWorker=-1;
    enum class GuardState { Idle, Warning, Pursuit, Windup, Recovering };
    static constexpr int PlayerTarget=-1, NoTarget=-2;
    static constexpr float kGuardWarningSeconds=1.5f, kGuardPursuitLimit=1.9f;
    bool CanSalvage(int index) const;
    void SalvageGuard(int index);
    bool ApplyBandage(bool improvised);
    enum class GuardAttack { Pulse, Laser, Drop };
    struct DistrictGuard {
        int district=-1,target=NoTarget;
        GuardState state=GuardState::Idle;
        float timer=0.f,offset=0.f;
        WalkTile home{},approach{};
        bool patrol=false, outbound=true, facingRight=true;
        bool Surveyor() const {return patrol && ((unsigned(home[0])*2654435761u+unsigned(home[1])*65537u)&65536u);}
        GuardAttack Attack() const { return !patrol?GuardAttack::Pulse:Surveyor()?GuardAttack::Drop:GuardAttack::Laser; }
        static constexpr float ChargeSeconds=1.2f,FlashSeconds=.58f;
        static constexpr float PulseRadius=.85f,DropRadius=.34f,BeamWidth=.13f;
        float Damage() const { return Attack()==GuardAttack::Pulse?24.f:Attack()==GuardAttack::Laser?30.f:36.f; }
        float Reach() const { return !patrol?PulseRadius:Surveyor()?1.65f:1.95f; }
        float markX=0,markY=0,flash=0;
        bool locked=false;
        std::vector<int> struck;
        static constexpr float WaveSeconds=.24f;
        float WaveRadius(float age) const { return PulseRadius*fminf(1.f,age/WaveSeconds); }
        void Lock(float x,float y);
        bool Covers(float x,float y) const;
        float treadPhase=0.f;
        float health=100.f, collapseRemaining=0.f, impactRemaining=0.f;
        bool disabled=false, salvaged=false;
        float respawnAt=-1.f;
        ActorId actor=0;
        std::array<float,2> Position() const;
    };
    std::vector<DistrictGuard> m_Guards;
    size_t m_OriginalGuardCount=0;
    std::vector<int> m_ResidentThreats;
    void SelectResidentThreat(size_t guardIndex);
    bool UpdateResidentThreat(ResidentNpc& npc,int guardIndex,float dt);
    void ChooseResidentRetreat(ResidentNpc& npc,const DistrictGuard& guard);
    void PlaceSupplyGuards();
    void ExpandDistrictPopulation();
    void ClearHomePatrols();
    size_t m_OriginalResidents=0;
    // Residents appear in each overlapping guard search strip, in original resident order.
    std::array<std::vector<int>,kWorldSide/32+1> m_GuardCandidates;
    static int GuardStrip(float x);
    void IndexGuardCandidates();
    mutable std::array<int,11> m_EquipmentState{};
    mutable std::wstring m_EquipmentLabel;
    std::wstring m_RenderedPrompt;
    void ResolveGuardArea(DistrictGuard& guard,float elapsed,bool initial);
    void UpdateSupplyGuard(DistrictGuard& guard,float dt);
    void DrawGuardAttack(const DistrictGuard& guard,float x,float y);
    WalkTile m_WaterPoint{};
    int m_CisternSite=-1;
    int m_WaterServings=8;
    bool m_WaterInspected=false;
    enum class PumpState { Broken, Diagnosed, Repaired, Operational };
    PumpState m_PumpState=PumpState::Broken;
    int m_PumpReserve=8;
    GameSound::Events m_Sounds;
    void UpdateSoundscape(float dt);
    void SpatialSound(GameSound::Cue cue,float x,float y,float range,float strength=1.f);
    void ItemSound(int item);
    bool OpenFridge() const;
    void RestEndSound();
    float m_AudioClock=0,m_ThunderDelay=0,m_Lightning=0,m_StartPower=0;
    int m_GridAudio=-1;
    float m_AudioCrowd=0,m_AudioGrid=0,m_AudioDanger=0,m_AudioLamp=0;
    std::array<GameSound::Drive,3> m_RobotAudio{};
    float m_PumpFlowUntil=0.f;
    int m_LastPumpVisitor=-1;
    bool TryResidentPumpDrink(int index);
    std::string PumpNote() const;
    std::vector<WalkTile> m_FieldPath,m_WorkshopPath;
    struct DistrictStreetGrid;
    void InitializeExploration();
    void GenerateRoadNetwork(std::array<DistrictStreetGrid,29>& centers);
    void PlaceFacilities(const std::array<DistrictStreetGrid,29>& centers,std::vector<unsigned char>& occupied,std::array<int,29>& textileCount);
    void ConnectFacilityEntrances();
    void PlaceOrdinaryBuildings(std::vector<unsigned char>& occupied,std::array<int,29>& textileCount);
    bool IsPaintableRoad(int x,int y) const;
    void RemoveRoadStubs(const std::vector<unsigned char>& occupied);
    void GenerateStreetSurfaces(const std::vector<unsigned char>& occupied);
    void GenerateBridgeSpans();
    void PopulateStartingSettlements();
	int UrbanZoneAt(int x,int y,int city) const;
	void RebuildSceneGraph();
	void SyncSceneActors();
	bool IsActorActive(ActorId id) const;
	int FindNearbyFacility() const;
    int InteractionSiteType() const;
	int FacilityAt(int x, int y) const;
	std::string FacilityAddress(const Facility& site) const;
	static std::string FacilityAddress(const Facility& site, const std::vector<unsigned char>& roads);
	std::string FacilityName(const Facility& site) const;
	static std::string FacilityName(const Facility& site, uint32_t seed);
	std::string FacilitySignText(const Facility& site) const;
	std::string FacilityTypeName(const Facility& site) const;
	static std::string DistrictName(int district);
	std::string DirectionTo(float x,float y,float nearby=4.f) const;
	std::string InspectionText(const Facility& site) const;
	void DrawFacility(int index,float x,float y);
    std::string BuildingAddress(const BuildingParcel& parcel) const;
    static std::string BuildingAddress(const BuildingParcel& parcel, const std::vector<unsigned char>& roads);
    int FindNearbyBuilding() const;
    void OpenInspectionText(const std::string& text);
	void RefreshLocation();
	std::vector<Facility> m_Facilities;
	std::vector<Village> m_Villages;
	int m_PublicKnowledge=0;
	int m_PlayerDiscovery=0;
    std::string WorkshopResearchNote(int city) const;
	std::vector<ActorId> m_FacilityActors;
	std::vector<Terrain> m_Terrain;
	std::vector<unsigned char> m_RailTiles;
	std::vector<unsigned char> m_ProtectedRoads;
    struct RoadCorridor {int x,y,halfWidth,lanes;};
    std::vector<RoadCorridor> m_RoadCorridors;
    struct RoadPaintSegment {
        float x,y,halfWidth;
        bool alongX,nearJunction;
        int crossingDirection;
        bool bridgeDeck=false,bridgeApproach=false;
        // Whole lanes meet at the centre seam on regular roads.
        int lanes() const {return int(halfWidth);}
        float boundary(int lane) const {return halfWidth-(lanes()-lane);}
    };
    bool IsRoadPaintVisible(const RoadPaintSegment& road) const;
    std::vector<RoadPaintSegment> m_RoadPaintSegments;
    std::vector<unsigned char> m_JunctionTiles;
    std::vector<int> m_FormerRoadEdges; // Sorted frontage cells reclaimed for pedestrians.
    std::vector<unsigned char> m_RoadClasses; // 0 pedestrian, 1 street, 2 road, 3 avenue
	std::array<City, 10> m_Cities = {{}};
	int m_StartCity = 0;
	std::vector<int> m_FacilityCenters;
	std::vector<bool> m_FacilityFootprints;
    std::vector<BuildingParcel> m_Buildings;
    std::vector<int> m_BuildingCenters;
    struct RenderIndex {
        void Build(const std::vector<BuildingParcel>& buildings,const std::vector<RoadPaintSegment>& paint);
        void SelectBuildings(const std::vector<BuildingParcel>& buildings,int centerX,int centerY,int radius,std::vector<int>& candidates) const;
        std::vector<std::vector<int>> columns;
        std::vector<size_t> roadOrder,visiblePaint;
        std::vector<int> buildingCandidates;
    };
    RenderIndex m_RenderIndex;
    void PrefetchBuildingModels(int centerX,int centerY,int viewRadius);
    std::vector<unsigned char> m_BuildingFootprints;
    std::vector<unsigned char> m_BuildingAccess;
    std::vector<unsigned char> m_FacilityAccess;
    std::vector<unsigned char> m_SidewalkTiles;
    std::vector<unsigned char> m_CrosswalkTiles;
    std::vector<unsigned char> m_UrbanZones;
    std::vector<unsigned char> m_BridgeRunTiles;
    std::vector<unsigned char> m_BridgeApproachPaving;
    std::vector<BridgeSpan> m_BridgeSpans;
    std::vector<unsigned char> m_StreetPropTiles;
    bool HasPlacedStreetProp(size_t cell) const {
        return !m_StreetPropTiles.empty() && m_StreetPropTiles[cell]!=0;
    }
	std::array<int, 5> m_Knowledge = {{1, 0, 0, 0, 0}};
	bool m_KnowsMorse = false;
	bool m_KnowsEnglish = false;
	int m_RadioCount = 0;
	int m_MorseCount = 0;
	int m_JournalIndex = 0;
    enum class Milestone { Water, Power, Knowledge, Succession, Count };
    struct ChronicleEntry {float at;int city,person;Milestone kind;};
    std::vector<ChronicleEntry> m_Landmarks;
    void MarkProgress(int city,Milestone kind);
    unsigned m_FirstSteps=0;
    bool m_Investigating=false,m_Comparing=false;
    int m_Hypothesis=0;
    unsigned m_CheckedPredictions=0;
    // Original site IDs provide provenance even after a change of character.
    std::array<int,5> m_Transcripts{{-1,-1,-1,-1,-1}};
    static int TraceType(int type);
    std::string TraceNote(int site,int type) const;
    size_t m_RequestCursor=0;
	float m_BagSiteCheckTimer = 0.f;
	std::string m_LocationText;
	bool CanWalk(float x,float y,const InteriorTarget* doorway=nullptr) const;
    bool BuildingBlocksPoint(float x,float y,float radiusMetres,int doorway=-1) const;
    bool FacilityBlocksPoint(float x,float y,float radiusMetres,int doorway=-1) const;
	float Noise(int x, int y, int salt) const;
	bool CanReachResident(const MovementLocation& origin,const ResidentNpc& npc,float distance) const;
	int FindNearbyResident() const;
	int FindNearbyItem() const;
    void CollectGroundLoot(int index);
    void UseLootSupply(int item);
	bool IsNearEquipmentCache() const;
	    AttackTrace TraceAttack() const;
    void DrawAttackTrace();
    void AdvanceReload(float deltaTime);
    AttackTrace m_Attack;
    bool m_InCombat=false;
    bool m_Aiming=false;
	void InterruptGuard(int index,float power,int attacker=PlayerTarget);
    bool SeekResidentGear(ResidentNpc& npc);
    void ResidentDefense(int id,float dt);
    AttackTrace TraceAttack(float x,float y,float yaw) const;
    void FireGuard(DistrictGuard& guard,float elapsed);
	void WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const;
    void ActorWorldToScreen(float worldX,float worldY,float* screenX,float* screenY,bool player=false) const;
    float AlleyHeightOffsetAt(float worldX,float worldY) const;
    Background::AlleySurface::Profile AlleyProfileAt(int cell) const;
	void DrawGround(double* backgroundDrawMs);
    struct RenderActor { float x,y; int kind,index; std::size_t order; };
    std::vector<RenderActor> m_VisibleRenderActors;
    enum class TerrainDecorationState : unsigned char { Unknown, Absent, Present };
    std::vector<TerrainDecorationState> m_TerrainDecorations;
    struct LandCoverSamples {
        int firstX=0,firstY=0,side=0;
        std::vector<unsigned char> bytes;
    };
    LandCoverSamples m_LandCoverSamples;
    void DrawLandCover(int centerX,int centerY,int radius);
    void DrawWorldBackground();
    void PrepareWorldBackground();
    struct BackgroundRequest;
    struct PreparedBackground;
    struct BackgroundPreparer;
    PreparedBackground BuildBackground(const BackgroundRequest& request) const;
    void PrefetchBackground(BackgroundRequest request);
    void QueueBackgroundPreparation(BackgroundRequest request);
    std::unique_ptr<BackgroundPreparer> m_BackgroundPreparer;
    struct PreviousScene;
    std::unique_ptr<PreviousScene> m_PreviousScene;
    void DrawFacadeShadows();
    void InitializeBackgroundPilot();
    void InitializeBlockGround();
    void InitializeBlockAlleys();
    void InitializeAlleySurfaces();
    bool IsOpenLotGround(int x,int y,Terrain terrain) const;
    bool IsBackgroundPilot(int x,int y) const;
    int m_BackgroundPilotX=0,m_BackgroundPilotY=0;
    int m_BackgroundPilotHalfX=0,m_BackgroundPilotHalfY=0;
    std::vector<unsigned char> m_BackgroundCrossings;
    std::vector<unsigned char> m_BlockGround,m_AlleyLinks;
    void InitializeStreetscape();
    std::vector<unsigned char> m_Streetscape; // Offset from StreetLamp, plus one.
    std::vector<unsigned char> m_RiverRoadLandings;
    std::vector<unsigned char> m_AlleySurfaceEdges,m_AlleyDepthCm;
    bool m_BackgroundPilotEnabled=true;
    bool m_BackgroundReferenceLook=false;
    bool m_GroundLightingEnabled=true;
    int m_BackgroundCenterX=999999,m_BackgroundCenterY=999999,m_BackgroundRadius=0;
    int m_BackgroundWidth=0,m_BackgroundHeight=0;
    unsigned m_BackgroundStageHash=0;
    Background::RenderMesh m_BackgroundMesh;
    std::vector<Background::GroundOccluder> m_BackgroundOccluders;
	void DrawTerrainDecoration(float worldX, float worldY, float screenX, float screenY);
	void DrawUrbanDebris(int x, int y, float screenX, float screenY, bool tree);
	bool FindBuildingFrontage(int tileX, int tileY, int* facingX, int* facingY, int* distance,int minimumDistance=2,int maximumDistance=4) const;
    int BuildingAt(int tileX,int tileY) const;
	void DrawBuildingFootpath(int tileX, int tileY, int facingX, int facingY, int distance);
	void DrawBuilding(int tileX, int tileY, float screenX, float screenY);
    bool StreetPropAt(int tileX,int tileY,StreetPropSpec* result) const;
    int FuturePropStateAt(int x,int y) const;
	void DrawStreetProp(int tileX, int tileY, float screenX, float screenY, float elapsedSeconds);
	void DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player = false,float gaitPhase=0.f);
	void DrawLevelObject(int kind, int index, float elapsedSeconds);
	void PrintGeneratedNpcDialogue(int npc);
	void SetDialogue(const std::string& utf8Text,int speaker=-1);
    void SetDialogue(const std::wstring& text,int speaker=-1);
    void NotifyPickup(int item);

	uint32_t m_WorldSeed = 0;
    WorldContent::LayoutVersion m_Layout;
	int m_StartX = 0, m_StartY = 0;
	Renderer* m_Renderer = nullptr;
	SceneGraph m_SceneGraph;
	ActorId m_PlayerActor = 0;
	ActorId m_EquipmentCacheActor = 0;
	std::vector<ActorId> m_ResidentActors;
	std::array<ActorId, 8> m_LootActors = {{}};
	int m_WindowWidth = 0;
	int m_WindowHeight = 0;
	int VisibleTileRadius() const;
	int ActiveChunkRadius() const;
	float m_PlayerX = 0.f;
	float m_PlayerY = 0.f;
	void FrameInterior();
    void SetSiteLife(int address);
    std::vector<int> m_Occupied;
    void BeginCameraBlend();
    float m_BlendStart=-1.f,m_FromX=0,m_FromY=0,m_FromZoom=1;
    int m_FramedModel=-1,m_FramedFloor=-1,m_FramedFacing=0;
    float m_FrameX=0,m_FrameY=0,m_FrameWidth=0,m_FrameHeight=0,m_FrameRise=0;
    float m_CameraX = 0.f;
	float m_CameraY = 0.f;
	float m_Health = 100.f;
	float m_Stamina = 100.f;
	float m_Thirst = 74.f;
    float m_Satiety=75.f,m_Fatigue=10.f;
    bool m_Sleeping=false;
    float m_WakeAt=0.f,m_SleepStart=0.f,m_SleepStartFatigue=0.f;
    bool m_SleepOnSofa=false;
    int m_RestIndex=-1;
    bool m_Wrapped=false;
    int m_InjurySite=0; // 0 none, 1 arm, 2 leg, 3 torso
    bool m_Bleeding=false;
    float m_WoundRestRemaining=0.f;
	float m_Contamination = 8.f;
	PlayerWeapons m_Weapons;
	bool m_MoveLeft = false;
	bool m_MoveRight = false;
	bool m_MoveUp = false;
	bool m_MoveDown = false;
	bool m_PlayerMoving = false;
    bool m_RunHeld=false;
    int m_PlayerFacing=0;
    float m_PlayerYaw=PlayerMotion::FacingAngle(0);
    PlayerMotion::State m_PlayerMotion=PlayerMotion::Idle;
    PlayerMotion::GroundVelocity m_PlayerVelocity;
    float m_PlayerPoseSpeed=0.f,m_PlayerGaitPhase=0.f,m_PlayerIdlePhase=0.f;
    float m_PlayerEntryDistance=0.f;
	int m_NpcConversationCount = 0;
    int m_ConversingResident=-1;
	std::wstring m_DialogueText;
	std::vector<std::wstring> m_DialoguePages;
	size_t m_DialoguePage = 0;
	float m_DialogueRemaining = 0.f;
	bool m_InspectionPanel = false;
    bool m_MapOpen=false,m_VitalsOpen=false;
    int HourStamp() const {return int(DayLighting::WorldStartHour+m_WorldSeconds/DayLighting::SecondsPerHour);}
    void RecordVitals();
    std::vector<VitalSample> m_VitalLog;
    StreetMap m_StreetMap;
    MiniMap m_MiniMap;
    bool m_MapDirty=true;
    void BuildPlaces(std::vector<MapPlace>& places);
    void RefreshMapCanvas();
    void DrawBuildingLayer(const MapPlace& selected);
    void DrawMapPin(const MapPlace& selected);
    MapPlace BuildingPin(int site);
    void DrawMapRaster(std::vector<unsigned>& pixels,int width,int height,float cx,float cy,float scale) const;
    void LearnAddress(int resident);
    MapPlace m_Destination{};
    bool m_BagOpen=false;
    float m_FlashlightCharge=0.f;
    bool m_FlashlightOn=false;
    int m_Outfit=-1,m_HandTool=-1;
    bool m_Boots=false;
    float m_CookUntil=0.f;
    int m_Recipe=-1,m_InterruptedRecipe=-1;
    float m_InterruptedSeconds=0.f;
    std::wstring CraftProgress() const;
    int m_FavoriteRecipe=-1;
    bool m_CraftingOpen=false;
    int m_CraftPage=0;
    std::array<RecipeEntry,3> m_RecipeRows{};
    void StepHousehold(float dt);
    bool CanShareFurniture(int address) const;
    void WashAtBasin(int address);
    float m_Stress=0.f,m_RecreationReady=0.f;
    float m_Wetness=0.f,m_Chill=0.f;
    void UpdateExposure(float dt,float rain);
    int ClothingFlags() const {
        return (m_Boots?16:0) | (m_Wetness>=25.f?32:0) | (m_Contamination>=55.f?64:0);
    }
    void TryHouseholdItem(int item);
    std::wstring RecipeError(int index) const;
    enum class BackpackState { Worn, PuttingDown, Grounded, Approaching, PickingUp };
    BackpackState m_BackpackState=BackpackState::Worn;
    MovementLocation m_BackpackGround{};
    int m_BackpackFacing=0;
    float m_BackpackAction=0.f,m_BackpackSettle=0.f,m_BackpackStartTurn=0.f;
    float m_BackpackApproachSpeed=0.f,m_BackpackStartSpeed=0.f,m_BackpackStartIdlePhase=0.f;
    std::wstring m_BagResult;
    enum BagGroup { AllItems, FoodGroup, CareGroup, ClothesGroup, GearGroup, MaterialGroup, GroupCount };
    int m_BagFilter=AllItems;
    static int ItemGroup(int item);
    void OpenWardrobe();
    void RefreshBag(int group);
    std::vector<Notice> m_Notices;
    bool m_PickupNotice=false;
    int m_BagPage=0,m_FeedbackItem=-1,m_BagSite=-1;
    unsigned m_BagRevision=0;
    std::vector<BagEntry> m_BagItems;
	std::vector<ResidentNpc> m_Residents;
	std::array<LootItem, 8> m_Loot =
	{{
		{ ItemArt::Water, 0.f, 0.f, false },
		{ ItemArt::Ration, 0.f, 0.f, false },
		{ ItemArt::Medkit, 0.f, 0.f, false },
		{ ItemArt::Chip, 0.f, 0.f, false },
		{ ItemArt::Upgrade, 0.f, 0.f, false },
		{ ItemArt::CleanCloth, 0.f, 0.f, false },
		{ ItemArt::Thread, 0.f, 0.f, false },
		{ ItemArt::Bandage, 0.f, 0.f, false },
	}};
};
