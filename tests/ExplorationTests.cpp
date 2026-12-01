#include <crtdbg.h>
#include <Windows.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include <set>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <fstream>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/BuildingInterior.h"
#include "../SimpleGame/FacilityCatalog.h"

using WorldContent::FacilityType;
using WorldContent::TypeId;

struct WorldExplorationTests
{
    static void StandAtFacility(PrototypeWorld& world,int facility)
    {
        const auto& site=world.m_Facilities[facility];
        const auto approach=WorldContent::FacilityAccessOffset(site.type);
        world.m_PlayerX=float(site.x+approach.x);
        world.m_PlayerY=float(site.y+approach.y);
        assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
        assert(world.FindNearbyFacility()==facility);
    }
    static std::wstring Text(const PrototypeWorld& w)
    {
        if(w.IsInspectionPanel()) {
            assert(w.m_DialoguePages.size()==1);
            const auto& text=w.GetDialogueText();
            HDC dc=CreateCompatibleDC(nullptr);
            size_t start=0;
            for(int i=0;i<7;++i) {
                const size_t end=text.find(L'\n',start);
                auto value=text.substr(start,end==std::wstring::npos?end:end-start);
                const size_t label=value.find(L"] ");
                assert(label!=std::wstring::npos);
                value=value.substr(label+2);
                HFONT font=CreateFontW(i==0?22:18,0,0,0,i==0?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
                HGDIOBJ old=SelectObject(dc,font);
                const int widths[]={470,330,470,330,224,224,1064};
                const int width=widths[i];
                const int height=i==0?52:44;
                RECT rect={0,0,width,height};
                DrawTextW(dc,value.c_str(),-1,&rect,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
                assert(rect.right<=width && rect.bottom<=height);
                SelectObject(dc,old); DeleteObject(font);
                if(end==std::wstring::npos) {assert(i==6);break;}
                start=end+1;
            }
            DeleteDC(dc);
            return text;
        }
        std::wstring result;
                HDC dc=CreateCompatibleDC(nullptr);
        HFONT font=CreateFontW(21,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
        HGDIOBJ old=SelectObject(dc,font);
        for(const auto& page:w.m_DialoguePages)
        {
            result+=page;
            std::wstring shown=page+(w.m_DialoguePages.size()>1?L"[1/2] Space: 다음 자막":L"");
            RECT rect={0,0,1068,132};
            DrawTextW(dc,shown.c_str(),-1,&rect,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
            assert(rect.bottom<=132 && rect.right<=1068);
        }
        SelectObject(dc,old); DeleteObject(font); DeleteDC(dc);
        return result;
    }
    static ModularBuildings::Point DoorLocalPosition(const PrototypeWorld& world,
        const PrototypeWorld::InteriorTarget& entrance)
    {
        return ModularBuildings::InverseRotate({WorldContent::TilesToMetres(world.m_PlayerX-entrance.x),
            WorldContent::TilesToMetres(world.m_PlayerY-entrance.y),world.m_PlayerElevation},
            entrance.facingX,entrance.facingY);
    }
    static std::array<float,2> DoorWorldPosition(const PrototypeWorld::InteriorTarget& entrance,
        float localX,float localY)
    {
        const auto offset=ModularBuildings::Rotate({localX,localY,0.f},entrance.facingX,entrance.facingY);
        return {{entrance.x+WorldContent::MetresToTiles(offset.x),entrance.y+WorldContent::MetresToTiles(offset.y)}};
    }
    static float MoveLocal(PrototypeWorld& world, const PrototypeWorld::InteriorTarget& entrance,
        int localX, int localY, float metres)
    {
        const auto direction=ModularBuildings::Rotate({float(localX),float(localY),0},entrance.facingX,entrance.facingY);
        const int horizontal=direction.x-direction.y>0?1:0;
        const int vertical=direction.x+direction.y>0?2:3;
        const float time=metres/WorldContent::TilesToMetres(PlayerMotion::WalkSpeed);
        const int steps=(std::max)(1,int(std::ceil(time/.1f)));
        world.SetMoveKey(horizontal,true);
        world.SetMoveKey(vertical,true);
        float heightChange=0.f;
        for(int i=0;i<steps;++i) {
            const float before=world.m_PlayerElevation;
            world.Update(time/steps);
            heightChange=(std::max)(heightChange,std::abs(world.m_PlayerElevation-before));
        }
        world.SetMoveKey(horizontal,false);
        world.SetMoveKey(vertical,false);
        return heightChange;
    }
    static void ToggleDoor(PrototypeWorld& world, const PrototypeWorld::InteriorTarget& entrance, bool open)
    {
        assert(!world.GetInteractionPrompt().empty());
        const auto before=world.GetFrameProfilePositions();
        const float height=world.m_PlayerElevation;
        const float progress=world.DoorProgress(entrance.facility,entrance.index);
        world.Interact();
        assert(world.IsInteriorDoorOpen(entrance.facility,entrance.index)==open);
        assert(world.GetFrameProfilePositions()==before && world.m_PlayerElevation==height);
        assert(world.DoorProgress(entrance.facility,entrance.index)==progress);
        world.AdvanceDoors(.05f);
        const float moving=world.DoorProgress(entrance.facility,entrance.index);
        assert(moving>0.f && moving<1.f);
        for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
        assert(world.DoorProgress(entrance.facility,entrance.index)==(open?1.f:0.f));
    }
    static void CheckOccupiedDoor(PrototypeWorld& world,const PrototypeWorld::InteriorTarget& entrance)
    {
        const auto before=world.GetFrameProfilePositions();
        world.Interact();
        for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
        assert(world.GetFrameProfilePositions()==before);
        assert(world.DoorProgress(entrance.facility,entrance.index)>.99f);
        if(!world.IsInteriorDoorOpen(entrance.facility,entrance.index)) world.Interact();
    }
    static void CheckInterior(PrototypeWorld& world, const PrototypeWorld::InteriorTarget& entrance)
    {
        const auto door=ModularBuildings::MainEntry(entrance.model).position;
        assert(!world.IsInteriorDoorOpen(entrance.facility,entrance.index));
        MoveLocal(world,entrance,0,1,1.7f);
        assert(world.m_Interior.model<0 && DoorLocalPosition(world,entrance).y<door.y);
        ToggleDoor(world,entrance,true);

        if(!entrance.facility) {
            bool checkedOther=false;
            for(size_t i=0;i<world.m_Buildings.size();++i) {
                const auto& other=world.m_Buildings[i];
                if(int(i)!=entrance.index && ModularBuildings::ForOrdinary(other.appearance,other.architectureSeed)==entrance.model) {
                    assert(!world.IsInteriorDoorOpen(false,int(i)));
                    checkedOther=true;
                    break;
                }
            }
            assert(checkedOther);
        }

        const float insideY=entrance.facility?door.y+1.3f:-2.02f;
        MoveLocal(world,entrance,0,1,door.y+.10f-DoorLocalPosition(world,entrance).y);
        assert(std::abs(DoorLocalPosition(world,entrance).y-door.y)<.18f);
        CheckOccupiedDoor(world,entrance);
        const std::string interiorId="interior-"+std::to_string(world.GetWorldSeed())+
            (entrance.facility?"-facility-":"-building-")+std::to_string(entrance.x)+"-"+std::to_string(entrance.y);
        const std::string snapshotIdentity="\"interiorId\":\""+interiorId+"\",\"floor\":";
        MoveLocal(world,entrance,0,1,insideY-DoorLocalPosition(world,entrance).y);
        assert(world.m_Interior.model==entrance.model && world.m_Interior.index==entrance.index &&
            world.m_Interior.facility==entrance.facility && world.m_PlayerFloor==0);
        assert(std::abs(DoorLocalPosition(world,entrance).y-insideY)<.07f);

        if(!entrance.facility) {
            // This rotated residence has a recessed exterior corner beside the entry.
            // Both actors are indoors on the ground floor; the sight line crosses its wall.
            auto& speaker=world.m_Residents.front();
            const auto savedSpeaker=speaker;
            const auto savedPlayer=DoorLocalPosition(world,entrance);
            auto placeSpeaker=[&](float x,float y) {
                auto point=DoorWorldPosition(entrance,x,y);
                speaker.worldX=point[0]; speaker.worldY=point[1];
                world.m_SceneGraph.FindActor(world.m_ResidentActors.front())->SetPosition(point[0],point[1]);
                world.m_SceneGraph.Cull(world.m_PlayerX,world.m_PlayerY,16,1);
            };
            speaker.interior=entrance;
            speaker.floor=world.m_PlayerFloor;
            speaker.elevation=world.m_PlayerElevation;
            placeSpeaker(savedPlayer.x+.4f,savedPlayer.y);
            const int beforeTalk=world.m_NpcConversationCount;
            world.Interact();
            assert(world.m_NpcConversationCount==beforeTalk+1 && !speaker.knownNews.empty());
            ++speaker.floor;
            world.Interact();
            assert(world.m_NpcConversationCount==beforeTalk+1);
            --speaker.floor;
            ++speaker.interior.index;
            assert(world.FindNearbyResident()<0);
            speaker.interior=entrance;
            const auto nearWall=DoorWorldPosition(entrance,3.f,-4.f);
            world.m_PlayerX=nearWall[0]; world.m_PlayerY=nearWall[1];
            placeSpeaker(5.f,-2.5f);
            world.Interact(true);
            assert(world.m_NpcConversationCount==beforeTalk+1 && world.FindNearbyResident()<0);
            const auto original=DoorWorldPosition(entrance,savedPlayer.x,savedPlayer.y);
            world.m_PlayerX=original[0]; world.m_PlayerY=original[1];
            speaker=savedSpeaker;
            world.m_SceneGraph.FindActor(world.m_ResidentActors.front())->SetPosition(speaker.worldX,speaker.worldY);
            world.m_SceneGraph.Cull(world.m_PlayerX,world.m_PlayerY,16,1);
            constexpr float stairX=.60f, upperLandingY=3.65f;
            MoveLocal(world,entrance,-1,0,door.x-stairX);
            assert(std::abs(DoorLocalPosition(world,entrance).x-stairX)<.07f);
            // The old residence sofa occupied this route; its replacement
            // must leave the same interior passage clear for the player.
            constexpr float clearPassageStart=-1.90f;
            constexpr float clearPassageEnd=clearPassageStart-1.8f;
            MoveLocal(world,entrance,0,1,clearPassageStart-insideY);
            MoveLocal(world,entrance,0,-1,1.8f);
            const float clearPassagePosition=DoorLocalPosition(world,entrance).y;
            assert(std::abs(clearPassagePosition-clearPassageEnd)<.07f);
            MoveLocal(world,entrance,0,1,insideY-clearPassagePosition);
            const float climb=MoveLocal(world,entrance,0,1,upperLandingY-insideY);
            assert(climb>0.f && climb<.40f);
            assert(world.m_PlayerFloor==1 && std::abs(world.m_PlayerElevation-3.60f)<.08f);
            assert(std::abs(DoorLocalPosition(world,entrance).y-upperLandingY)<.07f);
            assert(world.GetMonitoringJson().find(snapshotIdentity+"2,")!=std::string::npos);
            const float descent=MoveLocal(world,entrance,0,-1,upperLandingY-insideY);
            assert(descent>0.f && descent<.40f);
            assert(world.m_PlayerFloor==0 && std::abs(world.m_PlayerElevation-door.z)<.08f);
            assert(std::abs(DoorLocalPosition(world,entrance).y-insideY)<.07f);
            MoveLocal(world,entrance,1,0,door.x-stairX);
            assert(std::abs(DoorLocalPosition(world,entrance).x-door.x)<.07f);

            auto resident=world.m_Residents.front();
            resident.interior=entrance;
            resident.elevation=world.m_PlayerElevation;
            resident.floor=0;
            resident.usesBuildingSurface=true;
            const auto start=DoorWorldPosition(entrance,stairX,insideY);
            resident.worldX=start[0];
            resident.worldY=start[1];
            int steps=0;
            for(;steps<16;++steps) {
                const auto next=DoorWorldPosition(entrance,stairX,insideY-(steps+1)*.08f);
                if(!world.TryMoveResident(resident,next[0],next[1],entrance)) break;
            }
            assert(steps==16);
            assert(std::hypot(resident.worldX-world.m_PlayerX,resident.worldY-world.m_PlayerY)>.25f);
        } else if(entrance.model==ModularBuildings::LivingCount) {
            // Other buildings still contain machinery. Verify both the
            // collision surface and an NPC moving toward the workshop machine.
            const auto* layout=BuildingInterior::Get(entrance.model);
            assert(layout);
            float height=door.z;
            assert(layout->TryMove(.65f,-1.f,door.z,height,1.f));
            height=door.z;
            assert(!layout->TryMove(.65f,.2f,door.z,height,1.f));
            auto resident=world.m_Residents.front();
            resident.interior=entrance;
            resident.elevation=door.z;
            resident.floor=0;
            resident.usesBuildingSurface=true;
            const auto start=DoorWorldPosition(entrance,.65f,-1.f);
            resident.worldX=start[0];resident.worldY=start[1];
            int steps=0;
            for(;steps<16;++steps) {
                const auto next=DoorWorldPosition(entrance,.65f,-1.f+(steps+1)*.08f);
                if(!world.TryMoveResident(resident,next[0],next[1],entrance)) break;
            }
            assert(steps>0 && steps<16);
        }

        Actor* loot=world.m_SceneGraph.FindActor(world.m_LootActors[0]);
        assert(loot && !world.m_Loot[0].collected);
        const float lootX=loot->GetWorldX(),lootY=loot->GetWorldY();
        loot->SetPosition(world.m_PlayerX,world.m_PlayerY);
        world.m_SceneGraph.Cull(world.m_PlayerX,world.m_PlayerY,16,1);
        assert(loot->IsActive());
        world.Pickup();
        assert(!world.m_Loot[0].collected);
        loot->SetPosition(lootX,lootY);

        assert(world.GetMonitoringJson().find(snapshotIdentity+"1,")!=std::string::npos);

        MoveLocal(world,entrance,0,-1,DoorLocalPosition(world,entrance).y-door.y+1.0f);
        assert(world.m_Interior.model<0);
        assert(DoorLocalPosition(world,entrance).y<door.y-.32f);
        auto& resident=world.m_Residents.front();
        const auto previousResident=resident;
        const auto threshold=DoorWorldPosition(entrance,door.x,door.y+.08f);
        resident.worldX=threshold[0];
        resident.worldY=threshold[1];
        resident.interior=entrance;
        resident.elevation=door.z;
        resident.floor=0;
        resident.usesBuildingSurface=true;
        CheckOccupiedDoor(world,entrance);
        const auto occupyingResident=resident;
        resident=previousResident;

        // A clear door may start closing. If a resident walks into its path
        // during the motion, it reopens without moving either character.
        const auto beforeClosing=world.GetFrameProfilePositions();
        world.Interact();
        assert(!world.IsInteriorDoorOpen(entrance.facility,entrance.index));
        world.AdvanceDoors(.05f);
        assert(world.DoorProgress(entrance.facility,entrance.index)<1.f);
        resident=occupyingResident;
        for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
        assert(world.IsInteriorDoorOpen(entrance.facility,entrance.index));
        assert(world.DoorProgress(entrance.facility,entrance.index)==1.f);
        assert(world.GetFrameProfilePositions()==beforeClosing && resident.worldX==threshold[0] &&
            resident.worldY==threshold[1]);
        resident=previousResident;
        ToggleDoor(world,entrance,false);
        MoveLocal(world,entrance,0,1,1.7f);
        assert(world.m_Interior.model<0 && DoorLocalPosition(world,entrance).y<door.y);
    }
    static void CheckBuildingEntry(PrototypeWorld& world)
    {
        auto check=[&](int x,int y,int facingX,int facingY,int model,int index,bool facility) {
            auto point=ModularBuildings::MainEntry(model).position;
            point.y-=1.1f;
            point=ModularBuildings::Rotate(point,facingX,facingY);
            world.m_PlayerX=world.m_CameraX=x+WorldContent::MetresToTiles(point.x);
            world.m_PlayerY=world.m_CameraY=y+WorldContent::MetresToTiles(point.y);
            const auto entrance=world.FindInteriorEntrance();
            if(entrance.model!=model || entrance.index!=index || entrance.facility!=facility) return false;
            CheckInterior(world,entrance);
            return true;
        };
        bool checkedBuilding=false,checkedFacility=false;
        for(size_t i=0;i<world.m_Buildings.size() && !checkedBuilding;++i) {
            const auto& b=world.m_Buildings[i];
            const int model=ModularBuildings::ForOrdinary(b.appearance,b.architectureSeed);
            if(b.facingY==-1 || model!=0) continue;
            checkedBuilding=check(b.x,b.y,b.facingX,b.facingY,model,int(i),false);
        }
        for(size_t i=0;i<world.m_Facilities.size() && !checkedFacility;++i) {
            const auto& f=world.m_Facilities[i];
            if(f.type!=TypeId(FacilityType::FabricationRepairWorkshop)) continue;
            checkedFacility=check(f.x,f.y,0,-1,ModularBuildings::ForFacility(f.type),int(i),true);
        }
        assert(checkedBuilding && checkedFacility);
        assert(world.GetMonitoringJson().find("\"interiorId\":null")!=std::string::npos);
        std::cout<<"PASS: per-instance door motion, safe occupied doorways, clear residence passage, workshop machinery collision, continuous entry, stairs and monitoring\n";
    }
    static bool DoorwayRoundTrip(PrototypeWorld& world,const PrototypeWorld::InteriorTarget& target)
    {
        const auto door=ModularBuildings::MainEntry(target.model).position;
        auto toWorld=[&](float localY) {
            return DoorWorldPosition(target,door.x,localY);
        };
        float startY=door.y-6.f;
        auto start=toWorld(startY);
        for(int step=0;step<10 && !world.CanWalk(start[0],start[1]);++step) {
            startY-=.4f;
            start=toWorld(startY);
        }
        if(!world.CanWalk(start[0],start[1])) return false;

        world.m_Interior={};
        world.m_InteriorDoors.clear();
        world.m_PlayerFloor=0;
        world.m_PlayerElevation=0.f;
        world.m_PlayerUsesBuildingSurface=false;
        world.m_PlayerX=start[0];
        world.m_PlayerY=start[1];
        auto advance=[&](float endY) {
            const float currentY=DoorLocalPosition(world,target).y;
            const int steps=(std::max)(1,int(std::ceil(std::abs(endY-currentY)/.12f)));
            for(int step=1;step<=steps;++step) {
                const auto point=toWorld(currentY+(endY-currentY)*step/steps);
                const auto nearby=world.m_Interior.model<0?world.FindInteriorEntrance(true):world.m_Interior;
                if(!world.TryMovePlayer(point[0],point[1],nearby)) return false;
            }
            return true;
        };
        if(!advance(door.y-1.f)) return false;
        if(ModularBuildings::HasOperableMainDoor(target.model)) {
            world.Interact();
            if(!world.IsInteriorDoorOpen(target.facility,target.index)) return false;
            for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
            if(world.DoorProgress(target.facility,target.index)<.999f) return false;
        }
        if(!advance(door.y+.6f) || world.m_Interior.model!=target.model ||
           world.m_Interior.index!=target.index || world.m_Interior.facility!=target.facility) return false;
        return advance(startY) && world.m_Interior.model<0 && world.CanWalk(world.m_PlayerX,world.m_PlayerY);
    }
    static void CheckPlacedDoorways(PrototypeWorld& world)
    {
        std::array<bool,ModularBuildings::Count> reached={};
        std::array<int,ModularBuildings::Count> attempts={};
        auto check=[&](PrototypeWorld::InteriorTarget target) {
            if(reached[target.model] || attempts[target.model]>=8) return;
            ++attempts[target.model];
            reached[target.model]=DoorwayRoundTrip(world,target);
        };
        for(size_t i=0;i<world.m_Facilities.size();++i) {
            const auto& f=world.m_Facilities[i];
            check({ModularBuildings::ForFacility(f.type),f.x,f.y,0,-1,int(i),true});
        }
        for(size_t i=0;i<world.m_Buildings.size();++i) {
            const auto& b=world.m_Buildings[i];
            check({ModularBuildings::ForOrdinary(b.appearance,b.architectureSeed),b.x,b.y,b.facingX,b.facingY,int(i),false});
        }
        for(int model=0;model<ModularBuildings::Count;++model)
            if(!reached[model]) std::cerr<<"Unreachable placed doorway: "<<ModularBuildings::DefinitionAt(model).slug<<'\n';
        assert(std::all_of(reached.begin(),reached.end(),[](bool valid) {return valid;}));
        std::cout<<"PASS: entrance and return from placed-world approaches for all "<<reached.size()<<" building types\n";
    }
    static void WalkTile(PrototypeWorld& w,const PrototypeWorld::WalkTile& tile)
    {
        const float dx=tile[0]-w.m_PlayerX,dy=tile[1]-w.m_PlayerY;
        const float distance=std::hypot(dx,dy);
        if(distance<.003f) return;
        assert(distance<1.01f && (std::fabs(dx)<.003f || std::fabs(dy)<.003f));
        const int x=std::lround(dx),y=std::lround(dy);
        w.SetMoveKey(0,x-y<0); w.SetMoveKey(1,x-y>0);
        w.SetMoveKey(2,x+y>0); w.SetMoveKey(3,x+y<0);
        float left=distance/PlayerMotion::WalkSpeed;
        while(left>.0001f) {
            const float dt=(std::min)(left,.20f);
            w.Update(dt); left-=dt;
        }
        for(int k=0;k<4;++k) w.SetMoveKey(k,false);
        if(std::hypot(w.m_PlayerX-tile[0],w.m_PlayerY-tile[1])>.003f) {
            std::cerr<<"Blocked walk at "<<w.m_PlayerX<<","<<w.m_PlayerY<<" heading for "<<tile[0]<<","<<tile[1]<<std::endl;
            assert(false);
        }
    }
    static void PrintVillageRoute(uint32_t seed)
    {
        PrototypeWorld w(nullptr,1280,720,seed);
        for(const auto* route:{&w.m_FieldPath,&w.m_WorkshopPath}) {
            std::cout<<"ROUTE";
            for(auto p:*route) std::cout<<" "<<p[0]<<","<<p[1];
            std::cout<<std::endl;
        }
    }
    static void StarterLoop(uint32_t seed=20260915u)
    {
        wchar_t directory[MAX_PATH], name[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory));
        assert(GetTempFileNameW(directory,L"rsc",0,name));
        int workshop=-1,worker=-1;
        {
            PrototypeWorld w(nullptr,1280,720,seed);
            // Before the first Update or player input, both populations have world actors.
            assert(!w.m_Residents.empty() && w.m_ResidentActors.size()==w.m_Residents.size());
            for(size_t i=0;i<w.m_Residents.size();++i) {
                const auto* actor=w.m_SceneGraph.FindActor(w.m_ResidentActors[i]);
                assert(actor && actor->GetType()==ActorType::Resident && actor->IsEnabled());
                assert(actor->GetWorldX()==w.m_Residents[i].worldX && actor->GetWorldY()==w.m_Residents[i].worldY);
            }
            const auto* guard=w.m_SceneGraph.FindActor(w.m_GuardActor);
            const auto guardPos=w.SupplyGuardPosition();
            assert(guard && guard->GetType()==ActorType::MachineEnemy && guard->IsEnabled());
            assert(guard->GetWorldX()==guardPos[0] && guard->GetWorldY()==guardPos[1] && w.CanWalk(guardPos[0],guardPos[1]));
            auto fieldPath=w.m_FieldPath;
            w.m_FieldPath.clear();
            w.PlaceSupplyGuard();
            assert(w.CanWalk(float(w.m_GuardHome[0]),float(w.m_GuardHome[1])));
            assert(w.m_GuardHome!=w.m_GuardApproach);
            w.m_FieldPath.swap(fieldPath);
            w.PlaceSupplyGuard();
            workshop=w.m_LocalWorkshop; worker=w.m_LocalWorker;
            assert(workshop>=0 && worker>=0 && w.m_LocalField>=0);
            std::cout<<"WALK seed "<<seed<<" field "<<w.m_FieldPath.size()<<" workshop "<<w.m_WorkshopPath.size()<<std::endl;
            bool drank=false;
            for(const auto& tile:w.m_FieldPath) {
                WalkTile(w,tile);
                if(tile==w.m_WaterPoint) {
                    w.Pickup(); assert(w.m_WaterServings==8);
                    w.InspectFacility();
                    const float before=w.m_Thirst;
                    w.Pickup(); assert(w.m_Thirst>before && w.m_WaterServings==7); drank=true;
                }
            }
            assert(drank && w.FindNearbyFacility()==w.m_LocalField);
            w.InspectFacility(); w.GatherResource();
            assert(w.m_Resources[5]==2);
            {
                using State=PrototypeWorld::GuardState;
                auto waitForWindup=[&] {
                    for(int i=0;i<70 && w.m_GuardState!=State::Windup;++i) w.Update(.1f);
                    assert(w.m_GuardState==State::Windup);
                };
                waitForWindup();
                const float health=w.m_Health;
                w.BlockSupplyGuard();
                for(int i=0;i<15;++i) w.Update(.1f);
                assert(w.m_Health==health && w.m_GuardState==State::Recovering);
                assert(w.SaveGame(name));
                {
                    auto resumed=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                    assert(resumed && resumed->m_GuardState==State::Recovering &&
                           resumed->m_GuardTimer==w.m_GuardTimer && resumed->m_Resources[5]==2);
                    auto& npc=resumed->m_Residents[0];
                    npc.worldX=npc.goalX=resumed->m_PlayerX;
                    npc.worldY=npc.goalY=resumed->m_PlayerY;
                    npc.interior.model=-1;
                    npc.rethinkAt=resumed->m_WorldSeconds+60.f;
                    resumed->m_PlayerX+=20.f;
                    for(int tick=0;tick<100 && resumed->m_GuardState!=State::Windup;++tick) resumed->Update(.1f);
                    assert(resumed->m_GuardState==State::Windup && resumed->m_GuardTarget==0);
                    resumed->BlockSupplyGuard();
                    assert(resumed->m_GuardState==State::Windup);
                    for(int tick=0;tick<14;++tick) resumed->Update(.1f);
                    assert(npc.machineRecovery>0.f && resumed->m_Health==health);
                    assert(resumed->SaveGame(name));
                    const float remaining=npc.machineRecovery;
                    resumed.reset();
                    auto loaded=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                    assert(loaded && loaded->m_Residents[0].machineRecovery==remaining);
                }
                waitForWindup();
                for(int i=0;i<14;++i) w.Update(.1f);
                assert(w.m_Health==health-8 && w.m_Resources[5]==2);
                waitForWindup();
                w.BlockSupplyGuard();
            }
            for(auto it=w.m_FieldPath.rbegin();it!=w.m_FieldPath.rend();++it) WalkTile(w,*it);
            assert(w.m_GuardState==PrototypeWorld::GuardState::Idle && w.m_Resources[5]==2);
            for(const auto& tile:w.m_WorkshopPath) WalkTile(w,tile);
            assert(w.FindNearbyFacility()==workshop);
            w.CraftCropCrate();
            assert(w.m_Facilities[workshop].crateCount==0);
            w.InspectFacility(); w.StudyFacility();
            for(int n=0;n<3;++n) {
                for(int tick=0;tick<6;++tick) w.Update(.2f);
                w.GatherResource();
            }
            w.CraftCropCrate();
            assert(w.m_Resources[0]==5 && w.m_Facilities[workshop].crateCount==1);
            w.UseCropCrate(); assert(w.m_Facilities[workshop].storedCrops==2);
            assert(w.FindNearbyResident()>=0);
            worker=w.FindNearbyResident(); w.TeachCropCrate(); w.TeachCropCrate();
            assert(w.m_Residents[worker].crateOrderPending);
            w.Update(.01f);
            assert(w.m_Facilities[workshop].crateCount==1);
            w.StoreResources();
            assert(w.m_StoredResources[0]==5 && w.SaveGame(name));
        }
        {
            auto w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
            assert(w && w->GetWorldSeed()==seed && w->FindNearbyFacility()==workshop);
            assert(w->m_WaterInspected && w->m_WaterServings==7);
            assert(w->m_Residents[worker].crateOrderPending && w->m_Facilities[workshop].resourceTaken==9);
            for(int tick=0;tick<61;++tick) w->Update(.2f);
            assert(!w->m_Residents[worker].crateOrderPending && w->m_StoredResources[0]==1);
            assert(w->m_Facilities[workshop].crateCount==2 && w->m_Facilities[workshop].storedCrops==2);
            assert(w->SaveGame(name));
        }
        auto w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(w && !w->m_Residents[worker].crateOrderPending);
        for(int tick=0;tick<61;++tick) w->Update(.2f);
        w->UseCropCrate();
        assert(w->m_Facilities[workshop].crateCount==2 && w->m_StoredResources[0]==1 && w->m_Resources[5]==2);
        std::ofstream(name,std::ios::app)<<"damaged";
        assert(!PrototypeWorld::LoadGame(name,nullptr,1280,720));
        DeleteFileW(name);
        std::cout<<"PASS: supplies, workshop study, crop crates, resident order, two save/load cycles and damaged save rejection\n";
    }
    static void Run()
    {
        PrototypeWorld w(nullptr,1280,720,20260915u);
        const float startX=w.m_PlayerX,startY=w.m_PlayerY;
        // All eight input combinations have equal world speed and distance-driven gait.
        int directions[8][2]={{0,-1},{-1,-1},{-1,0},{-1,1},{0,1},{1,1},{1,0},{1,-1}};
        int clearX=0,clearY=0;bool clear=false;
        for(int y=-200;y<200 && !clear;++y) for(int x=-200;x<200 && !clear;++x) {
            bool good=true;
            for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx)
                if(!w.CanWalk(float(x+dx),float(y+dy))) good=false;
            if(good) {clearX=x;clearY=y;clear=true;}
        }
        assert(clear);
        for(int d=0;d<8;++d) for(int run=0;run<2;++run) {
            w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);
            w.m_PlayerMotion=PlayerMotion::Idle;w.m_PlayerGaitPhase=0;
            for(int k=0;k<4;++k) w.SetMoveKey(k,false);
            int sx=directions[d][0],sy=directions[d][1];
            if(sx) w.SetMoveKey(sx<0?0:1,true);
            if(sy) w.SetMoveKey(sy>0?2:3,true);
            w.SetRunKey(run!=0);w.Update(.20f);
            float distance=std::hypot(w.m_PlayerX-clearX,w.m_PlayerY-clearY);
            assert(std::fabs(distance-(run?PlayerMotion::RunSpeed:PlayerMotion::WalkSpeed)*.20f)<.0001f);
            assert(w.m_PlayerFacing==d);
            assert(w.m_PlayerMotion==(run?PlayerMotion::Run:PlayerMotion::Walk));
            float expected=distance/(run?PlayerMotion::RunCycleDistance:PlayerMotion::WalkCycleDistance);
            assert(std::fabs(w.m_PlayerGaitPhase-expected)<.0001f);
            for(int k=0;k<4;++k) w.SetMoveKey(k,false);
            w.Update(.1f);assert(w.m_PlayerMotion==PlayerMotion::Idle && w.m_PlayerFacing==d);
        }
        w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);
        w.SetMoveKey(1,true);w.SetRunKey(true);w.Update(.1f);
        assert(w.m_PlayerMotion==PlayerMotion::Run);
        w.SetRunKey(false);w.Update(.1f);assert(w.m_PlayerMotion==PlayerMotion::Walk);
        w.SetMoveKey(1,false);
        // Exercise a real closed facility body; a broad-phase mask alone is
        // deliberately insufficient to block an industrial courtyard.
        const auto blocked=std::find_if(w.m_Facilities.begin(),w.m_Facilities.end(),[](const auto& site) {
            return ModularBuildings::ForFacility(site.type)<ModularBuildings::LivingCount &&
                WorldContent::FacilityGroundContains(site.type,0,0);
        });
        assert(blocked!=w.m_Facilities.end());
        w.m_PlayerX=float(blocked->x);w.m_PlayerY=float(blocked->y);
        assert(!w.CanWalk(w.m_PlayerX,w.m_PlayerY));
        w.SetMoveKey(1,true);w.SetRunKey(true);w.Update(.1f);
        assert(!w.m_PlayerMoving && w.m_PlayerMotion==PlayerMotion::Idle);
        assert(w.m_PlayerX==blocked->x && w.m_PlayerY==blocked->y);
        w.SetMoveKey(1,false);
        w.SetRunKey(false);
        w.m_PlayerX=w.m_CameraX=startX;w.m_PlayerY=w.m_CameraY=startY;
        w.SyncSceneActors();w.m_SceneGraph.Cull(startX,startY,16,1);
        assert(std::fabs(PlayerMotion::Advance(.3f,0,PlayerMotion::Walk,.2f)-.3f)<.00001f);
        assert(std::fabs(PlayerMotion::Advance(0,PlayerMotion::WalkCycleDistance,PlayerMotion::Walk,0))<.00001f);
        assert(PlayerMotion::Frame(.9999f)==15 && PlayerMotion::NextFrame(.9999f)==0);
        for(auto motion:{PlayerMotion::Walk,PlayerMotion::Run}) {
            assert(PlayerMotion::Frame(0.f,motion)==1);
            assert(PlayerMotion::Frame(.5f,motion)==9);
            assert(PlayerMotion::Frame(.9999f,motion)==16);
            assert(PlayerMotion::NextFrame(.9999f,motion)==1);
            assert(PlayerMotion::Blend(.9999f,motion)>.999f);
            assert(PlayerMotion::Blend(1.5f/16.f,motion)==0.f);
            assert(PlayerMotion::Blend(1.9f/16.f,motion)>.8f);
            for(int i=0;i<160;++i) assert(PlayerMotion::Frame(float(i)/160.f,motion)>0);
            assert(PlayerMotion::Frame(1.f,motion)==1);
        }
        assert(PlayerMotion::Blend(.9999f)>.998f);
        assert(PlayerMotion::Frame(1.f)==0 && PlayerMotion::Blend(1.f)==0.f);
        std::cout<<"PASS: eight facing directions, equal diagonal speeds, Shift run ratio, distance-linked gait and idle facing\n";

        {
            HDC dc=CreateCompatibleDC(nullptr);
            HFONT font=CreateFontW(21,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
            HGDIOBJ old=SelectObject(dc,font);
            RECT area={0,0,306,132};
            const auto equipment=w.GetEquipmentText();
            DrawTextW(dc,equipment.c_str(),-1,&area,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
            assert(area.right<=306 && area.bottom<=132);
            SelectObject(dc,old); DeleteObject(font); DeleteDC(dc);
        }
        // Larger physical parcels and vehicle corridors lower site density.
        assert(w.m_Facilities.size()>500);
        {
            PrototypeWorld a(nullptr,1280,720), b(nullptr,1280,720);
            assert(a.GetWorldSeed()!=b.GetWorldSeed());
            bool changed=a.m_Facilities.size()!=b.m_Facilities.size();
            for(size_t i=72;i<(std::min)(a.m_Facilities.size(),b.m_Facilities.size());++i)
                if(a.m_Facilities[i].x!=b.m_Facilities[i].x || a.m_Facilities[i].y!=b.m_Facilities[i].y || a.m_Facilities[i].type!=b.m_Facilities[i].type) {changed=true;break;}
            assert(changed);
        }
        {
            PrototypeWorld same(nullptr,1280,720,20260915u);
            assert(same.m_Facilities.size()==w.m_Facilities.size());
            for(size_t i=0;i<w.m_Facilities.size();++i) {
                const auto& a=w.m_Facilities[i]; const auto& b=same.m_Facilities[i];
                assert(a.x==b.x && a.y==b.y && a.type==b.type && a.number==b.number && a.district==b.district);
            }
        }
        std::set<std::string> addresses;
        std::set<int> types;
        for(std::size_t i=0;i<w.m_Facilities.size();++i)
        {
            const auto& site=w.m_Facilities[i];
            assert(site.type>=0 && site.type<int(WorldContent::kSiteTypeCount));
            assert(addresses.insert(w.FacilityAddress(site)).second);
            types.insert(site.type);
            assert(w.FacilityAt(site.x,site.y)==int(i));
            StandAtFacility(w,int(i));
        }
        for(int type=0;type<int(WorldContent::kSiteTypeCount);++type)
            if(!types.count(type))std::cerr<<"Missing canonical type "<<type<<'\n';
        assert(types.size()==40 && types.size()==WorldContent::kSiteTypeCount);
        assert(!w.m_Buildings.empty());
        for(std::size_t i=0;i<w.m_Buildings.size();++i) {
            const auto& parcel=w.m_Buildings[i];
            assert(types.count(parcel.appearance));
            assert(ModularBuildings::ForOrdinary(parcel.appearance,parcel.architectureSeed)==ModularBuildings::ForFacility(parcel.appearance));
            assert(addresses.insert(w.BuildingAddress(parcel)).second);
            const int step=WorldContent::OrdinaryAccessStep(parcel.appearance,parcel.architectureSeed);
            w.m_PlayerX=float(parcel.x+parcel.facingX*step);
            w.m_PlayerY=float(parcel.y+parcel.facingY*step);
            assert(w.CanWalk(w.m_PlayerX,w.m_PlayerY));
            assert(w.FindNearbyBuilding()==int(i));
        }
        std::cout << "WORLD: " << w.m_Facilities.size()+w.m_Buildings.size() << " addresses, " << types.size() << " unique building types\n";
        for(const auto& entry:WorldContent::kSites) {
            assert(entry.domain>=0 && entry.domain<5);
            assert(*entry.name && *entry.exterior && *entry.understood && *entry.expert && *entry.material);
        }
        auto find=[&](int type,int skip=-1) {
            for(size_t i=0;i<w.m_Facilities.size();++i)
                if(w.m_Facilities[i].type==type && int(i)!=skip) return int(i);
            return -1;
        };

        // Actual resource loop: inspect -> gather -> craft -> mine -> store.
        {
            PrototypeWorld r(nullptr,1280,720,20260915u);
            auto at=[&](int type) {
                for(size_t i=0;i<r.m_Facilities.size();++i) if(r.m_Facilities[i].type==type) {
                    StandAtFacility(r,int(i));
                    return int(i);
                }
                assert(false); return -1;
            };
            auto gather=[&]() { r.m_WorldSeconds+=2.f; r.m_Stamina=100; r.GatherResource(); Text(r); };
            int wood=at(TypeId(FacilityType::FabricationRepairWorkshop));
            gather(); assert(r.ResourceLoad()==0); // Inspection is required.
            r.InspectFacility(); gather(); assert(r.m_Resources[0]==3);
            r.GatherResource(); assert(r.m_Resources[0]==3); // Key-repeat cooldown.
            gather(); assert(r.m_Resources[0]==6);
            at(TypeId(FacilityType::ConstructionComponentsFactory)); r.InspectFacility(); gather(); gather(); assert(r.m_Resources[1]==6);
            at(TypeId(FacilityType::MineralExtractionSorting)); r.InspectFacility(); gather(); assert(r.m_Resources[3]==0);
            at(TypeId(FacilityType::FabricationRepairWorkshop)); r.CraftGatheringTool(); Text(r);
            assert(r.m_HasGatheringTool && r.m_Resources[0]==0 && r.m_Resources[1]==0);
            r.CraftGatheringTool(); assert(r.ResourceLoad()==0); // No repeat cost.
            at(TypeId(FacilityType::MineralExtractionSorting)); gather(); assert(r.m_Resources[3]==2);
            at(TypeId(FacilityType::FabricationRepairWorkshop)); r.StoreResources(); assert(r.ResourceLoad()==0 && r.m_StoredResources[3]==2);
            r.StoreResources(); assert(r.m_Resources[3]==2 && r.m_StoredResources[3]==0);
            at(TypeId(FacilityType::FabricationRepairWorkshop));
            for(int i=0;i<20;++i) gather();
            assert(r.m_Facilities[wood].resourceTaken==24);
            int before=r.ResourceLoad(); r.m_WorldSeconds+=10000; gather(); assert(r.ResourceLoad()==before);
            int crop=at(TypeId(FacilityType::CropProduction)); r.InspectFacility();
            for(int i=0;i<6;++i) gather();
            assert(r.m_Facilities[crop].resourceTaken==12);
            before=r.ResourceLoad(); gather(); assert(r.ResourceLoad()==before);
            r.m_WorldSeconds=r.m_Facilities[crop].resourceReadyAt; gather();
            assert(r.ResourceLoad()==before+2 && r.m_Facilities[crop].resourceTaken==2);
            r.m_Resources.fill(0); r.m_Resources[0]=120;
            before=r.m_Facilities[crop].resourceTaken; gather();
            assert(r.ResourceLoad()==120 && r.m_Facilities[crop].resourceTaken==before);
            at(TypeId(FacilityType::IntegratedWaterFacility)); r.InspectFacility(); r.m_Resources.fill(0);
            const float thirst=r.m_Thirst; gather(); assert(r.m_Resources[4]==2 && r.m_Thirst==thirst);
            r.m_Stamina=0; r.m_WorldSeconds+=2; r.GatherResource(); assert(r.m_Resources[4]==2);
            r.ShowResources(); Text(r);
            r.m_PlayerX=1000; r.m_PlayerY=1000; r.m_WorldSeconds+=2;
            before=r.ResourceLoad(); r.GatherResource(); assert(r.ResourceLoad()==before);
            std::cout<<"PASS: gathering, tools, finite stock, renewal, cooldown, capacity, storage, raw water\n";
        }
        auto visit=[&](int i) {
            StandAtFacility(w,i);
            w.InspectFacility();
        };
        const int computer=find(TypeId(FacilityType::ComputeDataCenter));
        const int mechanical=find(TypeId(FacilityType::FabricationRepairWorkshop));
        const int electrical=find(TypeId(FacilityType::IntegratedPowerFacility));
        const int school=find(TypeId(FacilityType::EducationArchive));
        const int relay=find(TypeId(FacilityType::TelecomExchangeControlStation));
        assert(computer>=0 && mechanical>=0 && electrical>=0 && school>=0 && relay>=0);
        w.m_Facilities[computer].signCondition=PrototypeWorld::SignCondition::Readable;
        const std::string permanentSign=w.FacilityName(w.m_Facilities[computer]);
        assert(permanentSign.find("연산·데이터센터")!=std::string::npos);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="유형 미확인");
        StandAtFacility(w,computer);
        w.ShowLocation();
        assert(w.m_Facilities[computer].signRead && !w.m_Facilities[computer].inspected);
        assert(w.m_Knowledge[4]==0);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="통신·데이터 시설 (간판 추정)");
        w.ShowJournal();
        assert(Text(w).find(L"간판 추정")!=std::wstring::npos);
        visit(computer);
        assert(w.FacilityName(w.m_Facilities[computer])==permanentSign);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="통신·데이터 시설 (관찰 추정)");
        const auto unknown=Text(w);
        assert(unknown.find(L"미이해")!=std::wstring::npos);
        assert(unknown.find(L"통신·데이터 시설 (관찰 추정)")!=std::wstring::npos);
        w.StudyFacility();
        assert(!w.m_Facilities[computer].studied && w.m_Knowledge[4]==0);
        visit(mechanical); w.StudyFacility();
        assert(w.m_Knowledge[1]==1);
        w.StudyFacility(); assert(w.m_Knowledge[1]==1);
        visit(electrical); w.StudyFacility(); assert(w.m_Knowledge[2]==1);
        visit(computer); w.StudyFacility(); w.InspectFacility();
        assert(w.FacilityName(w.m_Facilities[computer])==permanentSign);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="통신·데이터 시설");
        assert(Text(w)!=unknown && Text(w).find(L"연산·데이터센터")!=std::wstring::npos);
        visit(find(TypeId(FacilityType::InformationElectronicsInstitute))); w.StudyFacility(); assert(w.m_Knowledge[4]==2);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="연산·데이터센터");
        assert(w.FacilityName(w.m_Facilities[computer])==permanentSign);
        { auto unvisited=w.m_Facilities[computer]; unvisited.inspected=false;
          assert(w.FacilityTypeName(unvisited)=="통신·데이터 시설 (간판 추정)");
          unvisited.signRead=false; unvisited.exteriorObserved=false;
          assert(w.FacilityTypeName(unvisited)=="유형 미확인");
          unvisited.exteriorObserved=true;
          for(auto condition:{PrototypeWorld::SignCondition::Damaged,PrototypeWorld::SignCondition::Missing}) {
              unvisited.signCondition=condition; unvisited.studied=false;
              unvisited.exteriorClues=true;
              assert(w.FacilityTypeName(unvisited)=="통신·데이터 시설 (주변 단서 추정)");
              assert(w.FacilitySignText(unvisited).find("연산·데이터센터")==std::string::npos);
              unvisited.exteriorClues=false;
              assert(w.FacilityTypeName(unvisited)=="용도 미상");
              unvisited.inspected=true;
              assert(w.FacilityTypeName(unvisited)=="용도 미상");
              unvisited.studied=true;
              assert(w.FacilityTypeName(unvisited)=="연산·데이터센터");
              unvisited.inspected=false;
          } }
        StandAtFacility(w,computer);
        w.ShowLocation();
        assert(w.m_LocationText=="[가까운 주소]\n"+w.FacilityAddress(w.m_Facilities[computer]));
        assert(w.m_DialoguePages.size()==1);
        w.m_PlayerX=w.m_PlayerY=float(w.kWorldExtent+50);
        assert(w.FindNearbyFacility()<0);
        assert(w.GetInteractionPrompt().empty());
        int nearest=-1; float best=1e30f;
        const auto before=w.m_Facilities;
        for(size_t i=0;i<w.m_Facilities.size();++i) {
            const auto& site=w.m_Facilities[i];
            const auto approach=WorldContent::FacilityAccessOffset(site.type);
            const float distance=std::hypot(w.m_PlayerX-site.x-approach.x,w.m_PlayerY-site.y-approach.y);
            if(distance<best) {best=distance;nearest=int(i);}
        }
        std::string expectedAddress=w.FacilityAddress(w.m_Facilities[nearest]);
        for(const auto& parcel:w.m_Buildings) {
            const int step=WorldContent::OrdinaryAccessStep(parcel.appearance,parcel.architectureSeed);
            const float distance=std::hypot(w.m_PlayerX-parcel.x-parcel.facingX*step,w.m_PlayerY-parcel.y-parcel.facingY*step);
            if(distance<best) {best=distance;expectedAddress=std::string(WorldContent::kSites[parcel.appearance].name)+"\n"+w.BuildingAddress(parcel);}
        }
        w.ShowLocation();
        assert(w.m_LocationText=="[가까운 주소]\n"+expectedAddress);
        for(size_t i=0;i<before.size();++i) {
            assert(before[i].signRead==w.m_Facilities[i].signRead);
            assert(before[i].exteriorObserved==w.m_Facilities[i].exteriorObserved);
        }
        visit(computer);
        const auto grouped=Text(w);
        for(const wchar_t* label:{L"[건물]",L"[유형]",L"[위치]",L"[자원]",L"[지식]",L"[자료]",L"[행동]"})
            assert(grouped.find(label)!=std::wstring::npos);
        assert(w.InspectionText(w.m_Facilities[computer]).find(w.FacilityAddress(w.m_Facilities[computer]))!=std::string::npos);
        w.ReceiveMorse();
        assert(Text(w).find(L"부호표")!=std::wstring::npos);
        visit(relay); w.StudyFacility(); assert(w.m_KnowsMorse && !w.m_KnowsEnglish);
        w.ReceiveMorse(); assert(Text(w).find(L"부호 해독")!=std::wstring::npos);
        visit(school); w.StudyFacility(); assert(w.m_KnowsEnglish);
        w.ReceiveMorse(); assert(Text(w).find(L"기초 해석")!=std::wstring::npos);
        w.m_PlayerX=w.m_Residents[0].worldX; w.m_PlayerY=w.m_Residents[0].worldY;
        std::set<std::wstring> npc,radio,morse;
        for(int i=0;i<64;++i) { w.Interact(); npc.insert(Text(w)); }
        for(int i=0;i<48;++i) { w.BroadcastSignal(); radio.insert(Text(w)); }
        for(int i=0;i<32;++i) { w.ReceiveMorse(); morse.insert(Text(w)); }
        assert(npc.size()>=48 && radio.size()>=32 && morse.size()>=16);
        w.ShowJournal(); assert(Text(w).find(L"기록")!=std::wstring::npos);
        visit(computer);
        assert(!w.m_DialoguePages.empty());
        const auto first=w.GetDialogueText();
        for(size_t i=0;i<w.m_DialoguePages.size();++i) w.NextDialoguePage();
        assert(w.GetDialogueText()==first);
        assert(w.IsInspectionPanel() && w.m_DialoguePages.size()==1);
        for(size_t i=0;i<w.m_Facilities.size();++i) {
            visit(int(i));
            Text(w);
        }
        w.m_PlayerX=w.m_PlayerY=float(-w.kWorldExtent+1);
        assert(w.FindNearbyFacility()==-1);
        w.InspectFacility();
        assert(Text(w).find(L"가깝지")!=std::wstring::npos);
        w.ShowLocation();
        assert(!w.GetDialogueText().empty());
        w.Update(13.f);
        assert(w.GetDialogueText().empty());
        w.NextDialoguePage();
        assert(w.GetDialogueText().empty());
        w.BroadcastSignal();
        assert(!w.GetDialogueText().empty());
        w.DismissDialogue();
        assert(w.GetDialogueText().empty() && w.m_DialoguePages.empty());
        w.NextDialoguePage(); assert(w.GetDialogueText().empty());
        w.InspectFacility();
        assert(w.m_DialogueRemaining>=5.f && w.m_DialogueRemaining<=12.f);
        w.Update(13.f);
        assert(w.GetDialogueText().empty());
        bool checkedBuilding=false;
        for(const auto& parcel:w.m_Buildings) {
            const int step=WorldContent::OrdinaryAccessStep(parcel.appearance,parcel.architectureSeed);
            w.m_PlayerX=float(parcel.x+parcel.facingX*step);
            w.m_PlayerY=float(parcel.y+parcel.facingY*step);
            if(w.FindNearbyFacility()>=0) continue;
            w.InspectFacility();
            assert(w.IsInspectionPanel() && w.m_DialoguePages.size()==1);
            assert(Text(w).find(L"쪽길 연결")!=std::wstring::npos);
            assert(Text(w).find(L"[위치]")!=std::wstring::npos);
            w.ShowLocation();
            assert(w.m_LocationText=="[가까운 주소]\n"+std::string(WorldContent::kSites[parcel.appearance].name)+
                "\n"+w.BuildingAddress(parcel));
            checkedBuilding=true;break;
        }
        assert(checkedBuilding);
        assert(w.m_Villages.size()==10 && w.m_Residents.size()>=20);
        for(const auto& village:w.m_Villages)
            assert(village.square>=0 && village.storage>=0 && village.kitchen>=0);
        assert(w.m_Residents[0].village==w.m_StartCity);
        w.m_PlayerX=w.m_Residents[0].worldX;w.m_PlayerY=w.m_Residents[0].worldY;
        w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,1);
        w.m_Residents[0].relationship=0;
        const int previousRelation=w.m_Residents[0].relationship;
        w.Interact();
        assert(w.m_Residents[0].relationship>previousRelation);
        w.m_Resources[5]=1;
        const int previousFood=w.m_Villages[w.m_StartCity].food;
        w.HelpResident();
        assert(w.m_Resources[5]==0 && w.m_Villages[w.m_StartCity].food>previousFood);
        w.m_Knowledge[1]=0;w.PioneerKnowledge();assert(w.m_PlayerDiscovery==0);
        w.m_Knowledge[1]=1;
        for(const auto& site:w.m_Facilities) if(site.type==TypeId(FacilityType::FabricationRepairWorkshop) && site.district==w.m_Cities[w.m_StartCity].firstDistrict) {
            w.m_PlayerX=float(site.x);w.m_PlayerY=float(site.y);break;
        }
        w.PioneerKnowledge();assert(w.m_PlayerDiscovery==1 && w.m_PublicKnowledge==0);
        w.m_PlayerX=w.m_Residents[0].worldX;w.m_PlayerY=w.m_Residents[0].worldY;
        w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,1);
        w.ShareKnowledge();assert(w.m_PublicKnowledge==1);
        assert(!w.m_Residents[0].knownNews.empty());
        w.m_Residents[0].knownNews.push_back("quoted \"news\"\nline\\path");
        w.m_Residents[0].relationship=-50;
        auto& hiddenFacility=w.m_Facilities.back();
        hiddenFacility.exteriorObserved=false;hiddenFacility.signRead=false;hiddenFacility.inspected=false;
        const auto monitor=w.GetMonitoringJson();
        assert(!hiddenFacility.exteriorObserved && !hiddenFacility.signRead && !hiddenFacility.inspected);
        assert(monitor.find("\"discovered\":false")!=std::string::npos);
        assert(monitor.find("\"districts\":[")!=std::string::npos);
        assert(monitor.find("\"player\":{")!=std::string::npos);
        assert(monitor.find("\"interior\":{")!=std::string::npos);
        assert(monitor.find("\"entryEnabled\":true")!=std::string::npos);
        assert(monitor.find("\"entrance\":{")!=std::string::npos);
        assert(w.MonitoringDistrictAt(float(-w.kWorldExtent-1),float(-w.kWorldExtent-1))==-1);
        for(int city=0;city<10;++city) {
            const auto& c=w.m_Cities[city];
            for(int local=0;local<c.districtCount;++local) {
                int x,y;WorldContent::DistrictCenter(city,local,x,y);
                assert(w.MonitoringDistrictAt(x,y)==c.firstDistrict+local);
                assert(w.MonitoringCityForDistrict(c.firstDistrict+local)==city);
            }
        }
        assert(monitor.find("\"hostileTo\":[\"player\"]")!=std::string::npos);
        assert(monitor.find("\"type\":\"knowledge_shared\"")!=std::string::npos);
        std::ofstream("Debug/monitoring-test.json",std::ios::binary) << monitor;
        w.m_BossDefeated=true;
        assert(w.GetMonitoringJson().find("\"monsters\":1")!=std::string::npos);
        for(int i=0;i<105;++i) w.RecordMonitorEvent(0,"test","bounded history");
        int history=0;for(const auto& event:w.m_MonitorEvents) if(event.city==0) ++history;
        assert(history==100);
        w.ShowVillage();assert(Text(w).find(L"공개 지식 1")!=std::wstring::npos);
        CheckBuildingEntry(w);
        CheckPlacedDoorways(w);
        std::cout<<"PASS: timed subtitle dismissal, Escape dismissal, no expired caption revival; "
                 <<"PASS: unique large-world addresses, 40-type catalog, knowledge gates, no repeat study rewards, Morse/language separation, "
                 <<npc.size()<<" NPC / "<<radio.size()<<" radio / "<<morse.size()<<" Morse messages, subtitle pagination\n";
    }
};
int main(int argc,char** argv) {
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    if(argc==3 && std::strcmp(argv[1],"--village-route")==0) {
        WorldExplorationTests::PrintVillageRoute(std::stoul(argv[2]));return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"--starter-loop")==0) {
        if(argc==2) WorldExplorationTests::StarterLoop();
        for(int i=2;i<argc;++i) WorldExplorationTests::StarterLoop(std::stoul(argv[i]));
        return 0;
    }
    if(argc==3 && std::strcmp(argv[1],"--house-candidate")==0) {
        ModularBuildings::Model candidate;std::string error;
        std::ifstream source(argv[2],std::ios::binary);
        if(!ModularBuildings::Load(source,candidate,&error)) {
            std::cerr<<"House candidate: "<<error<<std::endl;return 3;
        }
        candidate.source=argv[2];
        *const_cast<ModularBuildings::Model*>(ModularBuildings::Get(0))=std::move(candidate);
    } else if(argc!=1) {
        std::cerr<<"Usage: ExplorationTests [--house-candidate path.lfbm]\n";return 2;
    }
    WorldExplorationTests::StarterLoop();
    WorldExplorationTests::Run();
}
