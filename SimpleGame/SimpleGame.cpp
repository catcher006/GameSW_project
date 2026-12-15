#include "stdafx.h"

#include <Windows.h>
#include <iostream>
#include <fstream>
#include <future>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "Dependencies\glew.h"
#include "GlfwWindow.h"
#define GLFW_EXPOSE_NATIVE_WIN32
#include "Dependencies/GLFW/include/GLFW/glfw3native.h"
#include "PrototypeWorld.h"
#include "BuildingInterior.h"
#include "MonitoringLaunch.h"
#include "GameLayout.h"
#include "ScreenScale.h"
#include "ItemArt.h"
#include "Renderer.h"
#include "FrameProfile.h"
#include "GameInput.h"
#include "Win32EventProfile.h"
#include "HudArtwork.h"
#include "StartScreen.h"
#include "GameAudioOutput.h"

namespace
{
	GameSound::Output g_Audio;
	Renderer* g_Renderer = nullptr;
	PrototypeWorld* g_World = nullptr;
	HWND g_DialogueWindow = nullptr;
	HWND g_StatusWindow = nullptr;
    HWND g_GuideWindow = nullptr;
    HWND g_MiniWindow = nullptr;
    bool g_ShowGuide=true;
    double g_GuideUntil=0.;
    bool g_GuideExpired=false;
    std::array<std::wstring,3> g_Guide{};
	HWND g_EquipmentWindow = nullptr;
    HWND g_ActionWindow = nullptr;
    bool g_ActionMenuOpen = false;
    int g_ActionGroup = 0;
    int g_ActionSelection = 0;
	std::unique_ptr<HudArtwork> g_Artwork;
	HFONT g_UiFont = nullptr;
	HFONT g_TitleFont = nullptr, g_DetailFont = nullptr, g_LabelFont = nullptr;
	bool g_InspectionVisible = false;
	std::array<int,6> g_StatusValues = {{-1,-1,-1,-1,-1,-1}};
	std::wstring g_EquipmentText,g_NearbyAction;
	WNDPROC g_OriginalDialogueWindowProc = nullptr;
	std::wstring g_VisibleDialogue;
	int g_WindowWidth=1280,g_WindowHeight=720;
    int g_ViewWidth=1280,g_ViewHeight=720,g_ZoomLevel=WorldContent::kDefaultZoomLevel;
	float g_UiScale=1.f;
}

