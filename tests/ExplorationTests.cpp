#include <crtdbg.h>
#include <Windows.h>
#include <array>
#include <string>
#include <vector>
#include <set>
#include <cassert>
#include <iostream>
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/FacilityCatalog.h"

struct WorldExplorationTests
{
    static std::wstring Text(const PrototypeWorld& w)
    {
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
        assert(w.m_Facilities.size()>12000);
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
        int rareCount=0, counts[70]={};
        for(const auto& site:w.m_Facilities)
        {
            assert(addresses.insert(w.FacilityAddress(site)).second);
            ++counts[site.type];
            if(site.type==29 || site.type==30 || site.type==32 || site.type==41 || site.type==44 || site.type==45 || site.type==46 || site.type==55) { ++rareCount; assert(site.district>=9); assert(std::abs(site.x-w.m_StartX)>300 || std::abs(site.y-w.m_StartY)>300); }
            types.insert(site.type); districts.insert(site.district);
            assert(w.FacilityAt(site.x,site.y)>=0);
        }
        assert(types.size()>=62 && districts.size()==89);
        assert(WorldContent::kSiteTypeCount==70);
        assert(rareCount>0 && rareCount<int(w.m_Facilities.size()/100));
        assert(counts[0]>1000 && counts[12]>1000);
        std::cout << "WORLD: " << w.m_Facilities.size() << " addresses, " << rareCount << " rare buildings\n";
        for(size_t type=0;type<WorldContent::kSiteTypeCount;++type)
        {
            if(!(type==29 || type==30 || type==32 || type==41 || type==44 || type==45 || type==46 || type==55)) assert(types.count(int(type))==1);
            const auto& entry=WorldContent::kSites[type];
            assert(entry.appearance>=0 && entry.appearance<=21);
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
                    r.m_PlayerX=float(r.m_Facilities[i].x); r.m_PlayerY=float(r.m_Facilities[i].y-3);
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
            w.m_PlayerY=float(w.m_Facilities[i].y-3);
            assert(w.FindNearbyFacility()==i);
            w.InspectFacility();
        };
        const int computer=find(5),mechanical=find(3),electrical=find(4),school=find(1),relay=find(6);
        visit(computer);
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
        assert(Text(w)!=unknown && Text(w).find(L"데이터 보관시설")!=std::wstring::npos);
        visit(find(5,computer)); w.StudyFacility(); assert(w.m_Knowledge[4]==2);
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
        for(const auto& page:w.m_DialoguePages)
        {
            size_t width=0; int lines=0;
            for(wchar_t c:page) if(c==L'\n') { assert(width<=46); width=0; ++lines; } else ++width;
            assert(lines<=4);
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
        std::cout<<"PASS: timed subtitle dismissal, Escape dismissal, no expired caption revival; "
                 <<"PASS: unique large-world addresses, 70 facility types, knowledge gates, no repeat study rewards, Morse/language separation, "
                 <<npc.size()<<" NPC / "<<radio.size()<<" radio / "<<morse.size()<<" Morse messages, subtitle pagination\n";
    }
};
int main() { _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR); WorldExplorationTests::Run(); }
