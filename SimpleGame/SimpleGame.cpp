#include "stdafx.h"

#include <Windows.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include <iostream>
#include <fstream>
#include <future>
#include <iomanip>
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
#include "Win32EventProfile.h"

namespace
{
	Renderer* g_Renderer = nullptr;
	PrototypeWorld* g_World = nullptr;
	HWND g_DialogueWindow = nullptr;
	HWND g_StatusWindow = nullptr;
	HWND g_EquipmentWindow = nullptr;
	HWND g_LogoWindow = nullptr;
	WNDPROC g_OriginalLogoWindowProc = nullptr;
	Gdiplus::Bitmap* g_LogoBitmap = nullptr;
	std::unique_ptr<Gdiplus::Bitmap> g_ScaledLogoBitmap, g_ItemAtlas;
	ULONG_PTR g_LogoGdiplusToken = 0;
	HICON g_LogoIconBig = nullptr;
	HICON g_LogoIconSmall = nullptr;
	HFONT g_UiFont = nullptr;
	HFONT g_TitleFont = nullptr, g_DetailFont = nullptr, g_LabelFont = nullptr;
	bool g_InspectionVisible = false;
	std::array<int,6> g_StatusValues = {{-1,-1,-1,-1,-1,-1}};
	std::wstring g_EquipmentText;
	WNDPROC g_OriginalDialogueWindowProc = nullptr;
	std::wstring g_VisibleDialogue;
	int g_WindowWidth=1280,g_WindowHeight=720;
    int g_ViewWidth=1280,g_ViewHeight=720,g_ZoomLevel=WorldContent::kStreetZoomLevel;
	float g_UiScale=1.f;
}

Gdiplus::Bitmap* PrepareGameLogo(int width,int height)
{
    if(!g_LogoBitmap || width<=0 || height<=0) return nullptr;
    if(g_ScaledLogoBitmap && int(g_ScaledLogoBitmap->GetWidth())==width &&
        int(g_ScaledLogoBitmap->GetHeight())==height) return g_ScaledLogoBitmap.get();
    std::unique_ptr<Gdiplus::Bitmap> scaled(new Gdiplus::Bitmap(width,height,PixelFormat32bppPARGB));
    if(scaled->GetLastStatus()!=Gdiplus::Ok) return nullptr;
    {
        Gdiplus::Graphics graphics(scaled.get());
        graphics.Clear(Gdiplus::Color(0,0,0,0));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if(graphics.DrawImage(g_LogoBitmap,Gdiplus::Rect(0,0,width,height),0,0,
            int(g_LogoBitmap->GetWidth()),int(g_LogoBitmap->GetHeight()),
            Gdiplus::UnitPixel)!=Gdiplus::Ok) return nullptr;
    }
    g_ScaledLogoBitmap=std::move(scaled);
    return g_ScaledLogoBitmap.get();
}

void LayoutHudWindows()
{
    const auto layout=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,g_InspectionVisible);
    g_UiScale=layout.scale;
    const HWND windows[]={g_StatusWindow,g_EquipmentWindow,g_LogoWindow,g_DialogueWindow};
    const GameLayout::Rect rects[]={layout.status,layout.equipment,layout.logo,layout.dialogue};
    if(g_LogoWindow) PrepareGameLogo(layout.logo.width,layout.logo.height);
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
        if(g_LogoBitmap && g_LogoBitmap->GetLastStatus()==Gdiplus::Ok)
        {
            Gdiplus::Graphics graphics(dc);
            if(auto* logo=PrepareGameLogo(bounds.right,bounds.bottom))
                graphics.DrawImage(logo,Gdiplus::Rect(0,0,bounds.right,bounds.bottom),
                    0,0,bounds.right,bounds.bottom,Gdiplus::UnitPixel);
            else {
                graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                graphics.DrawImage(g_LogoBitmap,Gdiplus::Rect(0,0,bounds.right,bounds.bottom),
                    0,0,int(g_LogoBitmap->GetWidth()),int(g_LogoBitmap->GetHeight()),Gdiplus::UnitPixel);
            }
            Gdiplus::Pen edge(Gdiplus::Color(220,61,73,78));
            graphics.DrawRectangle(&edge,0,0,bounds.right-1,bounds.bottom-1);
        }
        EndPaint(window,&paint);
        return 0;
    }
    return CallWindowProcW(g_OriginalLogoWindowProc,window,message,wParam,lParam);
}