std::wstring PersonalSavePath(bool createDirectory=false)
{
    wchar_t directory[32768];
    const DWORD length=GetEnvironmentVariableW(L"LOCALAPPDATA",directory,32768);
    if(!length || length>=32768) return {};
    const std::wstring folder=std::wstring(directory)+L"\\Reascend";
    if(createDirectory) CreateDirectoryW(folder.c_str(),nullptr);
    return folder+L"\\personal-world.save";
}
#include "SessionMenu.h"
std::wstring ControlHint(const std::wstring& raw) {
    if(raw.empty()) return {};
    // Only rewrite standalone key labels, never names or address fragments.
    static const std::pair<const wchar_t*,const wchar_t*> routes[]={
        {L"Shift+L",L"Tab → 제작"},{L"Shift+F",L"Tab → 생존"},
        {L"Ctrl+M",L"M"},{L"Ctrl+B",L"Tab → 생활 제작"},{L"Shift+R",L"E"},
        {L"Shift+E",L"Tab → 주민"},{L"Ctrl+Enter",L"Tab → 제작"},{L"Ctrl+L",L"Tab → 생활 수첩"},
        {L"Ctrl+Shift+Y",L"Tab → 주민"},{L"Shift+Enter",L"Tab → 주민"},
        {L"Shift+T",L"Tab → 제작"},{L"Shift+G",L"Tab → 제작"},{L"Shift+J",L"Tab → 생존"},
        {L"Alt+V",L"Tab → 생존"},{L"Ctrl+V",L"Tab → 생존"},{L"Shift+V",L"Tab → 생존"},
        {L"Alt+M",L"Tab → 기록"},{L"Ctrl+J",L"Tab → 기록"},{L"Alt+J",L"Tab → 기록"},
        {L"Shift+H",L"Tab → 기록"},{L"Ctrl+H",L"Tab → 기록"},
        {L"Shift+I",L"Tab → 주민"},{L"Alt+I",L"Tab → 주민"},{L"Ctrl+I",L"Tab → 주민"},
        {L"Shift+Y",L"Tab → 주민"},{L"Alt+Y",L"Tab → 주민"},{L"Ctrl+Y",L"Tab → 주민"},
        {L"F1",L"Tab → 제작"},{L"F",L"E"},{L"K",L"Tab → 제작"},{L"G",L"Tab → 생존"},
        {L"V",L"Tab → 생존"},{L"P",L"Tab → 제작"},{L"L",L"Tab → 제작"},{L"T",L"Tab → 제작"},
        {L"I",L"Tab → 주민"},{L"U",L"Tab → 주민"},{L"Y",L"Tab → 주민"},{L"O",L"Tab → 주민"},
        {L"H",L"Tab → 기록"},{L"J",L"Tab → 기록"},{L"R",L"Tab → 기록"}
    };
    if(!Session::simple) return raw;
    const auto token=[](wchar_t c){return (c>=L'A' && c<=L'Z') || (c>=L'a' && c<=L'z') ||
        (c>=L'0' && c<=L'9') || c==L'+' || c==L'-';};
    std::wstring result;
    for(size_t i=0;i<raw.size();) {
        if(raw[i]<L'A' || raw[i]>L'Z' || (i && token(raw[i-1]))) {result+=raw[i++];continue;}
        size_t end=i+1;
        while(end<raw.size() && token(raw[end])) ++end;
        const auto code=raw.substr(i,end-i);
        const auto it=std::find_if(std::begin(routes),std::end(routes),[&](const auto& entry){return code==entry.first;});
        if(it==std::end(routes)) result+=code;
        else {
            result+=it->second;
            if(end<raw.size() && raw[end]==L'로' && result.back()>=L'가' && result.back()<=L'힣' &&
               (result.back()-L'가')%28!=0 && (result.back()-L'가')%28!=8) result+=L'으';
        }
        i=end;
    }
    return result;
}
namespace {
struct Shortcut {
    const wchar_t* label;
    int key;
    int mods = 0;
};

constexpr Shortcut kNearbyActions[] = {
    {L"배낭", GLFW_KEY_B}, {L"지도", GLFW_KEY_M, GLFW_MOD_CONTROL},
    {L"생활 수첩", GLFW_KEY_L, GLFW_MOD_CONTROL}, {L"조사 수첩", GLFW_KEY_UNKNOWN},
    {L"생활 제작", GLFW_KEY_B, GLFW_MOD_CONTROL}, {L"손전등", GLFW_KEY_6},
    {L"개인 보관함", GLFW_KEY_V}, {L"시설 사용", GLFW_KEY_ENTER},
};
constexpr Shortcut kSurvivalActions[] = {
    {L"배낭 B", GLFW_KEY_B}, {L"식사", GLFW_KEY_F, GLFW_MOD_SHIFT},
    {L"줍기 · 채집 · 마시기", GLFW_KEY_F}, {L"표층 채집", GLFW_KEY_G},
    {L"수면 · 기상", GLFW_KEY_R, GLFW_MOD_SHIFT}, {L"시설 사용 · 물물교환", GLFW_KEY_ENTER},
    {L"수납장 조사", GLFW_KEY_V, GLFW_MOD_SHIFT}, {L"반출 · 절도 주의", GLFW_KEY_V, GLFW_MOD_CONTROL},
    {L"물품 반환", GLFW_KEY_V, GLFW_MOD_ALT},
    {L"물품 보관 · 회수", GLFW_KEY_V}, {L"작물 상자 이용", GLFW_KEY_J, GLFW_MOD_SHIFT},
};
constexpr Shortcut kWorkshopActions[] = {
    {L"생활 제작", GLFW_KEY_B, GLFW_MOD_CONTROL}, {L"자료 학습", GLFW_KEY_K},
    {L"채굴 도구 제작", GLFW_KEY_T}, {L"착암기 채굴", GLFW_KEY_G, GLFW_MOD_SHIFT},
    {L"보관 상자 제작", GLFW_KEY_L}, {L"작업장 선택", GLFW_KEY_L, GLFW_MOD_SHIFT},
    {L"내 집 가구·자리", GLFW_KEY_ENTER, GLFW_MOD_CONTROL}, {L"공방 안내", GLFW_KEY_F1},
    {L"동력 연구", GLFW_KEY_P}, {L"동력 공방 조작", GLFW_KEY_T, GLFW_MOD_SHIFT},
};
constexpr Shortcut kResidentActions[] = {
    {L"대화 · 방문 설정", GLFW_KEY_E, GLFW_MOD_SHIFT}, {L"주민 위치 · 상태", GLFW_KEY_I},
    {L"식량 교환 품목 선택", GLFW_KEY_ENTER, GLFW_MOD_SHIFT},
    {L"상자 제작법 전수", GLFW_KEY_O}, {L"동력 기술 전수", GLFW_KEY_U},
    {L"목재 · 작물 인계", GLFW_KEY_Y}, {L"공방 부품 인계", GLFW_KEY_Y, GLFW_MOD_SHIFT},
    {L"작물 건네기", GLFW_KEY_Y, GLFW_MOD_CONTROL}, {L"여분 작물 요청", GLFW_KEY_Y, GLFW_MOD_ALT},
    {L"식수 나누기", GLFW_KEY_Y, GLFW_MOD_CONTROL|GLFW_MOD_SHIFT},
    {L"주민 응급 처치", GLFW_KEY_I, GLFW_MOD_CONTROL},
    {L"부탁 수락 · 전달", GLFW_KEY_I, GLFW_MOD_SHIFT}, {L"사과하기", GLFW_KEY_I, GLFW_MOD_ALT},
};
constexpr Shortcut kCombatActions[] = {
    {L"근접 공격", GLFW_KEY_Z}, {L"사격", GLFW_KEY_X},
    {L"방어", GLFW_KEY_LEFT_CONTROL}, {L"재장전", GLFW_KEY_C},
};
constexpr Shortcut kRecordActions[] = {
    {L"지도", GLFW_KEY_M, GLFW_MOD_CONTROL}, {L"장소 기록", GLFW_KEY_J}, {L"현재 위치", GLFW_KEY_H}, {L"추모 기록", GLFW_KEY_H, GLFW_MOD_SHIFT},
    {L"안장", GLFW_KEY_H, GLFW_MOD_CONTROL}, {L"주민 수첩", GLFW_KEY_J, GLFW_MOD_ALT}, {L"지역 상황", GLFW_KEY_J, GLFW_MOD_CONTROL},
    {L"지역 연표", GLFW_KEY_M, GLFW_MOD_ALT}, {L"생활 수첩", GLFW_KEY_L, GLFW_MOD_CONTROL},
    {L"모스 수신", GLFW_KEY_M}, {L"신호 보내기", GLFW_KEY_R},
    {L"저장", GLFW_KEY_F5}, {L"이어하기", GLFW_KEY_F9},
    {L"마지막 기상 시점 불러오기", GLFW_KEY_F9, GLFW_MOD_SHIFT},
};

struct ActionGroup {
    const wchar_t* label;
    const Shortcut* actions;
    int count;
};

constexpr ActionGroup kActionGroups[] = {
    {L"자주 쓰는 행동", kNearbyActions, ARRAYSIZE(kNearbyActions)},
    {L"생존", kSurvivalActions, ARRAYSIZE(kSurvivalActions)},
    {L"제작", kWorkshopActions, ARRAYSIZE(kWorkshopActions)},
    {L"주민", kResidentActions, ARRAYSIZE(kResidentActions)},
    {L"전투", kCombatActions, ARRAYSIZE(kCombatActions)},
    {L"기록 · 저장", kRecordActions, ARRAYSIZE(kRecordActions)},
};
constexpr bool MenuFits() {
    for(const auto& group:kActionGroups) if(group.count>GameLayout::MaxActions) return false;
    return true;
}
static_assert(MenuFits(),"Increase the tested menu capacity before adding more actions");
constexpr Shortcut kHudActions[] = {
    {L"조사 Q", GLFW_KEY_Q}, {L"배낭 B", GLFW_KEY_B}, {L"행동 Tab", GLFW_KEY_TAB},
};

void RunGameShortcut(int key, int mods);

void SetActionMenu(bool open)
{
    if(!g_ActionWindow || g_ActionMenuOpen==open) return;
    g_ActionMenuOpen=open;
    if(open) {
        g_ActionGroup=0;
        g_ActionSelection=0;
        SetWindowPos(g_ActionWindow,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        InvalidateRect(g_ActionWindow,nullptr,FALSE);
    } else ShowWindow(g_ActionWindow,SW_HIDE);
}

void SelectActionGroup(int group)
{
    g_ActionGroup=group;
    g_ActionSelection=0;
    InvalidateRect(g_ActionWindow,nullptr,FALSE);
}

void RunMenuAction(const Shortcut& shortcut)
{
    SetActionMenu(false);
    if(g_World && (g_World->MapOpen() || (g_World->ResidentMenuOpen() &&
        (shortcut.key!=GLFW_KEY_ENTER || shortcut.mods!=0))))
        g_World->DismissDialogue();
    if(shortcut.key==GLFW_KEY_UNKNOWN) {
        if(g_World && !g_World->BackpackBusy()) g_World->ShowInvestigation();
        return;
    }
    RunGameShortcut(shortcut.key,shortcut.mods);
}

RECT ActionButtonRect(int index, int columns, int width, int top)
{
    const auto r=GameLayout::MenuButton(index,columns,width,top);
    return {r.x,r.y,r.x+r.width,r.y+r.height};
}

void DrawActionButton(HDC dc, RECT bounds, const wchar_t* label, bool selected=false)
{
    HBRUSH brush=CreateSolidBrush(selected?RGB(47,82,79):RGB(32,43,48));
    FillRect(dc,&bounds,brush);
    DeleteObject(brush);
    SetTextColor(dc,RGB(232,233,222));
    DrawTextW(dc,label,-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
}

void DrawActionMenu(HDC dc, int width)
{
    SelectObject(dc,g_DetailFont);
    RECT title={12,6,width-12,34};
    SetTextColor(dc,RGB(151,189,187));
    DrawTextW(dc,L"행동    ·    클릭으로 선택    ·    Tab 닫기",-1,&title,DT_SINGLELINE|DT_NOPREFIX);
    for(int i=0;i<ARRAYSIZE(kActionGroups);++i)
        DrawActionButton(dc,ActionButtonRect(i,3,width,39),kActionGroups[i].label,i==g_ActionGroup);
    const auto& group=kActionGroups[g_ActionGroup];
    for(int i=0;i<group.count;++i)
        DrawActionButton(dc,ActionButtonRect(i,2,width,119),group.actions[i].label,i==g_ActionSelection);
}

void ClickActionMenu(int width, POINT point)
{
    for(int i=0;i<ARRAYSIZE(kActionGroups);++i) {
        const RECT bounds=ActionButtonRect(i,3,width,39);
        if(PtInRect(&bounds,point)) {SelectActionGroup(i);return;}
    }
    const auto& group=kActionGroups[g_ActionGroup];
    for(int i=0;i<group.count;++i) {
        const RECT bounds=ActionButtonRect(i,2,width,119);
        if(PtInRect(&bounds,point)) {RunMenuAction(group.actions[i]);return;}
    }
}
}

// Shrink a short message only after measuring the same font and wrap width
// used by WM_PAINT. The inventory and inspection keep their own hit regions.
GameLayout::Rect DialogueBounds(const GameLayout::Layout& layout)
{
    auto panel=layout.dialogue;
    if(Session::paused()) {
        const int w=int(680*layout.scale),h=int(444*layout.scale);
        return {(g_WindowWidth-w)/2,(g_WindowHeight-h)/2,w,h};
    }
    if(g_World && g_World->PickupNotice()) {
        const int width=int(std::lround(364.f*layout.scale));
        const int height=int(std::lround(56.f*layout.scale));
        panel.x+=(panel.width-width)/2;
        panel.y+=panel.height-height;
        panel.width=width;panel.height=height;
        return panel;
    }
    if(g_World && (g_World->MapOpen() || g_World->VitalsOpen() || g_World->StorageOpen())) {
        const int height=int(std::lround(424.f*layout.scale));
        panel.y+=panel.height-height;
        panel.height=height;
        return panel;
    }
    if(g_World && g_World->ResidentMenuOpen()) {
        const int height=int(std::lround((g_World->ExchangeOpen()?424.f:108.f)*layout.scale));
        panel.y+=panel.height-height;
        panel.height=height;
        return panel;
    }
    if(g_World && g_World->BagOpen()) {
        const int extra=int(std::lround((g_World->BagResult().empty()?42:84)*layout.scale));
        panel.y-=extra;
        panel.height+=extra;
    }
    if(!g_World || !g_UiFont || g_InspectionVisible || g_World->BagOpen() || g_World->CraftingOpen() ||
       g_World->HasDialoguePages() || g_VisibleDialogue.empty()) return panel;
    HDC dc=GetDC(g_DialogueWindow);
    if(!dc) return panel;
    auto previous=SelectObject(dc,g_UiFont);
    const bool icon=g_World->FeedbackItem()>=0;
    RECT text={0,0,int(panel.width/layout.scale)-32-(icon?62:0),0};
    DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&text,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
    SelectObject(dc,previous);
    ReleaseDC(g_DialogueWindow,dc);
    const bool gear=g_World->FeedbackItem()==ItemArt::Knife || g_World->FeedbackItem()==ItemArt::Pistol;
    const int desired=int(std::ceil(layout.scale*((std::max)(icon?52:28,int(text.bottom)+(gear?22:0))+26)));
    const int height=(std::min)(desired,panel.height);
    panel.y+=panel.height-height;
    panel.height=height;
    return panel;
}

namespace {
StartScreen::Menu startMenu;
HWND startPanel=nullptr;
void SelectTitleSave(int direction)
{
    if(startMenu.intro || !startMenu.manual) return;
    for(int step=1;step<=6;++step) {
        const int candidate=(startMenu.slot+step*direction+6)%6;
        if(!Session::Stamp(candidate)) continue;
        startMenu.slot=candidate;
        startMenu.slotLabel=L"◀   "+Session::Row(candidate)+L"   ▶";
        startMenu.selected=1;
        startMenu.failed=false;
        return;
    }
}

LRESULT CALLBACK StartPanelProc(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    RECT bounds;
    GetClientRect(window,&bounds);
    const StartScreen::Layout layout(bounds.right,bounds.bottom);
    if(message==WM_ERASEBKGND) return 1;
    if(message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(message==WM_LBUTTONUP && !startMenu.intro && startMenu.manual && startMenu.choice==StartScreen::Choice::Waiting) {
        const int x=short(LOWORD(lp))-layout.x,y=short(HIWORD(lp))-layout.y;
        if(y>=layout.px(376) && y<layout.px(408) && x>=0 && x<layout.width) {
            SelectTitleSave(x<layout.px(208)?-1:1);
            InvalidateRect(window,nullptr,FALSE);return 0;
        }
    }
    if((message==WM_MOUSEMOVE || message==WM_LBUTTONUP) &&
       startMenu.choice==StartScreen::Choice::Waiting) {
        const int hit=layout.hit(startMenu,{short(LOWORD(lp)),short(HIWORD(lp))});
        if(hit>=0 && (hit!=startMenu.selected || message==WM_LBUTTONUP)) {
            startMenu.selected=hit;
            if(message==WM_LBUTTONUP) {
                g_Audio.push(GameSound::bit(GameSound::Cue::Confirm));
                startMenu.activate(hit);
            }
            InvalidateRect(window,nullptr,FALSE);
        }
        return 0;
    }
    if(message==WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dest=BeginPaint(window,&paint);
        HDC dc=CreateCompatibleDC(dest);
        HBITMAP bitmap=CreateCompatibleBitmap(dest,bounds.right,bounds.bottom);
        auto old=SelectObject(dc,bitmap);
        StartScreen::paint(dc,layout,startMenu,*g_Artwork,g_Audio.label());
        BitBlt(dest,0,0,bounds.right,bounds.bottom,dc,0,0,SRCCOPY);
        SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
        EndPaint(window,&paint);
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

void SizeStartPanel(GLFWwindow* window,int,int)
{
    RECT r;
    GetClientRect(glfwGetWin32Window(window),&r);
    SetWindowPos(startPanel,HWND_TOP,0,0,r.right,r.bottom,SWP_NOACTIVATE);
    InvalidateRect(startPanel,nullptr,FALSE);
}

void StartKey(GLFWwindow*,int key,int,int action,int mods)
{
    if(action!=GLFW_PRESS || startMenu.choice!=StartScreen::Choice::Waiting) return;
    switch(key) {
        case GLFW_KEY_LEFT: SelectTitleSave(-1);break;
        case GLFW_KEY_RIGHT: SelectTitleSave(1);break;
        case GLFW_KEY_F9: startMenu.resumeSlot((mods & GLFW_MOD_SHIFT)!=0);break;
        case GLFW_KEY_F3: g_Audio.cycle();Session::Settings(true);break;
        case GLFW_KEY_UP: case GLFW_KEY_W: startMenu.move(-1);break;
        case GLFW_KEY_DOWN: case GLFW_KEY_S: startMenu.move(1);break;
        case GLFW_KEY_ESCAPE: startMenu.back();break;
        case GLFW_KEY_SPACE: case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER:
            startMenu.activate(startMenu.selected);break;
        default:return;
    }
    g_Audio.push(GameSound::bit(key==GLFW_KEY_ENTER || key==GLFW_KEY_KP_ENTER || key==GLFW_KEY_SPACE
        ?GameSound::Cue::Confirm:GameSound::Cue::Select));
    InvalidateRect(startPanel,nullptr,FALSE);
}

bool ChooseWorld(GLFWwindow* window,bool useSeed,uint32_t seed)
{
    using StartScreen::Choice;
    const auto save=PersonalSavePath();
    const int recent=Session::Newest(0,5);
    auto exists=[](const std::wstring& path) {
        const DWORD attributes=GetFileAttributesW(path.c_str());
        return attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&FILE_ATTRIBUTE_DIRECTORY);
    };
    startMenu.setSlots(Session::Stamp(recent)!=0,!save.empty() && exists(save+L".rest"));
    startMenu.slot=recent;
    SelectTitleSave(0);
    WNDCLASSW wc={};
    wc.lpfnWndProc=StartPanelProc;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"ReascendStart";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc)) return false;
    startPanel=CreateWindowExW(0,wc.lpszClassName,L"",WS_CHILD|WS_VISIBLE,0,0,1,1,
        glfwGetWin32Window(window),nullptr,wc.hInstance,nullptr);
    if(!startPanel) return false;
    glfwSetKeyCallback(window,StartKey);
    glfwSetFramebufferSizeCallback(window,SizeStartPanel);
    glfwShowWindow(window);
    g_Audio.focus(glfwGetWindowAttrib(window,GLFW_FOCUSED)==GLFW_TRUE);
    SizeStartPanel(window,0,0);
    // Home placement needs this large mesh and its collision layout even on
    // load. Both caches use call_once. The title remains responsive during I/O.
    std::future<void> home;
    try {
        home=std::async(std::launch::async,[] { BuildingInterior::Get(0); });
    } catch(const std::system_error&) {
        // The ordinary world loader can still populate the cache.
    }
    for(;;) {
        while(!glfwWindowShouldClose(window) && startMenu.choice==Choice::Waiting) glfwWaitEvents();
        if(glfwWindowShouldClose(window) || startMenu.choice==Choice::Exit) return false;
        RedrawWindow(startPanel,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
        // World construction is CPU-only. Keep event dispatch and GL on this thread.
        const bool resume=startMenu.choice==Choice::Resume;
        const auto slot=startMenu.useRest?save+L".rest":Session::Path(startMenu.slot);
        if(resume && !startMenu.useRest && startMenu.slot<3) Session::active=startMenu.slot;
        auto pending=std::async(std::launch::async,[=]() {
            if(resume) return PrototypeWorld::LoadGame(slot,g_Renderer,1280,720);
            auto world=useSeed?std::make_unique<PrototypeWorld>(g_Renderer,1280,720,seed):
                std::make_unique<PrototypeWorld>(g_Renderer,1280,720);
            world->StartAtHome();
            return world;
        });
        g_Renderer->WarmSceneAssets(!resume);
        while(pending.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready) {
            glfwWaitEventsTimeout(.05);
            if(glfwWindowShouldClose(window)) return false;
        }
        auto world=pending.get();
        if(world) {g_World=world.release();break;}
        startMenu.loadFailed();
        InvalidateRect(startPanel,nullptr,FALSE);
    }
    glfwSetFramebufferSizeCallback(window,nullptr);
    glfwSetKeyCallback(window,nullptr);
    return true;
}
}

int EquipmentHeight(float scale)
{
    const bool detail=!g_NearbyAction.empty() || g_EquipmentText.find(L'\n')!=std::wstring::npos;
    return int(std::lround((detail?GameLayout::EquipmentHeight:GameLayout::EquipmentBase)*scale));
}

void LayoutHudWindows()
{
    const auto layout=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_InspectionVisible);
    g_UiScale=layout.scale;
    const HWND windows[]={g_StatusWindow,g_EquipmentWindow,g_DialogueWindow};
    GameLayout::Rect rects[]={layout.status,layout.equipment,DialogueBounds(layout)};
    // Keep the buttons and minimap fixed while the optional action row appears.
    rects[1].height=EquipmentHeight(g_UiScale);
    if(g_ActionWindow) {
        const auto& equipment=layout.equipment;
        const int menuTop=equipment.y+equipment.height+int(std::lround(8*g_UiScale));
        SetWindowPos(g_ActionWindow,nullptr,equipment.x,menuTop,equipment.width,
            (std::max)(1,int(std::lround(GameLayout::MenuHeight*g_UiScale))),SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(g_ActionWindow,nullptr,FALSE);
    }
    if(g_GuideWindow) {
        const int y=layout.status.y+layout.status.height+int(std::lround(8*g_UiScale));
        SetWindowPos(g_GuideWindow,nullptr,layout.status.x,y,int(std::lround(294*g_UiScale)),
            int(std::lround(90*g_UiScale)),SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(g_GuideWindow,nullptr,FALSE);
    }
    if(g_MiniWindow) {
        const auto& e=layout.equipment;
        const int w=int(std::lround(224*g_UiScale));
        SetWindowPos(g_MiniWindow,nullptr,e.x+e.width-w,e.y+e.height+int(std::lround(8*g_UiScale)),w,
            int(std::lround(184*g_UiScale)),SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(g_MiniWindow,nullptr,FALSE);
    }
    for(int i=0;i<3;++i) if(windows[i]) {
        const auto& r=rects[i];
        SetWindowPos(windows[i],nullptr,r.x,r.y,r.width,r.height,SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(windows[i],nullptr,FALSE);
    }
}
void ResizeGame(int width,int height)
{
    if(width<=0 || height<=0) return;
    g_WindowWidth=width;g_WindowHeight=height;
    const float zoom=WorldContent::SceneZoom(width,height,g_ZoomLevel);
    g_ViewWidth=(std::max)(1,int(std::lround(width/zoom)));
    g_ViewHeight=(std::max)(1,int(std::lround(height/zoom)));
    if(g_Renderer) {
        g_Renderer->Resize(width,height);
        g_Renderer->SetViewZoom(zoom);
    }
    if(g_World) g_World->Resize(g_ViewWidth,g_ViewHeight);
    LayoutHudWindows();
}

void DrawInspectionPanel(HDC dc)
{
    std::array<std::wstring,7> values;
    size_t start=0;
    for(size_t i=0;i<values.size();++i)
    {
        const size_t end=g_VisibleDialogue.find(L'\n',start);
        const auto line=g_VisibleDialogue.substr(start,end==std::wstring::npos?end:end-start);
        const size_t label=line.find(L"] ");
        values[i]=label==std::wstring::npos?line:line.substr(label+2);
        if(end==std::wstring::npos) break;
        start=end+1;
    }
    const wchar_t* labels[]={L"[건물]",L"[유형]",L"[위치]",L"[자원]",L"[지식]",L"[자료]",L"[행동]"};
    const float width=float(g_WindowWidth-2*GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,true).dialogue.x);
    const float columns=width/g_UiScale/1100.f;
    const int xs[]={18,int(508*columns),18,int(508*columns),int(858*columns),int(858*columns),18};
    const int ys[]={8,8,78,78,8,78,148};
    const int rights[]={int(488*columns),int(838*columns),int(488*columns),int(838*columns),int(1082*columns),int(1082*columns),int(1082*columns)};
    for(int i=0;i<7;++i)
    {
        const int right=rights[i];
        if(i==6)
        {
            SelectObject(dc,g_DetailFont); SetTextColor(dc,RGB(183,202,202));
            RECT footer={18,148,rights[6],172};
            const std::wstring text=std::wstring(labels[i])+L" "+values[i]+L" · Esc 닫기";
            DrawTextW(dc,text.c_str(),-1,&footer,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
            continue;
        }
        SelectObject(dc,g_LabelFont); SetTextColor(dc,RGB(137,164,170));
        RECT label={xs[i],ys[i],right,ys[i]+18};
        DrawTextW(dc,labels[i],-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,i==0?g_TitleFont:g_DetailFont);
        SetTextColor(dc,i==0?RGB(239,224,181):RGB(220,230,227));
        RECT value={xs[i],ys[i]+18,right,ys[i]+18+(i==0?52:44)};
        DrawTextW(dc,values[i].c_str(),-1,&value,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
    }
}

RECT BagCell(int slot,int width) {
    const int x=12+slot%2*((width-24)/2),y=35+slot/2*55;
    return {x,y,x+(width-24)/2-4,y+52};
}

RECT BackpackButton(int width) {
    return {width-365,4,width-206,32};
}

RECT BagFilterButton() {return {12,4,98,32};}
RECT BagCraftButton(int width) { return {width-478,4,width-369,32}; }
RECT PanelNextButton(int width) { return {width-200,6,width-100,32}; }
RECT PanelCloseButton(int width) { return {width-96,6,width-12,32}; }
RECT FavoriteCraftButton(int width) { return {width-376,6,width-204,32}; }
RECT CraftRow(int width,int slot,bool star)
{
    const int top=36+slot*38;
    return star?RECT{width-58,top,width-12,top+34}:RECT{12,top,width-62,top+34};
}

// Inventory, recipes and barter share the same item gutter and emphasis.
void DrawItemRow(HDC dc,RECT area,int item,bool selected,bool caution=false)
{
    const auto shade=selected?RGB(35,63,62):RGB(32,43,48);
    const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto previous=SetDCBrushColor(dc,shade);
    FillRect(dc,&area,brush);
    if(selected || caution) {
        RECT edge=area;edge.right=edge.left+3;
        SetDCBrushColor(dc,caution?RGB(238,185,118):RGB(148,230,206));
        FillRect(dc,&edge,brush);
    }
    SetDCBrushColor(dc,previous);
    const int size=(std::min)(46,int(area.bottom-area.top)-4);
    g_Artwork->DrawItem(dc,item,area.left+6,area.top+(area.bottom-area.top-size)/2,size);
}

void DrawCraftPanel(HDC dc,int width)
{
    SelectObject(dc,g_DetailFont);
    const auto label=L"제작 "+std::to_wstring(g_World->CraftPage()+1)+L"/"+
        std::to_wstring((PrototypeWorld::HouseholdRecipeCount()+2)/3)+L"    ! 부족   ◇ 도구   ★ 즐겨찾기";
    RECT title{14,5,width-380,32};
    SetTextColor(dc,RGB(195,216,206));
    DrawTextW(dc,label.c_str(),-1,&title,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    const int favorite=g_World->FavoriteCraftItem();
    const std::wstring action=favorite<0?L"★ 즐겨찾기 없음":std::wstring(L"4  ★ ")+ItemArt::Name(favorite);
    DrawActionButton(dc,FavoriteCraftButton(width),action.c_str(),favorite>=0);
    DrawActionButton(dc,PanelNextButton(width),L"다음 Space");
    DrawActionButton(dc,PanelCloseButton(width),L"닫기 Esc");
    const auto& rows=g_World->RecipeRows();
    for(int slot=0;slot<3;++slot) {
        const auto& row=rows[slot];
        if(row.item<0) continue;
        RECT rect=CraftRow(width,slot,false);
        DrawItemRow(dc,rect,row.item,row.ready,!row.ready);
        rect.left+=46;rect.right-=72;
        SetTextColor(dc,row.ready?RGB(237,244,232):RGB(203,205,193));
        DrawTextW(dc,row.caption.c_str(),-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        rect.left=rect.right;rect.right+=68;
        SetTextColor(dc,row.ready?RGB(158,247,211):RGB(238,185,118));
        DrawTextW(dc,row.ready?L"제작":L"조건 확인",-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        DrawActionButton(dc,CraftRow(width,slot,true),row.favorite?L"★":L"☆",row.favorite);
    }
}

void ClickCraftPanel(int width,POINT point)
{
    if(g_VisibleDialogue!=g_World->GetDialogueText()) return;
    const auto hit=[&](RECT r){return PtInRect(&r,point)!=0;};
    if(hit(PanelNextButton(width))) {g_World->CycleCrafting();return;}
    if(hit(PanelCloseButton(width))) {g_World->DismissDialogue();return;}
    if(hit(FavoriteCraftButton(width))) {g_World->SelectRecipe(3);return;}
    for(int slot=0;slot<3;++slot) {
        if(hit(CraftRow(width,slot,true))) {g_World->SelectRecipe(slot,true);return;}
        if(hit(CraftRow(width,slot,false))) {g_World->SelectRecipe(slot);return;}
    }
}

// WM_PAINT and clicks share these logical coordinates at every DPI.
COLORREF PlaceColor(PrototypeWorld::MapKind kind)
{
    switch(kind) {
        case PrototypeWorld::Residence: return RGB(255,204,111);
        case PrototypeWorld::Neighbor: return RGB(207,174,255);
        case PrototypeWorld::WaterSource: return RGB(102,206,255);
        case PrototypeWorld::Shuttle: return RGB(60,240,231);
        case PrototypeWorld::Survey: return RGB(129,235,189);
        default: return RGB(195,207,200);
    }
}

void HudLabel(HDC dc,RECT bounds,const std::wstring& text,COLORREF ink,HFONT font,UINT align=DT_LEFT)
{
    SelectObject(dc,font);SetTextColor(dc,ink);
    DrawTextW(dc,text.c_str(),-1,&bounds,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

std::wstring ClockText(int minute)
{
    const int h=minute/60,m=minute%60;
    return (h<10?L"0":L"")+std::to_wstring(h)+L":"+(m<10?L"0":L"")+std::to_wstring(m);
}

void DrawMiniMap(HDC dc)
{
    using M=PrototypeWorld::MiniMap;
    const auto& m=g_World->LocalMap();
    if(m.pixels.empty()) return;
    const auto sky=g_World->CurrentWeather();
    const auto& c=sky.calendar;
    const int minute=int(DayLighting::WorldHour(g_World->WorldSeconds())*60);
    const wchar_t* weather=sky.snow>.03f?L"눈":sky.rain>.03f?L"비":sky.cloud>.4f?L"흐림":L"맑음";
    HudLabel(dc,{12,4,126,33},std::wstring(c.Name())+L" "+std::to_wstring(c.seasonDay)+L"일",RGB(145,225,199),g_TitleFont);
    HudLabel(dc,{105,4,212,33},ClockText(minute)+L"  "+weather,RGB(237,242,233),g_DetailFont,DT_RIGHT);
    BITMAPINFO info{};auto& h=info.bmiHeader;
    h.biSize=sizeof(h);h.biWidth=M::Width;h.biHeight=-M::Height;h.biPlanes=1;h.biBitCount=32;
    StretchDIBits(dc,12,36,M::Width,M::Height,0,0,M::Width,M::Height,m.pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
    const int cx=12+M::Width/2,cy=36+M::Height/2;
    auto pen=SelectObject(dc,GetStockObject(DC_PEN)),brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    const auto mark=[&](const PrototypeWorld::MapPlace& p,bool destination) {
        const float dx=p.x-m.x,dy=p.y-m.y;
        const float u=(dx-dy)*m.scale,v=-(dx+dy)*m.scale;
        const float ratio=fmaxf(1.f,fmaxf(fabsf(u)/92.f,fabsf(v)/49.f));
        if(!destination && ratio>1.f) return;
        const int x=cx+int(std::lround(u/ratio)),y=cy+int(std::lround(v/ratio));
        SetDCPenColor(dc,RGB(13,29,32));SetDCBrushColor(dc,PlaceColor(p.kind));
        if(destination) {
            SetDCPenColor(dc,RGB(255,223,144));
            for(int j=1;j<=6;++j) {
                MoveToEx(dc,cx+(x-cx)*(2*j-1)/13,cy+(y-cy)*(2*j-1)/13,nullptr);
                LineTo(dc,cx+(x-cx)*2*j/13,cy+(y-cy)*2*j/13);
            }
            POINT diamond[]={{x,y-7},{x+7,y},{x,y+7},{x-7,y}};
            Polygon(dc,diamond,4);
        } else if(p.kind==PrototypeWorld::Shuttle) {
            RoundRect(dc,x-7,y-4,x+8,y+5,5,5);
            SetDCBrushColor(dc,RGB(18,60,69));Rectangle(dc,x-4,y-2,x+5,y+2);
        } else if(p.kind==PrototypeWorld::Residence || p.kind==PrototypeWorld::Neighbor) {
            POINT house[]={{x-6,y},{x,y-6},{x+6,y},{x+5,y+5},{x-5,y+5}};
            Polygon(dc,house,5);
        } else Ellipse(dc,x-4,y-4,x+5,y+5);
    };
    for(auto it=m.places.rbegin();it!=m.places.rend();++it) mark(*it,false);
    const auto& destination=g_World->Destination();
    if(!destination.name.empty()) mark(destination,true);
    SetDCBrushColor(dc,RGB(246,252,248));SetDCPenColor(dc,RGB(13,37,38));
    Ellipse(dc,cx-4,cy-4,cx+5,cy+5);
    SelectObject(dc,pen);SelectObject(dc,brush);
    HudLabel(dc,{12,152,148,180},destination.name.empty()?L"생활권 지도":destination.name,RGB(234,238,231),g_LabelFont);
    HudLabel(dc,{145,152,212,180},L"M",RGB(155,205,193),g_LabelFont,DT_RIGHT);
}

const wchar_t* const vitalLabels[]={L"체력",L"기력",L"수분",L"오염",L"포만",L"피로"};
const COLORREF vitalColors[]={RGB(230,126,104),RGB(105,209,174),RGB(116,194,246),RGB(224,182,101),RGB(174,208,121),RGB(194,167,226)};

void VitalsPanel(HDC dc,int width)
{
    const auto& log=g_World->VitalLog();
    const auto current=g_World->GetHudValues();
    const float time=g_World->WorldSeconds();
    const auto calendar=DayLighting::CalendarAt(time);
    const float hour=DayLighting::WorldStartHour+time/DayLighting::SecondsPerHour;
    const auto white=RGB(235,242,237),muted=RGB(163,189,188);
    DrawActionButton(dc,{width-114,9,width-14,39},L"닫기 Esc");
    HudLabel(dc,{18,8,290,40},L"생존 기록    /    최근 24시간",RGB(149,232,204),g_TitleFont);
    const auto date=std::to_wstring(calendar.year)+L"년차  "+calendar.Name()+L" "+std::to_wstring(calendar.seasonDay)+L"일    "+
        ClockText(int(DayLighting::WorldHour(time)*60))+L"     일출 "+ClockText(int(calendar.sunrise*60))+L"   일몰 "+ClockText(int(calendar.sunset*60));
    HudLabel(dc,{292,8,width-132,40},date,muted,g_LabelFont,DT_RIGHT);
    const int l=196,r=width-32;
    const auto x=[&](float at){return r-int((r-l)*DayLighting::Clamp((hour-at)/24.f));};
    auto old=SelectObject(dc,GetStockObject(DC_PEN));
    for(int j=0;j<=4;++j) {
        const int pos=x(hour-j*6);
        HudLabel(dc,{pos-37,45,pos+37,69},j?std::to_wstring(j*6)+L"시간 전":L"지금",muted,g_LabelFont,DT_CENTER);
        SetDCPenColor(dc,RGB(49,68,71));MoveToEx(dc,pos,72,nullptr);LineTo(dc,pos,354);
    }
    for(int i=0;i<6;++i) {
        const int top=72+i*48;
        const auto ink=vitalColors[i];
        HudLabel(dc,{18,top,80,top+40},vitalLabels[i],ink,g_UiFont);
        HudLabel(dc,{75,top,116,top+40},std::to_wstring(current[i]),white,g_TitleFont,DT_RIGHT);
        if(!log.empty()) {
            const int diff=current[i]-log.front().values[i];
            HudLabel(dc,{117,top,173,top+40},(diff>0?L"+":L"")+std::to_wstring(diff),muted,g_LabelFont,DT_RIGHT);
        }
        const auto y=[&](int value){return top+37-34*value/100;};
        SetDCPenColor(dc,RGB(52,72,74));MoveToEx(dc,l,top+40,nullptr);LineTo(dc,r,top+40);
        SetDCPenColor(dc,ink);MoveToEx(dc,r,y(current[i]),nullptr);
        for(auto it=log.rbegin();it!=log.rend();++it) LineTo(dc,x(float(it->hour)),y(it->values[i]));
        RECT dot={r-3,y(current[i])-3,r+4,y(current[i])+4};
        SetDCBrushColor(dc,ink);FillRect(dc,&dot,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    SelectObject(dc,old);
    HudLabel(dc,{18,364,width-12,389},L"기력 회복 한도  "+std::to_wstring(int(g_World->StaminaLimit()))+
        L"    ·    수분과 포만, 체력이 낮거나 피로가 쌓이면 회복 한도가 낮아집니다.",white,g_DetailFont);
    HudLabel(dc,{18,389,width-12,415},L"매시간 자동 기록    /    증감은 가장 오래된 기록 기준입니다. 수분이나 포만이 바닥나면 체력이 줄어듭니다.",muted,g_LabelFont);
}

namespace {
using MapImage=PrototypeWorld::StreetMap;
RECT MapBounds(int width,bool transit)
{
    if(transit) return {14,103,width*55/100-4,368};
    const int end=width/2-12,w=(std::min)(end-14,MapImage::Width);
    const int x=14+(end-14-w)/2;
    return {x,48,x+w,48+MapImage::Height};
}

// GDI and mouse input must sample the exact same texel, even at non-integral UI scales.
int MapSample(int screen,int span,int resolution)
{
    return ((2*screen+1)*resolution)/(2*span);
}
int hoveredBuilding=-1;

std::wstring MapHoverLabel(const MapImage& m,const wchar_t* fallback)
{
    if(hoveredBuilding<0) return fallback;
    for(const auto& p:m.records) if(p.site==hoveredBuilding) return p.name+L"  ·  클릭해 핀 찍기";
    return L"미확인 건물  ·  클릭해 핀 찍기";
}

void PaintMap(HDC dc,RECT area,const MapImage& m)
{
    POINT corners[]={{area.left,area.top},{area.right,area.bottom}};
    LPtoDP(dc,corners,2);
    const int w=corners[1].x-corners[0].x,h=corners[1].y-corners[0].y;
    if(w<=0 || h<=0 || m.pixels.empty()) return;
    static std::vector<unsigned> image;
    static std::vector<int> columns;
    image.resize(w*h);
    if(int(columns.size())!=w) {
        columns.resize(w);
        for(int x=0;x<w;++x) columns[x]=MapSample(x,w,MapImage::Width);
    }
    for(int y=0;y<h;++y) {
        const int base=MapSample(y,h,MapImage::Height)*MapImage::Width;
        auto* dst=image.data()+y*w;
        for(int x=0;x<w;++x) {
            const int at=base+columns[x];
            const unsigned fill=m.pixels[at];
            dst[x]=hoveredBuilding>=0 && m.buildingAt[at]==hoveredBuilding ?
                ((fill&0xfefefe)>>1)+0x497f73:fill;
        }
    }
    BITMAPINFO info{};
    auto& b=info.bmiHeader;
    b.biSize=sizeof(b);b.biWidth=w;b.biHeight=-h;
    b.biPlanes=1;b.biBitCount=32;b.biCompression=BI_RGB;
    const int saved=SaveDC(dc);
    SetMapMode(dc,MM_TEXT);
    SetDIBitsToDevice(dc,corners[0].x,corners[0].y,w,h,0,0,0,h,image.data(),&info,DIB_RGB_COLORS);
    RestoreDC(dc,saved);
}

struct MapTransform {
    RECT bounds{};
    int logicalWidth=0,logicalHeight=0;
    RECT client{};
    explicit MapTransform(HWND window) {
        GetClientRect(window,&client);
        logicalWidth=(std::max)(1,int(std::lround(client.right/g_UiScale)));
        logicalHeight=(std::max)(1,int(std::lround(client.bottom/g_UiScale)));
        bounds=MapBounds(logicalWidth,g_World->TransitOpen());
        bounds.left=MulDiv(bounds.left,client.right,logicalWidth);
        bounds.right=MulDiv(bounds.right,client.right,logicalWidth);
        bounds.top=MulDiv(bounds.top,client.bottom,logicalHeight);
        bounds.bottom=MulDiv(bounds.bottom,client.bottom,logicalHeight);
    }
    int width() const {return bounds.right-bounds.left;}
    int height() const {return bounds.bottom-bounds.top;}
    POINT sample(POINT p) const {
        return {MapSample(p.x-bounds.left,width(),MapImage::Width),
                MapSample(p.y-bounds.top,height(),MapImage::Height)};
    }
    POINT logical(POINT p) const {
        return {MapSample(p.x,client.right,logicalWidth),MapSample(p.y,client.bottom,logicalHeight)};
    }
};
void MapHover(HWND window,int site)
{
    if(hoveredBuilding==site) return;
    hoveredBuilding=site;
    if(site>=0) {
        TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,window,0};
        TrackMouseEvent(&leave);
    }
    InvalidateRect(window,nullptr,FALSE);
}

void MapHoverAt(HWND window,const MapTransform& view,POINT p)
{
    const auto& m=g_World->MapView();
    if(!PtInRect(&view.bounds,p) || m.buildingAt.empty()) {MapHover(window,-1);return;}
    const auto sample=view.sample(p);
    MapHover(window,m.buildingAt[sample.y*MapImage::Width+sample.x]);
}

void SelectMapPixel(POINT pixel)
{
    g_World->SelectMapPoint((pixel.x+.5f)/MapImage::Width,(pixel.y+.5f)/MapImage::Height);
}
}

void StreetMapPanel(HDC dc,int width,const POINT* hit=nullptr,const POINT* pixel=nullptr)
{
    using Map=PrototypeWorld::StreetMap;
    const auto& m=g_World->MapView();
    const auto mapArea=MapBounds(width,false);
    const int x=width/2-12,top=mapArea.top,left=mapArea.left,size=mapArea.right-left;
    const auto button=[&](RECT r,const wchar_t* name) {
        if(dc) DrawActionButton(dc,r,name);
        return hit && PtInRect(&r,*hit);
    };
    if(button({width-114,9,width-14,39},L"닫기 Esc")) {g_World->DismissDialogue();return;}
    if(button({width-254,9,width-122,39},L"안내 해제")) {g_World->SelectMapPlace(-1);return;}
    if(button({width-224,381,width-123,413},L"이전")) {g_World->ChangeMapPage(-1);return;}
    if(button({width-115,381,width-14,413},L"다음")) {g_World->ChangeMapPage(1);return;}
    const auto label=[&](RECT r,const std::wstring& s,COLORREF color,HFONT font,UINT align=DT_LEFT) {
        SelectObject(dc,font);
        SetTextColor(dc,color);
        DrawTextW(dc,s.c_str(),-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    };
    const COLORREF green=RGB(139,235,208),muted=RGB(170,198,198),gold=RGB(250,201,122);
    if(button({left,378,left+91,413},L"내 위치")) {g_World->CenterMap();return;}
    const auto player=g_World->GetFrameProfilePositions();
    const float px=player[0]-m.x,py=player[1]-m.y;
    const int cx=left+size/2+int(std::lround((px-py)*m.tileScale*size/Map::Width));
    const int cy=top+Map::Height/2-int(std::lround((px+py)*m.tileScale));
    if(dc) {
        label({14,7,width-260,41},MapHoverLabel(m,L"생활권 지도    /    건물에 핀 찍기"),green,g_TitleFont);
        PaintMap(dc,mapArea,m);
        label({left+98,378,left+size,413},L"드래그 이동   ·   휠 확대/축소",muted,g_LabelFont,DT_CENTER);
        label({x+14,377,width-230,416},std::to_wstring(m.first/Map::Rows+1)+L" / "+
            std::to_wstring((m.places.size()+Map::Rows-1)/Map::Rows),muted,g_DetailFont);
    }
    RECT tags[Map::Rows]{};
    for(int row=0;row<Map::Rows && row+m.first<int(m.places.size());++row) {
        const auto& p=m.places[m.first+row];
        const float dx=p.x-m.x,dy=p.y-m.y;
        int u=left+size/2+int(std::lround((dx-dy)*m.tileScale*size/Map::Width));
        int v=top+Map::Height/2-int(std::lround((dx+dy)*m.tileScale));
        // Keep a dragged-off marker out of the list and the rest of the HUD.
        const bool inView=PtInRect(&mapArea,POINT{u,v})!=FALSE;
        RECT tag={u-12,v-12,u+12,v+12};
        bool placed=false;
        for(int attempt=0;inView && attempt<48;++attempt) {
            const int ring=1+attempt/8;
            const float angle=.78539816f*(attempt%8);
            bool busy=std::abs(tag.left+12-cx)<25 && std::abs(tag.top+12-cy)<25;
            for(int j=0;j<row;++j)
                busy|=std::abs(tags[j].left-tag.left)<25 && std::abs(tags[j].top-tag.top)<25;
            if(!busy && tag.left>=left && tag.right<=left+size && tag.top>=top && tag.bottom<=top+Map::Height) {
                // Leave selectable roofs exposed, including those next to a numbered stop.
                for(int ty=tag.top;ty<tag.bottom && !busy;++ty) {
                    const int base=(ty-top)*Map::Width;
                    for(int tx=tag.left;tx<tag.right;++tx) {
                        if(m.buildingAt[base+MapSample(tx-left,size,Map::Width)]>=0) {busy=true;break;}
                    }
                }
                if(!busy) {placed=true;break;}
            }
            const int a=u+int(std::lround(cosf(angle)*ring*28.f)),b=v+int(std::lround(sinf(angle)*ring*28.f));
            tag={a-12,b-12,a+12,b+12};
        }
        if(!placed) tag={};
        tags[row]=tag;
        const int y=top+row*54;
        RECT entry={x+14,y,width-14,y+50};
        if(hit && (PtInRect(&entry,*hit) || PtInRect(&tag,*hit))) {g_World->SelectMapPlace(row);return;}
        if(!dc) continue;
        if(placed && (tag.left+12!=u || tag.top+12!=v)) {
            const auto old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,green);
            MoveToEx(dc,u,v,nullptr);LineTo(dc,tag.left+12,tag.top+12);SelectObject(dc,old);
        }
        const auto num=std::to_wstring(row+1);
        DrawActionButton(dc,entry,L"");
        label({x+16,y,x+56,y+50},num,PlaceColor(p.kind),g_TitleFont,DT_CENTER);
        label({x+60,y+1,width-105,y+26},p.name,PlaceColor(p.kind),g_DetailFont);
        label({x+60,y+25,width-24,y+48},p.address,muted,g_LabelFont);
        label({width-108,y+1,width-24,y+25},std::to_wstring(int(std::ceil(p.metres)))+L" m",green,g_DetailFont,DT_RIGHT);
    }
    if(pixel) SelectMapPixel(*pixel);
    if(!dc) return;
    for(int j=0;j<Map::Rows && j+m.first<int(m.places.size());++j) {
        if(IsRectEmpty(&tags[j])) continue;
        const auto ink=PlaceColor(m.places[m.first+j].kind);
        SetDCBrushColor(dc,ink);
        FillRect(dc,&tags[j],(HBRUSH)GetStockObject(DC_BRUSH));
        label(tags[j],std::to_wstring(j+1),RGB(15,29,36),g_TitleFont,DT_CENTER);
    }
    if(PtInRect(&mapArea,POINT{cx,cy})) {
        const int saved=SaveDC(dc);
        IntersectClipRect(dc,mapArea.left,mapArea.top,mapArea.right,mapArea.bottom);
        label({cx-14,cy-15,cx+14,cy+15},L"◆",gold,g_TitleFont,DT_CENTER);
        RestoreDC(dc,saved);
    }
}

void ResidentPanel(HDC dc,int width,const POINT* hit=nullptr)
{
    auto label=[&](int x,int y,int end,const std::wstring& text,COLORREF color) {
        if(!dc) return;
        RECT r={x,y,end,y+30};
        SetTextColor(dc,color);
        DrawTextW(dc,text.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    };
    auto button=[&](RECT r,const wchar_t* text,bool active=false) {
        if(dc) DrawActionButton(dc,r,text,active);
        return hit && PtInRect(&r,*hit);
    };
    const auto mint=RGB(148,230,206),paper=RGB(231,236,228),muted=RGB(146,164,172);
    if(dc) SelectObject(dc,g_DetailFont);
    const bool teaching=g_World->CanOfferTeaching() || (g_World->ExchangeOpen() && g_World->TeachingOffered());
    label(18,9,width-(teaching?305:120),g_VisibleDialogue,mint);
    if(teaching && button({width-295,9,width-116,39},g_World->TeachingOffered()?L"✓ 동력 기술 전수":L"+ 동력 기술 전수",g_World->TeachingOffered())) {
        g_World->ToggleTeachingOffer();return;
    }
    if(button({width-107,9,width-14,39},L"닫기 Esc")) {g_World->DismissDialogue();return;}
    if(!g_World->ExchangeOpen()) {
        const wchar_t* actions[]={L"1  대화",L"2  물물교환",L"3  상태·관계",L"4  응급 처치",L"5  요청품 1개 전달"};
        for(int i=0;i<5;++i) {
            int x=14+i*(width-28)/5;
            if(button({x,51,x+(width-28)/5-5,93},actions[i],i==1)) {g_World->ResidentAction(i);return;}
        }
        return;
    }
    const int column=(width-28)/2;
    for(int side=0;side<2;++side) {
        const int x=14+column*side,end=x+column-8;
        label(x+6,43,end-165,side?L"받을 물품   /   주민의 여분":L"건넬 물품   /   내 배낭",paper);
        label(end-168,43,end-115,L"재고",muted);
        label(end-73,43,end-30,L"수량",muted);
        for(int row=0;row<PrototypeWorld::TradeRows;++row) {
            const auto line=g_World->TradeLine(row,side!=0);
            const int y=78+row*35;
            if(dc) DrawItemRow(dc,{x,y-1,end,y+31},line.item,line.selected>0,!side && line.need>=7);
            std::wstring name=ItemArt::Name(line.item);
            if(!side && line.need>0) name+=line.need>=7?L"  · 시급":L"  · 필요";
            label(x+42,y,end-165,name,line.stock?(line.need && !side?mint:paper):muted);
            label(end-162,y,end-107,std::to_wstring(line.stock),muted);
            label(end-66,y,end-32,std::to_wstring(line.selected),line.selected?mint:muted);
            if(button({end-106,y,end-75,y+30},L"−",line.selected>0)) {g_World->ChangeOffer(row,side!=0,-1);return;}
            if(button({end-32,y,end,y+30},L"+",line.stock>line.selected)) {g_World->ChangeOffer(row,side!=0,1);return;}
        }
    }
    label(19,372,width-189,g_World->TradeAdvice(),mint);
    if(button({width-180,366,width-20,405},L"교환 제안  Enter",true)) g_World->ConfirmOffer();
}

// A secondary click selects an item. The existing drag targets become buttons.
int bagChoice=-1;
unsigned bagChoiceRevision=0;
int BagChoice() {
    if(bagChoiceRevision!=g_World->BagRevision() || !g_World->BagOpen()) bagChoice=-1;
    return bagChoice;
}
RECT PreviousPageButton(int width,int height) {
    return {width-236,height-31,width-126,height-6};
}
RECT InvestigationButton(int i,int height) {
    return {140+150*i,height-31,286+150*i,height-6};
}
RECT BagOption(int action,int width) {
    const int y=g_World->BagResult().empty()?147:189;
    const int size=(width-24)/5;
    return {12+action*size,y,8+(action+1)*size,y+34};
}

struct BagDrag {
    int slot=-1;
    unsigned revision=0;
    POINT start{};
    bool moving=false;
};
BagDrag bagDrag;
RECT BagDestination(int destination,int width)
{
    const int y=g_World->BagResult().empty()?147:189;
    const int cell=(width-24)/3;
    return {12+cell*destination,y,8+cell*(destination+1),y+34};
}

// Use the same logical rectangles for drawing and hit testing at every HUD scale.
struct StockSelection {
    int item=-1,side=0,count=1,limit=0;
    unsigned revision=0;
    PrototypeWorld* world=nullptr;
};
StockSelection stockChoice;

void StoragePanel(HDC dc,int width,const POINT* hit=nullptr)
{
    auto& pick=stockChoice;
    if(pick.world!=g_World || pick.revision!=g_World->BagRevision()) pick={};
    const auto mint=RGB(150,230,203),paper=RGB(235,222,189),muted=RGB(171,194,203);
    auto button=[&](RECT box,const wchar_t* label,bool active=false) {
        if(dc) {SelectObject(dc,g_LabelFont);DrawActionButton(dc,box,label,active);}
        return hit && PtInRect(&box,*hit);
    };
    if(dc) HudLabel(dc,{18,6,width-260,44},g_VisibleDialogue,paper,g_TitleFont);
    if(button({width-234,9,width-124,41},L"배낭 보기")) {g_World->ShowResources();return;}
    if(button({width-118,9,width-16,41},L"닫기")) {g_World->DismissDialogue();return;}
    for(int side=0;side<2;++side) {
        const auto& shelf=g_World->Shelf(side!=0);
        const int left=side?width/2+6:14,right=side?width-14:width/2-6;
        if(dc) {
            const std::wstring title=(side?L"보관함   ":L"배낭   ")+std::to_wstring(shelf.total)+
                (side?L"개    ·    꺼내기":L" / 120    ·    넣기");
            HudLabel(dc,{left+5,51,right-137,86},title,side?paper:mint,g_DetailFont);
            if(shelf.items.empty()) HudLabel(dc,{left,165,right,225},side?L"보관한 물품이 없습니다.":shelf.total?L"보관할 식품이 없습니다.":L"배낭이 비어 있습니다.",muted,g_DetailFont,DT_CENTER);
        }
        if(shelf.Pages()>1) {
            if(button({right-136,51,right-100,83},L"‹")) {g_World->TurnShelf(side!=0,-1);return;}
            if(dc) HudLabel(dc,{right-98,51,right-38,83},std::to_wstring(shelf.page+1)+L" / "+std::to_wstring(shelf.Pages()),muted,g_LabelFont,DT_CENTER);
            if(button({right-36,51,right,83},L"›")) {g_World->TurnShelf(side!=0,1);return;}
        }
        for(int r=0;r<PrototypeWorld::StorageShelf::Rows;++r) {
            int i=shelf.page*PrototypeWorld::StorageShelf::Rows+r;
            if(i>=int(shelf.items.size())) break;
            const auto& row=shelf.items[i];
            const int y=90+r*57;
            const RECT name={left,y,right-109,y+53};
            if(hit && PtInRect(&name,*hit)) {
                const int cap=side?(std::min)(row.count,120-g_World->Shelf(false).total):row.count;
                if(cap<=1) g_World->TransferStorage(side!=0,row.item,false);
                else pick={row.item,side,1,cap,g_World->BagRevision(),g_World};
                return;
            }
            if(dc) {
                const bool selected=pick.item==row.item && pick.side==side;
                DrawItemRow(dc,{left,y,right,y+53},row.item,side!=0 || selected,selected);
                HudLabel(dc,{left+56,y+2,right-157,y+(row.detail.empty()?51:28)},ItemArt::Name(row.item),RGB(235,241,235),g_DetailFont);
                HudLabel(dc,{left+56,y+26,right-111,y+51},row.detail,muted,g_LabelFont);
                HudLabel(dc,{right-156,y+2,right-111,y+(row.detail.empty()?51:28)},
                    std::to_wstring(row.count),paper,g_LabelFont,DT_RIGHT);
            }
            if(row.count==1 && button({right-105,y+6,right-6,y+47},side?L"1개 꺼내기":L"1개 넣기",!side)) {
                g_World->TransferStorage(side!=0,row.item,false);return;
            }
            if(row.count>1) {
                if(button({right-105,y+6,right-59,y+47},L"1개",!side)) {g_World->TransferStorage(side!=0,row.item,false);return;}
                if(button({right-55,y+6,right-6,y+47},L"전부",!side)) {g_World->TransferStorage(side!=0,row.item,true);return;}
            }
        }
    }
    if(pick.item>=0) {
        const int x=width-504;
        if(dc) {
            HudLabel(dc,{18,380,x-6,416},ItemArt::Name(pick.item),paper,g_DetailFont);
            HudLabel(dc,{x+94,380,x+198,416},std::to_wstring(pick.count)+L" / "+std::to_wstring(pick.limit),mint,g_DetailFont,DT_CENTER);
        }
        if(button({x,380,x+45,416},L"−10")) pick.count=(std::max)(1,pick.count-10);
        if(button({x+49,380,x+90,416},L"−")) pick.count=(std::max)(1,pick.count-1);
        if(button({x+201,380,x+242,416},L"+")) pick.count=(std::min)(pick.limit,pick.count+1);
        if(button({x+246,380,x+291,416},L"+10")) pick.count=(std::min)(pick.limit,pick.count+10);
        if(button({x+301,380,x+411,416},pick.side?L"꺼내기":L"넣기",true)) {
            g_World->TransferQuantity(pick.side!=0,pick.item,pick.count);
            pick={};return;
        }
        if(button({x+416,380,width-14,416},L"취소")) pick={};
    } else if(dc) {
        const auto& result=g_World->BagResult();
        HudLabel(dc,{16,380,width-16,416},result.empty()?L"물품 이름을 클릭해 수량 조절  ·  식품은 오래된 것부터 이동":result,
            result.empty()?muted:mint,g_DetailFont,DT_CENTER);
    }
}

void DrawBagPanel(HDC dc,int width)
{
    RECT title={104,6,(std::min)(width-482,width>=1030?width/3:width),32};
    SelectObject(dc,g_DetailFont);
    const auto filter=std::wstring(g_World->BagFilterName())+L"  0";
    DrawActionButton(dc,BagFilterButton(),filter.c_str(),g_World->FilteringBag());
    DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&title,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    if(width>=1030) {
        RECT hint={width/3,6,width-486,32};
        SetTextColor(dc,RGB(184,207,201));
        DrawTextW(dc,width>=1160?L"클릭 사용 · 우클릭 선택":L"우클릭 선택",-1,&hint,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    }
    const bool riding=g_World->Riding();
    if(!riding) DrawActionButton(dc,BagCraftButton(width),L"제작");
    RECT backpack=BackpackButton(width);
    const wchar_t* action=g_World->BackpackEquipped()?L"5  배낭 내려놓기":L"5  배낭 줍기";
    if(!riding) DrawActionButton(dc,backpack,action,true);
    RECT next=PanelNextButton(width),close=PanelCloseButton(width);
    DrawActionButton(dc,next,L"다음 Space");
    DrawActionButton(dc,close,L"닫기 B");
    if(!g_World->BagResult().empty()) {
        RECT bar={12,147,width-14,186};
        HBRUSH tint=CreateSolidBrush(RGB(28,65,63));
        FillRect(dc,&bar,tint);DeleteObject(tint);
        if(g_World->FeedbackItem()>=0) g_Artwork->DrawItem(dc,g_World->FeedbackItem(),18,149,35);
        bar.left=62;
        SetTextColor(dc,RGB(164,249,222));
        DrawTextW(dc,ControlHint(g_World->BagResult()).c_str(),-1,&bar,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
    const wchar_t* labels[]={L"장착 · 들기",L"개인 보관함 열기",L"바닥에 놓기"};
    const int selected=BagChoice();
    if(selected>=0) {
        const wchar_t* options[]={L"장착 · 들기",L"보관함 열기",L"위치 지정",L"수선",L"취소"};
        for(int i=0;i<5;++i) if(!riding || (i!=1 && i!=2)) DrawActionButton(dc,BagOption(i,width),options[i]);
    } else for(int i=0;i<(riding?1:3);++i)
        DrawActionButton(dc,BagDestination(i,width),labels[i],bagDrag.moving);
    const auto& items=g_World->BagItems();
    if(items.empty()) {
        RECT empty={18,55,width-16,100};
        DrawTextW(dc,g_World->FilteringBag()?L"이 분류에 물품이 없습니다.":L"배낭이 비었습니다.",-1,&empty,DT_WORDBREAK);
    }
    for(int slot=0;slot<4;++slot) {
        const int index=g_World->BagPage()*4+slot;
        if(index>=int(items.size())) break;
        const auto& entry=items[index];
        RECT cell=BagCell(slot,width);
        DrawItemRow(dc,cell,entry.item,slot==selected || (entry.item==g_World->Outfit() && entry.count>0),entry.lowCondition);
        cell.left+=57;cell.top+=4;
        std::wstring name=std::to_wstring(slot+1)+L"   "+ItemArt::Name(entry.item);
        name+=(entry.item==ItemArt::Pistol?L" · 장탄 ":L" ×")+std::to_wstring(entry.count);
        if(entry.stored) name+=L" · 보관 "+std::to_wstring(entry.stored);
        SelectObject(dc,g_DetailFont);SetTextColor(dc,RGB(232,233,222));
        DrawTextW(dc,name.c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        cell.top+=23;SelectObject(dc,g_LabelFont);SetTextColor(dc,RGB(174,202,195));
        DrawTextW(dc,ControlHint(entry.action).c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
}

#include "SessionPanel.h"

namespace {
HWND addressEdit=nullptr;
bool addressChanged=false;
constexpr COLORREF AddressBackground=RGB(34,56,63);
WNDPROC oldAddressProc=nullptr;

void LookupAddress()
{
    if(!addressEdit || !g_World || !g_World->TransitOpen()) return;
    wchar_t text[100]{};
    GetWindowTextW(addressEdit,text,ARRAYSIZE(text));
    g_World->SearchTransit(text);
    addressChanged=false;
    SetFocus(GetParent(g_DialogueWindow));
    InvalidateRect(g_DialogueWindow,nullptr,FALSE);
}

LRESULT CALLBACK AddressProc(HWND window,UINT message,WPARAM key,LPARAM data)
{
    if(message==WM_KEYDOWN && (key==VK_RETURN || key==VK_ESCAPE)) {
        if(key==VK_RETURN) LookupAddress();
        else {SetFocus(GetParent(g_DialogueWindow));if(g_World) g_World->DismissDialogue();}
        return 0;
    }
    if(message==WM_CHAR && (key==VK_RETURN || key==VK_ESCAPE)) return 0;
    return CallWindowProcW(oldAddressProc,window,message,key,data);
}

void SyncAddressEdit()
{
    if(!g_World || !g_World->TransitOpen() || g_World->MapView().choosing || Session::paused()) {
        addressChanged=false;
        if(addressEdit) {
            if(GetFocus()==addressEdit) SetFocus(GetParent(g_DialogueWindow));
            DestroyWindow(addressEdit);addressEdit=nullptr;
        }
        return;
    }
    if(!addressEdit) {
        addressEdit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
            0,0,1,1,g_DialogueWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!addressEdit) return;
        addressChanged=false;
        oldAddressProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(addressEdit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(AddressProc)));
        SendMessageW(addressEdit,EM_SETLIMITTEXT,96,0);
        SendMessageW(addressEdit,WM_SETFONT,reinterpret_cast<WPARAM>(g_DetailFont),TRUE);
        SendMessageW(addressEdit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(8,8));
        SendMessageW(addressEdit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"도로명과 건물 번호 또는 기록한 장소 이름"));
    }
    RECT r{};GetClientRect(g_DialogueWindow,&r);
    auto px=[](int v){return int(std::lround(v*g_UiScale));};
    SetWindowPos(addressEdit,HWND_TOP,px(102),px(60),r.right-px(324),px(24),SWP_NOACTIVATE);
}

void TransitPanel(HDC dc,int width,const POINT* hit=nullptr)
{
    const auto& m=g_World->MapView();
    const auto& trip=g_World->TransitPlan();
    const int split=width*55/100;
    const auto paper=RGB(235,231,209),mint=RGB(135,233,205),muted=RGB(168,193,201),gold=RGB(252,200,117);
    auto label=[&](RECT r,const std::wstring& s,COLORREF ink,HFONT font,UINT align=DT_LEFT) {
        if(dc) HudLabel(dc,r,s,ink,font,align);
    };
    auto button=[&](RECT r,const wchar_t* s,bool active=false) {
        if(dc) {SelectObject(dc,g_LabelFont);DrawActionButton(dc,r,s,active);}
        return hit && PtInRect(&r,*hit);
    };
    label({16,5,width-268,43},L"공공 자율주행차",paper,g_TitleFont);
    if(m.choosing) label({193,6,width-272,42},L"드래그 이동   ·   휠 확대/축소",muted,g_LabelFont);
    using Zoom=PrototypeWorld::MapZoom;
    if(button({width-264,9,width-134,40},m.choosing?L"기록 · 검색":L"건물 지도")) {
        if(m.choosing) g_World->SearchTransit(L"");
        else g_World->ShowTransitMap(Zoom::Fit);
        return;
    }
    if(button({width-124,9,width-14,40},L"내리기 Esc")) {g_World->DismissDialogue();return;}
    if(m.choosing) {
        label({16,50,split,77},MapHoverLabel(m,L"건물을 클릭해 핀을 찍으세요"),hoveredBuilding>=0?mint:paper,g_DetailFont);
        const int step=(split-20)/4;
        const wchar_t* types[]={L"미확인",L"기록됨",L"내 집",L"목적지"};
        const COLORREF colors[]={RGB(148,168,175),RGB(227,217,184),mint,gold};
        for(int k=0;k<4;++k) {
            const int left=16+step*k;
            if(dc) {
                RECT chip{left,83,left+10,93};
                SetDCBrushColor(dc,colors[k]);
                FillRect(dc,&chip,(HBRUSH)GetStockObject(DC_BRUSH));
            }
            label({left+16,76,left+step,99},types[k],muted,g_LabelFont);
        }
        if(!trip.destination.name.empty() && button({width-116,54,width-14,89},L"핀 해제")) {
            g_World->ClearTransitPin();return;
        }
    } else {
        label({16,53,98,90},L"주소",mint,g_LabelFont);
        if(dc) {
            RECT field{96,53,width-215,90};
            SetDCBrushColor(dc,AddressBackground);
            FillRect(dc,&field,(HBRUSH)GetStockObject(DC_BRUSH));
            field.top=field.bottom-2;
            SetDCBrushColor(dc,mint);
            FillRect(dc,&field,(HBRUSH)GetStockObject(DC_BRUSH));
        }
        if(button({width-207,53,width-124,90},L"검색",true)) {LookupAddress();return;}
        if(button({width-117,53,width-14,90},L"기록 목록")) {
            if(addressEdit) SetWindowTextW(addressEdit,L"");
            addressChanged=false;
            g_World->SearchTransit(L"");return;
        }
    }
    const int rows=PrototypeWorld::StreetMap::Rows;
    const int x=split+17;
    if(m.choosing) {
        const auto area=MapBounds(width,true);
        const int w=area.right-area.left;
        if(dc) PaintMap(dc,area,m);
        const int part=w/4;
        if(button({14,378,10+part,411},L"내 위치")) {g_World->ShowTransitMap(Zoom::Nearby);return;}
        if(button({14+part,378,10+2*part,411},L"전체")) {g_World->ShowTransitMap(Zoom::World);return;}
        if(button({14+2*part,378,10+3*part,411},L"축소")) {g_World->ShowTransitMap(Zoom::Out);return;}
        if(button({14+3*part,378,14+w,411},L"확대")) {g_World->ShowTransitMap(Zoom::In);return;}
        if(trip.destination.name.empty()) {
            label({x,224,width-14,254},L"건물 핀은 출입구로 안내합니다",mint,g_LabelFont);
            label({x,256,width-14,282},L"청록  주행 경로    흰색  하차",gold,g_LabelFont);
        }
    } else {
        for(int i=0;i<rows && m.first+i<int(m.places.size());++i) {
            const auto& p=m.places[m.first+i];
            const int y=103+45*i;
            RECT row{14,y,split-4,y+42};
            if(hit && PtInRect(&row,*hit)) {g_World->SelectTransit(i);return;}
            if(!dc) continue;
            const bool selected=!trip.destination.name.empty() && p.x==trip.destination.x && p.y==trip.destination.y;
            SetDCBrushColor(dc,selected?RGB(34,75,71):RGB(26,42,49));
            FillRect(dc,&row,(HBRUSH)GetStockObject(DC_BRUSH));
            label({17,y,49,y+42},std::to_wstring(i+1),mint,g_DetailFont,DT_CENTER);
            label({52,y,split-90,y+22},p.name,selected?mint:paper,g_LabelFont);
            label({split-90,y,split-13,y+22},std::to_wstring(int(p.metres))+L" m",muted,g_LabelFont,DT_RIGHT);
            label({52,y+20,split-12,y+42},p.address,muted,g_LabelFont);
        }
        if(button({14,379,85,411},L"이전")) {g_World->ChangeMapPage(-1);return;}
        if(button({split-76,379,split-4,411},L"다음")) {g_World->ChangeMapPage(1);return;}
        const auto pages=std::to_wstring(m.places.empty()?0:1+m.first/rows)+L" / "+std::to_wstring((m.places.size()+rows-1)/rows);
        label({85,379,split-76,411},pages,muted,g_LabelFont,DT_CENTER);
    }
    label({x,102,width-115,131},L"주행 가능  "+std::to_wstring(g_World->TransitRange())+L" m",mint,g_DetailFont);
    label({x,130,width-117,155},L"배낭 연료  "+std::to_wstring(g_World->FuelInBag())+L"개",muted,g_LabelFont);
    if(button({width-116,106,width-14,150},L"1개 주유")) {g_World->RefuelTransit();return;}
    label({x,155,width-14,182},L"연료 1개당 4 km  ·  공용 연료통",muted,g_LabelFont);
    label({x,192,width-14,218},trip.destination.name.empty()?L"목적지를 선택하세요":trip.destination.name,paper,g_DetailFont);
    label({x,220,width-14,247},trip.destination.address,muted,g_LabelFont);
    if(trip.metres>0) {
        label({x,255,width-14,283},L"차량  "+std::to_wstring(trip.metres)+L" m    도보  "+std::to_wstring(trip.walk)+L" m",mint,g_DetailFont);
    }
    if(dc && !trip.notice.empty()) {
        RECT note{x,286,width-14,350};
        SetTextColor(dc,gold);SelectObject(dc,g_LabelFont);
        DrawTextW(dc,trip.notice.c_str(),-1,&note,DT_WORDBREAK|DT_NOPREFIX);
    } else if(m.choosing && trip.metres>0) {
        label({x,288,width-14,318},trip.destination.site>=0?L"흰 점에서 하차 후 입구까지 도보":L"흰 점에서 하차 후 목적지까지 도보",muted,g_LabelFont);
        label({x,318,width-14,346},L"E  주행 중 정차 요청",muted,g_LabelFont);
    } else label({x,288,width-14,326},L"E  가까운 도로변에 정차 요청",muted,g_LabelFont);
    if(button({x,361,width-14,411},addressChanged?L"주소 검색":L"자율주행 출발",addressChanged || trip.ready)) {
        if(addressChanged) LookupAddress();
        else if(trip.ready) g_World->DepartTransit();
    }
}
}

namespace {
struct MapGesture {
    bool active=false,dragging=false;
    POINT start{},last{};
} mapGesture;

void CancelMapGesture()
{
    if(!mapGesture.active) return;
    mapGesture={};
    if(g_DialogueWindow && GetCapture()==g_DialogueWindow) ReleaseCapture();
}

void MapWheel(POINT screen,float turns)
{
    if(!g_DialogueWindow || !g_World || !g_World->MapCanvasOpen() || Session::paused()) return;
    ScreenToClient(g_DialogueWindow,&screen);
    const MapTransform view(g_DialogueWindow);
    if(!PtInRect(&view.bounds,screen)) return;
    if(mapGesture.active) mapGesture.dragging=true;
    g_World->ZoomMapAt((screen.x-view.bounds.left+.5f)/view.width(),
                       (screen.y-view.bounds.top+.5f)/view.height(),turns);
    if(!mapGesture.active) MapHoverAt(g_DialogueWindow,view,screen);
    InvalidateRect(g_DialogueWindow,nullptr,FALSE);
}

bool MapMouse(HWND window,UINT message,WPARAM buttons,LPARAM packed)
{
    if(message==WM_MOUSELEAVE || message==WM_SIZE || message==WM_SHOWWINDOW) MapHover(window,-1);
    if(message==WM_CAPTURECHANGED || message==WM_CANCELMODE || message==WM_SIZE ||
       (message==WM_SHOWWINDOW && !buttons)) {
        CancelMapGesture();return false;
    }
    if(!g_World || !g_World->MapOpen() || Session::paused()) return false;
    POINT p={short(LOWORD(packed)),short(HIWORD(packed))};
    if(message==WM_MOUSEWHEEL) {
        MapWheel(p,float(GET_WHEEL_DELTA_WPARAM(buttons))/WHEEL_DELTA);
        return true;
    }
    if(!g_World->MapCanvasOpen() ||
       (message!=WM_LBUTTONDOWN && message!=WM_LBUTTONUP && message!=WM_MOUSEMOVE)) return false;
    const MapTransform view(window);
    const bool inside=PtInRect(&view.bounds,p)!=FALSE;
    if(message==WM_LBUTTONDOWN && inside) {
        mapGesture={true,false,p,p};
        SetCapture(window);
        return true;
    }
    if(!mapGesture.active) {
        if(message==WM_MOUSEMOVE) {
            MapHoverAt(window,view,p);
            if(inside) SetCursor(LoadCursor(nullptr,hoveredBuilding>=0?IDC_HAND:IDC_CROSS));
        }
        return inside && (message==WM_LBUTTONUP || message==WM_MOUSEMOVE);
    }
    if(message==WM_MOUSEMOVE && !(buttons&MK_LBUTTON)) {CancelMapGesture();return true;}
    if(!mapGesture.dragging && (abs(p.x-mapGesture.start.x)>=4 || abs(p.y-mapGesture.start.y)>=4))
        mapGesture.dragging=true;
    if(mapGesture.dragging) {
        MapHover(window,-1);
        SetCursor(LoadCursor(nullptr,IDC_SIZEALL));
        g_World->MoveMap(float(p.x-mapGesture.last.x)/view.width(),float(p.y-mapGesture.last.y)/view.height());
        mapGesture.last=p;
        InvalidateRect(window,nullptr,FALSE);
    }
    if(message==WM_LBUTTONUP) {
        const bool click=inside && !mapGesture.dragging;
        CancelMapGesture();
        MapHover(window,-1);
        if(click) {
            const auto pixel=view.sample(p);
            const auto logical=view.logical(p);
            if(g_World->TransitOpen()) SelectMapPixel(pixel);
            else StreetMapPanel(nullptr,view.logicalWidth,&logical,&pixel);
            InvalidateRect(window,nullptr,FALSE);
        }
    }
    return true;
}
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if(message==WM_ERASEBKGND) return 1;
    const bool actionMenu=window==g_ActionWindow;
    const bool equipment=window==g_EquipmentWindow;
    const bool dialogue=window==g_DialogueWindow;
    if(dialogue && MapMouse(window,message,wParam,lParam)) return 0;
    if(dialogue && addressEdit && reinterpret_cast<HWND>(lParam)==addressEdit) {
        if(message==WM_CTLCOLOREDIT) {
            HDC edit=reinterpret_cast<HDC>(wParam);
            SetTextColor(edit,RGB(230,242,238));
            SetBkColor(edit,AddressBackground);
            SetDCBrushColor(edit,AddressBackground);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        if(message==WM_COMMAND && HIWORD(wParam)==EN_CHANGE) {
            addressChanged=true;
            InvalidateRect(window,nullptr,FALSE);
            return 0;
        }
    }
    if(Session::paused() && message!=WM_PAINT) {
        if(message==WM_NCHITTEST) return HTCLIENT;
        if(message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if(message>=WM_MOUSEFIRST && message<=WM_MOUSELAST) {
            if(dialogue && message==WM_LBUTTONUP) {
                RECT area{};GetClientRect(window,&area);
                POINT p={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
                Session::Panel(nullptr,int(std::lround(area.right/g_UiScale)),&p);
                InvalidateRect(window,nullptr,FALSE);
            }
            return 0;
        }
    }
    const bool bag=dialogue && g_World && g_World->BagOpen();
    const bool craft=dialogue && g_World && g_World->CraftingOpen();
    const bool pages=dialogue && g_World && !bag && !craft && !g_InspectionVisible && !g_VisibleDialogue.empty();
    const bool clickable=actionMenu || equipment || bag || craft || pages ||
        (g_World && (window==g_GuideWindow || window==g_StatusWindow || window==g_MiniWindow || (dialogue && g_InspectionVisible)));
    if(message==WM_NCHITTEST) return clickable?HTCLIENT:HTTRANSPARENT;
    if(clickable && message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(bag && g_World->StorageOpen() && (message==WM_LBUTTONDOWN || message==WM_LBUTTONUP || message==WM_RBUTTONUP)) {
        if(message==WM_LBUTTONUP) {
            RECT area;GetClientRect(window,&area);
            POINT p={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
            StoragePanel(nullptr,int(std::lround(area.right/g_UiScale)),&p);
            InvalidateRect(window,nullptr,FALSE);
        }
        return 0;
    }
    if(bag && (message==WM_RBUTTONUP || (message==WM_LBUTTONUP && BagChoice()>=0))) {
        RECT area;GetClientRect(window,&area);
        const int width=int(std::lround(area.right/g_UiScale));
        POINT p={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        const int slot=BagChoice();
        bagChoice=-1;InvalidateRect(window,nullptr,FALSE);
        if(message==WM_RBUTTONUP) {
            for(int i=0;i<4;++i) {
                auto r=BagCell(i,width);
                if(PtInRect(&r,p) && int(g_World->BagItems().size())>g_World->BagPage()*4+i && i!=slot) {
                    bagChoice=i;bagChoiceRevision=g_World->BagRevision();
                }
            }
            return 0;
        }
        for(int i=0;i<5;++i) {
            auto r=BagOption(i,width);
            if(!PtInRect(&r,p)) continue;
            if(i==0) g_World->DragBagSlot(slot,i);
            if(i==1) g_World->OpenStorage(g_World->BagItems()[g_World->BagPage()*4+slot].item);
            if(i==2 && !g_World->Riding()) g_World->BeginPlacement(slot);
            if(i==3) g_World->RepairBagSlot(slot);
            return 0;
        }
    }
    if(clickable && message==WM_RBUTTONUP && g_World && g_World->Riding()) return 0;
    if(clickable && message==WM_RBUTTONUP) {SetActionMenu(!g_ActionMenuOpen);return 0;}
    if(dialogue && message==WM_CAPTURECHANGED) {
        bagDrag={};InvalidateRect(window,nullptr,FALSE);return 0;
    }
    if(dialogue && message==WM_MOUSEMOVE && bagDrag.slot>=0) {
        POINT point{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        if(!bagDrag.moving && std::hypot(float(point.x-bagDrag.start.x),float(point.y-bagDrag.start.y))>6.f) {
            bagDrag.moving=true;InvalidateRect(window,nullptr,FALSE);
        }
        if(bagDrag.moving) SetCursor(LoadCursor(nullptr,IDC_HAND));
        return 0;
    }
    if(bag && message==WM_LBUTTONDOWN) {
        RECT area;GetClientRect(window,&area);
        const int width=int(std::lround(area.right/g_UiScale));
        POINT point{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        for(int slot=0;slot<4;++slot) {
            auto cell=BagCell(slot,width);
            if(!PtInRect(&cell,point) || g_World->BagPage()*4+slot>=int(g_World->BagItems().size())) continue;
            bagChoice=-1;
            bagDrag={slot,g_World->BagRevision(),point,false};SetCapture(window);return 0;
        }
    }
    if(dialogue && message==WM_LBUTTONUP && bagDrag.slot>=0) {
        const auto drag=bagDrag;
        bagDrag={};ReleaseCapture();
        if(!bag || drag.revision!=g_World->BagRevision()) return 0;
        RECT area;GetClientRect(window,&area);
        const int width=int(std::lround(area.right/g_UiScale));
        POINT point{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        if(drag.moving) {
            for(int target=0;target<3;++target) {
                auto r=BagDestination(target,width);
                if(PtInRect(&r,point)) {g_World->DragBagSlot(drag.slot,target);break;}
            }
            return 0;
        }
        auto cell=BagCell(drag.slot,width);
        if(!PtInRect(&cell,point)) return 0;
    }
    if(g_World && g_World->TransitOpen() && dialogue && message==WM_SIZE) SyncAddressEdit();
    if(g_World && g_World->Riding() && !bag && message>=WM_MOUSEFIRST && message<=WM_MOUSELAST) return 0;
    if(clickable && message==WM_LBUTTONUP) {
        RECT area;GetClientRect(window,&area);
        POINT point={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        const int width=int(std::lround(area.right/g_UiScale));
        if(g_World && g_World->TransitOpen()) {
            if(dialogue) {
                TransitPanel(nullptr,width,&point);
                SyncAddressEdit();
                InvalidateRect(window,nullptr,FALSE);
            }
            return 0;
        }
        if(actionMenu) {ClickActionMenu(width,point);return 0;}
        if(window==g_GuideWindow) {g_ShowGuide=false;return 0;}
        if(window==g_StatusWindow || window==g_MiniWindow) {
            SetActionMenu(false);
            if(g_World->IsIncapacitated() || g_World->IsSleeping() || g_World->BackpackBusy()) return 0;
            if(window==g_StatusWindow) g_World->OpenVitals();
            else {g_World->OpenStreetMap();g_ShowGuide=true;}
            return 0;
        }
        if(dialogue && g_World->VitalsOpen()) {
            if(point.x>=width-114 && point.y<=40) g_World->DismissDialogue();
            return 0;
        }
        if(dialogue && g_InspectionVisible) {g_World->DismissDialogue();return 0;}
        if(equipment) {
            for(int i=0;i<ARRAYSIZE(kHudActions);++i) {
                const RECT bounds=ActionButtonRect(i,3,width,GameLayout::ActionTop);
                if(!PtInRect(&bounds,point)) continue;
                if(kHudActions[i].key==GLFW_KEY_TAB) SetActionMenu(!g_ActionMenuOpen);
                else RunMenuAction(kHudActions[i]);
                break;
            }
            return 0;
        }
        if(dialogue && g_World->MapOpen()) {StreetMapPanel(nullptr,width,&point);return 0;}
        if(dialogue && g_World->ResidentMenuOpen()) {ResidentPanel(nullptr,width,&point);return 0;}
        if(craft) {ClickCraftPanel(width,point);return 0;}
        if(pages) {
            const int height=int(std::lround(area.bottom/g_UiScale));
            if(g_World->Investigating() && g_World->Comparing()) {
                for(int i=0;i<2;++i) {
                    auto bounds=InvestigationButton(i,height);
                    if(PtInRect(&bounds,point)) {g_World->ShowInvestigation(i+1);return 0;}
                }
            }
            if(g_World->Investigating() && g_World->DialoguePage()>1) {
                auto prev=PreviousPageButton(width,height);
                if(PtInRect(&prev,point)) {g_World->PreviousInvestigationPage();return 0;}
            }
            if(g_World->HasDialoguePages() && point.y>=height-32 && point.x>=width-120) g_World->NextDialoguePage();
            else g_World->DismissDialogue();
            return 0;
        }
        const RECT storage=BagDestination(1,width);
        if(PtInRect(&storage,point)) {g_World->OpenStorage();return 0;}
        const RECT filter=BagFilterButton();
        if(PtInRect(&filter,point)) {g_World->CycleBagFilter();return 0;}
        const RECT backpack=BackpackButton(width);
        if(PtInRect(&backpack,point)) {g_World->ToggleBackpack();return 0;}
        const RECT openCraft=BagCraftButton(width),close=PanelCloseButton(width),next=PanelNextButton(width);
        if(PtInRect(&openCraft,point)) {g_World->OpenCrafting();return 0;}
        if(PtInRect(&close,point)) {g_World->DismissDialogue();return 0;}
        if(PtInRect(&next,point)) {g_World->NextDialoguePage();return 0;}
        for(int slot=0;slot<4;++slot) {
            RECT cell=BagCell(slot,width);
            if(PtInRect(&cell,point)) {
                if(GetKeyState(VK_CONTROL)&0x8000) g_World->BeginPlacement(slot);
                else if(GetKeyState(VK_SHIFT)&0x8000) g_World->DropBagSlot(slot);
                else if(GetKeyState(VK_MENU)&0x8000) g_World->HoldBagSlot(slot);
                else g_World->UseBagSlot(slot);
                break;
            }
        }
        return 0;
    }
	if(message==WM_PAINT)
	{
		PAINTSTRUCT paint;
		HDC dc=BeginPaint(window,&paint);
		RECT area; GetClientRect(window,&area);
		const int savedDc=SaveDC(dc);
		const int logicalWidth=(std::max)(1,int(std::lround(area.right/g_UiScale)));
		const int logicalHeight=(std::max)(1,int(std::lround(area.bottom/g_UiScale)));
		SetMapMode(dc,MM_ANISOTROPIC);
		SetWindowExtEx(dc,logicalWidth,logicalHeight,nullptr);
		SetViewportExtEx(dc,area.right,area.bottom,nullptr);
		area.right=logicalWidth;area.bottom=logicalHeight;
		HBRUSH background=CreateSolidBrush(RGB(15,25,31));
		FillRect(dc,&area,background); DeleteObject(background);
		HPEN pen=CreatePen(PS_SOLID,1,RGB(69,96,102));
		HGDIOBJ oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
		RoundRect(dc,1,1,area.right-1,area.bottom-1,12,12);
		SelectObject(dc,oldBrush); SelectObject(dc,oldPen); DeleteObject(pen);
		SetBkMode(dc,TRANSPARENT);
		HGDIOBJ oldFont=SelectObject(dc,g_UiFont);
		SetTextColor(dc,RGB(218,226,220));
        if(dialogue && Session::paused()) Session::Panel(dc,logicalWidth);
		else if(window==g_StatusWindow)
		{
			RECT title={14,10,210,34};
			SetTextColor(dc,RGB(141,218,201));
			DrawTextW(dc,L"생존 상태",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
            HudLabel(dc,{110,8,210,34},L"기록  F4",RGB(164,201,201),g_LabelFont,DT_RIGHT);
            SelectObject(dc,g_UiFont);
            const auto& labels=vitalLabels;
            const auto& colors=vitalColors;
			for(int i=0;i<6;++i)
			{
				const int y=38+i*30;
                RECT label={14,y+1,83,y+26},value={158,y+1,210,y+26};
                const int pct=(std::max)(0,(std::min)(100,g_StatusValues[i]));
                const bool danger=(i==3 || i==5)?pct>=80:pct<=20;
                const COLORREF ink=danger?RGB(255,145,112):colors[i];
				SetTextColor(dc,RGB(209,218,215));
				DrawTextW(dc,labels[i],-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
				SetTextColor(dc,danger?ink:RGB(240,244,241));
                const std::wstring number=std::to_wstring(pct);
				DrawTextW(dc,number.c_str(),-1,&value,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
				RECT track={70,y+10,163,y+17};
				HBRUSH brush=CreateSolidBrush(RGB(40,53,59)); FillRect(dc,&track,brush); DeleteObject(brush);
				track.right=70+93*pct/100;
				brush=CreateSolidBrush(ink); FillRect(dc,&track,brush); DeleteObject(brush);
			}
		}
        else if(window==g_MiniWindow && g_World) DrawMiniMap(dc);
        else if(window==g_GuideWindow) {
            RECT key={logicalWidth-95,6,logicalWidth-12,29};
            SelectObject(dc,g_LabelFont);
            SetTextColor(dc,RGB(168,188,193));
            DrawTextW(dc,L"F2  숨기기",-1,&key,DT_SINGLELINE|DT_RIGHT|DT_VCENTER);
            for(int row=0;row<3;++row) {
                RECT line={13,6+row*26,logicalWidth-(row==0?91:10),31+row*26};
                SelectObject(dc,row==0?g_TitleFont:row==1?g_DetailFont:g_LabelFont);
                SetTextColor(dc,row==0?RGB(141,218,201):row==1?RGB(240,244,241):RGB(180,201,203));
                DrawTextW(dc,g_Guide[row].c_str(),-1,&line,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            }
        }
		else if(equipment)
		{
            const auto nl=g_EquipmentText.find(L'\n');
            HudLabel(dc,{14,4,logicalWidth-118,32},g_EquipmentText.substr(0,nl),RGB(235,240,238),g_DetailFont);
            HudLabel(dc,{logicalWidth-117,4,logicalWidth-14,32},g_Audio.label(),RGB(166,192,193),g_LabelFont,DT_RIGHT);
            for(int i=0;i<ARRAYSIZE(kHudActions);++i)
                DrawActionButton(dc,ActionButtonRect(i,3,logicalWidth,GameLayout::ActionTop),kHudActions[i].label);
            // A hazard takes precedence. Nearby loot already has a world-space name and key.
            if(nl!=std::wstring::npos || !g_NearbyAction.empty()) {
                const bool danger=nl!=std::wstring::npos;
                HudLabel(dc,{10,70,logicalWidth-10,99},danger?g_EquipmentText.substr(nl+1):g_NearbyAction,
                    danger?RGB(255,172,122):RGB(164,249,222),g_DetailFont,DT_CENTER);
            }
		}
		else if(actionMenu) DrawActionMenu(dc,logicalWidth);
		else if(dialogue && g_World && g_World->TransitOpen()) TransitPanel(dc,logicalWidth);
        else if(dialogue && g_World && g_World->MapOpen()) StreetMapPanel(dc,logicalWidth);
        else if(dialogue && g_World && g_World->VitalsOpen()) VitalsPanel(dc,logicalWidth);
        else if(dialogue && g_World && g_World->ResidentMenuOpen()) ResidentPanel(dc,logicalWidth);
        else if(bag && g_World->StorageOpen()) StoragePanel(dc,logicalWidth);
        else if(bag) DrawBagPanel(dc,logicalWidth);
        else if(craft) DrawCraftPanel(dc,logicalWidth);
        else if(dialogue && g_World && g_World->PickupNotice()) {
            g_Artwork->DrawItem(dc,g_World->FeedbackItem(),10,8,40);
            HudLabel(dc,{60,4,logicalWidth-10,52},g_VisibleDialogue,RGB(176,242,215),g_DetailFont);
        }
		else if(g_InspectionVisible)
		{
			DrawInspectionPanel(dc);
		}
		else
		{
			RECT accent={0,12,3,area.bottom-12};
			HBRUSH brush=CreateSolidBrush(RGB(99,202,176)); FillRect(dc,&accent,brush); DeleteObject(brush);
			InflateRect(&area,-16,-10);
            if(g_World && g_World->FeedbackItem()>=0) {
                g_Artwork->DrawItem(dc,g_World->FeedbackItem(),area.left,area.top,52);
                area.left+=62;
                if(g_World->FeedbackItem()==ItemArt::Knife || g_World->FeedbackItem()==ItemArt::Pistol) {
                    SelectObject(dc,g_LabelFont);
                    SetTextColor(dc,RGB(164,249,222));
                    RECT label=area; label.bottom=label.top+21;
                    DrawTextW(dc,L"장비 획득",-1,&label,DT_SINGLELINE);
                    area.top+=22;
                    SelectObject(dc,g_UiFont);
                    SetTextColor(dc,RGB(233,240,237));
                }
            }
			DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&area,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
            if(pages && g_World->HasDialoguePages()) {
                SelectObject(dc,g_LabelFont);
                if(g_World->DialoguePageCount()>1)
                    HudLabel(dc,{14,logicalHeight-32,130,logicalHeight-6},
                        std::to_wstring(g_World->DialoguePage())+L" / "+std::to_wstring(g_World->DialoguePageCount()),
                        RGB(161,193,194),g_LabelFont);
                if(g_World->Investigating() && g_World->Comparing()) {
                    DrawActionButton(dc,InvestigationButton(0,logicalHeight),L"다른 가설");
                    DrawActionButton(dc,InvestigationButton(1,logicalHeight),L"기록 대조");
                }
                if(g_World->Investigating() && g_World->DialoguePage()>1)
                    DrawActionButton(dc,PreviousPageButton(logicalWidth,logicalHeight),L"이전");
                const RECT next={logicalWidth-120,logicalHeight-31,logicalWidth-10,logicalHeight-6};
                DrawActionButton(dc,next,g_World->LastDialoguePage()?L"닫기 Esc":L"다음 Space");
            }
		}
		SelectObject(dc,oldFont);
		RestoreDC(dc,savedDc);
		EndPaint(window,&paint);
		return 0;
	}
	return CallWindowProcW(g_OriginalDialogueWindowProc,window,message,wParam,lParam);
}

void UpdateHudWindows()
{
	if(!g_World) return;
    const int minute=int(g_World->WorldSeconds()/DayLighting::SecondsPerHour*60.f);
    static int lastMinute=-1;
    const bool tick=lastMinute!=minute;
    lastMinute=minute;
    const bool expanded=g_World->MapOpen() || g_World->VitalsOpen() || g_World->ExchangeOpen();
    if(g_MiniWindow) {
        const bool fits=g_World->GetDialogueText().empty() ||
            DialogueBounds(GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_World->IsInspectionPanel())).y>=int((18+GameLayout::EquipmentHeight+8+184+8)*g_UiScale);
        const bool visible=!expanded && fits && !g_ActionMenuOpen && !g_World->IsIncapacitated();
        const bool shown=(GetWindowLongPtrW(g_MiniWindow,GWL_STYLE)&WS_VISIBLE)!=0;
        if(visible && (g_World->UpdateMiniMap() || tick || !shown)) InvalidateRect(g_MiniWindow,nullptr,FALSE);
        if(shown!=visible) ShowWindow(g_MiniWindow,visible?SW_SHOWNA:SW_HIDE);
    }
    if(g_GuideWindow) {
        const auto layout=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_InspectionVisible);
        const bool fits=g_World->GetDialogueText().empty() ||
            layout.status.y+layout.status.height+int(std::ceil(98*g_UiScale))<=DialogueBounds(layout).y;
        bool visible=!expanded && g_ShowGuide && fits && !g_World->IsIncapacitated() && !g_World->BagOpen();
        if(visible) {
            auto next=g_World->PumpGuide();
            for(auto& part:next) part=ControlHint(part);
            const double now=glfwGetTime();
            // Distance and stock counters change frequently. Only a change of task restarts the hint.
            if(next[0]!=g_Guide[0] || g_World->GuideOngoing()) g_GuideUntil=now+9.;
            g_GuideExpired=now>=g_GuideUntil;
            visible=!g_GuideExpired;
            if(next!=g_Guide) {g_Guide=next;InvalidateRect(g_GuideWindow,nullptr,FALSE);}
        }
        const bool shown=(GetWindowLongPtrW(g_GuideWindow,GWL_STYLE)&WS_VISIBLE)!=0;
        if(shown!=visible) ShowWindow(g_GuideWindow,visible?SW_SHOWNA:SW_HIDE);
    }
	const auto values=g_World->GetHudValues();
	if(g_World->VitalsOpen() && (tick || values!=g_StatusValues)) InvalidateRect(g_DialogueWindow,nullptr,FALSE);
	if(values!=g_StatusValues) {g_StatusValues=values;InvalidateRect(g_StatusWindow,nullptr,FALSE);}
	const auto& equipment=g_World->GetEquipmentText();
    static const std::wstring noAction;
    const auto action=!g_World->Riding() && g_Renderer && g_Renderer->NearLootItem()>=0?noAction:ControlHint(g_World->RenderedPrompt());
    if(equipment!=g_EquipmentText || action!=g_NearbyAction) {
        const int previous=EquipmentHeight(g_UiScale);
        g_EquipmentText=equipment;
        g_NearbyAction=action;
        const int height=EquipmentHeight(g_UiScale);
        if(previous!=height && g_EquipmentWindow)
            SetWindowPos(g_EquipmentWindow,nullptr,0,0,int(std::lround(354*g_UiScale)),height,
                SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(g_EquipmentWindow,nullptr,FALSE);
    }

}

void SetDialogueVisibility(bool visible)
{
	const UINT positionFlags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
	// The caller invalidates the newly shown child. When hiding, let the
	// exposed parent area repaint normally without a synchronous paint.
	const UINT change=visible?(SWP_SHOWWINDOW|SWP_NOREDRAW):(SWP_HIDEWINDOW|SWP_DEFERERASE);
	if(!SetWindowPos(g_DialogueWindow,nullptr,0,0,0,0,positionFlags|change))
		ShowWindow(g_DialogueWindow,visible?SW_SHOWNA:SW_HIDE);
}

void UpdateDialogueWindow()
{
    if(!g_World || !g_World->MapCanvasOpen() || Session::paused()) {
        CancelMapGesture();
        hoveredBuilding=-1;
    }
    if(addressEdit && (!g_World || !g_World->TransitOpen() || Session::paused())) SyncAddressEdit();
    if(Session::paused()) return;
	if (g_DialogueWindow == nullptr || g_World == nullptr) return;
	const auto dialogue=ControlHint(g_World->GetDialogueText());

	if (dialogue.empty())
	{
        if(g_VisibleDialogue.empty()) return;
        g_InspectionVisible=false;
		g_VisibleDialogue.clear();
		SetDialogueVisibility(false);
		return;
	}
    const bool inspection=g_World->IsInspectionPanel();
    static unsigned drawnBagRevision=0;
    const unsigned revision=(g_World->VitalsOpen() || g_World->MapOpen() || g_World->BagOpen() || g_World->ResidentMenuOpen())?g_World->BagRevision():0;
    if(dialogue==g_VisibleDialogue && inspection==g_InspectionVisible && revision==drawnBagRevision) return;
    drawnBagRevision=revision;
	const bool wasVisible=!g_VisibleDialogue.empty();
	g_VisibleDialogue=dialogue;
	{
		g_InspectionVisible=inspection;
		const auto panel=DialogueBounds(GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,inspection));
		SetWindowPos(g_DialogueWindow,nullptr,panel.x,panel.y,panel.width,panel.height,SWP_NOZORDER|SWP_NOACTIVATE);
	}
	if(!wasVisible) SetDialogueVisibility(true);
    if(g_World->TransitOpen()) SyncAddressEdit();
	InvalidateRect(g_DialogueWindow, nullptr, FALSE);
}

void ChangeViewZoom(int direction)
{
    if(g_World && g_World->MapOpen()) {
        g_World->ZoomMapAt(.5f,.5f,float(direction));
        return;
    }
    if(g_Renderer && g_Renderer->ZoomInside(direction)) return;
    const int level=(std::max)(0,(std::min)(WorldContent::kClosestZoomLevel,g_ZoomLevel+direction));
    if(level==g_ZoomLevel) return;
    g_ZoomLevel=level;
    ResizeGame(g_WindowWidth,g_WindowHeight);
}

namespace {
void RunGameShortcut(int key, int mods)
{
    if(!g_World) return;
    if(key==GLFW_KEY_EQUAL || key==GLFW_KEY_KP_ADD) {ChangeViewZoom(1);return;}
    if(key==GLFW_KEY_MINUS || key==GLFW_KEY_KP_SUBTRACT) {ChangeViewZoom(-1);return;}
    if(g_World->TransitOpen()) {
        if(key==GLFW_KEY_ESCAPE || key==GLFW_KEY_E) g_World->DismissDialogue();
        else if(key==GLFW_KEY_M) g_World->ShowTransitMap(PrototypeWorld::MapZoom::Fit);
        else if(key==GLFW_KEY_ENTER) {
            if(addressChanged) LookupAddress();
            else g_World->DepartTransit();
        }
        else if(key>=GLFW_KEY_1 && key<=GLFW_KEY_6) g_World->SelectTransit(key-GLFW_KEY_1);
        else if(key==GLFW_KEY_LEFT || key==GLFW_KEY_RIGHT) g_World->ChangeMapPage(key==GLFW_KEY_LEFT?-1:1);
        return;
    }
    if(key==GLFW_KEY_E && !(mods&GLFW_MOD_SHIFT)) {g_World->ContextAction();return;}
    if(g_World->Riding()) {
        if(key==GLFW_KEY_B || (key==GLFW_KEY_ESCAPE && g_World->BagOpen())) {
            if(g_World->BagOpen()) g_World->DismissDialogue();
            else g_World->ShowResources();
            return;
        }
        if(g_World->BagOpen() && key==GLFW_KEY_SPACE) {g_World->NextDialoguePage();return;}
        if(g_World->BagOpen() && key==GLFW_KEY_0) {g_World->CycleBagFilter();return;}
        if(g_World->BagOpen() && key>=GLFW_KEY_1 && key<=GLFW_KEY_4) {
            const int slot=key-GLFW_KEY_1;
            if(mods&GLFW_MOD_CONTROL) g_World->RepairBagSlot(slot);
            else if(mods&GLFW_MOD_ALT) g_World->HoldBagSlot(slot);
            else if(!(mods&GLFW_MOD_SHIFT)) g_World->UseBagSlot(slot);
            return;
        }
        if(key!=GLFW_KEY_ESCAPE && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    }
    if(key==GLFW_KEY_N) {Session::Request(Session::Op::Restart);return;}
    if(key==GLFW_KEY_ESCAPE && g_World->GetDialogueText().empty() && !g_World->CraftInProgress()) {
        Session::Change(Session::View::Menu);return;
    }
    if(key==GLFW_KEY_F5 || key==GLFW_KEY_F9) {
        if(key==GLFW_KEY_F9) Session::Request(Session::Op::Load,(mods&GLFW_MOD_SHIFT)?6:Session::active);
        else {
            Session::Request(Session::Op::Save,Session::active);
            if(!Session::Stamp(Session::active)) Session::Accept();
        }
        return;
    }
    if(key==GLFW_KEY_ESCAPE && g_World->StorageOpen() && stockChoice.item>=0 &&
       stockChoice.world==g_World && stockChoice.revision==g_World->BagRevision()) {
        stockChoice={};InvalidateRect(g_DialogueWindow,nullptr,FALSE);return;
    }
    if(key==GLFW_KEY_ESCAPE && BagChoice()>=0) {bagChoice=-1;InvalidateRect(g_DialogueWindow,nullptr,FALSE);return;}
    if(key==GLFW_KEY_ESCAPE) {g_World->DismissDialogue();g_World->CancelCrafting();return;}
    if(g_World->IsIncapacitated() && key!=GLFW_KEY_ESCAPE && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
	if(key==GLFW_KEY_R && (mods & GLFW_MOD_SHIFT)) {g_World->ToggleSleep();return;}
    if(g_World->IsSleeping() && key>=GLFW_KEY_1 && key<=GLFW_KEY_3) {
        g_World->PlanSleep(key-GLFW_KEY_1+1);return;
    }
    if(g_World->IsSleeping() && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    if(g_World->BackpackBusy() && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    if(key==GLFW_KEY_M && (mods & GLFW_MOD_CONTROL)) {g_World->OpenStreetMap();g_ShowGuide=true;return;}
    if(key==GLFW_KEY_F4) {g_World->OpenVitals();return;}
    if(key==GLFW_KEY_Q || key==GLFW_KEY_E || key==GLFW_KEY_F || key==GLFW_KEY_G ||
       (key==GLFW_KEY_B && (g_World->MapOpen() || g_World->ResidentMenuOpen() || g_World->VitalsOpen())))
        g_World->DismissDialogue();
    if(g_World->ResidentMenuOpen()) {
        if(g_World->ExchangeOpen()) {
            if(key==GLFW_KEY_ENTER) g_World->ConfirmOffer();
        } else if(key==GLFW_KEY_ENTER) g_World->ResidentAction(1);
        else if(key>=GLFW_KEY_1 && key<=GLFW_KEY_5) g_World->ResidentAction(key-GLFW_KEY_1);
        return;
    }

    if(g_World->MapOpen()) {
        if(key>=GLFW_KEY_1 && key<=GLFW_KEY_6) g_World->SelectMapPlace(key-GLFW_KEY_1);
        if(key==GLFW_KEY_LEFT || key==GLFW_KEY_RIGHT) g_World->ChangeMapPage(key==GLFW_KEY_LEFT?-1:1);
        return;
    }
    if(key==GLFW_KEY_6) {g_World->ToggleFlashlight();return;}
    if(key==GLFW_KEY_B && (mods & GLFW_MOD_CONTROL)) {
        if(g_World->CraftingOpen()) g_World->DismissDialogue();
        else g_World->OpenCrafting();
        return;
    }
    if(g_World->CraftingOpen()) {
        if(key==GLFW_KEY_SPACE) {g_World->CycleCrafting();return;}
        if(key>=GLFW_KEY_1 && key<=GLFW_KEY_4) {g_World->SelectRecipe(key-GLFW_KEY_1,(mods & GLFW_MOD_SHIFT)!=0);return;}
    }
    if(g_World->StorageOpen() && ((key>=GLFW_KEY_0 && key<=GLFW_KEY_5) || key==GLFW_KEY_SPACE)) return;
	if (key == GLFW_KEY_SPACE) g_World->NextDialoguePage();
	if (key == GLFW_KEY_G) {
        if(mods & GLFW_MOD_SHIFT) g_World->DrillBedrock();
        else g_World->GatherResource();
    }
	if (key == GLFW_KEY_B) {
        if(g_World->BagOpen()) g_World->DismissDialogue();
        else g_World->ShowResources();
        return;
    }
    if(key>=GLFW_KEY_1 && key<=GLFW_KEY_3 && g_World->SelectHomeSite(key-GLFW_KEY_1,(mods & GLFW_MOD_SHIFT)!=0)) return;
    if(g_World->BagOpen() && key>=GLFW_KEY_1 && key<=GLFW_KEY_4) {
        if(mods & GLFW_MOD_CONTROL) g_World->RepairBagSlot(key-GLFW_KEY_1);
        else if(mods & GLFW_MOD_SHIFT) g_World->DropBagSlot(key-GLFW_KEY_1);
        else if(mods & GLFW_MOD_ALT) g_World->HoldBagSlot(key-GLFW_KEY_1);
        else g_World->UseBagSlot(key-GLFW_KEY_1);
        return;
    }
    if(g_World->BagOpen() && key==GLFW_KEY_0) {g_World->CycleBagFilter();return;}
    if(g_World->BagOpen() && key==GLFW_KEY_5) {g_World->ToggleBackpack();return;}
    if (key == GLFW_KEY_LEFT_CONTROL) g_World->BlockSupplyGuard();
	if (key == GLFW_KEY_V) {
        if(mods & (GLFW_MOD_SHIFT|GLFW_MOD_CONTROL|GLFW_MOD_ALT))
            g_World->InspectLocker((mods & GLFW_MOD_CONTROL)!=0,(mods & GLFW_MOD_ALT)!=0);
        else g_World->OpenStorage();
    }
    if(key==GLFW_KEY_ENTER) {
        if(mods & GLFW_MOD_CONTROL) g_World->OpenHomeLayout();
        else g_World->UseSite((mods & GLFW_MOD_SHIFT)!=0);
    }
    if (key == GLFW_KEY_F1) g_World->ShowWorkshopGuide();
    if (key == GLFW_KEY_L) {
        if(mods & GLFW_MOD_CONTROL) {g_World->ShowFieldJournal();return;}
        if(mods & GLFW_MOD_SHIFT) g_World->SelectProductionCrate();
        else g_World->CraftCropCrate();
    }
    if (key == GLFW_KEY_O) g_World->TeachCropCrate();
    if (key == GLFW_KEY_J && (mods & GLFW_MOD_SHIFT)) {
        g_World->UseCropCrate();
        return;
    }
    if (key == GLFW_KEY_T) {
        if(mods & GLFW_MOD_SHIFT) g_World->OperatePoweredWorkshop();
        else g_World->CraftGatheringTool();
    }
	if (key == GLFW_KEY_Q) g_World->InspectFacility();
	if (key == GLFW_KEY_K) g_World->StudyFacility();
    if(key==GLFW_KEY_J) {
        if(mods & GLFW_MOD_CONTROL) g_World->ShowSettlement();
        else if(mods & GLFW_MOD_ALT) g_World->ShowRequestJournal();
        else g_World->ShowJournal();
    }
	if (key == GLFW_KEY_H) {
        if(mods & (GLFW_MOD_SHIFT|GLFW_MOD_CONTROL)) g_World->ShowMemorial((mods & GLFW_MOD_CONTROL)!=0);
        else g_World->ShowLocation();
    }
	if (key == GLFW_KEY_M) {
        if(mods & GLFW_MOD_ALT) g_World->ShowCityHistory();
        else g_World->ReceiveMorse();
    }

	if (key == GLFW_KEY_E) g_World->Interact((mods & GLFW_MOD_SHIFT)!=0);
    if(key==GLFW_KEY_I) {
        if(mods & GLFW_MOD_CONTROL) g_World->OfferFirstAid();
        else if(mods & (GLFW_MOD_ALT|GLFW_MOD_SHIFT)) g_World->DealWithResident((mods & GLFW_MOD_ALT)!=0,false);
        else g_World->ShowVillage();
    }
	if (key == GLFW_KEY_Y) {
        if((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT)) g_World->DealWithResident(false,true);
        else if(mods & GLFW_MOD_ALT) g_World->ExchangeCrop(true);
        else if(mods & GLFW_MOD_CONTROL) g_World->ExchangeCrop(false);
        else g_World->HelpResident((mods & GLFW_MOD_SHIFT)!=0);
    }
	if (key == GLFW_KEY_P) g_World->PioneerKnowledge();
	if (key == GLFW_KEY_U) g_World->ShareKnowledge();

	if (key == GLFW_KEY_R) g_World->BroadcastSignal();

	if (key == GLFW_KEY_F) { if(mods & GLFW_MOD_SHIFT) g_World->EatCrop(); else g_World->CollectFocusedLoot(); }

	if (key == GLFW_KEY_Z) g_World->MeleeAttack();

	if (key == GLFW_KEY_X) g_World->RangedAttack();

	if (key == GLFW_KEY_C) g_World->Reload();
}
}

void KeyInput(GLFWwindow*, int key, int, int action, int mods)
{
    if(action!=GLFW_PRESS) return;
    if(Session::paused()) {Session::Key(key);return;}
    if(g_World && (g_World->TransitOpen() || g_World->Riding())) {RunGameShortcut(key,mods);return;}
    for(int i=0;!Session::simple && i<6;++i) if(key==Session::extras[Session::bindings[i]]) {
        key=Session::commands[i];mods=i==4?GLFW_MOD_CONTROL:0;break;
    }
    if(key==GLFW_KEY_F3) {
        g_Audio.cycle();Session::Settings(true);
        g_Audio.push(GameSound::bit(GameSound::Cue::Select));
        if(g_EquipmentWindow) InvalidateRect(g_EquipmentWindow,nullptr,FALSE);
        return;
    }
    if(key==GLFW_KEY_F2) {
        g_ShowGuide=g_GuideExpired || !g_ShowGuide;
        g_GuideExpired=false;g_GuideUntil=glfwGetTime()+9.;
        return;
    }
    if(key==GLFW_KEY_TAB) {SetActionMenu(!g_ActionMenuOpen);return;}
    if(Session::simple && key==GLFW_KEY_M && !(mods&GLFW_MOD_ALT)) {
        SetActionMenu(false);
        if(g_World->MapOpen()) g_World->DismissDialogue();
        else RunGameShortcut(GLFW_KEY_M,GLFW_MOD_CONTROL);
        return;
    }
    if(Session::simple && (key==GLFW_KEY_E || key==GLFW_KEY_B || key==GLFW_KEY_F ||
        (key>=GLFW_KEY_1 && key<=GLFW_KEY_4 && g_World->BagOpen()))) mods=0;
    if(g_ActionMenuOpen) {
        switch(key) {
        case GLFW_KEY_ESCAPE: SetActionMenu(false);return;
        case GLFW_KEY_LEFT: SelectActionGroup((g_ActionGroup+ARRAYSIZE(kActionGroups)-1)%ARRAYSIZE(kActionGroups));return;
        case GLFW_KEY_RIGHT: SelectActionGroup((g_ActionGroup+1)%ARRAYSIZE(kActionGroups));return;
        case GLFW_KEY_UP:
        case GLFW_KEY_DOWN: {
            const int count=kActionGroups[g_ActionGroup].count;
            g_ActionSelection=(g_ActionSelection+count+(key==GLFW_KEY_UP?-1:1))%count;
            InvalidateRect(g_ActionWindow,nullptr,FALSE);
            return;
        }
        case GLFW_KEY_ENTER: RunMenuAction(kActionGroups[g_ActionGroup].actions[g_ActionSelection]);return;
        default: SetActionMenu(false);break;
        }
    }
    // Menu actions still dispatch the full set. Keep accidental letter presses harmless.
    if(Session::simple && (key==GLFW_KEY_N || key==GLFW_KEY_R || key==GLFW_KEY_V ||
       key==GLFW_KEY_P || key==GLFW_KEY_U || key==GLFW_KEY_Y || key==GLFW_KEY_O ||
       key==GLFW_KEY_T || key==GLFW_KEY_L || key==GLFW_KEY_H || key==GLFW_KEY_K ||
       key==GLFW_KEY_G || key==GLFW_KEY_I || key==GLFW_KEY_J)) return;
    if(!Session::simple && key==GLFW_KEY_V && !mods && !g_World->StorageOpen() &&
       !g_World->IsIncapacitated() && !g_World->IsSleeping() && !g_World->BackpackBusy() &&
       !g_World->MapOpen() && !g_World->ResidentMenuOpen()) {
        g_World->StoreResources();return;
    }
    RunGameShortcut(key,mods);
}

// Use the centre of the same framebuffer pixel for both hover and clicks.
// HUD children may be HTTRANSPARENT, but their pixels never select the world.
bool WorldPointer(GLFWwindow* window,double& u,double& v)
{
    if(Session::paused() || !g_World || !g_Renderer ||
       !glfwGetWindowAttrib(window,GLFW_HOVERED)) return false;
    int width,height,fbWidth,fbHeight;
    glfwGetWindowSize(window,&width,&height);
    glfwGetFramebufferSize(window,&fbWidth,&fbHeight);
    if(width<=0 || height<=0 || fbWidth<=0 || fbHeight<=0) return false;
    double x,y;
    glfwGetCursorPos(window,&x,&y);
    if(x<0 || y<0 || x>=width || y>=height) return false;
    const HWND parent=glfwGetWin32Window(window);
    if(ChildWindowFromPointEx(parent,{LONG(x),LONG(y)},CWP_SKIPINVISIBLE)!=parent) return false;
    u=(int(x*fbWidth/width)+.5)/fbWidth;
    v=(int(y*fbHeight/height)+.5)/fbHeight;
    return true;
}

void MouseInput(GLFWwindow* window, int button, int action, int mods)
{
    if(Session::paused() || action!=GLFW_RELEASE || !g_World || g_World->Riding() || g_World->TransitOpen()) return;
    if(button==GLFW_MOUSE_BUTTON_RIGHT) {SetActionMenu(!g_ActionMenuOpen);return;}
    if(button!=GLFW_MOUSE_BUTTON_LEFT) return;
    if(g_ActionMenuOpen) SetActionMenu(false);
    double u,v;
    if(WorldPointer(window,u,v))
        g_World->InteractAt(float((u-.5)*g_Renderer->ViewWidth()),float((.5-v)*g_Renderer->ViewHeight()),(mods & GLFW_MOD_ALT)!=0);
}

int main(int argc, char** argv)
{
	using StartupClock=std::chrono::steady_clock;
	const auto startupBegin=StartupClock::now();
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
    uint32_t requestedSeed=0;
    bool useSeed=false;
    bool monitoring=true;
    bool launchMonitoring=true, audioEnabled=true;
    int fpsLimit=60;
    bool vsync=false;
    bool profileGpu=false;
    bool profilePresent=false;
    bool profileStages=false;
    std::string frameProfilePath;
    for(int argument=1;argument<argc;++argument)
    {
        const std::string option(argv[argument]);
        if(option.compare(0,6,"--fps=")==0) {
            const auto value=option.substr(6);
            fpsLimit=-1;
            if(value=="unlimited" || value=="0") fpsLimit=0;
            for(int rate : {30,60,90,120,144,165,240})
                if(value==std::to_string(rate)) fpsLimit=rate;
            if(fpsLimit<0) { std::cerr<<"Unsupported --fps value\n"; return 2; }
        }
        if(option.compare(0,8,"--vsync=")==0) {
            if(option=="--vsync=on") vsync=true;
            else if(option=="--vsync=off") vsync=false;
            else { std::cerr<<"Expected --vsync=on or --vsync=off\n"; return 2; }
        }
        if(option=="--no-audio") audioEnabled=false;
        if(option=="--no-monitoring") monitoring=false;
        if(option=="--no-monitoring-launch") launchMonitoring=false;
        if(option=="--profile-gpu") profileGpu=true;
        if(option=="--profile-present") profilePresent=true;
        if(option=="--profile-stages") profileStages=true;
        if(option.find("--frame-profile=")==0) frameProfilePath=option.substr(16);
        if(option.find("--seed=")!=0) continue;
        char* end=nullptr;
        errno=0;
        const unsigned long parsed=strtoul(argv[argument]+7,&end,10);
        if(errno || end==argv[argument]+7 || *end!='\0' ||
           parsed>(std::numeric_limits<uint32_t>::max)())
        {
            std::cerr<<"--seed에는 0부터 4294967295까지의 정수를 입력하세요.\n";
            return 2;
        }
        requestedSeed=static_cast<uint32_t>(parsed);
        useSeed=true;
    }
	std::ofstream frameProfile;
	if(!frameProfilePath.empty()) {
		frameProfile.open(frameProfilePath);
		if(!frameProfile) {
			std::cerr << "Could not open frame profile: " << frameProfilePath << '\n';
			return 2;
		}
	}
	GlfwWindow context(1280, 720, "RE:ASCEND", false, 80, 80, true);
	GLFWwindow* window = context.Get();
	if (!window) return 1;
	glfwSwapInterval(vsync ? 1 : 0);
	const auto windowCreated=StartupClock::now();
	glewExperimental = GL_TRUE;

	if (glewInit() != GLEW_OK || !glewIsSupported("GL_VERSION_3_3"))
	{
		std::cout << "OpenGL 3.3 환경을 초기화하지 못했습니다.\n";
		return 1;
	}

	g_Renderer = new Renderer(1280, 720, Renderer::VertexArrayState::Owned);

	if (!g_Renderer->IsInitialized())
	{
		std::cout << "렌더러를 초기화하지 못했습니다. 셰이더와 그래픽 드라이버를 확인하세요.\n";
		delete g_Renderer;
		return 1;
	}
	HWND gameWindow = glfwGetWin32Window(window);
    g_Artwork=std::make_unique<HudArtwork>(gameWindow);
    bool showTitle=frameProfilePath.empty();
    for(int i=1;i<argc;++i) {
        const std::string option(argv[i]);
        if(option=="--background-pilot" || option=="--background-reference-look" || option=="--skip-title")
            showTitle=false;
    }
    Session::Settings(false);
    if(audioEnabled && frameProfilePath.empty()) g_Audio.start();
    glfwSetWindowFocusCallback(window,[](GLFWwindow*,int focused){g_Audio.focus(!Session::paused() && focused==GLFW_TRUE);});
    if(showTitle && !ChooseWorld(window,useSeed,requestedSeed)) {
        if(startPanel) DestroyWindow(startPanel);
        g_Artwork.reset();
        delete g_Renderer;
        return glfwWindowShouldClose(window) || startMenu.choice==StartScreen::Choice::Exit?0:1;
    }
    if(!showTitle) g_World=useSeed?new PrototypeWorld(g_Renderer,1280,720,requestedSeed):
        new PrototypeWorld(g_Renderer,1280,720);
    if(!showTitle && g_World) g_World->StartAtHome();
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD|WS_CLIPCHILDREN, 90, 548, 1100, 152, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
	g_OriginalDialogueWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_DialogueWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DialogueWindowProc)));
	g_UiFont=CreateFontW(-18,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_TitleFont=CreateFontW(-18,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_DetailFont=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_LabelFont=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_StatusWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,18,18,224,224,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	g_EquipmentWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,928,18,334,180,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	SetWindowLongPtrW(g_StatusWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	SetWindowLongPtrW(g_EquipmentWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
    g_GuideWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(g_GuideWindow) SetWindowLongPtrW(g_GuideWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
    g_MiniWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(g_MiniWindow) SetWindowLongPtrW(g_MiniWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	g_ActionWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	if(g_ActionWindow) SetWindowLongPtrW(g_ActionWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));

    g_World->EnableBackgroundPrefetch();
    for(int argument=1;argument<argc;++argument) {
        const std::string option(argv[argument]);
        if(option=="--background-pilot") g_World->FocusBackgroundPilot();
        if(option=="--background-reference-look") g_World->SetBackgroundReferenceLook(true);
    }
    std::cout << "[월드 생성] 시드 " << g_World->GetWorldSeed()
              << " | N: 새 월드 | --seed=숫자: 월드 재현\n";
	glfwSetFramebufferSizeCallback(window, [](GLFWwindow*, int width, int height) {
		ResizeGame(width, height);
	});
	int width, height;
	glfwGetFramebufferSize(window, &width, &height);
	ResizeGame(width, height);
    glfwSetWindowCloseCallback(window,[](GLFWwindow* w) {
        glfwSetWindowShouldClose(w,GLFW_FALSE);
        Session::Request(Session::Op::Exit);
    });
    glfwSetKeyCallback(window, KeyInput);
	glfwSetMouseButtonCallback(window, MouseInput);
    glfwSetScrollCallback(window,[](GLFWwindow*,double,double delta) {
        if(Session::paused() || delta==0.) return;
        // On Windows the focused parent may receive the wheel instead of the HUD child.
        if(g_World && g_World->MapOpen()) {
            POINT cursor{};
            if(GetCursorPos(&cursor)) MapWheel(cursor,float(delta));
            return;
        }
        ChangeViewZoom(delta>0.?1:-1);
    });
	UpdateDialogueWindow();
	// Prepare the first playable scene while the window is still hidden.
	const auto firstFrameStart=StartupClock::now();
	g_Renderer->SetWarmNearbyModels(true);
	g_World->Render(static_cast<float>(glfwGetTime()));
	g_Renderer->SetWarmNearbyModels(false);
    UpdateHudWindows();
	glFinish();
	glfwSwapBuffers(window);
	const auto firstFrameReady=StartupClock::now();
    if(startPanel) {
        DestroyWindow(startPanel);
        startPanel=nullptr;
    } else glfwShowWindow(window);
    g_Audio.focus(glfwGetWindowAttrib(window,GLFW_FOCUSED)==GLFW_TRUE);
    g_Audio.update(g_World->SoundScene(),g_World->TakeSoundEvents());
	const auto windowShown=StartupClock::now();
	if(frameProfile.is_open()) {
		auto startupMs=[startupBegin](StartupClock::time_point t) {
			return std::chrono::duration<double,std::milli>(t-startupBegin).count();
		};
		std::cout << "[StartupProfile] window_created_ms=" << startupMs(windowCreated)
			<< " first_render_started_ms=" << startupMs(firstFrameStart)
			<< " first_frame_ready_ms=" << startupMs(firstFrameReady)
			<< " window_shown_ms=" << startupMs(windowShown) << std::endl;
	}
    if(monitoring && launchMonitoring && !LaunchGameMonitoring())
        std::cerr << "[모니터링] 자동 실행 실패. Python 3 설치와 tools/monitoring 폴더를 확인하세요.\n";
	double lastFrame = glfwGetTime();
	double nextSnapshot = lastFrame;
	std::vector<FrameSample> frameSamples;
	std::vector<StageSample> stageSamples;
	const double loopStart=lastFrame;
	const bool profiling=frameProfile.is_open();
	profilePresent=profiling && profilePresent;
	profileStages=profiling && profileStages;
	profileGpu=profiling && (profileGpu || profilePresent);
	constexpr size_t gpuQueryCount=16;
	std::array<GLuint,gpuQueryCount> gpuQueries{};
	std::array<size_t,gpuQueryCount> gpuSampleIndices{};
	std::array<GLuint,gpuQueryCount*2> backgroundGpuQueries{};
	std::array<bool,gpuQueryCount> hasBackgroundGpuQueries{};
	size_t gpuRead=0,gpuWrite=0,gpuPending=0;
	auto collectGpuTimes=[&] {
		while(gpuPending) {
			GLint available=0;
			glGetQueryObjectiv(gpuQueries[gpuRead],GL_QUERY_RESULT_AVAILABLE,&available);
			if(!available) break;
			GLuint64 elapsed=0;
			glGetQueryObjectui64v(gpuQueries[gpuRead],GL_QUERY_RESULT,&elapsed);
			const auto index=gpuSampleIndices[gpuRead];
			frameSamples[index].gpuRenderMs=elapsed/1000000.0;
			if(hasBackgroundGpuQueries[gpuRead]) {
				GLuint64 begin=0,end=0;
				glGetQueryObjectui64v(backgroundGpuQueries[gpuRead*2],GL_QUERY_RESULT,&begin);
				glGetQueryObjectui64v(backgroundGpuQueries[gpuRead*2+1],GL_QUERY_RESULT,&end);
				if(end>=begin) stageSamples[index].gpuBackgroundMs=(end-begin)/1000000.0;
			}
			gpuRead=(gpuRead+1)%gpuQueryCount;
			--gpuPending;
		}
	};
    std::future<void> profileWriter;
    auto queueRows=[&](size_t count) {
        if(profileWriter.valid()) profileWriter.get();
        std::vector<FrameSample> frames(frameSamples.begin(),frameSamples.begin()+count);
        std::vector<StageSample> stages;
        if(profileStages) {
            stages.assign(stageSamples.begin(),stageSamples.begin()+count);
            stageSamples.erase(stageSamples.begin(),stageSamples.begin()+count);
        }
        frameSamples.erase(frameSamples.begin(),frameSamples.begin()+count);
        for(size_t i=0;i<gpuPending;++i) gpuSampleIndices[(gpuRead+i)%gpuQueryCount]-=count;
        profileWriter=std::async(std::launch::async,WriteFrameProfileRows,std::ref(frameProfile),profilePresent,profileStages,std::move(frames),std::move(stages));
    };
	if(profiling) {
		frameSamples.reserve(512);
		WriteFrameProfileHeader(frameProfile,profilePresent,profileStages);
		const auto ticks=glfwGetTimerValue();
		const auto elapsedNs=std::llround((glfwGetTime()-loopStart)*1000000000.0);
		std::cout << "[OpenGL] " << glGetString(GL_RENDERER) << '\n';
		std::cout << "[FrameClock] ticks=" << ticks << " frequency=" << glfwGetTimerFrequency()
			<< " elapsed_ns=" << elapsedNs << std::endl;
	}
	if(profileGpu) {
		glGenQueries(static_cast<GLsizei>(gpuQueries.size()),gpuQueries.data());
		if(profileStages) glGenQueries(static_cast<GLsizei>(backgroundGpuQueries.size()),backgroundGpuQueries.data());
	}
	Win32EventProfile windowsProfile;
	StageSample stages;
	if(profileStages) {
		stageSamples.reserve(frameSamples.capacity());
		windowsProfile.Attach(gameWindow,g_StatusWindow,g_EquipmentWindow,nullptr,g_DialogueWindow);
		std::cout << "[StageProfile] windows=" << windowsProfile.AttachedWindows()
			<< " queue_hook=" << windowsProfile.HasQueueHook() << '\n';
	}
	GLsync previousDraw=nullptr;
	double nextIdlePoll=0.0;
	double previousSwapStart=-1;
	const auto processorId=[]() {
		PROCESSOR_NUMBER cpu{};
		GetCurrentProcessorNumberEx(&cpu);
		return (static_cast<int>(cpu.Group)<<8) | cpu.Number;
	};
	const auto fenceStatus=[](GLsync fence) {
		if(!fence) return -1;
		const GLenum status=glClientWaitSync(fence,0,0);
		if(status==GL_TIMEOUT_EXPIRED) return 0;
		return status==GL_ALREADY_SIGNALED || status==GL_CONDITION_SATISFIED ? 1 : -1;
	};
	// An absolute render deadline avoids accumulating the work time on top of each period.
    // At low presentation rates the simulation and input still wake at least every 1/60 s.
    HANDLE pacingTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_MODIFY_STATE | SYNCHRONIZE);
    if(!pacingTimer) pacingTimer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    double nextRender=lastFrame;
    int previousLimit=-1;
    const auto publishSnapshotIfDue=[&](double now) {
		if(monitoring && now>=nextSnapshot) {
			g_World->PublishMonitoringSnapshot();
			nextSnapshot=now+1.0;
		}
    };
    while (!glfwWindowShouldClose(window))
	{
        if(previousLimit>0) {
            const double wake=(std::min)(nextRender,lastFrame+1.0/60.0);
            const double remaining=wake-glfwGetTime();
            if(remaining>0) {
                LARGE_INTEGER due;
                due.QuadPart=-(std::max)(1LL,static_cast<long long>(std::ceil(remaining*10000000.0)));
                if(pacingTimer && SetWaitableTimer(pacingTimer,&due,0,nullptr,nullptr,FALSE))
                    WaitForSingleObject(pacingTimer,INFINITE);
                else Sleep(static_cast<DWORD>(std::ceil(remaining*1000.0)));
            }
        }
		const double start=profiling?glfwGetTime():0.0;
		const bool captureSample=profiling;
		const bool captureStages=captureSample && profileStages;
		if(captureStages) {
			stages.movementPoll = {};
			windowsProfile.Begin();
		}
		PollGameEvents(gameWindow,nextIdlePoll,captureStages ? &stages.movementPoll : nullptr);
		if(captureStages) stages.events=windowsProfile.End();
        if(Session::exitGame || glfwWindowShouldClose(window)) break;
        if(Session::paused()) {
            glfwWaitEventsTimeout(.05);
            lastFrame=glfwGetTime();previousLimit=-1;
            continue;
        }
		glfwGetFramebufferSize(window,&width,&height);
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED))
		{
			glfwWaitEvents();
			lastFrame = glfwGetTime();
            previousLimit=-1;
			continue;
		}
		const double now = glfwGetTime();
		const bool foreground=GetForegroundWindow()==gameWindow;
        const bool drawable=width>0 && height>0 && glfwGetWindowAttrib(window, GLFW_VISIBLE);
        const int limit=drawable && foreground ? fpsLimit : 15;
        if(limit!=previousLimit) {
            previousLimit=limit;
            nextRender=now;
        }
        const float delta = static_cast<float>((std::min)(now - lastFrame, 0.1));
		lastFrame = now;
		UpdateMovement(window,*g_World,!g_ActionMenuOpen && !g_World->MapOpen());
        const bool wake=g_World->AdvanceFrame(delta);
        if(!profiling) Session::AutoSave(wake);
        g_Audio.update(g_World->SoundScene(),g_World->TakeSoundEvents());
        if(!drawable) {
            // Only iconification pauses game time. A hidden or empty surface still runs the world.
            publishSnapshotIfDue(now);
            nextRender=now+1.0/60.0;
            continue;
        }
        if(limit && now<nextRender) continue;
        if(limit) {
            const double period=1.0/limit;
            nextRender+=period;
            if(nextRender<=now) nextRender=now+period;
        }
        const double updated=profiling?glfwGetTime():0.0;
		const bool capturePresent=captureSample && profilePresent;
		if(captureSample && profileGpu) collectGpuTimes();
		const double queriesRead=capturePresent?glfwGetTime():updated;
		const int readyAtRender=capturePresent?fenceStatus(previousDraw):-1;
		const double renderStarted=capturePresent?glfwGetTime():updated;
		const bool measureGpu=captureSample && profileGpu && gpuPending<gpuQueryCount;
		const unsigned outstanding=static_cast<unsigned>(gpuPending);
		if(measureGpu) glBeginQuery(GL_TIME_ELAPSED,gpuQueries[gpuWrite]);
		const bool measureBackground=measureGpu && captureStages && g_Renderer->HasPhotoAssets();
		if(measureBackground) g_Renderer->SetBackgroundGpuQueries(&backgroundGpuQueries[gpuWrite*2]);
		if(captureStages) g_Renderer->SetSubmissionProfile(&stages.submission);
		double u=-1,v=-1;
        WorldPointer(window,u,v);
        g_Renderer->SetPointer(u,v);
        g_World->Render(static_cast<float>(now),captureStages?&stages.world:nullptr);
		if(measureBackground) g_Renderer->SetBackgroundGpuQueries(nullptr);
		if(captureStages) {
			g_Renderer->SetSubmissionProfile(nullptr);
			stages.gpuBackgroundMs=-1.0;
			stages.backgroundTriangles=g_Renderer->WorldBackgroundStats().triangles;
			const auto models=g_Renderer->ModelStats();
			stages.modelDraws=models.models;
			stages.modelTriangles=models.triangles;
		}
		if(measureGpu) {
			glEndQuery(GL_TIME_ELAPSED);
			gpuSampleIndices[gpuWrite]=frameSamples.size();
			hasBackgroundGpuQueries[gpuWrite]=measureBackground && stages.backgroundTriangles!=0;
			gpuWrite=(gpuWrite+1)%gpuQueryCount;
			++gpuPending;
		}
		// Submit the completed frame before WGL hands the back buffer to the compositor.
		const double flushStarted=capturePresent?glfwGetTime():0.0;
		glFlush();
		const double rendered=profiling?glfwGetTime():0.0;
		int readyAtSwap=-1,previousReadyAfterSwap=-1,currentReadyAfterSwap=-1,currentReadyAtSwap=-1;
		GLsync currentDraw=nullptr;
		ULONG64 cyclesBefore=0,cyclesAfter=0;
		LONGLONG swapThreadCycles=-1;
		int cpuBefore=-1,cpuAfter=-1;
		bool cyclesAvailable=false;
		if(capturePresent) {
			// Insert the fence after this frame's draw commands. Zero-timeout
			// probes observe completion without flushing or waiting for the GPU.
			currentDraw=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
			readyAtSwap=readyAtRender==1?1:fenceStatus(previousDraw);
			currentReadyAtSwap=fenceStatus(currentDraw);
			cpuBefore=processorId();
			cyclesAvailable=QueryThreadCycleTime(GetCurrentThread(),&cyclesBefore)!=FALSE;
		}
		const double swapStarted=capturePresent?glfwGetTime():rendered;
		glfwSwapBuffers(window);
		const double swapped=profiling?glfwGetTime():0.0;
		if(capturePresent) {
			if(cyclesAvailable && QueryThreadCycleTime(GetCurrentThread(),&cyclesAfter) && cyclesAfter>=cyclesBefore)
				swapThreadCycles=static_cast<LONGLONG>(cyclesAfter-cyclesBefore);
			cpuAfter=processorId();
			previousReadyAfterSwap=readyAtSwap==1?1:fenceStatus(previousDraw);
			currentReadyAfterSwap=currentReadyAtSwap==1?1:fenceStatus(currentDraw);
			if(previousDraw) glDeleteSync(previousDraw);
			previousDraw=currentDraw;
		}
		const double probed=capturePresent?glfwGetTime():swapped;
		publishSnapshotIfDue(now);
		const double published=profiling?glfwGetTime():0.0;
		const bool dialogueWasVisible=captureStages && !g_VisibleDialogue.empty();
		if(captureStages) windowsProfile.Begin();
		UpdateDialogueWindow();
		const double dialogueDone=captureStages?glfwGetTime():published;
		UpdateHudWindows();
		if(captureStages) {
			stages.hud=windowsProfile.End();
			stages.dialogueMs=(dialogueDone-published)*1000;
			stages.statusMs=(glfwGetTime()-dialogueDone)*1000;
			const bool dialogueVisible=!g_VisibleDialogue.empty();
			stages.dialogueChanged=dialogueWasVisible!=dialogueVisible;
			stageSamples.push_back(stages);
		}
		if(captureSample) {
			const double end=glfwGetTime();
			frameSamples.push_back({start-loopStart,end-start,now-start,updated-now,rendered-renderStarted,
				swapped-swapStarted,published-probed,end-published,g_World->GetFrameProfilePositions(),
				g_Renderer->WorldBackgroundStats().sceneRevision,-1.0,outstanding,
				((renderStarted-updated)+(swapStarted-rendered)+(probed-swapped))*1000,
				readyAtRender,readyAtSwap,previousReadyAfterSwap,currentReadyAfterSwap,currentReadyAtSwap});
			if(capturePresent) {
				auto& sample=frameSamples.back();
				sample.queryReadbackMs=(queriesRead-updated)*1000;
				sample.preSwapProbeMs=(swapStarted-rendered)*1000;
				sample.flushMs=(rendered-flushStarted)*1000;
				sample.postSwapProbeMs=(probed-swapped)*1000;
				if(previousSwapStart>=0) sample.swapStartIntervalMs=(swapStarted-previousSwapStart)*1000;
				previousSwapStart=swapStarted;
				sample.swapThreadCycles=swapThreadCycles;
				sample.swapCpuBefore=cpuBefore;
				sample.swapCpuAfter=cpuAfter;
			}
		}
        if(profiling && frameSamples.size()>=512) {
            const size_t complete=gpuPending?gpuSampleIndices[gpuRead]:frameSamples.size();
            if(complete) queueRows(complete);
        }
	}
	if(pacingTimer) CloseHandle(pacingTimer);
	if(profiling) {
		if(previousDraw) glDeleteSync(previousDraw);
		if(profileGpu) {
			collectGpuTimes();
			glDeleteQueries(static_cast<GLsizei>(gpuQueries.size()),gpuQueries.data());
			if(profileStages) glDeleteQueries(static_cast<GLsizei>(backgroundGpuQueries.size()),backgroundGpuQueries.data());
		}
		gpuPending=0;
        if(profileWriter.valid()) profileWriter.get();
        WriteFrameProfileRows(frameProfile,profilePresent,profileStages,frameSamples,stageSamples);
	}

    // Subclass callbacks may read the world, fonts and bitmaps during WM_DESTROY.
    for(HWND child : {g_MiniWindow,g_GuideWindow,g_ActionWindow,g_DialogueWindow,g_StatusWindow,g_EquipmentWindow})
        if(child && IsWindow(child)) DestroyWindow(child);
    g_MiniWindow=g_GuideWindow=g_ActionWindow=g_DialogueWindow=g_StatusWindow=g_EquipmentWindow=nullptr;

	if(g_UiFont) DeleteObject(g_UiFont);
	if(g_TitleFont) DeleteObject(g_TitleFont);
	if(g_DetailFont) DeleteObject(g_DetailFont);
	if(g_LabelFont) DeleteObject(g_LabelFont);
	g_Artwork.reset();
	delete g_World;
	delete g_Renderer;
	return 0;
}
