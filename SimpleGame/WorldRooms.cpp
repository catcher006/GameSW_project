#include "stdafx.h"
#include <tuple>
#include <set>
#include "PrototypeWorld.h"
#include "FacilityArtRules.h"
#include "BuildingModel.h"
#include "BuildingInterior.h"
#include "Renderer.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "FacilityCatalog.h"
#include "FacilityBalance.h"
#include "UrbanPlanning.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <climits>
#include <limits>
#include <iostream>
#include <iterator>
#include <queue>
#include "WorldExplorationInternal.h"

namespace {
// The first slot is characteristic of the site. The others are drawn without
// replacement; the renewable harvest model has a separate, stable slot (1).
using SupplySet=std::array<int,6>;
SupplySet RoomStock(int type) {
    using namespace ItemArt;
    // Same order as FacilityCatalog. A room samples this list without replacement.
    static constexpr SupplySet stock[]={
        {{Ration,CleanCloth,Jacket,Pot,EmptyBottle,Battery}}, // DetachedResidence
        {{Fiber,Thread,Needle,Boots,Flashlight,Carrot}}, // SharedResidence
        {{Ration,Water,Battery,Flashlight,CleanCloth,Cell}}, // DailySupplyShop
        {{Crop,Potato,Carrot,Water,Grain,Pot}}, // TradeMarket
        {{Wood,BuildingMaterial,Scrap,Ration,Fiber,Cell}}, // CommonStorage
        {{Medkit,Herb,Bandage,CleanCloth,Needle,Water}}, // HealthCenter
        {{Electronics,Record,Fiber,Cell,Water,Ration}}, // EducationArchive
        {{Herb,Grain,Potato,Carrot,Fiber,RawWater}}, // CropProduction
        {{Ration,Crop,Grain,Water,Potato,Carrot}}, // LivestockFood
        {{Ration,Flour,Bread,Pot,Fish,Grain}}, // FoodProcessing
        {{Water,CleanCloth,EmptyBottle,Workwear,Boots,RawWater}}, // PublicWash
        {{Record,Needle,Thread,CleanCloth,Workwear,Jacket}}, // TextileWorkshop
        {{MachinePart,Fuel,Scrap,Record,Water,Cell}}, // TransitTerminal
        {{Water,Ration,MedicalSupplies,Fiber,Record,Cell}}, // PublicShelter
        {{Electronics,Record,Fiber,Water,Ration,Cell}}, // CityAdministrationHall
        {{Cell,Electronics,Record,Fiber,Water,Ration}}, // CentralGovernmentOffice
        {{Electronics,Record,Cell,Water,Fiber,Wood}}, // NationalArchive
        {{Record,Cell,Electronics,MedicalSupplies,Water,Ration}}, // PoliceStation
        {{MedicalSupplies,Bandage,Flashlight,Battery,Boots,Water}}, // FireRescueStation
        {{Ration,Water,Fiber,MachinePart,Record,Cell}}, // PeacetimeGarrison
        {{MachinePart,Scrap,Wire,Electronics,Workwear,Cell}}, // FabricationRepairWorkshop
        {{Stone,Ore,BuildingMaterial,Scrap,Fuel,MachinePart}}, // MineralExtractionSorting
        {{Fiber,Wood,Scrap,Electronics,Stone,BuildingMaterial}}, // WasteResourceRecovery
        {{Ore,Scrap,MachinePart,Stone,Fuel,Record}}, // MetalRefiningAlloyPlant
        {{BuildingMaterial,Clay,Ore,Stone,Record,MachinePart}}, // AdvancedMaterialsPlant
        {{BuildingMaterial,Wood,Stone,Clay,MachinePart,Scrap}}, // ConstructionComponentsFactory
        {{MachinePart,Electronics,BuildingMaterial,Scrap,Record,Cell}}, // PrecisionPartsWorks
        {{MachinePart,BuildingMaterial,Scrap,Fuel,Cell,Electronics}}, // CivilAssemblyWorks
        {{Cell,Electronics,Wire,Glass,Flashlight,Battery}}, // ElectronicsOpticalWorks
        {{Electronics,Record,Cell,MachinePart,Scrap,BuildingMaterial}}, // MicrofabricationFactory
        {{Herb,Fiber,Water,Medkit,Record,Electronics}}, // BiomaterialsPharmaFactory
        {{Record,Electronics,Cell,MachinePart,Fiber,Scrap}}, // InformationElectronicsInstitute
        {{MachinePart,Record,Scrap,Electronics,BuildingMaterial,Cell}}, // MechanicalAppliedPhysicsInstitute
        {{Ore,Clay,Record,BuildingMaterial,MachinePart,Stone}}, // MaterialsNanotechnologyInstitute
        {{Record,Herb,RawWater,Crop,Fiber,Water}}, // LifeEnvironmentInstitute
        {{Fuel,Cell,Wire,Electronics,Battery,SpentBattery}}, // IntegratedPowerFacility
        {{Water,RawWater,EmptyBottle,Glass,Boots,Scrap}}, // IntegratedWaterFacility
        {{Record,Electronics,Cell,MachinePart,Scrap,Fiber}}, // TelecomExchangeControlStation
        {{Cell,Electronics,Record,Scrap,MachinePart,BuildingMaterial}}, // ComputeDataCenter
        {{Record,Electronics,Cell,Fiber,Scrap,MachinePart}}, // PublicBroadcastWarningStation
    };
    static_assert(sizeof(stock)/sizeof(*stock)==int(WorldContent::FacilityType::Count),"Supply coverage");
    return stock[type];
}

int SupplySurface(int type,int item) {
    using T=WorldContent::FacilityType;
    using namespace SupplyMesh;
    if(item==ItemArt::Medkit || item==ItemArt::MedicalSupplies || T(type)==T::HealthCenter ||
       T(type)==T::BiomaterialsPharmaFactory) return Clinic;
    if(item==ItemArt::Record) return Desk;
    if(T(type)==T::DetachedResidence || T(type)==T::SharedResidence) return Desk;
    if(T(type)>=T::FabricationRepairWorkshop || T(type)==T::TextileWorkshop) return Workbench;
    if(T(type)==T::DailySupplyShop || T(type)==T::TradeMarket ||
       (T(type)>=T::CommonStorage && T(type)<=T::FoodProcessing && T(type)!=T::EducationArchive)) return Counter;
    return Desk;
}

std::array<int,6> DecorPalette(int type)
{
    using T=WorldContent::FacilityType;
    using namespace SupplyMesh;
    switch(T(type)) {
    case T::HealthCenter: case T::BiomaterialsPharmaFactory:
        return {{Bed,Bed,Seats,Terminal,LockerBank,Bed}};
    case T::DailySupplyShop: case T::TradeMarket:
        return {{Register,Shelves,Shelves,Freight,Shelves,Planter}};
    case T::DetachedResidence: case T::SharedResidence:
        return {{Sofa,Books,ReadingTable,Terminal,LockerBank,Books}};
    case T::EducationArchive: case T::NationalArchive:
        return {{Books,Books,ReadingTable,Terminal,Books,ReadingTable}};
    case T::PublicShelter: case T::PeacetimeGarrison:
        return {{Bed,Bed,Freight,Seats,Shelves,Bed}};
    case T::PublicWash:
        return {{WashBasin,LockerBank,WashBasin,Seats,LockerBank,WashBasin}};
    case T::FoodProcessing:
        return {{Kitchen,Freight,Shelves,Kitchen,Freight,Kitchen}};
    case T::TransitTerminal:
        return {{Seats,Seats,Planter,Register,Planter,Seats}};
    case T::CommonStorage: case T::CropProduction: case T::LivestockFood:
        return {{Freight,Shelves,Freight,Freight,Register,Shelves}};
    case T::CityAdministrationHall: case T::CentralGovernmentOffice: case T::PoliceStation:
    case T::InformationElectronicsInstitute: case T::TelecomExchangeControlStation:
    case T::ComputeDataCenter: case T::PublicBroadcastWarningStation:
        return {{Terminal,Terminal,Books,Seats,Planter,Terminal}};
    default:
        return {{ToolDesk,ToolRack,Freight,ToolRack,ToolDesk,Terminal}};
    }
}
}

int PrototypeWorld::RoomKey() const
{
    const int site=HomeAddress(m_Interior);
    if(site<0 || m_PlayerFloor<0 || m_PlayerFloor>16) return -1;
    return site*17+m_PlayerFloor;
}

int PrototypeWorld::SupplyKey() const
{
    const int key=RoomKey();
    if(key<0 || IsPlayersHome(key/17) || HomeResident(key/17)>=0 || EstateAddress(key/17)) return -1;
    return key;
}

const std::vector<PrototypeWorld::RoomSupply>& PrototypeWorld::RoomSupplies() const
{
    PrepareRoom();
    return m_SupplyCache;
}

const std::vector<PrototypeWorld::RoomDecor>& PrototypeWorld::RoomDecorations() const
{
    PrepareRoom();
    return m_Decor;
}

void PrototypeWorld::PrepareRoom() const
{
    const int key=RoomKey();
    // A private address still has furniture even though its possessions cannot be looted.
    const bool occupied=key>=0 && SupplyKey()<0;
    const int cacheKey=occupied?key+0x10000000:key;
    if(cacheKey==m_DecorKey) return;
    m_DecorKey=cacheKey;
    BuildRoom(m_Interior,m_PlayerFloor,key,occupied,StarterItemsVisible(),
        m_Decor,m_SupplyCache,m_LootFixtures,m_ProductionDesk);
}

