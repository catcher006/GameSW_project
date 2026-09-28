#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <crtdbg.h>
#include <iostream>
#include <queue>
#include <set>
#include <string>
#include <vector>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/FacilityCatalog.h"
#include "../SimpleGame/FacilityBalance.h"

struct WorldTerrainTests {
    static void Run(uint32_t seed) {
        PrototypeWorld world(nullptr,1280,720,seed);
        using Terrain=PrototypeWorld::Terrain;
        assert(world.m_Cities.size()==10);
        assert(world.m_Cities[0].districtCount==5);
        int districts=0;
        for(int city=0;city<10;++city) {
            const auto& c=world.m_Cities[city];
            districts+=c.districtCount;
            assert(c.firstDistrict>=0 && c.firstDistrict+c.districtCount<=29);
            assert(std::abs(c.x)+c.radius<world.kWorldExtent);
            assert(std::abs(c.y)+c.radius<world.kWorldExtent);
            assert(world.GetTerrain(c.x,c.y)==Terrain::Road || world.GetTerrain(c.x,c.y)==Terrain::Bridge);
        }
        assert(districts==29);
        const auto& capital=world.m_Cities[world.m_StartCity];
        // Camera movement translates every ground anchor by the same amount.
        const float cameraX=world.m_CameraX,cameraY=world.m_CameraY;
        for(float offset : {-18.f,0.f,18.f}) {
            float ax,ay,bx,by;
            world.WorldToScreen(cameraX+offset,cameraY+offset,&ax,&ay);
            world.m_CameraX=cameraX+0.375f;world.m_CameraY=cameraY-0.125f;
            world.WorldToScreen(cameraX+offset,cameraY+offset,&bx,&by);
            assert(std::abs((bx-ax)+16.f)<0.001f);
            assert(std::abs((by-ay)+4.f)<0.001f);
            assert(world.PerspectiveScale(cameraX+offset,cameraY+offset)==1.f);
            world.m_CameraX=cameraX;world.m_CameraY=cameraY;
        }
        assert(world.RiverHalfWidthAt(0)>3.5f && world.RiverHalfWidthAt(0)<6.5f);
        assert(world.m_PlayerX==world.m_StartX && world.m_PlayerY==world.m_StartY);
        assert(world.m_StartX==world.m_Cities[world.m_StartCity].x);
        assert(world.m_StartY==world.m_Cities[world.m_StartCity].y);
        assert(!world.IsBossInRange(3.2f));
        const auto home=std::find_if(world.m_Facilities.begin(),world.m_Facilities.end(),
            [&](const PrototypeWorld::Facility& s) {
                return s.district==world.m_Cities[world.m_StartCity].firstDistrict &&
                    s.type==20 && std::abs(s.x-world.m_StartX)<=40 &&
                    std::abs(s.y-world.m_StartY)<=40;
            });
        assert(home!=world.m_Facilities.end());

        const int side=world.kWorldSide,extent=world.kWorldExtent;
        auto index=[&](int x,int y) { return (y+extent)*side+x+extent; };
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
        assert(WorldContent::kFacilityArtRules[38].lengthMeters>
               WorldContent::kFacilityArtRules[72].lengthMeters);
        std::set<std::string> addresses;
        std::array<std::set<int>,10> cityTypes;
        std::set<int> districtIds;
        std::set<int> allTypes;
        std::vector<int> siteCounts(WorldContent::kSiteTypeCount,0);
        for(const auto& site:world.m_Facilities) {
            assert(site.district>=0 && site.district<29);
            const auto& placement=WorldContent::kSiteBalance[site.type];
            if(placement.affinity==WorldContent::CoastalSite)
                assert(world.GetBaseTerrain(site.x-65,site.y)==Terrain::Water ||
                       world.GetBaseTerrain(site.x,site.y+75)==Terrain::Water);
            if(placement.affinity==WorldContent::RiverSite)
                assert(std::abs(float(site.y)-world.RiverCenterAt(site.x))<
                       world.RiverHalfWidthAt(site.x)+75.f);
            const int cell=index(site.x,site.y);
            assert(world.m_FacilityCenters[cell]>=0);
            for(int oy=-WorldContent::FacilityParcelRadius(site.type);oy<=WorldContent::FacilityParcelRadius(site.type);++oy) for(int ox=-WorldContent::FacilityParcelRadius(site.type);ox<=WorldContent::FacilityParcelRadius(site.type);++ox) {
                assert(!world.m_ProtectedRoads[index(site.x+ox,site.y+oy)]);
                const Terrain natural=world.GetBaseTerrain(site.x+ox,site.y+oy);
                assert(natural!=Terrain::Water && natural!=Terrain::Mountain);
                if(site.x+ox>-900 && site.x+ox<850)
                    assert(std::abs(float(site.y+oy)-world.RiverCenterAt(site.x+ox))>=
                           world.RiverHalfWidthAt(site.x+ox)+3.f);
            }
            assert(!world.CanWalk(float(site.x),float(site.y)));
            assert(world.CanWalk(float(site.x),float(site.y-WorldContent::FacilityParcelRadius(site.type)-1)));
            if(!seen[index(site.x,site.y-WorldContent::FacilityParcelRadius(site.type)-1)])
                std::cerr<<"Disconnected entrance seed "<<seed<<" at "<<site.x<<","<<site.y
                         <<" district "<<site.district<<" type "<<site.type<<"\n";
            assert(seen[index(site.x,site.y-WorldContent::FacilityParcelRadius(site.type)-1)]);
            assert(addresses.insert(world.FacilityAddress(site)).second);
            districtIds.insert(site.district);
            allTypes.insert(site.type);
            ++siteCounts[site.type];
            for(int city=0;city<10;++city) {
                const auto& c=world.m_Cities[city];
                if(site.district>=c.firstDistrict &&
                   site.district<c.firstDistrict+c.districtCount)
                    cityTypes[city].insert(site.type);
            }
        }
        assert(districtIds.size()==29);
        assert(allTypes.size()>=70);
        assert(siteCounts[37]+siteCounts[93]+siteCounts[94]+siteCounts[95]+
               siteCounts[96]+siteCounts[97]+siteCounts[103]+
               siteCounts[131]+siteCounts[132]>=1);
        for(size_t type=0;type<WorldContent::kSiteTypeCount;++type) {
            const int cap=WorldContent::kSiteBalance[type].maxWorld;
            if(cap>0) assert(siteCounts[type]<=cap);
        }
        const int required[]={0,12,13,15,19,21,64,72,73};
        for(int city=0;city<10;++city)
            for(int type:required) {
                if(!cityTypes[city].count(type))
                    std::cerr<<"Missing type "<<type<<" in city "<<city<<" seed "<<seed<<"\n";
                assert(cityTypes[city].count(type));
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
        assert(water>1000 && bridges>0);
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
        int directionalCount=0,industrialVariants=0;
        for(size_t parcelIndex=0;parcelIndex<world.m_Buildings.size();++parcelIndex) {
            const auto& parcel=world.m_Buildings[parcelIndex];
            assert(parcel.number>10000 && parcel.district>=0 && parcel.district<29);
            assert(addresses.insert(world.BuildingAddress(parcel)).second);
            assert(seen[index(parcel.x+parcel.facingX*parcel.roadDistance,
                parcel.y+parcel.facingY*parcel.roadDistance)]);
            assert(world.CanWalk(float(parcel.x+parcel.facingX),float(parcel.y+parcel.facingY)));
            assert(world.BuildingAt(parcel.x,parcel.y)==int(parcelIndex));
            assert(parcel.zone>=0 && parcel.zone<4);
            assert(parcel.damage>=0 && parcel.damage<=2);
            ++zoneCount[parcel.zone];
            assert(parcel.appearance>=0 && parcel.appearance<=12);
            if(parcel.appearance==7 || parcel.appearance==8)
                ++directionalCount;
            if(parcel.appearance>=9) {
                assert(parcel.zone==2);
                ++industrialVariants;
            }
            assert(world.m_UrbanZones[index(parcel.x,parcel.y)]==
                parcel.zone);
            assert(parcel.roadDistance>=2 && parcel.roadDistance<=4);
            assert(std::abs(parcel.facingX)+std::abs(parcel.facingY)==1);
            assert(!world.CanWalk(float(parcel.x),float(parcel.y)));
            for(int oy=-1;oy<=1;++oy)
                for(int ox=-1;ox<=1;++ox) {
                    const int cell=index(parcel.x+ox,parcel.y+oy);
                    assert(!parcelOwner[cell]);
                    parcelOwner[cell]=1;
                    assert(!world.m_FacilityFootprints[cell]);
                    assert(world.GetTerrain(parcel.x+ox,parcel.y+oy)!=Terrain::Water);
                    if(ox==parcel.facingX && oy==parcel.facingY)
                        assert(world.m_BuildingAccess[cell]);
                    else assert(world.m_BuildingFootprints[cell]);
                }
            for(int step=1;step<parcel.roadDistance;++step) {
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
        assert(directionalCount>20 && industrialVariants>0);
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
        int paintedCrossings=0;
        for(const auto& paint:world.m_RoadPaintSegments) {
            assert(paint.halfWidth>=1.5f && paint.halfWidth<=5.5f);
            auto material=[&](float a,float b) {
                const float wx=paint.x+(paint.alongX?a:b);
                const float wy=paint.y+(paint.alongX?b:a);
                const int x=int(std::floor(wx+0.5f)),y=int(std::floor(wy+0.5f));
                const auto ground=world.GetTerrain(x,y);
                // Bridge decks with a vehicle class are the same carriageway;
                // rail-only gravel is not part of the painted road envelope.
                return (ground==Terrain::Road || ground==Terrain::Bridge) && world.m_RoadClasses[index(x,y)]>0?Terrain::Road:Terrain::Rubble;
            };
            assert(material(0,0)==Terrain::Road);
            for(int sign : {-1,1}) {
                if(paint.junctionGuide) continue;
                assert(material(0,sign*(paint.halfWidth-0.05f))==Terrain::Road);
                assert(material(0,sign*(paint.halfWidth+0.05f))!=Terrain::Road);
            }
            if(paint.crossingDirection) {
                ++paintedCrossings;
                for(int a : {-1,1}) for(int b : {-1,1})
                    assert(material(a*0.5f,b*(paint.halfWidth-0.30f))==Terrain::Road);
            }
        }
        for(const auto& city:world.m_Cities) {
            bool centrePaint=false;
            for(const auto& paint:world.m_RoadPaintSegments)
                if(std::abs(paint.x-city.x)<=3.f && std::abs(paint.y-city.y)<=3.f) {centrePaint=true;break;}
            if(!centrePaint) std::cerr<<"Missing city-centre paint "<<city.x<<","<<city.y<<" seed "<<seed<<std::endl;
            assert(centrePaint);
        }
        assert(paintedCrossings==crossingCount);
        std::cout<<"Aligned road paint: "<<world.m_RoadPaintSegments.size()
            <<" sections, "<<paintedCrossings<<" crossings"<<std::endl;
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
        int streetObstacles=0;
        for(int y=-extent+3;y<extent-3;y+=3)
            for(int x=-extent+3;x<extent-3;x+=3) {
                const int cell=index(x,y);
                if(!world.m_StreetPropTiles[cell]) continue;
                PrototypeWorld::StreetPropSpec prop;
                assert(world.StreetPropAt(x,y,&prop));
                assert(!world.m_SidewalkTiles[cell]);
                assert(!world.m_BuildingAccess[cell]);
                assert(!world.CanWalk(float(x),float(y)));
                assert(prop.lengthRadius>0.f && prop.widthRadius>0.f);
                ++streetObstacles;
            }
        assert(streetObstacles>20);
        for(float x:{-400.25f,0.25f,400.25f}) {
            const float center=world.RiverCenterSmooth(x);
            const float half=world.RiverHalfWidthSmooth(x);
            assert(world.IsRiverWater(x,center));
            assert(!world.IsRiverWater(x,center+half+0.01f));
            assert(!world.IsRiverWater(x,center-half-0.01f));
        }
        for(size_t cell=0;cell<world.m_ProtectedRoads.size();++cell)
            if(world.m_ProtectedRoads[cell]) assert((world.m_Terrain[cell]==Terrain::Road || world.m_Terrain[cell]==Terrain::Bridge));
        std::cout<<"PASS seed "<<seed<<": 10 cities, 29 districts, "
                 <<world.m_Facilities.size()<<" accessible sites, "
                 <<allTypes.size()<<" facility types, "
                 <<siteCounts[0]+siteCounts[12]+siteCounts[13]+siteCounts[15]+
                   siteCounts[19]+siteCounts[21]+siteCounts[64]+
                   siteCounts[72]+siteCounts[73]
                 <<" survival sites, "
                 <<siteCounts[37]+siteCounts[93]+siteCounts[94]+siteCounts[95]+
                   siteCounts[96]+siteCounts[97]+siteCounts[103]+
                   siteCounts[131]+siteCounts[132]
                 <<" coastal sites\n";
    }
};
int main() {
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    for(uint32_t seed:{1u,42u,20260915u,4294967295u,2779643124u})
        WorldTerrainTests::Run(seed);
}