void InitializeGameLogo(HWND gameWindow)
{
    HINSTANCE instance=GetModuleHandleW(nullptr);
    g_LogoIconBig=reinterpret_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),
        IMAGE_ICON,64,64,LR_DEFAULTCOLOR));
    g_LogoIconSmall=reinterpret_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),
        IMAGE_ICON,16,16,LR_DEFAULTCOLOR));
    if(g_LogoIconBig)
    {
        SetClassLongPtrW(gameWindow,GCLP_HICON,reinterpret_cast<LONG_PTR>(g_LogoIconBig));
        SendMessageW(gameWindow,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(g_LogoIconBig));
    }
    if(g_LogoIconSmall)
    {
        SetClassLongPtrW(gameWindow,GCLP_HICONSM,reinterpret_cast<LONG_PTR>(g_LogoIconSmall));
        SendMessageW(gameWindow,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(g_LogoIconSmall));
    }
    Gdiplus::GdiplusStartupInput startup;
    if(Gdiplus::GdiplusStartup(&g_LogoGdiplusToken,&startup,nullptr)!=Gdiplus::Ok) return;
    wchar_t module[MAX_PATH]={};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);dir.resize(dir.find_last_of(L"\\/")+1);
    const std::wstring roots[]={dir+L"..\\SimpleGame\\Assets\\",
        dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",
        L"SimpleGame\\Assets\\",L"Assets\\"};
    for(const auto& root:roots)
    {
        auto image=new Gdiplus::Bitmap((root+L"reascend-logo.png").c_str());
        if(image->GetLastStatus()==Gdiplus::Ok)
        {
            g_LogoBitmap=image;
            std::wcout<<L"Game logo: "<<(root+L"reascend-logo.png")<<std::endl;
            break;
        }
        delete image;
    }
    for(const auto& root:roots) {
        auto atlas=std::make_unique<Gdiplus::Bitmap>((root+ItemArt::Filename).c_str());
        if(atlas->GetLastStatus()==Gdiplus::Ok) {g_ItemAtlas=std::move(atlas);break;}
    }
    if(!g_LogoBitmap) {std::cerr<<"Game logo asset missing\n";return;}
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

