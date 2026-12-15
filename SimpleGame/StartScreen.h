#pragma once
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <gdiplus.h>
#include "HudArtwork.h"

namespace StartScreen {
enum class Choice { Waiting, NewGame, Resume, Exit };
struct Menu {
    bool saved=false, intro=false, failed=false;
    std::wstring slotLabel;
    int slot=0;
    bool manual=false, rested=false, useRest=false;
    void setSlots(bool hasManual,bool hasRest) {
        manual=hasManual;rested=hasRest;saved=manual || rested;
        selected=saved?1:0;
    }
    void resumeSlot(bool rest) {
        if(choice!=Choice::Waiting || intro || !(rest?rested:manual)) return;
        useRest=rest;choice=Choice::Resume;
    }
    int selected=0;
    Choice choice=Choice::Waiting;

    bool enabled(int row) const {
        return row>=0 && row<(intro?2:3) && (intro || row!=1 || saved);
    }
    void move(int delta) {
        const int count=intro?2:3;
        do { selected=(selected+count+delta)%count; } while(!enabled(selected));
    }
    void back() {
        if(!intro) {selected=2;return;}
        intro=false;selected=0;
    }
    void activate(int row) {
        if(choice!=Choice::Waiting || !enabled(row)) return;
        if(intro) {
            if(row==0) choice=Choice::NewGame;
            else back();
        } else if(row==0) {
            intro=true;selected=0;
        } else {
            useRest=row==1 && !manual && rested;
            choice=row==1?Choice::Resume:Choice::Exit;
        }
    }
    void loadFailed() {
        choice=Choice::Waiting;failed=true;selected=0;
    }
};

struct Layout {
    int w,h,x,y,width,art;
    float scale;
    int px(int n) const {return int(std::lround(n*scale));}
    Layout(int widthPx,int heightPx):w(widthPx),h(heightPx) {
        scale=(std::min)(w/1100.f,h/650.f);
        width=px(366);
        x=w-px(438);
        y=(h-px(480))/2;
        art=(std::min)(x+px(18),int(h*1.25f));
    }
    RECT button(bool intro,int i) const {
        const int top=y+px((intro?306:162)+i*70);
        return {x,top,x+width,top+px(56)};
    }
    int hit(const Menu& m,POINT p) const {
        for(int i=0;i<3;++i) {
            const auto r=button(m.intro,i);
            if(m.enabled(i) && PtInRect(&r,p)) return i;
        }
        return -1;
    }
};

inline void paint(HDC dc,const Layout& l,const Menu& m,HudArtwork& artwork,const wchar_t* audioLabel=nullptr) {
    using namespace Gdiplus;
    if(l.w<2 || l.h<2 || l.art<1) return;
    const int state=SaveDC(dc);
    {
        Graphics g(dc);
        const Color night(8,15,24);
        g.Clear(night);
        if(auto* logo=artwork.PrepareLogo(l.art,l.art)) {
            const int left=(l.x-l.art)/2,top=(l.h-l.art)/2;
            g.DrawImage(logo,left,top,l.art,l.art);
            const Color clear(0,8,15,24);
            auto veil=[&](Rect band,Color from,Color to,LinearGradientMode mode) {
                if(band.Width<1 || band.Height<1) return;
                LinearGradientBrush shade(band,from,to,mode);
                shade.SetWrapMode(WrapModeTileFlipXY);
                g.FillRectangle(&shade,band);
            };
            const int edge=l.art/7;
            veil({left+l.art-edge,0,edge,l.h},clear,night,LinearGradientModeHorizontal);
            if(left>0) veil({left,0,edge,l.h},night,clear,LinearGradientModeHorizontal);
            if(top>0) {
                veil({0,top,l.w,edge},night,clear,LinearGradientModeVertical);
                veil({0,top+l.art-edge,l.w,edge},clear,night,LinearGradientModeVertical);
            }
        }
    }
    SetBkMode(dc,TRANSPARENT);
    const COLORREF paper=RGB(246,242,231),gold=RGB(255,204,142),muted=RGB(171,187,204);
    auto fill=[&](RECT r,COLORREF color) {
        auto brush=CreateSolidBrush(color);
        FillRect(dc,&r,brush);DeleteObject(brush);
    };
    auto text=[&](const wchar_t* label,int size,RECT r,COLORREF color,bool bold=false,UINT align=DT_LEFT) {
        auto font=CreateFontW(-l.px(size),0,0,0,bold?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Malgun Gothic");
        auto old=SelectObject(dc,font);
        SetTextColor(dc,color);
        DrawTextW(dc,label,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc,old);DeleteObject(font);
    };
    auto line=[&](int y,int height) {
        return RECT{l.x,l.y+l.px(y),l.x+l.width,l.y+l.px(y+height)};
    };
    auto inset=[&](RECT r,int amount) {r.left+=l.px(amount);r.right-=l.px(amount);return r;};
    const COLORREF rule=RGB(53,67,82);
    fill(line(26,1),rule);
    auto tag=line(10,32);
    tag.right=tag.left+l.px(m.intro?151:142);
    fill(tag,RGB(8,15,24));
    text(m.intro?L"P R O L O G U E":L"M A I N   M E N U",13,tag,gold,true);
    if(m.choice!=Choice::Waiting) {
        text(m.choice==Choice::Resume?L"기록을 불러오는 중":L"도시를 불러오는 중",30,line(68,60),paper,true);
        text(L"잠시만 기다려 주세요.",17,line(143,36),muted);
        RestoreDC(dc,state);return;
    }
    if(m.intro) {
        text(L"불이 꺼진 도시",35,line(49,55),paper,true);
        text(L"밤낮없이 돌아가던 기계들이 멈췄다.",17,line(114,32),paper);
        text(L"전기가 끊기고, 수도꼭지에서는",17,line(146,32),paper);
        text(L"더 이상 물이 나오지 않는다.",17,line(178,32),paper);
        fill({l.x,l.y+l.px(232),l.x+l.px(2),l.y+l.px(277)},gold);
        text(L"선반에서 물병을 챙기고 E로 현관을 열자.",15,inset(line(226,30),14),gold);
        text(L"공방에서 급수 시설 수리법을 배울 수 있다.",15,inset(line(253,30),14),muted);
    } else {
        text(L"다시, 도시로",39,line(43,63),paper,true);
        text(L"이웃과 함께 멈춰 버린 도시를 깨우세요.",16,line(107,30),muted);
    }
    const wchar_t* home[]={L"새 게임",m.rested && !m.manual?L"수면 저장 이어하기":L"이어하기",L"종료"};
    const wchar_t* story[]={L"탐험 시작",L"돌아가기"};
    for(int i=0;i<(m.intro?2:3);++i) {
        auto r=l.button(m.intro,i);
        const bool selected=i==m.selected;
        const bool enabled=m.enabled(i);
        const auto ink=selected?RGB(30,28,27):enabled?paper:RGB(130,147,164);
        fill(r,selected?gold:enabled?RGB(24,36,50):RGB(16,25,37));
        fill({r.left,r.bottom-1,r.right,r.bottom},selected?RGB(255,236,202):rule);
        {
            Graphics g(dc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.TranslateTransform(float(r.left+l.px(30)),float((r.top+r.bottom)/2));
            g.ScaleTransform(l.scale,l.scale);
            Pen pen(Color(255,GetRValue(ink),GetGValue(ink),GetBValue(ink)),1.7f);
            if(!i) {
                Point diamond[]={{0,-10},{10,0},{0,10},{-10,0}};
                g.DrawPolygon(&pen,diamond,4);
                g.DrawLine(&pen,0,-4,0,4);g.DrawLine(&pen,-4,0,4,0);
            } else if(!m.intro && i==1) {
                g.DrawEllipse(&pen,-9,-9,18,18);
                g.DrawLine(&pen,0,-6,0,0);g.DrawLine(&pen,0,0,5,3);
            } else if(m.intro) {
                g.DrawLine(&pen,-8,0,8,0);
                g.DrawLine(&pen,-8,0,-1,-7);g.DrawLine(&pen,-8,0,-1,7);
            } else {
                g.DrawArc(&pen,-9,-9,18,18,-60,300);
                g.DrawLine(&pen,0,-11,0,1);
            }
        }
        text(m.intro?story[i]:home[i],19,inset(r,55),ink,true);
        if(!enabled || selected)
            text(selected?L"Enter":L"저장 기록 없음",14,inset(r,19),ink,false,DT_RIGHT);
    }
    if(m.failed && !m.intro)
        text(L"저장 기록을 읽지 못했습니다. 원본은 유지됩니다.",16,line(376,32),RGB(255,178,134));
    else if(!m.intro && m.manual && !m.slotLabel.empty())
        text(m.slotLabel.c_str(),15,line(376,32),gold);
    else if(!m.intro && m.rested)
        text(L"Shift+F9  마지막 기상 시점부터 계속",16,line(376,32),gold);
    if(audioLabel) text(audioLabel,14,line(408,27),muted,false,DT_RIGHT);
    fill(line(441,1),rule);
    text(m.intro?L"Enter  시작     Esc  돌아가기":L"↑ ↓  이동       Enter  선택       Esc  종료 선택",15,line(447,32),muted);
    RestoreDC(dc,state);
}
}
