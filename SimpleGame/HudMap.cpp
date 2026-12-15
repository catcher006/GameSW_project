#include "stdafx.h"
#include "GameUiInternal.h"
#include <commctrl.h>
#include "PrototypeWorld.h"
#include "ItemArt.h"
#include "HudArtwork.h"
#include <algorithm>
#include <cmath>

namespace GameUi {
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
    Theme::fill(dc,{11,35,13+M::Width,37+M::Height},Theme::line);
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
    Theme::fill(dc,{184,155,212,177},Theme::surface);
    HudLabel(dc,{184,155,212,177},L"M",Theme::gold,g_LabelFont,DT_CENTER);
}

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

void StreetMapPanel(HDC dc,int width,const POINT* hit,const POINT* pixel)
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
    const bool paged=m.places.size()>Map::Rows;
    if(paged && button({width-224,381,width-123,413},L"이전")) {g_World->ChangeMapPage(-1);return;}
    if(paged && button({width-115,381,width-14,413},L"다음")) {g_World->ChangeMapPage(1);return;}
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
        Theme::fill(dc,{mapArea.left-1,mapArea.top-1,mapArea.right+1,mapArea.bottom+1},Theme::line);
        PaintMap(dc,mapArea,m);
        label({left+98,378,left+size,413},L"드래그 이동   ·   휠 확대/축소",muted,g_LabelFont,DT_CENTER);
        if(!paged) label({x+14,377,width-14,416},L"기록된 장소   "+std::to_wstring(m.places.size())+L"곳",muted,g_LabelFont);
        else label({x+14,377,width-230,416},std::to_wstring(m.first/Map::Rows+1)+L" / "+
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
        Theme::fill(dc,{entry.left,y+6,entry.left+3,y+44},PlaceColor(p.kind));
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

HWND addressEdit=nullptr;
bool addressChanged=false;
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
    if(!g_World || !g_World->TransitOpen() || g_World->MapView().choosing || Paused()) {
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

void TransitPanel(HDC dc,int width,const POINT* hit)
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
    label({x,130,width-117,155},L"에너지 셀  "+std::to_wstring(g_World->CellsInBag())+L"개",muted,g_LabelFont);
    if(button({width-116,106,width-14,150},L"셀 충전")) {g_World->ChargeTransit();return;}
    label({x,155,width-14,182},L"셀 1개당 4 km  ·  최대 16 km",muted,g_LabelFont);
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
struct MapGesture {
    bool active=false,dragging=false;
    POINT start{},last{};
    float du=0,dv=0;
} mapGesture;

// Mouse reports can arrive much faster than one map raster per frame.
// Flush before a zoom or release so the world point under the cursor is current.
void FlushMapDrag()
{
    if(!mapGesture.active || (!mapGesture.du && !mapGesture.dv)) return;
    if(g_World && g_World->MapCanvasOpen() && !Paused()) {
        g_World->MoveMap(mapGesture.du,mapGesture.dv);
        InvalidateRect(g_DialogueWindow,nullptr,FALSE);
    }
    mapGesture.du=mapGesture.dv=0;
}

void CancelMapGesture()
{
    if(!mapGesture.active) return;
    mapGesture={};
    if(g_DialogueWindow && GetCapture()==g_DialogueWindow) ReleaseCapture();
}

void MapWheel(POINT screen,float turns)
{
    if(!g_DialogueWindow || !g_World || !g_World->MapCanvasOpen() || Paused()) return;
    ScreenToClient(g_DialogueWindow,&screen);
    const MapTransform view(g_DialogueWindow);
    if(!PtInRect(&view.bounds,screen)) return;
    FlushMapDrag();
    if(mapGesture.active) mapGesture.dragging=true;
    const auto revision=g_World->BagRevision();
    g_World->ZoomMapAt((screen.x-view.bounds.left+.5f)/view.width(),
                       (screen.y-view.bounds.top+.5f)/view.height(),turns);
    if(revision==g_World->BagRevision()) return;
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
    if(!g_World || !g_World->MapOpen() || Paused()) return false;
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
    const int threshold=(std::max)(4,int(std::lround(4*g_UiScale)));
    if(!mapGesture.dragging && (abs(p.x-mapGesture.start.x)>=threshold || abs(p.y-mapGesture.start.y)>=threshold))
        mapGesture.dragging=true;
    if(mapGesture.dragging) {
        MapHover(window,-1);
        SetCursor(LoadCursor(nullptr,IDC_SIZEALL));
        if(p.x!=mapGesture.last.x || p.y!=mapGesture.last.y) {
            mapGesture.du+=float(p.x-mapGesture.last.x)/view.width();
            mapGesture.dv+=float(p.y-mapGesture.last.y)/view.height();
            mapGesture.last=p;
        }
    }
    if(message==WM_LBUTTONUP) {
        FlushMapDrag();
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

} // namespace GameUi
