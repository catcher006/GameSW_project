#pragma once
#include <algorithm>
#include <cmath>

namespace GameLayout {
struct Rect { int x,y,width,height; };
struct Layout { Rect status,equipment,logo,dialogue; float scale; };
inline Layout ForWindow(int width,int height,bool inspection) {
    width=(std::max)(1,width);height=(std::max)(1,height);
    const float scale=(std::min)(1.f,(std::min)(width/940.f,height/520.f));
    auto px=[&](float value){return (std::max)(1,int(std::lround(value*scale)));};
    const int margin=px(18),dialogueMargin=(std::min)(px(90),width/8);
    const int logo=px(196),panelHeight=px(inspection?176.f:152.f);
    return {{margin,margin,px(224),px(224)},
            {width-margin-px(334),margin,px(334),px(180)},
            {(width-logo)/2,px(12),logo,logo},
            {dialogueMargin,height-px(20)-panelHeight,(std::max)(1,width-2*dialogueMargin),panelHeight},scale};
}
}
