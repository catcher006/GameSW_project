#include "../SimpleGame/FacilityArtRules.h"
#include <algorithm>
#include <array>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <crtdbg.h>
#include <iostream>
#include <queue>
#include <set>
#include <string>
#include <vector>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/FacilityCatalog.h"
#include "../SimpleGame/FacilityBalance.h"
#include "../SimpleGame/UrbanPlanning.h"
#include "../SimpleGame/WorldScale.h"
#include "../SimpleGame/BuildingModel.h"

using WorldContent::FacilityType;
using WorldContent::TypeId;

struct WorldTerrainTests {
    static void CheckBuildingSeparation(const PrototypeWorld& world) {
        struct PlacedBounds {float x0,y0,x1,y1;int model;bool facility;size_t index;};
        std::vector<PlacedBounds> buildings;
        auto add=[&](int model,int x,int y,int facingX,int facingY,
            const ModularBuildings::Bounds& reservation,bool facility,size_t index) {
            const auto* asset=ModularBuildings::Get(model);
            assert(asset && !asset->vertices.empty());
            const auto bounds=ModularBuildings::RotateBounds(asset->bounds,facingX,facingY);
            // Check actual exported roof/trim extents, not just nominal body
            // dimensions, before comparing separate world placements.
            assert(bounds.minimum.x>=reservation.minimum.x-.002f);
            assert(bounds.minimum.y>=reservation.minimum.y-.002f);
            assert(bounds.maximum.x<=reservation.maximum.x+.002f);
            assert(bounds.maximum.y<=reservation.maximum.y+.002f);
            const float mx=WorldContent::TilesToMetres(float(x)),my=WorldContent::TilesToMetres(float(y));
            buildings.push_back({mx+bounds.minimum.x,my+bounds.minimum.y,
                mx+bounds.maximum.x,my+bounds.maximum.y,model,facility,index});
        };
        for(size_t i=0;i<world.m_Facilities.size();++i) {
            const auto& site=world.m_Facilities[i];
            const int model=ModularBuildings::ForFacility(site.type);
            const auto cells=WorldContent::FacilityReservation(site.type);
            ModularBuildings::Bounds reservation;
            reservation.minimum={WorldContent::TilesToMetres(float(cells.x0))-.5f*WorldContent::kTileMetres,
                WorldContent::TilesToMetres(float(cells.y0))-.5f*WorldContent::kTileMetres,0};
            reservation.maximum={WorldContent::TilesToMetres(float(cells.x1))+.5f*WorldContent::kTileMetres,
                WorldContent::TilesToMetres(float(cells.y1))+.5f*WorldContent::kTileMetres,1000};
            add(model,site.x,site.y,0,-1,reservation,true,i);
        }
        for(size_t i=0;i<world.m_Buildings.size();++i) {
            const auto& b=world.m_Buildings[i];
            add(b.model,b.x,b.y,b.facingX,b.facingY,
                WorldContent::OrdinaryBuildingReservation(b.model,b.facingX,b.facingY),false,i);
        }
        std::sort(buildings.begin(),buildings.end(),[](const PlacedBounds& a,const PlacedBounds& b){return a.x0<b.x0;});
        for(size_t i=0;i<buildings.size();++i)for(size_t j=i+1;j<buildings.size() && buildings[j].x0<buildings[i].x1-.002f;++j) {
            const auto& a=buildings[i];const auto& b=buildings[j];
            const bool overlaps=(std::min)(a.y1,b.y1)>(std::max)(a.y0,b.y0)+.002f;
            if(overlaps)std::cerr<<"Rendered building bounds overlap: "<<(a.facility?"facility ":"ordinary ")<<a.index
                <<" "<<ModularBuildings::DefinitionAt(a.model).slug<<" ["<<a.x0<<","<<a.y0<<","<<a.x1<<","<<a.y1
                <<"] with "<<(b.facility?"facility ":"ordinary ")<<b.index<<" "<<ModularBuildings::DefinitionAt(b.model).slug
                <<" ["<<b.x0<<","<<b.y0<<","<<b.x1<<","<<b.y1<<"]\n";
            assert(!overlaps);
        }
    }
    static void CheckIndustrialGround(const PrototypeWorld& world) {
        for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
            const int model=ModularBuildings::ForFacility(type);
            const auto bounds=ModularBuildings::Reservation(model);
            const int access=WorldContent::OrdinaryAccessStep(model);
            const auto range=WorldContent::OrdinaryFrontageRange(model,false);
            assert(access*WorldContent::kTileMetres>=-bounds.minimum.y);
            assert(range.first>access && range.second>=range.first);
        }
        // Independent PDF source coordinates: receiving/recovery/enclosure
        // bodies are solid, while the elevated transfer bridges leave gaps.
        struct Probe {int type;float width,depth,solidX,solidY,openX,openY;};
        const Probe probes[]={
            {TypeId(FacilityType::MineralExtractionSorting),52,32,10,20,23,14},
            {TypeId(FacilityType::WasteResourceRecovery),56,34,10,15,25,5.8f},
            {TypeId(FacilityType::AdvancedMaterialsPlant),56,36,8,17,18.5f,11},
            {TypeId(FacilityType::AdvancedMaterialsPlant),56,36,28,18,37.5f,11},
            // The gantry post and portal jamb are solid, but the passage
            // between them and the set-back hall must stay open.
            {TypeId(FacilityType::CivilAssemblyWorks),74,44,6,1.35f,17.85f,2},
            {TypeId(FacilityType::CivilAssemblyWorks),74,44,10.5f,2,17.85f,2},
            // The raised government plinth is a solid platform boundary in
            // the current flat-ground movement model; its exterior is clear.
            {TypeId(FacilityType::CentralGovernmentOffice),62,40,6,2,6,-1},
            // Research wings do not fill the gap under the elevated bridge.
            {TypeId(FacilityType::InformationElectronicsInstitute),42,28,10,10,20,8},
            // Both exposed water and the basin divider block walking, while
            // the narrow ground strip west of the rim remains accessible.
            {TypeId(FacilityType::IntegratedWaterFacility),56,38,10,10,.5f,10},
            {TypeId(FacilityType::IntegratedWaterFacility),56,38,19,10,.5f,10}
        };
        for(const auto& probe:probes) {
            const float solidX=probe.solidX-probe.width*.5f,solidY=probe.solidY-probe.depth*.5f;
            const float openX=probe.openX-probe.width*.5f,openY=probe.openY-probe.depth*.5f;
            assert(WorldContent::FacilityGroundContains(probe.type,solidX,solidY,.3f));
            assert(!WorldContent::FacilityGroundContains(probe.type,openX,openY,.3f));
            const int model=ModularBuildings::ForFacility(probe.type);
            for(const auto& site:world.m_Facilities) {
                if(ModularBuildings::ForFacility(site.type)!=model)continue;
                assert(!world.CanWalk(site.x+WorldContent::MetresToTiles(solidX),
                    site.y+WorldContent::MetresToTiles(solidY)));
                assert(world.CanWalk(site.x+WorldContent::MetresToTiles(openX),
                    site.y+WorldContent::MetresToTiles(openY)));
            }
        }
    }
    static void CheckCoastalDevelopment(const PrototypeWorld& world) {
        using Terrain=PrototypeWorld::Terrain;
        // The same continuous shore separates wet and dry ground between tile centers.
        const float westY=0.f;
        const float westX=WorldContent::kCoastWest+13.f*std::sin(.6f);
        const float southX=float(WorldContent::kCityLayout[3].x);
        const float southY=WorldContent::kCoastSouth+
            16.f*std::sin(southX*.012f/WorldContent::kGeographyScale+.6f);
        assert(WorldContent::CoastClearance(westX-4.f,westY)<0.f);
        assert(WorldContent::CoastClearance(westX+4.f,westY)>0.f);
        assert(WorldContent::CoastClearance(southX,southY+4.f)<0.f);
        assert(WorldContent::CoastClearance(southX,southY-4.f)>0.f);
        assert(!world.CanWalk(westX-4.f,westY) && world.CanWalk(westX+4.f,westY));
        assert(!world.CanWalk(southX,southY+4.f) && world.CanWalk(southX,southY-4.f));
        assert(!WorldContent::WithinCoast(WorldContent::kCoastWest-9.f,
            WorldContent::kCoastNorthGate-16.f,8.f));
        assert(!WorldContent::WithinCoast(0.f,WorldContent::kCoastSouth+20.f,8.f));

        const float testedSetback=WorldContent::kCoastalSetbackMin-1.f;
        const int extent=world.kWorldExtent,side=world.kWorldSide;
        int westUrbanShore=0,southUrbanShore=0;
        auto checkShore=[&](int x,int y,int& urbanShore) {
            const float clearance=WorldContent::CoastClearance(float(x),float(y));
            if(clearance<1.f || clearance>=testedSetback) return;
            assert(WorldContent::WithinCoast(float(x),float(y),testedSetback));
            if(world.MonitoringDistrictAt(float(x),float(y))>=0) ++urbanShore;
            const int cell=(y+extent)*side+x+extent;
            const Terrain ground=world.m_Terrain[cell];
            assert(ground==Terrain::Field || ground==Terrain::Forest || ground==Terrain::Mountain ||
                (ground==Terrain::Water && world.IsRiverWater(float(x),float(y))));
            assert(!world.m_RoadClasses[cell] && !world.m_RailTiles[cell] && !world.m_SidewalkTiles[cell]);
            assert(!world.m_BuildingFootprints[cell] && !world.m_FacilityFootprints[cell]);
            assert(!world.m_BuildingAccess[cell] && !world.m_FacilityAccess[cell]);
            assert(!world.m_BlockGround[cell] && !world.HasPlacedStreetProp(cell));
        };
        for(int y=int(WorldContent::kCoastNorthGate)+10;y<extent-2;++y)
            for(int x=int(WorldContent::kCoastWest)-16;x<=int(WorldContent::kCoastWest)+28;++x)
                checkShore(x,y,westUrbanShore);
        for(int x=-extent+2;x<extent-2;++x)
            for(int y=int(WorldContent::kCoastSouth)-27;y<=int(WorldContent::kCoastSouth)+18;++y)
                checkShore(x,y,southUrbanShore);
        assert(westUrbanShore>100 && southUrbanShore>100);
        std::cout<<"Natural coastal ground inside administrative bounds: "<<westUrbanShore
                 <<" west cells, "<<southUrbanShore<<" south cells\n";
    }

    static void CheckCityMargins(const PrototypeWorld& world) {
        using Terrain=PrototypeWorld::Terrain;
        for(int city=0;city<int(world.m_Cities.size());++city) {
            const auto& layout=WorldContent::kCityLayout[city];
            assert(WorldContent::UrbanFootprintClearance(city,float(layout.x),float(layout.y))>0.f);
            for(int dy:{-1,1}) for(int dx:{-1,1}) {
                const int x=layout.x+dx*(layout.halfWidth-3);
                const int y=layout.y+dy*(layout.halfHeight-3);
                assert(WorldContent::CityContains(city,float(x),float(y)));
                assert(WorldContent::UrbanFootprintClearance(city,float(x),float(y))<0.f);
                const Terrain ground=world.GetBaseTerrain(x,y);
                assert(ground!=Terrain::Ruin && ground!=Terrain::Rubble);
            }
        }
    }

    static void CheckRiverBanks(const PrototypeWorld& world) {
        const int extent=world.kWorldExtent,side=world.kWorldSide;
        assert(world.m_RiverRoadLandings.size()==world.m_Terrain.size());
        int landings[2]={};
        for(int x=-extent+2;x<=extent-2;++x) {
            const float center=world.RiverCenterSmooth(float(x));
            const float width=world.RiverHalfWidthSmooth(float(x));
            for(int bank:{-1,1}) {
                const float wet=center+bank*(width-.25f),dry=center+bank*(width+.25f);
                assert(world.RiverBankClearance(float(x),wet)<0.f && world.IsRiverWater(float(x),wet));
                assert(world.RiverBankClearance(float(x),dry)>0.f && !world.IsRiverWater(float(x),dry));
            }
            for(int y=int(center)-12;y<=int(center)+12;++y) {
                const int cell=(y+extent)*side+x+extent;
                if(!world.m_RiverRoadLandings[cell]) continue;
                const float clearance=world.RiverBankClearance(float(x),float(y));
                assert(clearance>0.f && clearance<7.f);
                assert(!world.m_RoadClasses[cell] && !world.m_RailTiles[cell]);
                assert(!world.m_BuildingFootprints[cell] && !world.m_FacilityFootprints[cell]);
                ++landings[y>center];
            }
        }
        assert(landings[0]>0 && landings[1]>0);
        std::cout<<"Dry river landings clear of traffic and foundations: "<<landings[0]<<" / "<<landings[1]
            <<" cells on the two banks\n";
    }

    static void CheckDistrictSeams(const PrototypeWorld& world,uint32_t seed) {
        using Terrain=PrototypeWorld::Terrain;
        auto index=[&](int x,int y) {
            return (y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;
        };
        int tested[2]={};
        for(int city=0;city<int(world.m_Cities.size());++city)
            for(int a=0;a<world.m_Cities[city].districtCount;++a)
                for(int b=a+1;b<world.m_Cities[city].districtCount;++b) {
                    const auto first=WorldContent::DistrictBounds(city,a);
                    const auto second=WorldContent::DistrictBounds(city,b);
                    int ax,ay,bx,by;
                    WorldContent::DistrictCenter(city,a,ax,ay);
                    WorldContent::DistrictCenter(city,b,bx,by);
                    for(bool alongX:{false,true}) {
                        const float firstLow=alongX?first.minX:first.minY;
                        const float firstHigh=alongX?first.maxX:first.maxY;
                        const float secondLow=alongX?second.minX:second.minY;
                        const float secondHigh=alongX?second.maxX:second.maxY;
                        if(firstHigh!=secondLow && secondHigh!=firstLow) continue;
                        const int seam=int(firstHigh==secondLow?firstHigh:secondHigh);
                        const int low=int(alongX?(std::max)(first.minY,second.minY):(std::max)(first.minX,second.minX));
                        const int high=int(alongX?(std::min)(first.maxY,second.maxY):(std::min)(first.maxX,second.maxX));
                        for(int station=low+1;station<high;++station) {
                            auto crossSectionCell=[&](int position,int offset) {
                                return alongX?index(position,station+offset):index(station+offset,position);
                            };
                            auto roadAt=[&](int position,int offset) {
                                const int cell=crossSectionCell(position,offset);
                                return world.m_RoadClasses[cell]>0 && !world.m_RailTiles[cell] &&
                                    (world.m_Terrain[cell]==Terrain::Road || world.m_Terrain[cell]==Terrain::Bridge);
                            };
                            // Select straight sections from their actual footprint,
                            // independently of block spacing or district centers.
                            auto widthAt=[&](int position) {
                                if(!roadAt(position,0)) return std::pair<int,int>{0,0};
                                int left=0,right=0;
                                while(left>=-7 && roadAt(position,left-1)) --left;
                                while(right<=7 && roadAt(position,right+1)) ++right;
                                return std::pair<int,int>{left,right};
                            };
                            const auto section=widthAt(seam-5);
                            if(section.first==section.second || section.first<=-8 || section.second>=8 ||
                               section!=widthAt(seam+5)) continue;
                            bool stable=true;
                            for(int delta:{-6,-4,4,6}) stable=stable && section==widthAt(seam+delta);
                            if(!stable) continue;
                            bool eligible=true;
                            for(int offset=section.first;offset<=section.second;++offset) {
                                const int x=alongX?seam:station+offset,y=alongX?station+offset:seam;
                                eligible=eligible && world.m_RoadClasses[crossSectionCell(seam-1,offset)]>0 &&
                                    world.m_RoadClasses[crossSectionCell(seam+1,offset)]>0 && !world.m_RailTiles[index(x,y)];
                                for(int step=-3;step<=3 && eligible;++step)
                                    eligible=world.GetBaseTerrain(x+(alongX?step:0),y+(alongX?0:step))!=Terrain::Water;
                            }
                            if(!eligible) continue;
                            ++tested[alongX];
                            for(int offset=section.first;offset<=section.second;++offset) {
                                const int cell=crossSectionCell(seam,offset);
                                if(!world.m_RoadClasses[cell] || world.m_SidewalkTiles[cell])
                                    std::cerr<<"Unjoined district street for seed "<<seed<<" at "
                                             <<(alongX?seam:station+offset)<<','<<(alongX?station+offset:seam)<<'\n';
                                assert(world.m_RoadClasses[cell]>0 && world.m_ProtectedRoads[cell]);
                                assert(!world.m_SidewalkTiles[cell]);
                            }
                        }
                    }
                }
        assert(tested[0]>0 && tested[1]>0);
        std::cout<<"Aligned dry district street crossings: "<<tested[0]<<" vertical, "<<tested[1]<<" horizontal\n";
    }

    static float CityBoundaryGap(int first,int second) {
        const auto& a=WorldContent::kCityLayout[first];
        const auto& b=WorldContent::kCityLayout[second];
        const float x=float((std::max)(0,std::abs(a.x-b.x)-a.halfWidth-b.halfWidth));
        const float y=float((std::max)(0,std::abs(a.y-b.y)-a.halfHeight-b.halfHeight));
        return WorldContent::TilesToMetres(std::hypot(x,y));
    }

    static void CheckProvinceClusters(const PrototypeWorld& world) {
        using Terrain=PrototypeWorld::Terrain;
        const auto& capital=WorldContent::kCityLayout[0];
        for(int city=1;city<10;++city) {
            const auto& layout=WorldContent::kCityLayout[city];
            const int province=WorldContent::ProvinceForCity(city);
            assert(province==(city-1)/3);
            if(province==0) assert(layout.y<capital.y);
            if(province==1) assert(layout.x<capital.x);
            if(province==2) assert(layout.y>capital.y);
        }
        assert(WorldContent::ProvinceForCity(0)==-1);
        assert(WorldContent::kCityLayout[7].y>capital.y);
        assert(WorldContent::kCityLayout[6].y>capital.y);
        for(int first:{1,7})
            assert(WorldContent::kCityLayout[first].x+WorldContent::kCityLayout[first+1].x+
                WorldContent::kCityLayout[first+2].x>capital.x*3);

        const int side=world.kWorldSide,extent=world.kWorldExtent,total=side*side;
        const auto index=[&](int x,int y) {return (y+extent)*side+x+extent;};
        const int offsets[]={1,-1,side,-side};
        for(int province=0;province<3;++province) {
            const int first=province*3+1;
            std::array<bool,10> joined={{}};
            joined[first]=true;
            for(int pass=0;pass<3;++pass) for(const auto& link:WorldContent::kCityLinks) {
                if(WorldContent::ProvinceForCity(link[0])!=province ||
                   WorldContent::ProvinceForCity(link[1])!=province) continue;
                assert(CityBoundaryGap(link[0],link[1])<=400.f);
                if(joined[link[0]] || joined[link[1]]) joined[link[0]]=joined[link[1]]=true;
            }
            for(int city=first;city<first+3;++city) assert(joined[city]);

            // The three cities can share actual roads without passing through
            // another province or the capital.
            std::vector<unsigned char> seen(total,0);
            std::vector<int> pending;
            const auto& origin=world.m_Cities[first];
            const int start=index(origin.x,origin.y);
            seen[start]=1;pending.push_back(start);
            for(size_t head=0;head<pending.size();++head) for(int offset:offsets) {
                const int next=pending[head]+offset;
                if(next<0 || next>=total || seen[next] || !world.m_RoadClasses[next] ||
                   (world.m_Terrain[next]!=Terrain::Road && world.m_Terrain[next]!=Terrain::Bridge)) continue;
                const int x=next%side-extent,y=next/side-extent;
                const int district=world.MonitoringDistrictAt(float(x),float(y));
                const int city=world.MonitoringCityForDistrict(district);
                if(city>=0 && WorldContent::ProvinceForCity(city)!=province) continue;
                seen[next]=1;pending.push_back(next);
            }
            for(int city=first;city<first+3;++city)
                assert(seen[index(world.m_Cities[city].x,world.m_Cities[city].y)]);
        }
        std::cout<<"PASS: three clustered provinces with internal roads clear of other administrative regions\n";
    }

    static void Run(uint32_t seed) {
        PrototypeWorld world(nullptr,1280,720,seed);
        using Terrain=PrototypeWorld::Terrain;
        const float mapMetres=WorldContent::TilesToMetres(float(world.PlayableExtentX()*2+1));
        assert(mapMetres==5004.f && WorldContent::TilesToMetres(float(world.PlayableExtentY()*2+1))==5004.f);
        assert(!world.CanWalk(world.PlayableExtentX()+1.f,0.f) && !world.CanWalk(0.f,-world.PlayableExtentY()-1.f));
        assert(WorldContent::kPlayerHeightMetres==1.8f);
        for(float x:{-1500.f,-400.f,0.f,400.f,1500.f}) {
            const float slope=(WorldContent::RiverCenter(x+.25f)-WorldContent::RiverCenter(x-.25f))/.5f;
            assert(std::abs(slope-WorldContent::RiverSlope(x))<.001f);
            assert(std::abs(world.RiverCenterSmooth(x)-WorldContent::RiverCenter(x))<.001f);
            assert(std::abs(world.RiverHalfWidthSmooth(x)-WorldContent::RiverHalfWidth(x))<.001f);
        }
        std::cout<<"Metric world width "<<mapMetres<<" m, player "<<WorldContent::kPlayerHeightMetres<<" m\n";
        assert(world.m_Cities.size()==10);
        assert(world.m_Cities[0].districtCount==5);
        int districts=0;
        for(int city=0;city<10;++city) {
            const auto& c=world.m_Cities[city];
            const auto& fixed=WorldContent::kCityLayout[city];
            assert(c.x==fixed.x && c.y==fixed.y);
            const float areaRatio=float(fixed.halfWidth*fixed.halfHeight*4)/float(WorldContent::kReferenceSmallCitySide*WorldContent::kReferenceSmallCitySide);
            const auto& legacy=WorldContent::kLegacyCityLayout[city];
            assert(std::abs(fixed.halfWidth-legacy.halfWidth*.69f)<=.51f);
            assert(std::abs(fixed.halfHeight-legacy.halfHeight*.69f)<=.51f);
            // Region bounds round to whole four-metre cells.
            assert(std::abs(areaRatio-(city==0?10.f:c.districtCount==4?4.f:2.f))<.05f);
            districts+=c.districtCount;
            assert(c.firstDistrict>=0 && c.firstDistrict+c.districtCount<=29);
            assert(std::abs(c.x)+fixed.halfWidth<world.PlayableExtentX());
            assert(std::abs(c.y)+fixed.halfHeight<world.PlayableExtentY());
            assert(world.GetTerrain(c.x,c.y)==Terrain::Road || world.GetTerrain(c.x,c.y)==Terrain::Bridge);
            for(int local=0;local<c.districtCount;++local) {
                const auto b=WorldContent::DistrictBounds(city,local);
                const float ratio=(b.maxX-b.minX)*(b.maxY-b.minY)/float(WorldContent::kReferenceSmallCitySide*WorldContent::kReferenceSmallCitySide);
                assert(std::abs(ratio-(city==0?2.f:1.f))<.015f);
            }
        }
        assert(districts==29);
        for(const auto& resident:world.m_Residents) {
            assert(resident.home>=0 && resident.field>=0);
            assert(world.m_Facilities.at(resident.field).type==TypeId(FacilityType::CropProduction));
        }
        CheckProvinceClusters(world);
        CheckCoastalDevelopment(world);
        CheckRiverBanks(world);
        CheckCityMargins(world);
        CheckDistrictSeams(world,seed);
        for(int a=0;a<10;++a) for(int b=a+1;b<10;++b) {
            const auto& first=WorldContent::kCityLayout[a];
            const auto& second=WorldContent::kCityLayout[b];
            assert(std::abs(first.x-second.x)>=first.halfWidth+second.halfWidth ||
                   std::abs(first.y-second.y)>=first.halfHeight+second.halfHeight);
        }
        int urban=0,urbanGround=0;
        const int playableCells=(world.PlayableExtentX()*2+1)*(world.PlayableExtentY()*2+1);
        for(int y=-world.PlayableExtentY();y<=world.PlayableExtentY();++y)
            for(int x=-world.PlayableExtentX();x<=world.PlayableExtentX();++x) {
                if(world.MonitoringDistrictAt(float(x),float(y))>=0) ++urban;
                const auto tile=world.GetTerrain(x,y);
                if(tile==Terrain::Road || tile==Terrain::Bridge || tile==Terrain::Ruin || tile==Terrain::Rubble) ++urbanGround;
            }
        const float urbanCoverage=float(urban)/float(playableCells);
        assert(urbanCoverage>.62f && urbanCoverage<.65f);
        std::cout<<"Urban coverage "<<urbanCoverage*100.f<<"%\n";
        assert(urbanGround>urban/2);
        assert(float(urbanGround)/float(playableCells)<.80f);
        float minimumCityGap=1e20f,maximumCityGap=0.f;
        for(const auto& link:WorldContent::kCityLinks) {
            const auto& a=WorldContent::kCityLayout[link[0]];
            const auto& b=WorldContent::kCityLayout[link[1]];
            const int gapX=(std::max)(0,std::abs(a.x-b.x)-a.halfWidth-b.halfWidth);
            const int gapY=(std::max)(0,std::abs(a.y-b.y)-a.halfHeight-b.halfHeight);
            const float gapMetres=WorldContent::TilesToMetres(std::hypot(float(gapX),float(gapY)));
            assert(gapMetres>=200.f && gapMetres<=600.f);
            minimumCityGap=(std::min)(minimumCityGap,gapMetres);
            maximumCityGap=(std::max)(maximumCityGap,gapMetres);
        }
        std::cout<<"Connected city boundary distances "<<minimumCityGap<<"–"<<maximumCityGap<<" m\n";
        const auto& capital=world.m_Cities[world.m_StartCity];
        // Camera movement translates every ground anchor by the same amount.
        const float cameraX=world.m_CameraX,cameraY=world.m_CameraY;
        for(float offset : {-18.f,0.f,18.f}) {
            float ax,ay,bx,by;
            world.WorldToScreen(cameraX+offset,cameraY+offset,&ax,&ay);
            world.m_CameraX=cameraX+0.375f;world.m_CameraY=cameraY-0.125f;
            world.WorldToScreen(cameraX+offset,cameraY+offset,&bx,&by);
            assert(std::abs((bx-ax)+WorldContent::kTileHalfWidthPixels*.5f)<.01f);
            assert(std::abs((by-ay)+WorldContent::kTileHalfHeightPixels*.25f)<.01f);
            float adjacentX,adjacentY;
            world.WorldToScreen(cameraX+offset+1.f,cameraY+offset,&adjacentX,&adjacentY);
            assert(std::abs(adjacentX-bx-WorldContent::kTileHalfWidthPixels)<.01f);
            assert(std::abs(adjacentY-by-WorldContent::kTileHalfHeightPixels)<.01f);
            world.m_CameraX=cameraX;world.m_CameraY=cameraY;
        }
        assert(world.RiverHalfWidthAt(0)>3.5f && world.RiverHalfWidthAt(0)<6.5f);
        assert(world.m_PlayerX==world.m_StartX && world.m_PlayerY==world.m_StartY);
        assert(world.m_StartX==world.m_Cities[world.m_StartCity].x);
        assert(world.m_StartY==world.m_Cities[world.m_StartCity].y);
        assert(world.m_SceneGraph.FindActor(world.m_EquipmentCacheActor)->GetType()==ActorType::EquipmentCache);
        const auto home=std::find_if(world.m_Facilities.begin(),world.m_Facilities.end(),
            [&](const PrototypeWorld::Facility& s) {
                return s.district==world.m_Cities[world.m_StartCity].firstDistrict &&
                    s.type==TypeId(FacilityType::FabricationRepairWorkshop) && std::abs(s.x-world.m_StartX)<=40 &&
                    std::abs(s.y-world.m_StartY)<=40;
            });
        assert(home!=world.m_Facilities.end());

        const int side=world.kWorldSide,extent=world.kWorldExtent;
        auto index=[&](int x,int y) { return (y+extent)*side+x+extent; };
        if(seed==2779643124u) {
            const int x=156,y=-90,cell=index(x,y);
            const bool pedestrianCorner=world.GetTerrain(x,y)==Terrain::Bridge &&
                world.GetTerrain(x-1,y)==Terrain::Bridge && !world.m_RoadClasses[index(x-1,y)] &&
                world.GetTerrain(x,y-1)==Terrain::Bridge && !world.m_RoadClasses[index(x,y-1)] &&
                world.GetTerrain(x,y+1)==Terrain::Road && world.m_RoadClasses[index(x,y+1)];
            if(pedestrianCorner) {
                assert(!world.m_RoadClasses[cell]);
                assert(std::none_of(world.m_RoadPaintSegments.begin(),world.m_RoadPaintSegments.end(),
                    [&](const PrototypeWorld::RoadPaintSegment& paint) {
                        return paint.bridgeDeck && paint.x==float(x) && paint.y==float(y);
                    }));
                std::cout<<"PASS: pedestrian bridge corner stays clear of vehicle paint\n";
            }
        }
        std::vector<unsigned char> seen(side*side,0);
        std::queue<int> pending;
        const int start=index(world.m_StartX,world.m_StartY);
        seen[start]=1; pending.push(start);
        const int directions[4]={1,-1,side,-side};
        while(!pending.empty()) {
            const int current=pending.front(); pending.pop();
            for(int direction:directions) {
                const int next=current+direction;
                if(next<0 || next>=side*side || seen[next] ||
                   (world.m_Terrain[next]!=Terrain::Road && world.m_Terrain[next]!=Terrain::Bridge && !world.m_FacilityAccess[next])) continue;
                seen[next]=1; pending.push(next);
            }
        }
        for(const auto& c:world.m_Cities) assert(seen[index(c.x,c.y)]);
        for(int y=-extent+2;y<extent-2;++y) for(int x=-extent+2;x<extent-2;++x) {
            const int cell=index(x,y);
            if(world.m_RoadClasses[cell]>0) assert(seen[cell]);
            if(!world.m_FacilityAccess[cell]) continue;
            assert(seen[cell] && !world.m_FacilityFootprints[cell] && !world.m_BuildingFootprints[cell]);
            assert(world.CanWalk(float(x),float(y)));
            assert(world.CanWalk(float(x)+0.25f,float(y)));
            if(!world.CanWalk(float(x)-0.25f,float(y)))
                std::cerr<<"Blocked access "<<x<<","<<y<<" terrain "<<int(world.GetTerrain(x,y))<<" seed "<<seed<<std::endl;
            assert(world.CanWalk(float(x)-0.25f,float(y)));
            assert(world.CanWalk(float(x),float(y)+0.25f));
            assert(world.CanWalk(float(x),float(y)-0.25f));
        }
        // A wide side street must stop flush with the opposite curb of
        // the narrower through street, including the half-cell offset.
        std::vector<unsigned char> axis(world.m_RoadClasses.size());
        for(const auto& r:world.m_RoadCorridors) {
            auto& w=axis[index(r.x,r.y)];
            w=(std::max)(int(w),r.halfWidth);
        }
        if(seed==1) {
            for(auto c:std::vector<std::pair<int,int>>{{-310,-193},{513,-95},{-546,-609},{-362,-609}}) {
                const int at=index(c.first,c.second),stride=2*extent+1;
                for(int d=-3;d<=2;++d) {
                    if(bool(world.m_RoadClasses[at+d*stride])!=(d>=-2 && d<2)) {
                        std::cerr<<"Unexpected straight width "<<c.first<<","<<c.second<<" offset "<<d<<std::endl;
                        assert(false);
                    }
                }
            }
        }
        // Follow actual painted lanes along both axes, including the
        // far edge of each district. Junction gaps have no painted lanes.
        for(int along:{1,2*extent+1}) {
            std::vector<unsigned char> lanes(axis.size());
            for(const auto& paint:world.m_RoadPaintSegments) {
                if(paint.alongX!=(along==1) || paint.bridgeDeck) continue;
                lanes[index(int(ceilf(paint.x)),int(ceilf(paint.y)))]=paint.lanes()*2;
            }
            for(const auto& road:world.m_RoadCorridors) {
                const int start=index(road.x,road.y);
                if(axis[start-along]) continue;
                int previous=0,current=0;
                for(int p=start;axis[p];p+=along) {
                    if(!lanes[p] || lanes[p]==current) continue;
                    assert(!(previous==4 && current==6 && lanes[p]==4));
                    previous=current;
                    current=lanes[p];
                }
            }
        }
        int checkedT=0,bends=0,orientations=0;
        std::vector<unsigned> pixel;
        for(const auto& r:world.m_RoadCorridors) {
            const int at=index(r.x,r.y),stride=2*extent+1;
            if(bool(axis[at-1])!=bool(axis[at+1]) &&
               bool(axis[at-stride])!=bool(axis[at+stride])) {
                int sx=axis[at+1]?1:-1,sy=axis[at+stride]?1:-1;
                int h=axis[at+sx],v=axis[at+sy*stride],radius=(std::max)(h,v);
                bool clear=h!=v;
                for(int y=-radius-3;clear && y<=radius+3;++y)
                    for(int x=-radius-3;x<=radius+3;++x) {
                        int p=at+y*stride+x;
                        // Bridge decks extend across water without centreline
                        // stamps. Their landings are not two-arm bends.
                        if(world.m_Terrain[p]==PrototypeWorld::Terrain::Bridge) clear=false;
                        if(!x && !y) continue;
                        if(axis[p]!=(!y && x*sx>0?h:!x && y*sy>0?v:0)) clear=false;
                    }
                if(clear) {
                    ++bends;
                    orientations|=1<<((sx>0)+2*(sy>0));
                    for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
                        bool expected=x>=(sx<0?-radius:-v) && x<=(sx>0?radius:v-1) &&
                            y>=(sy<0?-radius:-h) && y<=(sy>0?radius:h-1) &&
                            (x>=-v && x<v || y>=-h && y<h);
                        if(bool(world.m_RoadClasses[at+y*stride+x])!=expected) {
                            std::cerr<<"Bend "<<r.x<<","<<r.y<<" arms "<<sx*h<<","<<sy*v
                                     <<" offset "<<x<<","<<y<<" expected "<<expected<<std::endl;
                            for(int j=5;j>=-5;--j) {
                                for(int i=-5;i<=5;++i) {
                                    int p=at+i+j*stride;
                                    std::cerr<<(axis[p]?char('0'+axis[p]):world.m_RoadClasses[p]?'#':world.m_Terrain[p]==PrototypeWorld::Terrain::Road?'x':'.');
                                }
                                std::cerr<<std::endl;
                            }
                            assert(false);
                        }
                    }
                }
            }
            for(int out:{-1,1,-stride,stride}) {
                const int along=abs(out)==1?stride:1;
                if(axis[at+out] || !axis[at-out] || !axis[at-along] ||
                   axis[at-along]!=axis[at+along] || axis[at-out]<=axis[at-along]) continue;
                // Exclude overlapping junctions where the apparent stem
                // is actually another parallel through street.
                const int radius=axis[at-out];
                bool isolated=true;
                for(int n=1;n<=radius+2;++n) {
                    if(axis[at-n*out]!=radius || axis[at+n*out]) isolated=false;
                    for(int sign:{-1,1}) {
                        const int p=at+sign*n*along;
                        if(axis[p]!=axis[at-along] || axis[p+out] || axis[p-out]) isolated=false;
                    }
                }
                if(!isolated) continue;
                const int first=axis[at-along]+(out<0);
                for(int offset=-radius;offset<=radius;++offset) {
                    const int base=at+offset*along;
                    assert(world.m_RoadClasses[base]);
                    for(int d=first;d<=radius;++d) {
                        if(world.m_RoadClasses[base+d*out]) {
                            std::cerr<<"T at "<<r.x<<","<<r.y<<" out "<<out<<" d "<<d<<" offset "<<offset<<std::endl;
                            for(int y=8;y>=-8;--y) {
                                for(int x=-9;x<=9;++x) {
                                    int n=at+y*stride+x;
                                    std::cerr<<(!x && !y?'@':axis[n]?char('0'+axis[n]):world.m_RoadClasses[n]?'#':'.');
                                }
                                std::cerr<<std::endl;
                            }
                        }
                        assert(!world.m_RoadClasses[base+d*out]);
                    }
                }
                ++checkedT;
            }
        }
        std::cout<<"Unequal bends "<<bends<<" orientation mask "<<orientations<<std::endl;
        assert(orientations==15);
        assert(checkedT>0);
        int reclaimed=0;
        for(const auto& paint:world.m_RoadPaintSegments) {
            if(paint.bridgeDeck || paint.bridgeApproach) continue;
            world.DrawMapRaster(pixel,1,1,ceilf(paint.x),ceilf(paint.y),2.f);
            assert(pixel[0]==0x5a7073 || pixel[0]==0x94a397);
        }
        for(int at:world.m_FormerRoadEdges) {
            if(world.m_Terrain[at]!=Terrain::Road) continue;
            world.DrawMapRaster(pixel,1,1,float(at%(2*extent+1)-extent),float(at/(2*extent+1)-extent),2.f);
            assert(pixel[0]!=0x5a7073);
            ++reclaimed;
        }
        assert(reclaimed>0);
        std::cout<<"Flush T junctions "<<checkedT<<", reclaimed map cells "<<reclaimed<<std::endl;
        std::array<int,4> classes={{}};
        for(const auto& corridor:world.m_RoadCorridors) {
            assert(corridor.halfWidth>=1 && corridor.halfWidth<=3);
            assert(corridor.lanes==corridor.halfWidth*2);
            ++classes[corridor.halfWidth];
            for(int dy=-corridor.halfWidth;dy<=corridor.halfWidth;++dy)
                for(int dx=-corridor.halfWidth;dx<=corridor.halfWidth;++dx) {
                    const int cell=index(corridor.x+dx,corridor.y+dy);
                    assert(world.m_Terrain[cell]==Terrain::Road || world.m_Terrain[cell]==Terrain::Bridge);
                    assert(world.m_ProtectedRoads[cell] && !world.m_FacilityFootprints[cell]);
                    assert(!world.m_BuildingFootprints[cell]);
                }
        }
        assert(classes[1]>0 && classes[2]>0 && classes[3]>0);
        assert(WorldContent::FacilityPhysicalRule(TypeId(FacilityType::CivilAssemblyWorks)).lengthMeters>
               WorldContent::FacilityPhysicalRule(TypeId(FacilityType::DetachedResidence)).lengthMeters);
        std::set<std::string> addresses;
        std::set<int> allTypes;
        std::vector<int> siteCounts(WorldContent::kSiteTypeCount,0);
        for(const auto& site:world.m_Facilities) {
            assert(site.district>=0 && site.district<29);
            assert(world.MonitoringDistrictAt(float(site.x),float(site.y))==site.district);
            assert(site.type>=0 && site.type<int(WorldContent::kSiteTypeCount));
            const int cell=index(site.x,site.y);
            assert(world.m_FacilityCenters[cell]>=0);
            const int model=ModularBuildings::ForFacility(site.type);
            const bool industrial=ModularBuildings::SourceModel(model)>=ModularBuildings::LivingCount;
            const auto reservation=WorldContent::FacilityReservation(site.type);
            for(int oy=reservation.y0;oy<=reservation.y1;++oy)
                for(int ox=reservation.x0;ox<=reservation.x1;++ox) {
                assert(!world.m_ProtectedRoads[index(site.x+ox,site.y+oy)]);
                const Terrain natural=world.GetBaseTerrain(site.x+ox,site.y+oy);
                assert(natural!=Terrain::Water && natural!=Terrain::Mountain);
                if(site.x+ox>WorldContent::kRiverMinX && site.x+ox<WorldContent::kRiverMaxX)
                    assert(std::abs(float(site.y+oy)-world.RiverCenterAt(site.x+ox))>=
                           world.RiverHalfWidthAt(site.x+ox)+3.f);
            }
            if(industrial) {
                const auto& ground=ModularBuildings::GroundRectangles(model);
                assert(!ground.empty());
                for(const auto& box:ground) {
                    const float mx=(box.minimum.x+box.maximum.x)*.5f,my=(box.minimum.y+box.maximum.y)*.5f;
                    assert(WorldContent::FacilityGroundContains(site.type,mx,my));
                    assert(!world.CanWalk(site.x+WorldContent::MetresToTiles(mx),site.y+WorldContent::MetresToTiles(my)));
                }
                const auto& entry=ModularBuildings::MainEntry(model);
                const auto access=WorldContent::FacilityAccessOffset(site.type);
                assert(access.x==int(std::floor(WorldContent::MetresToTiles(entry.position.x)+.5f)));
                assert(access.y==reservation.y0);
            } else assert(!world.CanWalk(float(site.x),float(site.y)));
            const auto access=WorldContent::FacilityAccessOffset(site.type);
            const int accessX=site.x+access.x,accessY=site.y+access.y;
            assert(world.CanWalk(float(accessX),float(accessY)));
            if(!seen[index(accessX,accessY)])
                std::cerr<<"Disconnected entrance seed "<<seed<<" at "<<site.x<<","<<site.y
                         <<" district "<<site.district<<" type "<<site.type<<"\n";
            assert(world.m_FacilityAccess[index(accessX,accessY)]);
            assert(seen[index(accessX,accessY)]);
            assert(addresses.insert(world.FacilityAddress(site)).second);
            allTypes.insert(site.type);
            ++siteCounts[site.type];
        }
        CheckIndustrialGround(world);
        // The established inhabited core must survive the larger authored
        // reservations in every terrain seed, not only the exploration seed.
        assert(world.m_Villages.size()==10 && world.m_Residents.size()>=20);
        std::set<int> villageCities;
        for(const auto& village:world.m_Villages) {
            assert(village.city>=0 && village.city<int(world.m_Cities.size()));
            assert(villageCities.insert(village.city).second);
            const auto& city=world.m_Cities[village.city];
            const int core[][2]={{village.square,TypeId(FacilityType::PublicShelter)},
                {village.storage,TypeId(FacilityType::CommonStorage)},
                {village.kitchen,TypeId(FacilityType::FoodProcessing)}};
            for(const auto& expected:core) {
                assert(expected[0]>=0 && expected[0]<int(world.m_Facilities.size()));
                const auto& site=world.m_Facilities[expected[0]];
                assert(site.type==expected[1]);
                assert(site.district>=city.firstDistrict && site.district<city.firstDistrict+city.districtCount);
            }
        }
        for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
            assert((allTypes.count(type)!=0)==WorldContent::SiteAvailable(type,world.m_Layout));
            const int cap=WorldContent::kSiteBalance[type].maxWorld;
            if(cap>0) assert(siteCounts[type]<=cap);
        }
        assert(allTypes.size()==35);
        std::array<int,29> textileCounts{},marketRecords{},cropFields{};
        for(const auto& f:world.m_Facilities) {
            if(f.type==TypeId(FacilityType::TextileWorkshop)) ++textileCounts.at(f.district);
            if(f.type==TypeId(FacilityType::CropProduction)) ++cropFields.at(f.district);
            if(f.formerMarket) {
                assert(f.type==TypeId(FacilityType::DailySupplyShop));
                ++marketRecords.at(f.district);
            }
        }
        for(const auto& b:world.m_Buildings)
            if(b.appearance==TypeId(FacilityType::TextileWorkshop)) ++textileCounts.at(b.district);
        for(size_t d=0;d<textileCounts.size();++d) {
            assert(textileCounts[d]>0 && textileCounts[d]<=WorldContent::kPhaseOneTextileLimitPerDistrict);
            assert(marketRecords[d]==1);
            assert(cropFields[d]>0);
        }
        assert(std::count(world.m_RailTiles.begin(),world.m_RailTiles.end(),1)>100);
        int water=0,bridges=0;
        for(int y=-extent+3;y<extent-3;y+=7)
            for(int x=-extent+3;x<extent-3;x+=7) {
                if(world.GetBaseTerrain(x,y)!=Terrain::Water) continue;
                const Terrain ground=world.GetTerrain(x,y);
                assert(ground==Terrain::Water || ground==Terrain::Bridge);
                ++water;
                if(ground==Terrain::Bridge) ++bridges;
            }
        const int samples=((extent*2-6+6)/7)*((extent*2-6+6)/7);
        assert(water>samples/40 && bridges>0);
        int streetFacingParcels=0;
        for(const auto& city:world.m_Cities)
            for(int x=city.x-22;x<=city.x+22;x+=2)
                for(int y=city.y-22;y<=city.y+22;y+=2) {
                    int facingX=0,facingY=0,distance=0;
                    if(!world.FindBuildingFrontage(x,y,&facingX,&facingY,
                        &distance)) continue;
                    assert(distance>=2 && distance<=4);
                    assert(std::abs(facingX)+std::abs(facingY)==1);
                    assert(world.GetTerrain(x+facingX*distance,
                        y+facingY*distance)==Terrain::Road);
                    for(int ox=-1;ox<=1;++ox)
                        for(int oy=-1;oy<=1;++oy) {
                            const Terrain parcel=world.GetTerrain(x+ox,y+oy);
                            assert(parcel!=Terrain::Water &&
                                   parcel!=Terrain::Bridge &&
                                   parcel!=Terrain::Road);
                        }
                    ++streetFacingParcels;
                }
        assert(streetFacingParcels>40);
        assert(world.m_Buildings.size()>40);
        std::vector<unsigned char> parcelOwner(side*side,0);
        std::array<int,4> zoneCount={{0,0,0,0}};
        int industrialCount=0;
        for(size_t parcelIndex=0;parcelIndex<world.m_Buildings.size();++parcelIndex) {
            const auto& parcel=world.m_Buildings[parcelIndex];
            assert(parcel.number>10000 && parcel.district>=0 && parcel.district<29);
            assert(addresses.insert(world.BuildingAddress(parcel)).second);
            assert(seen[index(parcel.x+parcel.facingX*parcel.roadDistance,
                parcel.y+parcel.facingY*parcel.roadDistance)]);
            const auto& body=ModularBuildings::DefinitionAt(parcel.model);
            const auto half=WorldContent::BuildingFootprintHalfExtents(
                {body.bodyWidth,body.bodyDepth,body.bodyHeight},parcel.facingX,parcel.facingY);
            const int model=parcel.model;
            const bool industrial=ModularBuildings::SourceModel(model)>=ModularBuildings::LivingCount;
            const auto range=WorldContent::OrdinaryFrontageRange(parcel.model,world.m_Layout>=WorldContent::LayoutVersion::WalkableDistricts);
            const int entrance=WorldContent::OrdinaryAccessStep(parcel.model);
            assert(parcel.zone==world.UrbanZoneAt(parcel.x,parcel.y,world.MonitoringCityForDistrict(parcel.district)));
            assert(world.CanWalk(float(parcel.x+parcel.facingX*entrance),
                float(parcel.y+parcel.facingY*entrance)));
            assert(world.BuildingAt(parcel.x,parcel.y)==int(parcelIndex));
            assert(parcel.zone>=0 && parcel.zone<4);
            assert(parcel.damage>=0 && parcel.damage<=2);
            ++zoneCount[parcel.zone];
            assert(allTypes.count(parcel.appearance));
            if(industrial) {
                assert(parcel.zone==2);
                ++industrialCount;
            }
            assert(world.m_UrbanZones[index(parcel.x,parcel.y)]==
                parcel.zone);
            assert(parcel.roadDistance>=range.first && parcel.roadDistance<=range.second);
            assert(std::abs(parcel.facingX)+std::abs(parcel.facingY)==1);
            if(industrial) {
                const auto& ground=ModularBuildings::GroundRectangles(model);
                assert(!ground.empty());
                for(const auto& box:ground) {
                    const float mx=(box.minimum.x+box.maximum.x)*.5f,my=(box.minimum.y+box.maximum.y)*.5f;
                    for(const auto& local:std::array<ModularBuildings::Point,5>{{
                        {mx,my,0},{box.minimum.x+.15f,my,0},{box.maximum.x-.15f,my,0},
                        {mx,box.minimum.y+.15f,0},{mx,box.maximum.y-.15f,0}}}) {
                        const auto offset=ModularBuildings::Rotate(local,parcel.facingX,parcel.facingY);
                        const float px=parcel.x+WorldContent::MetresToTiles(offset.x);
                        const float py=parcel.y+WorldContent::MetresToTiles(offset.y);
                        assert(WorldContent::OrdinaryBuildingContainsPoint(parcel.model,
                            parcel.facingX,parcel.facingY,offset.x,offset.y));
                        assert(world.BuildingBlocksPoint(px,py,0.f));
                        assert(!world.CanWalk(px,py));
                    }
                }
            } else {
                assert(!world.CanWalk(float(parcel.x),float(parcel.y)));
                assert(world.BuildingBlocksPoint(parcel.x+WorldContent::MetresToTiles(half.x-.15f),
                    float(parcel.y),0.f));
            }
            assert(!world.BuildingBlocksPoint(parcel.x+WorldContent::MetresToTiles(half.x+.4f),
                float(parcel.y),.3f));
            const auto bounds=WorldContent::OrdinaryBuildingReservation(parcel.model,parcel.facingX,parcel.facingY);
            const float tiles=WorldContent::kTileMetres;
            const int x0=int(std::floor(bounds.minimum.x/tiles+.5f)),x1=int(std::ceil(bounds.maximum.x/tiles-.5f));
            const int y0=int(std::floor(bounds.minimum.y/tiles+.5f)),y1=int(std::ceil(bounds.maximum.y/tiles-.5f));
            for(int oy=y0;oy<=y1;++oy) for(int ox=x0;ox<=x1;++ox) {
                const int cell=index(parcel.x+ox,parcel.y+oy);
                assert(!parcelOwner[cell]);
                parcelOwner[cell]=1;
                assert(!world.m_FacilityFootprints[cell] && !world.m_FacilityAccess[cell]);
                assert(world.GetTerrain(parcel.x+ox,parcel.y+oy)!=Terrain::Water);
                const bool ground=WorldContent::OrdinaryBuildingContainsPoint(parcel.model,
                    parcel.facingX,parcel.facingY,ox*tiles,oy*tiles,tiles*.5f);
                assert(bool(world.m_BuildingFootprints[cell])==ground);
            }
            for(int step=entrance;step<parcel.roadDistance;++step) {
                const int px=parcel.x+parcel.facingX*step;
                const int py=parcel.y+parcel.facingY*step;
                assert(world.m_BuildingAccess[index(px,py)]);
                assert(world.CanWalk(float(px),float(py)));
            }
            assert(world.GetTerrain(parcel.x+parcel.facingX*parcel.roadDistance,
                parcel.y+parcel.facingY*parcel.roadDistance)==Terrain::Road);
        }
        assert(zoneCount[0]>0 && zoneCount[1]>0 &&
               zoneCount[2]>0 && zoneCount[3]>0);
        assert(industrialCount>0);
        CheckBuildingSeparation(world);
        const int sidewalkCount=int(std::count(world.m_SidewalkTiles.begin(),
            world.m_SidewalkTiles.end(),1));
        const int crossingCount=int(std::count(world.m_CrosswalkTiles.begin(),
            world.m_CrosswalkTiles.end(),1));
        assert(sidewalkCount>100 && crossingCount>0);
        for(const auto& city:world.m_Cities)
            for(int y=city.y-30;y<=city.y+30;++y)
                for(int x=city.x-30;x<=city.x+30;++x)
                {
                    const int cell=index(x,y);
                    if(world.m_SidewalkTiles[cell]) {
                        assert(!world.m_BuildingFootprints[cell]);
                        assert(!world.m_FacilityFootprints[cell]);
                        assert(world.GetTerrain(x,y)!=Terrain::Water);
                        assert(world.CanWalk(float(x),float(y)));
                    }
                    if(world.m_CrosswalkTiles[cell]) {
                        assert(world.GetTerrain(x,y)==Terrain::Road);
                        assert(world.m_ProtectedRoads[cell] && world.m_RoadClasses[cell]>0);
                    }
                }
        // Paint must agree with the actual asphalt, not only road-stamp metadata.
        assert(!world.m_RoadPaintSegments.empty());
        int paintedCrossings=0,paintedDeckStations=0,paintedApproaches=0;
        for(const auto& paint:world.m_RoadPaintSegments) {
            if(paint.halfWidth<1.f || paint.halfWidth>5.5f) {
                std::cerr<<"Unexpected road section for seed "<<seed<<" at "<<paint.x<<','<<paint.y
                    <<" halfWidth="<<paint.halfWidth<<" alongX="<<paint.alongX
                    <<" junction="<<paint.nearJunction<<" crossing="<<paint.crossingDirection
                    <<" bridge="<<paint.bridgeDeck<<" approach="<<paint.bridgeApproach<<std::endl;
            }
            assert(paint.halfWidth>=1.f && paint.halfWidth<=5.5f);
            if(paint.bridgeDeck || paint.bridgeApproach) {
                const int axis=paint.alongX?0:1,cross=1-axis;
                const float station=paint.alongX?paint.x:paint.y;
                const float center=paint.alongX?paint.y:paint.x;
                const float low=center-paint.halfWidth,high=center+paint.halfWidth;
                const auto matches=[&](const PrototypeWorld::BridgeSpan& span) {
                    const auto& corner=span.corners;
                    if(!span.vehicle || (corner[0]==corner[2])!=paint.alongX ||
                       std::abs(corner[axis]-corner[4+axis]-1.f)>=.002f ||
                       std::abs(corner[2+cross]-low)>=.002f || std::abs(corner[4+cross]-low)>=.002f ||
                       std::abs(corner[cross]-high)>=.002f || std::abs(corner[6+cross]-high)>=.002f)
                        return false;
                    const int deckStation=int(std::lround((corner[axis]+corner[4+axis])*.5f));
                    if(paint.bridgeDeck) return std::abs(deckStation-station)<.002f;
                    if(deckStation==int(station)) return false;
                    const int step=deckStation>station?1:-1;
                    const int lateral=int(std::floor(center+.5f));
                    for(int at=int(station);at!=deckStation;at+=step) {
                        const int x=paint.alongX?at:lateral,y=paint.alongX?lateral:at;
                        const int cell=index(x,y);
                        if(world.GetTerrain(x,y)!=Terrain::Road || !world.m_RoadClasses[cell] ||
                           world.m_JunctionTiles[cell] || world.m_CrosswalkTiles[cell]) return false;
                    }
                    return true;
                };
                assert(std::any_of(world.m_BridgeSpans.begin(),world.m_BridgeSpans.end(),matches));
                assert(!paint.crossingDirection);
                if(paint.bridgeDeck) {
                    assert(!paint.bridgeApproach);
                    ++paintedDeckStations;
                    continue;
                }
                assert(world.GetTerrain(int(std::floor(paint.x+.5f)),int(std::floor(paint.y+.5f)))==Terrain::Road);
                ++paintedApproaches;
            }
            auto material=[&](float a,float b) {
                const float wx=paint.x+(paint.alongX?a:b);
                const float wy=paint.y+(paint.alongX?b:a);
                const int x=int(std::floor(wx+0.5f)),y=int(std::floor(wy+0.5f));
                const auto ground=world.GetTerrain(x,y);
                // Bridge decks with a vehicle class are the same carriageway;
                // rail-only gravel is not part of the painted road envelope.
                const int cell=index(x,y);
                return (ground==Terrain::Road || ground==Terrain::Bridge) && world.m_RoadClasses[cell]>0 &&
                    !world.m_BridgeApproachPaving[cell]?Terrain::Road:Terrain::Rubble;
            };
            assert(material(0,0)==Terrain::Road);
            for(int sign : {-1,1}) {
                assert(material(0,sign*(paint.halfWidth-0.05f))==Terrain::Road);
                assert(material(0,sign*(paint.halfWidth+0.05f))!=Terrain::Road);
            }
            const int paintCell=index(int(floorf(paint.x+.5f)),int(floorf(paint.y+.5f)));
            if(world.m_JunctionTiles[paintCell]) assert(paint.nearJunction && !paint.crossingDirection);
            if(paint.crossingDirection) {
                assert(!world.m_JunctionTiles[paintCell]);
                ++paintedCrossings;
                for(int a : {-1,1}) for(int b : {-1,1})
                    assert(material(a*0.5f,b*(paint.halfWidth-0.30f))==Terrain::Road);
            }
        }
        assert(paintedDeckStations>0);
        // Streets must reach across developable land inside each district.
        // Administrative margins can contain naturally undeveloped terrain.
        struct Extents {
            int minX,maxX,minY,maxY;
            void Include(int x,int y) {
                minX=(std::min)(minX,x);maxX=(std::max)(maxX,x);
                minY=(std::min)(minY,y);maxY=(std::max)(maxY,y);
            }
            int Width() const { return maxX-minX; }
            int Height() const { return maxY-minY; }
        };
        for(int city=0;city<10;++city) for(int local=0;local<world.m_Cities[city].districtCount;++local) {
            const auto b=WorldContent::DistrictBounds(city,local);
            Extents roads{extent,-extent,extent,-extent},developable{extent,-extent,extent,-extent};
            for(int y=int(b.minY)+2;y<int(b.maxY)-1;++y)
                for(int x=int(b.minX)+2;x<int(b.maxX)-1;++x) {
                    if(WorldContent::DistrictLocalAt(city,float(x),float(y))!=local) continue;
                    if(WorldContent::UrbanFootprintClearance(city,float(x),float(y))>=0.f &&
                       !WorldContent::WithinCoastalSetback(float(x),float(y))) developable.Include(x,y);
                    if(world.m_RoadClasses[index(x,y)]) roads.Include(x,y);
                }
            assert(developable.Width()>0 && developable.Height()>0);
            if(roads.Width()<=developable.Width()*.75f || roads.Height()<=developable.Height()*.75f)
                std::cerr<<"District "<<city<<'/'<<local<<" road extent "<<roads.Width()<<'x'<<roads.Height()
                         <<" within "<<developable.Width()<<'x'<<developable.Height()<<" developable tiles\n";
            assert(roads.Width()>developable.Width()*.75f);
            assert(roads.Height()>developable.Height()*.75f);
        }
        assert(paintedCrossings==crossingCount);
        std::cout<<"Aligned road paint: "<<world.m_RoadPaintSegments.size()
            <<" sections, "<<paintedCrossings<<" crossings, "<<paintedDeckStations<<" bridge stations, "
            <<paintedApproaches<<" bridge approaches"<<std::endl;
        assert(!world.m_BridgeSpans.empty());
        assert(std::count(world.m_BridgeRunTiles.begin(),
            world.m_BridgeRunTiles.end(),1)>50);
        int approaches=0;
        for(const auto& span:world.m_BridgeSpans) {
            for(float coordinate:span.corners) assert(std::isfinite(coordinate));
            if(span.approach) ++approaches;
            const float widthA=std::hypot(span.corners[6]-span.corners[4],
                span.corners[7]-span.corners[5]);
            const float widthB=std::hypot(span.corners[0]-span.corners[2],
                span.corners[1]-span.corners[3]);
            assert(widthA>0.25f && widthB>0.25f);
        }
        assert(approaches>0);
        assert(world.m_BlockGround.size()==world.m_Terrain.size() && world.m_StreetPropTiles.empty());
        for(size_t cell=0;cell<world.m_BlockGround.size();++cell)
            if(world.m_BlockGround[cell] || world.m_AlleyLinks[cell]) assert(!world.HasPlacedStreetProp(cell));
        for(int y=-extent+3;y<extent-3;y+=3)
            for(int x=-extent+3;x<extent-3;x+=3) {
                const int cell=index(x,y);
                if(!world.HasPlacedStreetProp(cell)) continue;
                PrototypeWorld::StreetPropSpec prop;
                assert(world.StreetPropAt(x,y,&prop));
                assert(!world.m_SidewalkTiles[cell]);
                assert(!world.m_BuildingAccess[cell] && !world.m_FacilityAccess[cell]);
                assert(!world.CanWalk(float(x),float(y)));
                assert(prop.lengthRadius>0.f && prop.widthRadius>0.f);
            }
        for(float x:{-400.25f,0.25f,400.25f}) {
            const float center=world.RiverCenterSmooth(x);
            const float half=world.RiverHalfWidthSmooth(x);
            assert(world.IsRiverWater(x,center));
            assert(!world.IsRiverWater(x,center+half+0.01f));
            assert(!world.IsRiverWater(x,center-half-0.01f));
        }
        for(size_t cell=0;cell<world.m_ProtectedRoads.size();++cell)
            if(world.m_ProtectedRoads[cell]) assert((world.m_Terrain[cell]==Terrain::Road || world.m_Terrain[cell]==Terrain::Bridge));
        std::array<int,ModularBuildings::Count> facilityModels={},ordinaryModels={};
        for(const auto& site:world.m_Facilities) {
            const int model=ModularBuildings::ForFacility(site.type);
            if(model>=0)++facilityModels[model];
        }
        for(const auto& parcel:world.m_Buildings) {
            const int model=parcel.model;
            if(model>=0)++ordinaryModels[ModularBuildings::SourceModel(model)];
        }
        std::cout<<"MODEL_COUNTS seed "<<seed<<" (facility,ordinary):";
        for(int model=0;model<ModularBuildings::Count;++model)
            std::cout<<" "<<ModularBuildings::DefinitionAt(model).slug<<"="<<facilityModels[model]<<","<<ordinaryModels[model];
        std::cout<<"\n";
        std::cout<<"PASS seed "<<seed<<": 10 cities, 29 districts, "
                 <<world.m_Facilities.size()<<" accessible sites, "
                 <<allTypes.size()<<" unique 3D building types\n";
    }
};
int main(int argc,char** argv) {
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    if(argc>1) {
        WorldTerrainTests::Run(static_cast<uint32_t>(std::stoul(argv[1])));
        return 0;
    }
    for(uint32_t seed:{1u,42u,20260915u,4294967295u,2779643124u,3224230917u})
        WorldTerrainTests::Run(seed);
}
