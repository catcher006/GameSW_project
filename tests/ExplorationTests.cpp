#include <crtdbg.h>
#include <Windows.h>
#include <array>
#include <string>
#include <vector>
#include <set>
#include <cassert>
#include <cmath>
#include <iostream>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/FacilityCatalog.h"

struct WorldExplorationTests
{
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
        const int blockedCell=(clearY+w.kWorldExtent)*w.kWorldSide+clearX+w.kWorldExtent;
        const auto oldFootprint=w.m_BuildingFootprints[blockedCell];w.m_BuildingFootprints[blockedCell]=1;
        w.m_PlayerX=float(clearX);w.m_PlayerY=float(clearY);w.SetMoveKey(1,true);w.SetRunKey(true);w.Update(.1f);
        assert(!w.m_PlayerMoving && w.m_PlayerMotion==PlayerMotion::Idle);
        assert(w.m_PlayerX==clearX && w.m_PlayerY==clearY);
        w.m_BuildingFootprints[blockedCell]=oldFootprint;w.SetMoveKey(1,false);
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
        std::set<int> types,districts;
        int rareCount=0;
        std::vector<int> counts(WorldContent::kSiteTypeCount,0);
        for(const auto& site:w.m_Facilities)
        {
            assert(addresses.insert(w.FacilityAddress(site)).second);
            ++counts[site.type];
            if(site.type==29 || site.type==30 || site.type==32 || site.type==41 || site.type==44 || site.type==45 || site.type==46 || site.type==55) { ++rareCount; assert(std::abs(site.x-w.m_StartX)>300 || std::abs(site.y-w.m_StartY)>300); }
            types.insert(site.type); districts.insert(site.district);
            assert(w.FacilityAt(site.x,site.y)>=0);
        }
        assert(types.size()>=70 && districts.size()==29);
        assert(WorldContent::kSiteTypeCount==144);
        assert(counts[70]>0 && counts[72]>0 && counts[73]>0);
        assert(rareCount<int(w.m_Facilities.size()/50));
        int newTypes=0;
        for(int type=70;type<int(WorldContent::kSiteTypeCount);++type) if(counts[type]>0) ++newTypes;
        assert(newTypes>=25);
        assert(counts[0]>20 && counts[12]>20);
        std::cout << "WORLD: " << w.m_Facilities.size() << " addresses, " << rareCount << " rare buildings\n";
        for(size_t type=0;type<WorldContent::kSiteTypeCount;++type)
        {
            const auto& entry=WorldContent::kSites[type];
            assert(entry.appearance>=0 && entry.appearance<=37);
            assert(entry.domain>=0 && entry.domain<5);
            assert(*entry.exterior && *entry.understood && *entry.expert && *entry.material && *entry.designSections);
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
                    r.m_PlayerX=float(r.m_Facilities[i].x); r.m_PlayerY=float(r.m_Facilities[i].y-WorldContent::FacilityParcelRadius(r.m_Facilities[i].type)-1);
                    return int(i);
                }
                assert(false); return -1;
            };
            auto gather=[&]() { r.m_WorldSeconds+=2.f; r.m_Stamina=100; r.GatherResource(); Text(r); };
            int wood=at(61);
            gather(); assert(r.ResourceLoad()==0); // Inspection is required.
            r.InspectFacility(); gather(); assert(r.m_Resources[0]==3);
            r.GatherResource(); assert(r.m_Resources[0]==3); // Key-repeat cooldown.
            gather(); assert(r.m_Resources[0]==6);
            at(62); r.InspectFacility(); gather(); gather(); assert(r.m_Resources[1]==6);
            at(63); r.InspectFacility(); gather(); assert(r.m_Resources[3]==0);
            at(20); r.CraftGatheringTool(); Text(r);
            assert(r.m_HasGatheringTool && r.m_Resources[0]==0 && r.m_Resources[1]==0);
            r.CraftGatheringTool(); assert(r.ResourceLoad()==0); // No repeat cost.
            at(63); gather(); assert(r.m_Resources[3]==2);
            at(20); r.StoreResources(); assert(r.ResourceLoad()==0 && r.m_StoredResources[3]==2);
            r.StoreResources(); assert(r.m_Resources[3]==2 && r.m_StoredResources[3]==0);
            at(61);
            for(int i=0;i<20;++i) gather();
            assert(r.m_Facilities[wood].resourceTaken==24);
            int before=r.ResourceLoad(); r.m_WorldSeconds+=10000; gather(); assert(r.ResourceLoad()==before);
            int crop=at(65); r.InspectFacility();
            for(int i=0;i<6;++i) gather();
            assert(r.m_Facilities[crop].resourceTaken==12);
            before=r.ResourceLoad(); gather(); assert(r.ResourceLoad()==before);
            r.m_WorldSeconds=r.m_Facilities[crop].resourceReadyAt; gather();
            assert(r.ResourceLoad()==before+2 && r.m_Facilities[crop].resourceTaken==2);
            r.m_Resources.fill(0); r.m_Resources[0]=120;
            before=r.m_Facilities[crop].resourceTaken; gather();
            assert(r.ResourceLoad()==120 && r.m_Facilities[crop].resourceTaken==before);
            at(64); r.InspectFacility(); r.m_Resources.fill(0);
            const float thirst=r.m_Thirst; gather(); assert(r.m_Resources[4]==2 && r.m_Thirst==thirst);
            r.m_Stamina=0; r.m_WorldSeconds+=2; r.GatherResource(); assert(r.m_Resources[4]==2);
            r.ShowResources(); Text(r);
            r.m_PlayerX=1000; r.m_PlayerY=1000; r.m_WorldSeconds+=2;
            before=r.ResourceLoad(); r.GatherResource(); assert(r.ResourceLoad()==before);
            std::cout<<"PASS: gathering, tools, finite stock, renewal, cooldown, capacity, storage, raw water\n";
        }
        auto visit=[&](int i) {
            w.m_PlayerX=float(w.m_Facilities[i].x);
            w.m_PlayerY=float(w.m_Facilities[i].y-WorldContent::FacilityParcelRadius(w.m_Facilities[i].type)-1);
            assert(w.FindNearbyFacility()==i);
            w.InspectFacility();
        };
        const int computer=find(5),mechanical=find(3),electrical=find(4),school=find(1),relay=find(6);
        w.m_Facilities[computer].signCondition=PrototypeWorld::SignCondition::Readable;
        const std::string permanentSign=w.FacilityName(w.m_Facilities[computer]);
        assert(permanentSign.find("데이터보존소")!=std::string::npos);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="유형 미확인");
        w.m_PlayerX=float(w.m_Facilities[computer].x);
        w.m_PlayerY=float(w.m_Facilities[computer].y-WorldContent::FacilityParcelRadius(w.m_Facilities[computer].type)-1);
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
        assert(unknown.find(L"데이터 보관시설")==std::wstring::npos);
        w.StudyFacility();
        assert(!w.m_Facilities[computer].studied && w.m_Knowledge[4]==0);
        visit(mechanical); w.StudyFacility();
        assert(w.m_Knowledge[1]==1);
        w.StudyFacility(); assert(w.m_Knowledge[1]==1);
        visit(electrical); w.StudyFacility(); assert(w.m_Knowledge[2]==1);
        visit(computer); w.StudyFacility(); w.InspectFacility();
        assert(w.FacilityName(w.m_Facilities[computer])==permanentSign);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="통신·데이터 시설");
        assert(Text(w)!=unknown && Text(w).find(L"데이터보존소")!=std::wstring::npos);
        visit(find(5,computer)); w.StudyFacility(); assert(w.m_Knowledge[4]==2);
        assert(w.FacilityTypeName(w.m_Facilities[computer])=="데이터 보관시설");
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
              assert(w.FacilitySignText(unvisited).find("데이터보존소")==std::string::npos);
              unvisited.exteriorClues=false;
              assert(w.FacilityTypeName(unvisited)=="용도 미상");
              unvisited.inspected=true;
              assert(w.FacilityTypeName(unvisited)=="용도 미상");
              unvisited.studied=true;
              assert(w.FacilityTypeName(unvisited)=="데이터 보관시설");
              unvisited.inspected=false;
          } }
        w.m_PlayerX=float(w.m_Facilities[computer].x);
        w.m_PlayerY=float(w.m_Facilities[computer].y-WorldContent::FacilityParcelRadius(w.m_Facilities[computer].type)-1);
        w.ShowLocation();
        assert(w.m_LocationText=="[가까운 주소]\n"+w.FacilityAddress(w.m_Facilities[computer]));
        assert(w.m_DialoguePages.size()==1);
        w.m_PlayerX=1000.f; w.m_PlayerY=1000.f;
        assert(w.FindNearbyFacility()<0);
        int nearest=-1; float best=1e30f;
        const auto before=w.m_Facilities;
        for(size_t i=0;i<w.m_Facilities.size();++i) {
            const auto& site=w.m_Facilities[i];
            const float distance=std::hypot(w.m_PlayerX-site.x,w.m_PlayerY-(site.y-WorldContent::FacilityParcelRadius(site.type)-1));
            if(distance<best) {best=distance;nearest=int(i);}
        }
        std::string expectedAddress=w.FacilityAddress(w.m_Facilities[nearest]);
        for(const auto& parcel:w.m_Buildings) {
            const float distance=std::hypot(w.m_PlayerX-parcel.x-parcel.facingX,w.m_PlayerY-parcel.y-parcel.facingY);
            if(distance<best) {best=distance;expectedAddress=w.BuildingAddress(parcel);}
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
        w.m_PlayerX=109; w.m_PlayerY=109;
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
            w.m_PlayerX=float(parcel.x+parcel.facingX);
            w.m_PlayerY=float(parcel.y+parcel.facingY);
            if(w.FindNearbyFacility()>=0) continue;
            w.InspectFacility();
            assert(w.IsInspectionPanel() && w.m_DialoguePages.size()==1);
            assert(Text(w).find(L"쪽길 연결")!=std::wstring::npos);
            assert(Text(w).find(L"[위치]")!=std::wstring::npos);
            w.ShowLocation();
            assert(w.m_LocationText=="[가까운 주소]\n"+w.BuildingAddress(parcel));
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
        w.PioneerKnowledge();assert(w.m_PlayerDiscovery==0);
        w.m_Knowledge[1]=1;
        for(const auto& site:w.m_Facilities) if(site.type==20 && site.district==w.m_Cities[w.m_StartCity].firstDistrict) {
            w.m_PlayerX=float(site.x);w.m_PlayerY=float(site.y);break;
        }
        w.PioneerKnowledge();assert(w.m_PlayerDiscovery==1 && w.m_PublicKnowledge==0);
        w.m_PlayerX=w.m_Residents[0].worldX;w.m_PlayerY=w.m_Residents[0].worldY;
        w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,1);
        w.ShareKnowledge();assert(w.m_PublicKnowledge==1);
        w.ShowVillage();assert(Text(w).find(L"공개 지식 1")!=std::wstring::npos);
        std::cout<<"PASS: timed subtitle dismissal, Escape dismissal, no expired caption revival; "
                 <<"PASS: unique large-world addresses, 144-type catalog, knowledge gates, no repeat study rewards, Morse/language separation, "
                 <<npc.size()<<" NPC / "<<radio.size()<<" radio / "<<morse.size()<<" Morse messages, subtitle pagination\n";
    }
};
int main() { _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR); WorldExplorationTests::Run(); }