// Resident routing and the visible room use the same deterministic layout.
// Building a route must not replace the player's current furniture/pick cache.
void PrototypeWorld::BuildRoom(const InteriorTarget& room,int floorId,int key,bool occupied,bool starter,
    std::vector<RoomDecor>& decor,std::vector<RoomSupply>& supplies,
    std::vector<int>& fixtures,int& productionDesk) const
{
    productionDesk=-1;
    decor.clear();
    fixtures.clear();
    supplies.clear();
    if(key<0) return;
    const auto* layout=BuildingInterior::Get(room.model);
    const auto* model=ModularBuildings::Get(room.model);
    if(!layout || !model) return;
    using T=WorldContent::FacilityType;
    const int type=room.facility?m_Facilities[room.index].type:m_Buildings[room.index].appearance;
    const bool home=T(type)==T::DetachedResidence || T(type)==T::SharedResidence;
    const auto palette=DecorPalette(type);
    unsigned seed=WorldContent::UrbanHash(m_WorldSeed^unsigned(key+1)*2654435761u);
    auto draw=[&](unsigned bound) {
        seed=1664525u*seed+1013904223u;
        return (seed>>8)%bound;
    };
    const bool turned=room.facingX!=0;
    const float stepX=turned?1.95f:2.96f,stepY=turned?2.96f:1.95f;
    using namespace SupplyMesh;
    const int accent=palette[0]==Bed?WardCart:palette[0]==Sofa?SideTable:
        palette[0]==ToolDesk?Trolley:palette[0]==Register || palette[0]==Freight?Cartons:FileDrawers;
    // Fill rows first. Then search the remaining gaps for small supporting objects.
    // Occupancy is computed from the complete set of supplies, even after pickup.
    const auto fits=[&](CameraProjection::Point p,float wx,float wy,float w,float d,const RoomDecor* moving=nullptr) {
        const float hx=turned?d:w,hy=turned?w:d;
        if(starter && !StarterObjectsClear(p.x,p.y,hx,hy)) return false;
        if(T(type)==T::DetachedResidence) {
            // Keep the stairs, their landing and the path to the front door open.
            if(std::abs(p.x-.60f)<hx+.75f) return false;
            if(floorId==0 && p.x+hx>0 && p.x-hx<layout->entry.x &&
               std::abs(p.y+2.02f)<hy+.62f) return false;
        }
        if(std::abs(p.x-layout->entry.x)<hx+.66f && std::abs(p.y-layout->entry.y)<4.f) return false;
        for(const auto& s:supplies) {
            const float dx=std::abs(s.feet.x-p.x),dy=std::abs(s.feet.y-p.y);
            if(dx*dx+dy*dy<1.55f*1.55f) return false;
            if(dx<hx+(s.fixture>=0?1.32f:.84f) && dy<hy+(s.fixture>=0?1.15f:.84f)) return false;
        }
        const float gap=moving?.30f:.80f;
        for(const auto& s:decor)
            if(&s!=moving && std::abs(WorldContent::TilesToMetres(s.x-wx))<w+s.w+gap &&
               std::abs(WorldContent::TilesToMetres(s.y-wy))<d+s.d+gap) return false;
        for(int i=-2;i<=2;++i) for(int j=-2;j<=2;++j)
            if(!layout->IsFlatInteriorSpot({p.x+i*(hx+.31f)*.5f,p.y+j*(hy+.31f)*.5f,p.z},floorId)) return false;
        return true;
    };
    auto worldPoint=[&](CameraProjection::Point p) {
        const auto offset=ModularBuildings::Rotate(p,room.facingX,room.facingY);
        return CameraProjection::Point{room.x+WorldContent::MetresToTiles(offset.x),
            room.y+WorldContent::MetresToTiles(offset.y),p.z};
    };
    auto slab=[&](const ModularBuildings::Part& part) {
        return part.role==ModularBuildings::Floor && !part.visualOnly && !part.roofAttached &&
            part.name.find("walkway_")!=0 && (std::max)(0,part.floor)==floorId;
    };
    if(starter) {
        for(int i=0;i<4;++i) {
            const auto& left=m_Loot[i*2];
            const auto& right=m_Loot[i*2+1];
            decor.push_back({(left.worldX+right.worldX)*.5f,left.worldY,m_StarterElevation,.81f,.365f,Pantry+i});
        }
    }
    if(!floorId && (T(type)==T::FabricationRepairWorkshop || WorkshopCityAt(key/17)>=0)) {
        const auto p=WorkshopBench(room.model);
        const auto at=worldPoint(p);
        if(layout->IsFlatInteriorSpot(p,0)) {
            if(WorkshopCityAt(key/17)>=0) productionDesk=int(decor.size());
            decor.push_back({at.x,at.y,p.z,.97f,.44f,ToolDesk});
        }
    }
    if(floorId==0 && m_CisternSite>=0 && HomeAddress(room)==m_CisternSite) {
        bool installed=false;
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            for(float y=b.y-1.2f;y>a.y+1.f && !installed;y-=.5f)
            for(float x=a.x+1.f;x<b.x-1.f && !installed;x+=.5f) {
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                if(!fits(p,at.x,at.y,.62f,.86f)) continue;
                decor.push_back({at.x,at.y,p.z,.62f,.86f,Cistern});
                installed=true;
            }
            if(installed) break;
        }
    }
    // The house perimeter is fitted before loot. Prioritize a bed even when the
    // address has no owner, and leave room beside it to stand and interact.
    if(home) {
        const auto style=draw(Styles);
        for(int asset:{HomeBed,Kitchen,Wardrobe,WashBasin,Sofa,ReadingTable}) {
            if(floorId>0 && (asset==Kitchen || asset==WashBasin)) continue;
            const int id=asset+int((style+draw(2))%Styles)*StyleSize;
            const auto& bounds=SupplyMesh::asset(id).bounds;
            const float w=(std::max)(-bounds.minimum.x,bounds.maximum.x);
            const float d=(std::max)(-bounds.minimum.y,bounds.maximum.y);
            const float hx=turned?d:w,hy=turned?w:d;
            const bool farSide=asset==HomeBed || asset==Wardrobe;
            const bool right=asset==Kitchen || asset==Sofa;
            bool placed=false;
            for(const auto& part:model->parts) {
                if(!slab(part)) continue;
                const auto a=part.bounds.minimum,b=part.bounds.maximum;
                if(b.x-a.x<.9f || b.y-a.y<.9f) continue;
                const float marginX=(std::min)(hx+.80f,(b.x-a.x)*.5f);
                const float marginY=(std::min)(hy+.80f,(b.y-a.y)*.5f);
                for(float dy=marginY;!placed && dy<=b.y-a.y-marginY+.001f;dy+=.48f)
                for(float dx=marginX;!placed && dx<=b.x-a.x-marginX+.001f;dx+=.48f) {
                    const CameraProjection::Point p{right?b.x-dx:a.x+dx,farSide?b.y-dy:a.y+dy,b.z};
                    const auto at=worldPoint(p);
                    if(!fits(p,at.x,at.y,w,d)) continue;
                    decor.push_back({at.x,at.y,p.z,w,d,id});
                    placed=true;
                }
                if(placed) break;
            }
        }
    }
    if(!occupied) {
        const auto rule=ResourceFor(type);
        const bool harvest=floorId==0 && rule.item>=0 && rule.stock>0;
        auto stock=RoomStock(type);
        // Prioritize a visible charging cell without renumbering saved cabinet slots.
        if(T(type)==T::TransitTerminal || T(type)==T::DailySupplyShop ||
           T(type)==T::CommonStorage || T(type)==T::IntegratedPowerFacility) {
            auto cell=std::find(stock.begin(),stock.end(),ItemArt::Cell);
            if(cell!=stock.end()) std::iter_swap(stock.begin(),cell);
        }
        // Vacant households need not all have the same first pantry item.
        if(home) std::swap(stock[0],stock[draw(unsigned(stock.size()))]);
        // Keep a signature find and shuffle the other distinct products.
        for(unsigned i=unsigned(stock.size()-1);i>1;--i) std::swap(stock[i],stock[1+draw(i)]);
        size_t next=0;
        const bool ammo=floorId==0 && (T(type)==T::PoliceStation || T(type)==T::PeacetimeGarrison ||
            T(type)==T::FireRescueStation || T(type)==T::CommonStorage || T(type)==T::PublicShelter);
        auto nextItem=[&]() -> int {
            if(floorId==0 && supplies.empty() && (T(type)==T::PoliceStation || T(type)==T::PeacetimeGarrison))
                return ItemArt::Pistol;
            if(ammo && supplies.size()==2) return ItemArt::Ammo;
            if(harvest && supplies.size()==1) return rule.item;
            while(next<stock.size() && harvest && stock[next]==rule.item) ++next;
            return next==stock.size()?-1:stock[next++];
        };
        const unsigned target=home?2+draw(2):3+draw(4);
        // Select only reachable display surfaces. A smaller room can contain fewer
        // finds. Empty tables still stand after an item has been collected.
        int item=nextItem();
        for(int pass=0;pass<3 && item>=0;++pass) for(const auto& part:model->parts) {
            if(item<0 || !slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            if(b.x-a.x<.9f || b.y-a.y<.9f) continue;
            const bool loose=pass==2 && supplies.size()<(harvest?2u:1u);
            if(pass==2 && !loose) break;
            const float w=loose?.42f:.63f,d=loose?.30f:.40f;
            const float hx=turned?d:w,hy=turned?w:d;
            for(int attempt=0;attempt<44 && item>=0;attempt++) {
                const float u=.04f+.92f*(draw(1000)*.001f),v=.04f+.92f*(draw(1000)*.001f);
                float x=a.x+u*(b.x-a.x),y=a.y+v*(b.y-a.y);
                if(pass==0 && attempt<24) {
                    if(attempt%2) x=attempt%4==1?a.x+hx+.83f:b.x-hx-.83f;
                    else y=attempt%4==0?a.y+hy+.83f:b.y-hy-.83f;
                }
                if(b.x-a.x>12.f && std::abs(x-layout->entry.x)<hx+.67f) continue;
                if(b.y-a.y>14.f && std::abs(y-(a.y+b.y)*.5f)<hy+.70f) continue;
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                if(!layout->IsFlatInteriorSpot(p,floorId) || !fits(p,at.x,at.y,w,d)) continue;
                supplies.push_back({p,at.x,at.y,item,harvest && supplies.size()==1,
                    loose?-1:SupplySurface(type,item)});
                item=supplies.size()>=target?-1:nextItem();
                if(pass==0) break;
            }
        }
    }
    for(int pass=0;pass<3;++pass) {
        const bool compact=pass==2;
        const float w=compact?.37f:1.04f,d=compact?.39f:.50f;
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            if(b.x-a.x<1.4f || b.y-a.y<1.4f) continue;
            const int cols=(std::max)(1,int((b.x-a.x)/(pass?.58f:stepX)));
            const int rows=(std::max)(1,int((b.y-a.y)/(pass?.58f:stepY)));
            const unsigned phase=(unsigned(key)+m_WorldSeed)%6;
            const int cells=rows*cols;
            // For very large slabs sample the full area rather than stopping at the first edge.
            const int checks=(std::min)(cells,pass?3400:600);
            for(int n=0;n<checks;++n) {
                const int cell=int((double(n)+.5)*cells/checks);
                const int row=cell/cols,col=cell%cols;
                const float x=a.x+(col+.5f)*(b.x-a.x)/cols;
                const float y=a.y+(row+.5f)*(b.y-a.y)/rows;
                // Two continuous aisles through large rooms. Leave the doorway approach clear.
                const float hx=turned?d:w,hy=turned?w:d;
                if(b.x-a.x>12.f && std::abs(x-layout->entry.x)<hx+.67f) continue;
                if(b.y-a.y>14.f && std::abs(y-(a.y+b.y)*.5f)<hy+.70f) continue;
                const CameraProjection::Point p{x,y,b.z};
                if(!layout->IsFlatInteriorSpot(p,floorId)) continue;
                const auto offset=ModularBuildings::Rotate(p,room.facingX,room.facingY);
                const float wx=room.x+WorldContent::MetresToTiles(offset.x);
                const float wy=room.y+WorldContent::MetresToTiles(offset.y);
                if(!fits(p,wx,wy,w,d)) continue;
                const int lane=turned?col:row;
                const unsigned bay=unsigned((turned?row:col)/3);
                const unsigned variation=WorldContent::UrbanHash(phase+bay*71u+lane*13u);
                if(!home && ((b.x-a.x)*(b.y-a.y)>300.f) &&
                   (variation%6==0 || (compact && variation%3!=0))) continue;
                int asset=palette[(lane+phase+bay)%palette.size()];
                const float u=(x-a.x)/(b.x-a.x),v=(y-a.y)/(b.y-a.y);
                // Group the public area by the entrance, with beds or stacks farther in.
                if(accent==WardCart) {
                    if(v<.26f) asset=u<.45f?Seats:Terminal;
                    else if(u<.13f || u>.87f) asset=LockerBank;
                    else asset=Bed;
                } else if(palette[0]==Books) {
                    asset=u<.42f?Books:v>.65f?Terminal:ReadingTable;
                } else if(palette[0]==Register) {
                    asset=v<.25f?Register:u<.8f?Shelves:Freight;
                }
                if(home) {
                    // One furnished household, not a repeating showroom.
                    const int detail[]={Books,Terminal,Planter,SideTable,FileDrawers};
                    asset=detail[(decor.size()+phase)%5];
                    if(decor.size()>=8 && !compact) continue;
                    if(decor.size()>=16) break;
                }
                if(decor.empty() && !home) asset=palette[0];
                if(compact) {
                    const unsigned variant=(col*7u+row*11u+phase)%9;
                    asset=variant<2?Planter:accent;
                    if(variant>=6) {
                        if(accent==WardCart) asset=v<.26f?FileDrawers:SideTable;
                        else if(accent==Trolley || accent==FileDrawers) asset=Cartons;
                        else if(accent==SideTable) asset=FileDrawers;
                    }
                }
                if(home && compact && std::hypot(x-layout->entry.x,y-layout->entry.y)<2.8f) asset=ShoeRack;
                if(home && asset==SideTable) {
                    int lamps=0;
                    for(const auto& f:decor) if(kind(f.asset)==SideTable) ++lamps;
                    if(lamps>=2) asset=(row+col)%2?FileDrawers:Planter;
                }
                const unsigned wear=WorldContent::UrbanHash(m_WorldSeed^unsigned(key)*2654435761u^
                    unsigned(cell+1)*15731u^unsigned(pass)*1013u);
                asset+=int(wear%Styles)*StyleSize;
                const auto& bounds=SupplyMesh::asset(asset).bounds;
                const float width=(std::max)(w,(std::max)(-bounds.minimum.x,bounds.maximum.x));
                const float depth=(std::max)(d,(std::max)(-bounds.minimum.y,bounds.maximum.y));
                if((width>w || depth>d) && !fits(p,wx,wy,width,depth)) continue;
                decor.push_back({wx,wy,b.z,width,depth,asset});
                if(!occupied && (wear>>8)%4==0) {
                    auto& group=decor.back();
                    const float dx=((wear>>15)%101*.01f-.5f)*width;
                    const float dy=(wear&128?1.f:-1.f)*(depth+.43f);
                    const auto local=ModularBuildings::InverseRotate({dx,dy,0},room.facingX,room.facingY);
                    if(layout->IsFlatInteriorSpot({p.x+local.x,p.y+local.y,b.z},floorId)) {
                        group.scatterX=wx+WorldContent::MetresToTiles(dx);
                        group.scatterY=wy+WorldContent::MetresToTiles(dy);
                        const bool chips=accent==Trolley || accent==Cartons || (wear&256);
                        group.scatter=Scatter+(chips?2:0)+int((wear>>22)&1);
                    }
                }
            }
        }
    }
    // Append fixed appliances without shifting legacy furniture or pickup IDs.
    if(home && !floorId) {
        RoomDecor appliance{};
        float best=1.e9f;
        auto kitchen=std::find_if(decor.begin(),decor.end(),[](const RoomDecor& d){return kind(d.asset)==Kitchen;});
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            for(float y=a.y+.70f;y<b.y-.65f;y+=.38f)
            for(float x=a.x+.70f;x<b.x-.65f;x+=.38f) {
                const float edge=(std::min)({x-a.x,b.x-x,y-a.y,b.y-y});
                if(edge>1.7f) continue;
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                const float score=edge+(kitchen==decor.end()?0.f:WorldContent::TilesToMetres(std::hypot(at.x-kitchen->x,at.y-kitchen->y)));
                if(score>=best || !fits(p,at.x,at.y,.36f,.40f,&appliance)) continue;
                best=score;appliance={at.x,at.y,b.z,.36f,.40f,Fridge};
            }
        }
        if(best<1.e9f) decor.push_back(appliance);
        else {
            for(auto& d:decor) if(d.w>=.36f && d.d>=.40f &&
                (kind(d.asset)==Terminal || kind(d.asset)==Books || kind(d.asset)==ReadingTable)) {
                d.asset=Fridge;break;
            }
        }
    }
    if(!occupied) {
        // Spread each room's stock across distant shelves rather than the first row.
        for(int i=0;i<int(decor.size());++i) {
            const auto& d=decor[i];
            if(isContainer(d.asset) && d.asset!=Fridge) fixtures.push_back(i);
        }
        // Small rooms may have no storage furniture in the original layout.
        if(fixtures.size()<2) for(int i=int(decor.size())-1;i>=0 && fixtures.size()<2;--i) {
            auto& d=decor[i];
            if(i==productionDesk || isContainer(d.asset) || isRest(d.asset) ||
               d.asset==Cistern || kind(d.asset)==ToolDesk || kind(d.asset)==Kitchen ||
               kind(d.asset)==WashBasin) continue;
            const auto& bounds=SupplyMesh::asset(Cartons).bounds;
            if(d.w<(std::max)(-bounds.minimum.x,bounds.maximum.x) ||
               d.d<(std::max)(-bounds.minimum.y,bounds.maximum.y)) continue;
            d.asset=Cartons;fixtures.push_back(i);
        }
        for(size_t k=0;k<fixtures.size() && k<4;++k) {
            float best=-1;
            for(size_t j=k;j<fixtures.size();++j) {
                const auto& d=decor[fixtures[j]];
                float dist=supplies.size()>1?std::hypot(d.x-supplies[1].x,d.y-supplies[1].y):std::hypot(d.x-room.x,d.y-room.y);
                for(size_t h=0;h<k;++h) {
                    const auto& other=decor[fixtures[h]];
                    dist=fminf(dist,std::hypot(d.x-other.x,d.y-other.y));
                }
                if(dist>best) {best=dist;std::swap(fixtures[k],fixtures[j]);}
            }
        }
        if(fixtures.size()>4) fixtures.resize(4);
    }
    // Replay in room order after generation so moving a chair never changes the seed layout.
    for(auto it=m_Placements.lower_bound({key,0});it!=m_Placements.end() && it->first.first==key;++it) {
        const int index=it->first.second;
        const auto& at=it->second;
        if(index<0 || index>=int(decor.size())) continue;
        auto& piece=decor[index];
        const auto local=InteriorLocalPosition(room,at.x,at.y,piece.z);
        if(piece.asset!=at.asset || !fits(local,at.x,at.y,piece.w,piece.d,&piece)) continue;
        piece.x=at.x;piece.y=at.y;
    }
    // Fit accents last so existing furniture IDs, moved pieces and storage
    // contents stay stable across saves. Never displace usable furniture.
    if(!starter && (home || palette[0]==Register || palette[0]==Sofa)) {
        const unsigned pattern=WorldContent::UrbanHash(unsigned(key)^m_WorldSeed);
        int remaining=1+int(pattern%2);
        for(const auto& part:model->parts) {
            if(!remaining || !slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            for(int i=0;i<4 && remaining;++i) {
                const int corner=(i+int(pattern%4))%4;
                const CameraProjection::Point p{corner&1?b.x-.85f:a.x+.85f,
                    corner&2?b.y-.85f:a.y+.85f,b.z};
                const auto at=worldPoint(p);
                if(!fits(p,at.x,at.y,.43f,.43f)) continue;
                decor.push_back({at.x,at.y,p.z,.43f,.43f,Planter+int((pattern+i)%Styles)*StyleSize});
                --remaining;
            }
        }
    }
}

