#include "stdafx.h"
#include "HudArtwork.h"
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include "ItemArt.h"
#include <iostream>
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

void HudArtwork::DrawItem(HDC dc,int item,int x,int y,int size)
{
    if(!itemAtlas || item<0 || item>=ItemArt::Count) return;
    if(item==ItemArt::Seed) item=ItemArt::Crop;
    if(item==ItemArt::EmptyCell) item=ItemArt::Cell;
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
	itemAtlas.reset();
	scaledLogo.reset();
	logo.reset();
	if(token) Gdiplus::GdiplusShutdown(token);
}
