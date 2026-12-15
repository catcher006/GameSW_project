#include "stdafx.h"
#include "GameUiInternal.h"
#include "PrototypeWorld.h"
#include "ItemArt.h"
#include "HudArtwork.h"
#include <algorithm>
#include <cmath>

namespace GameUi {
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
    const bool over=HoveredControl(area);
    const auto shade=over?Theme::hover:selected?Theme::active:Theme::surface;
    const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto previous=SetDCBrushColor(dc,shade);
    FillRect(dc,&area,brush);
    Theme::fill(dc,{area.left+4,area.top+2,area.left+54,area.bottom-2},Theme::base);
    if(selected || caution || over) {
        RECT edge=area;edge.right=edge.left+3;
        SetDCBrushColor(dc,caution?RGB(255,161,111):over?Theme::gold:Theme::mint);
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

void ResidentPanel(HDC dc,int width,const POINT* hit)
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

BagDrag bagDrag;
RECT BagDestination(int destination,int width)
{
    const int y=g_World->BagResult().empty()?147:189;
    const int cell=(width-24)/3;
    return {12+cell*destination,y,8+cell*(destination+1),y+34};
}

int BagDropTarget(POINT point,int width)
{
    for(int target=0;target<(g_World->Riding()?1:3);++target) {
        const auto r=BagDestination(target,width);
        if(PtInRect(&r,point)) return target;
    }
    return -1;
}

// Use the same logical rectangles for drawing and hit testing at every HUD scale.
StockSelection stockChoice;

void StoragePanel(HDC dc,int width,const POINT* hit)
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
        HudLabel(dc,{16,380,width-16,416},result.empty()?L"물품 선택 후 하단에서 휠로 수량 조절":result,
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
    const auto& items=g_World->BagItems();
    if(width>=1030 && !items.empty()) {
        RECT hint={width/3,6,width-486,32};
        SetTextColor(dc,RGB(184,207,201));
        DrawTextW(dc,width>=1160?L"클릭 사용 · 우클릭 선택 · 휠 이동":L"우클릭 선택",-1,&hint,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    }
    const bool riding=g_World->Riding();
    if(!riding) DrawActionButton(dc,BagCraftButton(width),L"제작");
    RECT backpack=BackpackButton(width);
    const wchar_t* action=g_World->BackpackEquipped()?L"5  배낭 내려놓기":L"5  배낭 줍기";
    if(!riding) DrawActionButton(dc,backpack,action,true);
    RECT next=PanelNextButton(width),close=PanelCloseButton(width);
    if(items.size()>4) DrawActionButton(dc,next,L"다음 Space");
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
    if(items.empty()) {
        const bool filtered=g_World->FilteringBag();
        Theme::fill(dc,{12,42,width-12,139},RGB(15,26,39));
        HudLabel(dc,{16,56,width-16,90},filtered?L"이 분류에 물품이 없습니다":L"배낭이 비어 있습니다",Theme::paper,g_TitleFont,DT_CENTER);
        HudLabel(dc,{16,90,width-16,121},filtered?L"0 키로 다른 분류를 확인하세요":riding?L"하차 후 물품을 수집할 수 있습니다":L"물품 가까이에서 F를 눌러 수집하세요",RGB(166,191,204),g_LabelFont,DT_CENTER);
        if(!riding) DrawActionButton(dc,BagDestination(1,width),L"개인 보관함 열기");
        return;
    }
    const wchar_t* labels[]={L"장착 · 들기",L"개인 보관함 열기",L"바닥에 놓기"};
    const int selected=BagChoice();
    if(selected>=0) {
        const wchar_t* options[]={L"장착 · 들기",L"보관함 열기",L"위치 지정",L"수선",L"취소"};
        for(int i=0;i<5;++i) if(!riding || (i!=1 && i!=2)) DrawActionButton(dc,BagOption(i,width),options[i]);
    } else for(int i=0;i<(riding?1:3);++i)
        DrawActionButton(dc,BagDestination(i,width),labels[i],bagDrag.target==i);
    for(int slot=0;slot<4;++slot) {
        const int index=g_World->BagPage()*4+slot;
        if(index>=int(items.size())) break;
        const auto& entry=items[index];
        RECT cell=BagCell(slot,width);
        DrawItemRow(dc,cell,entry.item,slot==selected || (bagDrag.moving && slot==bagDrag.slot) || (entry.item==g_World->Outfit() && entry.count>0),entry.lowCondition);
        cell.left+=62;cell.right-=6;cell.top+=4;
        std::wstring name=std::to_wstring(slot+1)+L"   "+ItemArt::Name(entry.item);
        name+=(entry.item==ItemArt::Pistol?L" · 장탄 ":L" ×")+std::to_wstring(entry.count);
        if(entry.stored) name+=L" · 보관 "+std::to_wstring(entry.stored);
        SelectObject(dc,g_DetailFont);SetTextColor(dc,RGB(232,233,222));
        DrawTextW(dc,name.c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        cell.top+=23;SelectObject(dc,g_LabelFont);SetTextColor(dc,RGB(174,202,195));
        DrawTextW(dc,ControlHint(entry.action).c_str(),-1,&cell,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
}

bool BagWheel(POINT p,float turns)
{
    if(!g_World || !g_World->BagOpen() || Paused() || !g_DialogueWindow) return false;
    ScreenToClient(g_DialogueWindow,&p);
    RECT client{};GetClientRect(g_DialogueWindow,&client);
    if(!PtInRect(&client,p)) return false;
    if(bagDrag.slot>=0 || BagChoice()>=0) return true;
    const bool storage=g_World->StorageOpen();
    const bool quantity=storage && stockChoice.world==g_World &&
        stockChoice.revision==g_World->BagRevision() && stockChoice.item>=0 &&
        p.y>=int(374*g_UiScale);
    const int target=quantity?3:storage?1+int(p.x>=client.right/2):0;
    static int lastTarget=-1;
    static float remainder=0;
    if(target!=lastTarget || turns*remainder<0.f) remainder=0;
    lastTarget=target;
    remainder+=turns;
    const int steps=int(remainder);
    if(!steps) return true;
    remainder-=steps;
    if(quantity) {
        stockChoice.count=(std::max)(1,(std::min)(stockChoice.limit,stockChoice.count+steps));
        InvalidateRect(g_DialogueWindow,nullptr,FALSE);
    } else if(storage) {
        const auto& shelf=g_World->Shelf(target==2);
        if((steps<0 && shelf.page+1<shelf.Pages()) || (steps>0 && shelf.page>0))
            g_World->TurnShelf(target==2,-steps);
    } else g_World->ScrollBag(-steps);
    return true;
}

} // namespace GameUi
