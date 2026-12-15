#pragma once
void UpdateDialogueWindow();
void SetDialogueVisibility(bool visible);
namespace Session {
static void Change(View next) {
    const bool opening=!paused();
    view=next;selection=offset=0;feedback.clear();
    if(opening && paused()) {
        SetActionMenu(false);
        if(GetCapture()==g_DialogueWindow) ReleaseCapture();
        bagDrag={};
        g_Audio.focus(false);
    }
    if(!g_DialogueWindow) return;
    LayoutHudWindows();
    if(paused()) {
        SetWindowPos(g_DialogueWindow,HWND_TOP,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    } else {
        g_Audio.focus(GetForegroundWindow()==GetParent(g_DialogueWindow));
        g_VisibleDialogue.clear();g_InspectionVisible=false;
        SetDialogueVisibility(false);UpdateDialogueWindow();
    }
    InvalidateRect(g_DialogueWindow,nullptr,FALSE);
}
static void Request(Op op,int index=0) {
    if(op==Op::Load && !Stamp(index)) {Change(View::Slots);feedback=L"비어 있는 저장 칸입니다.";return;}
    pending=op;slot=index;
    Change(View::Confirm);
}
static void Accept() {
    const auto op=pending;
    pending=Op::None;
    if(op==Op::Save) {
        if(slot<0 || slot>2 || !g_World->SaveGame(Path(slot,true))) {
            Change(View::Slots);feedback=L"저장 실패   ·   기존 기록을 유지합니다.";return;
        }
        active=slot;
    } else if(op==Op::Exit) {
        exitGame=true;return;
    } else if(op==Op::Restart || op==Op::Load) {
        std::unique_ptr<PrototypeWorld> next;
        if(op==Op::Restart) {
            next=std::make_unique<PrototypeWorld>(g_Renderer,g_ViewWidth,g_ViewHeight);
            next->StartAtHome();
        } else next=PrototypeWorld::LoadGame(Path(slot),g_Renderer,g_ViewWidth,g_ViewHeight);
        if(!next) {Change(View::Slots);feedback=L"파일을 읽지 못했습니다. 현재 월드를 유지합니다.";return;}
        delete g_World;g_World=next.release();
        if(g_Renderer) {
            g_Renderer->ForgetRoomMarks();
            g_World->EnableBackgroundPrefetch();
        }
        active=op==Op::Load && slot<3?slot:0;
        g_StatusValues={{-1,-1,-1,-1,-1,-1}};g_Guide={};g_GuideUntil=0.;
        Schedule();
    }
    Change(View::Playing);
}
static int Rows() {
    return view==View::Menu?6:view==View::Slots?10:view==View::Options?(simple?3:9):view==View::Confirm?2:2;
}
static void Select(int n) {
    if(view==View::Menu) {
        switch(n) {
            case 0: Change(View::Playing);break;
            case 1: Change(View::Slots);break;
            case 2: Change(View::Journal);break;
            case 3: Change(View::Options);break;
            case 4: Request(Op::Restart);break;
            case 5: Request(Op::Exit);break;
        }
    } else if(view==View::Confirm) {
        if(n==1) Accept();else Change(View::Menu);
    } else if(view==View::Slots) {
        if(n<3) {Request(Op::Save,n);if(!Stamp(n)) Accept();}
        else Request(Op::Load,n-3);
    } else if(view==View::Options) {
        if(n==0) g_Audio.cycle();
        else if(n==1) scale=scale==85?100:scale==100?115:scale==115?130:85;
        else if(n==2) simple=!simple;
        else if(n>=3 && n<9 && !simple) {
            const int pos=n-3;
            for(int j=0;j<6;++j) if(bindings[j]==(bindings[pos]+1)%6) {
                std::swap(bindings[j],bindings[pos]);break;
            }
        }
        Settings(true);LayoutHudWindows();
    } else if(view==View::Journal) {
        const int count=int(g_World->Notices().size());
        offset=(std::max)(0,(std::min)(count?((count-1)/7)*7:0,offset+(n?7:-7)));
    }
}
static void Key(int key) {
    const int count=Rows();
    if(key==GLFW_KEY_ESCAPE) Change(view==View::Menu?View::Playing:View::Menu);
    else if(key==GLFW_KEY_UP || key==GLFW_KEY_LEFT) selection=(selection+count-1)%count;
    else if(key==GLFW_KEY_DOWN || key==GLFW_KEY_RIGHT) selection=(selection+1)%count;
    else if(key==GLFW_KEY_ENTER || key==GLFW_KEY_KP_ENTER) Select(selection);
    if(g_DialogueWindow) InvalidateRect(g_DialogueWindow,nullptr,FALSE);
}
static void Panel(HDC dc,int w,const POINT* hit=nullptr) {
    const auto mint=RGB(148,230,204),muted=RGB(170,192,196);
    const auto title=view==View::Slots?L"저장 기록":view==View::Journal?L"최근 알림":view==View::Options?L"환경 설정":view==View::Confirm?L"확인":L"일시정지";
    if(dc) {
        HudLabel(dc,{24,10,w-130,49},title,Theme::gold,g_TitleFont);
        Theme::fill(dc,{24,52,w-16,53},Theme::line);
        if(view==View::Menu && g_World) {
            const auto calendar=g_World->CurrentWeather().calendar;
            const auto time=ClockText(int(DayLighting::WorldHour(g_World->WorldSeconds())*60));
            HudLabel(dc,{127,10,w-144,49},std::wstring(calendar.Name())+L" "+
                std::to_wstring(calendar.seasonDay)+L"일    /    "+time,muted,g_DetailFont,DT_RIGHT);
        }
    }
    auto button=[&](int i,RECT box,const std::wstring& s) {
        if(dc) DrawActionButton(dc,box,s.c_str(),selection==i);
        if(hit && PtInRect(&box,*hit)) {if(i==-1) Key(GLFW_KEY_ESCAPE);else Select(i);return true;}
        return false;
    };
    if(button(-1,{w-122,12,w-16,44},view==View::Menu?L"계속 Esc":L"뒤로 Esc"))return;
    if(view==View::Menu) {
        const wchar_t* rows[]={L"계속하기",L"저장  ·  불러오기",L"최근 알림",L"환경 설정",L"새 게임",L"종료"};
        const int pad=(std::max)(32,(w-510)/2);
        for(int i=0;i<6;++i) {
            const int y=66+52*i+(i>=4?12:0);
            if(button(i,{pad,y,w-pad,y+43},rows[i]))return;
        }
    } else if(view==View::Slots) {
        for(int i=0;i<7;++i) {
            const int y=55+47*i;
            if(dc) HudLabel(dc,{25,y,w-225,y+38},Row(i),i==active?mint:muted,g_DetailFont);
            if(i<3 && button(i,{w-218,y,w-127,y+38},L"저장"))return;
            if(button(3+i,{w-119,y,w-18,y+38},L"불러오기"))return;
        }
    } else if(view==View::Options) {
        if(button(0,{26,54,w/2-3,92},g_Audio.label()))return;
        if(button(2,{w/2+3,54,w-26,92},simple?L"간편 조작  ·  켜짐":L"기존 단축키  ·  켜짐"))return;
        if(button(1,{26,96,w-26,134},L"화면 정보 크기   "+std::to_wstring(scale)+L"%"))return;
        if(simple && dc) {
            const wchar_t* tips[]={L"W A S D     이동",L"E     줍기 · 문 열기 · 대화 · 수면",L"Q     자세히 조사",L"Tab 행동 · 우클릭 전투 · 좌클릭 공격",L"B     배낭 열기  ·  물품 우클릭으로 관리",L"M     지도 열기 · 닫기"};
            for(int i=0;i<6;++i) HudLabel(dc,{40,142+i*40,w-26,180+i*40},tips[i],i==1?mint:muted,g_TitleFont);
        }
        const wchar_t* names[]={L"조사",L"상호작용",L"수집",L"배낭",L"지도",L"생존 기록"};
        for(int i=0;!simple && i<6;++i) {
            const int y=138+i*42;
            if(button(i+3,{26,y,w-26,y+38},std::wstring(names[i])+L"     추가 키   F"+std::to_wstring(extras[bindings[i]]-GLFW_KEY_F1+1)))return;
        }
    } else if(view==View::Confirm) {
        const std::wstring action=pending==Op::Save?L"저장":pending==Op::Load?L"불러오기":pending==Op::Restart?L"새 게임":L"종료";
        if(dc) {
            HudLabel(dc,{12,84,w-12,128},action,RGB(247,204,148),g_TitleFont,DT_CENTER);
            if(pending==Op::Load || pending==Op::Save) HudLabel(dc,{12,134,w-12,166},Row(slot),mint,g_DetailFont,DT_CENTER);
            HudLabel(dc,{12,181,w-12,219},pending==Op::Save?L"이 칸의 기존 저장을 덮어씁니다.":L"저장하지 않은 진행 상황은 사라집니다.",muted,g_UiFont,DT_CENTER);
        }
        if(button(0,{36,272,w/2-6,323},L"취소"))return;
        if(button(1,{w/2+6,272,w-36,323},action))return;
    } else {
        const auto& log=g_World->Notices();
        if(dc && log.empty()) HudLabel(dc,{22,120,w-20,166},L"아직 알림이 없습니다.",muted,g_UiFont,DT_CENTER);
        if(dc) for(int i=0;i<7 && offset+i<int(log.size());++i) {
            const auto& entry=log[log.size()-1-offset-i];
            const int y=55+41*i;
            HudLabel(dc,{18,y,130,y+37},std::to_wstring(entry.minute/1440+1)+L"일 "+ClockText(entry.minute%1440),mint,g_LabelFont);
            HudLabel(dc,{136,y,w-18,y+37},ControlHint(entry.text),RGB(231,237,230),g_DetailFont);
        }
        if(button(0,{24,350,w/2-4,388},L"최신 기록"))return;
        if(button(1,{w/2+4,350,w-24,388},L"이전 기록"))return;
    }
    if(dc) HudLabel(dc,{18,400,w-18,434},feedback.empty()?
        (view==View::Options?L"간편 조작은 E 행동 · Q 조사 · B 배낭 · M 지도 · Tab 메뉴":
         view==View::Slots?L"플레이 5분마다 자동 저장  ·  최근 세 칸 유지":L"방향키로 선택    Enter 확인    Esc 돌아가기"):feedback,
        feedback.empty()?muted:RGB(255,180,135),g_LabelFont,DT_CENTER);
}
}
