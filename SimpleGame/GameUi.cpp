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
#include "GameUiInternal.h"
#include "GameLayout.h"
#include "ScreenScale.h"
#include "ItemArt.h"
#include "Renderer.h"
#include "Win32EventProfile.h"
#include "HudArtwork.h"
#include "StartScreen.h"
#include "GameAudioOutput.h"

namespace GameUi {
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
constexpr int chooseGun=-3,reloadMagazine=-4;
constexpr Shortcut kCombatActions[] = {
    {L"권총 선택", chooseGun},
    {L"방어", GLFW_KEY_LEFT_CONTROL}, {L"재장전", reloadMagazine},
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

}
// Keep hover invalidation independent from the simulation and the map raster.
struct HoverPanel {
    std::vector<RECT> controls;
    POINT pointer{-1,-1};
    int hit(POINT p) const {
        for(int i=int(controls.size())-1;i>=0;--i)
            if(PtInRect(&controls[i],p)) return i;
        return -1;
    }
};
static HoverPanel dialogueHover,equipmentHover;
static HoverPanel* paintingPanel=nullptr;
bool HoveredControl(RECT bounds) {
    if(!paintingPanel) return false;
    paintingPanel->controls.push_back(bounds);
    return PtInRect(&bounds,paintingPanel->pointer)!=FALSE;
}

void DrawActionButton(HDC dc, RECT bounds, const wchar_t* label, bool selected)
{
    const bool over=HoveredControl(bounds);
    Theme::fill(dc,bounds,over?Theme::hover:selected?Theme::active:Theme::surface);
    RECT edge=bounds;edge.top=edge.bottom-(over || selected?2:1);
    Theme::fill(dc,edge,over?Theme::gold:selected?Theme::mint:Theme::line);
    SetTextColor(dc,over?Theme::gold:selected?Theme::mint:Theme::paper);
    DrawTextW(dc,label,-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
}

namespace {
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
    // Keep the canvas, legend and inventory actions within a single glance
    // on ultrawide screens. Hit testing uses the resulting client bounds.
    if(g_World && (g_World->MapOpen() || g_World->BagOpen() || g_World->VitalsOpen())) {
        const int limit=int(std::lround(1240*layout.scale));
        if(panel.width>limit) {
            panel.x+=(panel.width-limit)/2;
            panel.width=limit;
        }
    }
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
    const bool gear=g_World->FeedbackItem()==ItemArt::Pistol;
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
            SelectTitleSave(x<layout.width/2?-1:1);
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

void HudLabel(HDC dc,RECT bounds,const std::wstring& text,COLORREF ink,HFONT font,UINT align)
{
    SelectObject(dc,font);SetTextColor(dc,ink);
    DrawTextW(dc,text.c_str(),-1,&bounds,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

std::wstring ClockText(int minute)
{
    const int h=minute/60,m=minute%60;
    return (h<10?L"0":L"")+std::to_wstring(h)+L":"+(m<10?L"0":L"")+std::to_wstring(m);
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

#include "SessionPanel.h"

namespace {
// The OpenGL swap chain does not buffer native child windows. Reuse a
// device-pixel surface per panel, including across map drags and HUD ticks.
struct HudSurface {
    HDC memory=nullptr;
    HBITMAP bitmap=nullptr;
    int width=0,height=0;

    ~HudSurface() {
        if(memory) DeleteDC(memory);
        if(bitmap) DeleteObject(bitmap);
    }
    HDC prepare(HDC target,int w,int h) {
        if(!memory) memory=CreateCompatibleDC(target);
        if(!memory || w<=0 || h<=0) return target;
        if(w!=width || h!=height) {
            HBITMAP next=CreateCompatibleBitmap(target,w,h);
            if(!next) return target;
            if(!SelectObject(memory,next)) {DeleteObject(next);return target;}
            if(bitmap) DeleteObject(bitmap);
            bitmap=next;width=w;height=h;
        }
        return memory;
    }
};
constexpr wchar_t HudSurfaceKey[]=L"SimpleGame.HudSurface";

void PlacePanel(HWND window,int x,int y,int width,int height) {
    RECT current{};
    GetWindowRect(window,&current);
    MapWindowPoints(HWND_DESKTOP,GetParent(window),reinterpret_cast<POINT*>(&current),2);
    if(current.left==x && current.top==y && current.right-x==width && current.bottom-y==height) return;
    SetWindowPos(window,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
}
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if(message==WM_NCDESTROY)
        delete static_cast<HudSurface*>(RemovePropW(window,HudSurfaceKey));
	if(message==WM_ERASEBKGND) return 1;
    const bool actionMenu=window==g_ActionWindow;
    const bool equipment=window==g_EquipmentWindow;
    const bool dialogue=window==g_DialogueWindow;
    auto* hover=dialogue?&dialogueHover:equipment?&equipmentHover:nullptr;
    if(hover && (message==WM_MOUSEMOVE || message==WM_MOUSELEAVE)) {
        const POINT p=message==WM_MOUSELEAVE?POINT{-1,-1}:
            POINT{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        if(message==WM_MOUSEMOVE && hover->pointer.x<0) {
            TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT),TME_LEAVE,window,0};
            TrackMouseEvent(&track);
        }
        if(hover->hit(p)!=hover->hit(hover->pointer)) InvalidateRect(window,nullptr,FALSE);
        hover->pointer=p;
    }
    if(dialogue && MapMouse(window,message,wParam,lParam)) return 0;
    if(message==WM_MOUSEWHEEL && BagWheel({short(LOWORD(lParam)),short(HIWORD(lParam))},
            float(GET_WHEEL_DELTA_WPARAM(wParam))/WHEEL_DELTA)) return 0;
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
            if(i==1 && !g_World->Riding()) g_World->OpenStorage(g_World->BagItems()[g_World->BagPage()*4+slot].item);
            if(i==2 && !g_World->Riding()) g_World->BeginPlacement(slot);
            if(i==3) g_World->RepairBagSlot(slot);
            return 0;
        }
    }
    if(clickable && message==WM_RBUTTONUP && g_World && g_World->Riding()) return 0;
    if(clickable && message==WM_RBUTTONUP) {SetActionMenu(!g_ActionMenuOpen);return 0;}
    if(dialogue && message==WM_CAPTURECHANGED && bagDrag.slot>=0) {
        bagDrag={};InvalidateRect(window,nullptr,FALSE);return 0;
    }
    if(dialogue && message==WM_MOUSEMOVE && bagDrag.slot>=0) {
        POINT point{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        if(!bagDrag.moving && std::hypot(float(point.x-bagDrag.start.x),float(point.y-bagDrag.start.y))>6.f) {
            bagDrag.moving=true;InvalidateRect(window,nullptr,FALSE);
        }
        if(bagDrag.moving) {
            RECT bounds{};GetClientRect(window,&bounds);
            const int target=BagDropTarget(point,int(std::lround(bounds.right/g_UiScale)));
            if(bagDrag.target!=target) {
                bagDrag.target=target;
                InvalidateRect(window,nullptr,FALSE);
            }
            SetCursor(LoadCursor(nullptr,target>=0?IDC_HAND:IDC_SIZEALL));
        }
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
        if(drag.moving) InvalidateRect(window,nullptr,FALSE);
        if(!bag || drag.revision!=g_World->BagRevision()) return 0;
        RECT area;GetClientRect(window,&area);
        const int width=int(std::lround(area.right/g_UiScale));
        POINT point{LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        if(drag.moving) {
            const int target=BagDropTarget(point,width);
            if(target>=0) g_World->DragBagSlot(drag.slot,target);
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
        if(!g_World->Riding() && PtInRect(&storage,point)) {g_World->OpenStorage();return 0;}
        const RECT filter=BagFilterButton();
        if(PtInRect(&filter,point)) {g_World->CycleBagFilter();return 0;}
        const RECT backpack=BackpackButton(width);
        if(!g_World->Riding() && PtInRect(&backpack,point)) {g_World->ToggleBackpack();return 0;}
        const RECT openCraft=BagCraftButton(width),close=PanelCloseButton(width),next=PanelNextButton(width);
        if(!g_World->Riding() && PtInRect(&openCraft,point)) {g_World->OpenCrafting();return 0;}
        if(PtInRect(&close,point)) {g_World->DismissDialogue();return 0;}
        if(g_World->BagItems().size()>4 && PtInRect(&next,point)) {g_World->NextDialoguePage();return 0;}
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
        HDC target=BeginPaint(window,&paint);
        RECT area{};GetClientRect(window,&area);
        if(!target || IsRectEmpty(&area) || IsRectEmpty(&paint.rcPaint)) {
            EndPaint(window,&paint);
            return 0;
        }
        auto* surface=static_cast<HudSurface*>(GetPropW(window,HudSurfaceKey));
        if(!surface) {
            auto next=std::make_unique<HudSurface>();
            if(SetPropW(window,HudSurfaceKey,next.get())) surface=next.release();
        }
        HDC dc=surface?surface->prepare(target,area.right,area.bottom):target;
        const int savedDc=SaveDC(dc);
		const int logicalWidth=(std::max)(1,int(std::lround(area.right/g_UiScale)));
		const int logicalHeight=(std::max)(1,int(std::lround(area.bottom/g_UiScale)));
		SetMapMode(dc,MM_ANISOTROPIC);
		SetWindowExtEx(dc,logicalWidth,logicalHeight,nullptr);
		SetViewportExtEx(dc,area.right,area.bottom,nullptr);
		area.right=logicalWidth;area.bottom=logicalHeight;
		paintingPanel=hover;
        if(hover) hover->controls.clear();
        Theme::fill(dc,area,Theme::line);
        Theme::fill(dc,{1,1,area.right-1,area.bottom-1},Theme::base);
        Theme::fill(dc,{1,1,dialogue?82:40,3},dialogue?Theme::gold:Theme::mint);
        SetBkMode(dc,TRANSPARENT);
		HGDIOBJ oldFont=SelectObject(dc,g_UiFont);
		SetTextColor(dc,RGB(218,226,220));
        if(dialogue && Session::paused()) Session::Panel(dc,logicalWidth);
		else if(window==g_StatusWindow)
		{
			HudLabel(dc,{14,4,116,34},L"생존 상태",Theme::mint,g_TitleFont);
            HudLabel(dc,{118,5,210,34},L"기록   F4",Theme::gold,g_LabelFont,DT_RIGHT);
            Theme::fill(dc,{14,35,210,36},Theme::line);
            SelectObject(dc,g_DetailFont);
            const auto& labels=vitalLabels;
            const auto& colors=vitalColors;
			for(int i=0;i<6;++i)
			{
				const int y=38+i*30;
                RECT label={28,y+1,68,y+26},value={158,y+1,210,y+26};
                const int pct=(std::max)(0,(std::min)(100,g_StatusValues[i]));
                const bool danger=(i==3 || i==5)?pct>=80:pct<=20;
                const COLORREF ink=danger?RGB(255,145,112):colors[i];
				SetTextColor(dc,RGB(209,218,215));
				DrawTextW(dc,labels[i],-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
				SetTextColor(dc,danger?ink:RGB(240,244,241));
                const std::wstring number=std::to_wstring(pct);
				DrawTextW(dc,number.c_str(),-1,&value,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
				// Distinct silhouettes keep the six readings identifiable without colour.
                const int cy=y+14;
                auto oldPen=SelectObject(dc,GetStockObject(DC_PEN));
                auto oldBrush=SelectObject(dc,GetStockObject(DC_BRUSH));
                SetDCPenColor(dc,ink);SetDCBrushColor(dc,ink);
                switch(i) {
                case 0:
                    Theme::fill(dc,{10,cy-2,22,cy+2},ink);
                    Theme::fill(dc,{14,cy-6,18,cy+6},ink);break;
                case 1: {
                    POINT bolt[]={{17,cy-7},{11,cy+1},{16,cy+1},{14,cy+7},{22,cy-2},{17,cy-2}};
                    Polygon(dc,bolt,6);break;
                }
                case 2: {
                    POINT drop[]={{16,cy-7},{11,cy+1},{21,cy+1}};
                    Polygon(dc,drop,3);Ellipse(dc,11,cy-2,22,cy+7);break;
                }
                case 3: {
                    POINT warning[]={{16,cy-6},{10,cy+5},{22,cy+5}};
                    Polygon(dc,warning,3);
                    Theme::fill(dc,{15,cy-2,17,cy+1},Theme::base);
                    Theme::fill(dc,{15,cy+2,17,cy+4},Theme::base);break;
                }
                case 4:
                    Chord(dc,9,cy-6,24,cy+6,9,cy,24,cy);
                    Theme::fill(dc,{13,cy+5,20,cy+7},ink);break;
                case 5:
                    Ellipse(dc,10,cy-6,23,cy+7);
                    SetDCPenColor(dc,Theme::base);SetDCBrushColor(dc,Theme::base);
                    Ellipse(dc,15,cy-8,25,cy+3);break;
                }
                SelectObject(dc,oldBrush);SelectObject(dc,oldPen);
                RECT track={69,y+11,165,y+17};
                Theme::fill(dc,track,Theme::line);
                track.right=69+(96*pct+50)/100;
                Theme::fill(dc,track,ink);
                for(int x:{93,117,141}) Theme::fill(dc,{x,y+11,x+1,y+17},Theme::base);
                if(danger) Theme::fill(dc,{5,y+7,8,y+21},ink);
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
                if(g_World->FeedbackItem()==ItemArt::Pistol) {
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
        paintingPanel=nullptr;
        RestoreDC(dc,savedDc);
        if(dc!=target) {
            // Restore MM_TEXT before copying the invalidated physical pixels.
            const RECT& r=paint.rcPaint;
            BitBlt(target,r.left,r.top,r.right-r.left,r.bottom-r.top,dc,r.left,r.top,SRCCOPY);
        }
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
        if(visible) {
            if(g_World->UpdateMiniMap() || !shown) InvalidateRect(g_MiniWindow,nullptr,FALSE);
            else if(tick) {
                RECT header{};GetClientRect(g_MiniWindow,&header);
                header.bottom=LONG(std::ceil(35*g_UiScale));
                InvalidateRect(g_MiniWindow,&header,FALSE);
            }
        }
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
    const auto action=g_World->InCombat()?std::wstring(L"우클릭 전투 해제"):
        !g_World->Riding() && g_Renderer && g_Renderer->NearLootItem()>=0?noAction:ControlHint(g_World->RenderedPrompt());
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
	if(!SetWindowPos(g_DialogueWindow,HWND_TOP,0,0,0,0,(visible?positionFlags&~SWP_NOZORDER:positionFlags)|change))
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
		PlacePanel(g_DialogueWindow,panel.x,panel.y,panel.width,panel.height);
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

    if(key==chooseGun) g_World->SelectCombat();
    if(key==reloadMagazine) g_World->Reload();
}
}

void KeyInput(GLFWwindow* window, int key, int, int action, int mods)
{
    if(g_World && g_World->InCombat() && action==GLFW_PRESS &&
       key!=GLFW_KEY_W && key!=GLFW_KEY_A && key!=GLFW_KEY_S && key!=GLFW_KEY_D &&
       key!=GLFW_KEY_LEFT_SHIFT && key!=GLFW_KEY_RIGHT_SHIFT) {
        g_World->EndCombat();
        if(key==GLFW_KEY_ESCAPE) return;
    }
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
    double u,v;
    if(!glfwGetWindowAttrib(window,GLFW_FOCUSED) || !WorldPointer(window,u,v)) return;
    if(g_ActionMenuOpen) {SetActionMenu(false);return;}
    if(button==GLFW_MOUSE_BUTTON_RIGHT) {
        if(g_World->InCombat()) g_World->EndCombat();
        else if(!g_World->SelectCombat()) SetActionMenu(true);
        return;
    }
    if(button!=GLFW_MOUSE_BUTTON_LEFT) return;
    const float x=float((u-.5)*g_Renderer->ViewWidth()),y=float((.5-v)*g_Renderer->ViewHeight());
    if(g_World->InCombat()) g_World->PointCombat(x,y,true);
    else g_World->InteractAt(x,y,(mods & GLFW_MOD_ALT)!=0);
}

Startup Initialize(GLFWwindow* window,Renderer& renderer,bool showTitle,bool audioEnabled,
                   bool useSeed,std::uint32_t requestedSeed)
{
    g_Renderer=&renderer;
	HWND gameWindow = glfwGetWin32Window(window);
    SetWindowLongPtrW(gameWindow,GWL_STYLE,GetWindowLongPtrW(gameWindow,GWL_STYLE)|WS_CLIPCHILDREN);
    g_Artwork=std::make_unique<HudArtwork>(gameWindow);
    Session::Settings(false);
    if(audioEnabled) g_Audio.start();
    glfwSetWindowFocusCallback(window,[](GLFWwindow*,int focused){g_Audio.focus(!Session::paused() && focused==GLFW_TRUE);});
    if(showTitle && !ChooseWorld(window,useSeed,requestedSeed)) {
        if(startPanel) DestroyWindow(startPanel);
        g_Artwork.reset();
        return glfwWindowShouldClose(window) || startMenu.choice==StartScreen::Choice::Exit?Startup::Cancelled:Startup::Failed;
    }
    if(!showTitle) g_World=useSeed?new PrototypeWorld(g_Renderer,1280,720,requestedSeed):
        new PrototypeWorld(g_Renderer,1280,720);
    if(!showTitle && g_World) g_World->StartAtHome();
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN, 90, 548, 1100, 152, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
	g_OriginalDialogueWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_DialogueWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DialogueWindowProc)));
	g_UiFont=CreateFontW(-18,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_TitleFont=CreateFontW(-18,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_DetailFont=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_LabelFont=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_StatusWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VISIBLE,18,18,224,224,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	g_EquipmentWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VISIBLE,928,18,334,180,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	SetWindowLongPtrW(g_StatusWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	SetWindowLongPtrW(g_EquipmentWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
    g_GuideWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(g_GuideWindow) SetWindowLongPtrW(g_GuideWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
    g_MiniWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(g_MiniWindow) SetWindowLongPtrW(g_MiniWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	g_ActionWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,1,1,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	if(g_ActionWindow) SetWindowLongPtrW(g_ActionWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));

    return Startup::Ready;
}

void BindInput(GLFWwindow* window)
{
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
        POINT cursor{};
        if(GetCursorPos(&cursor) && BagWheel(cursor,float(delta))) return;
        ChangeViewZoom(delta>0.?1:-1);
    });
}

void ShowGame(GLFWwindow* window)
{
    if(startPanel) {
        DestroyWindow(startPanel);
        startPanel=nullptr;
    } else glfwShowWindow(window);
    g_Audio.focus(glfwGetWindowAttrib(window,GLFW_FOCUSED)==GLFW_TRUE);
}

void AttachProfiler(GLFWwindow* window,Win32EventProfile& profile)
{
    profile.Attach(glfwGetWin32Window(window),g_StatusWindow,g_EquipmentWindow,nullptr,g_DialogueWindow);
}

PrototypeWorld& World() {return *g_World;}
bool Paused() {return Session::paused();}
bool ExitRequested() {return Session::exitGame;}
bool MovementEnabled() {return !g_ActionMenuOpen && !g_World->MapOpen();}
bool DialogueVisible() {return !g_VisibleDialogue.empty();}
void AutoSave(bool wake) {Session::AutoSave(wake);}
void UpdateSound() {g_Audio.update(g_World->SoundScene(),g_World->TakeSoundEvents());}

void Shutdown()
{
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
    g_World=nullptr;
    g_Renderer=nullptr;
}

} // namespace GameUi
