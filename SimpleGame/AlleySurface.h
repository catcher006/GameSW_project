#pragma once

#include <array>
#include <cmath>

namespace Background { namespace AlleySurface {

constexpr float HalfWidth=1.12f;
constexpr float Shoulder=.16f;
constexpr float MaximumDepth=.26f;
// Metres from a tile's center. The mesh and walking query share this lattice.
constexpr float Breaks[]={-2.f,-HalfWidth-Shoulder,-HalfWidth,HalfWidth,HalfWidth+Shoulder,2.f};
struct Profile {
    float center=0.f;
    std::array<float,4> seams={}; // +X, +Y, -X, -Y
};

inline bool TreadContains(unsigned edges,float x,float y) {
    if(std::abs(x)<=HalfWidth && std::abs(y)<=HalfWidth) return true;
    if(std::abs(y)<=HalfWidth) return (edges&(x>0.f?1u:4u))!=0;
    if(std::abs(x)<=HalfWidth) return (edges&(y>0.f?2u:8u))!=0;
    return false;
}

inline float LatticeOffset(unsigned edges,const Profile& profile,float x,float y) {
    if(!TreadContains(edges,x,y)) return 0.f;
    if(std::abs(x)<=HalfWidth && std::abs(y)<=HalfWidth) return profile.center;
    const bool alongX=std::abs(x)>HalfWidth;
    const float along=alongX?x:y;
    const int side=(alongX?0:1)+(along<0.f?2:0);
    const float t=(std::abs(along)-HalfWidth)/(2.f-HalfWidth);
    return profile.center+(profile.seams[side]-profile.center)*t;
}

inline float HeightOffsetAt(unsigned edges,const Profile& profile,float x,float y) {
    if(x<-2.f || x>2.f || y<-2.f || y>2.f) return 0.f;
    int row=0,column=0;
    while(x>Breaks[column+1]) ++column;
    while(y>Breaks[row+1]) ++row;
    const float x0=Breaks[column],x1=Breaks[column+1],y0=Breaks[row],y1=Breaks[row+1];
    const float u=(x-x0)/(x1-x0),v=(y-y0)/(y1-y0);
    const float a=LatticeOffset(edges,profile,x0,y0),c=LatticeOffset(edges,profile,x1,y1);
    if(u>=v) {
        const float b=LatticeOffset(edges,profile,x1,y0);
        return a+(b-a)*u+(c-b)*v;
    }
    const float d=LatticeOffset(edges,profile,x0,y1);
    return a+(c-d)*u+(d-a)*v;
}

} }
