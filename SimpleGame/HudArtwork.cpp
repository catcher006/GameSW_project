#include "stdafx.h"
#include "HudArtwork.h"
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include "SupplyMesh.h"
#include <iostream>
#include <cstring>
#include <string>

Gdiplus::Bitmap* HudArtwork::PrepareLogo(int width,int height)
{
    if(!logo || width<=0 || height<=0) return nullptr;
    if(scaledLogo && int(scaledLogo->GetWidth())==width &&
        int(scaledLogo->GetHeight())==height) return scaledLogo.get();
    std::unique_ptr<Gdiplus::Bitmap> scaled(new Gdiplus::Bitmap(width,height,PixelFormat32bppPARGB));
    if(scaled->GetLastStatus()!=Gdiplus::Ok) return nullptr;
    {
        Gdiplus::Graphics graphics(scaled.get());
        graphics.Clear(Gdiplus::Color(0,0,0,0));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if(graphics.DrawImage(logo.get(),Gdiplus::Rect(0,0,width,height),0,0,
            int(logo->GetWidth()),int(logo->GetHeight()),
            Gdiplus::UnitPixel)!=Gdiplus::Ok) return nullptr;
    }
    scaledLogo=std::move(scaled);
    return scaledLogo.get();
}


HudArtwork::HudArtwork(HWND gameWindow)
{
    HINSTANCE instance=GetModuleHandleW(nullptr);
    bigIcon=reinterpret_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),
        IMAGE_ICON,64,64,LR_DEFAULTCOLOR));
    smallIcon=reinterpret_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),
        IMAGE_ICON,16,16,LR_DEFAULTCOLOR));
    if(bigIcon)
    {
        SetClassLongPtrW(gameWindow,GCLP_HICON,reinterpret_cast<LONG_PTR>(bigIcon));
        SendMessageW(gameWindow,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(bigIcon));
    }
    if(smallIcon)
    {
        SetClassLongPtrW(gameWindow,GCLP_HICONSM,reinterpret_cast<LONG_PTR>(smallIcon));
        SendMessageW(gameWindow,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(smallIcon));
    }
    Gdiplus::GdiplusStartupInput startup;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return;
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
            logo.reset(image);
            std::wcout<<L"Game logo: "<<(root+L"reascend-logo.png")<<std::endl;
            break;
        }
        delete image;
    }
    for(const auto& root:roots) {
        auto atlas=std::make_unique<Gdiplus::Bitmap>((root+ItemArt::Filename).c_str());
        if(atlas->GetLastStatus()==Gdiplus::Ok) {itemAtlas=std::move(atlas);break;}
    }
    if(!logo) {std::cerr<<"Game logo asset missing\n";return;}
}

void HudArtwork::DrawLogo(HDC dc,const RECT& bounds)
{
    if(logo && logo->GetLastStatus()==Gdiplus::Ok)
    {
        Gdiplus::Graphics graphics(dc);
        if(auto* scaled=PrepareLogo(bounds.right,bounds.bottom))
            graphics.DrawImage(scaled,Gdiplus::Rect(0,0,bounds.right,bounds.bottom),
                0,0,bounds.right,bounds.bottom,Gdiplus::UnitPixel);
        else {
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            graphics.DrawImage(logo.get(),Gdiplus::Rect(0,0,bounds.right,bounds.bottom),
                0,0,int(logo->GetWidth()),int(logo->GetHeight()),Gdiplus::UnitPixel);
        }
        Gdiplus::Pen edge(Gdiplus::Color(220,61,73,78));
        graphics.DrawRectangle(&edge,0,0,bounds.right-1,bounds.bottom-1);
    }
}

