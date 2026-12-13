#pragma once
#include <algorithm>
#include <cmath>

namespace GameLayout {
struct Rect { int x,y,width,height; };
constexpr int MenuHeight=338;
constexpr int ActionTop=34,EquipmentBase=74,EquipmentHeight=104;
constexpr int MaxActions=14;
inline Rect MenuButton(int index,int columns,int width,int top) {
    const int stride=columns==2?31:36;
    const int cell=(width-20)/columns;
    return {10+index%columns*cell,top+index/columns*stride,cell-4,stride-5};
}
struct Layout { Rect status,equipment,logo,dialogue; float scale; };
inline float& PreferredScale() { static float value=1.f;return value; }
inline Layout ForWindow(int width,int height,bool inspection) {
    width=(std::max)(1,width);height=(std::max)(1,height);
    const float scale=(std::min)(PreferredScale(),(std::min)(width/940.f,height/520.f));
    auto px=[&](float value){return (std::max)(1,int(std::lround(value*scale)));};
    const int margin=px(18),dialogueMargin=(std::min)(px(72),width/9);
    const int logo=px(84),panelHeight=px(inspection?176.f:152.f);
    return {{margin,margin,px(224),px(224)},
            {width-margin-px(354),margin,px(354),px(EquipmentHeight)},
            {(width-logo)/2,px(12),logo,logo},
            {dialogueMargin,height-px(20)-panelHeight,(std::max)(1,width-2*dialogueMargin),panelHeight},scale};
}
}
