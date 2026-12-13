#include "../SimpleGame/StartScreen.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>

// Render into a DIB only. No window, game process or player save is required.
static void Capture(HudArtwork& art,const StartScreen::Menu& menu,const char* path) {
    const StartScreen::Layout layout(1280,720);
    BITMAPINFO info={};
    auto& h=info.bmiHeader;
    h.biSize=sizeof(h);h.biPlanes=1;h.biWidth=layout.w;h.biHeight=layout.h;h.biBitCount=32;
    HDC dc=CreateCompatibleDC(nullptr);
    void* pixels=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    assert(bitmap && pixels);
    auto old=SelectObject(dc,bitmap);
    StartScreen::paint(dc,layout,menu,art);
    GdiFlush();
    BITMAPFILEHEADER header={};
    header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(h);
    const int size=layout.w*layout.h*4;
    header.bfSize=header.bfOffBits+size;
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<char*>(&header),sizeof(header));
    out.write(reinterpret_cast<char*>(&h),sizeof(h));
    out.write(static_cast<char*>(pixels),size);
    assert(out.good());
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
}

// A cached icon must retain the same pixels after its temporary raster and
// subsequent inventory pages have been allocated and released.
static void CheckPickupIcons() {
    constexpr int side=96;
    BITMAPINFO info={};
    auto& h=info.bmiHeader;
    h.biSize=sizeof(h);h.biPlanes=1;h.biWidth=side;h.biHeight=-side;h.biBitCount=32;
    HDC dc=CreateCompatibleDC(nullptr);
    void* data=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
    assert(dc && bitmap && data);
    auto old=SelectObject(dc,bitmap);
    auto pixels=static_cast<unsigned*>(data);
    constexpr unsigned background=0x00294052;
    for(int cycle=0;cycle<3;++cycle) {
        HudArtwork art(nullptr);
        std::vector<std::vector<unsigned>> reference(ItemArt::Count);
        for(int pass=0;pass<8;++pass) {
            std::vector<std::vector<unsigned>> scratch(32,std::vector<unsigned>(side*side,0xff223344u+pass));
            for(int item=ItemArt::Shaft;item<ItemArt::Count;++item) {
                const int size=pass%2?35:52;
                std::fill_n(pixels,side*side,background);
                art.DrawItem(dc,item,4,4,size);
                GdiFlush();
                assert(std::any_of(pixels,pixels+side*side,[=](unsigned p){return (p&0xffffff)!=background;}));
                if(!pass) reference[item].assign(pixels,pixels+side*side);
                else if(pass%2==0) assert(std::equal(reference[item].begin(),reference[item].end(),pixels));
            }
        }
    }
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    std::cout<<"PASS: repeated HUD icon rendering and cache lifetime"<<std::endl;
}

int main(int argc,char** argv) {
    CheckPickupIcons();
    using namespace StartScreen;
    for(bool manual:{false,true}) for(bool rest:{false,true}) {
        Menu slots;slots.setSlots(manual,rest);
        assert(slots.enabled(1)==(manual || rest));
        slots.activate(1);
        assert((slots.choice==Choice::Resume)==(manual || rest));
        assert(slots.useRest==(!manual && rest));
        for(bool pickRest:{false,true}) {
            Menu pick;pick.setSlots(manual,rest);
            pick.resumeSlot(pickRest);
            assert((pick.choice==Choice::Resume)==(pickRest?rest:manual));
            if(pick.choice==Choice::Resume) assert(pick.useRest==pickRest);
        }
    }
    Menu m;
    m.activate(1);assert(m.choice==Choice::Waiting);
    m.move(1);assert(m.selected==2);
    m.move(-1);assert(m.selected==0);
    m.activate(0);assert(m.intro && m.choice==Choice::Waiting);
    m.back();assert(!m.intro);
    m.saved=true;m.activate(1);assert(m.choice==Choice::Resume);
    m.loadFailed();assert(m.failed && m.choice==Choice::Waiting && !m.intro);
    m.activate(0);m.activate(1);assert(!m.intro);
    m.activate(0);m.activate(0);assert(m.choice==Choice::NewGame);
    m=Menu{};m.back();m.activate(m.selected);assert(m.choice==Choice::Exit);
    for(const auto& l:{Layout(640,360),Layout(1280,720),Layout(1920,1080),Layout(1024,900)}) {
        for(bool saved:{false,true}) for(bool intro:{false,true}) {
            Menu state;state.intro=intro;state.saved=saved;
            for(int i=0;i<(intro?2:3);++i) {
                auto r=l.button(intro,i);
                assert(r.left>=0 && r.right<=l.w && r.top>=0 && r.bottom<=l.h);
                assert(l.hit(state,{r.left+2,r.top+2})==(state.enabled(i)?i:-1));
                assert(l.hit(state,{r.left,r.bottom})==-1);
            }
        }
    }
    if(argc==3) {
        HudArtwork artwork(nullptr);
        assert(artwork.HasLogo());
        m=Menu{};Capture(artwork,m,argv[1]);
        m.activate(0);Capture(artwork,m,argv[2]);
    }
    std::cout<<"PASS: no save, resume, load failure, intro, back, exit and four layouts\n";
}