bool PrototypeWorld::CanMoveDecor(int index) const
{
    if(!IsPlayersHome(HomeAddress(m_Interior)) || !CanReachFurniture(index,1.5f)) return false;
    const int kind=SupplyMesh::kind(m_Decor[index].asset);
    using namespace SupplyMesh;
    return kind==SideTable || kind==Seats || kind==ShoeRack || kind==Cartons ||
        kind==ReadingTable || kind==Books || kind==Sofa || kind==Wardrobe;
}

void PrototypeWorld::BeginPlacement(int slot)
{
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || slot<0 || slot>=4 || row<0 || row>=int(m_BagItems.size()) || !CanUseBackpack()) return;
    const int item=m_BagItems[row].item;
    if(!m_Resources[item] || (item>ItemArt::Chip && item<ItemArt::Shaft)) return;
    SetDialogue(std::wstring(ItemArt::Name(item))+L" · 놓을 바닥 클릭 · Esc 취소");
    m_PlaceItem=item;m_PlaceRoom=RoomKey();m_DialogueRemaining=15.f;
}

bool PrototypeWorld::PlaceAt(float x,float y)
{
    if(m_PlaceRoom!=RoomKey() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    const float dist=WorldContent::TilesToMetres(std::hypot(m_PlayerX-x,m_PlayerY-y));
    if(!(dist>=.36f && dist<=1.5f)) return false;
    MovementLocation ground{};
    if(m_PlaceItem>=0) {
        if(!CanUseBackpack() || m_Resources[m_PlaceItem]<=0 || m_Dropped.size()>=kDropLimit ||
           m_NextDrop==(std::numeric_limits<int>::max)() || !GroundClear(x,y,ground,true)) return false;
        PutDown(m_PlaceItem,ground);
        return true;
    }
    if(!CanMoveDecor(m_MoveDecor) || !TraceBackpackPath(x,y,ground)) return false;
    const auto before=m_Decor;
    const auto& piece=before[m_MoveDecor];
    auto overlaps=[&](float px,float py) {
        return fabsf(WorldContent::TilesToMetres(px-x))<piece.w+.26f &&
               fabsf(WorldContent::TilesToMetres(py-y))<piece.d+.26f;
    };
    if(overlaps(m_PlayerX,m_PlayerY)) return false;
    if(BackpackOnGround() && BackpackSurfaceMatches(ground,m_BackpackGround) &&
       overlaps(m_BackpackGround.x,m_BackpackGround.y)) return false;
    for(const auto& d:m_Dropped)
        if(BackpackSurfaceMatches(ground,d.location) && overlaps(d.location.x,d.location.y)) return false;
    for(const auto& n:m_Residents)
        if(n.IsAutonomous() && n.floor==m_PlayerFloor && HomeAddress(n.interior)==HomeAddress(m_Interior) &&
           overlaps(n.worldX,n.worldY)) return false;
    for(const auto& spot:m_HomeSpots) {
        if(spot.floor!=m_PlayerFloor) continue;
        const auto offset=ModularBuildings::Rotate(spot.feet,m_Interior.facingX,m_Interior.facingY);
        if(overlaps(m_Interior.x+WorldContent::MetresToTiles(offset.x),
            m_Interior.y+WorldContent::MetresToTiles(offset.y))) return false;
    }
    const auto old=m_Placements;
    m_Placements[{RoomKey(),m_MoveDecor}]={piece.asset,x,y};
    m_DecorKey=-1;PrepareRoom();
    for(int i=0;i<int(before.size());++i) {
        if(m_Decor[i].x==(i==m_MoveDecor?x:before[i].x) && m_Decor[i].y==(i==m_MoveDecor?y:before[i].y)) continue;
        m_Placements=old;m_DecorKey=-1;PrepareRoom();return false;
    }
    if(m_Renderer) m_Renderer->ForgetRoomMarks();
    return true;
}

bool PrototypeWorld::CanReachFurniture(int index,float range) const
{
    const auto& decor=RoomDecorations();
    if(index<0 || index>=int(decor.size()) || m_Interior.model<0) return false;
    const auto& item=decor[index];
    if(std::abs(m_PlayerElevation-item.z)>.30f) return false;
    const float dx=WorldContent::TilesToMetres(m_PlayerX-item.x);
    const float dy=WorldContent::TilesToMetres(m_PlayerY-item.y);
    const float ex=(std::max)(-item.w,(std::min)(item.w,dx));
    const float ey=(std::max)(-item.d,(std::min)(item.d,dy));
    if(std::hypot(dx-ex,dy-ey)>range) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    if(!layout) return false;
    const auto door=DoorPose(m_Interior.facility,m_Interior.index);
    const auto from=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    const auto to=InteriorLocalPosition(m_Interior,item.x+WorldContent::MetresToTiles(ex),
        item.y+WorldContent::MetresToTiles(ey),item.z);
    for(int n=0;n<=16;++n) {
        const float t=n/16.f;
        if(layout->BlocksConversation({from.x+t*(to.x-from.x),from.y+t*(to.y-from.y),
            from.z+t*(to.z-from.z)},door)) return false;
    }
    return true;
}

int PrototypeWorld::NearbyRestFurniture() const
{
    if(m_Interior.model<0) return -1;
    const auto& decor=RoomDecorations();
    float best=1.51f;
    int nearest=-1;
    for(int i=0;i<int(decor.size());++i) {
        const auto& d=decor[i];
        if(!SupplyMesh::isRest(d.asset)) continue;
        const float dx=(std::max)(0.f,std::abs(WorldContent::TilesToMetres(m_PlayerX-d.x))-d.w);
        const float dy=(std::max)(0.f,std::abs(WorldContent::TilesToMetres(m_PlayerY-d.y))-d.d);
        const float dist=std::hypot(dx,dy);
        if(dist<best && CanReachFurniture(i,1.5f)) {
            nearest=i;
            best=dist;
        }
    }
    return nearest;
}

bool PrototypeWorld::FindBedApproach(CameraProjection::Point& localFeet) const
{
    if(m_Interior.model<0) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    if(!layout) return false;
    const auto& decor=RoomDecorations();
    for(const auto& bed:decor) {
        const int asset=SupplyMesh::kind(bed.asset);
        if(asset!=SupplyMesh::HomeBed && asset!=SupplyMesh::Bed) continue;
        for(int side:{0,1,2,3}) for(float along:{0.f,.55f,-.55f}) {
            const float sign=side%2?1.f:-1.f;
            const float x=bed.x+WorldContent::MetresToTiles(side<2?along*bed.w:sign*(bed.w+.40f));
            const float y=bed.y+WorldContent::MetresToTiles(side<2?sign*(bed.d+.40f):along*bed.d);
            const auto local=InteriorLocalPosition(m_Interior,x,y,bed.z);
            if(!layout->IsFlatInteriorSpot(local,m_PlayerFloor)) continue;
            bool clear=true;
            for(const auto& d:decor)
                if(std::abs(WorldContent::TilesToMetres(x-d.x))<d.w+.22f &&
                   std::abs(WorldContent::TilesToMetres(y-d.y))<d.d+.22f) clear=false;
            for(const auto& s:RoomSupplies())
                if(s.fixture>=0 && std::abs(WorldContent::TilesToMetres(x-s.x))<.85f &&
                   std::abs(WorldContent::TilesToMetres(y-s.y))<.62f) clear=false;
            if(!clear) continue;
            localFeet=local;
            return true;
        }
    }
    return false;
}

bool PrototypeWorld::CanShareFurniture(int address) const
{
    if(address<0) return false;
    const int owner=HomeResident(address);
    if(owner<0 || IsPlayersHome(address)) return true;
    const auto& host=m_Residents[owner];
    return m_GuestEntered && m_GuestHome==address && HomeAddress(host.interior)==address &&
        CanHost(host) && host.relationship>=0 && TrustedForPrivacy(host);
}

void PrototypeWorld::WashAtBasin(int address)
{
    if(m_Contamination<1.f) {SetDialogue("[세면] 이미 깨끗합니다.");return;}
    if(m_Bleeding) {SetDialogue("[세면] 먼저 지혈하세요.");return;}
    auto site=GetWorkSite(address);
    const auto rule=ResourceFor(site.type);
    const bool publicWater=site.type==TypeId(FacilityType::PublicWash) &&
        rule.item==ItemArt::RawWater && AvailableHarvest(site.stock,rule)>0;
    if(!publicWater && !RequireBackpack()) return;
    if(publicWater) TakeHarvest(site.stock,rule,1);
    else if(m_Resources[ItemArt::Water]>0) {
        --m_Resources[ItemArt::Water];
        ++m_Resources[ItemArt::EmptyBottle];
    } else {SetDialogue("[세면] 정수된 물 1개가 필요합니다. 공공위생시설에서는 남은 물을 쓸 수 있습니다.");return;}
    const float cleaned=fminf(m_Contamination,publicWater?55.f:38.f);
    m_Contamination-=cleaned;
    m_Stress=fmaxf(0.f,m_Stress-cleaned*.2f);
    SetDialogue(std::string("[세면] ")+(publicWater?"공공위생시설 물":"정수된 물")+" 1회 사용 · 위생 "+
        std::to_string(int(100.f-m_Contamination))+" · 스트레스 "+std::to_string(int(m_Stress)));
}

void PrototypeWorld::InteractFurniture(int index)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen) return;
    const auto& decor=RoomDecorations();
    if(index<0 || index>=int(decor.size())) return;
    const int kind=SupplyMesh::kind(decor[index].asset);
    const bool work=kind==SupplyMesh::ToolDesk || kind==SupplyMesh::ToolRack;
    if(!CanReachFurniture(index,work?1.8f:1.5f)) {
        SetDialogue("[실내] 가구 앞까지 다가가세요.");
        return;
    }
    if(kind==SupplyMesh::Cistern) {
        if(NearWaterPoint()) {m_WaterInspected=true;Pickup();}
        return;
    }
    if(SupplyMesh::isRest(kind)) { ToggleSleep(index); return; }
    const int address=HomeAddress(m_Interior);
    if(m_PlayerFloor==0 && (kind==SupplyMesh::Wardrobe || kind==SupplyMesh::LockerBank ||
       kind==SupplyMesh::FileDrawers || kind==SupplyMesh::Cartons) && !IsPlayersHome(address) &&
       (HomeResident(address)>=0 || EstateAddress(address))) {
        InspectLocker();return;
    }
    if(!CanShareFurniture(address)) {
        SetDialogue("[개인 주거] 주인의 허락이 필요합니다.");
        return;
    }
    if(SupplyMesh::isContainer(decor[index].asset)) {
        if(!IsPlayersHome(address) && (HomeResident(address)>=0 || EstateAddress(address))) {
            InspectLocker();return;
        }
        OpenContainer(index);
    } else if(kind==SupplyMesh::WashBasin) WashAtBasin(address);
    else if(work || kind==SupplyMesh::Kitchen) {
        m_CraftPage=work?1:4;
        OpenCrafting();
    } else if(kind==SupplyMesh::ShoeRack) OpenWardrobe();
    else if(kind==SupplyMesh::Seats || kind==SupplyMesh::Books || kind==SupplyMesh::ReadingTable) {
        const bool reading=kind!=SupplyMesh::Seats;
        if(m_Stress<1.f || m_WorldSeconds<m_RecreationReady) {
            if(reading && HomeResident(address)<0 && !IsPlayersHome(address)) InspectFacility();
            else SetDialogue("지금은 충분히 쉬었습니다.");
            return;
        }
        m_Stress=fmaxf(0.f,m_Stress-(reading?12.f:8.f));
        m_RecreationReady=m_WorldSeconds+DayLighting::SecondsPerHour;
        SetDialogue(std::string(reading?"[독서] 책을 읽으며 마음을 가라앉혔습니다.":"[휴식] 잠시 앉아 숨을 돌렸습니다.")+
            " 스트레스 "+std::to_string(int(m_Stress)));
    } else if(kind==SupplyMesh::Terminal) InspectFacility();
    else SetDialogue("[실내] 살펴볼 물품이 없습니다.");
}