namespace {
// A fixed view of the actual pickup mesh keeps small objects recognizable in
// the bag, even when the legacy atlas has no corresponding cell.
std::unique_ptr<Gdiplus::Bitmap> PickupIcon(int item)
{
    const auto& mesh=SupplyMesh::asset(item);
    if(mesh.vertices.empty()) return {};
    constexpr int side=96;
    struct Projected {float x,y,z;};
    std::vector<Projected> screen;
    screen.reserve(mesh.vertices.size());
    float left=100.f,top=100.f,right=-100.f,bottom=-100.f;
    for(const auto& v:mesh.vertices) {
        const float depth=.48f*v.x-.877f*v.y;
        const Projected p={.877f*v.x+.48f*v.y,.55f*depth-.835f*v.z,.835f*depth+.55f*v.z};
        screen.push_back(p);
        left=fminf(left,p.x);right=fmaxf(right,p.x);
        top=fminf(top,p.y);bottom=fmaxf(bottom,p.y);
    }
    const float scale=(side-6)/fmaxf(.01f,fmaxf(right-left,bottom-top));
    for(auto& p:screen) {
        p.x=(p.x-(left+right)*.5f)*scale+side*.5f;
        p.y=(p.y-(top+bottom)*.5f)*scale+side*.5f;
    }
    std::vector<float> depth(side*side,-100.f);
    std::vector<unsigned> pixels(side*side,0);
    for(size_t i=0;i+2<screen.size();i+=3) {
        const auto& a=screen[i];const auto& b=screen[i+1];const auto& c=screen[i+2];
        const float det=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
        if(fabsf(det)<.0001f) continue;
        const auto& v=mesh.vertices[i];
        const float light=.66f+.48f*fmaxf(0.f,.23f*v.nx-.51f*v.ny+.83f*v.nz);
        auto rgb=[&](float channel){return unsigned(fminf(255.f,channel*light*255.f));};
        const unsigned color=0xff000000u|(rgb(v.r)<<16)|(rgb(v.g)<<8)|rgb(v.b);
        for(int y=int(fminf(a.y,fminf(b.y,c.y)));y<=int(fmaxf(a.y,fmaxf(b.y,c.y)));++y)
        for(int x=int(fminf(a.x,fminf(b.x,c.x)));x<=int(fmaxf(a.x,fmaxf(b.x,c.x)));++x) {
            const float dx=x+.5f-a.x,dy=y+.5f-a.y;
            const float u=(dx*(c.y-a.y)-dy*(c.x-a.x))/det;
            const float w=((b.x-a.x)*dy-(b.y-a.y)*dx)/det;
            if(u<0.f || w<0.f || u+w>1.f) continue;
            const float z=a.z+u*(b.z-a.z)+w*(c.z-a.z);
            const int at=y*side+x;
            if(z>depth[at]) {depth[at]=z;pixels[at]=color;}
        }
    }
    // Clone can share the source bitmap's externally supplied scan buffer.
    // Cache only a bitmap that owns its pixels after this function returns.
    auto icon=std::make_unique<Gdiplus::Bitmap>(side,side,PixelFormat32bppPARGB);
    if(icon->GetLastStatus()!=Gdiplus::Ok) return {};
    Gdiplus::Rect bounds(0,0,side,side);
    Gdiplus::BitmapData bits{};
    if(icon->LockBits(&bounds,Gdiplus::ImageLockModeWrite,PixelFormat32bppPARGB,&bits)!=Gdiplus::Ok)
        return {};
    for(int y=0;y<side;++y)
        std::memcpy(static_cast<BYTE*>(bits.Scan0)+y*bits.Stride,pixels.data()+y*side,side*sizeof(unsigned));
    if(icon->UnlockBits(&bits)!=Gdiplus::Ok) return {};
    return icon;
}
}

void HudArtwork::DrawItem(HDC dc,int item,int x,int y,int size)
{
    if(!token || !dc || size<=0 || item<0 || item>=ItemArt::Count) return;
    if(item>=ItemArt::Shaft) {
        auto& icon=pickupIcons[item-ItemArt::Shaft];
        if(!icon) icon=PickupIcon(item);
        if(!icon) return;
        POINT corners[]={{x,y},{x+size,y+size}};
        LPtoDP(dc,corners,2);
        const int state=SaveDC(dc);
        SetMapMode(dc,MM_TEXT);
        {
            Gdiplus::Graphics graphics(dc);
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            graphics.DrawImage(icon.get(),Gdiplus::Rect(corners[0].x,corners[0].y,
                corners[1].x-corners[0].x,corners[1].y-corners[0].y));
        }
        RestoreDC(dc,state);
        return;
    }
    if(!itemAtlas) return;
    POINT ends[]={{x,y},{x+size,y+size}};
    LPtoDP(dc,ends,2);
    const int saved=SaveDC(dc);
    SetMapMode(dc,MM_TEXT);
    {
        Gdiplus::Graphics graphics(dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        const float w=float(itemAtlas->GetWidth())/ItemArt::Columns,h=float(itemAtlas->GetHeight())/ItemArt::Rows;
        const Gdiplus::RectF dest(float(ends[0].x),float(ends[0].y),float(ends[1].x-ends[0].x),float(ends[1].y-ends[0].y));
        graphics.DrawImage(itemAtlas.get(),dest,(item%ItemArt::Columns)*w+1,(item/ItemArt::Columns)*h+1,w-2,h-2,Gdiplus::UnitPixel);
    }
    RestoreDC(dc,saved);
}

HudArtwork::~HudArtwork()
{
	if(bigIcon) DestroyIcon(bigIcon);
	if(smallIcon) DestroyIcon(smallIcon);
	for(auto& icon:pickupIcons) icon.reset();
    itemAtlas.reset();
	scaledLogo.reset();
	logo.reset();
	if(token) Gdiplus::GdiplusShutdown(token);
}
