#pragma once
#include <Windows.h>
#include <memory>
#include <array>
#include "ItemArt.h"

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
    std::array<std::unique_ptr<Gdiplus::Bitmap>,ItemArt::Count-ItemArt::Shaft> pickupIcons;
    ULONG_PTR token=0;
    HICON bigIcon=nullptr,smallIcon=nullptr;
};