unsigned PrototypeWorld::TakenSupplies() const
{
    const auto it=m_TakenSupplies.find(SupplyKey());
    unsigned mask=it==m_TakenSupplies.end()?0:it->second;
    const auto& items=RoomSupplies();
    if(items.size()>1 && items[1].harvest) {
        const auto& stock=m_Interior.facility?m_Facilities[m_Interior.index].stock:m_Buildings[m_Interior.index].stock;
        const auto rule=ResourceFor(m_Interior.facility?m_Facilities[m_Interior.index].type:m_Buildings[m_Interior.index].appearance);
        if(!HarvestAt(stock,rule,0)) mask|=2u;
    }
    return mask;
}

bool PrototypeWorld::CanClickSupply(int index) const
{
    const auto& items=RoomSupplies();
    if(index<0 || index>=int(items.size()) || !CanUseBackpack()) return false;
    const auto& item=items[index];
    const float reach=item.fixture>=0?1.5f:1.3f;
    return WorldContent::TilesToMetres(std::hypot(item.x-m_PlayerX,item.y-m_PlayerY))<=reach &&
        NearbySupply(index)==index;
}

int PrototypeWorld::NearbySupply(int requested) const
{
    const auto& items=RoomSupplies();
    if(items.empty()) return -1;
    const unsigned taken=TakenSupplies();
    const auto from=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    const float door=DoorPose(m_Interior.facility,m_Interior.index);
    float best=requested<0?1.45f:1.501f;
    int nearest=-1;
    for(int i=0;i<int(items.size());++i) {
        if((requested>=0 && i!=requested) || (taken&(1u<<i))) continue;
        const auto to=items[i].feet;
        const float dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
        const float distance=std::hypot(dx,dy);
        if(distance>=best || std::abs(dz)>.3f) continue;
        bool clear=true;
        for(int j=0;j<=16;++j) {
            const float t=j/16.f;
            if(layout->BlocksConversation({from.x+t*dx,from.y+t*dy,from.z+t*dz},door)) {clear=false;break;}
        }
        if(clear) {best=distance;nearest=i;}
    }
    return nearest;
}