void DrawItemImage(HDC dc,int item,int x,int y,int size)
{
    if(!g_ItemAtlas || item<0 || item>=ItemArt::Count) return;
    POINT ends[]={{x,y},{x+size,y+size}};
    LPtoDP(dc,ends,2);
    const int saved=SaveDC(dc);
    SetMapMode(dc,MM_TEXT);
    {
        Gdiplus::Graphics graphics(dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        const float w=float(g_ItemAtlas->GetWidth())/ItemArt::Columns,h=float(g_ItemAtlas->GetHeight())/ItemArt::Rows;
        const Gdiplus::RectF dest(float(ends[0].x),float(ends[0].y),float(ends[1].x-ends[0].x),float(ends[1].y-ends[0].y));
        graphics.DrawImage(g_ItemAtlas.get(),dest,(item%ItemArt::Columns)*w+1,(item/ItemArt::Columns)*h+1,w-2,h-2,Gdiplus::UnitPixel);
    }
    RestoreDC(dc,saved);
}

RECT BagCell(int slot,int width) {
    const int x=12+slot%2*((width-24)/2),y=35+slot/2*55;
    return {x,y,x+(width-24)/2-4,y+52};
}

void DrawBagPanel(HDC dc,int width)
{
    RECT title={14,6,width-12,32};
    SelectObject(dc,g_DetailFont);
    DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&title,DT_SINGLELINE|DT_NOPREFIX);
    RECT hint={width/3,6,width-212,32};
    DrawTextW(dc,L"물품 클릭 또는 1–4 사용",-1,&hint,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    RECT next={width-200,6,width-100,32},close={width-96,6,width-12,32};
    DrawTextW(dc,L"다음 Space",-1,&next,DT_CENTER|DT_SINGLELINE);
    DrawTextW(dc,L"닫기 B",-1,&close,DT_CENTER|DT_SINGLELINE);
    const auto& items=g_World->BagItems();
    if(items.empty()) {
        RECT empty={18,55,width-16,100};
        DrawTextW(dc,L"배낭이 비었습니다. 채집할 곳이나 보급품 곁에서 F를 누르세요.",-1,&empty,DT_WORDBREAK);
    }
    for(int slot=0;slot<4;++slot) {
        const int index=g_World->BagPage()*4+slot;
        if(index>=int(items.size())) break;
        const auto& entry=items[index];
        RECT cell=BagCell(slot,width);
        HBRUSH brush=CreateSolidBrush(RGB(32,43,48));FillRect(dc,&cell,brush);DeleteObject(brush);
        DrawItemImage(dc,entry.item,cell.left+4,cell.top+3,46);
        cell.left+=57;cell.top+=4;
        std::wstring name=std::to_wstring(slot+1)+L"   "+ItemArt::Name(entry.item);
        name+=(entry.item==ItemArt::Pistol?L" · 장탄 ":L" ×")+std::to_wstring(entry.count);
        if(entry.stored) name+=L" · 보관 "+std::to_wstring(entry.stored);
        SelectObject(dc,g_DetailFont);SetTextColor(dc,RGB(232,233,222));
        DrawTextW(dc,name.c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        cell.top+=23;SelectObject(dc,g_LabelFont);SetTextColor(dc,RGB(174,202,195));
        DrawTextW(dc,entry.action.c_str(),-1,&cell,DT_SINGLELINE|DT_NOPREFIX);
    }
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if(message==WM_ERASEBKGND) return 1;
    const bool bag=(window==g_DialogueWindow && g_World && g_World->BagOpen());
    if(message==WM_NCHITTEST) return bag?HTCLIENT:HTTRANSPARENT;
    if(bag && message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(bag && message==WM_LBUTTONUP) {
        RECT area;GetClientRect(window,&area);
        POINT point={LONG(short(LOWORD(lParam))/g_UiScale),LONG(short(HIWORD(lParam))/g_UiScale)};
        const int width=int(std::lround(area.right/g_UiScale));
        if(point.y>=4 && point.y<32 && point.x>=width-200) {
            if(point.x>=width-96) g_World->DismissDialogue();
            else g_World->NextDialoguePage();
            return 0;
        }
        for(int slot=0;slot<4;++slot) {
            RECT cell=BagCell(slot,int(std::lround(area.right/g_UiScale)));
            if(PtInRect(&cell,point)) {g_World->UseBagSlot(slot);break;}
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
		HBRUSH background=CreateSolidBrush(RGB(16,23,28));
		FillRect(dc,&area,background); DeleteObject(background);
		HPEN pen=CreatePen(PS_SOLID,1,RGB(55,73,78));
		HGDIOBJ oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
		RoundRect(dc,1,1,area.right-1,area.bottom-1,12,12);
		SelectObject(dc,oldBrush); SelectObject(dc,oldPen); DeleteObject(pen);
		SetBkMode(dc,TRANSPARENT);
		HGDIOBJ oldFont=SelectObject(dc,g_UiFont);
		SetTextColor(dc,RGB(218,226,220));
		if(window==g_StatusWindow)
		{
			RECT title={14,10,210,34};
			SetTextColor(dc,RGB(151,189,187));
			DrawTextW(dc,L"생존 상태",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
			const wchar_t* labels[]={L"체력",L"기력",L"수분",L"오염",L"포만",L"피로"};
			const COLORREF colors[]={RGB(210,102,88),RGB(96,179,154),RGB(107,163,202),RGB(198,167,99),RGB(154,182,102),RGB(168,146,194)};
			for(int i=0;i<6;++i)
			{
				const int y=38+i*30;
				RECT label={14,y,100,y+23},value={148,y,208,y+23};
				SetTextColor(dc,RGB(209,218,215));
				DrawTextW(dc,labels[i],-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
				const std::wstring number=std::to_wstring(g_StatusValues[i]);
				DrawTextW(dc,number.c_str(),-1,&value,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
				RECT track={14,y+23,208,y+26};
				HBRUSH brush=CreateSolidBrush(RGB(40,53,59)); FillRect(dc,&track,brush); DeleteObject(brush);
				track.right=14+194*g_StatusValues[i]/100;
				brush=CreateSolidBrush(colors[i]); FillRect(dc,&track,brush); DeleteObject(brush);
			}
		}
		else if(window==g_EquipmentWindow)
		{
			RECT title={14,10,280,33}; SetTextColor(dc,RGB(151,189,187));
			DrawTextW(dc,L"장비 · 탐험",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
			RECT content={14,38,area.right-14,area.bottom-10}; SetTextColor(dc,RGB(209,218,215));
			DrawTextW(dc,g_EquipmentText.c_str(),-1,&content,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
		}
		else if(bag) DrawBagPanel(dc,logicalWidth);
		else if(g_InspectionVisible)
		{
			DrawInspectionPanel(dc);
		}
		else
		{
			RECT accent={0,12,3,area.bottom-12};
			HBRUSH brush=CreateSolidBrush(RGB(192,157,91)); FillRect(dc,&accent,brush); DeleteObject(brush);
			InflateRect(&area,-16,-10);
            if(g_World && g_World->FeedbackItem()>=0) {
                DrawItemImage(dc,g_World->FeedbackItem(),area.left,area.top,52);
                area.left+=62;
            }
			DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&area,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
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
	const auto values=g_World->GetHudValues();
	if(values!=g_StatusValues) {g_StatusValues=values;InvalidateRect(g_StatusWindow,nullptr,FALSE);}
	const auto& equipment=g_World->GetEquipmentText();
	if(equipment!=g_EquipmentText) {g_EquipmentText=equipment;InvalidateRect(g_EquipmentWindow,nullptr,FALSE);}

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
    const unsigned revision=g_World->BagOpen()?g_World->BagRevision():0;
    if(dialogue==g_VisibleDialogue && inspection==g_InspectionVisible && revision==drawnBagRevision) return;
    drawnBagRevision=revision;
	const bool wasVisible=!g_VisibleDialogue.empty();
	g_VisibleDialogue=dialogue;
	if(inspection!=g_InspectionVisible) {
		g_InspectionVisible=inspection;
		const auto panel=GameLayout::ForWindow(g_WindowWidth,g_WindowHeight,inspection).dialogue;
		SetWindowPos(g_DialogueWindow,nullptr,panel.x,panel.y,panel.width,panel.height,SWP_NOZORDER|SWP_NOACTIVATE);
	}
	if(!wasVisible) SetDialogueVisibility(true);
	InvalidateRect(g_DialogueWindow, nullptr, FALSE);
}

void ChangeViewZoom(int direction)
{
    const int level=(std::max)(0,(std::min)(WorldContent::kClosestZoomLevel,g_ZoomLevel+direction));
    if(level==g_ZoomLevel) return;
    g_ZoomLevel=level;
    ResizeGame(g_WindowWidth,g_WindowHeight);
}

void KeyInput(GLFWwindow*, int key, int, int action, int mods)
{
	if (action != GLFW_PRESS) return;
    if(key==GLFW_KEY_EQUAL || key==GLFW_KEY_KP_ADD) {ChangeViewZoom(1);return;}
    if(key==GLFW_KEY_MINUS || key==GLFW_KEY_KP_SUBTRACT) {ChangeViewZoom(-1);return;}
	if (key == GLFW_KEY_N)
	{
		auto* previous = g_World;
		g_World = new PrototypeWorld(g_Renderer, g_ViewWidth, g_ViewHeight);
		delete previous;
		g_World->EnableBackgroundPrefetch();
		g_StatusValues = {{-1,-1,-1,-1,-1,-1}};
		g_EquipmentText.clear();
        std::cout << "[월드 생성] 새 시드 " << g_World->GetWorldSeed() << "\n";
		return;
	}

	if(key==GLFW_KEY_R && (mods & GLFW_MOD_SHIFT)) {g_World->ToggleSleep();return;}
    if(g_World->IsSleeping() && key!=GLFW_KEY_F5 && key!=GLFW_KEY_F9) return;
    if (key == GLFW_KEY_ESCAPE) g_World->DismissDialogue();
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
    if(g_World->BagOpen() && key>=GLFW_KEY_1 && key<=GLFW_KEY_4) {
        g_World->UseBagSlot(key-GLFW_KEY_1);return;
    }
    if (key == GLFW_KEY_LEFT_CONTROL) g_World->BlockSupplyGuard();
	if (key == GLFW_KEY_V) g_World->StoreResources();
	if (key == GLFW_KEY_ENTER) g_World->ServiceWaterPump();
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
        wchar_t directory[32768];
        DWORD length=GetEnvironmentVariableW(L"LOCALAPPDATA",directory,32768);
        std::wstring path;
        if(length && length<32768) {
            path=std::wstring(directory)+L"\\Reascend";
            CreateDirectoryW(path.c_str(),nullptr);
            path+=L"\\personal-world.save";
        }
        if(key==GLFW_KEY_F5) g_World->SaveGame(path);
        else {
            auto restored=PrototypeWorld::LoadGame(path,g_Renderer,g_ViewWidth,g_ViewHeight);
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
	if (key == GLFW_KEY_J) g_World->ShowJournal();
	if (key == GLFW_KEY_H) g_World->ShowLocation();
	if (key == GLFW_KEY_M) g_World->ReceiveMorse();

	if (key == GLFW_KEY_E) g_World->Interact((mods & GLFW_MOD_SHIFT)!=0);
	if (key == GLFW_KEY_I) g_World->ShowVillage();
	if (key == GLFW_KEY_Y) {
        if(mods & GLFW_MOD_ALT) g_World->ExchangeCrop(true);
        else if(mods & GLFW_MOD_CONTROL) g_World->ExchangeCrop(false);
        else g_World->HelpResident((mods & GLFW_MOD_SHIFT)!=0);
    }
	if (key == GLFW_KEY_P) g_World->PioneerKnowledge();
	if (key == GLFW_KEY_U) g_World->ShareKnowledge();

	if (key == GLFW_KEY_R) g_World->BroadcastSignal();

	if (key == GLFW_KEY_F) { if(mods & GLFW_MOD_SHIFT) g_World->EatCrop(); else g_World->QuickCollect(); }

	if (key == GLFW_KEY_Z) g_World->MeleeAttack();

	if (key == GLFW_KEY_X) g_World->RangedAttack();

	if (key == GLFW_KEY_C) g_World->Reload();
}

void UpdateMovement(GLFWwindow* window)
{
    const int keys[][2] = {
        {GLFW_KEY_A, GLFW_KEY_LEFT}, {GLFW_KEY_D, GLFW_KEY_RIGHT},
        {GLFW_KEY_W, GLFW_KEY_UP}, {GLFW_KEY_S, GLFW_KEY_DOWN}
    };
    for (int direction = 0; direction < 4; ++direction)
        g_World->SetMoveKey(direction, glfwGetKey(window, keys[direction][0]) == GLFW_PRESS ||
            glfwGetKey(window, keys[direction][1]) == GLFW_PRESS);

    g_World->SetRunKey(glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS);
}

struct MovementPollSample {
    double queueMs = 0.0;
    double dispatchMs = 0.0;
    double glfwMs = 0.0;
    unsigned movementKeydowns = 0;
};

static bool IsMovementKeydown(const MSG& message, HWND gameWindow)
{
    return message.hwnd == gameWindow && message.message == WM_KEYDOWN &&
        (message.wParam == 'W' || message.wParam == 'A' ||
         message.wParam == 'S' || message.wParam == 'D');
}

static void PollGameEvents(HWND gameWindow, double& nextIdlePoll, MovementPollSample* sample)
{
    const double started = glfwGetTime();
    const DWORD pending = HIWORD(GetQueueStatus(QS_ALLINPUT));
    // GLFW also maintains modifier and cursor state. Service that work on a
    // short deadline when idle, and process all pending Windows input immediately.
    if (!pending && started < nextIdlePoll) {
        if (sample) sample->queueMs = (glfwGetTime() - started) * 1000.0;
        return;
    }
    nextIdlePoll = started + 0.004;
    // The game window accepts physical keys only. Movement keydowns do not
    // need TranslateMessage to post an extra WM_CHAR back to this thread.
    // Process only a contiguous prefix, leaving other windows, shortcuts,
    // IME and quit messages, as well as platform housekeeping, to GLFW.
    if (pending & (QS_KEY | QS_POSTMESSAGE)) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE) &&
               IsMovementKeydown(message, gameWindow)) {
            if (GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0) break;
            if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) break;
            // Peeking may deliver sent messages reentrantly. If one posted
            // quit, hand it back to the GLFW quit handler.
            if (message.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(message.wParam));
                break;
            }
            const double dispatchStarted = sample ? glfwGetTime() : 0.0;
            if (IsMovementKeydown(message, gameWindow)) {
                if (sample) ++sample->movementKeydowns;
            } else {
                TranslateMessage(&message);
            }
            DispatchMessageW(&message);
            if (sample) sample->dispatchMs += (glfwGetTime() - dispatchStarted) * 1000.0;
        }
    }
    const double beforeGlfw = sample ? glfwGetTime() : 0.0;
    glfwPollEvents();
    if (sample) {
        sample->queueMs = (beforeGlfw - started) * 1000.0 - sample->dispatchMs;
        sample->glfwMs = (glfwGetTime() - beforeGlfw) * 1000.0;
    }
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
    bool launchMonitoring=true;
    bool profileGpu=false;
    bool profilePresent=false;
    bool profileStages=false;
    std::string frameProfilePath;
    for(int argument=1;argument<argc;++argument)
    {
        const std::string option(argv[argument]);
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
	GlfwWindow context(1280, 720, "RE:ASCEND", false, 80, 80);
	GLFWwindow* window = context.Get();
	if (!window) return 1;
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
	InitializeGameLogo(gameWindow);
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 90, 548, 1100, 152, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
	g_OriginalDialogueWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_DialogueWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DialogueWindowProc)));
	g_UiFont=CreateFontW(21,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_TitleFont=CreateFontW(22,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_DetailFont=CreateFontW(18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_LabelFont=CreateFontW(14,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_StatusWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,18,18,224,224,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	g_EquipmentWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,928,18,334,180,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	SetWindowLongPtrW(g_StatusWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	SetWindowLongPtrW(g_EquipmentWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));

    g_World = useSeed?new PrototypeWorld(g_Renderer,1280,720,requestedSeed):
        new PrototypeWorld(g_Renderer, 1280, 720);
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
    glfwSetScrollCallback(window,[](GLFWwindow*,double,double delta) {
        if(delta!=0.) ChangeViewZoom(delta>0.?1:-1);
    });
	UpdateDialogueWindow();
	UpdateHudWindows();
	// Prepare the first playable scene while the window is still hidden.
	const auto firstFrameStart=StartupClock::now();
	g_Renderer->SetWarmNearbyModels(true);
	g_World->Render(static_cast<float>(glfwGetTime()));
	g_Renderer->SetWarmNearbyModels(false);
	glFinish();
	glfwSwapBuffers(window);
	const auto firstFrameReady=StartupClock::now();
	glfwShowWindow(window);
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
	struct FrameSample {
		double time, frame, events, update, render, swap, monitoring, hud;
		std::array<float,4> positions;
		unsigned backgroundRevision;
		double gpuRenderMs=-1.0;
		unsigned outstandingGpuQueries=0;
		double presentProbeMs=0.0;
		int previousGpuReadyAtRender=-1,previousGpuReadyAtSwap=-1;
		int previousGpuReadyAfterSwap=-1,currentGpuReadyAfterSwap=-1;
		int currentGpuReadyAtSwap=-1;
		double queryReadbackMs=0,preSwapProbeMs=0,postSwapProbeMs=0;
		double flushMs=0;
		double swapStartIntervalMs=-1;
		LONGLONG swapThreadCycles=-1;
		int swapCpuBefore=-1,swapCpuAfter=-1;
	};
	std::vector<FrameSample> frameSamples;
	struct StageSample {
		PrototypeWorld::RenderStageProfile world;
		double gpuBackgroundMs=-1.0;
		std::size_t backgroundTriangles=0;
		unsigned modelDraws=0,modelTriangles=0;
		Renderer::SubmissionProfile submission;
		Win32EventProfile::Sample events,hud;
		MovementPollSample movementPoll;
		double dialogueMs=0,statusMs=0;
		bool dialogueChanged=false;
	};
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
    auto writeRows=[&](std::vector<FrameSample> frames,std::vector<StageSample> stages) {
		for(size_t i=0;i<frames.size();++i) {
			const auto& s=frames[i];
			frameProfile << s.time << ',' << s.frame*1000 << ',' << s.events*1000 << ',' << s.update*1000 << ','
				<< s.render*1000 << ',' << s.swap*1000 << ',' << s.monitoring*1000 << ',' << s.hud*1000;
			for(float p:s.positions) frameProfile << ',' << p;
			frameProfile << ',' << s.backgroundRevision << ',' << s.gpuRenderMs << ',' << s.outstandingGpuQueries;
			if(profilePresent)
				frameProfile << ',' << s.presentProbeMs << ',' << s.previousGpuReadyAtRender << ','
					<< s.previousGpuReadyAtSwap << ',' << s.previousGpuReadyAfterSwap << ',' << s.currentGpuReadyAfterSwap
					<< ',' << s.currentGpuReadyAtSwap << ',' << s.queryReadbackMs << ',' << s.preSwapProbeMs
					<< ',' << s.postSwapProbeMs << ',' << s.swapStartIntervalMs << ',' << s.swapThreadCycles
					<< ',' << s.swapCpuBefore << ',' << s.swapCpuAfter << ',' << s.flushMs;
			if(profileStages) {
				const auto& t=stages[i];
				frameProfile << ',' << t.world.setupMs << ',' << t.world.backgroundPreparationMs << ',' << t.world.groundMs
					<< ',' << t.world.backgroundDrawMs << ',' << t.world.actorsMs << ',' << t.world.frameEndMs
					<< ',' << t.submission.batchSetupMs << ',' << t.submission.vaoQueryMs << ',' << t.submission.bufferUploadMs
					<< ',' << t.submission.batchDrawMs << ',' << t.submission.postMs
					<< ',' << t.events.handledMs << ',' << t.events.slowestMs << ',' << t.events.messageCount << ',' << t.events.queuedCount
					<< ',' << t.events.slowestMessage << ',' << t.events.slowestWindow << ',' << t.events.lastQueuedMessage
					<< ',' << t.movementPoll.queueMs << ',' << t.movementPoll.dispatchMs << ',' << t.movementPoll.glfwMs
					<< ',' << t.movementPoll.movementKeydowns << ',' << t.events.queuedKeys << ',' << t.events.queuedCharacters
					<< ',' << t.hud.handledMs << ',' << t.hud.slowestMs << ',' << t.hud.slowestMessage << ',' << t.hud.slowestWindow
					<< ',' << t.dialogueMs << ',' << t.statusMs << ',' << t.dialogueChanged
					<< ',' << t.gpuBackgroundMs << ',' << t.backgroundTriangles << ',' << t.modelDraws << ',' << t.modelTriangles;
			}
			frameProfile << '\n';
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
        profileWriter=std::async(std::launch::async,writeRows,std::move(frames),std::move(stages));
    };
	if(profiling) {
		frameSamples.reserve(512);
		frameProfile << "seconds,frame_ms,events_ms,update_ms,render_ms,swap_ms,monitor_ms,hud_ms,player_x,player_y,camera_x,camera_y,background_revision,gpu_render_ms,outstanding_gpu_queries";
		if(profilePresent)
			frameProfile << ",present_probe_ms,prev_gpu_ready_at_render,prev_gpu_ready_at_swap,prev_gpu_ready_after_swap,gpu_ready_after_swap,gpu_ready_at_swap"
				<< ",gpu_query_readback_ms,pre_swap_probe_ms,post_swap_probe_ms,swap_start_interval_ms,swap_thread_cycles,swap_cpu_before,swap_cpu_after,submit_flush_ms";
		if(profileStages)
			frameProfile << ",setup_ms,background_prepare_ms,ground_ms,background_draw_ms,actors_ms,frame_end_ms"
				<< ",batch_setup_ms,vao_query_ms,vbo_upload_ms,batch_draw_ms,postprocess_ms"
				<< ",event_wndproc_ms,event_max_message_ms,event_messages,event_queue_messages,event_max_msg,event_max_window,event_last_queued_msg"
				<< ",event_movement_queue_ms,event_movement_dispatch_ms,event_glfw_poll_ms,event_movement_keydowns,event_queued_keys,event_queued_chars"
				<< ",hud_wndproc_ms,hud_max_message_ms,hud_max_msg,hud_max_window,dialogue_update_ms,status_update_ms,dialogue_visibility_changed,gpu_background_ms,background_triangles,model_draws,model_triangles";
		frameProfile << '\n' << std::fixed << std::setprecision(6);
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
	while (!glfwWindowShouldClose(window))
	{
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
		if (glfwGetWindowAttrib(window, GLFW_ICONIFIED))
		{
			glfwWaitEvents();
			lastFrame = glfwGetTime();
			continue;
		}
		const double now = glfwGetTime();
		const float delta = static_cast<float>((std::min)(now - lastFrame, 0.1));
		lastFrame = now;
		UpdateMovement(window);
		g_World->Update(delta);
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
		if(monitoring && now>=nextSnapshot) {
			g_World->PublishMonitoringSnapshot();
			nextSnapshot=now+1.0;
		}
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
	if(profiling) {
		if(previousDraw) glDeleteSync(previousDraw);
		if(profileGpu) {
			collectGpuTimes();
			glDeleteQueries(static_cast<GLsizei>(gpuQueries.size()),gpuQueries.data());
			if(profileStages) glDeleteQueries(static_cast<GLsizei>(backgroundGpuQueries.size()),backgroundGpuQueries.data());
		}
		gpuPending=0;
        if(profileWriter.valid()) profileWriter.get();
        writeRows(std::move(frameSamples),std::move(stageSamples));
	}

    // Subclass callbacks may read the world, fonts and bitmaps during WM_DESTROY.
    for(HWND child : {g_DialogueWindow,g_StatusWindow,g_EquipmentWindow,g_LogoWindow})
        if(child && IsWindow(child)) DestroyWindow(child);
    g_DialogueWindow=g_StatusWindow=g_EquipmentWindow=g_LogoWindow=nullptr;

	if(g_UiFont) DeleteObject(g_UiFont);
	if(g_TitleFont) DeleteObject(g_TitleFont);
	if(g_DetailFont) DeleteObject(g_DetailFont);
	if(g_LabelFont) DeleteObject(g_LabelFont);
	if(g_LogoIconBig) DestroyIcon(g_LogoIconBig);
	if(g_LogoIconSmall) DestroyIcon(g_LogoIconSmall);
	g_ItemAtlas.reset();
	g_ScaledLogoBitmap.reset();
	delete g_LogoBitmap;
	if(g_LogoGdiplusToken) Gdiplus::GdiplusShutdown(g_LogoGdiplusToken);
	delete g_World;
	delete g_Renderer;
	return 0;
}
