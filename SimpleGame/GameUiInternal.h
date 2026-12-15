#pragma once
#include "GameUi.h"
#include <Windows.h>
#include <memory>
#include <string>

class HudArtwork;

namespace GameUi {
// Shared by the native panels. Lifetime is managed in GameUi.cpp.
extern PrototypeWorld* g_World;
extern HWND g_DialogueWindow;
extern HFONT g_UiFont,g_TitleFont,g_DetailFont,g_LabelFont;
extern float g_UiScale;
extern std::wstring g_VisibleDialogue;
extern std::unique_ptr<HudArtwork> g_Artwork;
std::wstring ControlHint(const std::wstring& raw);
void DrawActionButton(HDC dc,RECT bounds,const wchar_t* label,bool selected=false);
void HudLabel(HDC dc,RECT bounds,const std::wstring& text,COLORREF ink,HFONT font,UINT align=DT_LEFT);
std::wstring ClockText(int minute);

// Map and transit
extern HWND addressEdit;
extern bool addressChanged;
extern int hoveredBuilding;
constexpr COLORREF AddressBackground=RGB(34,56,63);
void LookupAddress();
void SyncAddressEdit();
void CancelMapGesture();
void MapWheel(POINT screen,float turns);
bool MapMouse(HWND window,UINT message,WPARAM buttons,LPARAM packed);
void DrawMiniMap(HDC dc);
void StreetMapPanel(HDC dc,int width,const POINT* hit=nullptr,const POINT* pixel=nullptr);
void TransitPanel(HDC dc,int width,const POINT* hit=nullptr);

// Inventory, crafting and exchange
struct BagDrag {
    int slot=-1;
    unsigned revision=0;
    POINT start{};
    bool moving=false;
    int target=-1;
};
struct StockSelection {
    int item=-1,side=0,count=1,limit=0;
    unsigned revision=0;
    PrototypeWorld* world=nullptr;
};
extern BagDrag bagDrag;
extern StockSelection stockChoice;
extern int bagChoice;
extern unsigned bagChoiceRevision;
int BagChoice();
bool BagWheel(POINT p,float turns);
int BagDropTarget(POINT point,int width);
RECT BagCell(int slot,int width);
RECT BagOption(int action,int width);
RECT BagDestination(int destination,int width);
RECT BagFilterButton();
RECT BagCraftButton(int width);
RECT BackpackButton(int width);
RECT PanelCloseButton(int width);
RECT PanelNextButton(int width);
RECT PreviousPageButton(int width,int height);
RECT InvestigationButton(int i,int height);
void DrawBagPanel(HDC dc,int width);
void DrawCraftPanel(HDC dc,int width);
void ClickCraftPanel(int width,POINT point);
void StoragePanel(HDC dc,int width,const POINT* hit=nullptr);
void ResidentPanel(HDC dc,int width,const POINT* hit=nullptr);
}