std::string PrototypeWorld::SupplyStatus() const
{
    const auto& items=RoomSupplies();
    if(items.empty()) return "";
    int left=0;
    const auto taken=TakenSupplies();
    for(int i=0;i<int(items.size());++i) if(!(taken&(1u<<i))) ++left;
    return left?"진열 물품 "+std::to_string(left)+"개 · 가까이에서 F로 줍기":"진열 물품 없음 · 선반과 상자는 따로 확인하세요.";
}

void PrototypeWorld::CollectSupply(int index)
{
    if(!RequireBackpack()) return;
    if(index<0 || index!=NearbySupply(index) || IsIncapacitated() || BackpackBusy() || m_Sleeping) return;
    if(ResourceLoad()>=120) {SetDialogue("[배낭] 공간이 부족합니다. V로 물건을 보관하세요.");return;}
    if(RoomSupplies()[index].harvest) {
        if(!GetWorkSite(HomeAddress(m_Interior)).inspected) InspectFacility();
        GatherResource(index);
        return;
    }
    const int item=RoomSupplies()[index].item;
    if(item==ItemArt::Pistol) {
        if(m_Weapons.hasGun) return;
        m_Weapons.hasGun=true;
        SetDialogue("[수집] 권총");
    } else if(item==ItemArt::Ammo) {
        const int rounds=(std::min)(6,(std::numeric_limits<int>::max)()-m_Weapons.reserve);
        if(!rounds) return;
        m_Weapons.reserve+=rounds;
        SetDialogue("[수집] 탄약 +"+std::to_string(rounds));
    } else ++m_Resources[item];
    m_TakenSupplies[SupplyKey()]|=1u<<index;
    Gesture(4);
    ItemSound(item);
    if(item!=ItemArt::Ammo && item!=ItemArt::Pistol) NotifyPickup(item);
}

void PrototypeWorld::GatherResource(int requestedSupply)
{
    if(!RequireBackpack()) return;
    const int index=FindNearbyFacility();
    auto* parcel=m_Interior.model>=0 && !m_Interior.facility?&m_Buildings[m_Interior.index]:nullptr;
    if(!parcel && index<0) { SetDialogue("[채집] 건물에 들어가거나 시설 입구로 이동하세요. Q 조사 / B 배낭"); return; }
    if(m_Interior.model>=0 && SupplyKey()<0) {
        SetDialogue("[개인 주거] 이곳에는 주민이 살고 있습니다. 물건은 직접 만나 인계받으세요."); return;
    }
    if(m_Interior.model>=0 && !RoomSupplies().empty()) {
        const int nearest=NearbySupply(requestedSupply);
        if(nearest<0) {SetDialogue(SupplyStatus());return;}
        if(!RoomSupplies()[nearest].harvest) {CollectSupply(nearest);return;}
    }
    auto& stock=parcel?parcel->stock:m_Facilities[index].stock;
    const auto rule=ResourceFor(parcel?parcel->appearance:m_Facilities[index].type);
    if(rule.item<0) { SetDialogue("[채집] 여기에는 회수 가능한 기본 자원이 없습니다. 채집장·적치장·텃밭을 찾아보세요."); return; }
    if(!(parcel?parcel->inspected:m_Facilities[index].inspected)) { SetDialogue("[채집] 먼저 Q로 입구와 자원의 상태를 조사하세요."); return; }
    if(rule.tool && m_HasGatheringTool && !m_ToolUses) {SetDialogue("채굴 도구가 마모되었습니다. 작업대에서 고철 1개로 수리하세요. (B → 도구)");return;}
    if(rule.tool && !m_HasGatheringTool) { SetDialogue("[채굴] 기본 채굴 도구가 필요합니다. 목재 6개와 석재 6개를 모아 개인 작업대 또는 목공 작업장에서 T로 제작하세요."); return; }
    if(m_WorldSeconds<m_GatherReadyAt) return;
    AvailableHarvest(stock,rule);
    const int available=HarvestAt(stock,rule,0);
    if(available<=0) {
        SetDialogue(stock.resourceTaken<rule.stock?"이 자리는 비었습니다. 실내의 다른 선반이나 상자를 살펴보세요.":"[채집]"+ResourceStatus(stock,rule));
        return;
    }
    const int amount=(std::min)(available,120-ResourceLoad());
    if(amount<=0) { SetDialogue("[배낭] 120개 한도에 도달했습니다. 제작·정비공방이나 물류창고에서 V로 보관하세요."); return; }
    const float effort=PhysicalEffort(2.f);
    if(m_Stamina<effort) { SetDialogue("[채집] 기력이 부족합니다. 잠시 쉬고 다시 시도하세요."); return; }
    m_Resources[rule.item]+=amount;
    stock.collected[0]+=amount;
    TakeHarvest(stock,rule,amount);
    Gesture(rule.tool?3:4);
    if(rule.tool) {
        --m_ToolUses;
        m_Contamination=fminf(100.f,m_Contamination+(m_Outfit==ItemArt::Workwear?1.f:2.f));
    }
    m_Stamina-=effort;
    m_GatherReadyAt=m_WorldSeconds+1.f;
    SetDialogue("[채집 완료] "+std::string(kResourceNames[rule.item])+" +"+std::to_string(amount)+
        "\n"+(parcel?BuildingAddress(*parcel):FacilityAddress(m_Facilities[index]))+"\n배낭 "+std::to_string(ResourceLoad())+"/120 · B 목록"+ResourceStatus(stock,rule)+
        (rule.item==4?"\n수자원시설에서 Enter로 내 원수를 정수해 마십니다.":""));
    m_FeedbackItem=rule.item;
    m_Sounds.emit(GameSound::Cue::Gather);
}
bool PrototypeWorld::EstateAddress(int address) const
{
    if(address<0) return false;
    for(const auto& body:m_Remains) {
        if(body.resident>=0 && m_Residents[body.resident].home==address) return true;
        if(body.resident<0 && address==m_StarterHome) return true;
    }
    return false;
}

