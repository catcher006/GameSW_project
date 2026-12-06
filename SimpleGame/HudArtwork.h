#pragma once
#include <Windows.h>
#include <memory>

namespace Gdiplus { class Bitmap; }

class HudArtwork {
public:
    explicit HudArtwork(HWND gameWindow);
    ~HudArtwork();
    bool HasLogo() const { return bool(logo); }
    Gdiplus::Bitmap* PrepareLogo(int width,int height);
    void DrawLogo(HDC dc,const RECT& bounds);
    void DrawItem(HDC dc,int item,int x,int y,int size);
private:
    std::unique_ptr<Gdiplus::Bitmap> logo,scaledLogo,itemAtlas;
    ULONG_PTR token=0;
    HICON bigIcon=nullptr,smallIcon=nullptr;
};
