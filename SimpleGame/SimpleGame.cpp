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
    bool g_ShowGuide=true;
    std::array<std::wstring,3> g_Guide{};
	HWND g_EquipmentWindow = nullptr;
    HWND g_ActionWindow = nullptr;
    bool g_ActionMenuOpen = false;
    int g_ActionGroup = 0;
    int g_ActionSelection = 0;
	HWND g_LogoWindow = nullptr;
	WNDPROC g_OriginalLogoWindowProc = nullptr;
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

namespace {
struct Shortcut {
    const wchar_t* label;
    int key;
    int mods = 0;
};

constexpr Shortcut kNearbyActions[] = {
    {L"주변 대상에 행동", GLFW_KEY_E}, {L"현장 조사", GLFW_KEY_Q},
    {L"줍기 · 채집 · 마시기", GLFW_KEY_F}, {L"표층 채집", GLFW_KEY_G},
    {L"착암기 채굴", GLFW_KEY_G, GLFW_MOD_SHIFT}, {L"공방 안내", GLFW_KEY_F1},
};
constexpr Shortcut kSurvivalActions[] = {
    {L"배낭 B", GLFW_KEY_B}, {L"식사", GLFW_KEY_F, GLFW_MOD_SHIFT},
    {L"손전등 6", GLFW_KEY_6}, {L"생활 제작 Ctrl+B", GLFW_KEY_B, GLFW_MOD_CONTROL},
    {L"수면 · 기상", GLFW_KEY_R, GLFW_MOD_SHIFT}, {L"시설 사용 · 물물교환", GLFW_KEY_ENTER},
    {L"수납장 조사", GLFW_KEY_V, GLFW_MOD_SHIFT}, {L"반출 · 절도 주의", GLFW_KEY_V, GLFW_MOD_CONTROL},
    {L"물품 반환", GLFW_KEY_V, GLFW_MOD_ALT},
    {L"물품 보관 · 회수", GLFW_KEY_V}, {L"작물 상자 이용", GLFW_KEY_J, GLFW_MOD_SHIFT},
};
constexpr Shortcut kWorkshopActions[] = {
    {L"자료 학습", GLFW_KEY_K}, {L"채굴 도구 제작", GLFW_KEY_T},
    {L"보관 상자 제작", GLFW_KEY_L}, {L"작업장 선택", GLFW_KEY_L, GLFW_MOD_SHIFT},
    {L"집 안의 자리 지정", GLFW_KEY_ENTER, GLFW_MOD_CONTROL},
    {L"동력 연구", GLFW_KEY_P}, {L"동력 공방 조작", GLFW_KEY_T, GLFW_MOD_SHIFT},
};
constexpr Shortcut kResidentActions[] = {
    {L"대화", GLFW_KEY_E, GLFW_MOD_SHIFT}, {L"주민 위치 · 상태", GLFW_KEY_I},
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
    {L"지도 Ctrl+M", GLFW_KEY_M, GLFW_MOD_CONTROL}, {L"장소 기록", GLFW_KEY_J}, {L"현재 위치", GLFW_KEY_H}, {L"추모 기록", GLFW_KEY_H, GLFW_MOD_SHIFT},
    {L"주민 수첩", GLFW_KEY_J, GLFW_MOD_ALT}, {L"지역 상황", GLFW_KEY_J, GLFW_MOD_CONTROL},
    {L"지역 연표 Alt+M", GLFW_KEY_M, GLFW_MOD_ALT},
    {L"모스 수신", GLFW_KEY_M}, {L"신호 보내기", GLFW_KEY_R},
    {L"저장 F5", GLFW_KEY_F5}, {L"이어하기 F9", GLFW_KEY_F9},
    {L"수면 저장 Shift+F9", GLFW_KEY_F9, GLFW_MOD_SHIFT},
};

struct ActionGroup {
    const wchar_t* label;
    const Shortcut* actions;
    int count;
};

constexpr ActionGroup kActionGroups[] = {
    {L"주변", kNearbyActions, ARRAYSIZE(kNearbyActions)},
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
    DrawTextW(dc,L"행동",-1,&title,DT_SINGLELINE|DT_NOPREFIX);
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
    if(g_World && g_World->MapOpen()) {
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

std::wstring PersonalSavePath(bool createDirectory=false)
{
    wchar_t directory[32768];
    const DWORD length=GetEnvironmentVariableW(L"LOCALAPPDATA",directory,32768);
    if(!length || length>=32768) return {};
    const std::wstring folder=std::wstring(directory)+L"\\Reascend";
    if(createDirectory) CreateDirectoryW(folder.c_str(),nullptr);
    return folder+L"\\personal-world.save";
}

namespace {
StartScreen::Menu startMenu;
HWND startPanel=nullptr;

LRESULT CALLBACK StartPanelProc(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    RECT bounds;
    GetClientRect(window,&bounds);
    const StartScreen::Layout layout(bounds.right,bounds.bottom);
    if(message==WM_ERASEBKGND) return 1;
    if(message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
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
        case GLFW_KEY_F9: startMenu.resumeSlot((mods & GLFW_MOD_SHIFT)!=0);break;
        case GLFW_KEY_F3: g_Audio.cycle();break;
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
    auto exists=[](const std::wstring& path) {
        const DWORD attributes=GetFileAttributesW(path.c_str());
        return attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&FILE_ATTRIBUTE_DIRECTORY);
    };
    startMenu.setSlots(!save.empty() && exists(save),!save.empty() && exists(save+L".rest"));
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
    for(;;) {
        while(!glfwWindowShouldClose(window) && startMenu.choice==Choice::Waiting) glfwWaitEvents();
        if(glfwWindowShouldClose(window) || startMenu.choice==Choice::Exit) return false;
        RedrawWindow(startPanel,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
        // World construction is CPU-only. Keep event dispatch and GL on this thread.
        const bool resume=startMenu.choice==Choice::Resume;
        const auto slot=startMenu.useRest?save+L".rest":save;
        auto pending=std::async(std::launch::async,[=]() {
            if(resume) return PrototypeWorld::LoadGame(slot,g_Renderer,1280,720);
            auto world=useSeed?std::make_unique<PrototypeWorld>(g_Renderer,1280,720,seed):
                std::make_unique<PrototypeWorld>(g_Renderer,1280,720);
            world->StartAtHome();
            return world;
        });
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

void LayoutHudWindows()
{
    const auto layout=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_InspectionVisible);
    g_UiScale=layout.scale;
    const HWND windows[]={g_StatusWindow,g_EquipmentWindow,g_LogoWindow,g_DialogueWindow};
    const GameLayout::Rect rects[]={layout.status,layout.equipment,layout.logo,DialogueBounds(layout)};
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
    if(g_LogoWindow) g_Artwork->PrepareLogo(layout.logo.width,layout.logo.height);
    for(int i=0;i<4;++i) if(windows[i]) {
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

LRESULT CALLBACK LogoWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if(message==WM_ERASEBKGND) return 1;
    if(message==WM_NCHITTEST) return HTTRANSPARENT;
    if(message==WM_PAINT)
    {
        PAINTSTRUCT paint;
        HDC dc=BeginPaint(window,&paint);
        RECT bounds={};GetClientRect(window,&bounds);
        g_Artwork->DrawLogo(dc,bounds);
        EndPaint(window,&paint);
        return 0;
    }
    return CallWindowProcW(g_OriginalLogoWindowProc,window,message,wParam,lParam);
}

void InitializeGameLogo(HWND gameWindow)
{
    if(!g_Artwork->HasLogo()) return;
    g_LogoWindow=CreateWindowExW(WS_EX_TRANSPARENT,L"STATIC",L"",
        WS_CHILD|WS_VISIBLE,542,12,196,196,gameWindow,nullptr,
        GetModuleHandleW(nullptr),nullptr);
    if(g_LogoWindow)
    {
        g_OriginalLogoWindowProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            g_LogoWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(LogoWindowProc)));
        InvalidateRect(g_LogoWindow,nullptr,TRUE);
    }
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

void DrawCraftPanel(HDC dc,int width)
{
    SelectObject(dc,g_DetailFont);
    const auto label=L"제작 "+std::to_wstring(g_World->CraftPage()+1)+L"/"+
        std::to_wstring((PrototypeWorld::HouseholdRecipeCount()+2)/3)+L"   1~3 선택 · ! 부족 · ◇ 도구 · ★ 등록";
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
        DrawActionButton(dc,rect,L"",row.ready);
        g_Artwork->DrawItem(dc,row.item,rect.left+6,rect.top+2,30);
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
void StreetMapPanel(HDC dc,int width,const POINT* hit=nullptr)
{
    using Map=PrototypeWorld::StreetMap;
    const auto& m=g_World->MapView();
    const int x=width/2-12,top=48;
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
    const COLORREF green=RGB(139,235,208),white=RGB(238,242,236),muted=RGB(170,198,198),gold=RGB(250,201,122);
    const int size=(std::min)(x-14,Map::Width),left=14+(x-14-size)/2;
    if(dc) {
        label({14,7,width-260,41},L"생활권 지도    /    목적지를 선택하세요",green,g_TitleFont);
        BITMAPINFO info{};
        auto& h=info.bmiHeader;
        h.biSize=sizeof(h);h.biWidth=Map::Width;h.biHeight=-Map::Height;
        h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
        StretchDIBits(dc,left,top,size,Map::Height,0,0,Map::Width,Map::Height,m.pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
        label({left,377,x,416},L"◆  현재 위치     •     화면과 같은 방향",gold,g_DetailFont);
        label({x+14,377,width-230,416},std::to_wstring(m.first/Map::Rows+1)+L" / "+
            std::to_wstring((m.places.size()+Map::Rows-1)/Map::Rows),muted,g_DetailFont);
    }
    RECT tags[Map::Rows]{};
    for(int row=0;row<Map::Rows && row+m.first<int(m.places.size());++row) {
        const auto& p=m.places[m.first+row];
        const float dx=p.x-m.x,dy=p.y-m.y;
        int u=left+size/2+int(std::lround((dx-dy)*m.tileScale*size/Map::Width));
        int v=top+Map::Height/2-int(std::lround((dx+dy)*m.tileScale));
        const int cx=left+size/2,cy=top+Map::Height/2;
        // Keep numbers legible when several entrances share a street corner.
        RECT tag={u-12,v-12,u+12,v+12};
        for(int attempt=0;attempt<48;++attempt) {
            const int ring=1+attempt/8;
            const float angle=.78539816f*(attempt%8);
            bool busy=std::abs(tag.left+12-cx)<25 && std::abs(tag.top+12-cy)<25;
            for(int j=0;j<row;++j)
                busy|=std::abs(tags[j].left-tag.left)<25 && std::abs(tags[j].top-tag.top)<25;
            if(!busy && tag.left>=left && tag.right<=left+size && tag.top>=top && tag.bottom<=top+Map::Height) break;
            const int a=u+int(std::lround(cosf(angle)*ring*28.f)),b=v+int(std::lround(sinf(angle)*ring*28.f));
            tag={a-12,b-12,a+12,b+12};
        }
        tags[row]=tag;
        const int y=top+row*54;
        RECT entry={x+14,y,width-14,y+50};
        if(hit && (PtInRect(&entry,*hit) || PtInRect(&tag,*hit))) {g_World->SelectMapPlace(row);return;}
        if(!dc) continue;
        if(tag.left+12!=u || tag.top+12!=v) {
            const auto old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,green);
            MoveToEx(dc,u,v,nullptr);LineTo(dc,tag.left+12,tag.top+12);SelectObject(dc,old);
        }
        const auto num=std::to_wstring(row+1);
        DrawActionButton(dc,entry,L"");
        label({x+16,y,x+56,y+50},num,green,g_TitleFont,DT_CENTER);
        label({x+60,y+1,width-105,y+26},p.name,white,g_DetailFont);
        label({x+60,y+25,width-24,y+48},p.address,muted,g_LabelFont);
        label({width-108,y+1,width-24,y+25},std::to_wstring(int(std::ceil(p.metres)))+L" m",green,g_DetailFont,DT_RIGHT);
    }
    if(!dc) return;
    for(int j=0;j<Map::Rows && j+m.first<int(m.places.size());++j)
        DrawActionButton(dc,tags[j],std::to_wstring(j+1).c_str(),true);
    const int cx=left+size/2,cy=top+Map::Height/2;
    label({cx-14,cy-15,cx+14,cy+15},L"◆",gold,g_TitleFont,DT_CENTER);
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
            if(dc) {
                if(line.selected || row%2) {
                    RECT strip{x,y-1,end,y+31};
                    auto fill=CreateSolidBrush(line.selected?RGB(35,63,62):RGB(27,37,42));
                    FillRect(dc,&strip,fill);DeleteObject(fill);
                }
                g_Artwork->DrawItem(dc,line.item,x+5,y,29);
            }
            std::wstring name=ItemArt::Name(line.item);
            if(!side && line.need>0) name+=L"  · 필요";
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
        DrawTextW(dc,width>=1160?L"1–4 사용 · Alt 들기 · Shift 놓기":L"1–4 사용 · Alt 들기",-1,&hint,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    }
    DrawActionButton(dc,BagCraftButton(width),L"제작 Ctrl+B");
    RECT backpack=BackpackButton(width);
    const wchar_t* action=g_World->BackpackEquipped()?L"5  배낭 내려놓기":L"5  배낭 줍기";
    DrawActionButton(dc,backpack,action,true);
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
        DrawTextW(dc,g_World->BagResult().c_str(),-1,&bar,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
    const wchar_t* labels[]={L"끌어서 장착 · 들기",L"끌어서 보관 · 회수",L"끌어서 바닥에 놓기"};
    for(int i=0;i<3;++i)
        DrawActionButton(dc,BagDestination(i,width),labels[i],bagDrag.moving);
    const auto& items=g_World->BagItems();
    if(items.empty()) {
        RECT empty={18,55,width-16,100};
        DrawTextW(dc,g_World->FilteringBag()?L"이 분류의 물품이 없습니다. 0 또는 왼쪽 위 분류 버튼으로 바꾸세요.":L"배낭이 비었습니다. 보급품이나 채집할 곳에 다가가 행동하세요.",-1,&empty,DT_WORDBREAK);
    }
    for(int slot=0;slot<4;++slot) {
        const int index=g_World->BagPage()*4+slot;
        if(index>=int(items.size())) break;
        const auto& entry=items[index];
        RECT cell=BagCell(slot,width);
        HBRUSH brush=CreateSolidBrush(RGB(32,43,48));FillRect(dc,&cell,brush);DeleteObject(brush);
        g_Artwork->DrawItem(dc,entry.item,cell.left+4,cell.top+3,46);
        cell.left+=57;cell.top+=4;
        std::wstring name=std::to_wstring(slot+1)+L"   "+ItemArt::Name(entry.item);
        name+=(entry.item==ItemArt::Pistol?L" · 장탄 ":L" ×")+std::to_wstring(entry.count);
        if(entry.stored) name+=L" · 보관 "+std::to_wstring(entry.stored);
        SelectObject(dc,g_DetailFont);SetTextColor(dc,RGB(232,233,222));
        DrawTextW(dc,name.c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        cell.top+=23;SelectObject(dc,g_LabelFont);SetTextColor(dc,RGB(174,202,195));
        DrawTextW(dc,entry.action.c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if(message==WM_ERASEBKGND) return 1;
    const bool actionMenu=window==g_ActionWindow;
    const bool equipment=window==g_EquipmentWindow;
    const bool dialogue=window==g_DialogueWindow;
    const bool bag=dialogue && g_World && g_World->BagOpen();
    const bool craft=dialogue && g_World && g_World->CraftingOpen();
    const bool pages=dialogue && g_World && !bag && !craft && !g_InspectionVisible && !g_VisibleDialogue.empty();
    const bool clickable=actionMenu || equipment || bag || craft || pages;
    if(message==WM_NCHITTEST) return clickable?HTCLIENT:HTTRANSPARENT;
    if(clickable && message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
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
    if(clickable && message==WM_LBUTTONUP) {
        RECT area;GetClientRect(window,&area);
        POINT point={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        const int width=int(std::lround(area.right/g_UiScale));
        if(actionMenu) {ClickActionMenu(width,point);return 0;}
        if(equipment) {
            for(int i=0;i<ARRAYSIZE(kHudActions);++i) {
                const RECT bounds=ActionButtonRect(i,3,width,90);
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
            if(g_World->HasDialoguePages() && point.y>=height-32 && point.x>=width-90) g_World->NextDialoguePage();
            return 0;
        }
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
                if(GetKeyState(VK_SHIFT)&0x8000) g_World->DropBagSlot(slot);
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
		if(window==g_StatusWindow)
		{
			RECT title={14,10,210,34};
			SetTextColor(dc,RGB(141,218,201));
			DrawTextW(dc,L"생존 상태",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
			const wchar_t* labels[]={L"체력",L"기력",L"수분",L"오염",L"포만",L"피로"};
			const COLORREF colors[]={RGB(210,102,88),RGB(96,179,154),RGB(107,163,202),RGB(198,167,99),RGB(154,182,102),RGB(168,146,194)};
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
            RECT title={14,6,62,31},help={238,6,area.right-14,31};
            SetTextColor(dc,RGB(141,218,201));
            DrawTextW(dc,L"장비",-1,&title,DT_SINGLELINE);
            SelectObject(dc,g_LabelFont);
            SetTextColor(dc,RGB(183,202,202));
            DrawTextW(dc,L"F1  공방 안내",-1,&help,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
            SelectObject(dc,g_DetailFont);
            RECT content={63,6,240,31};
            SetTextColor(dc,RGB(235,240,238));
            const auto nl=g_EquipmentText.find(L'\n');
            DrawTextW(dc,g_EquipmentText.c_str(),nl==std::wstring::npos?-1:int(nl),&content,
                DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            RECT notice={14,30,area.right-14,54};
            if(nl!=std::wstring::npos) {
                SetTextColor(dc,RGB(255,172,122));
                DrawTextW(dc,g_EquipmentText.c_str()+nl+1,-1,&notice,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            } else {
                SelectObject(dc,g_LabelFont);
                SetTextColor(dc,RGB(178,198,200));
                DrawTextW(dc,L"좌클릭 행동  ·  우클릭 메뉴",-1,&notice,DT_SINGLELINE|DT_VCENTER);
                DrawTextW(dc,g_Audio.label(),-1,&notice,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
                SelectObject(dc,g_DetailFont);
            }
            RECT hint={12,56,area.right-12,85};
            if(g_NearbyAction.empty()) {
                SetTextColor(dc,RGB(178,198,200));
                DrawTextW(dc,L"Ctrl+M  지도    ·    H  현재 위치",-1,&hint,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            } else {
                HBRUSH tint=CreateSolidBrush(RGB(28,65,63));
                FillRect(dc,&hint,tint); DeleteObject(tint);
                SetTextColor(dc,RGB(164,249,222));
                // Exact selection lives in the world-space label. A different
                // nearby item must never be advertised as the current F target.
                const wchar_t* line=g_Renderer && g_Renderer->NearLootItem()>=0?
                    L"F  가리킨 물품 우선  ·  B  배낭":g_NearbyAction.c_str();
                DrawTextW(dc,line,-1,&hint,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            }
			for(int i=0;i<ARRAYSIZE(kHudActions);++i)
				DrawActionButton(dc,ActionButtonRect(i,3,logicalWidth,90),kHudActions[i].label);
		}
		else if(actionMenu) DrawActionMenu(dc,logicalWidth);
		else if(dialogue && g_World && g_World->MapOpen()) StreetMapPanel(dc,logicalWidth);
        else if(dialogue && g_World && g_World->ResidentMenuOpen()) ResidentPanel(dc,logicalWidth);
        else if(bag) DrawBagPanel(dc,logicalWidth);
        else if(craft) DrawCraftPanel(dc,logicalWidth);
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
                const RECT next={logicalWidth-90,logicalHeight-31,logicalWidth-10,logicalHeight-6};
                DrawActionButton(dc,next,L"다음");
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
    if(g_GuideWindow) {
        const auto layout=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_InspectionVisible);
        const bool fits=g_VisibleDialogue.empty() ||
            layout.status.y+layout.status.height+int(std::ceil(98*g_UiScale))<=layout.dialogue.y;
        const bool visible=g_ShowGuide && fits && !g_World->IsIncapacitated() && !g_World->BagOpen();
        if(visible) {
            const auto next=g_World->PumpGuide();
            if(next!=g_Guide) {g_Guide=next;InvalidateRect(g_GuideWindow,nullptr,FALSE);}
        }
        const bool shown=(GetWindowLongPtrW(g_GuideWindow,GWL_STYLE)&WS_VISIBLE)!=0;
        if(shown!=visible) ShowWindow(g_GuideWindow,visible?SW_SHOWNA:SW_HIDE);
    }
	const auto values=g_World->GetHudValues();
	if(values!=g_StatusValues) {g_StatusValues=values;InvalidateRect(g_StatusWindow,nullptr,FALSE);}
	const auto& equipment=g_World->GetEquipmentText();
	const auto& action=g_World->RenderedPrompt();
	if(equipment!=g_EquipmentText || action!=g_NearbyAction) {
        g_EquipmentText=equipment;
        g_NearbyAction=action;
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
	if (g_DialogueWindow == nullptr || g_World == nullptr) return;
	const std::wstring& dialogue = g_World->GetDialogueText();

	if (dialogue.empty())
	{
		if(g_VisibleDialogue.empty()) return;
		g_VisibleDialogue.clear();
		SetDialogueVisibility(false);
		return;
	}
    const bool inspection=g_World->IsInspectionPanel();
    static unsigned drawnBagRevision=0;
    const unsigned revision=(g_World->MapOpen() || g_World->BagOpen() || g_World->ResidentMenuOpen())?g_World->BagRevision():0;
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
	InvalidateRect(g_DialogueWindow, nullptr, FALSE);
}

void ChangeViewZoom(int direction)
{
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
	if (key == GLFW_KEY_N)
	{
		auto* previous = g_World;
		g_World = new PrototypeWorld(g_Renderer, g_ViewWidth, g_ViewHeight);
        g_World->StartAtHome();
		delete previous;
		g_World->EnableBackgroundPrefetch();
		g_StatusValues = {{-1,-1,-1,-1,-1,-1}};
		g_EquipmentText.clear();
        std::cout << "[월드 생성] 새 시드 " << g_World->GetWorldSeed() << "\n";
		return;
	}

    if(g_World->IsIncapacitated() && key!=GLFW_KEY_ESCAPE && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
	if(key==GLFW_KEY_R && (mods & GLFW_MOD_SHIFT)) {g_World->ToggleSleep();return;}
    if(g_World->IsSleeping() && key>=GLFW_KEY_1 && key<=GLFW_KEY_3) {
        g_World->PlanSleep(key-GLFW_KEY_1+1);return;
    }
    if(g_World->IsSleeping() && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    if(g_World->BackpackBusy() && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    if(key==GLFW_KEY_ESCAPE) {g_World->DismissDialogue();g_World->CancelCrafting();return;}
    if(g_World->ResidentMenuOpen()) {
        if(g_World->ExchangeOpen()) {
            if(key==GLFW_KEY_ENTER) g_World->ConfirmOffer();
        } else if(key==GLFW_KEY_ENTER) g_World->ResidentAction(1);
        else if(key>=GLFW_KEY_1 && key<=GLFW_KEY_5) g_World->ResidentAction(key-GLFW_KEY_1);
        return;
    }
    if(key==GLFW_KEY_M && (mods & GLFW_MOD_CONTROL)) {g_World->OpenStreetMap();g_ShowGuide=true;return;}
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
        if(mods & GLFW_MOD_SHIFT) g_World->DropBagSlot(key-GLFW_KEY_1);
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
        else g_World->StoreResources();
    }
    if(key==GLFW_KEY_ENTER) {
        if(mods & GLFW_MOD_CONTROL) g_World->OpenHomeLayout();
        else g_World->UseSite((mods & GLFW_MOD_SHIFT)!=0);
    }
    if (key == GLFW_KEY_F1) g_World->ShowWorkshopGuide();
    if (key == GLFW_KEY_L) {
        if(mods & GLFW_MOD_SHIFT) g_World->SelectProductionCrate();
        else g_World->CraftCropCrate();
    }
    if (key == GLFW_KEY_O) g_World->TeachCropCrate();
    if (key == GLFW_KEY_J && (mods & GLFW_MOD_SHIFT)) {
        g_World->UseCropCrate();
        return;
    }
    if (key == GLFW_KEY_F5 || key == GLFW_KEY_F9) {
        const auto path=PersonalSavePath(key==GLFW_KEY_F5);
        if(key==GLFW_KEY_F5) g_World->SaveGame(path);
        else {
            const auto slot=!path.empty() && (mods & GLFW_MOD_SHIFT)?path+L".rest":path;
            auto restored=PrototypeWorld::LoadGame(slot,g_Renderer,g_ViewWidth,g_ViewHeight);
            if(!restored) g_World->ReportLoadFailure();
            else {
                delete g_World;
                g_World=restored.release();
                g_World->EnableBackgroundPrefetch();
            }
        }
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
    if(key==GLFW_KEY_F3) {
        g_Audio.cycle();
        g_Audio.push(GameSound::bit(GameSound::Cue::Select));
        if(g_EquipmentWindow) InvalidateRect(g_EquipmentWindow,nullptr,FALSE);
        return;
    }
    if(key==GLFW_KEY_F2) {g_ShowGuide=!g_ShowGuide;return;}
    if(key==GLFW_KEY_TAB) {SetActionMenu(!g_ActionMenuOpen);return;}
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
    RunGameShortcut(key,mods);
}

// Use the centre of the same framebuffer pixel for both hover and clicks.
// HUD children may be HTTRANSPARENT, but their pixels never select the world.
bool WorldPointer(GLFWwindow* window,double& u,double& v)
{
    if(!g_World || !g_Renderer || g_ActionMenuOpen || g_World->MapOpen() || g_World->ResidentMenuOpen() || g_World->BagOpen() || g_World->CraftingOpen() ||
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
    if(action!=GLFW_RELEASE || !g_World) return;
    if(button==GLFW_MOUSE_BUTTON_RIGHT) {SetActionMenu(!g_ActionMenuOpen);return;}
    if(button!=GLFW_MOUSE_BUTTON_LEFT) return;
    if(g_ActionMenuOpen) {SetActionMenu(false);return;}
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
    if(audioEnabled && frameProfilePath.empty()) g_Audio.start();
    glfwSetWindowFocusCallback(window,[](GLFWwindow*,int focused){g_Audio.focus(focused==GLFW_TRUE);});
    if(showTitle && !ChooseWorld(window,useSeed,requestedSeed)) {
        if(startPanel) DestroyWindow(startPanel);
        g_Artwork.reset();
        delete g_Renderer;
        return glfwWindowShouldClose(window) || startMenu.choice==StartScreen::Choice::Exit?0:1;
    }
    if(!showTitle) g_World=useSeed?new PrototypeWorld(g_Renderer,1280,720,requestedSeed):
        new PrototypeWorld(g_Renderer,1280,720);
    if(!showTitle && g_World) g_World->StartAtHome();
    InitializeGameLogo(gameWindow);
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 90, 548, 1100, 152, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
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
	glfwSetKeyCallback(window, KeyInput);
	glfwSetMouseButtonCallback(window, MouseInput);
    glfwSetScrollCallback(window,[](GLFWwindow*,double,double delta) {
        if(delta!=0.) ChangeViewZoom(delta>0.?1:-1);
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
		windowsProfile.Attach(gameWindow,g_StatusWindow,g_EquipmentWindow,g_LogoWindow,g_DialogueWindow);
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
		if (glfwWindowShouldClose(window)) break;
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
		if(g_World->AdvanceFrame(delta)) {
            const auto slot=PersonalSavePath(true);
            g_World->SaveGame(slot.empty()?slot:slot+L".rest",true);
        }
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
    for(HWND child : {g_GuideWindow,g_ActionWindow,g_DialogueWindow,g_StatusWindow,g_EquipmentWindow,g_LogoWindow})
        if(child && IsWindow(child)) DestroyWindow(child);
    g_GuideWindow=g_ActionWindow=g_DialogueWindow=g_StatusWindow=g_EquipmentWindow=g_LogoWindow=nullptr;

	if(g_UiFont) DeleteObject(g_UiFont);
	if(g_TitleFont) DeleteObject(g_TitleFont);
	if(g_DetailFont) DeleteObject(g_DetailFont);
	if(g_LabelFont) DeleteObject(g_LabelFont);
	g_Artwork.reset();
	delete g_World;
	delete g_Renderer;
	return 0;
}
