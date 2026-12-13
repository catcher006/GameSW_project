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
        width=px(414);
        x=w-px(482);
        y=(h-px(480))/2;
        art=(std::min)(h,x-px(24));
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
        g.Clear(Color(9,18,25));
        if(auto* logo=artwork.PrepareLogo(l.art,l.art)) {
            const int left=(l.x-l.art)/2;
            g.DrawImage(logo,left,(l.h-l.art)/2,l.art,l.art);
            const int edge=(std::max)(1,l.art/4);
            Rect band(left+l.art-edge,0,edge,l.h);
            LinearGradientBrush fade(band,Color(0,9,18,25),Color(255,9,18,25),LinearGradientModeHorizontal);
            g.FillRectangle(&fade,band);
        }
    }
    SetBkMode(dc,TRANSPARENT);
    const COLORREF paper=RGB(235,241,237),mint=RGB(133,225,199),muted=RGB(161,181,190);
    auto fill=[&](RECT r,COLORREF color) {
        auto brush=CreateSolidBrush(color);
        FillRect(dc,&r,brush);DeleteObject(brush);
    };
    auto text=[&](const wchar_t* label,int size,RECT r,COLORREF color,bool bold=false) {
        auto font=CreateFontW(-l.px(size),0,0,0,bold?FW_BOLD:FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Malgun Gothic");
        auto old=SelectObject(dc,font);
        SetTextColor(dc,color);
        DrawTextW(dc,label,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc,old);DeleteObject(font);
    };
    auto line=[&](int y,int height) {
        return RECT{l.x,l.y+l.px(y),l.x+l.width,l.y+l.px(y+height)};
    };
    fill({l.x,l.y,l.x+l.px(46),l.y+l.px(3)},mint);
    text(L"R E : A S C E N D",15,line(15,25),mint,true);
    if(m.choice!=Choice::Waiting) {
        text(m.choice==Choice::Resume?L"기록을 불러오는 중":L"도시를 불러오는 중",30,line(68,60),paper,true);
        text(L"잠시만 기다려 주세요.",17,line(143,36),muted);
        RestoreDC(dc,state);return;
    }
    if(m.intro) {
        text(L"불이 꺼진 도시",34,line(48,56),paper,true);
        text(L"한때 이 도시의 기계들은 밤낮없이 돌아갔다.",17,line(119,30),paper);
        text(L"지금도 건물은 남아 있지만 전기는 끊겼다.",17,line(150,30),paper);
        text(L"당신은 이곳에서 살아가는 주민이다.",17,line(181,30),paper);
        text(L"집 안 선반에서 물병을 챙기고 E로 현관을 열자.",16,line(235,27),mint);
        text(L"공방에서 수리법을 배워 마을의 물을 되찾자.",16,line(262,27),muted);
    } else {
        text(L"다시, 도시로",36,line(48,61),paper,true);
        text(L"폐허를 탐험하고 이웃과 함께 기술을 되찾으세요.",16,line(111,31),muted);
    }
    const wchar_t* home[]={L"새 게임",m.rested && !m.manual?L"수면 저장 이어하기":L"이어하기",L"종료"};
    const wchar_t* story[]={L"탐험 시작",L"돌아가기"};
    for(int i=0;i<(m.intro?2:3);++i) {
        auto r=l.button(m.intro,i);
        const bool selected=i==m.selected;
        fill(r,selected?mint:RGB(24,38,48));
        r.left+=l.px(19);
        text(m.intro?story[i]:home[i],19,r,selected?RGB(11,33,37):m.enabled(i)?paper:RGB(134,151,161),true);
        if(!m.enabled(i) || selected) {
            r.left=l.x+l.px(selected?342:261);
            text(selected?L"Enter":L"저장 기록 없음",14,r,selected?RGB(20,55,55):muted);
        }
    }
    if(m.failed && !m.intro)
        text(L"저장 기록을 읽지 못했습니다. 원본은 유지됩니다.",16,line(376,32),RGB(255,178,134));
    else if(!m.intro && m.manual && !m.slotLabel.empty())
        text(m.slotLabel.c_str(),15,line(376,32),mint);
    else if(!m.intro && m.rested)
        text(L"Shift+F9  마지막 기상 시점부터 계속",16,line(376,32),mint);
    if(audioLabel) text(audioLabel,15,line(407,29),muted);
    text(m.intro?L"Enter  시작     Esc  돌아가기":L"↑ ↓  선택     Enter  확인     마우스 클릭",15,line(447,32),muted);
    RestoreDC(dc,state);
}
}