bool PrototypeWorld::NearLocker() const
{
    if(m_PlayerFloor!=0 || m_Interior.model<0) return false;
    const auto& room=RoomDecorations();
    for(int i=0;i<int(room.size());++i) {
        const int kind=SupplyMesh::kind(room[i].asset);
        if((kind==SupplyMesh::Wardrobe || kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers ||
           kind==SupplyMesh::Cartons || kind==SupplyMesh::Kitchen || kind==SupplyMesh::Shelves) &&
           CanReachFurniture(i,1.5f)) return true;
    }
    return false;
}

bool PrototypeWorld::TakeEstateStock(int address,bool take)
{
    for(auto& body:m_Remains) {
        auto found=body.lockers.find(address);
        if(found==body.lockers.end()) continue;
        for(int item=0;item<int(found->second.size());++item) {
            int& count=found->second[item];
            if(count<=0) continue;
            std::wstring label=std::wstring(ItemArt::Name(item))+L" ×"+std::to_wstring(count);
            if(!take) {SetDialogue(L"[유품 보관함] "+label+L"\nCtrl+V 한 개 회수");return true;}
            if(ResourceLoad()>=120) {SetDialogue("[유품] 배낭에 자리가 없습니다.");return true;}
            if(ShelfDays(item)) {
                m_Age.Sync(item,m_Resources[item]);
                body.storedAge[address].Move(item,count,1,&m_Age);
            } else m_Age[item]=fmaxf(m_Age[item],body.storedAge[address][item]);
            if(item==ItemArt::Flashlight) ReceiveLamps(body.lockerLamps[address],1);
            --count;++m_Resources[item];
            Gesture(4);
            SetDialogue(std::wstring(L"[유품 회수] ")+ItemArt::Name(item)+L" +1 · Shift+V 남은 물품 확인");
            return true;
        }
    }
    return false;
}

void PrototypeWorld::ChangePrivateStock(int owner,bool take,bool restore)
{
    auto& n=m_Residents[owner];
    const int item=n.missingItem>=0?n.missingItem:n.homeWater?ItemArt::Water:n.pantry?ItemArt::Crop:
        n.homeSupplies[ItemArt::MedicalSupplies]?ItemArt::MedicalSupplies:n.homeSupplies[ItemArt::Wood]?ItemArt::Wood:
        n.homeSupplies[ItemArt::MachinePart]?ItemArt::MachinePart:n.homeSupplies[ItemArt::Scrap]?ItemArt::Scrap:-1;
    if(item<0) {SetDialogue("[개인 보관함] 꺼낼 물품이 없습니다.");return;}
    int& stored=item==ItemArt::Water?n.homeWater:item==ItemArt::Crop?n.pantry:n.homeSupplies[item];
    const auto label=std::string(ResidentGivenName(owner))+" · "+SocialItemName(item);
    if(restore) {
        if(n.missingItem<0) {SetDialogue("[반환] 돌려줄 물건이 없습니다.");return;}
        if(m_Resources[item]<=0) {SetDialogue("[반환] "+label+" 1개가 필요합니다.");return;}
        const int limit=item==ItemArt::Crop?n.personalCrates*12:kResidentStorageLimit;
        if(stored>=limit) {SetDialogue("[반환] 원래 보관함에 여유가 없습니다.");return;}
        m_Age.Move(item,m_Resources[item],1);
        --m_Resources[item];++stored;
        if(n.theftWitnessed) {
            n.social.grievance=SocialBound(n.social.grievance-12,0);
            n.social.caution=SocialBound(n.social.caution-8,0);
            n.social.trust=SocialBound(n.social.trust+5);
            RememberPlayer(owner,SocialEvent::Restitution,item,4);
        }
        n.missingItem=-1;n.theftWitnessed=n.noticedLoss=false;
        SetDialogue("[반환] "+label+" 1개를 제자리에 놓았습니다.");return;
    }
    if(n.missingItem>=0) {SetDialogue("[분실] "+label+" 1개 · Alt+V 반환");return;}
    if(!take) {
        SetDialogue("[개인 보관함] "+label+" "+std::to_string(stored)+"개\nV 사용 허락 요청 · Ctrl+V 무단 반출(절도) · Alt+V 반환");
        return;
    }
    if(ResourceLoad()>=120) {SetDialogue("[배낭] 빈자리가 필요합니다.");return;}
    --stored;++m_Resources[item];n.missingItem=item;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& person=m_Residents[i];
        if(!CanHost(person) || !PlayerCanReach(person)) continue;
        n.theftWitnessed=true;
        if(i==owner) continue;
        person.social.reputation=SocialBound(person.social.reputation-6);
        Remember(person.social,SocialEvent::Witness,item,m_WorldSeconds,-1);
    }
    if(n.theftWitnessed) {
        n.thefts=(std::min)(100,n.thefts+1);
        n.noticedLoss=true;
        n.social.grievance=SocialBound(n.social.grievance+22,0);
        n.social.caution=SocialBound(n.social.caution+20,0);
        n.social.trust=SocialBound(n.social.trust-18);
        RememberPlayer(owner,SocialEvent::Theft,item,n.thefts>1?-24:-12);
        m_GuestHome=-1;m_GuestBed=m_GuestEntered=false;
    }
    Gesture(4);
    SetDialogue("[절도] "+label+" 1개 · "+(n.theftWitnessed?"목격됨 · 거래와 출입 제한":"목격자 없음")+" · Alt+V 반환");
}

void PrototypeWorld::InspectLocker(bool take,bool restore)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    const int address=HomeAddress(m_Interior);
    if(!take && !restore) {
        const int cabinet=NearbyContainer();
        if(cabinet>=0) {OpenContainer(cabinet);return;}
    }
    if(address<0 || !NearLocker()) {SetDialogue("[수납] 건물 1층 수납장 앞에서 확인하세요.");return;}
    const int owner=HomeResident(address);
    if(!IsPlayersHome(address) && owner>=0) {ChangePrivateStock(owner,take,restore);return;}
    if(restore) {SetDialogue("[반환] 원래 주인의 집에서 반환하세요.");return;}
    if(TakeEstateStock(address,take)) return;
    if(IsPlayersHome(address)) {ShowResources();return;}
    SetDialogue("[수납] 조사를 마쳤습니다. 남은 보관품이 없습니다.");
}

bool PrototypeWorld::CanStoreAt(int site) const
{
    if(site<0) return false;
    if(IsPlayersHome(site)) return true;
    if(HomeResident(site)>=0 || EstateAddress(site)) return false;
    const int type=site<int(m_Facilities.size())?m_Facilities[site].type:m_Buildings[site-int(m_Facilities.size())].appearance;
    return type==TypeId(FacilityType::CommonStorage) ||
           type==TypeId(FacilityType::FabricationRepairWorkshop) || WorkshopCityAt(site)>=0;
}

bool PrototypeWorld::FridgePowered() const
{
    for(const auto& site:m_Facilities)
        if(site.type==TypeId(FacilityType::IntegratedPowerFacility) && site.powerRestored) return true;
    return false;
}

bool PrototypeWorld::FridgeItem(int i)
{
    return ShelfDays(i)>0 || i==ItemArt::Ration || i==ItemArt::Water ||
        i==ItemArt::Grain || i==ItemArt::Flour || i==ItemArt::Herb;
}

int PrototypeWorld::NearbyContainer() const
{
    if(m_Interior.model<0) return -1;
    const int site=HomeAddress(m_Interior);
    if(!IsPlayersHome(site) && (HomeResident(site)>=0 || EstateAddress(site))) return -1;
    const auto& decor=RoomDecorations();
    float best=1.51f;
    int index=-1;
    for(int i=0;i<int(decor.size());++i) {
        const auto& d=decor[i];
        if(!SupplyMesh::isContainer(d.asset)) continue;
        const float x=fmaxf(0.f,std::abs(WorldContent::TilesToMetres(d.x-m_PlayerX))-d.w);
        const float y=fmaxf(0.f,std::abs(WorldContent::TilesToMetres(d.y-m_PlayerY))-d.d);
        const float distance=std::hypot(x,y);
        if(distance<best && CanReachFurniture(i,1.5f)) {best=distance;index=i;}
    }
    return index;
}

