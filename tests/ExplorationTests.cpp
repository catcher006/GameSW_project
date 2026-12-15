#include "../SimpleGame/BuildingModel.h"
#include "../SimpleGame/FacilityArtRules.h"
#include "../SimpleGame/ScreenScale.h"
#include <unordered_set>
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
#include <sstream>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/SupplyMesh.h"
#include "../SimpleGame/BuildingInterior.h"
#include "../SimpleGame/FacilityBalance.h"
#include "../SimpleGame/ItemArt.h"

using WorldContent::FacilityType;
using WorldContent::TypeId;

struct WorldExplorationTests
{
    static void CheckReload() {
        PrototypeWorld world(nullptr,1280,720,20260915u);
        // Start with a partial magazine and too few spare rounds to fill it.
        world.m_Weapons.hasGun=true;
        world.m_Weapons.ammo=2;
        world.m_Weapons.reserve=3;
        world.Reload();
        assert(world.GetEquipmentText().find(L"2 / 3")!=std::wstring::npos);
        assert(world.GetEquipmentText().find(L"장전 중")!=std::wstring::npos);
        world.RangedAttack();
        assert(world.GetEquipmentText().find(L"2 / 3")!=std::wstring::npos);
        for(int i=0;i<120;++i) world.Update(1.f/60.f);
        assert(world.GetEquipmentText().find(L"5 / 0")!=std::wstring::npos);
        assert(world.GetEquipmentText().find(L"장전 중")==std::wstring::npos);
        world.Reload();
        assert(world.GetEquipmentText().find(L"장전 중")==std::wstring::npos);
        std::cout<<"PASS: partial reload completes, firing is blocked during reload, empty reserve stays empty\n";
        // Use a real unobstructed street and a nearer off-axis decoy.
        int x=0,y=0;
        bool found=false;
        for(int j=-60;j<=60 && !found;++j) for(int i=-60;i<=60;++i) {
            bool clear=true;
            for(int k=0;k<=42 && clear;++k) clear=world.CanWalk(i+k*.1f,float(j));
            if(clear) {x=i;y=j;found=true;break;}
        }
        assert(found);
        world.m_PlayerX=float(x);world.m_PlayerY=float(y);world.m_Interior={};
        world.m_CameraX=float(x-1);world.m_CameraY=float(y+1);
        {
            auto& pulse=world.m_Guards.front();
            const auto pos=pulse.Position();
            pulse.Lock(pos[0],pos[1]);
            pulse.target=PrototypeWorld::PlayerTarget;
            pulse.state=PrototypeWorld::GuardState::Recovering;
            pulse.flash=.51f;pulse.timer=1.93f;
            pulse.struck.push_back(PrototypeWorld::PlayerTarget);
            const auto path=SaveFixturePath();
            assert(world.SaveGame(path));
            auto copy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            DeleteFileW(path.c_str());
            assert(copy);
            auto& saved=copy->m_Guards.front();
            assert(saved.locked && saved.flash==pulse.flash && saved.struck==pulse.struck);
            assert(saved.markX==pulse.markX && saved.markY==pulse.markY);
            copy->m_PlayerX=pos[0]+.33f;copy->m_PlayerY=pos[1];
            const float hp=copy->m_Health;
            copy->UpdateSupplyGuard(saved,.1f);
            assert(copy->m_Health==hp);
        }
        world.m_Guards.clear();world.m_Guards.resize(3);
        auto& front=world.m_Guards[0];
        auto& farGuard=world.m_Guards[1];
        auto& side=world.m_Guards[2];
        front.home={x+2,y};farGuard.home={x+4,y};side.home={x,y+1};
        auto aim=[&](int sign) {
            float sx,sy;world.ActorWorldToScreen(world.m_PlayerX,world.m_PlayerY,&sx,&sy,true);
            assert(world.AimAt(sx+sign*WorldContent::kTileHalfWidthPixels,
                sy+WorldContent::ProjectedHeight(.9f)+sign*WorldContent::kTileHalfHeightPixels,true));
        };
        aim(-1);world.RangedAttack();
        assert(world.m_Attack.guard==-1 && world.m_Weapons.ammo==4 && !world.Aiming());
        world.m_WorldSeconds+=1;aim(1);world.RangedAttack();
        assert(front.health==78 && farGuard.health==100 && side.health==100 && front.impactRemaining>0);
        assert(front.state==PrototypeWorld::GuardState::Recovering);
        world.m_WorldSeconds+=1;front.health=1;world.RangedAttack();
        assert(front.disabled && front.collapseRemaining>0 && world.TraceAttack().guard==1);
        // Find a genuine blocked cell on this seed instead of mocking collision.
        bool blocked=false;
        for(int j=-100;j<100 && !blocked;++j) for(int i=-100;i<100;++i) {
            if(!world.CanWalk(float(i),float(j)) || world.CanWalk(float(i+1),float(j))) continue;
            world.m_PlayerX=float(i);world.m_PlayerY=float(j);
            farGuard.home={i+2,j};side.disabled=true;
            aim(1);
            const auto trace=world.TraceAttack();
            assert(trace.guard<0 && trace.length<=1.f);
            world.CancelAim();
            assert(!world.Aiming());
            blocked=true;break;
        }
        assert(blocked);
        world.m_Weapons.ammo=1;world.m_Weapons.reserve=3;
        world.m_WorldSeconds+=1;
        float px,py;world.ActorWorldToScreen(world.m_PlayerX,world.m_PlayerY,&px,&py,true);
        px+=WorldContent::kTileHalfWidthPixels;
        world.m_Weapons.hasGun=false;
        assert(!world.SelectCombat());
        world.m_Weapons.hasGun=true;
        assert(world.SelectCombat());
        world.PointCombat(px,py,false);
        assert(world.Aiming() && world.m_Weapons.ammo==1);
        world.PointCombat(px,py,true);
        assert(!world.m_Weapons.ammo && world.m_Weapons.reloading);
        world.TakeSoundEvents();
        world.AdvanceReload(PlayerWeapons::ReloadSeconds*.5f);
        assert(fabsf(world.m_Weapons.ReloadProgress()-.5f)<.001f);
        assert(world.TakeSoundEvents() & GameSound::bit(GameSound::Cue::Charge));
        world.PointCombat(px,py,true);
        assert(world.m_Weapons.ammo==0 && world.m_Weapons.reserve==3);
        world.AdvanceReload(PlayerWeapons::ReloadSeconds*.5f);
        assert(world.TakeSoundEvents() & GameSound::bit(GameSound::Cue::Ready));
        assert(world.m_Weapons.ammo==3 && !world.m_Weapons.reloading);
        world.EndCombat();
        assert(!world.InCombat() && !world.Aiming());
        using Attack=PrototypeWorld::GuardAttack;
        using State=PrototypeWorld::GuardState;
        bool seen[3]={};
        for(int i=0;i<20;++i) {
            auto bot=front;
            bot.home={i,0};bot.offset=0;bot.patrol=i!=0;
            bot.Lock(i+.7f,0);
            seen[int(bot.Attack())]=true;
            assert(bot.Damage()==(bot.Attack()==Attack::Pulse?24.f:bot.Attack()==Attack::Laser?30.f:36.f));
            assert(bot.Covers(i+.7f,0));
            assert(!bot.Covers(i+1.2f,1));
            assert(bot.Covers(i+.25f,0)==(bot.Attack()!=Attack::Drop));
            assert(bot.Covers(i+.7f,.22f)==(bot.Attack()!=Attack::Laser));
        }
        assert(seen[0] && seen[1] && seen[2]);
        assert(world.m_Residents.size()>=2);
        auto& a=world.m_Residents[0];auto& b=world.m_Residents[1];
        for(auto kind:{Attack::Pulse,Attack::Laser,Attack::Drop}) {
            auto bot=front;
            bot.disabled=false;bot.health=100;bot.patrol=kind!=Attack::Pulse;bot.offset=0;
            for(int i=0;i<=3;++i) {bot.home={x+i,y};if(bot.Attack()==kind) break;}
            assert(bot.Attack()==kind);
            const float start=float(bot.home[0]),mark=start+.6f;
            bot.target=PrototypeWorld::PlayerTarget;bot.timer=.1f;bot.state=State::Windup;
            bot.Lock(mark,y);
            world.m_Health=100;world.m_PlayerX=start+10;world.m_PlayerY=float(y);
            for(auto npc:{&a,&b}) {
                npc->wasPlayer=false;npc->health=100;npc->interior={};
                npc->worldX=mark;npc->worldY=float(y);npc->machineRecovery=1;
            }
            world.UpdateSupplyGuard(bot,.1f);
            assert(bot.state==State::Recovering && bot.flash>0 && world.m_Health==100);
            if(kind==Attack::Drop) assert(a.health==64 && b.health==64);
            else assert(a.health==100 && b.health==100);
            world.m_PlayerX=mark;
            world.UpdateSupplyGuard(bot,.19f);
            if(kind==Attack::Pulse) assert(world.m_Health==76 && a.health==76 && b.health==76);
            if(kind==Attack::Laser) assert(world.m_Health<100 && world.m_Health>70);
            b.worldX=start+10;
            const float escaped=b.health;
            world.UpdateSupplyGuard(bot,.5f);
            assert(b.health==escaped);
            assert(fabsf(100-a.health-bot.Damage())<.001f);
            assert(fabsf(world.m_Health-(kind==Attack::Laser?70.f:kind==Attack::Pulse?76.f:100.f))<.001f);
            front=bot;front.state=State::Windup;front.timer=.1f;
            world.BlockSupplyGuard();
            assert(front.state==State::Recovering && front.flash==0);
        }
        std::cout<<"PASS: pulse, laser and drop footprints, locked target and block"<<std::endl;
        std::cout<<"PASS: mouse stance, unarmed rejection, auto reload, manual direction, miss, first contact, stagger, collapse"<<std::endl;
    }
    static void RemovePopulationFlag(std::string& data) {
        const auto start=data.find(' ',data.find(' ')+1)+1;
        assert(data.at(start)=='0' || data.at(start)=='1');
        assert(data.at(start+1)==' ');
        data.erase(start,2);
    }
    static std::wstring SaveFixturePath() {
        wchar_t directory[MAX_PATH]={},file[MAX_PATH]={};
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"ras",0,file));
        return file;
    }
    static void WriteOlderSave(const std::wstring& path,int version,bool worn=true) {
        std::ifstream saved(path,std::ios::binary);
        std::string header;
        std::getline(saved,header);
        std::string payload((std::istreambuf_iterator<char>(saved)),{});
        saved.close();
        const auto homeLayout=payload.rfind("\nHOME_LAYOUT ");
        const auto oreOrders=payload.rfind("\nORE_ORDERS ");
        const auto tradeOffer=payload.rfind("\nBARTER_OFFER ");
        const auto homeVisits=payload.rfind("\nHOME_VISITS ");
        const auto succession=payload.rfind("\nSUCCESSION ");
        const auto power=payload.rfind("\nPOWER_SYSTEMS ");
        const auto farming=payload.rfind("\nFARMING ");
        const auto threats=payload.rfind("\nRESIDENT_THREATS ");
        const auto survival=payload.rfind("\nPLAYER_SURVIVAL ");
        const auto loot=payload.rfind("\nLOOT_INVENTORY ");
        const auto backpack=payload.rfind("\nBACKPACK ");
        const auto end=version>=56?payload.rfind("\nTRANSIT "):version==55?payload.rfind("\nCONTAINERS "):version==54?payload.rfind("\nLOTS "):version==53?payload.rfind("\nDETAILS "):version==52?payload.rfind("\nLIFE_LOG "):version==51?payload.rfind("\nCITY_HISTORY "):version==50?payload.rfind("\nLOANS "):version==49?payload.rfind("\nINTERRUPTED "):version==48?payload.rfind("\nPROPERTY "):version==47?payload.rfind("\nEXPOSURE "):version==46?payload.rfind("\nRESIDENT_HEALTH "):version==45?payload.rfind("\nCLOTHING "):version==44?payload.rfind("\nWELLBEING "):version==43?payload.rfind("\nGEAR "):version==42?payload.rfind("\nHOUSEHOLD "):version==41?payload.rfind("\nJOBS "):version==40?payload.rfind("\nMACHINES "):version==39?payload.rfind("\nREST "):version==38?payload.rfind("\nSOCIAL "):version==37?payload.rfind("\nROOM_SUPPLIES "):version==36?homeLayout:version==35?oreOrders:version==34?tradeOffer:version==33?homeVisits:version==32?succession:version==31?power:version==30?farming:version==29?threats:version==28?survival:version==27?loot:version==26?backpack:
            payload.rfind(version==25?"\nNEIGHBORHOOD_WATER ":version==24?"\nRESIDENT_SUPPLIES ":"\nRESIDENT_REST ");
        assert(end!=std::string::npos && (version!=23 || backpack!=std::string::npos));
        const auto legacyBackpack=version==23?payload.substr(backpack,
            loot==std::string::npos?loot:loot-backpack):std::string{};
        payload.resize(end);
        // v24..56 had only Awake, Returning, Entering and Sleeping. A fixture
        // made by truncating a modern session must use their actual enum.
        if(version>=24 && version<=56) {
            const auto start=payload.find("\nRESIDENT_REST ");
            const auto stop=payload.find('\n',start+1);
            assert(start!=std::string::npos);
            std::istringstream in(payload.substr(start+1,stop-start-1));
            std::string label,age;
            int state;
            in>>label;
            std::string old="\nRESIDENT_REST ";
            while(in>>age>>state)
                old+=age+" "+std::to_string(state>int(PrototypeWorld::ResidentRest::Sleeping)?0:state)+" ";
            payload.replace(start,stop==std::string::npos?stop:stop-start,old);
        }
        if(version==22) payload+=worn?"\nBACKPACK 1 ":"\nBACKPACK 0 ";
        if(version==23) payload+=legacyBackpack;
        uint32_t hash=2166136261u;
        for(unsigned char c:payload) hash=(hash^c)*16777619u;
        std::ofstream fixture(path,std::ios::binary);
        fixture<<"REASCEND-"<<version<<' '<<hash<<'\n'<<payload;
        assert(fixture.good());
    }
    static void CheckLayoutSave() {
        constexpr unsigned seed=20260915;
        const std::wstring path=SaveFixturePath();
        size_t legacyCount=0;
        int locker=0,x=0,y=0;
        {
            PrototypeWorld old(nullptr,1280,720,seed,WorldContent::LayoutVersion::Original,false);
            legacyCount=old.m_Buildings.size();
            locker=int(old.m_Facilities.size()+legacyCount-1);
            x=old.m_Buildings.back().x;y=old.m_Buildings.back().y;
            old.m_PlayerLockers[locker][0]=7;
            old.m_Buildings.back().inspected=true;
            assert(old.SaveGame(path));
        }
        // Version 11 begins with the seed immediately followed by player data.
        {
            std::ifstream input(path,std::ios::binary);
            std::string header,data;
            std::getline(input,header);std::getline(input,data);input.close();
            RemovePopulationFlag(data);
            const std::string prefix=std::to_string(seed)+" 0 ";
            assert(data.compare(0,prefix.size(),prefix)==0);
            data.erase(prefix.size()-2,2);
            uint32_t checksum=2166136261u;
            for(unsigned char c:data) checksum=(checksum^c)*16777619u;
            std::ofstream(path,std::ios::binary)<<"REASCEND-11 "<<checksum<<'\n'<<data;
        }
        for(int reload=0;reload<2;++reload) {
            auto old=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(old && !old->CompactLayout() && old->m_Buildings.size()==legacyCount);
            assert(old->m_Buildings.back().inspected && old->m_Buildings.back().x==x && old->m_Buildings.back().y==y);
            assert(old->m_PlayerLockers.at(locker)[0]==7);
            if(reload==0) assert(old->SaveGame(path));
        }
        for(int version:{12,13,14,15,16}) {
            const auto layout=static_cast<WorldContent::LayoutVersion>((std::min)(4,version-11));
            const int retired=TypeId(version==12?FacilityType::SharedResidence:version==13?FacilityType::TradeMarket:FacilityType::DetachedResidence);
            int index=-1;
            {
                PrototypeWorld previous(nullptr,1280,720,seed,layout,false);
                for(int i=0;i<int(previous.m_Buildings.size());++i)
                    if(previous.m_Buildings[i].appearance==retired) {index=i;break;}
                assert(index>=0);
                if(version==14) {
                    assert(previous.PlayableExtentX()==847 && previous.PlayableExtentY()==867);
                    assert(previous.m_Facilities.size()+previous.m_Buildings.size()==5122);
                    assert(std::any_of(previous.m_Facilities.begin(),previous.m_Facilities.end(),[](const auto& f) {
                        return f.type==TypeId(FacilityType::NationalArchive);
                    }));
                }
                previous.m_Buildings[index].inspected=true;
                previous.m_CityWorkshops[previous.m_StartCity].stage=PrototypeWorld::WorkshopStage::Powered;
                previous.m_CityWorkshops[previous.m_StartCity].heard=true;
                assert(previous.SaveGame(path));
            }
            {
                std::ifstream input(path,std::ios::binary);
                std::string header,data;
                std::getline(input,header); std::getline(input,data);
                RemovePopulationFlag(data);
                if(version==16) { std::string regions; std::getline(input,regions); data+="\n"+regions; }
                input.close();
                uint32_t hash=2166136261u;
                for(unsigned char c:data) hash=(hash^c)*16777619u;
                std::ofstream file(path,std::ios::binary);
                file<<"REASCEND-"<<version<<" "<<hash<<"\n"<<data;
                assert(file.good());
            }
            for(int load=0;load<2;++load) {
                auto previous=PrototypeWorld::LoadGame(path,nullptr,1280,720);
                assert(previous && previous->m_Layout==layout && previous->m_Residents.size()>previous->m_OriginalResidents && previous->m_Guards.size()>87);
                for(int city=0;city<10;++city) {
                    const auto& shop=previous->m_CityWorkshops[city];
                    assert(shop.heard==(city==previous->m_StartCity));
                    assert(shop.stage==(city==previous->m_StartCity?PrototypeWorld::WorkshopStage::Powered:PrototypeWorld::WorkshopStage::Idle));
                }
                const auto& parcel=previous->m_Buildings.at(index);
                assert(parcel.appearance==retired && parcel.inspected);
                if(load==0) assert(previous->SaveGame(path));
            }
        }
        // Format 19 refers to the street-front layout that preceded the shorter blocks.
        int previousX,previousY;
        {
            PrototypeWorld previous(nullptr,1280,720,seed,WorldContent::LayoutVersion::StreetFronts);
            auto& parcel=previous.m_Buildings.back();
            previousX=parcel.x;previousY=parcel.y;parcel.inspected=true;
            assert(previous.SaveGame(path));
            WriteOlderSave(path,19);
        }
        auto streetSave=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(streetSave && streetSave->m_Layout==WorldContent::LayoutVersion::StreetFronts);
        const auto& last=streetSave->m_Buildings.back();
        assert(last.x==previousX && last.y==previousY && last.inspected);
        streetSave.reset();
        int previousModel=0;
        {
            PrototypeWorld previous(nullptr,1280,720,seed,WorldContent::LayoutVersion::NeighborhoodBlocks);
            auto& parcel=previous.m_Buildings.back();
            previousX=parcel.x;previousY=parcel.y;previousModel=parcel.model;parcel.inspected=true;
            assert(previous.SaveGame(path));
            WriteOlderSave(path,20);
        }
        auto neighborhoodSave=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(neighborhoodSave && neighborhoodSave->m_Layout==WorldContent::LayoutVersion::NeighborhoodBlocks);
        const auto& savedLot=neighborhoodSave->m_Buildings.back();
        assert(savedLot.x==previousX && savedLot.y==previousY && savedLot.model==previousModel && savedLot.inspected);
        neighborhoodSave.reset();
        PrototypeWorld current(nullptr,1280,720,seed);
        assert(current.CompactLayout() && current.m_Buildings.size()<legacyCount);
        const auto market=std::find_if(current.m_Facilities.begin(),current.m_Facilities.end(),
            [](const PrototypeWorld::Facility& f){return f.formerMarket;});
        assert(market!=current.m_Facilities.end() && market->type==TypeId(FacilityType::DailySupplyShop));
        const int shop=int(market-current.m_Facilities.begin());
        StandAtFacility(current,shop);
        current.InspectFacility();
        assert(market->inspected && current.GetDialogueText().find(L"장부")!=std::wstring::npos);
        current.StudyFacility();
        assert(market->studied && current.GetDialogueText().find(L"장부")!=std::wstring::npos);
        current.GatherResource();
        assert(current.m_Resources[5]==2 && market->stock.resourceTaken==2);
        assert(current.SaveGame(path));
        auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Facilities.at(shop).formerMarket && restored->m_Facilities[shop].studied);
        assert(restored->m_Resources[5]==2 && restored->m_Facilities[shop].stock.resourceTaken==2);
        auto study=[&](FacilityType type,const wchar_t* record,int resource) {
            const auto it=std::find_if(current.m_Facilities.begin(),current.m_Facilities.end(),
                [=](const auto& f){return f.type==TypeId(type);});
            assert(it!=current.m_Facilities.end());
            StandAtFacility(current,int(it-current.m_Facilities.begin()));
            current.InspectFacility();
            current.StudyFacility();
            assert(it->studied && Text(current).find(record)!=std::wstring::npos);
            if(resource>=0) {
                for(int tick=0;tick<4;++tick) current.Update(.25f);
                const int before=current.m_Resources[resource];
                current.GatherResource();
                assert(current.m_Resources[resource]>before);
            }
        };
        study(FacilityType::EducationArchive,L"기록실",14);
        study(FacilityType::HealthCenter,L"약품 보관실",9);
        study(FacilityType::FabricationRepairWorkshop,L"작물 보관 상자",-1);
        study(FacilityType::TelecomExchangeControlStation,L"송출실",10);
        assert(current.m_KnowsEnglish && current.m_KnowsMorse);
        assert(current.SaveGame(path));
        restored.reset();
        restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_KnowsEnglish && restored->m_KnowsMorse && restored->m_Knowledge[3]>0);
        DeleteFileW(path.c_str());
        // Validate the payload and its fields independently of disk corruption.
        assert(current.SaveGame(path));
        std::ifstream saved(path,std::ios::binary);
        std::string header;
        std::getline(saved,header);
        const std::string contents((std::istreambuf_iterator<char>(saved)),{});
        saved.close();
        const auto writeFixture=[&](const std::string& data,bool validChecksum) {
            uint32_t hash=2166136261u;
            for(unsigned char c:data) hash=(hash^c)*16777619u;
            std::ofstream(path,std::ios::binary)<<header.substr(0,header.find(' ')+1)<<(validChecksum?hash:hash^1u)<<'\n'<<data;
            assert(!PrototypeWorld::LoadGame(path,nullptr,1280,720));
        };
        writeFixture(contents,false);
        const auto meals=contents.rfind("\nMEALS ");
        assert(meals!=std::string::npos);
        writeFixture(contents.substr(0,meals),true);
        auto invalid=contents;
        invalid.replace(meals+7,1,"3");
        writeFixture(invalid,true);
        DeleteFileW(path.c_str());
        std::cout<<"PASS legacy layout: "<<legacyCount<<" ordinary buildings, "
                 <<current.m_Buildings.size()<<" compact, "<<current.m_Facilities.size()
                 <<" fixed sites; version 11 locker and address survived two loads\n";
    }
    static void StandAtFacility(PrototypeWorld& world,int facility)
    {
        const auto& site=world.m_Facilities[facility];
        const auto approach=WorldContent::FacilityAccessOffset(site.type);
        world.m_PlayerX=float(site.x+approach.x);
        world.m_PlayerY=float(site.y+approach.y);
        assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
        assert(world.FindNearbyFacility()==facility);
    }
    static void VisitResident(PrototypeWorld& world,int i)
    {
        const auto& npc=world.m_Residents[i];
        world.m_CameraX=world.m_PlayerX=npc.worldX;world.m_CameraY=world.m_PlayerY=npc.worldY;
        world.m_Interior=npc.interior;world.m_PlayerFloor=npc.floor;world.m_PlayerElevation=npc.elevation;
        world.m_SceneGraph.Cull(npc.worldX,npc.worldY,16,1);
        assert(world.FindNearbyResident()==i);
    }
    static std::wstring ResidentDisplayName(int id)
    {
        wchar_t value[32]{};
        int length=MultiByteToWideChar(CP_UTF8,0,PrototypeWorld::ResidentGivenName(id),-1,value,32);
        assert(length>1);
        return value;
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
            const auto& shown=page;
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
        const float time=metres/WorldContent::TilesToMetres(PlayerMotion::WalkSpeed)+
            PlayerMotion::AccelerationResponse-PlayerMotion::BrakingResponse;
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
        // A route ends at the point where the player finishes braking.
        for(int i=0;i<8 && world.m_PlayerVelocity.Speed()>0.f;++i) {
            const float before=world.m_PlayerElevation;
            world.Update(.05f);
            heightChange=(std::max)(heightChange,std::abs(world.m_PlayerElevation-before));
        }
        assert(world.m_PlayerVelocity.Speed()==0.f);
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
    static void BesideHomeBed(PrototypeWorld& world,const PrototypeWorld::InteriorTarget& house)
    {
        world.m_Interior=house;
        world.m_PlayerFloor=0;
        world.m_PlayerUsesBuildingSurface=true;
        CameraProjection::Point feet;
        assert(world.FindBedApproach(feet));
        const auto at=DoorWorldPosition(house,feet.x,feet.y);
        world.m_PlayerX=at[0];world.m_PlayerY=at[1];world.m_PlayerElevation=feet.z;
        const int index=world.NearbyRestFurniture();
        assert(index>=0 && world.CanReachFurniture(index,1.5f));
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
                // Occupied homes can open independently as residents return.
                if(int(i)!=entrance.index && other.model==entrance.model &&
                   world.HomeResident(int(world.m_Facilities.size()+i))<0) {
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

        world.InspectFacility();
        assert(world.IsInspectionPanel());
        if(!entrance.facility) {
            auto& parcel=world.m_Buildings[entrance.index];
            const auto rule=world.ResourceFor(parcel.appearance);
            assert(parcel.inspected && rule.item>=0 && !rule.tool);
            const int before=world.m_Resources[rule.item];
            world.m_WorldSeconds+=2.f;
            world.m_Stamina=100;
            const auto& supplies=world.RoomSupplies();
            assert(supplies.size()>1 && supplies[1].harvest);
            const float x=world.m_PlayerX,y=world.m_PlayerY,z=world.m_PlayerElevation;
            world.m_PlayerX=supplies[1].x;world.m_PlayerY=supplies[1].y;
            world.m_PlayerElevation=supplies[1].feet.z;
            world.GatherResource();
            world.m_PlayerX=x;world.m_PlayerY=y;world.m_PlayerElevation=z;
            assert(parcel.stock.resourceTaken==rule.amount && world.m_Resources[rule.item]==before+rule.amount);
            for(const auto& other:world.m_Buildings)
                if(&other!=&parcel && other.appearance==parcel.appearance) assert(!other.stock.resourceTaken);
            world.StudyFacility();
            assert(parcel.studied);
            // Visit ordinary workshops in two districts and carry goods across the boundary.
            int first=-1,second=-1;
            for(int i=0;i<int(world.m_Buildings.size());++i) {
                const auto& building=world.m_Buildings[i];
                if(building.appearance!=WorldContent::TypeId(WorldContent::FacilityType::FabricationRepairWorkshop)) continue;
                if(first<0) first=i;
                else if(building.district!=world.m_Buildings[first].district) {second=i;break;}
            }
            assert(second>=0);
            const auto bag=world.m_Resources;
            world.m_Resources.fill(0);
            world.m_Resources[0]=3;
            const auto interior=world.m_Interior;
            world.m_Interior.index=first;
            const int d=world.CurrentWorkSite();
            const int stock=world.m_PlayerLockers[d][0];
            world.StoreResources();
            assert(world.ResourceLoad()==0 && world.m_PlayerLockers[d][0]==stock+3);
            world.m_Interior.index=second;
            const int otherDistrict=world.CurrentWorkSite();
            const auto otherStock=world.m_PlayerLockers[otherDistrict];
            world.StoreResources();
            assert(world.m_PlayerLockers[d][0]==stock+3 && world.m_Resources[0]==otherStock[0]);
            world.m_Interior=interior;
            world.m_Resources=bag;
            wchar_t directory[MAX_PATH],name[MAX_PATH];
            assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"bld",0,name));
            world.m_Fatigue=40.f;
            world.DismissDialogue(); // Close locker panel before resting.
            BesideHomeBed(world,entrance);
            world.ToggleSleep();
            assert(world.IsSleeping());
            world.Update(.2f);
            assert(world.m_Fatigue<40.f);
            assert(world.SaveGame(name));
            auto resumed=PrototypeWorld::LoadGame(name,nullptr,1280,720);
            assert(resumed && resumed->m_Buildings[entrance.index].stock.resourceTaken==rule.amount &&
                   resumed->m_Buildings[entrance.index].studied && resumed->m_PlayerLockers==world.m_PlayerLockers && resumed->IsSleeping() && resumed->m_Fatigue==world.m_Fatigue);
            world.ToggleSleep();
            world.m_PlayerX=x;world.m_PlayerY=y;world.m_PlayerElevation=z;
            DeleteFileW(name);
        } else assert(world.FindNearbyFacility()==entrance.index && world.m_Facilities[entrance.index].inspected);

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
            // Isolate line-of-sight from earlier conversations' repeat cooldown.
            speaker.social={};
            speaker.interior=entrance;
            speaker.floor=world.m_PlayerFloor;
            speaker.elevation=world.m_PlayerElevation;
            placeSpeaker(savedPlayer.x+.4f,savedPlayer.y);
            const int beforeTalk=world.m_NpcConversationCount;
            speaker.relationship=-50;
            world.Interact();
            assert(world.m_NpcConversationCount==beforeTalk && speaker.relationship==-50);
            speaker.relationship=0;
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
            if(model==0) {
                const auto entry=ModularBuildings::MainEntry(model).position;
                const auto at=DoorWorldPosition(entrance,entry.x,entry.y+.65f);
                world.m_Interior=entrance;
                world.m_PlayerX=at[0];world.m_PlayerY=at[1];world.m_PlayerElevation=entry.z;
                const auto bag=world.m_BackpackState;
                const auto ground=world.m_BackpackGround;
                world.m_BackpackGround={at[0],at[1],entry.z,0,true,entrance};
                world.m_BackpackState=PrototypeWorld::BackpackState::Grounded;
                assert(world.BackpackWithinReach() && world.AtInteriorDoor());
                const auto before=world.GetFrameProfilePositions();
                for(bool open:{true,false}) {
                    assert(world.GetInteractionPrompt().find(open?L"E 문 열기":L"E 문 닫기")!=std::wstring::npos);
                    world.ContextAction();
                    assert(world.BackpackWithinReach());
                    for(int step=0;step<40;++step) world.AdvanceDoors(.05f);
                    assert(world.DoorPose(facility,index)==(open?1.f:0.f));
                    assert(world.GetFrameProfilePositions()==before);
                }
                world.m_BackpackGround=ground;
                world.m_BackpackState=bag;
                world.m_Interior={};world.m_PlayerElevation=0.f;
            }
            return true;
        };
        bool checkedBuilding=false,checkedFacility=false;
        for(size_t i=0;i<world.m_Buildings.size() && !checkedBuilding;++i) {
            const auto& b=world.m_Buildings[i];
            const int model=b.model;
            if(b.facingY==-1 || model!=0 || world.HomeResident(int(world.m_Facilities.size()+i))>=0) continue;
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
        std::array<bool,ModularBuildings::ModelCount> reached={};
        std::array<int,ModularBuildings::ModelCount> attempts={};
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
            check({b.model,b.x,b.y,b.facingX,b.facingY,int(i),false});
        }
        for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
            const int model=ModularBuildings::ForFacility(type);
            const bool active=WorldContent::SiteAvailable(type,world.m_Layout);
            if(active && !reached[model]) std::cerr<<"Unreachable placed doorway: "<<ModularBuildings::DefinitionAt(model).slug<<'\n';
            assert(reached[model]==active);
        }
        assert(reached[ModularBuildings::NeighborhoodShop] && reached[ModularBuildings::NeighborhoodTextile]);
        std::cout<<"PASS: entrance and return for all 35 current building types and both neighborhood storefronts\n";
    }
    static void WalkTile(PrototypeWorld& w,const PrototypeWorld::WalkTile& tile,bool run=false,bool guardOnReturn=true)
    {
        const float dx=tile[0]-w.m_PlayerX,dy=tile[1]-w.m_PlayerY;
        const float distance=std::hypot(dx,dy);
        if(distance<.003f) return;
        assert(distance<1.01f && (std::fabs(dx)<.003f || std::fabs(dy)<.003f));
        const int x=std::lround(dx),y=std::lround(dy);
        w.SetMoveKey(0,x-y<0); w.SetMoveKey(1,x-y>0);
        w.SetMoveKey(2,x+y>0); w.SetMoveKey(3,x+y<0);
        w.SetRunKey(run);
        // Release the movement key before the centre. Account for acceleration,
        // exhaustion and coasting without moving the actor by test-only teleport.
        for(int i=0;i<80;++i) {
            if(run && guardOnReturn) w.BlockSupplyGuard();
            const float remaining=(tile[0]-w.m_PlayerX)*x+(tile[1]-w.m_PlayerY)*y;
            const float speed=w.m_PlayerVelocity.x*x+w.m_PlayerVelocity.y*y;
            const float left=remaining-speed*PlayerMotion::BrakingResponse;
            if(left<=.0005f) break;
            w.Update((std::min)(.20f,left/(run?PlayerMotion::RunSpeed:PlayerMotion::WalkSpeed)));
        }
        for(int k=0;k<4;++k) w.SetMoveKey(k,false);
        w.SetRunKey(false);
        w.Update(.32f);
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
    static void CheckOrdinaryWorkshop()
    {
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        int parcelIndex=-1;
        float nearest=1e30f;
        for(int i=0;i<int(world->m_Buildings.size());++i) {
            const auto& b=world->m_Buildings[i];
            if(b.appearance!=TypeId(FacilityType::FabricationRepairWorkshop) ||
               world->MonitoringCityForDistrict(b.district)!=world->m_StartCity) continue;
            const float distance=std::hypot(b.x-world->m_StartX,b.y-world->m_StartY);
            if(distance<nearest) { nearest=distance; parcelIndex=i; }
        }
        assert(parcelIndex>=0);
        const auto& b=world->m_Buildings[parcelIndex];
        const int district=b.district, worker=world->m_LocalWorker;
        const int id=int(world->m_Facilities.size())+parcelIndex;
        const auto door=world->GetWorkSite(id).access;
        const int starter=world->m_LocalWorkshop;
        StandAtFacility(*world,starter);
        world->InspectFacility();
        world->StudyFacility();
        world->m_Resources[0]=4;
        world->CraftCropCrate();
        wchar_t directory[MAX_PATH],path[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"ord",0,path));
        world->m_Interior={b.model,
            b.x,b.y,b.facingX,b.facingY,parcelIndex,false};
        world->InspectFacility();
        world->StudyFacility();
        world->m_Resources[0]=4;
        world->CraftCropCrate();
        assert(b.crateCount==1 && world->m_CrateWorkshop==id && !world->m_Resources[0]);
        world->m_Resources[5]=2;
        world->UseCropCrate();
        assert(b.storedCrops==2);
        world->SelectProductionCrate();
        assert(world->m_CrateWorkshop==id && world->m_Facilities[starter].storedCrops==0);
        world->m_Interior={};
        auto& npc=world->m_Residents[worker];
        npc.worldX=world->m_PlayerX=float(door[0]);
        npc.worldY=world->m_PlayerY=float(door[1]);
        world->m_SceneGraph.FindActor(world->m_ResidentActors[worker])->SetPosition(npc.worldX,npc.worldY);
        world->m_SceneGraph.Cull(npc.worldX,npc.worldY,16,1);
        world->TeachCropCrate();
        assert(npc.crateOrderPending && npc.crateWorkshop==id);
        // Exercise a manual handover when no site has wood the resident can collect.
        for(const int sourceId:world->m_ResidentSupplySites[ItemArt::Wood]) {
            const auto source=world->GetWorkSite(sourceId);
            source.stock.resourceTaken=world->ResourceFor(source.type).stock;
        }
        npc.rethinkAt=0.f;
        world->Update(.1f);
        assert(b.crateCount==1 && npc.crateOrderPending);
        assert(world->SaveGame(path));
        world.reset();
        world=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(world && world->m_Residents[worker].crateWorkshop==id && world->m_CrateWorkshop==id);
        auto& parcel=world->m_Buildings[parcelIndex];
        world->m_Resources[0]=4;
        world->m_Interior={parcel.model,
            parcel.x,parcel.y,parcel.facingX,parcel.facingY,parcelIndex,false};
        world->StoreResources();
        assert(world->m_PlayerLockers[id][0]==4);
        for(int i=0;i<65;++i) world->Update(.2f);
        assert(parcel.crateCount==1 && world->m_Residents[worker].crateOrderPending);
        world->StoreResources();
        world->m_Interior={};
        const auto& resident=world->m_Residents[worker];
        world->m_PlayerX=resident.worldX;world->m_PlayerY=resident.worldY;
        world->m_SceneGraph.Cull(resident.worldX,resident.worldY,16,1);
        for(int n=0;n<4;++n) world->HelpResident();
        auto& guard=world->m_Guards.front();
        const auto savedGuard=guard;
        guard.home=door; guard.offset=0.f;
        assert(!world->WorkshopSafe(id));
        guard.disabled=true;
        assert(world->WorkshopSafe(id));
        guard=savedGuard;
        for(int i=0;i<500 && resident.jobProgress==0.f;++i) world->Update(.2f);
        assert(resident.jobSite==id && resident.jobTask==PrototypeWorld::MakeCrate && resident.jobProgress>0.f);
        assert(resident.interior.index==parcelIndex && !resident.interior.facility && resident.floor==0);
        assert(resident.crateOrderPending && resident.belongings[0]==4 && !resident.personalCrates);
        const auto point=world->InteriorLocalPosition(world->HomeEntrance(id),resident.worldX,resident.worldY,resident.elevation);
        const auto bench=world->WorkshopBench(parcel.model);
        assert(std::hypot(point.x-bench.x,point.y-bench.y)<1.3f);
        assert(world->SaveGame(path));
        {
            auto reloaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(reloaded);
            auto& working=reloaded->m_Residents[worker];
            assert(working.jobSite==id && working.jobProgress==resident.jobProgress);
            working.machineRecovery=.75f;
            reloaded->Update(.2f);
            assert(working.jobProgress==resident.jobProgress && working.belongings[0]==4);
            for(int i=0;i<100 && working.jobSite>=0;++i) reloaded->Update(.2f);
            assert(working.personalCrates==1 && working.jobSite<0 && working.interior.model<0 && !working.belongings[0]);
        }
        WriteOlderSave(path,41);
        {
            auto legacy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(legacy);
            const auto& actor=legacy->m_Residents[worker];
            assert(actor.jobSite==-1 && actor.jobProgress==0.f && actor.crateOrderPending);
            for(int i=0;i<100 && actor.crateOrderPending;++i) legacy->Update(.2f);
            assert(actor.personalCrates==1 && !actor.belongings[ItemArt::Wood]);
        }
        for(int i=0;i<20 && !resident.personalCrates;++i) world->Update(.2f);
        assert(parcel.crateCount==1 && resident.personalCrates==1 && !resident.crateOrderPending && !resident.belongings[0]);
        assert(world->SaveGame(path));
        world.reset();
        world=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(world && world->m_Residents[worker].personalCrates==1 && world->m_Buildings[parcelIndex].storedCrops==2);
        DeleteFileW(path);
        std::cout<<"PASS: private workshop, separate player and resident crates, personal order and reload"<<std::endl;
    }

    static void CheckPoweredWorkshop(uint32_t seed,bool partsFirst)
    {
        using Stage=PrototypeWorld::WorkshopStage;
        wchar_t directory[MAX_PATH], name[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"pwr",0,name));
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,seed);
        const int shop=w->m_LocalWorkshop, worker=w->m_LocalWorker;
        auto reload=[&] {
            assert(w->SaveGame(name));
            w.reset();
            w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
            assert(w);
        };
        auto enter=[&](int index) {
            StandAtFacility(*w,index);
            w->m_SceneGraph.Cull(w->m_PlayerX,w->m_PlayerY,16,1);
        };
        auto findSource=[&](int item) {
            for(int i=0;i<int(w->m_Facilities.size());++i) {
                const auto& site=w->m_Facilities[i];
                if(w->ResourceFor(site.type).item!=item) continue;
                const auto access=WorldContent::FacilityAccessOffset(site.type);
                w->m_PlayerX=float(site.x+access.x); w->m_PlayerY=float(site.y+access.y);
                if(w->CanWalk(w->m_PlayerX,w->m_PlayerY) && w->FindNearbyFacility()==i) return i;
            }
            assert(false); return -1;
        };
        auto gather=[&](int item,int count) {
            enter(findSource(item));
            w->InspectFacility();
            assert(!w->ResourceFor(w->m_Facilities[w->FindNearbyFacility()].type).tool);
            while(w->m_Resources[item]<count) {
                for(int t=0;t<5;++t) w->Update(.25f);
                const int before=w->m_Resources[item];
                w->GatherResource();
                assert(w->m_Resources[item]>before);
            }
        };
        const int mine=findSource(3);
        enter(mine); w->InspectFacility(); w->DrillBedrock();
        assert(!w->m_Facilities[mine].bedrockMined && !w->m_Resources[3]);
        auto supply=[&] {
            gather(2,2); gather(11,2); gather(10,1);
            if(partsFirst) gather(16,1);
            const auto& workerNpc=w->m_Residents[worker];
            w->m_PlayerX=workerNpc.worldX;w->m_PlayerY=workerNpc.worldY;
            w->m_SceneGraph.Cull(w->m_PlayerX,w->m_PlayerY,16,1);
            w->HelpResident(true);w->HelpResident(true);
            enter(shop); w->StoreResources();
        };
        auto research=[&] {
            enter(shop); w->StudyFacility(); w->InspectFacility(); w->PioneerKnowledge();
            assert(w->m_PlayerDiscovery==1);
            const auto& npc=w->m_Residents[worker];
            w->m_PlayerX=npc.worldX; w->m_PlayerY=npc.worldY;
            w->m_SceneGraph.Cull(w->m_PlayerX,w->m_PlayerY,16,1);
            w->ShareKnowledge();
            assert(w->m_PublicKnowledge==1);
        };
        enter(shop); w->OperatePoweredWorkshop();
        if(partsFirst) supply(); else research();
        reload();
        for(int i=0;i<60;++i) w->Update(.25f);
        assert(w->m_CityWorkshops[w->m_StartCity].stage==Stage::ShaftOrdered);
        if(partsFirst) research(); else supply();
        const auto original=w->m_PlayerLockers[shop];
        const auto parts=w->m_Residents[worker].belongings;
        auto waitFor=[&](Stage stage) {
            for(int i=0;i<1200 && w->m_CityWorkshops[w->m_StartCity].stage!=stage;++i) w->Update(.25f);
            if(w->m_CityWorkshops[w->m_StartCity].stage!=stage) {
                const auto& person=w->m_Residents[worker];
                std::cerr<<"Workshop seed "<<seed<<" expected "<<int(stage)<<" actual "<<int(w->m_CityWorkshops[w->m_StartCity].stage)
                    <<" worker "<<worker<<" at "<<person.worldX<<","<<person.worldY<<" job "<<person.jobSite
                    <<" route "<<person.workRoute.size()<<" goal "<<person.goalX<<","<<person.goalY
                    <<" hydration "<<person.hydration<<" fatigue "<<person.fatigue<<" status "<<w->ResidentTaskNote(worker)<<std::endl;
            }
            assert(w->m_CityWorkshops[w->m_StartCity].stage==stage && w->m_Residents[worker].personalKnowledge>0);
        };
        waitFor(Stage::ShaftReady);
        assert(w->m_Residents[worker].belongings[2]==parts[2]-1 && w->m_Residents[worker].belongings[11]==parts[11]-1);
        reload(); enter(shop);
        if(!partsFirst) {
            w->OperatePoweredWorkshop();
            assert(w->m_CityWorkshops[w->m_StartCity].stage==Stage::ShaftReady && w->m_PlayerLockers[shop][10]==original[10]);
            gather(16,1); enter(shop); w->StoreResources();
        }
        const int cells=w->m_PlayerLockers[shop][16];
        w->OperatePoweredWorkshop(); w->OperatePoweredWorkshop();
        assert(w->m_CityWorkshops[w->m_StartCity].stage==Stage::Powered && w->m_PlayerLockers[shop][10]==original[10]-1 &&
               w->m_PlayerLockers[shop][16]==cells-1);
        enter(mine); w->DrillBedrock();
        assert(!w->m_Resources[3]);
        waitFor(Stage::DrillReady);
        assert(w->m_Residents[worker].belongings[2]==parts[2]-2 && w->m_Residents[worker].belongings[11]==parts[11]-2);
        enter(shop); w->OperatePoweredWorkshop();
        reload(); enter(mine);
        assert(w->m_CityWorkshops[w->m_StartCity].stage==Stage::DrillCollected && !w->m_HasGatheringTool);
        w->GatherResource();
        assert(!w->m_Resources[3]);
        w->DrillBedrock();
        const int ore=w->ResourceFor(w->m_Facilities[mine].type).amount;
        assert(w->m_Facilities[mine].bedrockMined && w->m_Resources[3]==ore && !w->m_Facilities[mine].stock.resourceTaken);
        reload();
        for(int t=0;t<5;++t) w->Update(.25f);
        w->DrillBedrock();
        assert(w->m_Resources[3]==ore && w->m_Facilities[mine].bedrockMined);
        DeleteFileW(name);
        std::cout<<"PASS: powered workshop, resident-built drill and bedrock, seed "<<seed
                 <<(partsFirst?" parts first":" knowledge first")<<std::endl;
    }

    static void CheckPlayerIndustry()
    {
        using Stage=PrototypeWorld::WorkshopStage;
        using WorldContent::FacilityType;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int city=w->m_StartCity, shop=w->m_LocalWorkshop;
        const int worker=w->m_LocalWorker;
        auto facilityOf=[&](FacilityType type) {
            const auto& facilities=w->m_Facilities;
            const auto found=std::find_if(facilities.begin(),facilities.end(),[&](const auto& f) {
                return f.type==TypeId(type);
            });
            assert(found!=facilities.end());
            return int(found-facilities.begin());
        };
        const int station=facilityOf(FacilityType::IntegratedPowerFacility);
        const int mine=facilityOf(FacilityType::MineralExtractionSorting);
        const auto path=SaveFixturePath();
        auto reload=[&] {
            assert(w->SaveGame(path));
            w=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(w);
        };
        StandAtFacility(*w,shop);
        const auto residentParts=w->m_Residents[worker].belongings;
        w->m_Resources[ItemArt::Scrap]=2;
        w->m_Resources[ItemArt::MachinePart]=2;
        w->UseSite();
        assert(w->m_Resources[ItemArt::Scrap]==2 && !w->m_Resources[ItemArt::Shaft]);
        w->InspectFacility();
        w->StudyFacility();
        w->PioneerKnowledge();
        assert(w->m_PlayerDiscovery==1 && !w->m_PublicKnowledge);
        w->UseSite();
        assert(w->m_Resources[ItemArt::Shaft]==1 && w->m_Resources[ItemArt::Scrap]==1 &&
            w->m_Resources[ItemArt::MachinePart]==1 && !w->HasDrill());
        reload();
        assert(w->m_Resources[ItemArt::Shaft]==1 && w->m_Resources[ItemArt::MachinePart]==1);
        w->m_Resources[ItemArt::Electronics]=1;
        w->UseSite();
        assert(w->m_Resources[ItemArt::Shaft]==1 && w->m_Resources[ItemArt::Electronics]==1 &&
            w->m_CityWorkshops[city].stage==Stage::Idle);

        StandAtFacility(*w,station);
        w->InspectFacility();
        w->GatherResource();
        assert(w->m_Resources[ItemArt::Cell]==1);
        StandAtFacility(*w,shop);
        w->UseSite();
        assert(w->m_CityWorkshops[city].stage==Stage::Powered && !w->m_Resources[ItemArt::Cell] &&
            !w->m_Resources[ItemArt::Shaft] && !w->m_Resources[ItemArt::Electronics]);
        w->m_Resources[ItemArt::MachinePart]=0;
        w->UseSite();
        assert(w->m_CityWorkshops[city].stage==Stage::Powered && w->m_Resources[ItemArt::Scrap]==1);
        w->m_Resources[ItemArt::MachinePart]=1;
        reload();
        w->UseSite();
        assert(w->m_CityWorkshops[city].stage==Stage::DrillCollected && w->HasDrill() &&
            !w->m_Resources[ItemArt::Scrap] && !w->m_Resources[ItemArt::MachinePart] &&
            w->m_PlayerLockers.at(shop)[ItemArt::EmptyCell]==1 &&
            w->m_Residents[worker].belongings==residentParts);
        w->UseSite();
        assert(w->m_PlayerLockers.at(shop)[ItemArt::EmptyCell]==1);
        reload();
        w->ShowResources();
        assert(!w->m_BagItems.empty() && w->m_BagItems.front().item==ItemArt::EmptyCell);
        w->UseBagSlot(0);
        assert(w->m_Resources[ItemArt::EmptyCell]==1 && !w->m_PlayerLockers.at(shop)[ItemArt::EmptyCell]);

        StandAtFacility(*w,mine);
        w->InspectFacility();
        for(int tick=0;tick<5;++tick) w->Update(.25f);
        w->DrillBedrock();
        assert(w->m_Facilities[mine].bedrockMined && w->m_Resources[ItemArt::Ore]>0);

        StandAtFacility(*w,station);
        w->UseSite();
        assert(!w->m_Facilities[station].powerRestored && w->m_Resources[ItemArt::EmptyCell]==1);
        w->StudyFacility();
        assert(w->m_Facilities[station].studied);
        w->m_Resources[ItemArt::Electronics]=1;
        w->UseSite();
        assert(!w->m_Facilities[station].powerRestored && w->m_Resources[ItemArt::Electronics]==1);
        w->m_Resources[ItemArt::MachinePart]=1;
        w->UseSite();
        assert(w->m_Facilities[station].powerRestored && !w->m_Resources[ItemArt::Electronics] &&
            !w->m_Resources[ItemArt::MachinePart] && w->m_Resources[ItemArt::EmptyCell]==1);
        const int capacity=w->RemainingPowerCharges(w->m_Facilities[station]);
        assert(capacity>0 && capacity<120);
        w->m_Resources[ItemArt::Wood]=120-w->ResourceLoad();
        w->UseSite();
        assert(w->ResourceLoad()==120 && w->m_Resources[ItemArt::Cell]==1 &&
            !w->m_Resources[ItemArt::EmptyCell] && w->RemainingPowerCharges(w->m_Facilities[station])==capacity-1);
        w->UseSite();
        assert(w->m_Resources[ItemArt::Cell]==1 && w->RemainingPowerCharges(w->m_Facilities[station])==capacity-1);
        reload();
        assert(w->m_Facilities[station].powerRestored && w->RemainingPowerCharges(w->m_Facilities[station])==capacity-1);

        // Exercise the actual quota with a set of returned cells.
        w->m_Resources[ItemArt::Wood]=0;
        w->m_Resources[ItemArt::EmptyCell]=capacity;
        for(int i=0;i<capacity;++i) w->UseSite();
        assert(w->m_Resources[ItemArt::EmptyCell]==1 && w->m_Resources[ItemArt::Cell]==capacity &&
            !w->RemainingPowerCharges(w->m_Facilities[station]));
        reload();
        w->UseSite();
        assert(w->m_Resources[ItemArt::EmptyCell]==1 && w->m_Resources[ItemArt::Cell]==capacity);
        w->m_WorldSeconds+=DayLighting::SecondsPerDay;
        w->UseSite();
        assert(w->m_Resources[ItemArt::Cell]==capacity+1 && !w->m_Resources[ItemArt::EmptyCell]);

        const auto second=std::find_if(w->m_CityWorkshops.begin(),w->m_CityWorkshops.end(),[&](const auto& candidate) {
            return candidate.site>=0 && candidate.site<int(w->m_Facilities.size()) && candidate.site!=shop;
        });
        assert(second!=w->m_CityWorkshops.end());
        StandAtFacility(*w,second->site);
        w->m_Resources[ItemArt::Scrap]=1;
        w->m_Resources[ItemArt::MachinePart]=1;
        w->m_Resources[ItemArt::Electronics]=1;
        w->UseSite();
        assert(w->m_Resources[ItemArt::Shaft]==1);
        w->UseSite();
        assert(second->stage==Stage::Powered && w->m_Resources[ItemArt::Cell]==capacity);

        assert(w->SaveGame(path));
        WriteOlderSave(path,31);
        auto older=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(older && older->HasDrill() && older->m_Resources[ItemArt::Cell]==capacity &&
            !older->m_Facilities[station].powerRestored && !older->m_Resources[ItemArt::EmptyCell]);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: player shaft and drill, workshop cell reuse, independent power quota and v31/v32 saves\n";
    }

    static void CheckOreRefining()
    {
        using Stage=PrototypeWorld::WorkshopStage;
        using Order=PrototypeWorld::OreOrder;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int city=world->m_StartCity,shop=world->m_LocalWorkshop,worker=world->m_LocalWorker;
        const int batch=PrototypeWorld::kOreBatchSize;
        assert(shop>=0 && worker>=0);
        auto fixture=[&](FacilityType type) {
            std::vector<int> sites;
            for(int i=0;i<int(world->m_Facilities.size());++i)
                if(world->m_Facilities[i].type==TypeId(type)) sites.push_back(i);
            return sites;
        };
        auto state=[&] {return world->m_CityWorkshops[city].oreOrder;};
        const int mine=fixture(FacilityType::MineralExtractionSorting).front();
        const int station=fixture(FacilityType::IntegratedPowerFacility).front();
        StandAtFacility(*world,shop);
        world->InspectFacility();
        if(!world->m_Facilities[shop].inspected) world->InspectFacility();
        world->StudyFacility();
        world->PioneerKnowledge();
        assert(world->m_PlayerDiscovery==1);
        world->m_CityWorkshops[city].stage=Stage::DrillCollected;
        world->m_HasDrill=true;
        world->m_Residents[worker].personalKnowledge=1;
        world->m_Residents[worker].relationship=0;
        StandAtFacility(*world,mine);
        world->InspectFacility();
        world->DrillBedrock();
        assert(world->m_Facilities[mine].bedrockMined);
        world->m_WorldSeconds+=1.f;
        world->m_HasGatheringTool=true;
        world->GatherResource();
        assert(world->m_Facilities[mine].stock.resourceTaken>0);
        assert(world->m_Resources[ItemArt::Ore]>=batch*2);
        StandAtFacility(*world,shop);
        const auto oreOnly=world->m_Resources;
        world->UseSite();
        assert(world->m_Resources==oreOnly);
        world->m_Resources[ItemArt::Cell]=1;
        world->m_Resources[ItemArt::Stone]=120-world->ResourceLoad();
        world->ShowResources();
        const auto ore=std::find_if(world->m_BagItems.begin(),world->m_BagItems.end(),
            [](const auto& entry){return entry.item==ItemArt::Ore;});
        assert(ore!=world->m_BagItems.end());
        const int index=int(ore-world->m_BagItems.begin());
        world->m_BagPage=index/4;
        world->UseBagSlot(index%4);
        assert(world->m_Resources[ItemArt::Ore]==oreOnly[ItemArt::Ore]-batch &&
            world->m_Resources[ItemArt::MachinePart]==1 && world->m_Resources[ItemArt::EmptyCell]==1 &&
            !world->m_Resources[ItemArt::Cell] && world->ResourceLoad()==119);

        StandAtFacility(*world,station);
        world->InspectFacility();
        if(!world->m_Facilities[station].inspected) world->InspectFacility();
        world->StudyFacility();
        assert(world->m_Facilities[station].studied);
        world->m_Resources[ItemArt::Electronics]=1;
        world->UseSite();
        assert(world->m_Facilities[station].powerRestored && !world->m_Resources[ItemArt::MachinePart]);
        world->UseSite();
        assert(world->m_Resources[ItemArt::Cell]==1 && !world->m_Resources[ItemArt::EmptyCell]);

        // Meet the actual workshop resident outside the workshop and commission a batch.
        auto& npc=world->m_Residents[worker];
        const auto route=world->ResidentWorkPath(npc,world->WorkAccess(shop),world->WorkAccess(npc.home));
        assert(route.size()>5);
        const auto point=route[(std::min)(size_t(7),route.size()-1)];
        npc.worldX=npc.goalX=float(point[0]);npc.worldY=npc.goalY=float(point[1]);
        npc.hunger=npc.fatigue=0.f;npc.hydration=100.f;npc.meals=2;
        world->m_SceneGraph.FindActor(world->m_ResidentActors[worker])->SetPosition(npc.worldX,npc.worldY);
        VisitResident(*world,worker);
        assert(world->WorkshopCityAt(world->CurrentWorkSite())<0);
        world->Interact(true);
        assert(world->m_ConversingResident==worker);
        const auto beforeOrder=world->m_Resources;
        world->OperatePoweredWorkshop();
        assert(state()==Order::Pending && world->m_Resources[ItemArt::Ore]==beforeOrder[ItemArt::Ore]-batch &&
            !world->m_Resources[ItemArt::Cell]);
        assert(world->m_ConversingResident==worker && !npc.walking);
        world->OperatePoweredWorkshop();
        assert(state()==Order::Pending && world->m_Resources[ItemArt::Ore]==beforeOrder[ItemArt::Ore]-batch);
        world->DismissDialogue();

        const auto save=SaveFixturePath();
        assert(world->SaveGame(save));
        {
            auto cancelled=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(cancelled);
            cancelled->m_Residents[worker].health=8.f;
            cancelled->ApplyResidentHit(worker,cancelled->m_Guards.front().Damage());
            const auto& locker=cancelled->m_PlayerLockers.at(shop);
            assert(cancelled->m_CityWorkshops[city].oreOrder==Order::None &&
                locker[ItemArt::Ore]==batch && locker[ItemArt::Cell]==1 && !locker[ItemArt::MachinePart]);
        }
        {
            auto inherited=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(inherited);
            inherited->ApplyPlayerDamage(100.f);
            inherited->ResolvePlayerDeath();
            assert(inherited->m_ControlledResident>=0 && inherited->m_CityWorkshops[city].oreOrder==Order::None);
            assert(inherited->m_Remains.back().items[ItemArt::Ore]==beforeOrder[ItemArt::Ore] &&
                inherited->m_Remains.back().items[ItemArt::Cell]==beforeOrder[ItemArt::Cell]);
        }
        world=PrototypeWorld::LoadGame(save,nullptr,1280,720);
        assert(world && state()==Order::Pending);
        world->m_Residents[worker].machineRecovery=1.f;
        world->Update(.25f);
        assert(state()==Order::Pending);
        for(int tick=0;tick<450 && state()==Order::Pending;++tick) world->Update(.25f);
        assert(state()==Order::Ready && !world->m_Resources[ItemArt::MachinePart]);
        StandAtFacility(*world,shop);
        world->m_Resources[ItemArt::Stone]=119-(world->ResourceLoad()-world->m_Resources[ItemArt::Stone]);
        const auto tooFull=world->m_Resources;
        world->UseSite();
        assert(state()==Order::Ready && world->m_Resources==tooFull);
        assert(world->SaveGame(save));
        world=PrototypeWorld::LoadGame(save,nullptr,1280,720);
        assert(world && state()==Order::Ready);
        --world->m_Resources[ItemArt::Stone];
        world->UseSite();
        assert(state()==Order::None && world->m_Resources[ItemArt::MachinePart]==1 &&
            world->m_Resources[ItemArt::EmptyCell]==1 && world->ResourceLoad()==120);
        const auto result=world->m_Resources;
        world->UseSite();
        assert(state()==Order::None && world->m_Resources==result);

        assert(world->SaveGame(save));
        WriteOlderSave(save,35);
        auto older=PrototypeWorld::LoadGame(save,nullptr,1280,720);
        assert(older && older->m_CityWorkshops[city].oreOrder==Order::None &&
            older->m_Resources[ItemArt::MachinePart]==1);
        DeleteFileW(save.c_str());
        std::cout<<"PASS: bedrock ore, direct refining and generator repair, resident travel and queue, full bag, refunds, succession, v35/v36 saves\n";
    }

    static void CheckDistrictLife(unsigned seed)
    {
        using Stage=PrototypeWorld::WorkshopStage;
        using State=PrototypeWorld::GuardState;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,seed);
        std::array<int,29> guards{};
        for(const auto& guard:w->m_Guards) {
            ++guards.at(guard.district);
            const auto point=guard.Position();
            assert(w->MonitoringDistrictAt(point[0],point[1])==guard.district && w->CanWalk(point[0],point[1]));
            assert(w->m_SceneGraph.FindActor(guard.actor)->GetType()==ActorType::MachineEnemy);
        }
        for(int count:guards) assert(count>=4 && count<=5);
        assert(w->m_Residents.size()>=w->m_OriginalResidents*3);
        std::cout<<"Population seed "<<seed<<": "<<w->m_Residents.size()<<" residents, "<<w->m_Guards.size()<<" guards"<<std::endl;
        const auto remote=std::find_if(w->m_Guards.begin(),w->m_Guards.end(),[&](const auto& guard) {
            return w->MonitoringCityForDistrict(guard.district)!=w->m_StartCity;
        });
        assert(remote!=w->m_Guards.end());
        const int remoteIndex=int(remote-w->m_Guards.begin());
        w->m_PlayerX=float(remote->home[0]); w->m_PlayerY=float(remote->home[1]);
        w->IndexGuardCandidates();
        w->UpdateSupplyGuard(*remote,.016f);
        assert(remote->state==State::Warning && remote->timer==.5f);
        w->UpdateSupplyGuard(*remote,.25f);
        w->UpdateSupplyGuard(*remote,.25f);
        assert(remote->state==State::Recovering && remote->flash>0 && remote->target==PrototypeWorld::PlayerTarget);

        assert(!w->SelectCombat() || w->m_Weapons.hasGun);
        w->EndCombat();
        w->StartAtHome();
        const auto cache=w->m_SceneGraph.FindActor(w->m_EquipmentCacheActor);
        assert(cache && cache->GetType()==ActorType::EquipmentCache);
        w->m_PlayerX=cache->GetWorldX(); w->m_PlayerY=cache->GetWorldY();
        w->m_SceneGraph.Cull(w->m_PlayerX,w->m_PlayerY,16,1);
        w->Pickup();
        assert(w->m_Weapons.hasGun);

        auto visitShop=[&](int site) {
            w->m_Interior={};
            if(site<int(w->m_Facilities.size())) StandAtFacility(*w,site);
            else {
                const int index=site-int(w->m_Facilities.size());
                const auto& b=w->m_Buildings.at(index);
                w->m_Interior={b.model,b.x,b.y,b.facingX,b.facingY,index,false};
                w->m_PlayerX=float(b.x); w->m_PlayerY=float(b.y);
            }
            assert(w->CurrentWorkSite()==site);
        };
        wchar_t directory[MAX_PATH],path[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"rgn",0,path));
        auto reload=[&] {
            assert(w->SaveGame(path));
            w.reset();
            w=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(w);
        };
        for(const auto& shop:w->m_CityWorkshops) {
            if(shop.site<int(w->m_Facilities.size())) continue;
            const int site=shop.site;
            visitShop(site);
            w->StudyFacility();
            reload();
            const auto& parcel=w->m_Buildings[site-w->m_Facilities.size()];
            assert(parcel.studied && !parcel.inspected);
            break;
        }
        int replacement=-1;
        for(int n=1;n<=10;++n) {
            const int city=(w->m_StartCity+n)%10;
            auto& shop=w->m_CityWorkshops[city];
            assert(shop.worker>=0 && shop.site>=0 && shop.stage==Stage::Idle);
            int worker=shop.worker;
            assert(w->m_Residents[worker].village==city && w->MonitoringCityForDistrict(w->GetWorkSite(shop.site).district)==city);
            VisitResident(*w,worker);
            w->Interact(true);
            assert(shop.heard);
            visitShop(shop.site);
            assert(w->PlayerCity()==city);
            w->ShowJournal();
            assert(Text(*w).find(L"공방 동력 단서")!=std::wstring::npos);
            w->StudyFacility(); w->InspectFacility(); w->PioneerKnowledge();
            assert(w->m_PlayerDiscovery==1);
            w->OperatePoweredWorkshop();
            assert(shop.stage==Stage::ShaftOrdered);
            if(n==1) {
                for(int i=0;i<int(w->m_Residents.size());++i) {
                    const auto& npc=w->m_Residents[i];
                    if(i==worker || npc.village!=city || npc.home<0 || npc.personalKnowledge>0) continue;
                    if(w->VillagePath(w->GetWorkSite(npc.home).access,w->GetWorkSite(shop.site).access).empty()) continue;
                    worker=replacement=i; break;
                }
                assert(replacement>=0);
            }
            VisitResident(*w,worker);
            // Older games allowed teaching a local before the city had an operator.
            if(n==1 && seed==7) w->m_Residents[worker].personalKnowledge=w->m_PlayerDiscovery;
            w->ShareKnowledge();
            assert(shop.worker==worker && w->m_Residents[worker].personalKnowledge==1);
            w->m_Resources[2]=2; w->m_Resources[11]=2;
            w->HelpResident(true); w->HelpResident(true);
            visitShop(shop.site);
            w->m_Resources[10]=1; w->m_Resources[16]=1;
            w->StoreResources();
            assert(w->m_PlayerLockers.at(shop.site)[10]==1 && w->m_PlayerLockers.at(shop.site)[16]==1);
            if(n==1) assert(w->m_CityWorkshops[w->m_StartCity].stage==Stage::Idle);
        }
        reload();
        assert(w->m_CityWorkshops[(w->m_StartCity+1)%10].worker==replacement);
        assert(w->m_Guards[remoteIndex].state==State::Recovering && w->m_Guards[remoteIndex].target==PrototypeWorld::PlayerTarget);
        auto waitForAll=[&](Stage stage) {
            for(int n=0;n<6000;++n) {
                if(std::all_of(w->m_CityWorkshops.begin(),w->m_CityWorkshops.end(),[&](const auto& shop){return shop.stage==stage;})) return;
                w->Update(.25f);
            }
            for(int city=0;city<10;++city) {
                const auto& shop=w->m_CityWorkshops[city];
                if(shop.stage==stage) continue;
                const auto& worker=w->m_Residents[shop.worker];
                const auto door=w->GetWorkSite(shop.site).access;
                const auto entry=w->HomeEntrance(shop.site);
                const auto local=w->InteriorLocalPosition(entry,worker.worldX,worker.worldY,worker.elevation);
                const auto bench=w->WorkshopBench(entry.model);
                std::cerr<<"City "<<city<<" stage "<<int(shop.stage)<<" expected "<<int(stage)
                    <<" actor "<<shop.worker<<" at "<<worker.worldX<<","<<worker.worldY<<" goal "<<worker.goalX<<","<<worker.goalY
                    <<" door "<<door[0]<<","<<door[1]<<" local "<<local.x<<","<<local.y<<" bench "<<bench.x<<","<<bench.y
                    <<" model "<<entry.model<<" safe "<<w->WorkshopSafe(shop.site)<<" held "<<worker.belongings[2]<<","<<worker.belongings[11]
                    <<" route "<<worker.workRoute.size()<<" job "<<worker.jobSite<<" wait "<<worker.threatWait
                    <<" guard "<<worker.retreatGuard<<" status "<<w->ResidentTaskNote(shop.worker)<<std::endl;
            }
            assert(false);
        };
        waitForAll(Stage::ShaftReady);
        for(const auto& shop:w->m_CityWorkshops) {
            visitShop(shop.site);
            w->OperatePoweredWorkshop();
            assert(shop.stage==Stage::Powered && w->m_PlayerLockers.at(shop.site)[10]==0 && w->m_PlayerLockers.at(shop.site)[16]==0);
        }
        reload();
        waitForAll(Stage::DrillReady);
        for(const auto& shop:w->m_CityWorkshops) {
            visitShop(shop.site);
            w->OperatePoweredWorkshop();
            assert(shop.stage==Stage::DrillCollected && w->HasDrill());
        }
        DeleteFileW(path);
        std::cout<<"PASS: expanded district guards, remote block and restore, 10 local workshops taught, powered and drills collected, seed "<<seed<<std::endl;
    }

    static void CheckFarmingAndTrade()
    {
        using Stage=PrototypeWorld::CropStage;
        using Action=PrototypeWorld::CropAction;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int field=w->m_LocalField,locker=w->m_LocalWorkshop;
        assert(field>=0 && locker>=0);
        const auto entrance=w->WorkAccess(field);
        const auto placePlayerAtField=[&] {
            w->m_PlayerX=float(entrance[0]);
            w->m_PlayerY=float(entrance[1]);
            w->m_Interior={};
        };
        placePlayerAtField();
        w->InspectFacility();
        auto& bag=w->m_Resources;
        auto& initial=w->m_Facilities[field];
        const auto rule=w->ResourceFor(initial.type);
        assert(initial.inspected && rule.amount>0);
        bag[ItemArt::Wood]=120;
        w->UseSite();
        assert(!initial.seedCacheTaken && bag[ItemArt::Seed]==0);
        bag[ItemArt::Wood]=0;
        w->UseSite();
        assert(initial.seedCacheTaken && bag[ItemArt::Seed]==1);
        bag[ItemArt::RawWater]=1;
        w->UseSite();
        assert(initial.playerCropPlot.stage==Stage::Empty && bag[ItemArt::RawWater]==1);
        w->m_Knowledge[0]=1;
        w->StudyFacility();
        assert(initial.studied);
        w->UseSite();
        const float sproutedAt=initial.playerCropPlot.readyAt;
        assert(initial.playerCropPlot.stage==Stage::Sprouting && sproutedAt>w->m_WorldSeconds &&
            bag[ItemArt::Seed]==0 && bag[ItemArt::RawWater]==0);

        int farmer=-1;
        for(int i=0;i<int(w->m_Residents.size());++i) {
            if(w->m_Residents[i].role==0 && w->m_Residents[i].field>=0) {farmer=i;break;}
        }
        assert(farmer>=0);
        const auto placeFarmer=[&] {
            auto& npc=w->m_Residents[farmer];
            const auto point=w->WorkAccess(npc.field);
            npc.worldX=npc.goalX=float(point[0]);
            npc.worldY=npc.goalY=float(point[1]);
            npc.rethinkAt=w->m_WorldSeconds;
            npc.workRoute.clear();
            npc.interior={};
        };
        auto& farmerBefore=w->m_Residents[farmer];
        farmerBefore.foodSupply=-1;
        placeFarmer();
        assert(w->UpdateFoodWork(farmerBefore) && farmerBefore.hasCropSeed);
        const int foodBefore=farmerBefore.belongings[ItemArt::Crop];
        farmerBefore.drinkingWater=1;
        assert(!w->UpdateResidentFarm(farmerBefore) && farmerBefore.drinkingWater==1);
        const auto farmerHome=w->WorkAccess(farmerBefore.home);
        farmerBefore.worldX=farmerBefore.goalX=float(farmerHome[0]);
        farmerBefore.worldY=farmerBefore.goalY=float(farmerHome[1]);
        farmerBefore.rethinkAt=w->m_WorldSeconds;
        farmerBefore.workRoute.clear();
        farmerBefore.homeWater=2;
        assert(w->UpdateResidentFarm(farmerBefore) && farmerBefore.drinkingWater==2 && farmerBefore.homeWater==1);
        placeFarmer();
        assert(w->UpdateResidentFarm(farmerBefore) && farmerBefore.drinkingWater==1);
        assert(!farmerBefore.hasCropSeed && farmerBefore.cropPlot.stage==Stage::Sprouting);

        w->m_PlayerLockers[locker][ItemArt::Seed]=1;
        const auto path=SaveFixturePath();
        assert(w->SaveGame(path));
        w=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(w && w->m_PlayerLockers.at(locker)[ItemArt::Seed]==1);
        {
            auto rainy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(rainy);
            auto& patch=rainy->m_Facilities[field].playerCropPlot;
            rainy->m_WorldSeconds=patch.readyAt;
            for(int i=0;i<6000 && DayLighting::WeatherAt(rainy->m_WorldSeed,rainy->m_WorldSeconds).rain<.5f;++i)
                rainy->m_WorldSeconds+=1.f;
            assert(DayLighting::WeatherAt(rainy->m_WorldSeed,rainy->m_WorldSeconds).rain>=.5f);
            rainy->m_Resources[ItemArt::Water]=1;
            assert(rainy->TendPlayerCrop() && patch.stage==Stage::Growing && rainy->m_Resources[ItemArt::Water]==1);
            const float ready=patch.readyAt;
            assert(rainy->TendPlayerCrop() && patch.readyAt==ready);
        }
        auto& plot=w->m_Facilities[field].playerCropPlot;
        auto& npc=w->m_Residents[farmer];
        assert(plot.stage==Stage::Sprouting && plot.readyAt==sproutedAt);
        assert(w->m_Facilities[field].seedCacheTaken && npc.cropPlot.stage==Stage::Sprouting);
        w->m_WorldSeconds=sproutedAt-.25f;
        w->UseSite();
        assert(w->NextCropAction(plot)==Action::Wait);
        w->m_WorldSeconds=sproutedAt+12.f*rule.renewal;
        // Isolate the dry-weather water shortage from the rainfall test above.
        while(DayLighting::WeatherAt(w->m_WorldSeed,w->m_WorldSeconds).rain>0.f) w->m_WorldSeconds+=1.f;
        w->UseSite();
        assert(w->NextCropAction(plot)==Action::Water && w->m_Resources[ItemArt::Crop]==0);
        npc.drinkingWater=1;
        npc.homeWater=1;npc.hydration=80.f;
        placeFarmer();
        assert(w->ResidentNeed(farmer,ItemArt::Water)>0 && !w->UpdateResidentFarm(npc));
        w->m_PlayerX=npc.worldX;w->m_PlayerY=npc.worldY;
        w->m_Resources[ItemArt::Water]=1;
        assert(w->TransferToResident(farmer,ItemArt::Water)==1);
        assert(!w->m_Resources[ItemArt::Water] && npc.drinkingWater==2 && w->ResidentNeed(farmer,ItemArt::Water)==0);
        placePlayerAtField();
        assert(w->UpdateResidentFarm(npc) && npc.cropPlot.stage==Stage::Growing && npc.drinkingWater==1);
        w->m_Resources[ItemArt::Water]=1;
        w->UseSite();
        assert(plot.stage==Stage::Growing && !w->m_Resources[ItemArt::Water]);
        const float harvestAt=plot.readyAt;
        w->m_WorldSeconds=harvestAt;
        assert(w->m_Resources[ItemArt::EmptyBottle]==1);
        w->m_Resources[ItemArt::Wood]=120-rule.amount-w->ResourceLoad();
        w->UseSite();
        assert(w->NextCropAction(plot)==Action::Harvest && !w->m_Resources[ItemArt::Crop] &&
            !w->m_Resources[ItemArt::Seed]);
        --w->m_Resources[ItemArt::Wood];
        w->UseSite();
        assert(plot.stage==Stage::Empty && w->m_Resources[ItemArt::Crop]==rule.amount &&
            w->m_Resources[ItemArt::Seed]==1 && w->ResourceLoad()==120);
        w->UseSite();
        assert(w->m_Resources[ItemArt::Crop]==rule.amount && w->m_Resources[ItemArt::Seed]==1);
        placeFarmer();
        assert(w->UpdateResidentFarm(npc) && npc.cropPlot.stage==Stage::Empty && npc.hasCropSeed);
        assert(npc.belongings[ItemArt::Crop]==foodBefore+rule.amount && w->m_Resources[ItemArt::Crop]==rule.amount);

        const auto home=w->WorkAccess(npc.home);
        for(size_t i=0;i<w->m_Residents.size();++i) {
            auto& other=w->m_Residents[i];
            if(int(i)==farmer) continue;
            other.worldX=float(home[0])+100.f;
            other.worldY=float(home[1])+100.f;
        }
        npc.worldX=w->m_PlayerX=float(home[0]);
        npc.worldY=w->m_PlayerY=float(home[1]);
        w->m_SceneGraph.FindActor(w->m_ResidentActors[farmer])->SetPosition(npc.worldX,npc.worldY);
        w->m_SceneGraph.Cull(npc.worldX,npc.worldY,16,1);
        assert(w->FindNearbyResident()==farmer);
        const auto beforeTrade=w->m_Resources;
        npc.relationship=-1;
        npc.meals=2;
        w->UseSite();
        assert(w->m_Resources==beforeTrade && npc.meals==2);
        npc.relationship=0;
        npc.meals=1;
        w->UseSite();
        assert(w->m_Resources==beforeTrade && npc.meals==1);
        npc.meals=2;
        npc.machineRecovery=1.f;
        w->UseSite();
        assert(w->m_Resources==beforeTrade && npc.meals==2);
        npc.machineRecovery=0.f;
        w->UseSite();
        assert(w->ExchangeOpen() && w->m_Resources==beforeTrade);
        w->ChangeOffer(1,false,1);w->ChangeOffer(2,true,1);
        assert(w->ConfirmOffer());
        assert(w->ResourceLoad()==120 && w->m_Resources[ItemArt::Crop]==rule.amount-1 &&
            w->m_Resources[ItemArt::Ration]==1 && npc.meals==1 &&
            npc.belongings[ItemArt::Crop]==foodBefore+rule.amount+1);

        // A second cycle uses the harvested seed and never refills the starter cache.
        placePlayerAtField();
        w->m_Resources[ItemArt::Wood]=0;
        w->m_Resources[ItemArt::RawWater]=2;
        w->UseSite();
        assert(plot.stage==Stage::Sprouting && !w->m_Resources[ItemArt::Seed]);
        w->m_WorldSeconds=plot.readyAt;
        w->UseSite();
        assert(plot.stage==Stage::Growing && !w->m_Resources[ItemArt::RawWater]);
        w->m_WorldSeconds=plot.readyAt;
        w->UseSite();
        assert(plot.stage==Stage::Empty && w->m_Resources[ItemArt::Crop]==2*rule.amount-1 &&
            w->m_Resources[ItemArt::Seed]==1);

        assert(w->SaveGame(path));
        WriteOlderSave(path,30);
        auto older=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(older && older->m_Resources[ItemArt::Ration]==1 && older->m_Resources[ItemArt::Seed]==0 &&
            older->m_Facilities[field].playerCropPlot.stage==Stage::Empty &&
            !older->m_Facilities[field].seedCacheTaken && !older->m_Residents[farmer].hasCropSeed);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: two-stage irrigated farming, resident ownership, bag capacity, neutral barter and v30/v31 saves\n";
    }

    static void CheckFoodProduction(uint32_t seed=20260915u)
    {
        PrototypeWorld w(nullptr,1280,720,seed);
        std::set<int> homes;
        for(const auto& resident:w.m_Residents) assert(resident.home>=0 && homes.insert(resident.home).second);
        std::set<int> districts;
        for(int address:homes) districts.insert(w.GetWorkSite(address).district);
        assert(districts.size()==29);
        auto& a=w.m_Residents[0];auto& b=w.m_Residents[1];
        auto approach=[&](PrototypeWorld::ResidentNpc& npc,int destination) {
            const auto point=w.GetWorkSite(destination).access;
            npc.worldX=float(point[0]);npc.worldY=float(point[1]);npc.rethinkAt=0.f;npc.workRoute.clear();
            w.m_PlayerX=npc.worldX;w.m_PlayerY=npc.worldY;
            w.m_SceneGraph.FindActor(w.m_ResidentActors[&npc-w.m_Residents.data()])->SetPosition(npc.worldX,npc.worldY);
            w.m_SceneGraph.Cull(npc.worldX,npc.worldY,16,1);
        };
        a.foodSupply=-1; // No local packaged food: harvest edible crops instead.
        approach(a,a.field);
        auto& field=w.m_Facilities[a.field];
        const auto stock=field.stock;
        const auto rule=w.ResourceFor(field.type);
        field.stock={rule.stock,w.m_WorldSeconds+rule.renewal};
        assert(!w.UpdateFoodWork(a) && !a.belongings[ItemArt::Crop] && !a.hasCropSeed);
        field.stock=stock;
        w.UpdateFoodWork(a);
        assert(field.stock.resourceTaken==stock.resourceTaken+a.belongings[ItemArt::Crop]);
        const int harvest=a.belongings[5];assert(harvest>=2 && !b.belongings[5]);
        w.ExchangeCrop(true);
        assert(a.belongings[5]==harvest-1 && w.m_Resources[5]==1);
        approach(b,b.home);
        w.ExchangeCrop(false);
        assert(b.belongings[5]==1 && !w.m_Resources[5]);
        b.hunger=PrototypeWorld::ResidentNpc::MealHunger;
        w.EatResidentMeal(b);
        assert(!b.meals && !b.belongings[5] && !a.meals && a.belongings[5]==harvest-1);
        w.m_Resources[5]=1;w.m_Stamina=50.f;w.EatCrop();
        assert(w.m_Stamina>50.f && !w.m_Resources[5]);
        std::cout<<"PASS: independent homes, real harvest, individual handover and eating without cooking"<<std::endl;
    }
    static void CheckResidentMealsAndGuards()
    {
        using State=PrototypeWorld::GuardState;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915);
        const auto resident=std::find_if(world->m_Residents.begin(),world->m_Residents.end(),
            [](const PrototypeWorld::ResidentNpc& n){return n.foodSupply>=0;});
        assert(resident!=world->m_Residents.end());
        const int id=int(resident-world->m_Residents.begin()),city=resident->village;
        // Keep this resident's progress observable independently of other workers.
        for(auto& n:world->m_Residents) n.role=0;
        resident->role=2;
        auto standAt=[&](int site) {
            auto& n=world->m_Residents[id];
            const auto p=world->GetWorkSite(site).access;
            n.worldX=n.goalX=float(p[0]);n.worldY=n.goalY=float(p[1]);
            n.workRoute.clear();n.rethinkAt=0.f;n.interior={};
        };
        auto tickAt=[&](float seconds){world->m_WorldSeconds=seconds-.25f;world->Update(.25f);};
        auto& n=*resident;
        // When no reachable wood remains, the resident keeps eating with the order pending.
        for(int site:world->m_ResidentSupplySites[ItemArt::Wood]) {
            const auto source=world->GetWorkSite(site);
            source.stock.resourceTaken=world->ResourceFor(source.type).stock;
        }
        n.crateOrderPending=true;n.crateWorkshop=world->m_CityWorkshops[city].site;
        n.belongings[0]=0;n.workDone=2;
        standAt(n.foodSupply);
        auto& stock=world->m_Facilities[n.foodSupply].stock;
        const int before=stock.resourceTaken;
        tickAt(100.f);
        assert(n.meals>=2 && stock.resourceTaken==before+n.meals && n.crateOrderPending);
        assert(n.workDone==3 && world->m_Villages[city].improvements==1);
        standAt(n.home); // Residents without supplies wait at home.
        for(int i=0;i<100;++i) world->Update(.25f);
        assert(n.workDone==3 && world->m_Villages[city].improvements==1);

        constexpr float hungry=PrototypeWorld::ResidentNpc::MealHunger;
        auto& other=world->m_Residents[(id+1)%world->m_Residents.size()];
        n.meals=8;other.meals=8;n.hunger=other.hunger=hungry-.29f;
        n.walking=true;other.walking=false;
        tickAt(181.f); // 17:37. Moving expends more energy than waiting.
        assert(n.meals==7 && n.mealsToday==1 && n.crateOrderPending);
        assert(other.meals==8 && other.mealsToday==0);
        world->Update(.25f);assert(other.meals==7 && other.mealsToday==1);
        tickAt(300.f);assert(n.meals==7); // 20:00 alone doesn't trigger a meal.
        n.hunger=hungry;tickAt(402.f);assert(n.meals==6 && n.mealsToday==2);
        n.hunger=hungry;
        wchar_t directory[MAX_PATH],path[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"eat",0,path));
        assert(world->SaveGame(path));
        world=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(world);
        auto& restored=world->m_Residents[id];
        assert(restored.crateOrderPending && restored.meals==6 && restored.mealsToday==2 && restored.hunger==hungry);
        tickAt(499.75f);assert(restored.meals==6 && restored.mealsToday==2);
        restored.meals=0;restored.belongings[5]=0;restored.machineRecovery=1.f;
        tickAt(500.f); // Midnight resets the allowance even while recovering.
        assert(!restored.mealsToday && restored.hunger==hungry);
        restored.machineRecovery=0.f;
        world->EatResidentMeal(restored);assert(!restored.mealsToday && restored.hunger==hungry);
        restored.meals=3;tickAt(531.f);
        // Recovery clears first. Eating resumes only after the alert has expired.
        assert(restored.threatWait>0.f && restored.meals==3 && restored.mealsToday==0);
        for(int tick=0;tick<6 && restored.threatWait>0.f;++tick) world->Update(.25f);
        assert(restored.meals==2 && restored.mealsToday==1);
        tickAt(900.f);assert(restored.meals==2); // 08:00 alone doesn't trigger a meal.
        standAt(restored.crateWorkshop);restored.belongings[0]=4;
        world->Update(.25f);
        assert(restored.crateOrderPending && restored.belongings[0]==4);
        for(int step=0;step<120 && restored.crateOrderPending;++step) world->Update(.25f);
        assert(!restored.crateOrderPending && !restored.belongings[0] && restored.personalCrates==1);

        auto& guard=world->m_Guards.front();
        guard.offset=0;guard.target=id;guard.state=State::Recovering;guard.timer=.25f;
        world->m_PlayerX=float(guard.home[0]);world->m_PlayerY=float(guard.home[1]);
        world->IndexGuardCandidates();
        world->UpdateSupplyGuard(guard,.25f);
        assert(guard.state==State::Recovering);
        world->IndexGuardCandidates();
        world->UpdateSupplyGuard(guard,.01f);
        assert(guard.target==PrototypeWorld::PlayerTarget && guard.state==State::Warning && guard.timer==.5f);
        // v17 predates StreetFronts and always reconstructs the expanded Rebuild layout.
        world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915,WorldContent::LayoutVersion::Rebuild,true);
        world->m_WorldSeconds=1550.f;
        for(auto& npc:world->m_Residents) npc.hunger=300.f;
        world->m_Residents.at(id).hunger=2100.f; // The v17 slot held the next deadline, not appetite.
        assert(world->SaveGame(path));
        {
            std::ifstream input(path,std::ios::binary);
            std::string header,data,regions;
            std::getline(input,header);std::getline(input,data);std::getline(input,regions);input.close();
            RemovePopulationFlag(data);
            data+="\n"+regions;
            uint32_t checksum=2166136261u;
            for(unsigned char c:data) checksum=(checksum^c)*16777619u;
            std::ofstream(path,std::ios::binary)<<"REASCEND-17 "<<checksum<<'\n'<<data;
        }
        world=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path);assert(world);
        assert(world->m_Residents[id].mealsToday==2 && world->m_Residents[id].hunger==50.f);
        std::cout<<"PASS: wood-starved order, portable rations, individual hunger, two-meal cap and v17/v18 reload, productive vs idle development and new-target warning"<<std::endl;
    }

    static void CheckStreetEncounters()
    {
        PrototypeWorld w(nullptr,1280,720,20260915);
        std::set<size_t> residents,machines;
        std::set<int> districts;
        for(size_t i=0;i<w.m_OriginalResidents;++i) {
            const auto& npc=w.m_Residents[i];
            if(!districts.insert(w.GetWorkSite(npc.home).district).second) continue;
            auto route=w.VillagePath(w.GetWorkSite(npc.home).access,w.GetWorkSite(npc.field).access);
            if(route.empty()) route=w.VillagePath(w.GetWorkSite(npc.home).access,w.GetWorkSite(npc.field).access,100);
            assert(!route.empty());
            for(const auto& tile:route) {
                auto visible=[&](float x,float y) {
                    if(std::hypot(x-tile[0],y-tile[1])>3.f) return false;
                    for(int n=1;n<=12;++n)
                        if(!w.CanWalk(tile[0]+(x-tile[0])*n/12.f,tile[1]+(y-tile[1])*n/12.f)) return false;
                    return true;
                };
                for(size_t r=0;r<w.m_Residents.size();++r)
                    if(visible(w.m_Residents[r].worldX,w.m_Residents[r].worldY)) residents.insert(r);
                for(size_t g=0;g<w.m_Guards.size();++g) {
                    const auto point=w.m_Guards[g].Position();
                    if(visible(point[0],point[1])) machines.insert(g);
                }
            }
        }
        const auto oldPeople=std::count_if(residents.begin(),residents.end(),[&](size_t i){return i<w.m_OriginalResidents;});
        const auto oldGuards=std::count_if(machines.begin(),machines.end(),[&](size_t i){return !w.m_Guards[i].patrol;});
        std::cout<<"Existing residential-route encounters: "<<oldPeople<<" -> "<<residents.size()<<" residents, "
                 <<oldGuards<<" -> "<<machines.size()<<" machines"<<std::endl;
        assert(districts.size()==29 && residents.size()>oldPeople && machines.size()>oldGuards);
        std::set<size_t> animated,treads;
        for(int tick=0;tick<64;++tick) {
            w.Update(.25f);
            for(size_t i=0;i<w.m_Residents.size();++i)
                if(w.m_Residents[i].walking && w.m_Residents[i].gaitPhase>0.f) animated.insert(i);
            for(size_t i=0;i<w.m_Guards.size();++i)
                if(w.m_Guards[i].patrol && w.m_Guards[i].treadPhase>0.f) treads.insert(i);
        }
        assert(animated.size()>29 && treads.size()>=29);
        wchar_t directory[MAX_PATH],path[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"pop",0,path));
        assert(w.SaveGame(path));
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path);
        assert(loaded && loaded->m_Residents.size()==w.m_Residents.size() && loaded->m_Guards.size()==w.m_Guards.size());
        for(size_t i=w.m_OriginalResidents;i<w.m_Residents.size();++i) {
            const auto& a=w.m_Residents[i]; const auto& b=loaded->m_Residents[i];
            assert(a.home==b.home && a.field==b.field && a.belongings==b.belongings &&
                   a.worldX==b.worldX && a.worldY==b.worldY && a.facing==b.facing && a.gaitPhase==b.gaitPhase);
        }
        for(size_t i:treads) {
            const auto& a=w.m_Guards[i]; const auto& b=loaded->m_Guards[i];
            assert(a.Position()==b.Position() && a.target==b.target && a.outbound==b.outbound && a.treadPhase==b.treadPhase);
        }
        std::cout<<"PASS: 29 home-to-field routes, unique clear encounters within 12m residents "<<oldPeople<<" -> "<<residents.size()
                 <<", machines "<<oldGuards<<" -> "<<machines.size()<<", animated residents "<<animated.size()<<", moving patrols "<<treads.size()<<std::endl;
    }

    static void CheckOutletCoverage(PrototypeWorld& world)
    {
        std::set<PrototypeWorld::WalkTile> unique;
        int missing=0;
        for(const auto& outlet:world.m_NeighborhoodWater) {
            if(!outlet.placed) {
                ++missing;
                std::cout<<"Unplaced outlet "<<outlet.serviceAnchor[0]<<","<<outlet.serviceAnchor[1]
                         <<", residents "<<outlet.residents<<std::endl;
                continue;
            }
            assert(world.OutdoorOutletSpot(outlet.access) && unique.insert(outlet.access).second);
        }
        assert(!missing);
        std::set<int> outletDistricts;
        size_t farthest=0;
        int covered=0;
        for(const auto& resident:world.m_Residents) {
            const auto* outlet=world.WaterOutletAt(resident.waterOutlet);
            if(!outlet) continue;
            const auto home=world.GetWorkSite(resident.home);
            const auto path=world.VillagePath(home.access,outlet->access);
            assert(!path.empty() && path.size()<=PrototypeWorld::kNeighborhoodWaterRange+1);
            assert(home.district==outlet->district && home.access!=outlet->access);
            outletDistricts.insert(outlet->district);
            farthest=(std::max)(farthest,path.size()-1);
            ++covered;
        }
        std::cout<<"Neighborhood water: "<<world.m_NeighborhoodWater.size()<<" outlets in "
                 <<outletDistricts.size()<<" districts; "<<covered<<" of "<<world.m_Residents.size()
                 <<" homes covered; maximum walk "<<farthest<<" tiles"<<std::endl;
        assert(covered==int(world.m_Residents.size()));
    }
    static void CheckSettlement(unsigned seed)
    {
        std::cout<<"Settlement seed "<<seed<<std::endl;
        PrototypeWorld world(nullptr,1280,720,seed);
        for(const auto& g:world.m_Guards) if(g.patrol) {
            auto doorClear=[&](int site) {
                const auto door=world.GetWorkSite(site).access;
                for(int t=0;t<=3;++t) {
                    const int x=g.home[0]+t*(g.approach[0]-g.home[0])/3;
                    const int y=g.home[1]+t*(g.approach[1]-g.home[1])/3;
                    assert(std::hypot(float(x-door[0]),float(y-door[1]))>world.kGuardPursuitLimit);
                }
            };
            for(const auto& npc:world.m_Residents) if(npc.home>=0) doorClear(npc.home);
            if(world.m_StarterHome>=0) doorClear(world.m_StarterHome);
        }
        CheckOutletCoverage(world);
        assert(world.m_StarterHome>=0 && world.HomeResident(world.m_StarterHome)<0);
        world.StartAtHome();
        assert(world.StarterItemsVisible() && world.m_PlayerFloor==0 && world.NearbyRestFurniture()>=0);
        const auto start=world.WorkAccess(world.m_StarterHome);
        const auto pump=world.m_WaterPoint;
        const int c=(pump[1]+world.kWorldExtent)*world.kWorldSide+pump[0]+world.kWorldExtent;
        assert(!world.m_RoadClasses[c] && !world.m_FacilityAccess[c] && !world.m_BuildingAccess[c]);
        assert(!world.VillagePath(start,pump).empty());
        assert(world.m_LocalWorkshop>=0 && !world.m_WorkshopPath.empty());
        assert(world.m_CisternSite>=0);
        world.m_Interior=world.HomeEntrance(world.m_CisternSite);
        const auto& fixtures=world.RoomDecorations();
        assert(std::count_if(fixtures.begin(),fixtures.end(),[](const auto& d){return d.asset==SupplyMesh::Cistern;})==1);
        for(const auto& shop:world.m_CityWorkshops) {
            assert(shop.site>=0);
            world.m_Interior=world.HomeEntrance(shop.site);
            world.PrepareRoom();
            if(world.m_ProductionDesk<0)
                std::cout<<"Missing production desk for "<<shop.site<<" model "<<world.m_Interior.model<<std::endl;
            assert(world.m_ProductionDesk>=0);
            const auto& desk=world.m_Decor[world.m_ProductionDesk];
            const auto p=world.InteriorLocalPosition(world.m_Interior,desk.x,desk.y,desk.z);
            assert(BuildingInterior::Get(world.m_Interior.model)->IsFlatInteriorSpot(p,0));
        }
        std::cout<<"PASS: settlement "<<seed<<std::endl;
    }
    static void CheckAutonomousLife(int seconds=600,unsigned seed=20260915u)
    {
        PrototypeWorld world(nullptr,1280,720,seed);
        CheckOutletCoverage(world);
        std::set<int> fed, districts, rested, restDistricts;
        std::set<int> watered, waterDistricts;
        std::vector<float> previousHydration(world.m_Residents.size(),100.f);
        std::set<int> passengers;
        int pavement=0,crossing=0,lane=0,idle=0;
        for(int tick=0;tick<seconds*4;++tick) {
            world.Update(.25f);
            for(const auto& car:world.m_Cars) if(car.passenger>=0) passengers.insert(car.passenger);
            for(int i=0;i<int(world.m_Residents.size());++i) {
                const auto& resident=world.m_Residents[i];
                if(resident.car<0 && resident.IsAutonomous() && resident.interior.model<0 && !resident.usesBuildingSurface) {
                    const PrototypeWorld::WalkTile p{{int(std::lround(resident.worldX)),int(std::lround(resident.worldY))}};
                    if(world.MotorRoad(p)) {
                        if(world.TrafficAt(p)&PrototypeWorld::Crossing) ++crossing;
                        else {++lane;if(!resident.walking) ++idle;}
                    } else if(resident.walking) ++pavement;
                }
                if(resident.rest==PrototypeWorld::ResidentRest::Sleeping && rested.insert(i).second) {
                    const auto home=world.ResidentHomeEntrance(resident);
                    assert(resident.interior.model==home.model && resident.interior.facility==home.facility &&
                        resident.interior.index==home.index && resident.floor==0);
                    restDistricts.insert(world.GetWorkSite(resident.home).district);
                }
                if(resident.hydration>previousHydration[i] && watered.insert(i).second)
                    waterDistricts.insert(world.GetWorkSite(resident.home).district);
                previousHydration[i]=resident.hydration;
                if(!resident.mealsToday || !fed.insert(i).second) continue;
                districts.insert(world.GetWorkSite(resident.home).district);
            }
        }
        std::cout<<"WALK samples offRoad="<<pavement<<" crossing="<<crossing<<" lane="<<lane<<" idle="<<idle<<std::endl;
        std::cout<<"Autonomous passengers "<<passengers.size()<<std::endl;
        std::cout<<"Autonomous meals over "<<seconds<<" seconds: "<<fed.size()<<" residents in "
                 <<districts.size()<<" districts"<<std::endl;
        std::cout<<"Autonomous rest over "<<seconds<<" seconds: "<<rested.size()<<" residents in "
                 <<restDistricts.size()<<" districts"<<std::endl;
        std::cout<<"Autonomous drinking over "<<seconds<<" seconds: "<<watered.size()<<" residents in "
                 <<waterDistricts.size()<<" districts"<<std::endl;
        int markets=0,meetings=0,arrivals=0;
        for(const auto& npc:world.m_Residents) {
            if(npc.market>=0) ++markets;
            if(npc.lastMarketVisit>=0.f) ++arrivals;
        }
        int traders=0, outstanding=0, ties=0, mutual=0;
        for(const auto& peer:world.m_PeerMemories) {
            const auto& memory=peer.second.social;
            const int a=peer.first.first,b=peer.first.second;
            if(b>=0 && world.m_Residents[a].IsAutonomous() && world.m_Residents[b].IsAutonomous() &&
               PrototypeWorld::HasPersonalBond(peer.second)) {
                ++ties;
                const auto back=world.m_PeerMemories.find({b,a});
                if(a<b && back!=world.m_PeerMemories.end() && PrototypeWorld::HasPersonalBond(back->second)) ++mutual;
            }
            if(memory.lastTrade>=0.f && peer.first.first<peer.first.second) ++traders;
            if(memory.lastTalk>=0.f && peer.first.first<peer.first.second) ++meetings;
            assert(memory.cropDebt>=0 && memory.cropDebt<=3);
            outstanding+=memory.cropDebt;
        }
        std::cout<<"Earned ties (directed): "<<ties<<", mutually close pairs: "<<mutual<<std::endl;
        std::cout<<"Residents near markets "<<markets<<", arrived "<<arrivals<<", encounters "<<meetings<<std::endl;
        std::cout<<"Resident trade pairs: "<<traders<<", outstanding crop units: "<<outstanding<<std::endl;
        std::cout<<"Autonomous living residents: "<<std::count_if(world.m_Residents.begin(),world.m_Residents.end(),
            [](const auto& n){return n.IsAutonomous();})<<" / "<<world.m_Residents.size()<<std::endl;
        if(seconds>=3600) for(int i=0;i<int(world.m_Residents.size());++i) if(!rested.count(i) || !watered.count(i)) {
            const auto& n=world.m_Residents[i];
            const auto p=world.GetWorkSite(n.home).access;
            std::cerr<<"resident "<<i<<" at "<<n.worldX<<","<<n.worldY<<" goal "<<n.goalX<<","<<n.goalY
                <<" home "<<p[0]<<","<<p[1]<<" health "<<n.health<<" hydration "<<n.hydration
                <<" rest "<<int(n.rest)<<" fatigue "<<n.fatigue<<" threat "<<n.threatWait<<" guard "<<n.retreatGuard
                <<" route "<<n.workRoute.size()<<" dest "<<n.workDestination<<" drinking "<<watered.count(i)
                <<" slept "<<rested.count(i)<<" inside "<<n.interior.model<<" elevation "<<n.elevation<<"\n";
        }
        // In the full multi-day simulation, most road exposure should be on
        // marked crossings. Unmarked gaps and bridge edges are counted in lane.
        if(seconds>=3600) assert(lane<crossing);
        if(seconds>=3600) assert(watered.size()==world.m_Residents.size());
        if(seconds>=3600) assert(rested.size()==world.m_Residents.size() && restDistricts.size()==29);
        assert(districts.size()>=2 && world.ResourceLoad()==0);
        if(seconds>=3600) for(int i=0;i<int(world.m_Residents.size());++i) if(!fed.count(i)) {
            const auto& n=world.m_Residents[i];
            assert(n.home>=0 && n.field>=0);
            const auto home=world.GetWorkSite(n.home).access,field=world.GetWorkSite(n.field).access;
            std::cerr<<"Unfed resident "<<i<<" at "<<n.worldX<<","<<n.worldY<<" goal "<<n.goalX<<","<<n.goalY
                     <<" home "<<home[0]<<","<<home[1]<<" field "<<field[0]<<","<<field[1]
                     <<" route "<<n.workRoute.size()<<" crops "<<n.belongings[5]<<" work "<<n.workDone<<"\n";
        }
        if(seconds>=3600) {
            assert(fed.size()==world.m_Residents.size() && districts.size()==29);
            const auto path=SaveFixturePath();
            assert(world.SaveGame(path,true));
            auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(restored && restored->m_Remains.size()==world.m_Remains.size() &&
                   restored->m_PeerMemories.size()==world.m_PeerMemories.size());
            for(int i=0;i<int(world.m_Residents.size());++i) {
                const auto& a=world.m_Residents[i];
                const auto& b=restored->m_Residents[i];
                assert(a.home==b.home && a.lostFriend==b.lostFriend && a.mournUntil==b.mournUntil && a.deathCause==b.deathCause &&
                    a.belongings==b.belongings && a.homeSupplies==b.homeSupplies && a.pantry==b.pantry &&
                    a.drinkingWater==b.drinkingWater && a.homeWater==b.homeWater);
            }
            for(const auto& pair:world.m_PeerMemories) {
                const auto& after=restored->m_PeerMemories.at(pair.first);
                assert(PrototypeWorld::HasPersonalBond(pair.second)==PrototypeWorld::HasPersonalBond(after));
                assert(pair.second.liking==after.liking && pair.second.social.cropDebt==after.social.cropDebt &&
                       pair.second.social.trust==after.social.trust);
            }
            std::cout<<"PASS: long simulation restart, property, trade memories and deaths"<<std::endl;
        }
    }
    static void CheckWorkshopResearch()
    {
        wchar_t directory[MAX_PATH], name[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"clu",0,name));
        std::array<int,3> order={{0,1,2}};
        do {
            auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
            const int shop=w->m_LocalWorkshop, worker=w->m_LocalWorker;
            for(const auto& npc:w->m_Residents) assert(npc.personalKnowledge==0);
            auto reload=[&] {
                assert(w->SaveGame(name));
                w.reset();
                w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                assert(w);
            };
            StandAtFacility(*w,shop);
            bool seen[3]={};
            for(int source:order) {
                if(source==0) w->InspectFacility();
                if(source==1) w->StudyFacility();
                if(source==2) {
                    VisitResident(*w,worker);
                    w->Interact(true);
                    StandAtFacility(*w,shop);
                }
                seen[source]=true;
                if(source==order.front()) {
                    w->PioneerKnowledge();
                    assert(w->m_PlayerDiscovery==0);
                    reload();
                }
                assert(w->m_Facilities[shop].inspected==seen[0] && w->m_Facilities[shop].studied==seen[1]);
                assert(w->m_CityWorkshops[w->m_StartCity].heard==seen[2]);
                w->ShowJournal();
                const auto journal=Text(*w);
                assert((journal.find(L"현장 ·")!=std::wstring::npos)==seen[0]);
                assert((journal.find(L"정비서 ·")!=std::wstring::npos)==seen[1]);
                assert((journal.find(L"주민 전언 ·")!=std::wstring::npos)==seen[2]);
                if(seen[1] && (seen[0] || seen[2])) {
                    w->PioneerKnowledge();
                    assert(w->m_PlayerDiscovery==1);
                }
            }
            assert(w->m_PublicKnowledge==0 && w->m_Residents[worker].personalKnowledge==0);
            VisitResident(*w,worker);
            w->ShareKnowledge();
            assert(w->m_PublicKnowledge==1 && w->m_Residents[worker].personalKnowledge==1);
            if(order.front()==2 && order.back()==0) {
                reload();
                assert(w->m_PlayerDiscovery==1 && w->m_PublicKnowledge==1 && w->m_CityWorkshops[w->m_StartCity].heard);
                assert(w->m_Residents[worker].personalKnowledge==1);
                for(int i=0;i<300 && !w->m_Residents[worker].personalKnowledge;++i) w->Update(.2f);
                assert(w->m_Residents[worker].personalKnowledge==1);
                reload();
                const int trust=w->m_Residents[worker].relationship;
                w->ShareKnowledge();
                assert(w->m_Residents[worker].personalKnowledge==1 && w->m_Residents[worker].relationship==trust);
            }
        } while(std::next_permutation(order.begin(),order.end()));
        DeleteFileW(name);
        std::cout<<"PASS: six workshop clue orders, partial journal restore, public and individual learning restore"<<std::endl;
    }
    // Flood the same 20 cm grid as the collision model from the open main
    // entrance. Testing only the threshold misses inaccessible annexes.
    static void CheckInteriorLinks()
    {
        using namespace ModularBuildings;
        int checked=0;
        for(int id=0;id<ModelCount;++id) {
            const auto* layout=BuildingInterior::Get(id);
            if(!layout) continue;
            ++checked;
            const auto& model=*Get(id);
            Visibility view;
            view.activeFloor=0;view.hideRoof=true;view.cutaway=true;
            bool floorVisible=false;
            for(const auto& part:model.parts) {
                if(!PartVisible(part,view)) continue;
                assert(!ShellPart(part) && !SealedBay(part));
                if(part.role==Floor && !part.visualOnly) floorVisible=true;
            }
            assert(floorVisible);
            if(std::string(DefinitionAt(id).slug)=="detached_residence") {
                view.activeFloor=1;
                bool lowerWall=false;
                for(const auto& part:model.parts) if(PartVisible(part,view)) {
                    if(part.role==Floor) for(unsigned i=part.first;i<part.first+part.count;++i)
                        assert(model.Corner(part,i).x>=part.bounds.minimum.x-.001f);
                    if(part.role==Wall && part.floor==0) lowerWall=true;
                    assert(part.role!=Roof && !(part.floor==1 && ShellPart(part)));
                }
                assert(lowerWall);
                for(float x=-5.2f;x<-.8f;x+=.2f) for(float y=-2.2f;y<.75f;y+=.2f) {
                    float z;int floor;
                    assert(layout->TryMove(x,y,3.6f,z,0.f,&floor) && floor==1 && std::abs(z-3.6f)<.05f);
                }
            }
            const auto e=layout->entry;
            const auto lo=model.bounds.minimum,hi=model.bounds.maximum;
            const float step=BuildingInterior::Detail::CellSize;
            const int w=int((hi.x-lo.x)/step)+3,h=int((hi.y-lo.y)/step)+3;
            const int sx=int((e.x-lo.x)/step)+1,sy=int((e.y-lo.y)/step)+1;
            std::vector<unsigned char> cells(w*h);
            int inside=0;
            for(int i=0;i<w*h;++i) {
                const float x=e.x+(i%w-sx)*step,y=e.y+(i/w-sy)*step;
                float z;int floor;
                if(!layout->TryMove(x,y,e.z,z,1.f,&floor) || floor!=0) continue;
                // The ambulance ramp outside the clinic is not an interior slab.
                cells[i]=layout->IsFlatInteriorSpot({x,y,z},0)?2:1;
                if(cells[i]==2) ++inside;
            }
            const int start=sy*w+sx;
            assert(cells[start]);
            std::vector<int> queue{start};
            if(cells[start]==2) --inside;
            cells[start]=0;
            for(size_t j=0;j<queue.size();++j) for(int d:{1,-1,w,-w}) {
                const int i=queue[j]+d;
                if(i<0 || i>=w*h || !cells[i]) continue;
                if(cells[i]==2) --inside;
                cells[i]=0;queue.push_back(i);
            }
            if(inside>25) std::cerr<<DefinitionAt(id).slug<<" isolated floor cells "<<inside<<"\n";
            assert(inside<=25); // at most one square metre of sampling slivers
        }
        assert(checked>=35);
        std::cout<<"PASS: ground-floor links and cutaway visibility for "<<checked<<" models\n";
    }

    static void CheckSoundscape()
    {
        using C=GameSound::Cue;
        auto ptr=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        auto& w=*ptr;
        w.StartAtHome();w.DismissDialogue();w.TakeSoundEvents();
        assert(ApproachFurniture(w,SupplyMesh::Fridge) && w.OpenFridge());
        assert(w.TakeSoundEvents()&GameSound::bit(C::Seal));
        w.UpdateSoundscape(.2f);
        assert(!w.SoundScene().cooling);
        bool found=false;
        for(auto& f:w.m_Facilities) if(f.type==TypeId(FacilityType::IntegratedPowerFacility)) {
            found=true;f.powerRestored=true;
        }
        assert(found);
        w.UpdateSoundscape(.2f);
        assert(w.TakeSoundEvents()&GameSound::bit(C::BootUp));
        w.DismissDialogue();
        assert(w.TakeSoundEvents()&GameSound::bit(C::FridgeClose));
        for(int i=0;i<10;++i) w.UpdateSoundscape(.2f);
        assert(w.SoundScene().cooling && w.SoundScene().vent>0);
        for(auto& f:w.m_Facilities) f.powerRestored=false;
        w.UpdateSoundscape(.2f);
        assert((w.TakeSoundEvents()&GameSound::bit(C::Blackout)) && !w.SoundScene().cooling && !w.SoundScene().vent);
        w.m_Stamina=4;w.m_Bleeding=true;w.m_Satiety=2;
        assert(w.SoundScene().distress>0 && w.SoundScene().exertion>.8f);
        for(int i=0;i<60;++i) w.UpdateSoundscape(.2f);
        const auto needs=w.TakeSoundEvents();
        assert((needs&GameSound::bit(C::Groan)) && (needs&GameSound::bit(C::Hunger)));
        w.ItemSound(ItemArt::Glass);w.ItemSound(ItemArt::Fiber);w.ItemSound(ItemArt::Scrap);w.ItemSound(ItemArt::Fuel);
        const auto materials=w.TakeSoundEvents();
        for(auto cue:{C::Glass,C::Cloth,C::Metal,C::Plastic}) assert(materials&GameSound::bit(cue));
        w.SpatialSound(C::StepA,w.m_PlayerX-1,w.m_PlayerY,3.f);
        w.SpatialSound(C::StepA,w.m_PlayerX+2,w.m_PlayerY,3.f);
        assert(w.SoundScene().placement[int(C::StepA)].pan<0);
        auto& n=w.m_Residents.front();
        n.worldX=w.m_PlayerX;n.worldY=w.m_PlayerY;n.threatWait=0;n.machineRecovery=1;n.health=50;
        w.TakeSoundEvents();
        w.UpdateResidentThreat(n,-1,.1f);
        assert(w.TakeSoundEvents()&GameSound::bit(C::Cry));
        w.UpdateResidentThreat(n,-1,.1f);
        assert(!(w.TakeSoundEvents()&GameSound::bit(C::Cry)));
        std::cout<<"PASS: powered fridge, grid transitions, endurance, injury, hunger, materials, nearest footstep and single alarm"<<std::endl;
    }
    static void CheckStorageDay()
    {
        using namespace ItemArt;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        world->StartAtHome();world->DismissDialogue();
        const int home=world->PlayerHome();
        auto& stock=world->m_Resources;
        stock.fill(0);
        stock[Water]=stock[Ration]=12;
        stock[Fish]=3;
        world->m_Age.Add(Fish,1,.65f);world->m_Age.Add(Fish,2,0.f);
        world->OpenStorage();
        world->TransferStorage(false,Fish,false);
        world->TransferStorage(false,Fish,false);
        world->TransferStorage(false,Water,true);
        world->TransferStorage(false,Ration,true);
        assert(world->Shelf(true).total==26);
        world->DismissDialogue();
        int meals=0,drinks=0;
        auto take=[&](int item) {
            world->OpenStorage(item);
            world->TransferStorage(true,item,false);
            assert(world->m_Resources[item]==1);
            world->ShowResources();
            const auto& rows=world->BagItems();
            auto found=std::find_if(rows.begin(),rows.end(),[&](const auto& r){return r.item==item;});
            assert(found!=rows.end() && found-rows.begin()<4);
            world->UseBagSlot(int(found-rows.begin()));
            assert(!world->m_Resources[item]);
            world->DismissDialogue();
        };
        const auto file=SaveFixturePath();
        for(int frame=1;frame<=7200;++frame) {
            world->Update(.25f);
            assert(!world->IsIncapacitated() && world->PlayerHome()==home);
            if(world->m_Thirst<55.f) {take(Water);++drinks;}
            if(world->m_Satiety<55.f) {take(Ration);++meals;}
            if(frame==3600) {
                assert(world->m_PlayerLockers.at(home)[Fish]==1 && world->m_Resources[Fish]==1);
                assert(world->SaveGame(file,true));
                world.reset();
                world=PrototypeWorld::LoadGame(file,nullptr,1280,720);
                DeleteFileW(file.c_str());
                assert(world && world->WorldSeconds()==900.f);
            }
        }
        world->OpenStorage(Fish);
        assert(world->WorldSeconds()==1800.f && !world->m_Resources[Fish]);
        assert(world->m_PlayerLockers.at(home)[Fish]==1 && world->Shelf(true).total==25-meals-drinks);
        world->TransferStorage(true,Fish,true);
        assert(world->m_Resources[Fish]==1 && world->m_Age[Fish]>.8f);
        std::cout<<"PASS: 1800 simulated seconds with storage, meals "<<meals<<", drinks "<<drinks<<", spoilage and midpoint reload\n";
    }

    static void CheckStorage()
    {
        using W=PrototypeWorld;
        using namespace ItemArt;
        W w(nullptr,1280,720,20260915u);
        w.StartAtHome();w.DismissDialogue();
        const int home=w.PlayerHome();
        auto& bag=w.m_Resources;
        bag.fill(0);
        bag[Water]=3;bag[Fish]=2;bag[Flashlight]=1;
        w.m_FlashlightCharge=36.f;
        w.m_Age.Add(Fish,1,.8f);w.m_Age.Add(Fish,1,.2f);
        w.OpenStorage();
        assert(w.StorageOpen() && w.Shelf(false).total==6 && !w.Shelf(true).total);
        w.TransferStorage(false,Water,false);
        assert(bag[Water]==2 && w.m_PlayerLockers.at(home)[Water]==1);
        w.TransferStorage(true,Water,false);
        assert(bag[Water]==3 && !w.m_PlayerLockers.at(home)[Water]);
        w.TransferStorage(false,Water,true);
        w.TransferStorage(false,Fish,false);
        w.TransferStorage(false,Flashlight,true);
        assert(w.m_Age[Fish]==.2f && w.m_StoredAge.at(home)[Fish]==.8f && !w.m_FlashlightCharge);
        assert(w.Shelf(true).total==5 && w.Shelf(false).total==1);
        std::vector<W::MapPlace> places;
        w.BuildPlaces(places);
        assert(!places.empty() && places.front().kind==W::Residence && places.front().address.find(L"보관 5개")==0);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto restored=W::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path.c_str());
        assert(restored && !restored->StorageOpen());
        restored->OpenStorage();
        assert(restored->StorageOpen() && restored->Shelf(true).total==5);
        restored->TransferStorage(true,Flashlight,true);
        assert(restored->m_FlashlightCharge==36.f && restored->m_Resources[Flashlight]==1);
        restored->TransferStorage(true,Fish,true);
        assert(restored->m_Age[Fish]==.8f && restored->m_Age.lots.at(Fish).size()==2);
        bag[Wood]=118;w.OpenStorage();
        w.TransferStorage(true,Water,true);
        assert(w.ResourceLoad()==120 && bag[Water]==1 && w.m_PlayerLockers.at(home)[Water]==2);
        w.TransferStorage(true,Water,true);
        assert(bag[Water]==1 && w.Shelf(true).total==4);
        bag[Wood]=1;bag[Stone]=bag[Scrap]=bag[Ore]=bag[Herb]=1;
        w.OpenStorage();
        assert(w.Shelf(false).Pages()==2);
        w.TransferStorage(false,Water,true);
        assert(bag[Water]==1); // stale or hidden row
        w.TurnShelf(false,1);
        w.TransferStorage(false,Water,true);
        assert(!bag[Water] && w.m_PlayerLockers.at(home)[Water]==3);
        w.m_Interior={};StandAtFacility(w,w.m_LocalWorkshop);
        w.TransferStorage(true,Water,true);
        assert(!w.StorageOpen() && !bag[Water] && w.m_PlayerLockers.at(home)[Water]==3);
        w.OpenStorage();
        assert(w.StorageOpen() && !w.Shelf(true).total);
        w.TransferStorage(false,Wood,true);
        assert(w.m_PlayerLockers.at(w.m_LocalWorkshop)[Wood]==1 && !w.m_PlayerLockers.at(home)[Wood]);
        for(const auto& npc:w.m_Residents) if(npc.home>=0 && npc.home!=home) {
            w.m_Interior=w.HomeEntrance(npc.home);
            if(w.m_Interior.model<0) continue;
            w.DismissDialogue();w.OpenStorage();
            assert(!w.StorageOpen() && !w.m_PlayerLockers.count(npc.home));
            break;
        }
        std::cout<<"PASS: personal storage, mixed stacks, capacity, locations, permissions, saved charge and freshness\n";
    }

    static void CheckDailyControls()
    {
        using W=PrototypeWorld;
        using namespace ItemArt;
        W w(nullptr,1280,720,20260915u);
        w.StartAtHome();w.DismissDialogue();
        const int home=w.PlayerHome();
        w.m_Fatigue=70.f;
        w.ContextAction();assert(w.IsSleeping());
        w.ContextAction();assert(!w.IsSleeping());
        w.DismissDialogue();
        w.ShowInvestigation();
        assert(w.Investigating() && !w.Comparing());
        const auto cover=w.GetDialogueText();
        w.NextDialoguePage();
        assert(w.DialoguePage()==2 && w.m_DialogueRemaining==90.f);
        w.PreviousInvestigationPage();
        assert(w.DialoguePage()==1 && w.GetDialogueText()==cover);
        w.DismissDialogue();
        assert(!w.Investigating());
        auto& bag=w.m_Resources;
        bag[Fish]=3;
        w.m_Age.Add(Fish,1,.999f);
        w.m_Age.Add(Fish,2,.12f);
        w.TransferAge(home,Fish,true,2);
        bag[Fish]-=2;w.m_PlayerLockers[home][Fish]+=2;
        assert(w.m_Age[Fish]==.12f && w.m_StoredAge[home][Fish]==.999f);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto saved=W::LoadGame(path,nullptr,1280,720);
        assert(saved && saved->m_StoredAge[home].lots.at(Fish).size()==2);
        saved->m_WorldSeconds+=10.f;saved->AgeSupplies(10.f);
        assert(saved->m_PlayerLockers[home][Fish]==1 && saved->m_Resources[Fish]==1);
        assert(saved->m_StoredAge[home][Fish]>.12f && saved->m_StoredAge[home][Fish]<.2f);
        saved.reset();
        WriteOlderSave(path,54);
        auto legacy=W::LoadGame(path,nullptr,1280,720);
        assert(legacy && legacy->m_StoredAge[home][Fish]==.999f);
        ++legacy->m_PlayerLockers[home][Fish];
        legacy->m_WorldSeconds+=10.f;legacy->AgeSupplies(10.f);
        assert(legacy->m_PlayerLockers[home][Fish]==1 && legacy->m_StoredAge[home][Fish]<.1f);
        DeleteFileW(path.c_str());
        for(auto& f:w.m_Facilities) if(W::TraceType(f.type)>=0) {
            f.inspected=true;f.studied=true;f.exteriorObserved=true;
        }
        w.ShowInvestigation(2);
        assert(w.Comparing() && !w.m_CheckedPredictions);
        auto& shop=w.m_CityWorkshops[w.m_StartCity];
        w.m_Interior=w.HomeEntrance(shop.site);
        shop.stage=W::WorkshopStage::Powered;
        w.ShowInvestigation(2);assert(w.m_CheckedPredictions==1);
        w.ShowInvestigation(1);assert(w.m_Hypothesis==1);
        w.ShowInvestigation(2);assert(w.m_CheckedPredictions==3);
        w.m_PumpState=W::PumpState::Operational;
        w.ShowInvestigation();
        const auto mentions=[&](const wchar_t* text) {
            for(const auto& page:w.m_DialoguePages) if(page.find(text)!=std::wstring::npos) return true;
            return false;
        };
        assert(mentions(L"수동 펌프"));
        w.m_MorseCount=1;w.m_KnowsMorse=true;
        w.ShowInvestigation(1);
        assert(mentions(L"모스 신호") && !mentions(L"수동 펌프"));
        std::cout<<"PASS: E sleep and wake, split batches, spoilage, v54 import, investigation gates\n";
    }

    static void CheckLivingDetails()
    {
        using W=PrototypeWorld;
        using namespace ItemArt;
        W w(nullptr,1280,720,20260915u);
        w.StartAtHome();
        const int address=w.PlayerHome();
        assert(address>=0 && w.RoomKey()==address*17);
        auto& bag=w.m_Resources;
        bag.fill(0);
        bag[Jacket]=bag[Thread]=bag[Needle]=bag[CleanCloth]=1;
        w.m_Outfit=Jacket;
        w.m_PlayerMoving=true;w.AgeSupplies(120.f);w.m_PlayerMoving=false;
        assert(w.m_Age[Jacket]>0.f);
        w.ShowResources();
        auto slot=[&](int item) {
            for(int i=0;i<int(w.m_BagItems.size());++i)
                if(w.m_BagItems[i].item==item) { w.m_BagPage=i/4;return i%4; }
            return -1;
        };
        w.RepairBagSlot(slot(Jacket));
        assert(!w.m_Age[Jacket] && !bag[Thread] && !bag[CleanCloth] && bag[Needle]);
        const auto efficiency=w.SleepEfficiency();
        w.m_Wetness=80.f;assert(w.SleepEfficiency()<efficiency);w.m_Wetness=0.f;
        bag[Fish]=bag[Ration]=1;
        w.m_Age[Fish]=.991f;
        w.m_PlayerLockers[address][Bread]=2;
        w.m_StoredAge[address][Bread]=.45f;
        w.m_WorldSeconds=20.f;w.AgeSupplies(20.f);
        assert(!bag[Fish] && bag[Ration] && w.m_StoredAge[address][Bread]>.45f);
        w.ShowResources();
        w.BeginPlacement(slot(Ration));
        assert(w.m_PlaceItem==Ration && !w.PlaceAt(w.m_PlayerX+2,w.m_PlayerY) && bag[Ration]);
        W::MovementLocation target{};
        int facing=0;
        assert(w.FindGroundPlacement(target,facing,true));
        assert(w.PlaceAt(target.x,target.y) && !bag[Ration] && w.m_Dropped.size()==1);
        w.DismissDialogue();
        assert(w.CollectDrop(w.m_Dropped.front().id) && bag[Ration] && w.m_Dropped.empty());
        const auto original=w.RoomDecorations();
        bool moved=false;
        for(int i=0;i<int(original.size()) && !moved;++i) {
            const auto& piece=original[i];
            for(int turn=0;turn<8 && !moved;++turn) {
                const float a=turn*.78539816f;
                w.m_PlayerX=piece.x+WorldContent::MetresToTiles(1.08f*cosf(a));
                w.m_PlayerY=piece.y+WorldContent::MetresToTiles(1.08f*sinf(a));
                if(!w.CanMoveDecor(i)) continue;
                w.m_MoveDecor=i;w.m_PlaceRoom=w.RoomKey();
                for(int j=0;j<12 && !moved;++j) {
                    const float b=j*.52359878f;
                    moved=w.PlaceAt(piece.x+WorldContent::MetresToTiles(.16f*cosf(b)),
                                    piece.y+WorldContent::MetresToTiles(.16f*sinf(b)));
                }
            }
        }
        assert(moved && w.m_Placements.size()==1);
        w.StartAtHome();
        w.RecordMonitorEvent(w.m_StartCity,"pump_restored","급수");
        w.RecordMonitorEvent(w.m_StartCity,"pump_restored","급수");
        w.ShowFieldJournal();
        assert(w.m_Landmarks.size()==1 && Text(w).find(L"첫 급수 복구")!=std::wstring::npos);
        auto& source=w.m_Residents[1];
        auto& peer=w.m_PeerMemories[{0,1}];
        peer.liking=7;peer.social.trust=5;peer.social.lastTrade=10;
        w.Remember(source.social,W::SocialEvent::Witness,-1,w.m_WorldSeconds,1);
        const int reputation=w.m_Residents[0].social.reputation;
        source.walking=false;source.activity=0;
        w.MeetNeighbor(0,1);w.MeetNeighbor(0,1);
        assert(source.activity==13 && source.activityStart==w.m_WorldSeconds);
        assert(w.m_Residents[0].social.reputation==reputation+1);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Placements.size()==1 && restored->m_Landmarks.size()==1 &&
               restored->m_StoredAge.at(address)[Bread]==w.m_StoredAge.at(address)[Bread] &&
               restored->m_Notices.back().text==w.m_Notices.back().text);
        const int index=w.m_Placements.begin()->first.second;
        assert(restored->RoomDecorations()[index].x==w.RoomDecorations()[index].x &&
               restored->RoomDecorations()[index].y==w.RoomDecorations()[index].y);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: wear, repair, storage, spoilage, placement, room replay, witness, chronicle, saved details\n";
    }

    static void CheckHousehold()
    {
        using namespace ItemArt;
        PrototypeWorld w(nullptr,1280,720,20260915u);
        auto& bag=w.m_Resources;
        bag.fill(0);
        bag[Thread]=bag[Needle]=1;
        bag[CleanCloth]=2;
        // The ready bandage is on the first page. Without thread, a needle
        // and clean cloth still allow spinning thread on a later page.
        w.TryHouseholdItem(Needle);
        assert(w.m_CraftPage==0 && w.RecipeRows()[1].ready);
        w.DismissDialogue();
        bag[Thread]=0;
        w.TryHouseholdItem(Needle);
        assert(w.RecipeRows()[2].item==Thread && w.RecipeRows()[2].ready);
        w.DismissDialogue();
        w.m_CraftPage=0;
        bag.fill(0);
        bag[Water]=bag[Bandage]=bag[Workwear]=bag[Boots]=bag[Stone]=bag[Pot]=1;
        w.ShowResources();
        const auto full=w.BagItems().size();
        std::set<int> filtered;
        for(int category=1;category<PrototypeWorld::GroupCount;++category) {
            w.CycleBagFilter();
            assert(w.FilteringBag() && w.BagPage()==0);
            for(auto& row:w.BagItems()) assert(w.ItemGroup(row.item)==category && filtered.insert(row.item).second);
        }
        w.CycleBagFilter();assert(!w.FilteringBag() && w.BagItems().size()==full && full==filtered.size());
        w.DismissDialogue();
        w.OpenWardrobe();assert(w.BagItems().size()==2);
        w.UseBagSlot(0);w.UseBagSlot(1);
        assert(w.BagOpen() && w.Outfit()==Workwear && w.m_Boots && w.ResourceLoad()==6);
        w.UseBagSlot(0);w.UseBagSlot(1);
        assert(w.BagOpen() && w.Outfit()==-1 && !w.m_Boots);
        w.DismissDialogue();
        bag.fill(0);
        w.ShowResources();w.OpenCrafting();
        assert(!w.BagOpen() && w.CraftingOpen() && !w.RecipeRows()[0].ready &&
               w.RecipeRows()[0].item==ClothWrap && w.FavoriteCraftItem()==-1);
        w.SelectRecipe(0);
        assert(w.m_Recipe<0 && w.ResourceLoad()==0);
        bag[Crop]=1;w.m_CraftPage=7;w.OpenCrafting();w.SelectRecipe(0);
        w.m_WorldSeconds+=3;w.StepHousehold(3);
        assert(!bag[Crop] && bag[Seed]==1 && w.ResourceLoad()==1);
        bag.fill(0);w.m_CraftPage=0;
        bag[CleanCloth]=1;
        w.OpenCrafting();w.SelectRecipe(0,true);
        assert(w.m_FavoriteRecipe==0 && w.m_CraftingOpen);
        assert(w.RecipeRows()[0].favorite && w.RecipeRows()[0].ready && w.FavoriteCraftItem()==ClothWrap);
        w.CycleCrafting();assert(w.CraftPage()==1 && w.RecipeRows()[0].item==CleanCloth);
        w.SelectRecipe(3);
        assert(w.m_Recipe==0 && bag[CleanCloth]==1);
        w.CancelCrafting();
        assert(w.m_Recipe<0 && bag[CleanCloth]==1 && !bag[ClothWrap]);
        w.m_CraftPage=0;
        w.OpenCrafting();w.SelectRecipe(0);w.m_WorldSeconds+=1.f;w.m_MoveUp=true;w.StepHousehold(.2f);w.m_MoveUp=false;
        assert(w.m_InterruptedRecipe==0 && w.m_InterruptedSeconds==1.f);
        const auto pausedPath=SaveFixturePath();
        assert(w.SaveGame(pausedPath,true));
        auto resumed=PrototypeWorld::LoadGame(pausedPath,nullptr,1280,720);
        assert(resumed && resumed->m_InterruptedSeconds==1.f);
        resumed->OpenCrafting();resumed->SelectRecipe(0);
        assert(resumed->m_CookUntil==resumed->m_WorldSeconds+1.f);
        resumed.reset();
        assert(w.m_Recipe<0 && bag[CleanCloth]==1 && !bag[ClothWrap]);
        w.OpenCrafting();w.SelectRecipe(0);
        w.m_WorldSeconds+=3;w.StepHousehold(3);
        assert(!bag[CleanCloth] && bag[ClothWrap]==1 && w.m_Recipe<0);
        w.m_Bleeding=true;w.m_Health=60.f;
        w.TryHouseholdItem(ClothWrap);
        assert(!w.m_Bleeding && !bag[ClothWrap] && w.m_Wrapped && w.m_Health>60.f);
        bag[CleanCloth]=bag[Thread]=bag[Needle]=1;
        w.OpenCrafting();w.SelectRecipe(1);
        bag[Thread]=0;
        w.m_WorldSeconds+=3;w.StepHousehold(3);
        assert(!bag[Bandage] && bag[Needle]==1 && bag[CleanCloth]==1);
        bag[Thread]=1;
        w.OpenCrafting();w.SelectRecipe(1);
        w.m_WorldSeconds+=3;w.StepHousehold(3);
        assert(bag[Bandage]==1 && bag[Needle]==1 && !bag[CleanCloth] && !bag[Thread]);
        bag[Flashlight]=1;bag[Battery]=2;
        w.TryHouseholdItem(Flashlight);
        assert(w.LightOn() && bag[Battery]==1 && bag[SpentBattery]==1);
        w.StepHousehold(60.f);
        const float before=w.m_FlashlightCharge;
        w.m_Sleeping=true;w.ToggleFlashlight();
        assert(w.LightOn() && before==w.m_FlashlightCharge);
        w.m_Sleeping=false;w.ToggleFlashlight();
        w.StepHousehold(200.f);
        assert(!w.LightOn() && before==w.m_FlashlightCharge);
        w.ToggleFlashlight();w.StepHousehold(200.f);
        assert(!w.LightOn() && !w.m_FlashlightCharge && bag[Battery]==1);
        w.TryHouseholdItem(Battery);
        assert(w.LightOn() && !bag[Battery] && bag[SpentBattery]==2);
        bag[Jacket]=1;
        w.TryHouseholdItem(Jacket);assert(w.Outfit()==Jacket);
        w.TryHouseholdItem(Jacket);assert(w.Outfit()==-1);
        w.m_Satiety=w.m_Thirst=10.f;
        bag[Soup]=1;w.TryHouseholdItem(Soup);
        assert(!bag[Soup] && w.m_Satiety>10.f && w.m_Thirst>10.f);
        for(int page=0;page<(w.HouseholdRecipeCount()+2)/3;++page) {
            w.m_CraftPage=page;w.OpenCrafting();
            assert(w.m_DialoguePages.size()==1);
        }
        w.DismissDialogue();
        bag.fill(0);
        bag[Flashlight]=2;
        w.m_FlashlightCharge=32.f;w.m_SpareLamps={74.f};
        w.m_HasGatheringTool=true;w.m_ToolUses=3;
        w.m_Stress=32.f;w.m_RecreationReady=w.m_WorldSeconds+20.f;
        w.ShowResources();w.DragBagSlot(0,2);
        assert(w.m_Dropped.size()==1 && w.m_Dropped[0].charge==32.f &&
               bag[Flashlight]==1 && w.m_FlashlightCharge==74.f && !w.LightOn());
        w.DismissDialogue();
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->m_Stress==32.f && loaded->m_RecreationReady==w.m_RecreationReady);
        assert(loaded->m_ToolUses==3 && loaded->m_Dropped.size()==1 &&
               loaded->m_Dropped[0].charge==32.f && loaded->m_FlashlightCharge==74.f);
        int id=loaded->m_Dropped[0].id;
        assert(!loaded->CollectDrop(id+1));
        assert(loaded->CollectDrop(id) && !loaded->CollectDrop(id) && loaded->m_SpareLamps[0]==32.f);
        auto lamps=loaded->RemoveLamps(2);
        loaded->m_Resources[Flashlight]=0;
        loaded->ReceiveLamps(lamps,2);
        loaded->m_Resources[Flashlight]=2;
        assert(loaded->m_FlashlightCharge==74.f && loaded->m_SpareLamps.back()==32.f);
        StandAtFacility(*loaded,loaded->m_LocalWorkshop);
        loaded->StoreResources();
        assert(!loaded->ResourceLoad() && loaded->m_FlashlightCharge==0.f && loaded->m_SpareLamps.empty());
        loaded->StoreResources();
        assert(loaded->ResourceLoad()==2 && loaded->m_FlashlightCharge==74.f && loaded->m_SpareLamps.back()==32.f);
        loaded->m_SpareLamps.push_back(99.f);
        assert(!loaded->SaveGame(path)); // must leave previous valid file untouched
        loaded->m_SpareLamps.pop_back();
        loaded->m_FlashlightCharge=0.f;
        loaded->TryHouseholdItem(Flashlight);
        assert(loaded->LightOn() && loaded->m_FlashlightCharge==32.f && loaded->m_SpareLamps.front()==0.f);
        loaded->m_HasGatheringTool=true;loaded->m_ToolUses=0;
        loaded->m_Resources[ItemArt::Scrap]=1;loaded->ShowResources();
        for(int i=0;i<int(loaded->m_BagItems.size());++i) if(loaded->m_BagItems[i].item==ItemArt::Pick) {
            loaded->m_BagPage=i/4;loaded->UseBagSlot(i%4);break;
        }
        assert(loaded->m_ToolUses==PrototypeWorld::kPickLife && !loaded->m_Resources[ItemArt::Scrap]);
        loaded->m_Resources[Stone]=40;
        assert(loaded->LoadFactor()>1.f);
        WriteOlderSave(path,44);
        auto previous=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(previous && previous->m_Stress==0.f && previous->m_Dropped.size()==1);
        WriteOlderSave(path,43);
        auto old=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(old && old->m_Dropped.empty() && old->m_FlashlightCharge==74.f);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: household crafting, interrupt, favorite, tools, dressing, meal, lamp, injuries\n";
    }
    // Exercise the same collision path as walking from the entrance. Standing
    // at a fixture's centre would mask inaccessible furniture or a sealed aisle.
    static bool ApproachFurniture(PrototypeWorld& w,int kind,int only=-1)
    {
        const auto target=w.m_Interior;
        const auto* room=BuildingInterior::Get(target.model);
        if(!room) return false;
        const auto door=room->entry;
        const auto start=DoorWorldPosition(target,door.x,door.y+1.6f);
        float z;int floor;
        if(!room->TryMove(door.x,door.y+1.6f,door.z,z,0.f,&floor) || floor!=0) return false;
        constexpr int side=241,origin=side*(side/2)+side/2;
        const float step=WorldContent::MetresToTiles(.25f);
        std::vector<bool> seen(side*side);
        std::vector<int> cells{origin};
        seen[origin]=true;
        std::vector<int> furniture;
        const auto& decor=w.RoomDecorations();
        for(int i=0;i<int(decor.size());++i) if((only<0 || only==i) && SupplyMesh::kind(decor[i].asset)==kind) furniture.push_back(i);
        std::vector<bool> reachable(w.m_Loot.size()+1);
        for(size_t head=0;head<cells.size();++head) {
            const int cell=cells[head];
            const float x=start[0]+step*(cell%side-side/2),y=start[1]+step*(cell/side-side/2);
            w.m_PlayerX=x;w.m_PlayerY=y;w.m_PlayerElevation=z;w.m_PlayerFloor=0;
            w.m_Interior=target;w.m_PlayerUsesBuildingSurface=true;
            if(kind<0) {
                for(int i=0;i<int(w.m_Loot.size());++i)
                    if(!reachable[i] && w.InStarterReach(w.m_Loot[i].worldX,w.m_Loot[i].worldY)) reachable[i]=true;
                if(!reachable.back() && w.InStarterReach(w.m_CachePosition.x,w.m_CachePosition.y)) reachable.back()=true;
                if(std::all_of(reachable.begin(),reachable.end(),[](bool ok){return ok;})) return true;
            } else for(int index:furniture) if(w.CanReachFurniture(index,1.5f)) {
                w.InteractFurniture(index);
                return true;
            }
            if(cell%side==0 || cell%side==side-1 || cell/side==0 || cell/side==side-1) continue;
            for(int delta:{1,-1,side,-side}) {
                const int next=cell+delta;
                if(seen[next]) continue;
                const float nx=x+(next%side-cell%side)*step,ny=y+(next/side-cell/side)*step;
                const auto p=w.InteriorLocalPosition(target,nx,ny,z);
                if(!room->IsFlatInteriorSpot(p,0)) continue;
                w.m_PlayerX=x;w.m_PlayerY=y;w.m_PlayerElevation=z;w.m_PlayerFloor=0;w.m_Interior=target;
                if(!w.TryMovePlayer(nx,ny,target) || w.HomeAddress(w.m_Interior)!=w.HomeAddress(target) || w.m_PlayerFloor) continue;
                seen[next]=true;cells.push_back(next);
            }
        }
        std::cerr<<"No entry path for fixture "<<kind<<" model "<<target.model<<" cells "<<cells.size()<<"\n";
        return false;
    }
    // Walk to a different fixture once the entrance pickup is gone.
    static void GatherFromSite(PrototypeWorld& w)
    {
        const int site=w.FindNearbyFacility();
        assert(site>=0 && w.m_Interior.model<0);
        auto& f=w.m_Facilities[site];
        const auto rule=w.ResourceFor(f.type);
        const int before=w.ResourceLoad();
        w.GatherResource();
        if(w.ResourceLoad()!=before || !f.inspected || before>=120 || f.stock.resourceTaken>=rule.stock ||
           w.HarvestAt(f.stock,rule,0)>0) return;
        const auto outside=w.m_Interior;
        const float x=w.m_PlayerX,y=w.m_PlayerY,z=w.m_PlayerElevation;
        const int floor=w.m_PlayerFloor;
        const bool surface=w.m_PlayerUsesBuildingSurface;
        w.m_Interior=w.HomeEntrance(site);w.m_PlayerFloor=0;
        w.PrepareRoom();
        const auto fixtures=w.m_LootFixtures;
        for(int k:fixtures) {
            if(!w.ContainerFinds(k)[rule.item]) continue;
            w.DismissDialogue();
            assert(ApproachFurniture(w,SupplyMesh::kind(w.m_Decor[k].asset),k) && w.StorageOpen());
            w.TransferQuantity(true,rule.item,rule.amount-(w.ResourceLoad()-before));
            w.DismissDialogue();
            if(w.ResourceLoad()-before>=rule.amount) break;
        }
        w.m_Interior=outside;w.m_PlayerX=x;w.m_PlayerY=y;w.m_PlayerElevation=z;
        w.m_PlayerFloor=floor;w.m_PlayerUsesBuildingSurface=surface;
    }

    static void CheckContainers(unsigned seed)
    {
        using W=PrototypeWorld;
        using namespace ItemArt;
        auto ptr=std::make_unique<W>(nullptr,1280,720,seed);
        auto& w=*ptr;
        w.StartAtHome();w.DismissDialogue();
        assert(ApproachFurniture(w,SupplyMesh::Fridge) && w.StorageOpen());
        assert(!w.FridgePowered());
        const auto fridge=w.m_OpenBox;
        w.m_Resources.fill(0);
        w.m_Resources[Fish]=8;w.m_Resources[Scrap]=5;
        w.RefreshStorage();
        w.TransferQuantity(false,Scrap,2);
        assert(w.m_Resources[Scrap]==5 && w.Shelf(true).total==0);
        w.TransferQuantity(false,Fish,5);
        w.TransferQuantity(true,Fish,2);
        assert(w.Shelf(true).total==3 && w.m_Resources[Fish]==5);
        w.m_WorldSeconds+=60;w.AgeSupplies(60);
        auto& stored=w.m_Containers.at(fridge);
        assert(std::abs(stored.age[Fish]-w.m_Age[Fish])<.0001f);
        auto power=std::find_if(w.m_Facilities.begin(),w.m_Facilities.end(),[](const auto& f){
            return f.type==TypeId(FacilityType::IntegratedPowerFacility);
        });
        assert(power!=w.m_Facilities.end());
        auto before=stored.age[Fish];
        power->powerRestored=true;power->inspected=power->studied=power->exteriorObserved=true;
        w.m_WorldSeconds+=60;w.AgeSupplies(60);
        assert(w.FridgePowered() && stored.age[Fish]>before && stored.age[Fish]<w.m_Age[Fish]);
        w.DismissDialogue();
        assert(ApproachFurniture(w,SupplyMesh::Fridge) && w.GetDialogueText().find(L"냉장 중")!=std::wstring::npos);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->m_Containers.at(fridge).age[Fish]==stored.age[Fish]);
        WriteOlderSave(path,55);
        auto old=W::LoadGame(path,nullptr,1280,720);
        assert(old && old->m_Containers.empty() && old->m_Resources[Fish]==5);
        old.reset();loaded.reset();
        w.m_PlayerFloor=1;
        w.TransferQuantity(true,Fish,1);
        assert(!w.StorageOpen() && stored.items[Fish]==3);
        w.m_PlayerFloor=0;
        assert(ApproachFurniture(w,SupplyMesh::Pantry) && w.StorageOpen());
        assert(w.Shelf(true).total==0);
        w.TransferQuantity(false,Scrap,3);
        assert(w.Shelf(true).total==3 && w.m_Resources[Scrap]==2);
        w.DismissDialogue();
        w.m_Interior=w.HomeEntrance(w.m_LocalWorkshop);
        w.PrepareRoom();
        auto& shop=w.m_Facilities[w.m_LocalWorkshop];
        const auto rule=w.ResourceFor(shop.type);
        assert(w.m_LootFixtures.size()>=2 && rule.item==Wood);
        const auto key=w.m_LootFixtures.front();
        const auto& room=w.RoomDecorations();
        assert(ApproachFurniture(w,SupplyMesh::kind(room[key].asset),key));
        const int original=w.ContainerFinds(key)[Wood];
        assert(w.StorageOpen() && original>=2);
        w.TransferQuantity(true,Wood,2);
        assert(w.m_Resources[Wood]==2 && w.ContainerFinds(key)[Wood]==original-2);
        assert(w.m_Gesture==4 && w.m_GestureEnd>w.m_WorldSeconds);
        assert(w.SaveGame(path,true));
        loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded);
        loaded->PrepareRoom();
        assert(loaded->ContainerFinds(key)[Wood]==original-2);
        w.TransferStorage(true,Wood,true);
        w.TransferStorage(true,Wood,true);
        assert(w.m_Resources[Wood]==original && !w.ContainerFinds(key)[Wood]);
        assert(w.ContainerFinds(w.m_LootFixtures[1])[Wood]>0);
        int remaining=w.HarvestAt(shop.stock,rule,0);
        for(int k:w.m_LootFixtures) remaining+=w.ContainerFinds(k)[Wood];
        assert(remaining+shop.stock.resourceTaken==rule.stock);
        w.TransferQuantity(false,Scrap,1);
        const auto publicBox=w.m_OpenBox;
        const int home=w.PlayerHome();
        const float fishAge=stored.age[Fish];
        w.DismissDialogue();
        w.ApplyPlayerDamage(100.f);
        w.ResolvePlayerDeath();
        const auto& body=w.m_Remains.back();
        assert(!w.m_Containers.count(fridge) && w.m_Containers.at(publicBox).items[Scrap]==1);
        assert(body.lockers.at(home)[Fish]==3 && body.lockers.at(home)[Scrap]==3);
        assert(body.storedAge.at(home)[Fish]==fishAge);
        assert(w.SaveGame(path,true));
        loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->m_Containers.at(publicBox).items[Scrap]==1);
        assert(loaded->m_Remains.back().lockers.at(home)[Fish]==3);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: physical containers, fridge power, exact transfers, dispersed stock, migration "<<seed<<std::endl;
    }

    static void CheckRoomSupplies(unsigned seed)
    {
        PrototypeWorld w(nullptr,1280,720,seed);
        w.m_Interior=w.HomeEntrance(w.PlayerHome());
        assert(w.RoomSupplies().empty());
        assert(!w.RoomDecorations().empty());
        assert(w.HouseDoorPrompt(w.m_Interior,false).find(L"내 집")!=std::wstring::npos);
        BesideHomeBed(w,w.m_Interior);
        w.DismissDialogue();
        w.InteractFurniture(w.NearbyRestFurniture());
        assert(w.IsSleeping());
        w.ToggleSleep();
        assert(ApproachFurniture(w,-1));
        w.m_Resources[ItemArt::Grain]=1;
        assert(ApproachFurniture(w,SupplyMesh::Kitchen) && w.CraftingOpen());
        w.SelectRecipe(0);
        assert(w.m_Recipe>=0);
        w.m_WorldSeconds+=3.f;w.StepHousehold(3.f);
        assert(w.m_Resources[ItemArt::Flour]==1 && !w.m_Resources[ItemArt::Grain]);
        w.m_Contamination=72.f;w.m_Stress=40.f;
        w.m_Resources[ItemArt::Water]=1;
        assert(ApproachFurniture(w,SupplyMesh::WashBasin));
        assert(w.m_Contamination==34.f && w.m_Stress<40.f && !w.m_Resources[ItemArt::Water] && w.m_Resources[ItemArt::EmptyBottle]);
        assert(ApproachFurniture(w,SupplyMesh::WashBasin) && w.m_Contamination==34.f);
        w.m_Resources.fill(0);
        w.m_Interior={};w.m_PlayerUsesBuildingSurface=false;
        w.ShowLocation();
        assert(Text(w).find(L"귀가")!=std::wstring::npos);
        for(const auto& resident:w.m_Residents) if(resident.home>=0 && !w.IsPlayersHome(resident.home)) {
            w.m_Interior=w.HomeEntrance(resident.home);
            if(w.m_Interior.model<0) continue;
            assert(w.RoomSupplies().empty() && !w.RoomDecorations().empty());
            assert(!w.CanShareFurniture(resident.home));
            assert(w.HouseDoorPrompt(w.m_Interior,false).find(L"의 집")!=std::wstring::npos);
            BesideHomeBed(w,w.m_Interior);
            w.ToggleSleep();
            assert(!w.IsSleeping());
            break;
        }
        int washSite=-1,washUsed=0;
        int checked=0,placed=0,total=0,example=-1,fixtures=0,decorated=0,props=0;
        std::array<bool,40> seen{};
        const int sites=int(w.m_Facilities.size()+w.m_Buildings.size());
        for(int site=0;site<sites;++site) {
            const auto target=w.HomeEntrance(site);
            const int type=target.facility?w.m_Facilities[target.index].type:w.m_Buildings[target.index].appearance;
            if(seen[type] || target.model<0 || w.IsPlayersHome(site) || w.HomeResident(site)>=0) continue;
            const auto* layout=BuildingInterior::Get(target.model);
            if(!layout) continue;
            seen[type]=true;
            w.m_Interior=target;
            ++checked;
            const auto& supplies=w.RoomSupplies();
            const auto& decor=w.RoomDecorations();
            const auto rule=w.ResourceFor(type);
            if(rule.item>=0 && w.SupplyKey()>=0) {
                const auto& stock=w.GetWorkSite(site).stock;
                int available=w.HarvestAt(stock,rule,0);
                for(int k:w.m_LootFixtures) available+=w.ContainerFinds(k)[rule.item];
                if(available+stock.resourceTaken!=rule.stock)
                    std::cerr<<"Stock mismatch type "<<type<<" fixtures "<<w.m_LootFixtures.size()<<std::endl;
                assert(available+stock.resourceTaken==rule.stock);
            }
            if(!decor.empty()) ++decorated;
            else std::cerr<<"No decor type "<<type<<"\n";
            props+=int(decor.size());
            for(const auto& object:decor) {
                assert(object.asset>=SupplyMesh::Bed && object.asset<SupplyMesh::AssetCount);
                const auto& mesh=SupplyMesh::asset(object.asset);
                assert(mesh.bounds.minimum.x>=-object.w && mesh.bounds.maximum.x<=object.w &&
                       mesh.bounds.minimum.y>=-object.d && mesh.bounds.maximum.y<=object.d);
                assert(layout->IsFlatInteriorSpot(w.InteriorLocalPosition(target,object.x,object.y,object.z),0));
                w.m_PlayerX=object.x;w.m_PlayerY=object.y;w.m_PlayerElevation=object.z;
                assert(w.NearbySupply()<0);
            }
            if(supplies.empty()) {std::cerr<<"Empty type "<<type<<" model "<<target.model<<"\n";continue;}
            ++placed;
            total+=int(supplies.size());
            std::array<bool,ItemArt::Count> kinds{};
            assert(supplies.size()<=6);
            for(const auto& pickup:supplies) {
                assert(pickup.item>=0 && pickup.item<ItemArt::Count && !kinds[pickup.item]);
                kinds[pickup.item]=true;
            }
            if(type==TypeId(FacilityType::DailySupplyShop) || type==TypeId(FacilityType::CommonStorage) ||
               type==TypeId(FacilityType::TransitTerminal) || type==TypeId(FacilityType::IntegratedPowerFacility))
                assert(kinds[ItemArt::Cell]);
            if(type==5) assert(kinds[ItemArt::MedicalSupplies] && kinds[ItemArt::Medkit]);
            if(type==6) assert(kinds[ItemArt::Record]);
            if(type==20) {
                assert(supplies.front().item==ItemArt::MachinePart);
                w.m_Resources[ItemArt::Scrap]=1;
                assert(ApproachFurniture(w,SupplyMesh::ToolDesk) && w.CraftingOpen());
                w.SelectRecipe(1);
                w.m_WorldSeconds+=3.f;w.StepHousehold(3.f);
                assert(!w.m_Resources[ItemArt::Scrap] && w.m_Resources[ItemArt::Needle]==1);
                w.m_Resources.fill(0);
            }
            if(type==10) {
                w.m_Contamination=70.f;
                const auto wash=w.GetWorkSite(site);
                const int stock=wash.stock.resourceTaken;
                assert(ApproachFurniture(w,SupplyMesh::WashBasin));
                assert(wash.stock.resourceTaken==stock+1 && w.m_Contamination==15.f);
                washSite=site;washUsed=wash.stock.resourceTaken;
            }
            if(example<0 || type==5) example=site;
            for(const auto& supply:supplies) {
                if(supply.fixture>=0) {
                    ++fixtures;
                    assert(SupplyMesh::asset(supply.fixture).bounds.maximum.z>=SupplyMesh::CounterHeight);
                }
                const auto& mesh=SupplyMesh::asset(supply.item);
                assert(mesh.vertices.size()>=36 && mesh.vertices.size()%3==0 && mesh.bounds.maximum.z>.1f);
                assert(layout->IsFlatInteriorSpot(supply.feet,0));
                w.m_PlayerX=supply.x;w.m_PlayerY=supply.y;w.m_PlayerElevation=supply.feet.z;
                assert(w.NearbySupply()>=0);
            }
        }
        std::cerr<<"Supply coverage "<<placed<<"/"<<checked<<" types, "<<total<<" objects, "<<fixtures<<" fixtures\n";
        std::cerr<<"Decor coverage "<<decorated<<"/"<<checked<<" types, "<<props<<" groups\n";
        assert(example>=0 && placed==checked && fixtures>0 && props>0);
        for(int item=0;item<ItemArt::Count;++item) {
            const auto& mesh=SupplyMesh::asset(item);
            assert(mesh.CornerCount()==mesh.vertices.size() && mesh.bounds.maximum.z>0);
        }
        w.m_Interior=w.HomeEntrance(example);
        for(int id=SupplyMesh::Bed;id<SupplyMesh::AssetCount;++id) {
            const auto& model=SupplyMesh::asset(id);
            assert(!model.vertices.empty() && model.vertices.size()%3==0);
            if(id>=SupplyMesh::Scatter && id<SupplyMesh::Cistern) assert(model.bounds.maximum.z<.05f);
            if(id>=SupplyMesh::Cistern && id<SupplyMesh::Pantry) assert(model.bounds.maximum.z>1.f);
            if(id>=SupplyMesh::Pantry && id<SupplyMesh::Outlet)
                assert(std::abs(model.bounds.maximum.z-SupplyMesh::pantryHeight(id-SupplyMesh::Pantry))<.002f);
            if(id>=SupplyMesh::Outlet && id<SupplyMesh::Shroud)
                assert(std::abs(model.bounds.maximum.z-1.375f)<.002f);
            if(id==SupplyMesh::Shroud) assert(std::abs(model.bounds.maximum.z-.285f)<.002f);
            if(id==SupplyMesh::Plaque) assert(model.bounds.maximum.z<.06f);
            if(id==SupplyMesh::Memorial) assert(std::abs(model.bounds.maximum.z-.58f)<.002f);
            if(id==SupplyMesh::PropertyBag) assert(std::abs(model.bounds.maximum.z-.368f)<.002f);
        }
        const auto original=w.RoomDecorations();
        auto item=w.RoomSupplies().front();
        w.m_PlayerX=item.x+(item.fixture>=0?.24f:0.f);w.m_PlayerY=item.y;w.m_PlayerElevation=item.feet.z;
        if(item.fixture>=0) assert(!w.TryMovePlayer(item.x,item.y,w.m_Interior));
        w.m_PlayerUsesBuildingSurface=true;
        w.m_Resources.fill(0);w.m_Resources[0]=120;
        w.QuickCollect();assert(!w.TakenSupplies());
        w.m_Resources.fill(0);
        assert(w.GetInteractionPrompt().find(ItemArt::Name(item.item))!=std::wstring::npos);
        float px,py;
        w.WorldToScreen(item.x,item.y,&px,&py);
        w.InteractAt(px,py+WorldContent::ProjectedHeight(item.feet.z+(item.fixture>=0?SupplyMesh::CounterHeight:0.f))+4.f);
        // Headless input has no presented pixel. Never guess a target from proximity.
        assert(!w.TakenSupplies() && !w.ResourceLoad());
        w.QuickCollect();
        assert(w.TakenSupplies()==1 && w.m_Resources[item.item]==1);
        assert(w.RoomSupplies().front().fixture==item.fixture);
        w.QuickCollect();assert(w.ResourceLoad()==1);
        w.GatherResource();assert(w.ResourceLoad()==1);
        w.m_PlayerFloor=1;assert(!w.TakenSupplies());w.m_PlayerFloor=0;
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->TakenSupplies()==1 && loaded->NearbySupply()<0);
        assert(loaded->RoomSupplies().front().item==item.item);
        assert(washSite>=0 && loaded->GetWorkSite(washSite).stock.resourceTaken==washUsed);
        const auto& restored=loaded->RoomDecorations();
        assert(restored.size()==original.size());
        for(size_t i=0;i<original.size();++i)
            assert(restored[i].asset==original[i].asset && restored[i].x==original[i].x && restored[i].y==original[i].y &&
                   restored[i].scatter==original[i].scatter && restored[i].scatterX==original[i].scatterX &&
                   restored[i].scatterY==original[i].scatterY);
        loaded.reset();
        WriteOlderSave(path,37);
        loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded && !loaded->TakenSupplies());
        loaded->m_Interior=loaded->HomeEntrance(loaded->PlayerHome());
        assert(ApproachFurniture(*loaded,-1));
        assert(ApproachFurniture(*loaded,SupplyMesh::Kitchen) && loaded->CraftingOpen());
        DeleteFileW(path.c_str());
        std::cout<<"PASS: 3D supplies, capacity, pickup, floor isolation and v37/v38 saves "<<seed<<"\n";
    }

    // Search with live collision and replay the resulting path from the exact
    // saved pose. Every step, including crossing the threshold, must succeed.
    template<class Goal>
    static void WalkHomeSegment(PrototypeWorld& w,Goal goal,const char* label)
    {
        using Pose=PrototypeWorld::MovementLocation;
        auto capture=[&]() -> Pose {
            return {w.m_PlayerX,w.m_PlayerY,w.m_PlayerElevation,w.m_PlayerFloor,
                    w.m_PlayerUsesBuildingSurface,w.m_Interior};
        };
        auto restore=[&](const Pose& p) {
            w.m_PlayerX=p.x;w.m_PlayerY=p.y;w.m_PlayerElevation=p.elevation;
            w.m_PlayerFloor=p.floor;w.m_PlayerUsesBuildingSurface=p.usesBuildingSurface;w.m_Interior=p.interior;
        };
        auto move=[&](float x,float y) {
            const auto nearby=w.m_Interior.model>=0?w.m_Interior:w.FindInteriorEntrance(true);
            return w.TryMovePlayer(x,y,nearby);
        };
        constexpr int side=241,start=side*side/2;
        const float step=WorldContent::MetresToTiles(.2f);
        std::vector<int> prev(side*side,-1),queue{start};
        std::vector<Pose> poses(side*side);
        poses[start]=capture();prev[start]=start;
        int end=-1;
        for(size_t i=0;i<queue.size();++i) {
            const int cell=queue[i];
            restore(poses[cell]);
            if(goal()) {end=cell;break;}
            if(cell%side==0 || cell%side==side-1 || cell/side==0 || cell/side==side-1) continue;
            for(int next:{cell-1,cell+1,cell-side,cell+side}) {
                if(prev[next]!=-1) continue;
                restore(poses[cell]);
                const float x=poses[start].x+(next%side-side/2)*step;
                const float y=poses[start].y+(next/side-side/2)*step;
                if(!move(x,y) || w.m_PlayerFloor!=0) continue;
                poses[next]=capture();prev[next]=cell;queue.push_back(next);
            }
        }
        std::cout<<"Home walk "<<label<<", reached "<<end<<", searched "<<queue.size()<<std::endl;
        assert(end>=0);
        std::vector<int> route;
        for(int cell=end;cell!=start;cell=prev[cell]) route.push_back(cell);
        restore(poses[start]);
        for(auto i=route.rbegin();i!=route.rend();++i) assert(move(poses[*i].x,poses[*i].y));
        assert(goal());
    }

    static void CheckFirstPump(unsigned seed)
    {
        using State=PrototypeWorld::PumpState;
        PrototypeWorld w(nullptr,1280,720,seed);
        const auto path=w.VillagePath({{w.m_StartX,w.m_StartY}},w.m_WaterPoint);
        assert(path.size()>1 && path.back()==w.m_WaterPoint && w.m_LocalWorkshop>=0);
        const int cell=(w.m_WaterPoint[1]+w.kWorldExtent)*w.kWorldSide+w.m_WaterPoint[0]+w.kWorldExtent;
        assert(!w.m_RoadClasses[cell] && !w.m_FacilityAccess[cell] && !w.m_BuildingAccess[cell]);
        assert(w.PumpGuide()[0].find(L"1/5")!=std::wstring::npos);
        // Follow consecutive road tiles with live acceleration and braking.
        auto walk=[&](const PrototypeWorld::WalkTile& tile) {
            const float dx=tile[0]-w.m_PlayerX,dy=tile[1]-w.m_PlayerY;
            if(std::hypot(dx,dy)<.08f) return;
            assert(std::hypot(dx,dy)<1.12f);
            const int x=int(std::lround(dx)),y=int(std::lround(dy));
            w.SetMoveKey(0,x-y<0);w.SetMoveKey(1,x-y>0);
            w.SetMoveKey(2,x+y>0);w.SetMoveKey(3,x+y<0);
            for(int n=0;n<28;++n) {
                const float left=x*(tile[0]-w.m_PlayerX)+y*(tile[1]-w.m_PlayerY);
                if(left<.022f) break;
                w.Update((std::min)(.2f,(left-.015f)/PlayerMotion::WalkSpeed));
            }
            for(int i=0;i<4;++i) w.SetMoveKey(i,false);
            w.Update(.2f);w.Update(.1f);
            assert(std::hypot(tile[0]-w.m_PlayerX,tile[1]-w.m_PlayerY)<.08f);
        };
        w.StartAtHome();
        const auto home=w.m_Interior;
        assert(home.model>=0 && w.StarterItemsVisible());
        const auto& bottle=w.m_Loot.front();
        WalkHomeSegment(w,[&] {return w.InStarterReach(bottle.worldX,bottle.worldY);},"pantry");
        const int water=w.m_Resources[ItemArt::Water];
        w.CollectGroundLoot(0);
        assert(bottle.collected && w.m_Resources[ItemArt::Water]==water+1);
        assert(w.PumpGuide()[1].find(L"식량")!=std::wstring::npos);
        for(int i:{1,2}) {
            const auto& supply=w.m_Loot[i];
            if(!w.InStarterReach(supply.worldX,supply.worldY))
                WalkHomeSegment(w,[&] {return w.InStarterReach(supply.worldX,supply.worldY);},"travel supplies");
            w.CollectGroundLoot(i);
            assert(supply.collected);
        }
        assert(w.PumpGuide()[1].find(L"출입문")!=std::wstring::npos);
        auto fromPack=[&](int item) {
            const int before=w.m_Resources[item];
            w.ShowResources();
            for(int i=0;i<int(w.m_BagItems.size());++i) if(w.m_BagItems[i].item==item) {
                w.m_BagPage=i/4;w.UseBagSlot(i%4);break;
            }
            assert(before>0 && w.m_Resources[item]==before-1);
            w.DismissDialogue();
        };
        auto tendNeeds=[&]() {
            if(w.m_Bleeding) {
                assert(w.PumpGuide()[0]==L"출혈 중");
                fromPack(ItemArt::Medkit);
                assert(!w.m_Bleeding);
            }
            if(w.m_Thirst<w.kLowNeed) {
                assert(w.PumpGuide()[0]==L"수분 부족");
                fromPack(ItemArt::Water);
                assert(w.m_Thirst>=w.kLowNeed);
            }
            if(w.m_Satiety<w.kLowNeed) {
                assert(w.PumpGuide()[0]==L"포만 부족");
                fromPack(ItemArt::Ration);
                assert(w.m_Satiety>=w.kLowNeed);
            }
        };
        const auto entry=ModularBuildings::MainEntry(home.model).position;
        WalkHomeSegment(w,[&] {
            const auto p=DoorLocalPosition(w,home);
            return w.FindInteriorEntrance().model==home.model && std::abs(p.x-entry.x)<.25f &&
                   p.y-entry.y>1.4f && p.y-entry.y<1.95f && !w.DoorSweepBlocked(home,0.f,1.f);
        },"front door");
        w.Interact();
        for(int i=0;i<15;++i) w.Update(.05f);
        std::cout<<"Home door opened "<<w.DoorProgress(home.facility,home.index)<<std::endl;
        assert(w.DoorProgress(home.facility,home.index)>.99f);
        const auto access=w.WorkAccess(w.m_StarterHome);
        WalkHomeSegment(w,[&] {return w.m_Interior.model<0 && !w.m_PlayerUsesBuildingSurface &&
            std::hypot(w.m_PlayerX-access[0],w.m_PlayerY-access[1])<.04f;},"street");
        const auto leave=w.VillagePath(access,{{w.m_StartX,w.m_StartY}});
        assert(!leave.empty());
        for(const auto& tile:leave) walk(tile);
        for(const auto& tile:path) walk(tile);
        tendNeeds();
        w.Interact();assert(w.m_WaterInspected && w.m_WaterServings==7);
        std::cout<<"Pump walk "<<path.size()<<" tiles, thirst "<<w.m_Thirst<<", satiety "<<w.m_Satiety
            <<", wood "<<w.m_Resources[0]<<", elapsed "<<w.m_WorldSeconds<<std::endl;
        assert(w.PumpGuide()[0].find(L"2/5")!=std::wstring::npos);
        assert(w.m_LocalWorker>=0);
        w.PrintGeneratedNpcDialogue(w.m_LocalWorker);
        assert(w.GetDialogueText().find(L"정비공방")!=std::wstring::npos && w.GetDialogueText().find(L"주황") == std::wstring::npos);
        w.DismissDialogue();
        w.UpdateMiniMap();
        assert(!w.UpdateMiniMap() && w.LocalMap().pixels.size()==200*114);
        assert(w.LocalMap().places.front().kind==PrototypeWorld::Residence);
        for(int i=0;i<int(w.m_Residents.size());++i) {
            auto& npc=w.m_Residents[i];
            if(!npc.IsAutonomous() || npc.home<0 || npc.home==w.PlayerHome() || npc.addressKnown || w.GetWorkSite(npc.home).inspected) continue;
            const auto size=w.LocalMap().places.size();
            w.LearnAddress(i);
            assert(w.UpdateMiniMap() && w.LocalMap().places.size()==size+1);
            assert(!w.UpdateMiniMap());
            break;
        }
        w.OpenStreetMap();
        const auto& map=w.MapView();
        assert(w.MapOpen() && map.places.size()>=2 && map.pixels.size()==map.Width*map.Height);
        const auto count=map.places.size();
        w.ChangeMapPage(-1);assert(map.first==0);
        w.SelectMapPlace(6);assert(w.MapOpen());
        const auto first=map.places.front().name;
        w.SelectMapPlace(0);assert(!w.MapOpen() && w.PumpGuide()[0]==first);
        w.OpenStreetMap();assert(w.MapView().places.size()==count);
        w.SelectMapPlace(-1);assert(!w.MapOpen() && w.m_Destination.name.empty());
        const auto thirst=w.m_Thirst;w.m_Thirst=10;
        assert(w.PumpGuide()[0]==L"수분 부족");w.m_Thirst=thirst;
        for(auto it=path.rbegin();it!=path.rend();++it) walk(*it);
        for(const auto& tile:w.m_WorkshopPath) walk(tile);
        tendNeeds();
        assert(w.FindNearbyFacility()==w.m_LocalWorkshop);
        w.InspectFacility();w.StudyFacility();
        assert(w.m_Facilities[w.m_LocalWorkshop].studied);
        assert(w.PumpGuide()[0].find(L"3/5")!=std::wstring::npos);
        w.GatherResource();
        assert(w.TakeSoundEvents() & GameSound::bit(GameSound::Cue::Gather));
        const int wood=w.m_Resources[ItemArt::Wood];
        assert(wood>=2 && w.PumpGuide()[0].find(L"4/5")!=std::wstring::npos);
        for(auto it=w.m_WorkshopPath.rbegin();it!=w.m_WorkshopPath.rend();++it) walk(*it);
        for(const auto& tile:path) walk(tile);
        tendNeeds();
        w.UseSite(false);assert(w.m_PumpState==State::Diagnosed);
        w.m_Resources[ItemArt::Wood]=1;
        w.UseSite(false);assert(w.m_PumpState==State::Diagnosed && w.m_Resources[ItemArt::Wood]==1);
        assert(!(w.TakeSoundEvents() & GameSound::bit(GameSound::Cue::Repair)));
        w.m_Resources[ItemArt::Wood]=wood;
        w.UseSite(false);
        assert(w.TakeSoundEvents() & GameSound::bit(GameSound::Cue::Repair));
        assert(w.m_PumpState==State::Repaired && w.m_Resources[ItemArt::Wood]==wood-2);
        assert(w.PumpGuide()[0].find(L"5/5")!=std::wstring::npos);
        wchar_t directory[MAX_PATH],name[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"rsc",0,name));
        assert(w.SaveGame(name));
        auto loaded=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(loaded && loaded->m_PumpState==State::Repaired && loaded->PumpGuide()==w.PumpGuide());
        loaded->UseSite(false);
        assert(loaded->TakeSoundEvents()==(GameSound::bit(GameSound::Cue::Pump)|GameSound::bit(GameSound::Cue::Restored)));
        assert(loaded->m_PumpState==State::Operational && loaded->m_WaterServings==8 && loaded->m_PumpReserve==7);
        assert(loaded->PumpGuide()[2].find(L"가득")!=std::wstring::npos);
        loaded->UseSite(false);
        assert(!loaded->TakeSoundEvents());
        assert(loaded->m_PumpReserve==7 && loaded->m_Resources[ItemArt::Wood]==wood-2);
        assert(loaded->SaveGame(name));loaded.reset();
        loaded=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(loaded && loaded->PumpGuide()[0].find(L"복구 완료")!=std::wstring::npos);
        assert(DeleteFileW(name));
        const int id=loaded->m_LocalWorker;assert(id>=0);
        loaded->PrintGeneratedNpcDialogue(id);
        assert(loaded->GetDialogueText().find(L"펌프가 돌아가서")!=std::wstring::npos);
        loaded->DismissDialogue();
        auto& npc=loaded->m_Residents[id];
        npc.interior={};npc.usesBuildingSurface=false;npc.hydration=20.f;
        npc.drinkingWater=npc.waterToCarry=0;
        assert(loaded->m_WaterPoint==w.m_WaterPoint && loaded->m_WaterServings==8);
        npc.worldX=float(w.m_WaterPoint[0]);npc.worldY=float(w.m_WaterPoint[1]);
        // The walk to the pump can take until bedtime. Teleporting the fixture
        // outside does not wake a resident restored from a sleeping pose.
        npc.rest=PrototypeWorld::ResidentRest::Sleeping;
        assert(!loaded->TryResidentPumpDrink(id) && loaded->m_WaterServings==8);
        npc.rest=PrototypeWorld::ResidentRest::Awake;
        assert(loaded->TryResidentPumpDrink(id) && npc.hydration>35 && loaded->m_WaterServings==7);
        assert(loaded->PumpGuide()[2].find(L"주민")!=std::wstring::npos);
        assert(!loaded->TryResidentPumpDrink(id) && loaded->m_WaterServings==7);
        assert(loaded->m_CisternSite>=0);
        loaded->m_Interior=loaded->HomeEntrance(loaded->m_CisternSite);
        loaded->m_PlayerFloor=0;
        const auto& inside=loaded->RoomDecorations();
        auto tank=std::find_if(inside.begin(),inside.end(),[](const auto& f){return f.asset==SupplyMesh::Cistern;});
        assert(tank!=inside.end());
        loaded->m_PlayerElevation=tank->z;loaded->m_PlayerUsesBuildingSurface=true;
        loaded->m_PlayerX=tank->x;loaded->m_PlayerY=tank->y-.28f;
        loaded->m_Thirst=40.f;
        assert(loaded->NearWaterPoint());
        loaded->InteractFurniture(int(tank-inside.begin()));
        assert(loaded->m_Thirst>40.f && loaded->m_WaterServings==6);
        loaded->m_PlayerFloor=1;
        assert(!loaded->NearWaterPoint());
        loaded->m_WorldSeconds=loaded->m_PumpFlowUntil+10.f;
        loaded->m_Satiety=loaded->m_Thirst=90.f;
        loaded->m_Interior={};
        loaded->m_PlayerX=float(loaded->m_StartX);loaded->m_PlayerY=float(loaded->m_StartY);
        loaded->m_PlayerFloor=0;loaded->m_PlayerUsesBuildingSurface=false;
        const int city=loaded->PlayerCity();
        assert(city>=0 && loaded->m_CityWorkshops[city].site>=0);
        auto& local=loaded->m_CityWorkshops[city];
        local.stage=PrototypeWorld::WorkshopStage::ShaftReady;
        assert(loaded->PumpGuide()[0].find(L"가동 준비")!=std::wstring::npos);
        local.stage=PrototypeWorld::WorkshopStage::Powered;
        assert(loaded->PumpGuide()[1].find(L"Alt+J")!=std::wstring::npos);
        loaded->m_Bleeding=true;
        assert(loaded->PumpGuide()[0]==L"출혈 중");
        std::cout<<"PASS: walk, pump repair, retries, saves and resident water "<<seed<<std::endl;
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
            const auto* guard=w.m_SceneGraph.FindActor(w.m_Guards.front().actor);
            const auto guardPos=w.m_Guards.front().Position();
            assert(guard && guard->GetType()==ActorType::MachineEnemy && guard->IsEnabled());
            assert(guard->GetWorldX()==guardPos[0] && guard->GetWorldY()==guardPos[1] && w.CanWalk(guardPos[0],guardPos[1]));
            const auto populationGuards=w.m_Guards;
            auto fieldPath=w.m_FieldPath;
            w.m_FieldPath.clear();
            w.PlaceSupplyGuards();
            assert(w.CanWalk(float(w.m_Guards.front().home[0]),float(w.m_Guards.front().home[1])));
            assert(w.m_Guards.front().home!=w.m_Guards.front().approach);
            w.m_FieldPath.swap(fieldPath);
            w.m_Guards=populationGuards;
            w.RebuildSceneGraph();
            workshop=w.m_LocalWorkshop; worker=w.m_LocalWorker;
            assert(workshop>=0 && worker>=0 && w.m_LocalField>=0);
            std::cout<<"WALK seed "<<seed<<" field "<<w.m_FieldPath.size()<<" workshop "<<w.m_WorkshopPath.size()<<std::endl;
            bool drank=false;
            const auto tapRoute=w.VillagePath({{w.m_StartX,w.m_StartY}},w.m_WaterPoint);
            for(const auto& tile:tapRoute) {
                WalkTile(w,tile);
                if(tile==w.m_WaterPoint) {
                    w.Pickup(); assert(w.m_WaterServings==8);
                    w.InspectFacility();
                    const float before=w.m_Thirst;
                    w.Pickup(); assert(w.m_Thirst>before && w.m_WaterServings==7); drank=true;
                }
            }
            for(auto it=tapRoute.rbegin();it!=tapRoute.rend();++it) WalkTile(w,*it);
            for(const auto& tile:w.m_FieldPath) WalkTile(w,tile);
            assert(drank && w.FindNearbyFacility()==w.m_LocalField);
            w.InspectFacility(); w.GatherResource();
            assert(w.m_Resources[5]==2);
            {
                using State=PrototypeWorld::GuardState;
                // Test the player's block and dodge without an unrelated resident drawing the strike.
                for(auto& resident:w.m_Residents) {
                    if(std::hypot(resident.worldX-w.m_PlayerX,resident.worldY-w.m_PlayerY)<8.f) {
                        resident.worldX=float(w.m_StartX);
                        resident.worldY=float(w.m_StartY);
                    }
                    w.m_SceneGraph.FindActor(w.m_ResidentActors[&resident-w.m_Residents.data()])->SetPosition(resident.worldX,resident.worldY);
                    resident.goalX=resident.worldX;
                    resident.goalY=resident.worldY;
                    resident.workRoute.clear();
                    resident.rethinkAt=w.m_WorldSeconds+60.f;
                }
                w.SyncSceneActors();
                // A v58 save can still contain an already charged, blockable strike.
                auto legacyWindup=[&] {
                    auto& g=w.m_Guards.front();
                    g.target=PrototypeWorld::PlayerTarget;
                    g.Lock(w.m_PlayerX,w.m_PlayerY);
                    g.state=State::Windup;g.timer=1.2f;g.flash=0;
                };
                legacyWindup();
                // Walking through the guarded field can already cause bleeding.
                // Treat it to isolate the subsequent block and strike.
                if(w.m_Bleeding) {
                    assert(w.ApplyBandage(false));
                    assert(!w.m_Bleeding);
                }
                const float health=w.m_Health;
                w.BlockSupplyGuard();
                for(int i=0;i<15;++i) w.Update(.1f);
                assert(w.m_Health==health && w.m_Guards.front().state==State::Recovering);
                assert(w.SaveGame(name));
                {
                    auto resumed=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                    assert(resumed && resumed->m_Guards.front().state==State::Recovering &&
                           resumed->m_Guards.front().timer==w.m_Guards.front().timer && resumed->m_Resources[5]==2);
                    auto& npc=resumed->m_Residents[0];
                    // Isolate the resident under attack; other residents have independent field routes.
                    for(size_t other=1;other<resumed->m_Residents.size();++other) {
                        auto& bystander=resumed->m_Residents[other];
                        if(std::hypot(bystander.worldX-resumed->m_PlayerX,bystander.worldY-resumed->m_PlayerY)>8.f) continue;
                        bystander.worldX=bystander.goalX=float(resumed->m_StartX);
                        bystander.worldY=bystander.goalY=float(resumed->m_StartY);
                        bystander.workRoute.clear();
                        bystander.rethinkAt=resumed->m_WorldSeconds+60.f;
                    }
                    npc.machineRecovery=0.f;
                    npc.workRoute.clear();
                    npc.worldX=npc.goalX=resumed->m_PlayerX;
                    npc.worldY=npc.goalY=resumed->m_PlayerY;
                    npc.interior.model=-1;
                    npc.rethinkAt=resumed->m_WorldSeconds+60.f;
                    resumed->m_PlayerX+=20.f;
                    // Test target locking against a stationary resident. Autonomous
                    // evasion has its own --resident-threat integration test.
                    resumed->SyncSceneActors();
                    resumed->IndexGuardCandidates();
                    for(int tick=0;tick<100 && resumed->m_Guards.front().flash<=0;++tick)
                        resumed->UpdateSupplyGuard(resumed->m_Guards.front(),.1f);
                    assert(resumed->m_Guards.front().flash>0 && resumed->m_Guards.front().target==0);
                    resumed->BlockSupplyGuard();
                    assert(resumed->m_Guards.front().flash>0);
                    for(int tick=0;tick<16;++tick) resumed->UpdateSupplyGuard(resumed->m_Guards.front(),.1f);
                    assert(npc.machineRecovery>0.f && resumed->m_Health==health);
                    assert(resumed->SaveGame(name));
                    const float remaining=npc.machineRecovery;
                    resumed.reset();
                    auto loaded=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                    assert(loaded && loaded->m_Residents[0].machineRecovery==remaining);
                    for(int tick=0;tick<90 && loaded->m_Residents[0].machineRecovery>0.f;++tick) loaded->Update(.1f);
                    assert(loaded->m_Residents[0].machineRecovery==0.f);
                }
                legacyWindup();
                for(int i=0;i<16;++i) w.Update(.1f);
                assert(w.m_Bleeding && w.m_Health<=health-24 && w.m_Health>health-25 && w.m_Resources[5]==2);
                const float healthAfterStrike=w.m_Health, timeAfterStrike=w.m_WorldSeconds;
                const auto noFurtherStrike=[&] {
                    const float bleedLoss=(w.m_WorldSeconds-timeAfterStrike)*PrototypeWorld::kBleedingPerSecond;
                    return std::abs(w.m_Health-(healthAfterStrike-bleedLoss))<.05f;
                };
                legacyWindup();
                assert(w.m_Guards.front().target==PrototypeWorld::PlayerTarget);
                // The return trail can lead straight toward the guard. Pick a clear
                // sidestep away from its raised arm, then rejoin the trail.
                const auto guardPosition=w.m_Guards.front().Position();
                const auto field=w.m_FieldPath.back();
                auto escape=field;
                float bestDistance=0.f;
                for(const auto& step:std::array<PrototypeWorld::WalkTile,4>{{{{1,0}},{{-1,0}},{{0,1}},{{0,-1}}}}) {
                    PrototypeWorld::WalkTile tile={{field[0]+step[0],field[1]+step[1]}};
                    bool clear=true;
                    for(int sample=1;sample<=20 && clear;++sample)
                        clear=w.CanWalk(field[0]+step[0]*sample*.05f,field[1]+step[1]*sample*.05f);
                    const float distance=std::hypot(tile[0]-guardPosition[0],tile[1]-guardPosition[1]);
                    if(clear && distance>bestDistance) { escape=tile; bestDistance=distance; }
                }
                assert(bestDistance>.85f);
                WalkTile(w,escape,true,false);
                for(int tick=0;tick<15 && w.m_Guards.front().state==State::Windup;++tick) w.Update(.1f);
                assert(noFurtherStrike() && w.m_Guards.front().state!=State::Windup);
                // A leg wound can extend the return beyond the recovery window.
                // Defend against fresh strikes only after verifying the initial dodge.
                WalkTile(w,field,true);
                for(size_t step=1;step<w.m_FieldPath.size();++step)
                    WalkTile(w,w.m_FieldPath[w.m_FieldPath.size()-1-step],step<=3);
                assert(noFurtherStrike() && w.m_Guards.front().target!=PrototypeWorld::PlayerTarget);
                assert(std::hypot(w.m_PlayerX-w.m_StartX,w.m_PlayerY-w.m_StartY)<.003f);
                std::cout<<"PASS supply trip seed "<<seed<<": drank at tank, gathered 2 crops, blocked strike, "
                         <<"evaded next armed strike on retreat, returned to village with crops"<<std::endl;
            }
            assert(w.m_Guards.front().target!=PrototypeWorld::PlayerTarget && w.m_Resources[5]==2);
            for(const auto& tile:w.m_WorkshopPath) WalkTile(w,tile);
            assert(w.FindNearbyFacility()==workshop);
            w.CraftCropCrate();
            assert(w.m_Facilities[workshop].crateCount==0);
            VisitResident(w,worker);
            w.TeachCropCrate();
            assert(!w.m_Residents[worker].crateOrderPending);
            StandAtFacility(w,workshop);
            w.InspectFacility();
            for(int n=0;n<3;++n) {
                for(int tick=0;tick<6;++tick) w.Update(.2f);
                GatherFromSite(w);
            }
            assert(w.m_Resources[0]==9 && !w.KnowsCropCratePlan());
            assert(w.SaveGame(name));
            {
                auto earlier=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                assert(earlier && earlier->m_Resources[0]==9 && !earlier->KnowsCropCratePlan());
                earlier->StudyFacility();
                VisitResident(*earlier,worker);
                earlier->TeachCropCrate();
                assert(earlier->m_Residents[worker].crateWorkshop==workshop && earlier->m_CrateWorkshop==-1);
                // Knowledge learned here can be used at a different workshop after reloading.
                assert(earlier->SaveGame(name));
            }
            {
                auto learned=PrototypeWorld::LoadGame(name,nullptr,1280,720);
                assert(learned && learned->KnowsCropCratePlan() && learned->m_Residents[worker].crateOrderPending);
                bool craftedElsewhere=false;
                for(auto& site:learned->m_Facilities) {
                    if(site.type!=learned->m_Facilities[workshop].type || site.studied) continue;
                    auto access=WorldContent::FacilityAccessOffset(site.type);
                    learned->m_PlayerX=float(site.x+access.x);
                    learned->m_PlayerY=float(site.y+access.y);
                    if(learned->FindNearbyFacility()!=int(&site-learned->m_Facilities.data())) continue;
                    learned->CraftCropCrate();
                    assert(site.crateCount==1 && learned->m_Resources[0]==5);
                    craftedElsewhere=true;
                    break;
                }
                assert(craftedElsewhere);
            }
            w.StudyFacility();
            w.CraftCropCrate();
            assert(w.m_Resources[0]==5 && w.m_Facilities[workshop].crateCount==1);
            w.UseCropCrate(); assert(w.m_Facilities[workshop].storedCrops==2);
            VisitResident(w,worker);
            worker=w.FindNearbyResident(); w.TeachCropCrate(); w.TeachCropCrate();
            assert(w.m_Residents[worker].crateOrderPending);
            w.Update(.01f);
            assert(w.m_Facilities[workshop].crateCount==1);
            VisitResident(w,worker);
            for(int n=0;n<4;++n) w.HelpResident();
            assert(w.m_Resources[0]==1 && w.m_Residents[worker].belongings[0]==4);
            StandAtFacility(w,workshop);
            w.StoreResources();
            assert(w.m_PlayerLockers[workshop][0]==1 && w.SaveGame(name));
        }
        {
            auto w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
            assert(w && w->GetWorldSeed()==seed && w->FindNearbyFacility()==workshop);
            assert(w->m_WaterInspected && w->m_WaterServings==7);
            assert(w->m_Residents[worker].crateOrderPending && w->m_Facilities[workshop].stock.resourceTaken==9);
            auto& assigned=w->m_Residents[worker];
            // Let the worker commute from the position restored from disk.
            w->Update(.01f);
            assert(assigned.crateOrderPending && w->m_PlayerLockers[workshop][0]==1 && w->m_Facilities[workshop].crateCount==1);
            for(int tick=0;tick<6000 && assigned.crateOrderPending;++tick) w->Update(.25f);
            if(assigned.crateOrderPending) {
                const auto door=w->GetWorkSite(workshop).access;
                std::cerr<<"Unfinished crate at "<<assigned.worldX<<","<<assigned.worldY<<" goal "<<assigned.goalX<<","<<assigned.goalY
                    <<" work "<<workshop<<" door "<<door[0]<<","<<door[1]<<" held "<<assigned.belongings[ItemArt::Wood]
                    <<" dest "<<assigned.workDestination<<" route "<<assigned.workRoute.size()<<" job "<<assigned.jobSite
                    <<" alert "<<assigned.threatWait<<" guard "<<assigned.retreatGuard<<" safe "<<w->WorkshopSafe(workshop)
                    <<" rest "<<int(assigned.rest)<<" task "<<w->ResidentTaskNote(worker)<<"\n";
            }
            assert(assigned.interior.facility && assigned.interior.index==workshop && assigned.floor==0);
            assert(!w->m_Residents[worker].crateOrderPending && w->m_PlayerLockers[workshop][0]==1);
            assert(w->m_Residents[worker].personalCrates==1 && w->m_Facilities[workshop].crateCount==1 && w->m_Facilities[workshop].storedCrops==2);
            assert(w->SaveGame(name));
        }
        auto w=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(w && !w->m_Residents[worker].crateOrderPending);
        for(int tick=0;tick<61;++tick) w->Update(.2f);
        w->UseCropCrate();
        assert(w->m_Residents[worker].personalCrates==1 && w->m_Facilities[workshop].crateCount==1 && w->m_PlayerLockers[workshop][0]==1 && w->m_Resources[5]==2);
        std::ofstream(name,std::ios::app)<<"damaged";
        assert(!PrototypeWorld::LoadGame(name,nullptr,1280,720));
        DeleteFileW(name);
        std::cout<<"PASS: supplies, workshop study, crop crates, resident order, two save/load cycles and damaged save rejection\n";
    }
    static void CheckStreetView(unsigned seed)
    {
        auto medianWallGap=[](const PrototypeWorld& world) {
            struct Lot {float x,y,halfX,halfY;};
            std::vector<Lot> lots;
            for(const auto& b:world.m_Buildings) {
                const auto size=WorldContent::OrdinaryBuildingDimensions(b.model);
                const auto half=WorldContent::BuildingFootprintHalfExtents(size,b.facingX,b.facingY);
                lots.push_back({WorldContent::TilesToMetres(float(b.x)),WorldContent::TilesToMetres(float(b.y)),half.x,half.y});
            }
            std::vector<float> gaps;
            for(const auto& lot:lots) {
                float nearest=(std::numeric_limits<float>::max)();
                for(const auto& other:lots) {
                    if(&other==&lot) continue;
                    const float dx=(std::max)(0.f,std::abs(lot.x-other.x)-lot.halfX-other.halfX);
                    const float dy=(std::max)(0.f,std::abs(lot.y-other.y)-lot.halfY-other.halfY);
                    nearest=(std::min)(nearest,dx*dx+dy*dy);
                }
                gaps.push_back(std::sqrt(nearest));
            }
            assert(!gaps.empty());
            auto middle=gaps.begin()+gaps.size()/2;
            std::nth_element(gaps.begin(),middle,gaps.end());
            return *middle;
        };
        float previousGap;
        {
            PrototypeWorld previous(nullptr,1280,720,seed,WorldContent::LayoutVersion::NeighborhoodBlocks);
            previousGap=medianWallGap(previous);
        }
        const float zoom=WorldContent::SceneZoom(1280,720,WorldContent::kStreetZoomLevel);
        PrototypeWorld w(nullptr,int(std::lround(1280/zoom)),int(std::lround(720/zoom)),seed);
        int sites=0,doors=0;
        auto count=[&](float x,float y,int model,int fx,int fy) {
            assert(fx+fy<0);
            float sx,sy;w.WorldToScreen(x,y,&sx,&sy);
            if(std::abs(sx)*zoom<640 && std::abs(sy)*zoom<360) ++sites;
            const auto p=ModularBuildings::Rotate(ModularBuildings::MainEntry(model).position,fx,fy);
            w.WorldToScreen(x+WorldContent::MetresToTiles(p.x),y+WorldContent::MetresToTiles(p.y),&sx,&sy);
            if(std::abs(sx)*zoom<640 && std::abs(sy)*zoom<360) ++doors;
        };
        for(const auto& b:w.m_Buildings) count(float(b.x),float(b.y),b.model,b.facingX,b.facingY);
        for(const auto& f:w.m_Facilities) count(float(f.x),float(f.y),ModularBuildings::ForFacility(f.type),0,-1);
        int residents=0;
        for(const auto& npc:w.m_Residents) {
            float sx,sy;w.ActorWorldToScreen(npc.worldX,npc.worldY,&sx,&sy,false);
            if(npc.interior.model<0 && std::abs(sx)*zoom<385 && std::abs(sy)*zoom<300) ++residents;
        }
        const float newGap=medianWallGap(w);
        std::cout<<"Street view seed "<<seed<<": "<<sites<<" centers, "<<doors<<" doors, "<<residents
            <<" outdoor residents in view; "<<w.m_Facilities.size()<<" dedicated facilities and "<<w.m_Buildings.size()<<" ordinary buildings; median nearest ordinary building gap "<<previousGap<<" -> "<<newGap<<" m"<<std::endl;
        assert(sites>=2 && doors>=2 && residents>=1 && newGap<previousGap);
    }

    static void CheckTrafficPriority(PrototypeWorld& w)
    {
        using W=PrototypeWorld;
        using P=W::WalkTile;
        // Isolated streets. Run the real coordinator, stepper and release logic.
        w.m_Cars.assign(2,W::PublicCar{});
        w.m_PlayerX=w.m_PlayerY=30;
        auto cell=[](int x,int y){return (y+W::kWorldExtent)*W::kWorldSide+x+W::kWorldExtent;};
        for(int x=-12;x<=12;++x) for(int y=-12;y<=12;++y) {
            const int at=cell(x,y);
            w.m_RoadClasses[at]=2;
            w.m_Traffic[at]=(abs(x)<=1 && abs(y)<=1)?W::Junction:W::Curb;
            if(x==-3 || y==-3) w.m_Traffic[at]=W::Crossing;
        }
        auto drive=[&](int id,P from,P to,float speed) {
            auto& c=w.m_Cars[id];c={};c.tile=from;c.destination=to;c.speed=speed;c.passenger=id;
            auto& n=w.m_Residents[id];n.car=id;n.interior={};n.worldX=float(from[0]);n.worldY=float(from[1]);
            c.direction={{(to[0]>from[0])-(to[0]<from[0]),(to[1]>from[1])-(to[1]<from[1])}};
            for(auto pos=to;pos!=from;pos[0]-=c.direction[0],pos[1]-=c.direction[1]) c.route.push_back(pos);
        };
        // Rotate the same three-lane approach through all four headings.
        for(int flow:{W::East,W::North,W::West,W::South}) {
            const P a{{0,0}};
            w.m_Traffic[cell(0,0)]=flow;
            const auto h=w.LaneHeading(a);
            const P left{{-h[1],h[0]}},right{{h[1],-h[0]}};
            auto set=[&](P p,int f){w.m_Traffic[cell(p[0],p[1])]=f;};
            set(h,W::Junction);
            for(int mask=0;mask<4;++mask) {
                set(left,mask&1?0:flow);set(right,mask&2?0:flow);
                const int state=w.TurnState(a,h,0);
                const P l{{h[0]+left[0],h[1]+left[1]}},r{{h[0]+right[0],h[1]+right[1]}};
                set(l,W::Junction);set(r,W::Junction);
                const int turn=w.TurnState(h,l,state);
                assert((turn>=0)==bool(mask&1));
                assert((w.TurnState(h,r,state)>=0)==bool(mask&2));
                assert(w.TurnState(h,a,state)<0);
                if(turn>=0) assert(w.TurnState(l,left,turn)>=0);
                set(l,0);set(r,0);
            }
            set(h,0);set(left,0);set(right,0);set(a,0);
        }
        // Eastbound to southbound: the westmost southbound lane is the curb.
        {
            P entry{{-1,0}},center{{0,0}},edge{{0,-1}},exit{{0,-2}};
            w.m_Traffic[cell(-1,0)]=W::East;
            w.m_Traffic[cell(0,0)]=w.m_Traffic[cell(0,-1)]=W::Junction;
            w.m_Traffic[cell(0,-2)]=W::South|W::Crossing;
            const int turn=w.TurnState(center,edge,w.TurnState(entry,center,0));
            assert(turn>0);
            w.m_Traffic[cell(-1,-2)]=W::South;
            assert(w.TurnState(edge,exit,turn)<0);
            w.m_Traffic[cell(-1,-2)]=0;
            assert(w.TurnState(edge,exit,turn)==0);
            w.m_Traffic[cell(0,-2)]=w.m_Traffic[cell(-1,0)]=W::Curb;
        }
        for(int sign:{-1,1}) {
            W::PublicCar car;car.tile={{-2,0}};
            for(int x=-2;x<=2;++x) for(int y:{0,sign}) w.m_Traffic[cell(x,y)]=W::East;
            car.route={P{{2,sign}},P{{1,sign}},P{{0,sign}},P{{0,0}},P{{-1,0}}};
            float lastX=-3,lastY=0;
            for(int n=0;n<5;++n) {
                for(int sample=0;sample<20;++sample) {
                    car.progress=sample*.05f;
                    auto pose=w.TransitPose(car);
                    assert(pose.x>lastX && pose.y*sign>=lastY-.0001f && pose.dx>.9f);
                    if(n==2 && sample==10) assert(sign*pose.dy>.35f && fabsf(pose.y*sign-.5f)<.001f);
                    lastX=pose.x;lastY=pose.y*sign;
                }
                const auto q=car.route.back();
                car.incoming={{q[0]-car.tile[0],q[1]-car.tile[1]}};
                std::copy_backward(car.history.begin(),car.history.end()-1,car.history.end());
                car.history[0]=car.incoming;car.tile=q;car.route.pop_back();
            }
            for(int x=-2;x<=2;++x) for(int y:{0,sign}) w.m_Traffic[cell(x,y)]=W::Curb;
        }
        // The continuous curve must stay straight until the rear clears
        // the protected strip and settle before the front reaches it.
        for(int zone:{W::Crossing,W::Junction}) {
            W::PublicCar car;car.tile={{-3,0}};
            for(int x=-3;x<=3;++x) for(int y:{0,1})
                w.m_Traffic[cell(x,y)]=abs(x)==2?(zone==W::Junction?zone:W::East|zone):W::East;
            for(int x=3;x>=0;--x) car.route.push_back(P{{x,1}});
            for(int x=0;x>-3;--x) car.route.push_back(P{{x,0}});
            assert(w.TrafficStep({{0,0}},{{0,1}}));
            while(!car.route.empty()) {
                for(int n=0;n<20;++n) {
                    car.progress=n*.05f;
                    const auto pose=w.TransitPose(car);
                    if(fabsf(pose.x)>=1.f) {
                        assert(fabsf(pose.y-(pose.x>0?1.f:0.f))<.0001f);
                        assert(fabsf(pose.dy)<.0001f && fabsf(pose.steering)<.0001f);
                    }
                }
                auto q=car.route.back();car.incoming={{q[0]-car.tile[0],q[1]-car.tile[1]}};
                std::copy_backward(car.history.begin(),car.history.end()-1,car.history.end());
                car.history[0]=car.incoming;car.tile=q;car.route.pop_back();
            }
            for(int x=-3;x<=3;++x) for(int y:{0,1}) w.m_Traffic[cell(x,y)]=W::Curb;
        }
        // A full-speed merge uses 32 m of straight road. Check that
        // neither the front wheels nor the body snaps sideways.
        {
            W::PublicCar car;car.tile={{-4,0}};car.speed=W::TransitSpeed;
            for(int x=-4;x<=4;++x) for(int y:{0,1}) w.m_Traffic[cell(x,y)]=W::East;
            for(int x=4;x>=0;--x) car.route.push_back(P{{x,1}});
            for(int x=0;x>-4;--x) car.route.push_back(P{{x,0}});
            float lastX=-5,peak=0;
            while(!car.route.empty()) {
                for(int n=0;n<10;++n) {
                    car.progress=n*.1f;
                    const auto pose=w.TransitPose(car);
                    assert(pose.x>lastX && pose.dx>.97f && fabsf(pose.steering)<.05236f);
                    peak=fmaxf(peak,fabsf(pose.steering));lastX=pose.x;
                }
                auto q=car.route.back();car.incoming={{q[0]-car.tile[0],q[1]-car.tile[1]}};
                std::copy_backward(car.history.begin(),car.history.end()-1,car.history.end());
                car.history[0]=car.incoming;car.tile=q;car.route.pop_back();
            }
            assert(peak>.03f);
            for(int x=-4;x<=4;++x) for(int y:{0,1}) w.m_Traffic[cell(x,y)]=W::Curb;
        }
        for(int width=2;width<=11;++width) {
            W::RoadPaintSegment road{};road.halfWidth=.5f*width;
            assert(road.lanes()==width/2);
            for(int lane=0;lane<road.lanes();++lane) {
                const float center=.5f*(road.boundary(lane)+road.boundary(lane+1));
                assert(center==road.halfWidth-.5f-(road.lanes()-1-lane));
            }
        }
        for(int sign:{-1,1}) {
            W::PublicCar c;
            c.direction={{1,0}};
            c.tile={{-6,0}};c.route={P{{-5,sign}},P{{-5,0}}};
            for(int x=-6;x<=-4;++x) for(int y:{0,sign}) w.m_Traffic[cell(x,y)]=W::East;
            w.m_Traffic[cell(-6,0)]=W::East;
            assert(w.TransitSignal(c)==sign);
            assert(w.TrafficStep({{-5,0}},{{-5,sign}}));
            for(int zone:{W::Crossing,W::Junction}) for(int y:{0,sign}) for(int x=-6;x<=-4;++x) {
                w.m_Traffic[cell(x,y)]=W::East|zone;
                assert(!w.TrafficStep({{-5,0}},{{-5,sign}}));
                w.m_Traffic[cell(x,y)]=W::East;
            }
            c.route.pop_back();c.tile={{-5,0}};
            assert(w.TransitSignal(c)==sign);
            c.route.clear();assert(!w.TransitSignal(c));
            w.m_Traffic[cell(-5,sign)]=W::West;
            assert(!w.TrafficStep({{-5,0}},{{-5,sign}}));
            w.m_Traffic[cell(-5,sign)]=W::East|W::Crossing;
            assert(!w.TrafficStep({{-5,0}},{{-5,sign}}));
            for(int x=-6;x<=-4;++x) for(int y:{0,sign}) w.m_Traffic[cell(x,y)]=W::Curb;
            w.m_Traffic[cell(-6,0)]=W::Curb;
            c.tile={{-1,0}};c.route={P{{0,sign}},P{{0,0}}};
            assert(w.TransitSignal(c)==sign);
            float last=-1.f;
            for(int n=0;n<=40;++n) {
                if(n==20) {c.incoming={{1,0}};c.tile=c.route.back();c.route.pop_back();}
                c.progress=(n<20?n:n-20)/20.f;
                const auto pose=w.TransitPose(c);
                const float yaw=atan2f(sign*pose.dy,pose.dx);
                assert(yaw>=last && (n==0 || yaw-last<.11f));
                if(n==20) assert(fabsf(yaw-.785398f)<.001f && pose.x<0 && sign*pose.y>0);
                last=yaw;
            }
            assert(fabsf(last-1.570796f)<.001f);
        }
        // A four-cell reversal must follow one radius, including at the seam.
        {
            W::PublicCar u;u.tile={{-2,0}};
            u.route={{ {-2,4} },{ {-1,4} },{ {0,4} },{ {0,3} },{ {0,2} },{ {0,1} },{ {0,0} },{ {-1,0} }};
            for(int step=0;step<8;++step) {
                for(int frame=0;frame<10;++frame) {
                    u.progress=frame*.1f;
                    auto pose=w.TransitPose(u);
                    const float yaw=(step+u.progress)*3.14159265f/8;
                    assert(fabsf(std::hypot(pose.x+2,pose.y-2)-2)<.001f);
                    assert(fabsf(pose.dx-cosf(yaw))<.001f && fabsf(pose.dy-sinf(yaw))<.001f);
                    if(step || frame) assert(pose.steering>0);
                }
                auto q=u.route.back();
                u.incoming={{q[0]-u.tile[0],q[1]-u.tile[1]}};
                std::copy_backward(u.history.begin(),u.history.end()-1,u.history.end());
                u.history[0]=u.incoming;u.tile=q;u.route.pop_back();
            }
        }
        auto& a=w.m_Cars[0];auto& b=w.m_Cars[1];
        auto tick=[&](float dt) {
            w.UpdateTransit(dt);
            assert(a.tile!=b.tile);
            if(a.progress>0.f) assert(a.route.back()!=b.tile);
            if(b.progress>0.f) assert(b.route.back()!=a.tile);
            if(a.progress>0.f && b.progress>0.f) assert(a.route.back()!=b.route.back());
            assert(std::hypot(a.X()-b.X(),a.Y()-b.Y())>=.999f);
        };
        auto finish=[&](float dt) {
            int stopped=0;
            for(int step=0;step<500 && (!a.route.empty() || !b.route.empty());++step) {
                tick(dt);
                if((!a.route.empty() && a.speed==0) || (!b.route.empty() && b.speed==0)) ++stopped;
            }
            assert(a.route.empty() && b.route.empty() && a.tile==a.destination && b.tile==b.destination);
            return stopped;
        };
        // A walker beside the crossing and a change of road class should
        // not slow a car with an empty route ahead.
        drive(0,{-5,0},{9,0},W::TransitSpeed);
        drive(1,{-5,5},{9,5},W::TransitSpeed);
        w.m_RoadClasses[cell(-5,0)]=1;
        w.m_PlayerX=-3;w.m_PlayerY=.40f;
        tick(.05f);assert(a.speed==W::TransitSpeed);
        w.m_PlayerY=0;tick(.05f);assert(a.speed<W::TransitSpeed);
        w.m_PlayerX=w.m_PlayerY=30;
        w.m_RoadClasses[cell(-5,0)]=2;
        for(float dt:{.05f,.25f}) {
            drive(0,{-6,0},{9,0},10.f);drive(1,{0,-6},{0,9},10.f);
            tick(dt);
            assert(a.speed>b.speed && b.speed>0.f);
            const int stopped=finish(dt);
            assert(stopped==0);
            std::cout<<"TRAFFIC simultaneous dt="<<dt<<" stationary="<<stopped*dt<<std::endl;
            // The second car is already in the junction. No priority for index 0.
            drive(0,{-2,0},{9,0},8.f);drive(1,{0,-1},{0,9},8.f);
            tick(dt);assert(a.speed<b.speed);
            finish(dt);
            drive(0,{-5,0},{9,0},10.f);drive(1,{-5,1},{9,1},10.f);
            tick(dt);assert(a.speed==b.speed);
            assert(finish(dt)==0);
            drive(0,{-7,0},{6,0},12.f);drive(1,{-5,0},{10,0},6.f);
            tick(dt);assert(a.speed<=b.speed);
            assert(finish(dt)==0);
            // Crossing at different times needs neither a brake nor a stop.
            drive(0,{-2,0},{9,0},10.f);drive(1,{0,-8},{0,9},10.f);
            tick(dt);assert(a.speed==b.speed);
            assert(finish(dt)==0);
            // A genuine immediate conflict must wait, then resume automatically.
            drive(0,{-1,0},{9,0},8.f);drive(1,{0,-1},{0,9},8.f);
            tick(dt);
            assert(a.progress>0.f && b.progress==0.f && b.waitingForCar && b.rangeMetres==W::CellRange);
            finish(dt);
        }
        std::cout<<"TRAFFIC PASS: crossing priority, simultaneous arrivals, parallel lanes, following, restart"<<std::endl;
    }

    static void CheckTrafficFlow(unsigned seed)
    {
        using W=PrototypeWorld;
        auto ptr=std::make_unique<W>(nullptr,1280,720,seed);
        auto& w=*ptr;
        auto& car=w.m_Cars.front();
        w.m_Interior={};w.m_PlayerUsesBuildingSurface=false;w.m_PlayerFloor=0;
        w.m_PlayerX=car.X()+.35f;w.m_PlayerY=car.Y();
        w.BoardCar(0);
        assert(w.TransitOpen());
        const auto goal=w.WorkAccess(w.m_LocalWorkshop);
        w.PlanTrip({float(goal[0]),float(goal[1]),0,L"공방",L"",W::Landmark});
        assert(w.m_Trip.ready);
        const auto stop=w.m_TripRoute.front();
        const int length=w.m_Trip.metres;
        int crossings=0,junctions=0;
        for(auto p:w.m_TripRoute) {
            crossings+=!!(w.TrafficAt(p)&W::Crossing);
            junctions+=!!(w.TrafficAt(p)&W::Junction);
        }
        w.DepartTransit();assert(w.Riding());
        // Freeze the generated world apart from the car and clear the road of walkers.
        for(auto& walker:w.m_Residents) walker.interior.model=0;
        int ticks=0,stopped=0,pauses=0;
        bool moving=true;
        while(w.Riding() && ticks<10000) {
            const auto before=car.rangeMetres;
            w.UpdateTransit(.05f);++ticks;
            if(w.Riding() && car.rangeMetres==before) {
                ++stopped;if(moving) ++pauses;
                moving=false;
            } else moving=true;
        }
        assert(!w.Riding() && car.tile==stop);
        assert(std::abs(car.rangeMetres-(W::CellRange-length))<.1f);
        std::cout<<"FLOW seed="<<seed<<" metres="<<length<<" crossings="<<crossings
            <<" junctionCells="<<junctions<<" seconds="<<ticks*.05f<<" pauses="<<pauses
            <<" stationary="<<stopped*.05f<<std::endl;
        assert(pauses==0 && stopped==0);
        CheckTrafficPriority(w);
    }

    static void CheckLaneRelocation(unsigned seed)
    {
        using W=PrototypeWorld;
        using P=W::WalkTile;
        auto ptr=std::make_unique<W>(nullptr,1280,720,seed);
        auto& w=*ptr;
        w.m_Cars.assign(2,W::PublicCar{});
        auto& rider=w.m_Cars[0];auto& parked=w.m_Cars[1];
        w.m_Interior={};w.m_PlayerFloor=0;w.m_PlayerUsesBuildingSurface=false;
        P p{},h{};
        auto at=[&](int d,int side=0){return P{{p[0]+d*h[0]-side*h[1],p[1]+d*h[1]+side*h[0]}};};
        bool found=false;
        for(int k=0;k<int(w.m_Traffic.size()) && !found;++k) {
            if(!(w.m_Traffic[k]&W::Curb)) continue;
            p={{k%W::kWorldSide-W::kWorldExtent,k/W::kWorldSide-W::kWorldExtent}};
            h=w.LaneHeading(p);
            found=true;
            for(int j=0;j<=8;++j) {
                auto q=at(j,1),walk=at(j,2);
                if(!(w.TrafficAt(at(j))&W::Curb) || !(w.TrafficAt(q)&W::Curb) ||
                   w.LaneHeading(q)!=P{{-h[0],-h[1]}} || w.MotorRoad(walk) ||
                   !w.CanWalk(float(walk[0]),float(walk[1]))) {found=false;break;}
            }
        }
        assert(found);
        rider.tile=p;rider.direction=h;parked.tile=at(3);parked.direction=h;
        w.m_PlayerX=rider.X();w.m_PlayerY=rider.Y();w.m_Boarding=0;
        const auto goal=at(6);
        w.PlanTrip({float(goal[0]),float(goal[1]),0,L"왕복 2차로",L"",W::Landmark});
        assert(w.m_Trip.ready && w.m_Trip.metres==24 && w.m_TripRoute[3]==parked.tile);
        const auto shortest=w.m_TripRoute;
        rider.route=shortest;rider.destination=goal;rider.passenger=W::PlayerPassenger;
        w.m_Boarding=-1;w.m_Riding=0;
        w.UpdateTransit(.05f);
        assert(parked.passenger==W::RelocatingCar && !parked.route.empty() && !w.CanBoard(1));
        assert(rider.route==shortest && parked.destination==at(7));
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto loaded=W::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path.c_str());
        assert(loaded && loaded->Riding() && loaded->m_Cars[1].passenger==W::RelocatingCar);
        for(int frame=0;frame<300 && loaded->Riding();++frame) {
            loaded->UpdateTransit(.05f);
            const auto& a=loaded->m_Cars[0];const auto& b=loaded->m_Cars[1];
            assert(a.tile!=b.tile && (a.route.empty() || a.route.front()==goal));
        }
        assert(!loaded->Riding() && loaded->m_Cars[0].tile==goal && loaded->m_Cars[1].tile==at(7));
        assert(loaded->m_Cars[1].passenger==W::EmptyCar && loaded->m_Cars[1].rangeMetres==W::CellRange-16);
        // A flat car at the destination forces the legal opposite curb before any detour.
        parked={};parked.tile=goal;parked.direction=h;parked.rangeMetres=0;
        assert(!w.RelocateParkedCar(1));
        rider={};rider.tile=at(8,1);rider.direction=w.LaneHeading(rider.tile);
        w.m_PlayerX=rider.X();w.m_PlayerY=rider.Y();w.m_Riding=-1;w.m_Boarding=0;
        w.PlanTrip({float(goal[0]),float(goal[1]),0,L"건너편",L"",W::Landmark});
        assert(w.m_Trip.ready && w.m_TripRoute.front()==goal);
        rider.route=w.m_TripRoute;rider.passenger=W::PlayerPassenger;rider.destination=goal;
        w.m_Riding=0;w.m_Boarding=-1;
        w.UpdateTransit(.05f);
        assert(rider.oppositeStop && !rider.route.empty() && rider.route.front()==at(6,1));
        for(int i=0;i<100 && w.Riding();++i) w.UpdateTransit(.05f);
        assert(!w.Riding() && rider.tile==at(6,1) && rider.destination==goal && parked.tile==goal);
        std::cout<<"PASS: shortest two-lane route, driverless clearance, save/reload and opposite curb "<<seed<<std::endl;
    }

    static void CheckTransit(unsigned seed)
    {
        using W=PrototypeWorld;
        auto ptr=std::make_unique<W>(nullptr,1280,720,seed);
        auto& w=*ptr;
        assert(w.m_Cars.size()>20);
        {
            std::unordered_set<int> road;
            for(const auto& r:w.m_RoadCorridors)
                road.insert((r.y+W::kWorldExtent)*W::kWorldSide+r.x+W::kWorldExtent);
            for(int cell:road) {
                int degree=0;
                for(int d:{1,-1,W::kWorldSide,-W::kWorldSide}) degree+=int(road.count(cell+d));
                assert(degree>=2);
            }
            std::cout<<"No dead ends across "<<road.size()<<" centreline cells"<<std::endl;
        }
        int even=0,odd=0;
        for(const auto& road:w.m_RoadPaintSegments) {
            if(road.halfWidth==road.lanes()) {++even;assert(road.boundary(0)==0);}
            else ++odd;
        }
        printf("Road sections even=%d odd=%d\n",even,odd);
        assert(even>0);
        for(const auto& c:w.m_Cars) {
            assert((w.TrafficAt(c.tile)&W::Curb) && w.OuterLane(c.tile));
            assert(c.direction==w.LaneHeading(c.tile));
            assert(!(w.TrafficAt(c.tile)&(W::Crossing|W::Junction)));
        }
        auto& car=w.m_Cars.front();
        {
            // Actual rendered crosswalks run perpendicular to their carriageway.
            int checked=0;
            auto walker=w.m_Residents.front();
            walker.retreatGuard=-1;
            for(const auto& paint:w.m_RoadPaintSegments) {
                if(!paint.crossingDirection || paint.bridgeDeck) continue;
                const int x=int(std::floor(paint.x)),y=int(std::floor(paint.y));
                const int dx=paint.alongX?0:1,dy=paint.alongX?1:0;
                const int r=int(std::ceil(paint.halfWidth));
                const int farEdge=int(paint.halfWidth*2)+1-r;
                const W::WalkTile a{{x-dx*r,y-dy*r}},b{{x+dx*farEdge,y+dy*farEdge}};
                if(w.MotorRoad(a) || w.MotorRoad(b) || !w.CanWalk(a[0],a[1]) || !w.CanWalk(b[0],b[1])) continue;
                auto path=w.ResidentWorkPath(walker,a,b);
                if(path.size()!=r+farEdge+1) continue;
                for(auto p:path) if(w.MotorRoad(p)) assert(w.TrafficAt(p)&W::Crossing);
                if(++checked==16) break;
            }
            assert(checked==16);
            walker.interior={};walker.usesBuildingSurface=false;
            walker.worldX=walker.goalX=car.X();walker.worldY=walker.goalY=car.Y();
            w.ClearResidentLane(walker);
            assert(!w.MotorRoad({{int(walker.goalX),int(walker.goalY)}}));
        }
        w.m_Interior={};w.m_PlayerUsesBuildingSurface=false;w.m_PlayerFloor=0;
        w.m_PlayerElevation=0;w.m_PlayerX=car.X()+2;w.m_PlayerY=car.Y();
        w.BoardCar(0);assert(!w.TransitOpen());
        w.m_PlayerX=car.X()+.35f;
        w.ContextAction();assert(w.TransitOpen());
        assert(w.MapView().choosing);
        auto checkPanZoom=[&]() {
            const auto& view=w.MapView();
            const float u=.713f,v=.291f;
            auto point=[&](float a,float b) {
                float right=(a-.5f)*view.Width*.5f/view.tileScale,up=(.5f-b)*view.Height*.5f/view.tileScale;
                return std::array<float,2>{{view.x+up+right,view.y+up-right}};
            };
            const auto origin=point(u,v);
            const float scale=view.tileScale;
            auto verify=[&](float a,float b) {
                const auto p=point(a,b);
                assert(std::hypot(p[0]-origin[0],p[1]-origin[1])<.001f);
            };
            w.ZoomMapAt(u,v,1.5f);verify(u,v);
            assert(view.tileScale>scale);
            w.MoveMap(-.15f,.1f);verify(u-.15f,v+.1f);
            w.MoveMap(.15f,-.1f);verify(u,v);
            w.ZoomMapAt(u,v,-1.5f);verify(u,v);
            assert(fabsf(view.tileScale-scale)<.0001f);
            w.ZoomMapAt(.5f,.5f,100.f);assert(view.tileScale<=16.f);
            w.MoveMap(500.f,-500.f);
            assert(fabsf(view.x)<=W::kWorldExtent && fabsf(view.y)<=W::kWorldExtent);
            w.CenterMap();assert(view.x==w.m_PlayerX && view.y==w.m_PlayerY);
        };
        checkPanZoom();
        const auto start=car.tile;
        const auto heading=w.LaneHeading(start);
        const W::WalkTile front{{start[0]+heading[0],start[1]+heading[1]}};
        assert(w.TrafficStep(start,front) && !w.TrafficStep(front,start));
        w.ShowTransitMap(W::MapZoom::World);
        w.SelectMapPoint(.5f,.5f);
        assert(w.m_Trip.destination.x==0 && w.m_Trip.destination.y==0);
        w.ShowTransitMap(W::MapZoom::Nearby);
        w.SelectMapPoint(.75f,.5f);
        assert(w.m_Trip.destination.x==car.X()+21 && w.m_Trip.destination.y==car.Y()-21);
        // Select a rendered pixel of an unknown building and verify that its
        // door is used without disclosing its address, owner, or contents.
        const auto& map=w.MapView();
        const int width=W::StreetMap::Width,height=W::StreetMap::Height;
        auto click=[&](int pos) {
            w.SelectMapPoint((pos%width+.5f)/width,(pos/width+.5f)/height);
        };
        auto pixel=[&](int site) {
            return int(std::find(map.buildingAt.begin(),map.buildingAt.end(),site)-map.buildingAt.begin());
        };
        int hidden=-1;
        for(int site:map.buildingAt) {
            if(site<0 || w.SiteInspected(site)) continue;
            if(std::none_of(map.records.begin(),map.records.end(),[&](const W::MapPlace& p){return p.site==site;})) {
                hidden=site;break;
            }
        }
        assert(hidden>=0);
        click(pixel(hidden));
        const auto unknown=w.WorkAccess(hidden);
        assert(w.m_Trip.destination.site==hidden && w.m_Trip.destination.name==L"미확인 건물");
        assert(w.m_Trip.destination.x==unknown[0] && w.m_Trip.destination.y==unknown[1]);
        assert(!w.SiteInspected(hidden));
        w.ShowTransitMap(W::MapZoom::In);
        const int distanceBeforePan=w.m_Trip.metres;
        w.MoveMap(.1f,.12f);
        w.ZoomMapAt(.6f,.62f,.75f);
        assert(w.m_Trip.destination.site==hidden && w.m_Trip.metres==distanceBeforePan);
        assert(pixel(hidden)<width*height);
        click(pixel(hidden));
        assert(w.m_Trip.destination.site==hidden && w.m_Trip.destination.x==unknown[0]);
        // A street pixel right next to the footprint must not snap to the building.
        const int edge=pixel(hidden);
        assert(edge>=width && map.buildingAt[edge-width]<0);
        click(edge-width);
        assert(w.m_Trip.destination.site<0 && w.m_Trip.destination.name==L"지도 지정 지점");
        w.ClearTransitPin();
        assert(!w.m_Trip.ready && w.m_Trip.destination.name.empty() && w.m_TripRoute.empty());
        w.DismissDialogue();
        w.OpenStreetMap();
        checkPanZoom();
        w.MoveMap(.08f,.04f);
        const auto home=w.PlayerHome();
        assert(home>=0 && pixel(home)<width*height);
        click(pixel(home));
        assert(!w.MapOpen() && w.Destination().site==home && w.Destination().name==L"내 거처");
        w.BoardCar(0);
        assert(w.TransitOpen() && w.m_Trip.destination.site==home);
        w.ClearTransitPin();
        assert(w.Destination().name.empty());
        w.SearchTransit(L"없는주소9999999");
        w.DepartTransit();assert(!w.Riding() && w.MapView().places.empty());
        bool longRoute=false;
        for(int i=0;i<int(w.m_Facilities.size());++i) {
            auto p=w.WorkAccess(i);
            if(std::hypot(car.X()-p[0],car.Y()-p[1])<1010.f) continue;
            const auto address=w.WorkSiteAddress(i);
            std::wstring street(200,0);
            street.resize(MultiByteToWideChar(CP_UTF8,0,address.data(),int(address.size()),&street[0],200));
            w.SearchTransit(street);
            if(w.m_Trip.metres<=W::CellRange) continue;
            assert(!w.m_Trip.ready && w.m_Trip.destination.address==street);
            auto pos=start;
            for(auto it=w.m_TripRoute.rbegin();it!=w.m_TripRoute.rend();++it) {
                assert(w.MotorRoad(*it) && w.TrafficStep(pos,*it));
                pos=*it;
            }
            assert(w.TrafficAt(pos)&W::Curb);
            longRoute=true;break;
        }
        assert(longRoute);
        car.rangeMetres=0;
        w.m_Resources[ItemArt::Fuel]=1;w.m_Resources[ItemArt::Cell]=1;
        int selected=-1;
        for(int i=0;i<int(w.m_Facilities.size());++i) {
            auto p=w.WorkAccess(i);
            const float d=std::hypot(car.X()-p[0],car.Y()-p[1]);
            if(d<20 || d>80) continue;
            const auto address=w.WorkSiteAddress(i);
            std::wstring name(200,0);
            name.resize(MultiByteToWideChar(CP_UTF8,0,address.data(),int(address.size()),&name[0],200));
            w.SearchTransit(name);
            if(w.m_Trip.metres>=60 && w.m_Trip.metres<=600) {selected=i;break;}
        }
        assert(selected>=0 && !w.m_Trip.ready);
        w.ShowTransitMap(W::MapZoom::Fit);
        assert(pixel(selected)<width*height);
        click(pixel(selected));
        const auto access=w.WorkAccess(selected);
        assert(w.m_Trip.destination.site==selected && w.m_Trip.destination.x==access[0] &&
               w.m_Trip.destination.y==access[1]);
        const int distance=w.m_Trip.metres;
        const auto landing=w.m_TripRoute.front();
        w.DepartTransit();assert(!w.Riding());
        const int spent=w.m_Resources[ItemArt::EmptyCell];
        w.ChargeTransit();assert(w.m_Trip.ready && !w.CellsInBag());
        assert(w.m_Resources[ItemArt::Fuel]==1 && w.m_Resources[ItemArt::EmptyCell]==spent+1);
        w.DepartTransit();assert(w.Riding() && !w.TransitOpen());
        assert(car.destination==access && w.Destination().site==selected);
        const auto departure=w.TakeSoundEvents();
        assert((departure&GameSound::bit(GameSound::Cue::Depart)) && w.SoundScene().traffic[0].level==1.f);
        w.m_Thirst=30.f;
        ++w.m_Resources[ItemArt::Water];
        w.ShowResources();
        const auto drink=std::find_if(w.m_BagItems.begin(),w.m_BagItems.end(),
            [](const auto& entry){return entry.item==ItemArt::Water;});
        assert(drink!=w.m_BagItems.end());
        const int drinkIndex=int(drink-w.m_BagItems.begin());
        w.m_BagPage=drinkIndex/4;
        w.UseBagSlot(drinkIndex%4);
        assert(w.m_Thirst>30.f);
        assert(w.BagOpen() && w.Riding() && w.InventoryLockerSite()==-1);
        w.CycleBagFilter();w.ToggleBackpack();w.DropBagSlot(0);
        assert(w.BackpackEquipped() && w.BagOpen() && w.Riding());
        w.DismissDialogue();assert(w.Riding() && !w.BagOpen());
        {
            auto& walker=w.m_Residents.front();
            const auto saved=walker;
            walker.interior={};walker.walking=false;
            walker.worldX=float(car.route.back()[0]);walker.worldY=float(car.route.back()[1]);
            for(int tick=0;tick<12;++tick) w.UpdateTransit(.25f);
            assert(car.yielding && car.progress==0.f && car.tile==start && car.rangeMetres==W::CellRange);
            assert(w.TakeSoundEvents()&GameSound::bit(GameSound::Cue::Pedestrian));
            assert(car.wheelAngle==0.f);
            walker=saved;
            const auto target=car.route.back();
            auto& flags=w.m_Traffic[(target[1]+W::kWorldExtent)*W::kWorldSide+target[0]+W::kWorldExtent];
            const auto before=flags;
            flags|=W::Crossing;
            w.UpdateTransit(.25f);
            assert(!car.yielding && !car.waitingForCar && car.progress>0.f && car.speed>0.f);
            assert(fabsf(car.wheelAngle-4.f*car.progress/.375f)<.001f);
            flags=before;
        }
        w.Update(.1f);
        assert(car.progress>0 && car.rangeMetres<W::CellRange);
        assert(w.SoundScene().traffic[0].speed>0);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto reload=W::LoadGame(path,nullptr,1280,720);
        assert(reload && reload->Riding() && reload->m_Cars.front().route==car.route);
        auto& r=*reload;
        r.m_MoveLeft=true;
        for(int frame=0;frame<1000 && r.Riding();++frame) {
            r.Update(.1f);
            const auto& c=r.m_Cars.front();
            if(r.Riding()) assert(c.X()==r.m_PlayerX && c.Y()==r.m_PlayerY && r.MotorRoad(c.tile));
        }
        auto& parked=r.m_Cars.front();
        assert(parked.direction==r.LaneHeading(landing));
        assert(r.OuterLane(parked.tile));
        assert(!r.Riding() && parked.tile==landing && parked.passenger==W::EmptyCar && r.CanBoard(0));
        const auto arrival=r.TakeSoundEvents();
        assert((arrival&GameSound::bit(GameSound::Cue::Arrive)) && (arrival&GameSound::bit(GameSound::Cue::ExitCar)));
        assert(r.SoundScene().traffic[0].level==0);
        assert(std::abs(parked.rangeMetres-(W::CellRange-distance))<.12f);
        r.m_MoveLeft=false;
        r.BoardCar(0);r.SearchTransit(L"내 거처");assert(r.m_Trip.ready);
        r.DepartTransit();r.Update(.1f);
        // A parked car immediately in front may have only just started yielding.
        for(int i=0;i<100 && parked.rangeMetres==W::CellRange-distance;++i) {
            assert(r.Riding() && (parked.waitingForCar || parked.yielding || parked.retry>0));
            r.Update(.1f);
        }
        assert(parked.rangeMetres<W::CellRange-distance);
        r.StopTransit();
        for(int i=0;i<1000 && r.Riding();++i) r.Update(.1f);
        assert(r.OuterLane(parked.tile));
        assert((r.TrafficAt(parked.tile)&W::Curb) && parked.direction==r.LaneHeading(parked.tile));
        assert(!r.Riding() && parked.rangeMetres>0 && parked.rangeMetres<W::CellRange-distance);
        w.StopTransit();
        for(int i=0;i<1000 && w.Riding();++i) w.Update(.1f);
        assert(!w.Riding());
        auto& npc=w.m_Residents.front();
        npc.interior={};npc.usesBuildingSurface=false;npc.rest=W::ResidentRest::Awake;
        w.m_PlayerX=car.X()+4;
        npc.worldX=car.X();npc.worldY=car.Y();npc.workRoute.assign(150,w.WorkAccess(selected));
        npc.nextRideCheck=0;npc.threatWait=npc.machineRecovery=0;npc.jobSite=-1;
        // Player pins may be farther from a curb than the resident's
        // eight-cell walking limit. Verify that refusal, then request the
        // very same route with the reachable curb as the walk target.
        W::WalkTile curb{};
        assert(w.ParkingNear(access,0,curb));
        if(std::hypot(curb[0]-access[0],curb[1]-access[1])>8.f) {
            w.TryResidentRide(0);
            assert(npc.car<0 && car.passenger==W::EmptyCar);
            npc.nextRideCheck=0;
            npc.workRoute.assign(150,curb);
        }
        car.rangeMetres=0.f;
        npc.belongings[ItemArt::Cell]=1;
        w.TryResidentRide(0);
        assert(npc.belongings[ItemArt::Cell]==0 && car.rangeMetres==W::CellRange);
        assert(npc.car==0 && car.passenger==0 && !w.CanBoard(0));
        const float before=car.rangeMetres;
        w.Update(.1f);
        assert(w.SaveGame(path,true));
        reload.reset();
        reload=W::LoadGame(path,nullptr,1280,720);
        assert(reload && reload->m_Residents.front().car==0);
        for(int f=0;f<1000 && reload->m_Residents.front().car>=0;++f) reload->Update(.1f);
        assert(reload->m_Cars.front().passenger==W::EmptyCar && reload->m_Cars.front().rangeMetres<before);
        // Exercise an old v58 vehicle parked across the street centreline.
        auto& legacy=reload->m_Cars.front();
        // A two-lane arrival has no inner lane. Locate an actual wide
        // carriageway with a free inner tile and a legal curb beside it.
        W::WalkTile oldTile{},lateral{};
        bool innerFound=false;
        for(int k=0;k<int(reload->m_Traffic.size());++k) {
            if(!(reload->m_Traffic[k]&W::Curb)) continue;
            const W::WalkTile edge{{k%W::kWorldSide-W::kWorldExtent,k/W::kWorldSide-W::kWorldExtent}};
            lateral=reload->LaneHeading(edge);
            oldTile={{edge[0]-lateral[1],edge[1]+lateral[0]}};
            if((reload->TrafficAt(oldTile)&W::Curb) || !(reload->TrafficAt(oldTile)&W::Flow) ||
               reload->LaneHeading(oldTile)!=lateral || !reload->MotorRoad(oldTile) ||
               reload->CarAt(oldTile,-1) || reload->CarAt(edge,-1)) continue;
            innerFound=true;break;
        }
        assert(innerFound && reload->MotorRoad(oldTile) && !(reload->TrafficAt(oldTile)&W::Curb));
        legacy.tile=oldTile;legacy.direction={{lateral[1],-lateral[0]}};
        const float oldRange=legacy.rangeMetres;
        assert(reload->SaveGame(path,true));
        reload.reset();
        reload=W::LoadGame(path,nullptr,1280,720);
        assert(reload);
        const auto& aligned=reload->m_Cars.front();
        assert((reload->TrafficAt(aligned.tile)&W::Curb) && aligned.direction==reload->LaneHeading(aligned.tile));
        assert(std::abs(aligned.rangeMetres-oldRange)<.01f);
        WriteOlderSave(path,57);
        auto old=W::LoadGame(path,nullptr,1280,720);
        assert(old && !old->Riding() && old->m_Cars.size()==w.m_Cars.size());
        DeleteFileW(path.c_str());
        std::cout<<"PASS: public cars "<<w.m_Cars.size()<<" seed "<<seed<<" trip "<<distance<<" m, exact address, energy cell, stop, NPC reuse, v57/v58"<<std::endl;
    }

    static void CheckResidentLounge(unsigned seed)
    {
        using Rest=PrototypeWorld::ResidentRest;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,seed);
        auto& n=w->m_Residents.front();
        const int address=n.home;
        const auto tile=w->GetWorkSite(address).access;
        const auto& paths=w->RoutesForHome(address);
        assert(!paths.sofa.steps.empty() && !paths.bed.steps.empty());
        n.worldX=n.goalX=float(tile[0]);n.worldY=n.goalY=float(tile[1]);
        n.interior={};n.floor=0;n.elevation=0;n.usesBuildingSurface=false;
        n.rethinkAt=0;n.workRoute.clear();n.fatigue=28;n.rest=Rest::Awake;
        n.meals=2;n.hunger=0;n.hydration=100;n.drinkingWater=1;n.nextMarketCheck=99999;
        n.nextShift=99999;
        for(int t=0;t<180 && n.rest!=Rest::Sitting;++t) w->Update(.25f);
        if(n.rest!=Rest::Sitting) std::cerr<<"Sofa state "<<int(n.rest)<<" home "<<address<<" pos "<<n.worldX<<","<<n.worldY<<" goal "<<n.goalX<<","<<n.goalY<<std::endl;
        assert(n.rest==Rest::Sitting && !n.walking && w->HomeAddress(n.interior)==address);
        assert(std::hypot(paths.sofa.steps.back().x-n.worldX,paths.sofa.steps.back().y-n.worldY)<.02f);
        const float fatigue=n.fatigue;
        w->Update(.25f);
        assert(n.fatigue<fatigue && n.fatigue>fatigue-.5f);
        const auto path=SaveFixturePath();
        assert(w->SaveGame(path,true));
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->m_Residents.front().rest==Rest::Sitting);
        WriteOlderSave(path,56);
        auto legacy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(legacy && legacy->m_Residents.front().rest==Rest::Awake);
        auto& old=legacy->m_Residents.front();
        const auto entry=BuildingInterior::Get(old.interior.model)->entry;
        const auto at=DoorWorldPosition(old.interior,entry.x,entry.y+.9f);
        old.worldX=old.goalX=at[0];old.worldY=old.goalY=at[1];old.elevation=entry.z;
        old.rest=Rest::Sleeping;old.fatigue=70.f;
        assert(legacy->SaveGame(path,true));
        WriteOlderSave(path,56);
        auto resumed=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(resumed && resumed->m_Residents.front().rest==Rest::Entering);
        auto& walker=resumed->m_Residents.front();
        for(int tick=0;tick<140 && walker.rest!=Rest::Sleeping;++tick) resumed->Update(.25f);
        assert(walker.rest==Rest::Sleeping &&
            std::hypot(walker.worldX-paths.bed.steps.back().x,walker.worldY-paths.bed.steps.back().y)<.02f);
        legacy.reset();resumed.reset();
        w->m_WorldSeconds=(23.5f-DayLighting::WorldStartHour)*DayLighting::SecondsPerHour;
        n.hunger=0;n.hydration=100;
        for(int tick=0;tick<160 && n.rest!=Rest::Sleeping;++tick) {
            w->Update(.25f);
            assert(w->HomeAddress(n.interior)==address);
        }
        assert(n.rest==Rest::Sleeping && std::hypot(paths.bed.steps.back().x-n.worldX,paths.bed.steps.back().y-n.worldY)<.02f);
        auto& seated=loaded->m_Residents.front();
        seated.drinkingWater=0;seated.homeWater=0;seated.hydration=30;
        for(int t=0;t<160 && seated.interior.model>=0;++t) loaded->Update(.25f);
        assert(seated.interior.model<0);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: resident returns, sits, recovers, reloads and leaves for water "<<seed<<std::endl;
    }

    static void CheckResidentLife()
    {
        using Rest=PrototypeWorld::ResidentRest;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int requester=0;
        auto& hungry=world->m_Residents[requester];
        int friendId=-1, hostileId=-1;
        for(int i=1;i<int(world->m_Residents.size());++i) {
            if(world->m_Residents[i].village!=hungry.village) continue;
            assert(world->ResidentAffinity(requester,i)==0 && world->ResidentAffinity(i,requester)==0);
            if(friendId<0 && world->m_Residents[i].restThreshold!=hungry.restThreshold) friendId=i;
            else if(hostileId<0) hostileId=i;
        }
        assert(friendId>=0 && hostileId>=0);
        world->m_PeerMemories[{hostileId,requester}].liking=-30;
        auto& neighbor=world->m_Residents[friendId];
        auto& hostile=world->m_Residents[hostileId];
        assert(neighbor.restThreshold!=hungry.restThreshold);
        const auto access=world->GetWorkSite(hungry.home).access;
        auto place=[&](PrototypeWorld::ResidentNpc& resident) {
            resident.worldX=resident.goalX=float(access[0]);
            resident.worldY=resident.goalY=float(access[1]);
            resident.interior={};
            resident.floor=0;
            resident.rethinkAt=0.f;
            resident.workRoute.clear();
        };
        place(hungry);place(neighbor);place(hostile);
        neighbor.belongings[5]=hostile.belongings[5]=2;
        neighbor.generosity=hostile.generosity=0;
        assert(!world->CanShareResidentMeal(requester,friendId));
        assert(world->ResidentAffinity(requester,friendId)==world->ResidentAffinity(friendId,requester));
        neighbor.generosity=100;
        hostile.generosity=100;
        assert(world->CanShareResidentMeal(requester,friendId));
        assert(!world->CanShareResidentMeal(requester,hostileId));
        neighbor.floor=1;
        assert(!world->CanShareResidentMeal(requester,friendId));
        neighbor.floor=0;
        const int crops=hungry.belongings[5];
        assert(world->TryShareResidentMeal(requester));
        assert(hungry.belongings[5]==crops+1 && neighbor.belongings[5]==1 && hostile.belongings[5]==2);
        hungry.hunger=PrototypeWorld::ResidentNpc::MealHunger;
        world->EatResidentMeal(hungry);
        assert(hungry.belongings[5]==crops && hungry.mealsToday==1);
        hungry.nextFoodRequestAt=0.f;
        hungry.drinkingWater=2; hungry.hydration=90.f;
        neighbor.homeWater=neighbor.drinkingWater=neighbor.waterToCarry=0;
        neighbor.hunger=0.f; neighbor.belongings[5]=2;
        const auto foodPair=std::make_pair(friendId,requester);
        const int outstanding=world->m_PeerMemories.at(foodPair).social.cropDebt;
        assert(world->TryShareResidentMeal(requester));
        assert(neighbor.drinkingWater==1 && hungry.drinkingWater==1);
        assert(neighbor.belongings[5]==1 && hungry.belongings[5]==crops+1);
        assert(world->m_PeerMemories.at(foodPair).social.cropDebt==outstanding);
        assert(world->m_PeerMemories.at(foodPair).social.history[0].event==PrototypeWorld::SocialEvent::Trade);
        --hungry.belongings[5];
        const int savedPantry=hungry.pantry;
        hungry.pantry=0;
        neighbor.drinkingWater=0; neighbor.belongings[5]=2;
        assert(!world->TryBarterReserve(requester));
        hungry.drinkingWater=2;
        assert(world->TryBarterReserve(requester));
        assert(hungry.drinkingWater==1 && neighbor.drinkingWater==1);
        assert(hungry.belongings[5]==1 && neighbor.belongings[5]==1);
        hungry.pantry=savedPantry; --hungry.belongings[5];

        for(auto* other:{&neighbor,&hostile}) {
            other->worldX=other->goalX=float(world->m_StartX);
            other->worldY=other->goalY=float(world->m_StartY);
        }
        hungry.fatigue=hungry.restThreshold+1.f;
        const auto home=world->ResidentHomeEntrance(hungry);
        for(int tick=0;tick<300 && hungry.rest!=Rest::Sleeping;++tick) world->Update(.1f);
        assert(hungry.rest==Rest::Sleeping && hungry.interior.index==home.index &&
            hungry.interior.facility==home.facility && hungry.floor==0);
        assert(!hungry.walking);
        const auto& bedRoute=world->RoutesForHome(hungry.home).bed;
        assert(!bedRoute.steps.empty() && SupplyMesh::kind(bedRoute.furniture.asset)==SupplyMesh::HomeBed);
        assert(std::hypot(hungry.worldX-bedRoute.steps.back().x,hungry.worldY-bedRoute.steps.back().y)<.02f);
        const float fatigue=hungry.fatigue;
        const float threshold=hungry.restThreshold;
        const int town=world->m_StartCity;
        for(int i=0;i<55;++i)
            world->RecordMonitorEvent(town,"resident_aid","이웃의 도움 "+std::to_string(i));
        const auto chronicle=world->m_Monitor.RecentChanges(town,48);
        assert(world->m_Monitor.history[town].size()==48 && chronicle.find("이웃의 도움 54")!=std::string::npos);
        assert(chronicle.find("이웃의 도움 6\n")==std::string::npos);
        wchar_t directory[MAX_PATH]{};
        assert(GetTempPathW(MAX_PATH,directory)>0);
        const std::wstring path=std::wstring(directory)+L"reascend-resident-life-"+std::to_wstring(GetCurrentProcessId())+L".save";
        assert(world->SaveGame(path));
        world.reset();
        std::ifstream saved(path,std::ios::binary);
        std::string header;
        std::getline(saved,header);
        saved.close();
        assert(header.find("REASCEND-59 ")==0);
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded);
        assert(loaded->m_Monitor.RecentChanges(town,48)==chronicle);
        auto& resident=loaded->m_Residents[requester];
        assert(resident.rest==Rest::Sleeping && resident.fatigue==fatigue && resident.interior.index==home.index &&
            resident.restThreshold==threshold);
        const int pantry=resident.pantry;
        resident.belongings[5]=0;
        resident.meals=0;
        resident.hunger=0.f;
        for(int tick=0;tick<900 && resident.interior.model>=0;++tick) loaded->Update(.1f);
        if(resident.rest!=Rest::Awake || resident.interior.model>=0)
            std::cerr<<"Wake state "<<int(resident.rest)<<" feet "<<resident.worldX<<","<<resident.worldY
                <<" goal "<<resident.goalX<<","<<resident.goalY<<" fatigue "<<resident.fatigue<<std::endl;
        assert(resident.rest==Rest::Awake && resident.interior.model<0 && resident.fatigue<fatigue);
        assert(resident.pantry==pantry);
        loaded.reset();

        WriteOlderSave(path,21);
        auto older=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(older && older->m_Residents[requester].rest==Rest::Awake &&
            older->m_Residents[requester].restThreshold==threshold &&
            older->m_Residents[requester].fatigue==0.f);
        std::ofstream(path,std::ios::binary)<<"REASCEND-23 test backpack save";
        assert(!older->SaveGame(path));
        std::ifstream backpack(path,std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(backpack),{})=="REASCEND-23 test backpack save");
        backpack.close();
        DeleteFileW(path.c_str());
        std::cout<<"PASS: resident personality thresholds, direct sharing, hostile refusal, home rest, wake, save and migration\n";
    }

    static void CheckResidentConversation()
    {
        PrototypeWorld world(nullptr,1280,720,20260915u);
        world.m_Guards.clear();
        int resident=-1,workshop=-1;
        std::vector<PrototypeWorld::WalkTile> route;
        for(int i=0;i<int(world.m_Residents.size()) && resident<0;++i) {
            const auto& person=world.m_Residents[i];
            if(person.village!=world.m_StartCity || person.home<0) continue;
            for(int address=0;address<int(world.m_Facilities.size()+world.m_Buildings.size());++address) {
                const auto site=world.GetWorkSite(address);
                if(site.type!=TypeId(FacilityType::FabricationRepairWorkshop) ||
                   world.MonitoringCityForDistrict(site.district)!=person.village) continue;
                auto path=world.VillagePath(site.access,world.WorkAccess(person.home));
                if(path.size()<8 || path.size()>36) continue;
                resident=i;
                workshop=address;
                route=std::move(path);
                break;
            }
        }
        assert(resident>=0 && workshop>=0);
        auto& npc=world.m_Residents[resident];
        const int original=npc.home;
        const auto position=route[route.size()/2];
        npc.worldX=npc.goalX=float(position[0]);npc.worldY=npc.goalY=float(position[1]);
        npc.relationship=0;npc.hydration=100.f;npc.fatigue=0.f;npc.hunger=0.f;
        npc.meals=2;npc.belongings[ItemArt::Wood]=PrototypeWorld::kCrateWood;
        for(int i=0;i<int(world.m_Residents.size());++i) if(i!=resident) {
            world.m_Residents[i].worldX=position[0]+30.f;
            world.m_Residents[i].worldY=float(position[1]);
        }

        auto standNear=[&](float dx,float dy) {
            world.m_PlayerX=world.m_CameraX=npc.worldX+dx;
            world.m_PlayerY=world.m_CameraY=npc.worldY+dy;
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_PlayerX,world.m_PlayerY,16,1);
        };
        standNear(.2f,0.f);
        world.Update(.1f);
        assert(npc.walking && npc.workDestination==original);
        const float x=npc.worldX,y=npc.worldY;
        const auto originalRoute=npc.workRoute;
        standNear(.2f,0.f);
        world.Interact(true);
        assert(world.m_ConversingResident==resident && !npc.walking &&
            npc.facing==PlayerMotion::Direction(.2f,.2f));
        world.Update(.25f);
        assert(npc.worldX==x && npc.worldY==y && npc.workDestination==original &&
            npc.workRoute==originalRoute);
        standNear(-.2f,0.f);
        world.Update(.1f);
        assert(npc.facing==PlayerMotion::Direction(-.2f,-.2f) && npc.worldX==x && npc.worldY==y);
        world.DismissDialogue();
        world.Update(.1f);
        assert(world.m_ConversingResident<0 && npc.walking && npc.workDestination==original);

        standNear(.2f,0.f);
        npc.addressKnown=false;
        world.ShowVillage();
        assert(Text(world).find(L"[거처]")==std::wstring::npos);
        world.LearnAddress(resident);
        world.ShowVillage();
        const auto details=Text(world);
        assert(details.find(L"[거처]")!=std::wstring::npos && details.find(L"[주민 ")==std::wstring::npos);
        world.DismissDialogue();
        world.Interact(true);
        assert(world.m_ConversingResident==resident);
        const size_t pages=world.m_DialoguePages.size();
        for(size_t i=0;i<pages;++i) world.NextDialoguePage();
        assert(world.m_ConversingResident<0 && world.GetDialogueText().empty());

        world.Interact(true);
        assert(world.m_ConversingResident==resident);
        world.Update(13.f);
        assert(world.m_ConversingResident<0 && world.GetDialogueText().empty());
        standNear(.2f,0.f);
        world.Interact(true);
        assert(world.m_ConversingResident==resident);
        standNear(4.f,0.f);
        world.Update(.1f);
        assert(world.m_ConversingResident<0 && npc.walking);

        standNear(.2f,0.f);
        world.Interact(true);
        assert(world.m_ConversingResident==resident);
        npc.machineRecovery=1.f;
        world.Update(.1f);
        assert(world.m_ConversingResident<0);
        npc.machineRecovery=npc.threatWait=0.f;
        world.Update(.1f);
        assert(npc.workDestination==original);

        if(workshop<int(world.m_Facilities.size())) {
            world.m_Facilities[workshop].inspected=true;
            world.m_Facilities[workshop].studied=true;
        } else {
            auto& parcel=world.m_Buildings[workshop-world.m_Facilities.size()];
            parcel.inspected=parcel.studied=true;
        }
        world.m_CrateWorkshop=workshop;
        standNear(.2f,0.f);
        world.Interact(true);
        assert(world.m_ConversingResident==resident);
        const size_t otherId=(resident+1)%world.m_Residents.size();
        auto& other=world.m_Residents[otherId];
        other.worldX=world.m_PlayerX;other.worldY=world.m_PlayerY;
        world.m_SceneGraph.FindActor(world.m_ResidentActors[otherId])->SetPosition(other.worldX,other.worldY);
        world.m_SceneGraph.Cull(world.m_PlayerX,world.m_PlayerY,16,1);
        assert(world.FindNearbyResident()!=resident);
        world.TeachCropCrate();
        assert(world.m_ConversingResident==resident && npc.crateOrderPending && npc.crateWorkshop==workshop);
        assert(!other.crateOrderPending);
        world.Update(.1f);
        assert(!npc.walking && npc.workDestination==original);
        world.DismissDialogue();
        world.Update(.1f);
        assert(npc.workDestination==workshop && npc.workDestination!=original);
        for(int step=0;step<400 && npc.crateOrderPending;++step) world.Update(.25f);
        assert(!npc.crateOrderPending && npc.personalCrates==1 && !npc.belongings[ItemArt::Wood]);
        std::cout<<"PASS: moving resident stops and faces the player, resumes the original route or completes the newly taught work\n";
    }

    static void CheckProductionCooperation()
    {
        using World=PrototypeWorld;
        auto world=std::make_unique<World>(nullptr,1280,720,20260915u);
        auto& w=*world;
        const int worker=w.m_LocalWorker;
        auto& npc=w.m_Residents[worker];
        auto& shop=w.m_CityWorkshops[npc.village];
        const auto door=w.GetWorkSite(shop.site).access;
        int other=-1;
        for(int i=0;i<int(w.m_Residents.size());++i)
            if(i!=worker && w.m_Residents[i].village==npc.village) {other=i;break;}
        assert(other>=0);
        auto& neighbor=w.m_Residents[other];
        npc.worldX=neighbor.worldX=float(door[0]);
        npc.worldY=neighbor.worldY=float(door[1]);
        npc.belongings[ItemArt::Crop]=3;
        npc.belongings[ItemArt::Wood]=3;
        npc.homeSupplies[ItemArt::Wood]=0;
        neighbor.belongings[ItemArt::Wood]=2;
        neighbor.crateWorkshop=shop.site;
        neighbor.personalCrates=1;
        neighbor.generosity=80;
        const auto pair=std::make_pair(other,worker);
        w.m_PeerMemories[pair].liking=70;
        w.ConsiderStorageProject(worker);
        assert(!npc.crateOrderPending && !w.TryShareWorkMaterial(worker,ItemArt::Wood));
        shop.stage=World::WorkshopStage::DrillCollected;
        neighbor.worldX+=2.f;
        w.ConsiderStorageProject(worker);
        assert(!npc.crateOrderPending && !w.TryShareWorkMaterial(worker,ItemArt::Wood));
        neighbor.worldX=npc.worldX;
        npc.nextMaterialRequestAt=0.f;
        w.m_PeerMemories[pair].liking=-50;
        w.ConsiderStorageProject(worker);
        assert(!npc.crateOrderPending);
        npc.nextMaterialRequestAt=0.f;
        w.m_PeerMemories[pair].liking=70;
        w.ConsiderStorageProject(worker);
        assert(npc.crateOrderPending && npc.crateWorkshop==shop.site);
        assert(w.ObtainResidentMaterial(npc,ItemArt::Wood,World::kCrateWood));
        assert(npc.belongings[ItemArt::Wood]==4 && neighbor.belongings[ItemArt::Wood]==1);
        const auto& memory=w.m_PeerMemories.at({worker,other});
        assert(memory.social.history[0].event==World::SocialEvent::Cooperative);
        assert(!w.TryShareWorkMaterial(worker,ItemArt::Wood));
        const int debt=w.m_PeerMemories.at(pair).social.cropDebt;
        w.ShareAidMemory(worker,other,ItemArt::Crop);
        assert(w.m_PeerMemories.at(pair).social.cropDebt==debt+1);
        const int trust=w.m_PeerMemories.at(pair).social.trust;
        w.ShareAidMemory(other,worker,ItemArt::Crop);
        assert(w.m_PeerMemories.at(pair).social.cropDebt==debt && w.m_PeerMemories.at(pair).social.trust>trust);
        assert(w.m_PeerMemories.at(pair).social.history.front().event==World::SocialEvent::Repaid);
        npc.belongings[ItemArt::Wood]=3;
        neighbor.belongings[ItemArt::Wood]=2;
        neighbor.generosity=0;
        w.m_PeerMemories[pair].liking=5;
        neighbor.hydration=90.f; neighbor.hunger=0.f;
        npc.nextMaterialRequestAt=0.f;
        assert(!w.TryShareWorkMaterial(worker,ItemArt::Wood));
        neighbor.hydration=10.f; neighbor.drinkingWater=0;
        npc.hydration=90.f; npc.hunger=0.f; npc.drinkingWater=1;
        npc.nextMaterialRequestAt=0.f;
        assert(!w.TryShareWorkMaterial(worker,ItemArt::Wood));
        assert(npc.drinkingWater==1 && neighbor.belongings[ItemArt::Wood]==2);
        npc.nextMaterialRequestAt=0.f; npc.drinkingWater=2;
        assert(w.TryShareWorkMaterial(worker,ItemArt::Wood));
        assert(npc.drinkingWater==1 && neighbor.drinkingWater==1);
        assert(npc.belongings[ItemArt::Wood]==4 && neighbor.belongings[ItemArt::Wood]==1);
        assert(w.m_PeerMemories.at(pair).social.history.front().event==World::SocialEvent::Trade);
        const int afterTrade=w.m_PeerMemories.at(pair).social.trust;
        npc.nextMaterialRequestAt=0.f; npc.belongings[ItemArt::Wood]=3;
        neighbor.belongings[ItemArt::Wood]=2;
        neighbor.hydration=90.f; neighbor.hunger=World::ResidentNpc::MealHunger; neighbor.meals=0;
        neighbor.belongings[ItemArt::Crop]=0; npc.belongings[ItemArt::Crop]=2;
        assert(w.TryShareWorkMaterial(worker,ItemArt::Wood));
        assert(neighbor.belongings[ItemArt::Crop]==1 && npc.belongings[ItemArt::Crop]==1);
        assert(w.m_PeerMemories.at(pair).social.trust==afterTrade);
        // Repeat across a month with external daily replenishment and consumption.
        for(int day=1;day<=30;++day) {
            w.m_WorldSeconds+=DayLighting::SecondsPerDay;
            npc.belongings[ItemArt::Wood]=3;
            neighbor.belongings[ItemArt::Wood]=2;
            npc.belongings[ItemArt::Crop]=2;
            neighbor.belongings[ItemArt::Crop]=0;
            assert(w.TryShareWorkMaterial(worker,ItemArt::Wood));
            assert(neighbor.belongings[ItemArt::Crop]==1 && npc.belongings[ItemArt::Crop]==1);
            assert(npc.belongings[ItemArt::Wood]==4 && neighbor.belongings[ItemArt::Wood]==1);
            assert(w.m_PeerMemories.at(pair).social.trust==World::SocialBound(afterTrade+day));
            assert(w.m_PeerMemories.at(pair).social.cropDebt==debt);
        }
        std::cout<<"PASS: household demand, taught recipe, safe local workshop and in-person cooperative handover\n";
    }

    static void CheckSocialMemory()
    {
        using World=PrototypeWorld;
        using Event=World::SocialEvent;
        auto game=std::make_unique<World>(nullptr,1280,720,20260915u);
        auto& w=*game;
        const int a=0,b=1,c=2;
        auto& person=w.m_Residents[a];
        auto& s=person.social;
        person.relationship=0;
        person.hydration=100;person.fatigue=0;person.hunger=0;
        person.meals=0;person.pantry=0;person.belongings[ItemArt::Crop]=0;
        person.drinkingWater=person.homeWater=person.waterToCarry=0;
        person.rest=World::ResidentRest::Awake;person.walking=false;
        VisitResident(w,a);
        for(int i=0;i<100;++i) w.RecordConversation(a);
        assert(person.relationship==0 && !s.trust && !s.closeness && s.history[0].event==Event::Greeting);
        person.relationship=-8;
        w.m_WorldSeconds+=.1f;
        w.RecordConversation(a);
        assert(person.relationship==-8);
        w.m_WorldSeconds+=3;
        w.RecordConversation(a);
        assert(person.relationship< -8 && s.grievance>0 && s.history[0].event==Event::Interrupted);
        const int irritation=s.grievance;
        const int beforeNews=w.m_NpcConversationCount;
        w.TalkToResident(a);
        assert(w.m_ConversingResident<0 && w.m_NpcConversationCount==beforeNews);
        w.DealWithResident(true,false);
        assert(s.grievance<irritation && !s.trust);
        person.relationship=-30;
        w.m_Resources[ItemArt::Wood]=1;
        w.m_Resources[ItemArt::Water]=1;
        assert(!w.CanTalkToResident(a) && !w.TransferToResident(a,ItemArt::Wood));
        assert(!w.TransferToResident(a,ItemArt::Water));
        person.hydration=5.f;
        assert(w.TransferToResident(a,ItemArt::Water)==1 && person.drinkingWater==1);
        assert(person.relationship<0 && !w.m_Resources[ItemArt::Water]);
        person.drinkingWater=0;
        person.hydration=100.f;
        w.m_Resources[ItemArt::Wood]=0;
        person.relationship=0;
        person.social={};
        w.m_Resources[ItemArt::Water]=5;
        w.DealWithResident(false,true);
        assert(w.m_Resources[ItemArt::Water]==4 && person.drinkingWater==1);
        assert(person.relationship==0 && !s.trust && s.history[0].event==Event::Surplus);
        w.DealWithResident(false,true);
        assert(w.m_Resources[ItemArt::Water]==4 && person.drinkingWater==1 && !s.trust);

        // Compare identical gifts under an actual shortage. Only real transfer
        // should grant goodwill or complete a promise.
        person.social={};
        person.hydration=5;person.drinkingWater=0;
        assert(w.CurrentRequest(a)==ItemArt::Water);
        w.DealWithResident(false,false);
        assert(s.requestedItem==ItemArt::Water && s.promisedUntil>w.m_WorldSeconds);
        w.m_PlayerX+=10.f;
        assert(!w.TransferToResident(a,ItemArt::Water));
        w.m_PlayerX=person.worldX;
        assert(!s.trust && w.m_Resources[ItemArt::Water]==4);
        auto& witness=w.m_Residents[b];
        witness.worldX=person.worldX;witness.worldY=person.worldY;witness.floor=person.floor;
        witness.interior=person.interior;witness.elevation=person.elevation;
        witness.usesBuildingSurface=person.usesBuildingSurface;
        witness.rest=World::ResidentRest::Awake;
        auto& distant=w.m_Residents[c];
        distant.worldX=person.worldX+10.f;
        w.DealWithResident(false,false);
        assert(s.history[0].event==Event::Fulfilled && s.promisedUntil<0 && person.drinkingWater==1);
        assert(w.m_Resources[ItemArt::Water]==3 && person.relationship>=6 && s.trust>=4);
        assert(witness.social.reputation>0 && !distant.social.reputation);
        const int warm=person.relationship,trust=s.trust;
        w.DealWithResident(false,true);
        assert(warm==person.relationship && trust==s.trust && w.m_Resources[ItemArt::Water]==3);

        person.hunger=World::ResidentNpc::MealHunger;
        assert(w.CurrentRequest(a)==ItemArt::Crop);
        w.DealWithResident(false,false);
        assert(s.requestedItem==ItemArt::Crop);
        person.meals=1;
        w.UpdateSocial(a);
        assert(s.promisedUntil<0 && s.trust==trust && s.history[0].event==Event::Request);
        person.meals=0;
        w.DealWithResident(false,false);
        const float due=s.promisedUntil;
        assert(due>w.m_WorldSeconds);
        const int before=w.ResidentAffinity(a,b);
        w.ShareAidMemory(a,b,ItemArt::Crop);
        assert(w.ResidentAffinity(a,b)==(std::min)(100,before+4));
        assert(w.ResidentAffinity(b,a)==before);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        game.reset();
        auto restored=World::LoadGame(path,nullptr,1280,720);
        assert(restored);
        auto& other=restored->m_Residents[a];
        auto& history=other.social;
        assert(other.relationship==warm && history.trust==trust);
        assert(history.promisedUntil==due && history.requestedItem==ItemArt::Crop);
        assert(history.history[0].event==Event::Promise && history.history[1].event==Event::Request);
        assert(restored->ResidentAffinity(a,b)==(std::min)(100,before+4));
        restored->m_WorldSeconds=due+1;
        restored->UpdateSocial(a);
        const int lost=history.trust;
        assert(lost<trust && history.promisedUntil<0.f && history.history[0].event==Event::Broken);
        restored->UpdateSocial(a);
        assert(history.trust==lost);
        restored->ChangeSocialIdentity(b);
        assert(restored->m_PeerMemories.at({a,-1}).social.trust==lost);
        assert(other.relationship==(std::min)(100,before+4));
        restored.reset();
        WriteOlderSave(path,38);
        restored=World::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Residents[a].relationship==warm);
        assert(restored->m_Residents[a].social.history[0].event==Event::None);
        auto& injured=restored->m_Residents[a];
        VisitResident(*restored,a);
        injured.health=88.f;injured.machineRecovery=7.f;
        restored->m_Resources[ItemArt::Bandage]=3;
        restored->m_PlayerX+=1.f;
        restored->OfferFirstAid(a);
        assert(injured.health==88.f && restored->m_Resources[ItemArt::Bandage]==3);
        VisitResident(*restored,a);
        restored->OfferFirstAid(a);
        assert(injured.health==96.f && injured.machineRecovery<=2 && injured.relationship>warm);
        const int afterAid=injured.relationship;
        restored->OfferFirstAid(a);
        restored->OfferFirstAid(a);
        assert(injured.health==100.f && injured.relationship==afterAid && restored->m_Resources[ItemArt::Bandage]==1);
        assert(injured.social.history[0].event==Event::Treated && restored->SaveGame(path));
        restored.reset();
        auto checked=World::LoadGame(path,nullptr,1280,720);
        assert(checked && checked->m_Residents[a].social.history[0].event==Event::Treated);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: social need, repetition, apology, witnessed gifts, promises, peer memory, succession and v38 migration\n";
    }

    static void CheckMaterialBarter()
    {
        PrototypeWorld world(nullptr,1280,720,20260915u);
        const int resident=world.m_CityWorkshops[world.m_StartCity].worker;
        assert(resident>=0);
        auto& npc=world.m_Residents[resident];
        auto& shop=world.m_CityWorkshops[npc.village];
        const auto access=world.WorkAccess(npc.home);
        for(size_t i=0;i<world.m_Residents.size();++i) {
            auto& person=world.m_Residents[i];
            person.worldX=float(access[0])+(int(i)==resident?0.f:100.f);
            person.worldY=float(access[1]);
            world.m_SceneGraph.FindActor(world.m_ResidentActors[i])->SetPosition(person.worldX,person.worldY);
        }
        world.m_PlayerX=npc.worldX;world.m_PlayerY=npc.worldY;
        world.m_SceneGraph.Cull(npc.worldX,npc.worldY,16,1);
        assert(world.FindNearbyResident()==resident);
        npc.relationship=0;
        npc.meals=3;
        npc.personalKnowledge=1;
        shop.stage=PrototypeWorld::WorkshopStage::ShaftOrdered;
        auto& bag=world.m_Resources;
        bag.fill(0);
        bag[ItemArt::Crop]=bag[ItemArt::Wood]=bag[ItemArt::MachinePart]=1;
        bag[ItemArt::Stone]=117;
        const auto before=bag;
        const auto initialBelongings=npc.belongings;
        auto original=npc;
        npc.homeWater=2;
        --bag[ItemArt::Stone];
        world.ChangePrivateStock(resident,false,false);
        assert(npc.homeWater==2);
        world.ChangePrivateStock(resident,true,false);
        assert(npc.homeWater==1 && npc.theftWitnessed && bag[ItemArt::Water]==1 && npc.relationship<0);
        world.OpenResidentMenu(resident,true);
        assert(!world.ExchangeOpen());
        world.ChangePrivateStock(resident,false,true);
        assert(npc.homeWater==2 && !bag[ItemArt::Water] && npc.missingItem<0);
        npc=original;bag=before;
        world.ShowSettlement();world.DismissDialogue();
        npc.personalKnowledge=0;npc.social.trust=1;
        world.m_PlayerDiscovery=1;
        world.OpenResidentMenu(resident,true);
        assert(world.CanOfferTeaching());
        world.ToggleTeachingOffer();
        world.ChangeOffer(2,true,1);
        assert(!world.ConfirmOffer() && npc.personalKnowledge==0);
        --bag[ItemArt::Stone];
        assert(world.ConfirmOffer() && npc.personalKnowledge==1 && npc.meals==2);
        world.OpenResidentMenu(resident,true);
        assert(!world.CanOfferTeaching());
        world.DismissDialogue();
        npc=original;bag=before;world.m_PlayerDiscovery=world.m_PublicKnowledge=0;
        npc.social.cropDebt=1;npc.cropDue=world.m_WorldSeconds;
        world.UpdateSocial(resident);
        const int trust=npc.social.trust;
        world.UpdateSocial(resident);
        assert(npc.debtOverdue && trust<0 && npc.social.trust==trust);
        assert(world.TransferToResident(resident,ItemArt::Crop) && !npc.debtOverdue && !npc.social.cropDebt);
        npc=original;bag=before;
        world.OpenResidentMenu(resident);
        assert(world.ResidentMenuOpen() && !world.ExchangeOpen());
        world.ResidentAction(1);
        assert(world.ExchangeOpen());
        --bag[ItemArt::Stone];
        world.ChangeOffer(4,false,1);
        world.ChangeOffer(2,true,1);world.ChangeOffer(2,true,1);
        assert(world.TradeAdvice().find(L"역제안")!=std::wstring::npos);
        assert(!world.ConfirmOffer() && npc.meals==3);
        ++bag[ItemArt::Stone];assert(bag==before);
        world.ChangeOffer(4,false,-1);
        world.ChangeOffer(2,true,-1);world.ChangeOffer(2,true,-1);
        world.ChangeOffer(1,false,1); // crop
        world.ChangeOffer(6,false,1); // machine part
        world.ChangeOffer(2,true,1); // food
        world.ChangeOffer(2,true,1);
        assert(world.TradeLine(2,true).selected==2);
        npc.meals=2;
        assert(!world.ConfirmOffer() && bag==before && npc.meals==2);
        npc.meals=3;
        npc.floor=1;
        assert(!world.ConfirmOffer() && bag==before && npc.meals==3);
        npc.floor=0;
        assert(world.ConfirmOffer() && npc.meals==1 && bag[ItemArt::Ration]==2);
        assert(!world.ConfirmOffer() && !bag[ItemArt::Crop] && !bag[ItemArt::MachinePart]);
        assert(npc.belongings[ItemArt::Crop]==initialBelongings[ItemArt::Crop]+1);
        assert(npc.belongings[ItemArt::MachinePart]==initialBelongings[ItemArt::MachinePart]+1);
        world.DismissDialogue();
        npc.meals=3;bag=before;npc.belongings=initialBelongings;
        npc.social={};
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::Crop);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::Wood);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::MachinePart);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::Crop);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::Wood && bag==before && npc.meals==3);

        npc.homeSupplies[ItemArt::Wood]=PrototypeWorld::kCrateWood;
        world.UseSite();
        assert(bag==before && npc.meals==3 && npc.belongings==initialBelongings);
        npc.homeSupplies[ItemArt::Wood]=0;
        world.UseSite(true);
        world.UseSite(true);
        world.UseSite();
        assert(world.ResourceLoad()==120 && bag[ItemArt::Wood]==0 && bag[ItemArt::Ration]==1);
        assert(npc.belongings[ItemArt::Wood]==1 && npc.meals==2);

        world.UseSite(true);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::MachinePart);
        const auto afterWood=bag;
        npc.homeSupplies[ItemArt::MachinePart]=1;
        world.UseSite();
        assert(bag==afterWood && npc.meals==2 && !npc.belongings[ItemArt::MachinePart]);
        npc.homeSupplies[ItemArt::MachinePart]=0;

        world.UseSite(true);
        world.UseSite(true);
        assert(world.m_PendingBarter.item==ItemArt::MachinePart);
        world.m_PlayerX+=3.f;
        world.UseSite();
        assert(bag==afterWood && npc.meals==2 && !npc.belongings[ItemArt::MachinePart]);
        world.m_PlayerX=npc.worldX;
        world.UseSite(true);
        world.UseSite(true);
        npc.relationship=-1;
        world.UseSite();
        assert(bag==afterWood && npc.meals==2 && !npc.belongings[ItemArt::MachinePart]);
        npc.relationship=0;
        world.DealWithResident(false,false);
        assert(npc.social.requestedItem==ItemArt::MachinePart);
        world.ShowRequestJournal();
        assert(world.m_DialogueText.find(ResidentDisplayName(resident))!=std::wstring::npos);
        assert(world.m_DialogueText.find(L"약속")!=std::wstring::npos &&
               world.m_DialogueText.find(L"기계부품")!=std::wstring::npos &&
               world.m_DialogueText.find(L"교환 가능")!=std::wstring::npos);
        world.UseSite(true);
        world.UseSite(true);
        const int rations=bag[ItemArt::Ration];
        world.UseSite();
        assert(world.ResourceLoad()==120 && bag[ItemArt::MachinePart]==0 && bag[ItemArt::Ration]==rations+1);
        assert(npc.belongings[ItemArt::MachinePart]==1 && npc.meals==1);
        assert(npc.social.requestedItem<0 && npc.social.history[0].event==PrototypeWorld::SocialEvent::Fulfilled);
        const auto afterParts=bag;
        world.UseSite();
        assert(bag==afterParts && npc.meals==1);
        for(auto& site:world.m_Facilities)
            site.inspected=site.reported=site.exteriorObserved=site.signRead=false;
        auto available=std::find_if(world.m_Facilities.begin(),world.m_Facilities.end(),[&](const auto& site) {
            return world.ResourceFor(site.type).item==ItemArt::Wood;
        });
        assert(available!=world.m_Facilities.end());
        const auto address=world.FacilityAddress(*available);
        assert(world.RequestSourceHint(ItemArt::Wood).find(address)==std::string::npos);
        available->reported=true;
        assert(world.RequestSourceHint(ItemArt::Wood).find(address)!=std::string::npos && !available->inspected);
        available->stock.resourceTaken=world.ResourceFor(available->type).stock;
        assert(world.RequestSourceHint(ItemArt::Wood).find(address)==std::string::npos);
        world.m_PlayerLockers[shop.site][ItemArt::Wood]=1;
        assert(world.RequestSourceHint(ItemArt::Wood).find("내 보관함")!=std::string::npos);
        npc.meals=3;
        bag.fill(0);
        bag[ItemArt::Scrap]=bag[ItemArt::Water]=1;
        npc.homeWater=npc.drinkingWater=npc.waterToCarry=0;
        npc.hydration=100.f;
        npc.belongings[ItemArt::Scrap]=npc.homeSupplies[ItemArt::Scrap]=0;
        assert(world.BarterRefusal(resident,ItemArt::Water));
        npc.hydration=5.f;
        assert(world.ChooseBarterItem(resident,-1,true)==ItemArt::Water);
        world.m_BackpackGround={world.m_PlayerX+8.f,world.m_PlayerY,0.f,0,false,{}};
        world.m_BackpackState=PrototypeWorld::BackpackState::Grounded;
        assert(!world.TransferToResident(resident,ItemArt::Water) && !world.CompleteBarter(resident,ItemArt::Water));
        assert(!npc.drinkingWater && bag[ItemArt::Water]==1 && npc.meals==3);
        world.m_BackpackState=PrototypeWorld::BackpackState::Worn;
        assert(world.CompleteBarter(resident,ItemArt::Water));
        assert(npc.drinkingWater==1 && !bag[ItemArt::Water] && bag[ItemArt::Ration]==1);
        assert(world.CompleteBarter(resident,ItemArt::Scrap));
        assert(npc.belongings[ItemArt::Scrap]==1 && !bag[ItemArt::Scrap] && bag[ItemArt::Ration]==2);
        assert(npc.meals==1);
        npc.crateOrderPending=true;npc.crateWorkshop=shop.site;
        npc.belongings[ItemArt::Wood]=npc.homeSupplies[ItemArt::Wood]=0;
        npc.worldX=float(available->x);npc.worldY=float(available->y);
        available->stock={};available->reported=false;shop.heard=true;
        world.PrintGeneratedNpcDialogue(resident);
        assert(available->reported && !available->inspected && !available->stock.resourceTaken);
        assert(world.m_DialogueText.find(L"목재 한 개가 필요해")!=std::wstring::npos);
        std::cout<<"PASS: request journal, reported and exhausted sites, stored goods, paid delivery, water and scrap exchanges\n";
        std::cout<<"PASS: material offer selection, resident stash and work needs, range and trust, full-bag swap and meal reserve\n";
    }

    static void CheckHomeLayout()
    {
        using Use=PrototypeWorld::HomeUse;
        PrototypeWorld world(nullptr,1280,720,20260915u);
        const int address=world.PlayerHome();
        assert(address>=0);
        const auto house=world.HomeEntrance(address);
        const auto* room=BuildingInterior::Get(house.model);
        assert(room);
        const auto entry=ModularBuildings::MainEntry(house.model).position;
        std::vector<PrototypeWorld::HomeSpot> spots;
        for(float y=entry.y+1.f;y<entry.y+18.f && spots.size()<3;y+=.3f) {
            for(float x=entry.x-8.f;x<entry.x+8.f && spots.size()<3;x+=.3f) {
                float height;
                int floor;
                if(!room->TryMove(x,y,entry.z,height,0.f,&floor) || floor!=0) continue;
                const PrototypeWorld::HomeSpot spot{{x,y,height},floor};
                if(!world.IsValidHomeSpot(house,spot)) continue;
                if(std::all_of(spots.begin(),spots.end(),[&](const auto& previous) {
                    return std::hypot(previous.feet.x-x,previous.feet.y-y)>1.8f;
                })) spots.push_back(spot);
            }
        }
        assert(spots.size()==3);
        world.m_Interior=house;
        assert(world.FindBedApproach(spots[1].feet));
        world.m_Interior={};
        const auto place=[&](const PrototypeWorld::HomeSpot& spot) {
            const auto pos=DoorWorldPosition(house,spot.feet.x,spot.feet.y);
            world.m_PlayerX=pos[0];world.m_PlayerY=pos[1];
            world.m_PlayerElevation=spot.feet.z;world.m_PlayerFloor=spot.floor;
            world.m_Interior=house;world.m_PlayerUsesBuildingSurface=true;
        };

        world.OpenHomeLayout();
        assert(!world.SelectHomeSite(0) && !world.HasHomeSpot(Use::Storage));
        place({{entry.x,entry.y+.15f,entry.z},0});
        world.OpenHomeLayout();
        assert(world.SelectHomeSite(0) && !world.HasHomeSpot(Use::Storage));

        place(spots[0]);
        const auto visitor=std::find_if(world.m_Residents.begin(),world.m_Residents.end(),
            [](const auto& person){return person.home>=0;});
        assert(visitor!=world.m_Residents.end());
        world.m_Interior=world.HomeEntrance(visitor->home);
        world.OpenHomeLayout();
        assert(!world.SelectHomeSite(0));
        for(int i=0;i<3;++i) {
            place(spots[i]);
            world.OpenHomeLayout();
            assert(world.SelectHomeSite(i) && world.CanUseHomeSpot(Use(i)));
        }

        world.m_Resources[ItemArt::Wood]=6;
        place(spots[1]);
        world.StoreResources();
        assert(world.m_Resources[ItemArt::Wood]==6 && !world.m_PlayerLockers.count(address));
        place(spots[0]);
        world.StoreResources();
        assert(!world.m_Resources[ItemArt::Wood] && world.m_PlayerLockers.at(address)[ItemArt::Wood]==6);
        // An open bag may still show the last location until it refreshes; a click must recheck access.
        place(spots[1]);
        world.UseBagSlot(0);
        assert(!world.m_Resources[ItemArt::Wood] && world.m_PlayerLockers.at(address)[ItemArt::Wood]==6);
        place(spots[0]);
        world.ShowResources();
        world.UseBagSlot(0);
        assert(world.m_Resources[ItemArt::Wood]==6 && !world.m_PlayerLockers.at(address)[ItemArt::Wood]);

        world.DismissDialogue();
        place({{entry.x,entry.y+.15f,entry.z},0});
        world.ToggleSleep();
        assert(!world.IsSleeping());
        place(spots[1]);
        world.m_PlayerFloor=1;
        world.ToggleSleep();
        assert(!world.IsSleeping());
        world.m_PlayerFloor=0;
        world.m_Fatigue=40.f;
        world.ToggleSleep();
        assert(world.IsSleeping());
        world.Update(.25f);
        assert(world.m_Fatigue<40.f);
        world.ToggleSleep();

        world.m_Resources[ItemArt::Stone]=6;
        world.m_Knowledge[0]=1;
        world.CraftGatheringTool();
        assert(!world.m_HasGatheringTool && world.m_Resources[ItemArt::Stone]==6);
        place(spots[2]);
        world.CraftGatheringTool();
        assert(world.m_HasGatheringTool && !world.m_Resources[ItemArt::Stone] && !world.m_Resources[ItemArt::Wood]);

        place(spots[0]);
        world.m_Resources[ItemArt::Water]=2;
        world.StoreResources();
        place(spots[2]);
        world.OpenHomeLayout();
        assert(world.SelectHomeSite(0) && world.CanUseHomeSpot(Use::Storage));
        assert(world.m_PlayerLockers.at(address)[ItemArt::Water]==2);
        place(spots[0]);
        assert(!world.CanUseHomeSpot(Use::Storage));

        const auto save=SaveFixturePath();
        assert(world.SaveGame(save));
        {
            auto loaded=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(loaded && loaded->PlayerHome()==address && loaded->HasHomeSpot(Use::Storage) &&
                loaded->HasHomeSpot(Use::Rest) && loaded->HasHomeSpot(Use::Work));
            assert(!loaded->CanUseHomeSpot(Use::Storage) && loaded->m_PlayerLockers.at(address)[ItemArt::Water]==2);
            loaded->OpenHomeLayout();
            assert(loaded->SelectHomeSite(0,true) && !loaded->HasHomeSpot(Use::Storage));
            loaded->StoreResources();
            assert(loaded->m_Resources[ItemArt::Water]==2);
        }
        WriteOlderSave(save,36);
        {
            auto older=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(older && !older->HasHomeSpot(Use::Storage) && !older->HasHomeSpot(Use::Rest) &&
                !older->HasHomeSpot(Use::Work));
            assert(older->InventoryLockerSite()==address && older->m_PlayerLockers.at(address)[ItemArt::Water]==2);
        }
        world.ApplyPlayerDamage(100.f);
        world.ResolvePlayerDeath();
        assert(!world.HasHomeSpot(Use::Storage) && !world.HasHomeSpot(Use::Rest) && !world.HasHomeSpot(Use::Work));
        DeleteFileW(save.c_str());
        std::cout<<"PASS: home-only flat placement, storage reach, rest and tool crafting, relocation, v36/v37 and succession\n";
    }

    static void CheckHomeVisits()
    {
        using Policy=PrototypeWorld::HomePolicy;
        using Visit=PrototypeWorld::HomeVisit;
        using Rest=PrototypeWorld::ResidentRest;
        PrototypeWorld world(nullptr,1280,720,20260915u);
        const int own=world.PlayerHome();
        assert(own>=0 && world.HomeResident(own)<0 && world.m_HomePolicy==Policy::ByPermission);
        const auto house=world.HomeEntrance(own);
        auto placePlayer=[&](const PrototypeWorld::InteriorTarget& target,float offset) {
            const auto entry=ModularBuildings::MainEntry(target.model).position;
            const auto point=DoorWorldPosition(target,entry.x,entry.y+offset);
            world.m_PlayerX=point[0];world.m_PlayerY=point[1];
            world.m_PlayerElevation=0.f;world.m_PlayerFloor=0;
            world.m_Interior=offset>0.f?target:PrototypeWorld::InteriorTarget{};
            world.m_PlayerUsesBuildingSurface=offset>0.f;
        };
        auto cross=[&](const PrototypeWorld::InteriorTarget& target,float offset) {
            const auto entry=ModularBuildings::MainEntry(target.model).position;
            const float start=DoorLocalPosition(world,target).y;
            const float end=entry.y+offset;
            const int steps=1+int(std::abs(end-start)/.09f);
            for(int i=1;i<=steps;++i) {
                const auto p=DoorWorldPosition(target,entry.x,start+(end-start)*i/steps);
                if(!world.TryMovePlayer(p[0],p[1],target)) return false;
            }
            return true;
        };

        int neighbor=-1;
        const int district=world.GetWorkSite(own).district;
        for(int i=0;i<int(world.m_Residents.size());++i) {
            const auto& resident=world.m_Residents[i];
            if(resident.home>=0 && world.GetWorkSite(resident.home).district==district &&
               ModularBuildings::HasOperableMainDoor(world.HomeEntrance(resident.home).model)) {
                neighbor=i;break;
            }
        }
        assert(neighbor>=0);
        auto& npc=world.m_Residents[neighbor];
        const auto home=world.HomeEntrance(npc.home);
        const auto door=ModularBuildings::MainEntry(home.model).position;
        const auto hostPoint=DoorWorldPosition(home,door.x,door.y+2.35f);
        placePlayer(home,-1.65f);
        npc.worldX=hostPoint[0];npc.worldY=hostPoint[1];npc.interior=home;
        npc.floor=0;npc.elevation=0.f;npc.usesBuildingSurface=true;
        npc.rest=Rest::Sleeping;npc.relationship=0;npc.personalCrates=1;npc.pantry=3;
        world.Interact();
        assert(!world.IsInteriorDoorOpen(home.facility,home.index) && Text(world).find(L"응답")!=std::wstring::npos);
        npc.rest=Rest::Awake;npc.relationship=-20;
        world.Interact();
        assert(world.m_GuestHome==-1 && Text(world).find(L"문 앞")!=std::wstring::npos);
        npc.relationship=0;
        world.Interact();
        assert(world.m_GuestHome==npc.home && world.IsInteriorDoorOpen(home.facility,home.index));
        assert(world.HouseDoorPrompt(home,true).find(ResidentDisplayName(neighbor))!=std::wstring::npos);
        world.AdvanceDoors(1.f);
        assert(cross(home,.6f) && world.m_GuestEntered);
        world.ToggleSleep();
        assert(!world.IsSleeping() && !world.m_GuestBed);
        world.StoreResources();
        assert(npc.pantry==3);
        npc.relationship=50;
        const int crop=world.m_Resources[ItemArt::Crop];
        world.StoreResources();
        assert(npc.pantry==2 && world.m_Resources[ItemArt::Crop]==crop+1);
        world.ToggleSleep();
        assert(!world.IsSleeping() && world.m_GuestBed);
        const float thresholdX=world.m_PlayerX,thresholdY=world.m_PlayerY,thresholdZ=world.m_PlayerElevation;
        BesideHomeBed(world,home);
        world.ToggleSleep();
        assert(world.IsSleeping());
        world.ToggleSleep();
        world.m_PlayerX=thresholdX;world.m_PlayerY=thresholdY;world.m_PlayerElevation=thresholdZ;
        assert(cross(home,-1.65f) && world.m_GuestHome==-1 && !world.m_GuestBed);

        assert(cross(home,.6f));
        npc.rest=Rest::Sleeping;
        world.CheckHomeTrespass();
        assert(!npc.warnedIntruder);
        npc.rest=Rest::Awake;
        world.CheckHomeTrespass();
        assert(npc.warnedIntruder && npc.relationship==50 && Text(world).find(L"무단 출입")!=std::wstring::npos);
        world.CheckHomeTrespass();
        assert(npc.relationship==50);
        assert(cross(home,-1.65f) && cross(home,.6f));
        world.CheckHomeTrespass();
        assert(npc.relationship==38);
        const auto save=SaveFixturePath();
        assert(world.SaveGame(save));
        {
            auto loaded=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(loaded && loaded->PlayerHome()==own && loaded->m_TrespassReported);
            assert(loaded->m_Residents[neighbor].warnedIntruder);
            loaded->CheckHomeTrespass();
            assert(loaded->m_Residents[neighbor].relationship==38);
        }
        WriteOlderSave(save,33);
        {
            auto migrated=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(migrated && migrated->PlayerHome()==own && migrated->m_HomePolicy==Policy::ByPermission);
        }

        placePlayer(house,-1.65f);
        world.Interact(true);
        assert(world.m_HomePolicy==Policy::Open);
        world.Interact(true);
        assert(world.m_HomePolicy==Policy::Restricted);
        world.Interact(true);
        assert(world.m_HomePolicy==Policy::ByPermission);
        // Set up a neighbor on a connected local route and let the normal simulation drive the visit.
        const auto start=world.WorkAccess(npc.home);
        auto route=world.VillagePath(start,world.WorkAccess(own),10);
        assert(!route.empty());
        const auto startTile=route[route.size()>5?route.size()-5:0];
        for(auto& resident:world.m_Residents) if(&resident!=&npc) resident.meals=0;
        npc.worldX=npc.goalX=float(startTile[0]);npc.worldY=npc.goalY=float(startTile[1]);
        npc.interior={};npc.usesBuildingSurface=false;npc.floor=0;npc.elevation=0.f;
        npc.meals=3;npc.hydration=100.f;npc.hunger=npc.fatigue=0.f;
        npc.relationship=30;
        npc.personalCrates=npc.pantry=0;
        world.m_Resources[ItemArt::Crop]=0;
        world.m_Resources[ItemArt::Wood]=3;
        world.Interact(true);
        world.Interact(true);
        world.FindHomeVisitor();
        assert(world.m_HomePolicy==Policy::Restricted && world.m_HomeVisitor.resident<0);
        world.Interact(true);
        for(int i=0;i<400 && world.m_HomeVisitor.stage!=Visit::Waiting;++i) world.Update(.1f);
        assert(world.m_HomeVisitor.resident==neighbor && world.m_HomeVisitor.stage==Visit::Waiting &&
            world.m_HomeVisitor.wantedItem==ItemArt::Wood);
        assert(npc.interior.model<0 && !world.IsInteriorDoorOpen(house.facility,house.index));
        assert(world.SaveGame(save));
        {
            auto porch=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(porch && porch->m_HomeVisitor.stage==Visit::Waiting && porch->m_HomeVisitor.wantedItem==ItemArt::Wood);
            const int before=porch->m_Resources[ItemArt::Ration];
            porch->UseSite();
            assert(porch->m_PendingBarter.item==ItemArt::Wood && porch->m_Resources[ItemArt::Ration]==before);
            porch->UseSite();
            assert(porch->m_Resources[ItemArt::Ration]==before+1 && porch->m_HomeVisitor.resident<0);
            assert(!porch->IsInteriorDoorOpen(house.facility,house.index));
        }
        {
            auto open=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(open && open->m_HomeVisitor.stage==Visit::Waiting);
            open->Interact(true);
            assert(open->m_HomePolicy==Policy::Open && open->m_HomeVisitor.stage==Visit::Invited);
        }
        WriteOlderSave(save,34);
        {
            auto older=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(older && older->m_HomeVisitor.stage==Visit::Waiting && older->m_HomeVisitor.wantedItem==ItemArt::Crop);
        }
        // Invite from the inside of the main entry with the door still closed.
        placePlayer(house,1.8f);
        world.Interact();
        assert(world.m_HomeVisitor.stage==Visit::Invited);
        for(int i=0;i<300 && world.m_HomeVisitor.stage!=Visit::Inside;++i) world.Update(.1f);
        assert(world.m_HomeVisitor.stage==Visit::Inside && world.HomeAddress(npc.interior)==own);
        const int meals=npc.meals;
        const int rations=world.m_Resources[ItemArt::Ration];
        const int wood=world.m_Resources[ItemArt::Wood];
        world.m_Resources[ItemArt::Wood]=0;
        world.m_Resources[ItemArt::Crop]=1;
        world.UseSite();
        assert(world.m_Resources[ItemArt::Crop]==1 && world.m_Resources[ItemArt::Ration]==rations);
        world.m_Resources[ItemArt::Wood]=wood;
        world.UseSite();
        assert(world.m_PendingBarter.item==ItemArt::Wood && world.m_Resources[ItemArt::Wood]==wood);
        world.UseSite();
        assert(npc.meals==meals-1 && world.m_Resources[ItemArt::Ration]==rations+1 &&
            world.m_Resources[ItemArt::Wood]==wood-1);
        assert(world.m_HomeVisitor.stage==Visit::Leaving);
        world.Interact(true); // Keep the visitor's departure valid across save and reload.
        assert(world.m_HomePolicy==Policy::Open && world.SaveGame(save));
        {
            auto loaded=PrototypeWorld::LoadGame(save,nullptr,1280,720);
            assert(loaded && loaded->m_HomePolicy==Policy::Open && loaded->m_HomeVisitor.stage==Visit::Leaving);
            for(int i=0;i<300 && loaded->m_HomeVisitor.resident>=0;++i) loaded->Update(.1f);
            assert(loaded->m_HomeVisitor.resident<0 && loaded->m_Residents[neighbor].interior.model<0);
        }
        DeleteFileW(save.c_str());
        std::cout<<"PASS: home assignment, invitation, private belongings, trespass, resident travel and barter, and save migration\n";
    }

    static void CheckResidentSupplies()
    {
        using Stage=PrototypeWorld::WorkshopStage;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        // Keep multi-unit sources stocked so there is a genuine surplus after the recipe.
        for(const int item:{ItemArt::Scrap,ItemArt::MachinePart}) {
            for(const int id:world->m_ResidentSupplySites[item]) {
                const auto source=world->GetWorkSite(id);
                const auto rule=world->ResourceFor(source.type);
                if(rule.amount<2) source.stock.resourceTaken=rule.stock;
            }
        }
        const int waterResident=0;
        assert(world->WaterOutletAt(world->m_Residents[waterResident].waterOutlet));
        int worker=-1;
        size_t shortestMaterials=(std::numeric_limits<size_t>::max)();
        for(const auto& shop:world->m_CityWorkshops) {
            if(shop.worker<0 || shop.worker==waterResident) continue;
            auto resident=world->m_Residents[shop.worker];
            const auto home=world->GetWorkSite(resident.home).access;
            resident.worldX=float(home[0]);
            resident.worldY=float(home[1]);
            size_t total=0;
            for(const int item:{ItemArt::Wood,ItemArt::Scrap,ItemArt::MachinePart}) {
                if(!world->FindResidentSupplyRoute(resident,item)) break;
                total+=resident.workRoute.size();
                if(item==ItemArt::MachinePart && total<shortestMaterials) {
                    worker=shop.worker;
                    shortestMaterials=total;
                }
            }
        }
        assert(worker>=0);
        int activeResident=waterResident;
        bool isolateFatigue=true;
        const auto tickUntil=[&](const char* expected,auto predicate) {
            for(int n=0;n<10000 && !predicate();++n) {
                for(int i=0;i<int(world->m_Residents.size());++i)
                    if(i!=activeResident || activeResident==worker) world->m_Residents[i].hydration=100.f;
                // Isolate procurement and production from the separate fatigue regression.
                if(isolateFatigue) world->m_Residents[activeResident].fatigue=0.f;
                world->Update(.25f);
            }
            if(!predicate()) {
                const auto& npc=world->m_Residents[activeResident];
                std::cerr<<expected<<": time "<<world->m_WorldSeconds<<" hydration "<<npc.hydration
                    <<" position "<<npc.worldX<<","<<npc.worldY<<" goal "<<npc.goalX<<","<<npc.goalY
                    <<" elevation "<<npc.elevation<<" surface "<<npc.usesBuildingSurface<<" rest "<<int(npc.rest)
                    <<" can walk "<<world->CanWalk(npc.goalX,npc.goalY)<<" home "<<npc.home<<" route "<<npc.workRoute.size()<<" destination "<<npc.workDestination
                    <<" supply "<<npc.supplySite
                    <<" position delta "<<(npc.worldX-npc.goalX)<<","<<(npc.worldY-npc.goalY)<<" water at home "<<npc.homeWater<<" carried "<<npc.drinkingWater<<"\n";
            }
            assert(predicate());
        };
        const auto playerBag=world->m_Resources;
        int visitedOutlet=-1;
        {
            auto& resident=world->m_Residents[waterResident];
            const auto position=world->GetWorkSite(resident.home).access;
            resident.worldX=resident.goalX=float(position[0]);
            resident.worldY=resident.goalY=float(position[1]);
            resident.rethinkAt=0;
            resident.hydration=34.f;
            resident.meals=12;
            resident.hunger=0;
            const int playerWater=world->m_WaterServings;
            assert(world->UpdateResidentWater(resident));
            const int waterSite=resident.supplySite;
            assert(waterSite>=0 && waterSite!=resident.home && resident.hydration==34.f);
            auto* outlet=world->WaterOutletAt(waterSite);
            assert(outlet && outlet->access!=position && outlet->stock.resourceTaken==0);
            visitedOutlet=waterSite;
            tickUntil("drank neighborhood water",[&]{return outlet->stock.resourceTaken>0;});
            const auto rule=world->WaterOutletRule(*outlet);
            assert(outlet->stock.resourceTaken==rule.amount && outlet->stock.resourceReadyAt>world->m_WorldSeconds);
            assert(resident.hydration>0.f);
            isolateFatigue=false;
            tickUntil("stored extra water",[&]{return resident.homeWater>0;});
            assert(resident.drinkingWater==0 && world->m_WaterServings==playerWater);
            const auto home=world->ResidentHomeEntrance(resident);
            assert((resident.interior.model==home.model && resident.interior.index==home.index &&
                resident.interior.facility==home.facility && resident.floor==0) ||
                std::hypot(resident.worldX-position[0],resident.worldY-position[1])<.01f);

            const int waterAtHome=resident.homeWater;
            const int withdrawn=outlet->stock.resourceTaken;
            resident.hydration=20.f;
            tickUntil("drank own water",[&]{return resident.hydration>35.f;});
            assert(resident.homeWater==waterAtHome-1 && outlet->stock.resourceTaken==withdrawn);
        }

        activeResident=worker;
        isolateFatigue=true;
        auto& resident=world->m_Residents[worker];
        auto& shop=world->m_CityWorkshops[resident.village];
        const auto workshopHome=world->GetWorkSite(resident.home).access;
        resident.worldX=resident.goalX=float(workshopHome[0]);
        resident.worldY=resident.goalY=float(workshopHome[1]);
        resident.interior={};
        resident.usesBuildingSurface=false;
        resident.elevation=0.f;
        resident.rethinkAt=0.f;
        resident.rest=PrototypeWorld::ResidentRest::Awake;
        resident.workRoute.clear();
        resident.meals=8;
        resident.hunger=0.f;
        resident.hydration=100.f;
        resident.belongings[ItemArt::Wood]=1;
        resident.crateWorkshop=shop.site;
        resident.crateOrderPending=true;
        assert(world->ObtainResidentMaterial(resident,ItemArt::Wood,PrototypeWorld::kCrateWood));
        const int woodSite=resident.supplySite;
        assert(woodSite>=0 && resident.belongings[ItemArt::Wood]==1);
        tickUntil("made crate",[&]{return !resident.crateOrderPending;});
        assert(resident.personalCrates==1 && world->GetWorkSite(woodSite).stock.resourceTaken>0);
        assert(world->ResidentSupplyAvailable(resident.home,ItemArt::Wood)==0);

        resident.hydration=100.f;
        resident.personalKnowledge=1;
        shop.stage=Stage::ShaftOrdered;
        tickUntil("shaft ready",[&]{return shop.stage==Stage::ShaftReady;});
        tickUntil("stored materials",[&]{return resident.homeSupplies[ItemArt::Scrap]>0 && resident.homeSupplies[ItemArt::MachinePart]>0;});
        assert(world->m_Resources==playerBag && resident.belongings[ItemArt::Scrap]==0 && resident.belongings[ItemArt::MachinePart]==0);
        const auto homeSupplies=resident.homeSupplies;
        const float hydration=resident.hydration;
        const auto outletStock=world->WaterOutletAt(visitedOutlet)->stock;
        wchar_t directory[MAX_PATH],name[MAX_PATH];
        assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"sup",0,name));
        assert(world->SaveGame(name));
        world=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(world && world->m_Residents[worker].homeSupplies==homeSupplies && world->m_Residents[worker].hydration==hydration);
        auto* reloadedOutlet=world->WaterOutletAt(visitedOutlet);
        assert(reloadedOutlet && reloadedOutlet->stock.resourceTaken==outletStock.resourceTaken &&
            reloadedOutlet->stock.resourceReadyAt==outletStock.resourceReadyAt);
        if(world->m_WorldSeconds>=outletStock.resourceReadyAt) {
            assert(world->ResidentSupplyAvailable(visitedOutlet,ItemArt::RawWater)==world->WaterOutletRule(*reloadedOutlet).amount);
            assert(reloadedOutlet->stock.resourceTaken==0);
        }
        world->m_Residents[worker].hydration=100.f;
        world->m_CityWorkshops[world->m_Residents[worker].village].stage=Stage::Powered;
        tickUntil("drill ready",[&]{return world->m_CityWorkshops[world->m_Residents[worker].village].stage==Stage::DrillReady;});
        assert(world->m_Residents[worker].homeSupplies[ItemArt::Scrap]==homeSupplies[ItemArt::Scrap]-1);
        assert(world->m_Residents[worker].homeSupplies[ItemArt::MachinePart]==homeSupplies[ItemArt::MachinePart]-1);

        WriteOlderSave(name,25);
        world=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        assert(world && world->m_Residents[worker].homeSupplies==homeSupplies);
        assert(world->WaterOutletAt(visitedOutlet)->stock.resourceTaken==0);
        WriteOlderSave(name,24);
        world=PrototypeWorld::LoadGame(name,nullptr,1280,720);
        DeleteFileW(name);
        assert(world && world->m_Residents[worker].hydration==100.f &&
            world->m_Residents[worker].homeSupplies[ItemArt::Scrap]==0);
        std::cout<<"PASS: neighborhood water, shared stock and refill, wood, parts, household reserves and v24/v25/v26 saves\n";
    }

    static void CheckResidentWorkInterruption()
    {
        using GuardState=PrototypeWorld::GuardState;
        using Stage=PrototypeWorld::WorkshopStage;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int worker=w->m_LocalWorker,workshop=w->m_LocalWorkshop;
        const auto entrance=w->GetWorkSite(workshop).access;
        auto placeWorker=[&] {
            auto& npc=w->m_Residents[worker];
            npc.worldX=npc.goalX=float(entrance[0]);
            npc.worldY=npc.goalY=float(entrance[1]);
            npc.interior={};
            npc.usesBuildingSurface=false;
            npc.rethinkAt=w->m_WorldSeconds;
            npc.rest=PrototypeWorld::ResidentRest::Awake;
            npc.hydration=100.f;
            npc.hunger=0.f;
            npc.fatigue=0.f;
        };
        auto keepGuardsIdle=[&] {
            for(auto& guard:w->m_Guards) {
                guard.locked=false;guard.flash=0.f;guard.struck.clear();
                guard.state=GuardState::Recovering;
                guard.timer=5.f;
                guard.target=PrototypeWorld::PlayerTarget;
            }
        };
        const auto originalGuard=w->m_Guards.front();
        auto threatenWorker=[&](float windup) {
            auto& guard=w->m_Guards.front();
            guard.home=entrance;
            guard.approach={{entrance[0]+1,entrance[1]}};
            guard.offset=0.f;
            guard.patrol=false;
            guard.target=worker;
            guard.state=GuardState::Windup;
            guard.timer=windup;
        };

        placeWorker();
        keepGuardsIdle();
        auto& before=w->m_Residents[worker];
        before.crateWorkshop=workshop;
        before.crateOrderPending=true;
        before.belongings[ItemArt::Wood]=PrototypeWorld::kCrateWood;
        before.workDestination=workshop;
        before.workRoute={entrance};
        threatenWorker(1.2f);
        w->Update(.25f);
        assert(before.threatWait>0.f && before.machineRecovery==0.f && before.crateOrderPending);
        assert(before.walking && before.running);
        assert(before.workRoute.empty() && before.belongings[ItemArt::Wood]==PrototypeWorld::kCrateWood &&
            before.personalCrates==0);
        assert(std::hypot(before.worldX-entrance[0],before.worldY-entrance[1])>.05f);
        assert(w->CanWalk(before.worldX,before.worldY));

        const float interrupted=before.threatWait;
        const int guard=before.retreatGuard;
        assert(guard>=0);
        // Save files regenerate guard anchors from the seed. Undo the fixture's
        // relocation and translate its locked impact point with the guard.
        auto& placed=w->m_Guards.front();
        const auto oldOrigin=placed.Position();
        placed.home=originalGuard.home;placed.approach=originalGuard.approach;
        placed.patrol=originalGuard.patrol;
        const auto origin=placed.Position();
        placed.markX+=origin[0]-oldOrigin[0];placed.markY+=origin[1]-oldOrigin[1];
        const auto path=SaveFixturePath();
        assert(w->SaveGame(path));
        w=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(w && w->m_Residents[worker].threatWait==interrupted &&
            w->m_Residents[worker].retreatGuard==guard && w->m_Residents[worker].crateOrderPending);
        auto& npc=w->m_Residents[worker];
        keepGuardsIdle();
        --npc.belongings[ItemArt::Wood];
        for(const int id:w->m_ResidentSupplySites[ItemArt::Wood]) {
            const auto source=w->GetWorkSite(id);
            source.stock.resourceTaken=w->ResourceFor(source.type).stock;
        }
        for(int i=0;i<7;++i) w->Update(.25f);
        assert(npc.threatWait==0.f && npc.personalCrates==0 && npc.crateOrderPending);
        assert(npc.belongings[ItemArt::Wood]==PrototypeWorld::kCrateWood-1);

        ++npc.belongings[ItemArt::Wood];
        npc.rethinkAt=w->m_WorldSeconds;
        const float away=std::hypot(npc.worldX-entrance[0],npc.worldY-entrance[1]);
        assert(away>.05f);
        for(int i=0;i<160 && npc.crateOrderPending;++i) {
            keepGuardsIdle();
            w->Update(.25f);
        }
        assert(npc.personalCrates==1 && !npc.crateOrderPending && npc.belongings[ItemArt::Wood]==0);
        assert(npc.jobSite==workshop && npc.interior.facility && npc.interior.index==workshop);
        for(int i=0;i<100 && npc.jobSite>=0;++i) {
            keepGuardsIdle();
            w->Update(.25f);
        }
        assert(npc.jobSite<0 && npc.interior.model<0);

        placeWorker();
        keepGuardsIdle();
        npc.personalKnowledge=1;
        npc.belongings[ItemArt::Scrap]=1;
        npc.belongings[ItemArt::MachinePart]=1;
        auto& shop=w->m_CityWorkshops[w->m_StartCity];
        assert(shop.worker==worker && shop.site==workshop);
        shop.stage=Stage::Powered;
        threatenWorker(.1f);
        w->Update(.25f);
        assert(npc.machineRecovery>0.f && npc.threatWait>0.f && shop.stage==Stage::Powered);
        assert(npc.belongings[ItemArt::Scrap]==1 && npc.belongings[ItemArt::MachinePart]==1);

        // This encounter now inflicts a persistent wound. Let the resident
        // use real first aid before checking the return to powered work.
        npc.belongings[ItemArt::MedicalSupplies]=1;
        shop.stage=Stage::ShaftReady;
        for(int i=0;i<44;++i) {
            keepGuardsIdle();
            w->Update(.25f);
        }
        assert(npc.woundAge==0.f && npc.machineRecovery==0.f && npc.threatWait==0.f && shop.stage==Stage::ShaftReady);
        assert(npc.belongings[ItemArt::Scrap]==1 && npc.belongings[ItemArt::MachinePart]==1);
        placeWorker();
        shop.stage=Stage::Powered;
        // The warning timer is over but the hostile unit is still at the entrance.
        for(int i=0;i<12;++i) {
            keepGuardsIdle();
            w->Update(.25f);
        }
        assert(npc.jobSite<0 && shop.stage==Stage::Powered && npc.belongings[ItemArt::Scrap]==1);
        auto& blocker=w->m_Guards.front();
        blocker.disabled=true; blocker.health=0.f;
        blocker.target=PrototypeWorld::NoTarget; blocker.state=GuardState::Idle;
        for(int i=0;i<160 && shop.stage==Stage::Powered;++i) w->Update(.25f);
        assert(npc.interior.facility && npc.interior.index==workshop);
        assert(shop.stage==Stage::DrillReady && npc.belongings[ItemArt::Scrap]==0 && npc.belongings[ItemArt::MachinePart]==0);
        keepGuardsIdle();
        w->Update(.25f);
        assert(shop.stage==Stage::DrillReady && npc.personalCrates==1);

        WriteOlderSave(path,29);
        auto legacy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(legacy && legacy->m_Residents[worker].threatWait==0.f && legacy->m_Residents[worker].crateOrderPending);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: resident retreats before impact, resumes after safe wait, rechecks materials and power, v29/v30 save"<<std::endl;
    }

    static void CheckNeighbors()
    {
        using W=PrototypeWorld;
        auto game=std::make_unique<W>(nullptr,1280,720,20260915u);
        auto& w=*game;
        const int i=0,j=1;
        auto& a=w.m_Residents[i];
        auto& b=w.m_Residents[j];
        assert(a.village==b.village && a.home>=0 && a.home!=b.home);
        for(int u=0;u<int(w.m_Residents.size());++u) {
            assert(w.m_Residents[u].relationship==0);
            for(int v=0;v<int(w.m_Residents.size());++v)
                if(u!=v) assert(w.ResidentAffinity(u,v)==0);
        }
        assert(w.m_PeerMemories.empty());
        assert(w.SocialSummary(i,true).find("[가까운 이웃]")==std::string::npos);
        const auto site=w.WorkAccess(a.home);
        for(auto& n:w.m_Residents) {
            n.worldX=n.goalX=float(site[0])+50.f;
            n.worldY=n.goalY=float(site[1]);
        }
        a.interior=b.interior={};
        a.floor=b.floor=0;
        a.worldX=b.worldX=a.goalX=b.goalX=float(site[0]);
        a.drinkingWater=2;b.drinkingWater=0;
        a.waterToCarry=b.waterToCarry=0;
        a.hydration=90.f;b.hydration=30.f;
        a.meals=0;b.meals=2;
        a.belongings.fill(0);b.belongings.fill(0);
        b.floor=1;
        assert(!w.TryLocalExchange(i));
        b.floor=0;
        assert(w.TryLocalExchange(i));
        assert(a.meals==1 && b.meals==1 && a.drinkingWater==1 && b.drinkingWater==1);
        assert(w.m_PeerMemories.at({i,j}).social.lastTrade==w.m_WorldSeconds);
        // No spare meal, no deal. A crop plus one cooked meal leaves a reserve.
        a.meals=0;a.drinkingWater=2;b.drinkingWater=0;
        b.hydration=90.f;b.homeWater=0;
        assert(!w.TryLocalExchange(i));
        b.belongings[ItemArt::Crop]=1;
        assert(w.TryLocalExchange(i));
        assert(a.belongings[ItemArt::Crop]==1 && b.belongings[ItemArt::Crop]==0 &&
               b.meals==1 && a.drinkingWater==1 && b.drinkingWater==1);
        const auto affinity=w.ResidentAffinity(i,j);
        w.MeetNeighbor(i,j);assert(w.ResidentAffinity(i,j)==affinity);
        assert(!W::HasPersonalBond(w.m_PeerMemories.at({i,j})));
        for(int day=0;day<4;++day) {
            w.m_WorldSeconds+=DayLighting::SecondsPerDay;
            w.MeetNeighbor(i,j);
        }
        assert(w.ResidentAffinity(i,j)==affinity && !W::HasPersonalBond(w.m_PeerMemories.at({i,j})));
        a.hunger=W::ResidentNpc::MealHunger;
        w.ShareAidMemory(i,j,ItemArt::Crop);
        assert(W::HasPersonalBond(w.m_PeerMemories.at({i,j})));
        assert(!W::HasPersonalBond(w.m_PeerMemories.at({j,i})));
        assert(w.SocialSummary(i,true).find(std::string("[가까운 이웃] ")+w.ResidentGivenName(j))!=std::string::npos);
        assert(w.SocialSummary(j,true).find("[가까운 이웃]")==std::string::npos);
        w.m_PlayerX=a.worldX+50.f;w.m_PlayerY=a.worldY;
        a.drinkingWater=0;a.hydration=2;a.homeWater=0;
        W::DroppedObject drop;
        drop.id=1;drop.item=ItemArt::Water;
        drop.location={a.worldX,a.worldY,a.elevation,a.floor,a.usesBuildingSurface,a.interior};
        w.m_Dropped.push_back(drop);
        assert(w.TryClaimDrop(i) && a.drinkingWater==1 && w.m_Dropped.empty() && !w.TryClaimDrop(i));
        b.health=0;
        w.FinishResidentDeath(j,W::Dehydration);
        assert(a.lostFriend==j && a.mournUntil>w.m_WorldSeconds);
        for(int k=0;k<int(w.m_Residents.size());++k)
            if(k!=i) assert(w.m_Residents[k].lostFriend<0);
        assert(w.SocialSummary(i,true).find("[가까운 이웃]")==std::string::npos);
        std::cout<<"PASS: independent residents, earned trust, inventory conservation and mourning"<<std::endl;
    }

    static void CheckWorkshopSuccession()
    {
        using W=PrototypeWorld;
        auto game=std::make_unique<W>(nullptr,1280,720,20260915u);
        auto& w=*game;
        // Choose one actual reachable neighbour as the only trained replacement.
        const int city=(w.m_StartCity+1)%10;
        auto& shop=w.m_CityWorkshops[city];
        const int worker=shop.worker,site=shop.site;
        assert(worker>=0 && site>=0);
        int trainee=-1;
        for(int i=0;i<int(w.m_Residents.size());++i) {
            auto& n=w.m_Residents[i];
            if(n.village!=city || i==worker) continue;
            n.personalKnowledge=0;
            if(trainee<0 && n.IsAutonomous() && n.home>=0 && n.jobSite<0 && !n.crateOrderPending &&
               !w.VillagePath(w.WorkAccess(n.home),w.WorkAccess(site),100).empty()) trainee=i;
        }
        assert(trainee>=0);
        w.m_Residents[trainee].personalKnowledge=1;
        w.m_Residents[worker].personalKnowledge=1;
        shop.stage=W::WorkshopStage::Powered;
        shop.oreOrder=W::OreOrder::Pending;
        auto& person=w.m_Residents[worker];
        person.hydration=0.f;
        person.health=.01f;
        w.UpdateResidentHealth(worker,DayLighting::SecondsPerDay);
        assert(person.deathCause==W::Dehydration && shop.worker==trainee && shop.oreOrder==W::OreOrder::None);
        w.FinishResidentDeath(worker,W::Dehydration);
        assert(w.m_Remains.size()==1 && w.m_PlayerLockers.at(site)[ItemArt::Ore]==W::kOreBatchSize &&
            w.m_PlayerLockers.at(site)[ItemArt::Cell]==1);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path,true));
        auto restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_CityWorkshops[city].worker==trainee &&
            restored->m_PlayerLockers==w.m_PlayerLockers && restored->m_Monitor.RecentChanges(city)==w.m_Monitor.RecentChanges(city));
        restored.reset();
        WriteOlderSave(path,54);
        restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_CityWorkshops[city].worker==trainee);
        restored.reset();
        WriteOlderSave(path,53);
        restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_CityWorkshops[city].worker==trainee &&
               restored->m_LastAging==restored->m_WorldSeconds);
        restored.reset();
        WriteOlderSave(path,52);
        restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->VitalLog().empty() && restored->m_CityWorkshops[city].worker==trainee);
        restored.reset();
        WriteOlderSave(path,51);
        restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_CityWorkshops[city].worker==trainee &&
            restored->m_PlayerLockers==w.m_PlayerLockers && restored->m_Monitor.RecentChanges(city).empty());
        DeleteFileW(path.c_str());
        std::cout<<"PASS: trained replacement, one ore refund, city history and v51 migration"<<std::endl;
    }

    static void CheckResidentMortality()
    {
        using W=PrototypeWorld;
        auto game=std::make_unique<W>(nullptr,1280,720,20260915u);
        auto& w=*game;
        const float day=DayLighting::SecondsPerDay;
        auto& a=w.m_Residents[0];
        a.worldX=w.m_PlayerX;a.worldY=w.m_PlayerY;a.elevation=w.m_PlayerElevation;
        a.interior=w.m_Interior;a.floor=w.m_PlayerFloor;a.usesBuildingSurface=w.m_PlayerUsesBuildingSurface;
        a.homeWater=2;
        a.hydration=0.f; a.drinkingWater=0;
        w.UpdateResidentHealth(0,day*.125f);
        assert(a.health==100.f);
        w.UpdateResidentHealth(0,day*2);
        assert(!a.IsAutonomous() && a.deathCause==W::Dehydration && w.m_Remains.size()==1);
        w.UpdateResidentHealth(0,day);
        assert(w.m_Remains.size()==1);
        w.ShowMemorial(true);
        assert(a.interred && w.m_Remains.size()==1);
        auto& b=w.m_Residents[1];
        b.hunger=W::ResidentNpc::MealHunger; b.meals=b.belongings[ItemArt::Crop]=0;
        w.UpdateResidentHealth(1,day*6);
        assert(b.deathCause==W::Starvation);
        auto& c=w.m_Residents[2];
        c.health=60; c.woundAge=1; c.belongings[ItemArt::MedicalSupplies]=1;
        w.UpdateResidentHealth(2,1);
        assert(c.woundAge==0 && c.health==68 && !c.belongings[ItemArt::MedicalSupplies]);
        c.woundAge=1;
        c.nextAidCheck=w.m_WorldSeconds+10;
        w.UpdateResidentHealth(2,day*3);
        assert(c.deathCause==W::Infection);
        const auto path=SaveFixturePath();
        auto& creditor=w.m_Residents[3];
        creditor.social.cropDebt=1;creditor.cropDue=w.m_WorldSeconds;
        creditor.missingItem=ItemArt::Water;creditor.theftWitnessed=creditor.noticedLoss=true;creditor.thefts=1;
        w.UpdateSocial(3);
        assert(creditor.debtOverdue);
        assert(w.SaveGame(path));
        auto loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->m_Residents[3].missingItem==ItemArt::Water && loaded->m_Residents[3].theftWitnessed &&
               loaded->m_Residents[3].social.cropDebt==1 && loaded->m_Residents[3].debtOverdue);
        assert(loaded && loaded->m_Residents[0].interred && loaded->m_Residents[0].deathCause==W::Dehydration &&
               loaded->m_Residents[1].deathCause==W::Starvation && loaded->m_Remains.size()==3);
        const int estate=loaded->m_Residents[0].home;
        assert(loaded->EstateAddress(estate) && loaded->TakeEstateStock(estate,false));
        int stock=loaded->m_Remains.front().lockers.at(estate)[ItemArt::Water];
        assert(stock==2 && loaded->TakeEstateStock(estate,true));
        assert(loaded->ResourceLoad()==1);
        WriteOlderSave(path,46);
        loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded && !loaded->m_Residents[0].IsAutonomous() && loaded->m_Remains.size()==3);
        std::cout<<"PASS: deprivation, infection, treatment, unique remains and restart"<<std::endl;
    }

    static void CheckResidentDefense()
    {
        using W=PrototypeWorld;
        W w(nullptr,1280,720,20260915u);
        int site=-1;
        for(int i=0;i<int(w.m_Facilities.size()+w.m_Buildings.size());++i) {
            w.m_Interior=w.HomeEntrance(i);
            if(w.m_Interior.model<0) continue;
            const auto& items=w.RoomSupplies();
            if(items.size()>2 && items[0].item==ItemArt::Pistol && items[2].item==ItemArt::Ammo) {site=i;break;}
        }
        assert(site>=0);
        auto& n=w.m_Residents.back();
        const int id=int(w.m_Residents.size())-1;
        const auto door=w.WorkAccess(site);
        n.worldX=n.goalX=float(door[0]);n.worldY=n.goalY=float(door[1]);
        n.interior={};n.workRoute.clear();n.rethinkAt=0;
        assert(w.SeekResidentGear(n) && n.weapons.hasGun && !n.weapons.ammo);
        w.m_WorldSeconds+=12.f;
        assert(w.SeekResidentGear(n) && n.weapons.reserve==6 && (w.TakenSupplies()&5)==5);
        w.m_Interior={};
        w.ResidentDefense(id,.1f);
        assert(n.weapons.reloading);
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        auto restored=W::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Residents[id].weapons.reloading && restored->m_Residents[id].weapons.reserve==6);
        DeleteFileW(path.c_str());
        auto& g=w.m_Guards.front();
        auto p=g.Position();
        n.worldX=p[0];n.worldY=p[1];
        for(int i=0;i<5;++i) {
            w.m_WorldSeconds+=2.f;w.ResidentDefense(id,2.f);
        }
        assert(g.disabled && n.weapons.ammo==1 && !n.weapons.reserve);
        n.health=0;w.FinishResidentDeath(id,W::GuardInjury);
        assert(w.m_Remains.back().weapons.ammo==1 && !n.weapons.hasGun);
        for(auto& other:w.m_Residents) other.health=0;
        g.disabled=false;g.health=100;g.state=W::GuardState::Idle;
        w.m_PlayerX=p[0];w.m_PlayerY=p[1];w.IndexGuardCandidates();
        w.UpdateSupplyGuard(g,.016f);
        assert(g.state==W::GuardState::Warning && g.timer==.5f && g.flash==0.f);
        for(int tick=0;tick<49;++tick) w.UpdateSupplyGuard(g,.01f);
        assert(g.state==W::GuardState::Warning && g.flash==0.f);
        w.UpdateSupplyGuard(g,.01f);
        assert(g.state==W::GuardState::Recovering && g.flash>0 && g.target==W::PlayerTarget);
        std::cout<<"PASS: shared gear, reload save, resident defense, remains and 0.5s detection delay"<<std::endl;
    }

    static void CheckRenewal()
    {
        using W=PrototypeWorld;
        W w(nullptr,1280,720,20260915u);
        const auto path=SaveFixturePath();
        // v58 stored the original patrol prefix. The checksum covers the payload.
        auto guards=w.m_Guards;
        assert(w.m_OriginalGuardCount==87);
        w.m_Guards.resize(w.m_OriginalGuardCount);
        assert(w.SaveGame(path));
        {
            std::fstream legacy(path,std::ios::binary|std::ios::in|std::ios::out);
            legacy.write("REASCEND-58 ",12);
            assert(legacy.good());
        }
        auto migrated=W::LoadGame(path,nullptr,1280,720);
        assert(migrated && migrated->m_Guards.size()==guards.size());
        w.m_Guards=std::move(guards);
        const int total=int(w.m_Residents.size());
        int id=total-1;
        while(id>=0 && (w.m_Residents[id].home<0 || w.m_Residents[id].village==w.m_StartCity)) --id;
        assert(id>=0 && w.m_Guards.size()>100);
        const int home=w.m_Residents[id].home;
        w.m_Residents[id].health=0;
        w.FinishResidentDeath(id,W::Starvation);
        assert(!w.FillVacancy(false));
        w.m_WorldSeconds+=DayLighting::SecondsPerDay;
        assert(w.FillVacancy(false) && !w.FillVacancy(false));
        assert(w.HomeResident(home)==total && w.m_Residents[total].IsAutonomous());
        w.InterruptGuard(0,200.f);
        assert(w.m_Guards[0].disabled);
        assert(w.SaveGame(path));
        auto loaded=W::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->HomeResident(home)==total);
        int sources=0;
        for(int site=0;site<int(w.m_Facilities.size()+w.m_Buildings.size()) && sources<5;++site) {
            w.m_Interior=w.HomeEntrance(site);
            if(w.m_Interior.model<0) continue;
            const auto& items=w.RoomSupplies();
            if(items.size()<3 || items[2].item!=ItemArt::Ammo) continue;
            w.m_PlayerX=items[2].x;w.m_PlayerY=items[2].y;w.m_PlayerElevation=items[2].feet.z;
            w.CollectSupply(2);
            w.CollectSupply(2);
            ++sources;
            assert(w.m_Weapons.reserve==6*sources && !w.m_Resources[ItemArt::Ammo]);
        }
        assert(sources==5);
        assert(w.SaveGame(path));
        auto pickups=W::LoadGame(path,nullptr,1280,720);
        assert(pickups && pickups->m_Weapons.reserve==30 && (pickups->TakenSupplies()&4u));
        DeleteFileW(path.c_str());
        auto& g=loaded->m_Guards[0];
        assert(g.disabled && g.respawnAt==w.m_Guards[0].respawnAt);
        loaded->UpdateSupplyGuard(g,2.f);
        assert(g.disabled);
        loaded->m_WorldSeconds=g.respawnAt;
        loaded->m_PlayerX=float(g.home[0]);loaded->m_PlayerY=float(g.home[1]);
        loaded->UpdateSupplyGuard(g,.1f);
        assert(g.disabled);
        loaded->m_PlayerX+=20.f;
        for(auto& npc:loaded->m_Residents) npc.worldX=loaded->m_PlayerX;
        loaded->UpdateSupplyGuard(g,.1f);
        assert(!g.disabled && !g.salvaged && g.health==100.f);
        loaded->m_Residents.back().health=0;
        loaded->FinishResidentDeath(total,W::Dehydration);
        for(auto& npc:loaded->m_Residents) npc.health=0.f;
        assert(loaded->FindSuccessor()<0 && loaded->FillVacancy(true) && loaded->FindSuccessor()==total+1);
        std::cout<<"PASS: "<<w.m_Guards.size()<<" guards, respawn, vacancy, migration and succession"<<std::endl;
    }

    static void CheckSuccession()
    {
        CheckNeighbors();
        CheckResidentMortality();
        CheckWorkshopSuccession();
        using State=PrototypeWorld::GuardState;
        using Stage=PrototypeWorld::WorkshopStage;
        auto w=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        const int workshop=w->m_LocalWorkshop,field=w->m_LocalField,city=w->m_StartCity;
        const int first=0,second=1;
        StandAtFacility(*w,field);
        w->m_BackpackGround={w->m_PlayerX,w->m_PlayerY,0.f,0,false,{}};
        w->m_BackpackState=PrototypeWorld::BackpackState::Grounded;
        StandAtFacility(*w,workshop);
        const float oldX=w->m_PlayerX,oldY=w->m_PlayerY;
        w->m_Resources[ItemArt::Crop]=3;
        w->m_HasGatheringTool=w->m_HasDrill=true;
        w->m_ToolUses=4;w->m_DrillUses=7;
        w->m_Resources[ItemArt::Flashlight]=2;w->m_FlashlightCharge=27.f;
        w->m_SpareLamps={88.f};
        w->m_PlayerLockers[workshop][ItemArt::Flashlight]=1;
        w->m_LockerLamps[workshop]={44.f};
        assert(!w->CanUseBackpack());
        w->StoreResources();
        assert(w->m_Resources[ItemArt::Flashlight]==2 && w->m_PlayerLockers[workshop][ItemArt::Flashlight]==1);
        w->m_Weapons.hasGun=true;
        w->m_Weapons.ammo=3;
        w->m_Weapons.reserve=7;
        w->m_PlayerDiscovery=w->m_PublicKnowledge=1;
        w->m_Knowledge[4]=2;
        w->m_KnowsMorse=true;
        w->m_Facilities[workshop].inspected=true;
        w->m_Facilities[workshop].studied=true;
        w->m_PlayerLockers[workshop][ItemArt::Scrap]=4;
        w->m_Facilities[workshop].crateCount=1;
        w->m_Facilities[workshop].storedCrops=4;
        w->m_CityWorkshops[city].stage=Stage::Powered;

        for(auto& npc:w->m_Residents) npc.machineRecovery=7.f;
        for(auto& guard:w->m_Guards) {
            guard.state=State::Recovering;
            guard.timer=5.f;
            guard.target=PrototypeWorld::NoTarget;
        }
        auto& successor=w->m_Residents[first];
        successor.machineRecovery=0.f;
        successor.health=61.f;
        successor.hydration=53.f;
        successor.fatigue=22.f;
        successor.belongings[ItemArt::Wood]=2;
        successor.drinkingWater=1;
        successor.homeWater=4;
        successor.personalKnowledge=0;
        successor.crateOrderPending=true;
        successor.crateWorkshop=workshop;
        w->m_Residents[second].personalKnowledge=1;
        const float x=successor.worldX,y=successor.worldY;
        const int home=successor.home;
        const float time=w->m_WorldSeconds;
        w->m_Health=.01f;
        w->m_Bleeding=true;
        w->Update(.25f);
        assert(w->m_ControlledResident==first && w->m_PlayerX==x && w->m_PlayerY==y && w->m_Health==61.f);
        assert(w->GetDialogueText().find(ResidentDisplayName(first))!=std::wstring::npos);
        assert(w->m_Thirst==53.f && w->m_Fatigue==22.f && w->m_WorldSeconds>time && w->IsPlayersHome(home));
        assert(!successor.IsAutonomous() && !successor.crateOrderPending &&
            !w->m_SceneGraph.FindActor(w->m_ResidentActors[first])->IsActive());
        assert(w->m_PlayerDiscovery==0 && w->m_PublicKnowledge==1 && !w->m_KnowsMorse &&
            !w->m_Knowledge[4] && w->m_Facilities[workshop].inspected && !w->m_Facilities[workshop].studied);
        assert(w->m_Facilities[workshop].crateCount==1 && !w->m_Facilities[workshop].storedCrops);
        assert(w->m_Resources[ItemArt::Wood]==2 && w->m_Resources[ItemArt::Water]==1 &&
            w->m_PlayerLockers.at(home)[ItemArt::Water]==4 && !w->m_PlayerLockers.count(workshop));
        assert(!w->m_Weapons.hasGun && !w->m_HasGatheringTool && !w->HasDrill());
        const auto& body=w->m_Remains.front();
        assert(body.lamps.size()==2 && body.lamps.back()==27.f && body.lockerLamps.at(workshop).front()==44.f);
        assert(w->m_SpareLamps.empty() && w->m_FlashlightCharge==0.f && w->m_LockerLamps.empty());
        assert(body.body.x==oldX && body.body.y==oldY && body.hadBackpack &&
            body.lockers.at(workshop)[ItemArt::Scrap]==4 && body.lockers.at(workshop)[ItemArt::Crop]==4 && body.knowledge[4]==2 &&
            body.items[ItemArt::Crop]==3 && body.bag.x==w->m_BackpackGround.x);

        w->FinishWorkshopDrill(w->m_CityWorkshops[city],false);
        assert(w->m_Remains.front().lockers.at(workshop)[ItemArt::EmptyCell]==1 &&
            !w->m_PlayerLockers.count(workshop));
        StandAtFacility(*w,workshop);
        w->m_PlayerFloor=1;
        assert(w->FindNearbyRemains().index<0);
        w->m_PlayerFloor=0;
        w->QuickCollect();
        assert(w->m_Weapons.hasGun && w->m_Weapons.ammo==3 && w->m_Weapons.reserve==7 &&
            w->m_HasGatheringTool && w->HasDrill() && !w->m_Resources[ItemArt::Crop]);
        StandAtFacility(*w,field);
        w->m_Resources[ItemArt::Wood]+=119-w->ResourceLoad();
        w->QuickCollect();
        assert(w->ResourceLoad()==120 && w->m_Resources[ItemArt::Crop]==1 && w->m_Remains.front().items[ItemArt::Crop]==2);
        w->QuickCollect();
        assert(w->m_Remains.front().items[ItemArt::Crop]==2);

        const auto path=SaveFixturePath();
        auto reload=[&] {
            assert(w->SaveGame(path));
            w=PrototypeWorld::LoadGame(path,nullptr,1280,720);
            assert(w);
        };
        reload();
        assert(w->m_ControlledResident==first && w->m_Remains.size()==1 && w->m_Remains.front().items[ItemArt::Crop]==2 &&
            w->m_Remains.front().lockers.at(workshop)[ItemArt::EmptyCell]==1 && w->m_Weapons.hasGun &&
            !w->m_SceneGraph.FindActor(w->m_ResidentActors[first])->IsActive());
        assert(w->m_ToolUses==4 && w->m_DrillUses==7);
        assert(w->GetInteractionPrompt().find(ResidentDisplayName(-1))!=std::wstring::npos);
        assert(w->m_Remains.front().lockerLamps.at(workshop).front()==44.f);
        w->m_Resources[ItemArt::Wood]-=3;
        w->QuickCollect();
        assert(w->m_Resources[ItemArt::Flashlight]==1 && w->m_FlashlightCharge==27.f);
        assert(w->m_Remains.front().lamps.size()==1 && w->m_Remains.front().lamps.back()==88.f);
        --w->m_Resources[ItemArt::Wood];w->QuickCollect();
        assert(w->m_Resources[ItemArt::Flashlight]==2 && w->m_SpareLamps.back()==88.f);
        assert(w->m_Remains.front().lamps.empty() && !w->m_Remains.front().items[ItemArt::Flashlight]);
        w->m_Residents[second].machineRecovery=0.f;
        w->m_Residents[second].threatWait=0.f;
        w->ApplyPlayerDamage(100.f);
        w->Update(.25f);
        assert(w->m_ControlledResident==second && w->m_PlayerDiscovery==1 &&
            w->m_Remains.size()==2 && w->m_Remains.back().weapons.hasGun && !w->m_Weapons.hasGun);
        reload();
        assert(w->m_ControlledResident==second && w->m_Remains.size()==2);
        for(auto& npc:w->m_Residents) if(npc.IsAutonomous()) npc.health=0.f;
        w->ApplyPlayerDamage(100.f);
        w->Update(.25f);
        assert(!w->m_WorldEnded && !w->IsIncapacitated() && w->m_Remains.size()==3);
        const int arrival=w->m_ControlledResident;
        assert(arrival==int(w->m_Residents.size())-1 && w->m_ArrivalSources.back()==first);
        assert(w->PlayerHome()==w->m_Residents[first].home);
        reload();
        assert(w->m_ControlledResident==arrival && w->m_Remains.size()==3);
        DeleteFileW(path.c_str());

        auto prior=std::make_unique<PrototypeWorld>(nullptr,1280,720,42u);
        prior->m_CityWorkshops[prior->m_StartCity].stage=Stage::DrillCollected;
        assert(prior->SaveGame(path));
        WriteOlderSave(path,32);
        auto legacy=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(legacy && legacy->HasDrill() && legacy->m_ControlledResident==-1 && legacy->m_Remains.empty());
        DeleteFileW(path.c_str());
        std::cout<<"PASS: resident succession, personal property and knowledge, repeated death and v32/v33 saves\n";
    }

    static void CheckPlayerSurvival()
    {
        using State=PrototypeWorld::GuardState;
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        auto& w=*world;
        w.OpenVitals();
        assert(w.VitalsOpen() && w.VitalLog().size()==1);
        w.DismissDialogue();
        for(int i=1;i<=26;++i) {w.m_WorldSeconds=i*DayLighting::SecondsPerHour;w.RecordVitals();}
        assert(w.VitalLog().size()==24 && w.VitalLog().front().hour==17);
        w.m_WorldSeconds=0.f;
        w.RecordVitals();
        w.m_Residents.front().addressKnown=true;
        const auto start=w.m_FieldPath.front();
        const auto movement=[&](float food,float water,float fatigue,float stamina) {
            w.m_PlayerX=float(start[0]);w.m_PlayerY=float(start[1]);
            w.m_PlayerVelocity={};
            w.m_Satiety=food;w.m_Thirst=water;w.m_Fatigue=fatigue;w.m_Stamina=stamina;
            w.SetMoveKey(1,true);w.SetRunKey(true);
            w.Update(.2f);
            w.SetMoveKey(1,false);w.SetRunKey(false);
            return w.m_PlayerVelocity.Speed();
        };
        assert(movement(70.f,70.f,10.f,100.f)>PlayerMotion::WalkSpeed+.2f);
        assert(movement(10.f,70.f,10.f,100.f)<=PlayerMotion::WalkSpeed+.001f);
        assert(movement(70.f,10.f,10.f,100.f)<=PlayerMotion::WalkSpeed+.001f);
        assert(movement(70.f,70.f,85.f,100.f)<=PlayerMotion::WalkSpeed+.001f);
        assert(movement(70.f,70.f,10.f,0.f)<=PlayerMotion::WalkSpeed+.001f && w.m_Stamina==0.f);
        w.m_PlayerVelocity={};
        w.m_Fatigue=85.f;w.m_Stamina=59.9f;
        w.Update(.25f);
        assert(w.m_Stamina==PrototypeWorld::kFatiguedStaminaCap);
        assert(w.PhysicalEffort(2.f)==2.f);
        w.m_Thirst=10.f;
        assert(w.PhysicalEffort(2.f)>2.f);
        w.m_Fatigue=10.f;
        assert(w.StaminaLimit()<90.f);
        w.SetDialogue(L"수집 완료");
        for(int tick=0;tick<16;++tick) w.Update(.25f);
        assert(w.GetDialogueText().empty() && !w.m_InspectionPanel);

        auto& guard=w.m_Guards.front();
        const auto guardPos=guard.Position();
        w.m_PlayerX=guardPos[0];w.m_PlayerY=guardPos[1];
        w.m_Health=100.f;
        guard.target=PrototypeWorld::PlayerTarget;
        guard.state=State::Windup;guard.timer=.2f;
        w.UpdateSupplyGuard(guard,.25f);
        assert(w.m_Health==76.f && w.m_Bleeding && w.m_WoundRestRemaining==PrototypeWorld::kWoundRestSeconds);

        const auto& shop=w.m_Facilities[w.m_LocalWorkshop];
        w.m_Interior={ModularBuildings::ForFacility(shop.type),shop.x,shop.y,0,-1,w.m_LocalWorkshop,true};
        w.m_PlayerX=float(shop.x);w.m_PlayerY=float(shop.y);
        w.m_PlayerUsesBuildingSurface=true;
        w.ToggleSleep();
        assert(!w.IsSleeping());
        w.Update(.25f);
        assert(w.m_Health<76.f && w.m_Bleeding);
        w.m_Resources[ItemArt::MedicalSupplies]=1;
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Residents.front().addressKnown && restored->VitalLog().size()==1 &&
            restored->VitalLog().back().values==w.VitalLog().back().values);
        assert(restored && restored->m_Bleeding && restored->m_Health==w.m_Health &&
            restored->m_WoundRestRemaining==w.m_WoundRestRemaining);

        const float bleedingHealth=restored->m_Health;
        restored->ShowResources();
        assert(restored->BagItems().front().item==ItemArt::MedicalSupplies);
        restored->UseBagSlot(0);
        assert(!restored->m_Bleeding && restored->m_Resources[ItemArt::MedicalSupplies]==0 &&
            restored->m_Health==bleedingHealth && restored->m_WoundRestRemaining>0.f);
        restored->Update(.25f);
        assert(restored->m_Health==bleedingHealth);
        restored->m_Fatigue=12.f;
        restored->DismissDialogue();
        restored->ToggleSleep();
        assert(!restored->IsSleeping()); // An ordinary workshop floor is not a bed.
        BesideHomeBed(*restored,restored->HomeEntrance(restored->PlayerHome()));
        restored->ToggleSleep();
        assert(restored->IsSleeping());
        restored->Update(.25f);
        assert(restored->m_Health>bleedingHealth && restored->m_Fatigue<12.f &&
            restored->m_WoundRestRemaining==PrototypeWorld::kWoundRestSeconds-.25f);
        assert(restored->SaveGame(path));
        auto sleeping=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(sleeping && sleeping->IsSleeping() && sleeping->m_WoundRestRemaining==restored->m_WoundRestRemaining);
        for(int i=0;i<200 && sleeping->IsSleeping();++i) sleeping->Update(.25f);
        assert(!sleeping->IsSleeping() && sleeping->m_Fatigue==0.f && sleeping->m_WoundRestRemaining==0.f);

        WriteOlderSave(path,28);
        auto earlier=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(earlier && !earlier->m_Bleeding && earlier->m_WoundRestRemaining==0.f);
        DeleteFileW(path.c_str());

        w.m_Health=.01f;
        w.m_Resources[ItemArt::Water]=1;
        for(auto& resident:w.m_Residents) resident.health=0.f;
        const float x=w.m_PlayerX,y=w.m_PlayerY,thirst=w.m_Thirst;
        w.SetMoveKey(1,true);w.SetRunKey(true);
        w.Update(.25f);
        assert(w.IsIncapacitated() && w.m_WorldEnded && w.m_PlayerX==x && w.m_PlayerY==y);
        assert(w.m_Remains.size()==1 && w.m_Remains.front().items[ItemArt::Water]==1 &&
            w.m_Remains.front().items[ItemArt::MedicalSupplies]==1 && w.ResourceLoad()==0 && w.m_Thirst==thirst);
        std::cout<<"PASS: survival limits, guard wounds, bleeding, first aid, sleep, terminal death and v28/v29 saves\n";
    }

    static void CheckSharedWaterOutlet()
    {
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        auto& w=*world;
        auto resident=std::find_if(w.m_Residents.begin(),w.m_Residents.end(),[&](const auto& npc) {
            const auto* outlet=w.WaterOutletAt(npc.waterOutlet);
            return outlet && w.CanWalk(float(outlet->access[0]),float(outlet->access[1])) &&
                std::hypot(float(outlet->access[0]-w.m_WaterPoint[0]),float(outlet->access[1]-w.m_WaterPoint[1]))>1.35f;
        });
        assert(resident!=w.m_Residents.end());
        const int address=resident->waterOutlet;
        auto& outlet=*w.WaterOutletAt(address);
        const auto rule=w.WaterOutletRule(outlet);
        w.m_PlayerX=float(outlet.access[0]);
        w.m_PlayerY=float(outlet.access[1]);
        const int tap=address-w.WaterOutletAddress(0);
        assert(w.ReachableOutlet()==tap && w.ReachableOutlet(tap)==tap);
        w.m_PlayerX+=WorldContent::MetresToTiles(1.51f);
        assert(w.ReachableOutlet(tap)<0 && !w.TryFillWaterFromOutlet(tap));
        w.m_PlayerX=float(outlet.access[0]);
        w.m_WorldSeconds=100.f;
        w.m_Thirst=46.f;
        w.m_Resources[ItemArt::Wood]=120;
        w.QuickCollect();
        assert(outlet.stock.resourceTaken==0 && outlet.stock.resourceReadyAt==0.f);
        assert(w.m_Resources[ItemArt::Water]==0 && w.m_Thirst==46.f);

        resident->worldX=w.m_PlayerX;
        resident->worldY=w.m_PlayerY;
        resident->rethinkAt=0.f;
        resident->supplyItem=ItemArt::RawWater;
        resident->supplySite=address;
        resident->hydration=20.f;
        assert(w.GatherResidentSupply(*resident,ItemArt::RawWater));
        assert(outlet.stock.resourceTaken==rule.amount && resident->hydration==52.f);
        const float readyAt=outlet.stock.resourceReadyAt;
        assert(readyAt==w.m_WorldSeconds+rule.renewal);

        w.m_Resources[ItemArt::Wood]=119;
        w.QuickCollect();
        assert(w.ResourceLoad()==120 && w.m_Resources[ItemArt::Water]==1 && w.m_Thirst==46.f);
        assert(outlet.stock.resourceTaken==rule.amount+1 && outlet.stock.resourceReadyAt==readyAt);
        w.QuickCollect();
        assert(outlet.stock.resourceTaken==rule.amount+1 && outlet.stock.resourceReadyAt==readyAt);

        w.m_Resources[ItemArt::Wood]=0;
        while(outlet.stock.resourceTaken<rule.stock) {
            const int taken=outlet.stock.resourceTaken;
            const int carried=w.m_Resources[ItemArt::Water];
            w.QuickCollect();
            const int draw=(std::min)(rule.amount,rule.stock-taken);
            assert(outlet.stock.resourceTaken==taken+draw && w.m_Resources[ItemArt::Water]==carried+draw);
        }
        const int sharedWater=w.m_Resources[ItemArt::Water];
        assert(w.ResidentSupplyAvailable(address,ItemArt::RawWater)==0);
        w.QuickCollect();
        assert(w.m_Resources[ItemArt::Water]==sharedWater && w.m_Thirst==46.f);
        assert(outlet.stock.resourceTaken==rule.stock && outlet.stock.resourceReadyAt==readyAt);

        w.ShowResources();
        assert(w.BagItems().front().item==ItemArt::Water);
        w.UseBagSlot(0);
        assert(w.m_Thirst==78.f && w.m_Resources[ItemArt::Water]==sharedWater-1);
        assert(outlet.stock.resourceTaken==rule.stock);

        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        world=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path.c_str());
        assert(world && world->m_Resources[ItemArt::Water]==sharedWater-1);
        auto* restored=world->WaterOutletAt(address);
        assert(restored && restored->stock.resourceTaken==rule.stock && restored->stock.resourceReadyAt==readyAt);
        world->m_WorldSeconds=readyAt;
        world->m_Resources[ItemArt::Wood]=120-world->ResourceLoad();
        world->QuickCollect();
        assert(restored->stock.resourceTaken==rule.stock && restored->stock.resourceReadyAt==readyAt);
        world->m_Resources[ItemArt::Wood]=0;
        world->QuickCollect();
        assert(restored->stock.resourceTaken==rule.amount && restored->stock.resourceReadyAt==readyAt+rule.renewal);
        assert(world->m_Resources[ItemArt::Water]==sharedWater-1+rule.amount && world->m_Thirst==78.f);
        std::cout<<"PASS: player and resident share outlet stock, partial fill, full bag, drinking, refill and save\n";
    }

    static void CheckRebuildDay(unsigned seed)
    {
        PrototypeWorld w(nullptr,1280,720,seed);
        w.StartAtHome();
        assert(w.StarterItemsVisible() && w.IsPlayersHome(w.HomeAddress(w.m_Interior)));
        assert(!w.RoomDecorations().empty());
        w.m_Thirst=95;w.m_Satiety=95;w.m_Fatigue=80;
        const float hour=DayLighting::WorldHour(w.m_WorldSeconds);
        w.m_WorldSeconds+=DayLighting::Wrap(23.f-hour)*DayLighting::SecondsPerHour;
        w.ToggleSleep();
        assert(w.IsSleeping() && w.m_WakeAt>w.m_WorldSeconds);
        const auto path=SaveFixturePath();
        const float wake=w.m_WakeAt;
        for(int i=0;i<5;++i) assert(!w.AdvanceFrame(.1f));
        assert(w.SaveGame(path,true));
        auto loaded=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(loaded && loaded->IsSleeping() && loaded->m_WakeAt==wake);
        bool woke=false;
        for(int i=0;i<110 && !woke;++i) woke=loaded->AdvanceFrame(.1f);
        const float dawn=DayLighting::CalendarAt(w.m_WorldSeconds+DayLighting::SecondsPerDay).sunrise;
        assert(woke && std::abs(loaded->m_WorldSeconds-wake)<.01f &&
               std::abs(DayLighting::WorldHour(loaded->m_WorldSeconds)-dawn)<.01f);
        assert(loaded->m_Thirst<95 && loaded->m_Satiety<95 && loaded->m_Fatigue==0);
        auto& world=*loaded;
        world.m_Bleeding=true;world.m_Health=72;world.m_InjurySite=2;
        assert(world.ApplyBandage(true) && !world.m_Bleeding && !world.ApplyBandage(false));
        assert(!world.m_Guards.empty());
        world.InterruptGuard(0,25.f);
        assert(world.m_Guards[0].health==75.f);
        world.InterruptGuard(0,75.f);
        auto& g=world.m_Guards[0];
        assert(g.disabled && !world.CanSalvage(0));
        const auto pos=g.Position();
        world.m_Interior={};world.m_PlayerUsesBuildingSurface=false;
        world.m_PlayerElevation=0.f;world.m_PlayerX=pos[0];world.m_PlayerY=pos[1];
        world.SyncSceneActors();
        for(int i=0;i<6;++i) world.UpdateSupplyGuard(g,.25f);
        assert(world.CanSalvage(0) && g.target==PrototypeWorld::NoTarget);
        const auto before=world.ResourceLoad();
        world.SalvageGuard(0);world.SalvageGuard(0);
        assert(world.ResourceLoad()==before+2 && !world.CanSalvage(0));
        world.m_Resources[ItemArt::Flashlight]=1;world.m_FlashlightCharge=54.75f;world.m_FlashlightOn=true;
        world.m_Resources[ItemArt::Workwear]=1;world.m_Outfit=ItemArt::Workwear;
        world.m_Resources[ItemArt::Boots]=1;world.TryHouseholdItem(ItemArt::Boots);
        assert(world.m_Boots && world.Outfit()==ItemArt::Workwear);
        world.m_HasGatheringTool=true;
        world.ShowResources();
        const auto pick=std::find_if(world.m_BagItems.begin(),world.m_BagItems.end(),[](const auto& row){return row.item==ItemArt::Pick;});
        assert(pick!=world.m_BagItems.end());
        const int row=int(pick-world.m_BagItems.begin());
        world.m_BagPage=row/4;
        world.HoldBagSlot(row%4);
        assert(world.m_HandTool==ItemArt::Pick);
        world.DismissDialogue();
        world.m_PlayerLockers[world.m_StarterHome][ItemArt::Potato]=3;
        world.m_Wetness=67.f;world.m_Chill=37.f;
        assert(world.SaveGame(path,true));
        // Invalid state must leave the last successful checkpoint intact.
        world.m_HandTool=ItemArt::Potato;
        assert(!world.SaveGame(path,true));
        world.m_HandTool=ItemArt::Pick;
        const float stress=world.m_Stress;
        world.m_Stress=101.f;
        assert(!world.SaveGame(path,true));
        world.m_Stress=stress;
        auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Guards[0].disabled && restored->m_Guards[0].salvaged &&
            restored->m_Wrapped && restored->m_InjurySite==2 && !restored->CanSalvage(0));
        assert(restored->m_Boots && restored->m_HandTool==ItemArt::Pick);
        assert(restored->m_Wetness==67.f && restored->m_Chill==37.f);
        restored->StartAtHome();
        restored->UpdateExposure(DayLighting::SecondsPerHour,0.f);
        assert(restored->m_Wetness<67.f && restored->m_Chill<37.f);
        assert(restored->LightOn() && restored->m_FlashlightCharge==54.75f &&
            restored->Outfit()==ItemArt::Workwear && restored->m_PlayerLockers[world.m_StarterHome][ItemArt::Potato]==3);
        WriteOlderSave(path,45);
        auto v45=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(v45 && !v45->m_Boots && v45->m_HandTool==-1 && v45->Outfit()==ItemArt::Workwear);
        v45.reset();
        assert(world.SaveGame(path,true));
        WriteOlderSave(path,42);
        auto previous=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(previous && !previous->LightOn() && previous->Outfit()==-1 && previous->m_Guards[0].salvaged);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: home spawn, night to seasonal sunrise, sleep resume, bandage, persistent wreck and single salvage "<<seed<<std::endl;
    }

    static void CheckGroundLootInventory()
    {
        PrototypeWorld w(nullptr,1280,720,20260915u);
        assert(!w.StarterItemsVisible() && !w.IsNearEquipmentCache() && w.FindNearbyItem()<0);
        w.StartAtHome();
        assert(w.StarterItemsVisible() && w.m_PlayerUsesBuildingSurface);
        const auto home=w.m_Interior;
        auto stand=[&](int i) {
            w.m_Interior=home;w.m_PlayerFloor=0;w.m_PlayerUsesBuildingSurface=true;
            w.m_PlayerX=w.m_Loot[i].worldX;
            w.m_PlayerY=w.m_Loot[i].worldY;
            w.m_PlayerElevation=w.m_StarterElevation;
            w.SyncSceneActors();
            w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,3);
        };
        stand(0);
        w.InteractAt(-1000.f,-1000.f);
        assert(!w.m_Loot[0].collected && w.ResourceLoad()==0);
        auto click=[&](int index){w.CollectGroundLoot(index);};
        w.m_Thirst=40.f;
        w.m_Satiety=30.f;
        w.m_Health=40.f;
        w.m_Stamina=20.f;
        const auto initialParts=w.m_Resources[ItemArt::MachinePart];
        click(2); // The cursor hits this kit, but the player is too far away.
        assert(!w.m_Loot[2].collected && w.ResourceLoad()==0);
        stand(1);click(1);
        assert(w.m_Loot[1].collected && !w.m_Loot[0].collected && w.m_Resources[ItemArt::Ration]==1);
        click(1);
        assert(w.m_Resources[ItemArt::Ration]==1 && !w.m_Loot[0].collected);
        stand(0);
        w.m_Resources[ItemArt::Wood]=119;
        click(0);
        assert(!w.m_Loot[0].collected && w.ResourceLoad()==120);
        w.m_Resources[ItemArt::Wood]=0;
        w.QuickCollect(); // Keyboard collection uses the same inventory path.
        assert(w.m_Loot[0].collected && w.m_Resources[ItemArt::Water]==1);
        assert(w.GetDialogueText().find(L"정수된 물  +1")!=std::wstring::npos);
        assert(w.GetDialogueText().find(L"보유 1개")!=std::wstring::npos);
        assert(w.PickupNotice() && w.GetDialogueText().find(L'\n')==std::wstring::npos);
        for(int i:{2,3,4}) {
            stand(i);
            click(i);
            assert(w.m_Loot[i].collected);
        }
        assert(w.ResourceLoad()==5);
        assert(w.m_Thirst==40.f && w.m_Satiety==30.f && w.m_Health==40.f && w.m_Stamina==20.f);
        assert(w.m_Knowledge[3]==0 && w.m_Resources[ItemArt::MachinePart]==initialParts);

        // Item counts and slots refresh without closing the bag.
        w.ShowResources();
        assert(w.BagItems().front().item==ItemArt::Water);
        w.UseBagSlot(0);
        assert(w.BagOpen() && w.m_Thirst==72.f && w.m_Resources[ItemArt::Water]==0);
        assert(w.BagResult().find(L"수분 +")!=std::wstring::npos && w.BagResult().find(L"남은 수량 0")!=std::wstring::npos);
        w.UseBagSlot(0);
        assert(w.BagOpen() && w.m_Satiety==54.f && w.m_Stamina==58.f);
        w.m_Health=100.f;
        w.UseBagSlot(0);
        assert(w.BagOpen() && w.m_Resources[ItemArt::Medkit]==1);
        w.m_Health=40.f;
        w.UseBagSlot(0);
        assert(w.m_Health==82.f && w.m_Resources[ItemArt::Medkit]==0);
        assert(!w.m_Wrapped && !w.m_Bleeding && !w.m_InjurySite && !w.m_WoundRestRemaining);
        w.UseBagSlot(0);
        assert(w.m_Resources[ItemArt::MachinePart]==initialParts+1);
        w.UseLootSupply(ItemArt::Chip);
        assert(w.BagOpen() && w.ResourceLoad()==2 && w.m_Resources[ItemArt::EmptyBottle]==1 && w.m_Knowledge[3]==1);
        ++w.m_Resources[ItemArt::Chip];
        w.UseLootSupply(ItemArt::Chip);
        assert(w.m_Resources[ItemArt::Chip]==1 && w.m_Knowledge[3]==1);
        --w.m_Resources[ItemArt::Chip];
        --w.m_Resources[ItemArt::MachinePart];
        w.DismissDialogue();

        std::set<int> starterKinds;
        for(auto& loot:w.m_Loot) assert(starterKinds.insert(loot.type).second);
        stand(5);
        click(5);
        assert(w.m_Resources[ItemArt::CleanCloth]==1);
        w.m_Resources[ItemArt::Water]=1;
        w.m_Interior={};w.m_PlayerUsesBuildingSurface=false;w.m_PlayerElevation=0;
        StandAtFacility(w,w.m_LocalWorkshop);
        w.StoreResources();
        assert(w.m_PlayerLockers[w.m_LocalWorkshop][ItemArt::Water]==1 && w.ResourceLoad()==0);
        w.DismissDialogue();
        stand(6);
        click(6);
        assert(w.m_Resources[ItemArt::Thread]==1);
        assert(w.PickupNotice());
        for(int tick=0;tick<7;++tick) w.Update(.25f);
        assert(w.GetDialogueText().empty() && !w.PickupNotice());
        w.SetDialogue(L"가\n나\n다\n라\n마");
        assert(w.DialoguePage()==1 && w.DialoguePageCount()==2 && !w.LastDialoguePage());
        assert(w.GetDialogueText()==L"가\n나\n다\n라");
        w.NextDialoguePage();
        assert(w.LastDialoguePage() && w.GetDialogueText()==L"마");
        w.NextDialoguePage();
        assert(w.GetDialogueText().empty());
        const auto path=SaveFixturePath();
        assert(w.SaveGame(path));
        auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->m_Resources[ItemArt::Thread]==1);
        assert(restored->m_Loot[5].collected && restored->m_Loot[6].collected);
        assert(restored->m_PlayerLockers[w.m_LocalWorkshop][ItemArt::Water]==1);
        restored->m_Interior={};restored->m_PlayerUsesBuildingSurface=false;restored->m_PlayerElevation=0;
        StandAtFacility(*restored,w.m_LocalWorkshop);
        restored->ShowResources();
        assert(restored->BagItems()[0].item==ItemArt::Water && restored->BagItems()[0].stored==1);
        restored->UseBagSlot(0);
        assert(restored->m_Resources[ItemArt::Water]==1 && restored->m_PlayerLockers[w.m_LocalWorkshop][ItemArt::Water]==0);

        WriteOlderSave(path,27);
        restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->ResourceLoad()==0 && restored->m_Loot[6].collected);
        assert(restored->m_PlayerLockers[w.m_LocalWorkshop][ItemArt::Water]==0);
        DeleteFileW(path.c_str());
        std::cout<<"PASS: home-only starter supplies, bag-only consumption, full bag, personal lockers and v27/v28 saves\n";
    }

    static void CheckItemControls()
    {
        PrototypeWorld w(nullptr,1280,720,20260915u);
        w.m_PlayerX=float(w.m_WaterPoint[0]);w.m_PlayerY=float(w.m_WaterPoint[1]);
        w.m_Thirst=50.f;
        const int servings=w.m_WaterServings;
        w.Interact();
        assert(w.m_WaterInspected && w.m_Thirst==82.f && w.m_WaterServings==servings-1);
        w.m_Thirst=50.f;
        w.QuickCollect();
        assert(w.m_Thirst==82.f && w.m_WaterServings==servings-2);
        auto cropSite=std::find_if(w.m_Facilities.begin(),w.m_Facilities.end(),[](const auto& site) {
            return site.type==TypeId(FacilityType::CropProduction);
        });
        assert(cropSite!=w.m_Facilities.end());
        StandAtFacility(w,int(cropSite-w.m_Facilities.begin()));
        w.m_WorldSeconds+=2;
        w.QuickCollect();
        assert(cropSite->inspected && w.m_Resources[ItemArt::Crop]==2);
        const int taken=cropSite->stock.resourceTaken;
        w.QuickCollect();
        assert(cropSite->stock.resourceTaken==taken);
        w.m_Satiety=40;
        w.ShowResources();
        assert(w.BagOpen() && w.BagItems()[0].item==ItemArt::Crop);
        w.UseBagSlot(0);
        assert(w.m_Resources[ItemArt::Crop]==1 && w.m_Satiety>40 && w.FeedbackItem()==ItemArt::Crop);
        w.m_Resources.fill(0);
        w.m_Resources[ItemArt::Herb]=1;
        w.m_Health=100;w.ShowResources();w.UseBagSlot(0);
        assert(w.m_Resources[ItemArt::Herb]==1);
        w.m_Health=60;w.ShowResources();w.UseBagSlot(0);
        assert(w.m_Resources[ItemArt::Herb]==0 && w.m_Health==70);
        StandAtFacility(w,w.m_LocalWorkshop);
        for(int i: {ItemArt::Wood,ItemArt::Stone,ItemArt::Scrap,ItemArt::Crop,ItemArt::Ore,ItemArt::Fish})
            w.m_Resources[i]=1;
        w.ShowResources();w.NextDialoguePage();
        assert(w.BagPage()==1 && w.BagItems()[5].item==ItemArt::Fish);
        w.UseBagSlot(1);
        assert(w.m_Resources[ItemArt::Fish]==0);
        w.ShowResources();
        w.UseBagSlot(3);
        assert(w.m_Resources[ItemArt::Ore]==0 && w.m_PlayerLockers[w.CurrentWorkSite()][ItemArt::Ore]==1);
        assert(w.m_Resources[ItemArt::Crop]==1);
        w.UseBagSlot(3);
        assert(w.m_Resources[ItemArt::Ore]==1 && w.m_PlayerLockers[w.CurrentWorkSite()][ItemArt::Ore]==0);
        w.DismissDialogue();assert(!w.BagOpen());
        std::cout<<"PASS: one-key collecting and drinking, harvest cooldown, bag selection, eating, healing, pages, personal storage\n";
    }

    static void CheckBackpackControls()
    {
        PrototypeWorld w(nullptr,1280,720,20260915u);
        w.m_Resources[ItemArt::Crop]=2;
        w.ToggleBackpack();
        assert(w.BackpackEquipped() && !w.BackpackOnGround());
        const float startX=w.m_PlayerX,startY=w.m_PlayerY;
        w.ShowResources();
        w.ToggleBackpack();
        assert(w.BackpackBusy() && !w.BagOpen() && !w.BackpackOnGround());
        assert(w.GetInteractionPrompt().empty());
        w.SetMoveKey(1,true);
        w.Update(.06f);
        assert(w.m_BackpackSettle>0.f && w.m_BackpackAction==0.f && w.m_PlayerMotion==PlayerMotion::Idle);
        w.Update(.14f);
        w.SetMoveKey(1,false);
        assert(w.m_BackpackAction>0.f && w.m_BackpackAction<.8f && w.m_PlayerX==startX && w.m_PlayerY==startY);
        const std::wstring path=SaveFixturePath();
        w.m_Residents.front().hydration=72.f;
        w.m_Residents.front().homeWater=2;
        assert(w.SaveGame(path));
        for(int i=0;i<7;++i) w.Update(.25f);
        assert(w.BackpackOnGround() && w.BackpackWithinReach() && !w.BackpackBusy() && w.ResourceLoad()==2);
        auto restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && !restored->BackpackEquipped() && restored->BackpackOnGround() && restored->ResourceLoad()==2);
        assert(restored->m_Residents.front().hydration==72.f && restored->m_Residents.front().homeWater==2);
        assert(std::abs(restored->m_BackpackGround.x-w.m_BackpackGround.x)<.001f &&
            std::abs(restored->m_BackpackGround.y-w.m_BackpackGround.y)<.001f);
        WriteOlderSave(path,23);
        auto oldBackpack=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(oldBackpack && oldBackpack->BackpackOnGround() && oldBackpack->m_Residents.front().homeWater==0);
        assert(std::abs(oldBackpack->m_BackpackGround.x-w.m_BackpackGround.x)<.001f &&
            std::abs(oldBackpack->m_BackpackGround.y-w.m_BackpackGround.y)<.001f);
        assert(restored->SaveGame(path));
        oldBackpack.reset();
        WriteOlderSave(path,26);
        auto oldResidents=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(oldResidents && oldResidents->BackpackEquipped() && oldResidents->m_Residents.front().homeWater==2);
        oldResidents.reset();
        restored->m_PlayerX+=2.f;
        assert(!restored->TryPickUpBackpack() && restored->BackpackOnGround());
        restored->m_PlayerX=startX+.05f;
        restored->m_PlayerY=startY;
        restored->QuickCollect();
        assert(restored->BackpackBusy() && restored->BackpackOnGround());
        restored->Update(.1f);
        assert(restored->m_BackpackState==PrototypeWorld::BackpackState::Approaching && restored->m_PlayerMoving);
        assert(restored->m_BackpackApproachSpeed<PlayerMotion::WalkSpeed);
        for(int i=0;i<12 && restored->m_BackpackState==PrototypeWorld::BackpackState::Approaching;++i) restored->Update(.025f);
        assert(restored->m_BackpackSettle>0.f && restored->BackpackOnGround());
        for(int i=0;i<3;++i) restored->Update(.2f);
        assert(restored->m_BackpackState==PrototypeWorld::BackpackState::PickingUp &&
            !restored->BackpackOnGround() && std::hypot(restored->m_PlayerX-startX,restored->m_PlayerY-startY)<.001f);
        assert(restored->SaveGame(path));
        for(int i=0;i<8;++i) restored->Update(.25f);
        assert(restored->BackpackEquipped() && !restored->BackpackOnGround() && restored->ResourceLoad()==2);
        restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->BackpackEquipped() && !restored->BackpackOnGround());

        WriteOlderSave(path,22,false);
        restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        assert(restored && restored->BackpackOnGround() && restored->ResourceLoad()==2);
        assert(restored->SaveGame(path));
        WriteOlderSave(path,21);
        restored=PrototypeWorld::LoadGame(path,nullptr,1280,720);
        DeleteFileW(path.c_str());
        assert(restored && restored->BackpackEquipped() && !restored->BackpackOnGround() && restored->ResourceLoad()==2);
        std::cout<<"PASS: backpack placement, reach, pickup, movement during action, saved target and legacy migration\n";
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
        for(bool running:{false,true}) {
            const float speed=running?PlayerMotion::RunSpeed:PlayerMotion::WalkSpeed;
            const float seconds=running?PlayerMotion::RunCycleSeconds:PlayerMotion::WalkCycleSeconds;
            const float stride=running?PlayerMotion::RunCycleDistance:PlayerMotion::WalkCycleDistance;
            w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);
            w.m_PlayerVelocity={speed*.70710678f,-speed*.70710678f};
            w.m_PlayerPoseSpeed=speed;
            w.m_PlayerGaitPhase=.2f;
            w.m_PlayerMotion=running?PlayerMotion::Run:PlayerMotion::Walk;
            w.SetMoveKey(1,true);w.SetRunKey(running);
            for(int i=0;i<8;++i) w.Update(seconds/8);
            assert(std::abs(std::hypot(w.m_PlayerX-clearX,w.m_PlayerY-clearY)-stride)<.0002f);
            assert(std::abs(std::remainder(w.m_PlayerGaitPhase-.2f,1.f))<.001f);
            w.SetMoveKey(1,false);
        }
        for(int d=0;d<8;++d) for(int run=0;run<2;++run) {
            w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);
            w.m_PlayerMotion=PlayerMotion::Idle;w.m_PlayerGaitPhase=0;
            w.m_PlayerVelocity={};w.m_PlayerPoseSpeed=0.f;
            for(int k=0;k<4;++k) w.SetMoveKey(k,false);
            int sx=directions[d][0],sy=directions[d][1];
            if(sx) w.SetMoveKey(sx<0?0:1,true);
            if(sy) w.SetMoveKey(sy>0?2:3,true);
            const float limit=run?PlayerMotion::RunSpeed:PlayerMotion::WalkSpeed;
            w.SetRunKey(run!=0);w.Update(.02f);
            const float firstSpeed=w.m_PlayerVelocity.Speed();
            assert(firstSpeed>0.f && firstSpeed<limit*.4f);
            w.Update(.18f);
            float distance=std::hypot(w.m_PlayerX-clearX,w.m_PlayerY-clearY);
            const float expectedDistance=limit*(.2f-PlayerMotion::AccelerationResponse*
                (1.f-std::exp(-.2f/PlayerMotion::AccelerationResponse)));
            assert(std::fabs(distance-expectedDistance)<.0002f);
            assert(w.m_PlayerFacing==d);
            assert(w.m_PlayerMotion==(run?PlayerMotion::Run:PlayerMotion::Walk));
            assert(w.m_PlayerGaitPhase>=distance/PlayerMotion::RunCycleDistance-.001f &&
                w.m_PlayerGaitPhase<=distance/PlayerMotion::WalkCycleDistance+.001f);
            const float releaseX=w.m_PlayerX,releaseY=w.m_PlayerY;
            const float releaseSpeed=w.m_PlayerVelocity.Speed();
            for(int k=0;k<4;++k) w.SetMoveKey(k,false);
            w.Update(.025f);
            assert(w.m_PlayerMoving && w.m_PlayerVelocity.Speed()<releaseSpeed);
            for(int i=0;i<20;++i) w.Update(.025f);
            const float stoppingDistance=std::hypot(w.m_PlayerX-releaseX,w.m_PlayerY-releaseY);
            assert(stoppingDistance>0.f && stoppingDistance<limit*PlayerMotion::BrakingResponse+.0002f);
            assert(w.m_PlayerMotion==PlayerMotion::Idle && w.m_PlayerFacing==d && w.m_PlayerPoseSpeed==0.f);
        }
        w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);
        w.m_PlayerYaw=PlayerMotion::FacingAngle(0);
        w.SetMoveKey(1,true);w.SetRunKey(false);w.Update(.016f);
        const float targetYaw=PlayerMotion::FacingAngle(w.m_PlayerFacing);
        const float turned=std::abs(PlayerMotion::ShortestTurn(PlayerMotion::FacingAngle(0),w.m_PlayerYaw));
        assert(turned>0.f && turned<std::abs(PlayerMotion::ShortestTurn(PlayerMotion::FacingAngle(0),targetYaw)));
        for(int i=0;i<16;++i) w.Update(.025f);
        assert(std::abs(PlayerMotion::ShortestTurn(w.m_PlayerYaw,targetYaw))<.02f);
        const float wrapped=PlayerMotion::TurnToward(3.13f,-3.13f,.016f);
        assert(PlayerMotion::ShortestTurn(3.13f,wrapped)>0.f);
        w.SetRunKey(true);w.Update(.1f);
        assert(w.m_PlayerMotion==PlayerMotion::Run);
        const auto runBlend=PlayerMotion::PoseAtSpeed(w.m_PlayerPoseSpeed);
        const float runPhase=w.m_PlayerGaitPhase;
        assert(runBlend.from==PlayerMotion::Walk && runBlend.to==PlayerMotion::Run && runBlend.weight>0.f && runBlend.weight<1.f);
        w.SetRunKey(false);w.Update(.01f);
        const auto brakeBlend=PlayerMotion::PoseAtSpeed(w.m_PlayerPoseSpeed);
        assert(brakeBlend.from==PlayerMotion::Walk && brakeBlend.weight<runBlend.weight && brakeBlend.weight>0.f);
        assert(PlayerMotion::WrappedPhase(w.m_PlayerGaitPhase-runPhase)<.06f);
        const float forwardX=w.m_PlayerVelocity.x,forwardY=w.m_PlayerVelocity.y;
        w.SetMoveKey(1,false);
        w.SetMoveKey(0,true);w.Update(.015f);
        assert(w.m_PlayerVelocity.x*forwardX+w.m_PlayerVelocity.y*forwardY>0.f);
        for(int i=0;i<8;++i) w.Update(.025f);
        assert(w.m_PlayerVelocity.x*forwardX+w.m_PlayerVelocity.y*forwardY<0.f);
        w.SetMoveKey(0,false);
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
        std::cout<<"PASS: eight directions, acceleration, braking, reversal, continuous gait, wall stop and idle facing\n";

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
            assert((types.count(type)!=0)==WorldContent::SiteAvailable(type,w.m_Layout));
        assert(types.size()==35);
        assert(!w.m_Buildings.empty());
        for(std::size_t i=0;i<w.m_Buildings.size();++i) {
            const auto& parcel=w.m_Buildings[i];
            assert(types.count(parcel.appearance));
            assert(ModularBuildings::SourceModel(parcel.model)==ModularBuildings::ForFacility(parcel.appearance));
            assert(addresses.insert(w.BuildingAddress(parcel)).second);
            const int step=WorldContent::OrdinaryAccessStep(parcel.model);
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
            auto gather=[&]() { r.m_WorldSeconds+=2.f; r.m_Stamina=100; GatherFromSite(r); Text(r); };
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
            at(TypeId(FacilityType::FabricationRepairWorkshop)); r.StoreResources(); assert(r.ResourceLoad()==0 && r.m_PlayerLockers[r.CurrentWorkSite()][3]==2);
            r.StoreResources(); assert(r.m_Resources[3]==2 && r.m_PlayerLockers[r.CurrentWorkSite()][3]==0);
            at(TypeId(FacilityType::FabricationRepairWorkshop));
            for(int i=0;i<20;++i) gather();
            assert(r.m_Facilities[wood].stock.resourceTaken==24);
            int before=r.ResourceLoad(); r.m_WorldSeconds+=10000; gather(); assert(r.ResourceLoad()==before);
            int crop=at(TypeId(FacilityType::CropProduction)); r.InspectFacility();
            for(int i=0;i<6;++i) gather();
            assert(r.m_Facilities[crop].stock.resourceTaken==12);
            before=r.ResourceLoad(); gather(); assert(r.ResourceLoad()==before);
            r.m_WorldSeconds=r.m_Facilities[crop].stock.resourceReadyAt; gather();
            assert(r.ResourceLoad()==before+2 && r.m_Facilities[crop].stock.resourceTaken==2);
            r.m_Resources.fill(0); r.m_Resources[0]=120;
            before=r.m_Facilities[crop].stock.resourceTaken; gather();
            assert(r.ResourceLoad()==120 && r.m_Facilities[crop].stock.resourceTaken==before);
            at(TypeId(FacilityType::IntegratedWaterFacility)); r.InspectFacility(); r.m_Resources.fill(0);
            const float thirst=r.m_Thirst; gather(); assert(r.m_Resources[4]==2 && r.m_Thirst==thirst);
            r.m_Stamina=0; r.m_WorldSeconds+=2; r.GatherResource(); assert(r.m_Resources[4]==2);
            r.ServiceWaterPump(); assert(r.m_Resources[4]==1 && r.m_Thirst>thirst);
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
        // Approaching another building earlier may already have added a journal entry.
        const auto observed=std::count_if(w.m_Facilities.begin(),w.m_Facilities.end(),[](const auto& f) {
            return f.exteriorObserved || f.signRead || f.inspected || f.reported;
        });
        bool foundSign=false;
        for(int entry=0;entry<observed && !foundSign;++entry) {
            w.ShowJournal();
            foundSign=Text(w).find(L"통신·데이터 시설 (간판 추정)")!=std::wstring::npos;
        }
        assert(foundSign);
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
            const int step=WorldContent::OrdinaryAccessStep(parcel.model);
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
        VisitResident(w,0);
        w.Interact(true);
        const int conversation=w.m_NpcConversationCount;
        const int regard=w.m_Residents[0].relationship;
        assert(conversation>0);
        for(int i=0;i<64;++i) w.Interact(true);
        assert(w.m_NpcConversationCount==conversation && w.m_Residents[0].relationship==regard);
        // Test report variety separately from real-time repeated interaction.
        assert(w.CurrentRequest(0)<0);
        for(int i=0;i<64;++i) { w.PrintGeneratedNpcDialogue(0); npc.insert(Text(w)); }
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
        // An out-of-range hint is shorter than a full inspection report.
        assert(!w.IsInspectionPanel() && w.m_DialogueRemaining==3.f);
        w.Update(2.75f);
        assert(!w.GetDialogueText().empty());
        w.Update(.25f);
        assert(w.GetDialogueText().empty());
        w.Update(13.f);
        assert(w.GetDialogueText().empty());
        bool checkedBuilding=false;
        for(const auto& parcel:w.m_Buildings) {
            const int step=WorldContent::OrdinaryAccessStep(parcel.model);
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
        assert(w.m_Residents[0].relationship==previousRelation);
        w.m_Resources[5]=1;
        const int beforeGift=w.m_Residents[0].belongings[5];
        w.HelpResident();
        assert(w.m_Resources[5]==0 && w.m_Residents[0].belongings[5]==beforeGift+1);
        StandAtFacility(w,w.m_LocalWorkshop);
        w.InspectFacility();
        w.StudyFacility();
        w.PioneerKnowledge();assert(w.m_PlayerDiscovery==1 && w.m_PublicKnowledge==0);
        w.m_PlayerX=w.m_Residents[0].worldX;w.m_PlayerY=w.m_Residents[0].worldY;
        w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,1);
        w.ShareKnowledge();assert(w.m_PublicKnowledge==1);
        assert(w.m_Residents[0].personalKnowledge==1);
        for(size_t i=1;i<w.m_Residents.size();++i) assert(!w.m_Residents[i].personalKnowledge);
        assert(!w.m_Residents[0].knownNews.empty());
        w.m_Residents[0].knownNews.back()="quoted \"news\"\nline\\path";
        w.m_Residents[0].relationship=-50;
        auto& hiddenFacility=w.m_Facilities.back();
        hiddenFacility.exteriorObserved=false;hiddenFacility.signRead=false;hiddenFacility.inspected=false;
        const auto monitor=w.GetMonitoringJson();
        std::set<std::string> displayNames;
        for(int i=0;i<int(w.m_Residents.size());++i) {
            const std::string name=PrototypeWorld::ResidentGivenName(i);
            assert(displayNames.insert(name).second);
            if(w.m_Residents[i].IsAutonomous()) {
                const std::string identity="\"id\":\"npc-"+std::to_string(i)+"\",\"name\":\""+name+"\"";
                assert(monitor.find(identity)!=std::string::npos);
            }
        }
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
        assert(w.GetMonitoringJson().find("\"monsters\":"+std::to_string(w.m_Guards.size()))!=std::string::npos);
        for(int i=0;i<105;++i) w.RecordMonitorEvent(0,"test","bounded history");
        const auto jsonHistory=w.GetMonitoringJson();
        const std::string eventType="\"type\":\"test\",\"message\":\"bounded history\"";
        size_t history=0, recent=0;
        const std::string eventStart="{\"id\":\"event-";
        for(auto pos=jsonHistory.find(eventStart);pos!=std::string::npos;pos=jsonHistory.find(eventStart,pos+eventStart.size())) {
            const auto end=jsonHistory.find('}',pos);
            assert(end!=std::string::npos);
            const auto record=jsonHistory.substr(pos,end-pos);
            if(record.find("\"cityId\":\"city-0\"")==std::string::npos) continue;
            ++history;
            if(record.find(eventType)!=std::string::npos) ++recent;
        }
        assert(history==100 && recent==100);
        w.ShowVillage();assert(Text(w).find(L"동력 지식 1")!=std::wstring::npos);
        CheckBuildingEntry(w);
        CheckPlacedDoorways(w);
        std::cout<<"PASS: timed subtitle dismissal, Escape dismissal, no expired caption revival; "
                 <<"PASS: unique large-world addresses, 35-type catalog, knowledge gates, no repeat study rewards, Morse/language separation, "
                 <<npc.size()<<" NPC / "<<radio.size()<<" radio / "<<morse.size()<<" Morse messages, subtitle pagination\n";
    }
};
int main(int argc,char** argv) {
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    if(argc==2 && std::strcmp(argv[1],"--interior-links")==0) {
        WorldExplorationTests::CheckInteriorLinks();return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--flow")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckTrafficFlow(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--relocation")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckLaneRelocation(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--transit")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckTransit(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--lounge")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckResidentLounge(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--containers")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckContainers(std::stoul(argv[i]));
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--storage-day")==0) {
        WorldExplorationTests::CheckStorageDay();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--storage")==0) {
        WorldExplorationTests::CheckStorage();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--daily-controls")==0) {
        WorldExplorationTests::CheckDailyControls();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--living-details")==0) {
        WorldExplorationTests::CheckLivingDetails();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--household")==0) {
        WorldExplorationTests::CheckHousehold();return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--settlement")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckSettlement(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--room-supplies")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckRoomSupplies(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--rebuild-day")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckRebuildDay(std::stoul(argv[i]));
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"--first-pump")==0) {
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckFirstPump(std::stoul(argv[i]));
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--soundscape")==0) {
        WorldExplorationTests::CheckSoundscape();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--doors")==0) {
        auto world=std::make_unique<PrototypeWorld>(nullptr,1280,720,20260915u);
        WorldExplorationTests::CheckBuildingEntry(*world);
        WorldExplorationTests::CheckPlacedDoorways(*world);
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--combat-reload")==0) {
        WorldExplorationTests::CheckReload();return 0;
    }
    if(argc>=2 && argc<=4 && std::strcmp(argv[1],"--resident-day")==0) {
        WorldExplorationTests::CheckAutonomousLife(argc>=3?std::stoi(argv[2]):600,argc==4?std::stoul(argv[3]):20260915u);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"--street-view")==0) {
        if(argc==2) WorldExplorationTests::CheckStreetView(20260915u);
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckStreetView(std::stoul(argv[i]));
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--resident-supplies")==0) {
        WorldExplorationTests::CheckResidentSupplies();
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--social-memory")==0) {
        WorldExplorationTests::CheckSocialMemory();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--resident-conversation")==0) {
        WorldExplorationTests::CheckResidentConversation();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--material-barter")==0) {
        WorldExplorationTests::CheckMaterialBarter();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--home-layout")==0) {
        WorldExplorationTests::CheckHomeLayout();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--home-visits")==0) {
        WorldExplorationTests::CheckHomeVisits();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--resident-life")==0) {
        WorldExplorationTests::CheckResidentLife();
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--farming-trade")==0) {
        WorldExplorationTests::CheckFarmingAndTrade();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--resident-threat")==0) {
        WorldExplorationTests::CheckResidentWorkInterruption();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--defense")==0) {
        WorldExplorationTests::CheckResidentDefense();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--renewal")==0) {
        WorldExplorationTests::CheckRenewal();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--succession")==0) {
        WorldExplorationTests::CheckSuccession();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--player-survival")==0) {
        WorldExplorationTests::CheckPlayerSurvival();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--item-controls")==0) {
        WorldExplorationTests::CheckItemControls();
        WorldExplorationTests::CheckGroundLootInventory();
        WorldExplorationTests::CheckLivingDetails();
        WorldExplorationTests::CheckSharedWaterOutlet();
        WorldExplorationTests::CheckBackpackControls();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--ordinary-workshop")==0) {
        WorldExplorationTests::CheckOrdinaryWorkshop();
        WorldExplorationTests::CheckProductionCooperation();
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--world-exploration")==0) {
        WorldExplorationTests::Run();
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--layout-save")==0) {
        WorldExplorationTests::CheckLayoutSave();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--street-encounters")==0) {
        WorldExplorationTests::CheckStreetEncounters(); return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"--district-life")==0) {
        if(argc==2) WorldExplorationTests::CheckDistrictLife(20260915);
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckDistrictLife(std::stoul(argv[i]));
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--ore-refining")==0) {
        WorldExplorationTests::CheckOreRefining();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--player-industry")==0) {
        WorldExplorationTests::CheckPlayerIndustry();return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--powered-workshop")==0) {
        WorldExplorationTests::CheckPoweredWorkshop(20260915,true);
        WorldExplorationTests::CheckPoweredWorkshop(42,false);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"--food-production")==0) {
        WorldExplorationTests::CheckResidentMealsAndGuards();
        if(argc==2) WorldExplorationTests::CheckFoodProduction();
        for(int i=2;i<argc;++i) WorldExplorationTests::CheckFoodProduction(std::stoul(argv[i]));
        return 0;
    }
    if(argc==2 && std::strcmp(argv[1],"--workshop-research")==0) {
        WorldExplorationTests::CheckWorkshopResearch();
        return 0;
    }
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
        std::cerr<<"Usage: ExplorationTests [--settlement seeds... | --first-pump seeds... | --rebuild-day seeds... | --room-supplies seeds... | --containers seeds... | --lounge seeds... | --relocation seeds... | --transit seeds... | --flow seeds... | --storage-day | --storage | --daily-controls | --living-details | --household | --social-memory | --item-controls | --street-encounters | --district-life [seeds...] | --resident-day [seconds] [seed] | --home-visits | --home-layout | --material-barter | --resident-conversation | --resident-life | --resident-threat | --farming-trade | --succession | --player-survival | --resident-supplies | --ordinary-workshop | --world-exploration | --powered-workshop | --player-industry | --ore-refining | --food-production [seeds...] | --workshop-research | --starter-loop [seeds...] | --village-route seed | --house-candidate path.lfbm]\n";return 2;
    }
    WorldExplorationTests::CheckStreetEncounters();
    WorldExplorationTests::CheckDistrictLife(20260915);
    WorldExplorationTests::CheckLayoutSave();
    WorldExplorationTests::CheckPoweredWorkshop(20260915,true);
    WorldExplorationTests::CheckPoweredWorkshop(42,false);
    WorldExplorationTests::CheckPlayerIndustry();
    WorldExplorationTests::CheckFarmingAndTrade();
    WorldExplorationTests::CheckFoodProduction();
    WorldExplorationTests::CheckResidentMealsAndGuards();
    WorldExplorationTests::CheckWorkshopResearch();
    WorldExplorationTests::CheckResidentWorkInterruption();
    WorldExplorationTests::CheckResidentDefense();
    WorldExplorationTests::CheckRenewal();
    WorldExplorationTests::CheckSuccession();
    WorldExplorationTests::CheckPlayerSurvival();
    WorldExplorationTests::StarterLoop();
    WorldExplorationTests::CheckOrdinaryWorkshop();
    WorldExplorationTests::CheckProductionCooperation();
    WorldExplorationTests::CheckSocialMemory();
    WorldExplorationTests::CheckAutonomousLife();
    WorldExplorationTests::Run();
}