bool PrototypeWorld::StorageAccessible() const
{
    if(!CanUseBackpack() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    if(m_OpenBox.first<0) return InventoryLockerSite()==m_BagSite && CanStoreAt(m_BagSite);
    if(RoomKey()!=m_OpenBox.first || !CanReachFurniture(m_OpenBox.second,1.5f)) return false;
    const int site=HomeAddress(m_Interior);
    return site==m_BagSite && (IsPlayersHome(site) || SupplyKey()>=0) &&
        SupplyMesh::isContainer(m_Decor[m_OpenBox.second].asset);
}

bool PrototypeWorld::OpenFridge() const
{
    return StorageOpen() && m_OpenBox.first>=0 && m_OpenBox.second>=0 &&
        m_OpenBox.second<int(m_Decor.size()) && m_Decor[m_OpenBox.second].asset==SupplyMesh::Fridge;
}

void PrototypeWorld::OpenContainer(int index)
{
    if(!CanReachFurniture(index,1.5f) || !RequireBackpack() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    const int address=HomeAddress(m_Interior),asset=m_Decor[index].asset;
    if(!SupplyMesh::isContainer(asset) || (!IsPlayersHome(address) && SupplyKey()<0)) return;
    DismissDialogue();
    m_OpenBox={RoomKey(),index};
    m_BagSite=address;m_BagOpen=m_StorageOpen=true;m_BagFilter=AllItems;m_BagPage=0;
    m_BagItems.clear();m_BagResult.clear();
    m_Shelves[0].page=m_Shelves[1].page=0;
    m_DialogueRemaining=1.f;
    const int kind=SupplyMesh::kind(asset);
    m_DialogueText=asset==SupplyMesh::Fridge?
        (FridgePowered()?L"냉장고  ·  냉장 중  ·  식품 전용":L"냉장고  ·  전력 없음  ·  통합전력시설 복구 필요"):
        kind==SupplyMesh::Wardrobe?L"옷장":kind==SupplyMesh::Shelves?L"선반":
        kind==SupplyMesh::FileDrawers?L"서랍장":kind==SupplyMesh::LockerBank?L"사물함":L"보관 상자";
    m_Sounds.emit(OpenFridge()?GameSound::Cue::Seal:GameSound::Cue::Drawer);
    RefreshStorage();
    const auto found=m_Containers.find(m_OpenBox);
    const auto empty=[](const PlayerInventory& items) {
        return std::none_of(items.begin(),items.end(),[](int n){return n>0;});
    };
    if(empty(m_VisibleFinds) && (found==m_Containers.end() || empty(found->second.items)))
        m_Sounds.emit(GameSound::Cue::Search);
}

// Keep one authoritative site total for residents and players. An unassigned
// withdrawal (NPC, washing, legacy save) consumes the earliest remaining lots.
int PrototypeWorld::HarvestAt(const HarvestStock& stock,const ResourceRule& rule,int slot) const
{
    const int n=int(m_LootFixtures.size());
    if(rule.item<0 || slot<0 || slot>n) return 0;
    const bool renewed=rule.renewal>0 && stock.resourceReadyAt>0 && m_WorldSeconds>=stock.resourceReadyAt;
    int used=renewed?0:stock.resourceTaken;
    if(!renewed) for(int amount:stock.collected) used-=amount;
    const int front=(std::min)(rule.amount,rule.stock),rest=rule.stock-front;
    for(int i=0;i<=slot;++i) {
        const int quota=!i?front:rest/n+(i<=rest%n?1:0);
        const int left=(std::max)(0,quota-(renewed?0:stock.collected[i]));
        if(i==slot) return (std::max)(0,left-(std::max)(0,used));
        used-=left;
    }
    return 0;
}

PrototypeWorld::PlayerInventory PrototypeWorld::ContainerFinds(int index)
{
    PlayerInventory result{};
    if(SupplyKey()<0 || index<0) return result;
    const auto it=std::find(m_LootFixtures.begin(),m_LootFixtures.end(),index);
    if(it==m_LootFixtures.end()) return result;
    const int slot=int(it-m_LootFixtures.begin());
    auto site=GetWorkSite(HomeAddress(m_Interior));
    const auto rule=ResourceFor(site.type);
    if(!m_PlayerFloor && rule.item>=0) result[rule.item]=HarvestAt(site.stock,rule,slot+1);
    // Slots 0..5 are loose props. Bits 6..11 remember unopened catalogue
    // entries independently, without putting a second copy on a shelf.
    const auto catalog=RoomStock(site.type);
    const unsigned taken=TakenSupplies();
    // Upstairs, keep only a floor-specific subset of spare shelf goods.
    // Preserve the signature item, loose slots and all harvest quotas.
    const unsigned mix=WorldContent::UrbanHash(m_WorldSeed^unsigned(SupplyKey())*2654435761u);
    for(int i=0;i<int(catalog.size());++i) {
        if(m_PlayerFloor>0 && i>0 && ((mix>>i)&1u)) continue;
        if(i%int(m_LootFixtures.size())!=slot || (taken&(1u<<(6+i))) || catalog[i]==rule.item) continue;
        if(std::none_of(m_SupplyCache.begin(),m_SupplyCache.end(),[&](const RoomSupply& s){return s.item==catalog[i];}))
            result[catalog[i]]=1;
    }
    return result;
}

int PrototypeWorld::TakeFind(int item,int requested)
{
    const int index=m_OpenBox.second;
    const auto finds=ContainerFinds(index);
    const int n=(std::min)({requested,finds[item],120-ResourceLoad()});
    if(n<=0) return 0;
    auto site=GetWorkSite(m_BagSite);
    const auto rule=ResourceFor(site.type);
    if(item==rule.item) {
        if(rule.tool && (!m_HasGatheringTool || !m_ToolUses)) {
            m_BagResult=L"이 광물을 꺼내려면 사용 가능한 채굴 도구가 필요합니다.";return 0;
        }
        if(rule.tool) {
            const int uses=1+(n-1)/(std::max)(1,rule.amount);
            const float cost=uses*PhysicalEffort(2.f);
            if(m_ToolUses<uses) {m_BagResult=L"도구의 내구도가 부족합니다. 수량을 줄여 보세요.";return 0;}
            if(m_Stamina<cost) {m_BagResult=L"기력이 부족합니다.";return 0;}
            m_ToolUses-=uses;m_Stamina-=cost;
            m_Contamination=fminf(100.f,m_Contamination+uses*(m_Outfit==ItemArt::Workwear?1.f:2.f));
        }
        AvailableHarvest(site.stock,rule);
        const auto pos=std::find(m_LootFixtures.begin(),m_LootFixtures.end(),index);
        site.stock.collected[1+(pos-m_LootFixtures.begin())]+=n;
        TakeHarvest(site.stock,rule,n);
    } else {
        const auto catalog=RoomStock(site.type);
        const auto entry=std::find(catalog.begin(),catalog.end(),item);
        if(entry==catalog.end()) return 0;
        m_TakenSupplies[SupplyKey()]|=1u<<(6+(entry-catalog.begin()));
    }
    if(item==ItemArt::Flashlight) {
        std::vector<float> charge{0.f};
        ReceiveLamps(charge,n);
    }
    m_Age.Sync(item,m_Resources[item]);m_Age.Add(item,n,0.f);
    m_Resources[item]+=n;
    Gesture(item==rule.item && rule.tool?3:4);
    ItemSound(item);
    return n;
}

bool PrototypeWorld::NearStorage() const
{
    if(m_Interior.model<0) return false;
    const int address=HomeAddress(m_Interior);
    if(IsPlayersHome(address) && HasHomeSpot(HomeUse::Storage)) return CanUseHomeSpot(HomeUse::Storage);
    if(!CanStoreAt(address)) return false;
    const auto& decor=RoomDecorations();
    for(int i=0;i<int(decor.size());++i) {
        const int kind=SupplyMesh::kind(decor[i].asset);
        if((kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers ||
            kind==SupplyMesh::Wardrobe || kind==SupplyMesh::Cartons) && CanReachFurniture(i,1.25f)) return true;
    }
    return false;
}

// Shared by the two-column view, bag shortcuts and the original bulk action.
// Validate the location again before mutating counts or per-item condition.
int PrototypeWorld::MoveStock(int site,int item,bool deposit,int requested)
{
    if(requested<=0 || item<0 || item>=ItemArt::Count || (item>ItemArt::Chip && item<ItemArt::Shaft) ||
       site<0 || !CanUseBackpack() || IsIncapacitated() || BackpackBusy() || m_Sleeping) return 0;
    const bool fixture=StorageOpen() && m_OpenBox.first>=0;
    if(fixture) {
        if(site!=m_BagSite || !StorageAccessible()) return 0;
        if(m_Decor[m_OpenBox.second].asset==SupplyMesh::Fridge && !FridgeItem(item)) return 0;
    } else if(InventoryLockerSite()!=site || !CanStoreAt(site)) return 0;
    if(fixture && !deposit && !m_Containers.count(m_OpenBox)) return 0;
    Container* box=fixture?&m_Containers[m_OpenBox]:nullptr;
    if(box) box->asset=m_Decor[m_OpenBox.second].asset;
    auto& items=box?box->items:m_PlayerLockers[site];
    const int stored=items[item];
    const int limit=item==ItemArt::Flashlight?100000:1000000; // WorldSave bounds
    const int amount=(std::min)({requested,deposit?m_Resources[item]:stored,
                                 deposit?limit-stored:120-ResourceLoad()});
    if(amount<=0) return 0;
    if(item==ItemArt::Flashlight) {
        auto& lamps=box?box->lamps:m_LockerLamps[site];
        if(deposit) {
            auto stack=RemoveLamps(amount);
            lamps.insert(lamps.end(),stack.begin(),stack.end());
        } else ReceiveLamps(lamps,amount);
    }
    TransferCondition(box?box->age:m_StoredAge[site],stored,item,deposit,amount);
    m_MapDirty=true;
    m_Resources[item]+=deposit?-amount:amount;
    items[item]+=deposit?amount:-amount;
    ItemSound(item);
    if(box && !deposit && std::none_of(items.begin(),items.end(),[](int count){return count>0;}))
        m_Containers.erase(m_OpenBox);
    if(!m_Resources[item] && m_Outfit==item) m_Outfit=-1;
    if(!m_Resources[item] && item==ItemArt::Boots) m_Boots=false;
    return amount;
}

void PrototypeWorld::OpenStorage(int focusItem)
{
    if(Riding()) return;
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    const int site=InventoryLockerSite();
    if(!CanStoreAt(site)) {
        if(IsPlayersHome(HomeAddress(m_Interior))) SetDialogue("[보관] "+HomeSpotDirections(HomeUse::Storage));
        else if(m_BagOpen) {m_BagResult=L"내 집, 공방 또는 물류창고에서 열 수 있습니다."; ++m_BagRevision;}
        else SetDialogue("내 집, 공방 또는 물류창고에서 개인 보관함을 열 수 있습니다.");
        return;
    }
    DismissDialogue();
    m_BagSite=site;m_BagOpen=m_StorageOpen=true;m_BagFilter=AllItems;m_BagPage=0;
    m_BagItems.clear();m_BagResult.clear();
    m_Shelves[0].page=m_Shelves[1].page=0;
    m_DialogueRemaining=1.f;
    m_DialogueText=IsPlayersHome(site)?L"내 집 보관함":
        (WorkshopCityAt(site)>=0 || GetWorkSite(site).type==TypeId(FacilityType::FabricationRepairWorkshop))?
        L"공방 개인 보관함":L"물류창고 개인 보관함";
    m_Sounds.emit(GameSound::Cue::Drawer);
    RefreshStorage(focusItem);
    const auto locker=m_PlayerLockers.find(site);
    if(locker==m_PlayerLockers.end() || std::none_of(locker->second.begin(),locker->second.end(),[](int n){return n>0;}))
        m_Sounds.emit(GameSound::Cue::Search);
}

void PrototypeWorld::RefreshStorage(int focusItem)
{
    const auto locker=m_PlayerLockers.find(m_BagSite);
    const bool fixture=m_OpenBox.first>=0;
    const bool fridge=fixture && m_Decor[m_OpenBox.second].asset==SupplyMesh::Fridge;
    const auto found=m_Containers.find(m_OpenBox);
    Container empty;
    auto& box=found==m_Containers.end()?empty:found->second;
    m_VisibleFinds=fixture?ContainerFinds(m_OpenBox.second):PlayerInventory{};
    for(int side=0;side<2;++side) {
        auto& shelf=m_Shelves[side];
        shelf.items.clear();shelf.total=0;
        if(side && !fixture && locker==m_PlayerLockers.end()) {shelf.page=0;continue;}
        const auto& items=side?(fixture?box.items:locker->second):m_Resources;
        auto& age=side?(fixture?box.age:m_StoredAge[m_BagSite]):m_Age;
        for(int i=0;i<ItemArt::Count;++i) {
            const int available=items[i]+(side?m_VisibleFinds[i]:0);
            if(!available || (i>ItemArt::Chip && i<ItemArt::Shaft)) continue;
            shelf.total+=available;
            if(fridge && !FridgeItem(i)) continue;
            if(i==focusItem) shelf.page=int(shelf.items.size())/StorageShelf::Rows;
            std::wstring detail;
            if(side && !items[i]) detail=L"발견한 물품";
            else if(ShelfDays(i)) {
                age.Sync(i,items[i]);
                const auto& lots=age.lots.at(i);
                auto percent=[](float t){return std::to_wstring(int(ceilf(100.f*(1.f-t))))+L"%";};
                detail=L"신선도 "+percent(lots.front().age);
                if(lots.size()>1) detail+=L" ~ "+percent(lots.back().age);
            } else if(!side && (m_Outfit==i || (i==ItemArt::Boots && m_Boots))) detail=L"착용 중";
            else if(i==ItemArt::Flashlight) {
                const auto lamps=m_LockerLamps.find(m_BagSite);
                const float charge=!side?m_FlashlightCharge:fixture?(box.lamps.empty()?0.f:box.lamps.back()):
                    lamps!=m_LockerLamps.end() && !lamps->second.empty()?lamps->second.back():0.f;
                detail=L"배터리 "+std::to_wstring(int(ceilf(charge)))+L"%";
            }
            shelf.items.push_back({i,available,std::move(detail)});
        }
        shelf.page=(std::min)(shelf.page,shelf.Pages()-1);
    }
    ++m_BagRevision;
}

void PrototypeWorld::TurnShelf(bool stored,int delta)
{
    if(!StorageOpen()) return;
    auto& s=m_Shelves[stored];
    s.page=(s.page+s.Pages()+(delta<0?-1:1))%s.Pages();
    ++m_BagRevision;
}

void PrototypeWorld::TransferStorage(bool stored,int item,bool whole)
{
    TransferQuantity(stored,item,whole?1000000:1);
}

void PrototypeWorld::TransferQuantity(bool stored,int item,int quantity)
{
    if(!StorageOpen() || quantity<=0) return;
    if(!StorageAccessible()) {DismissDialogue();return;}
    const auto& shelf=m_Shelves[stored];
    const int first=shelf.page*StorageShelf::Rows;
    for(int i=first;i<(std::min)(first+StorageShelf::Rows,int(shelf.items.size()));++i) {
        const auto& row=shelf.items[i];
        if(row.item!=item) continue;
        const int requested=(std::min)(row.count,quantity);
        m_BagResult.clear();
        int moved=MoveStock(m_BagSite,item,!stored,requested);
        if(stored && moved<requested && m_OpenBox.first>=0)
            moved+=TakeFind(item,requested-moved);
        if(!moved && m_BagResult.empty()) {
            if(!stored) m_BagResult=L"보관할 공간이 없습니다.";
            else m_BagResult=ResourceLoad()>=120?L"배낭이 가득 찼습니다.":L"남은 수량이 변경되었습니다.";
        } else if(moved) {
            const auto reason=m_BagResult;
            m_BagResult=std::wstring(ItemArt::Name(item))+L" "+std::to_wstring(moved)+(stored?L"개 꺼냄":L"개 보관");
            if(moved<requested) {
                if(!reason.empty()) m_BagResult+=L" · "+reason;
                else if(!stored) m_BagResult+=L" · 보관함 가득 참";
                else if(ResourceLoad()>=120) m_BagResult+=L" · 배낭 가득 참";
            }
        }
        RefreshStorage(item);
        return;
    }
}

void PrototypeWorld::StoreResources()
{
    if(!RequireBackpack()) return;
    const int owner=HomeResident(HomeAddress(m_Interior));
    if(owner>=0 && owner!=m_ControlledResident) {RequestGuestStorage(owner);return;}
    const int site=InventoryLockerSite();
    if(!CanStoreAt(site)) {OpenStorage();return;}
    const bool deposit=ResourceLoad()>0;
    const auto locker=m_PlayerLockers.find(site);
    for(int i=0;i<ItemArt::Count;++i) {
        const int n=deposit?m_Resources[i]:(locker==m_PlayerLockers.end()?0:locker->second[i]);
        if(n) MoveStock(site,i,deposit,n);
    }
    ShowResources();
}

void PrototypeWorld::CraftGatheringTool()
{
    if(!RequireBackpack()) return;
    if(IsPlayersHome(HomeAddress(m_Interior))) {
        if(!CanUseHomeSpot(HomeUse::Work)) {
            SetDialogue(HasHomeSpot(HomeUse::Work)?"[도구 제작] 지정한 작업 자리로 이동하세요. "+HomeSpotDirections(HomeUse::Work):
                "[도구 제작] 내 거처에서 Ctrl+Enter를 열고 3으로 작업 자리를 지정하세요.");
            return;
        }
    } else if(InteractionSiteType()!=TypeId(FacilityType::FabricationRepairWorkshop)) {
        SetDialogue("[도구 제작] 내 거처의 작업 자리나 제작·정비공방에서 T를 누르세요.");return;
    }
    if(m_HasGatheringTool) { SetDialogue("[도구 제작] 이미 기본 채굴 도구를 가지고 있습니다."); return; }
    if(m_Knowledge[0]<1 || m_Resources[0]<6 || m_Resources[1]<6) {
        SetDialogue("[도구 제작] 건축 기초 지식과 배낭의 목재 6개, 석재 6개가 필요합니다."); return;
    }
    m_Resources[0]-=6; m_Resources[1]-=6; m_HasGatheringTool=true;
    SetDialogue("[도구 제작 완료] 기본 채굴 도구를 만들었습니다.\n채굴·광물선별장 입구에서 G로 표층 광석을 얻을 수 있습니다.");
    m_FeedbackItem=ItemArt::Pick;
    m_Sounds.emit(GameSound::Cue::Craft);
}

bool PrototypeWorld::SeekResidentGear(ResidentNpc& npc)
{
    auto& w=npc.weapons;
    if(npc.car>=0 || npc.jobSite>=0 || npc.threatWait>0 || npc.machineRecovery>0 ||
       (w.hasGun && w.ammo+w.reserve>=PlayerWeapons::MagazineSize)) return false;
    const int slot=w.hasGun?2:0;
    const int expected=w.hasGun?ItemArt::Ammo:ItemArt::Pistol;
    auto available=[&](int site) {
        const auto it=m_TakenSupplies.find(site*17);
        return it==m_TakenSupplies.end() || !(it->second&(1u<<slot));
    };
    if(npc.gearSite>=0 && !available(npc.gearSite)) npc.gearSite=-1;
    if(npc.gearSite<0) {
        if(m_WorldSeconds<npc.nextGearCheck) return false;
        npc.nextGearCheck=m_WorldSeconds+45.f;
        float best=55.f;
        for(int i:(w.hasGun?m_AmmoSites:m_PistolSites)) {
            if(!available(i)) continue;
            const auto door=WorkAccess(i);
            const float d=hypotf(npc.worldX-door[0],npc.worldY-door[1]);
            if(d>=best || HomeEntrance(i).model<0) continue;
            best=d;npc.gearSite=i;
        }
    }
    const int site=npc.gearSite;
    if(site<0) return false;
    if(!AtWorkStation(npc,site)) {
        if(npc.workRoute.empty() && npc.interior.model<0 && !npc.usesBuildingSurface &&
           npc.workDestination==site && npc.rethinkAt>m_WorldSeconds) npc.gearSite=-1;
        return npc.gearSite>=0;
    }
    npc.gearSite=-1;
    std::vector<RoomDecor> decor;
    std::vector<RoomSupply> items;
    std::vector<int> fixtures;
    int desk;
    BuildRoom(HomeEntrance(site),0,site*17,false,false,decor,items,fixtures,desk);
    if(int(items.size())<=slot || items[slot].item!=expected || !available(site)) return false;
    m_TakenSupplies[site*17]|=1u<<slot;
    if(w.hasGun) w.reserve+=PlayerWeapons::MagazineSize;
    else w.hasGun=true;
    npc.nextGearCheck=m_WorldSeconds+1.f;
    SpatialSound(GameSound::Cue::Pickup,npc.worldX,npc.worldY,3.f);
    return true;
}
