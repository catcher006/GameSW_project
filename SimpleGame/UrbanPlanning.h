#pragma once
#include <cmath>
#include <cstring>
#include <cstdint>
#include "WorldLayout.h"
namespace WorldContent {
inline unsigned UrbanHash(unsigned value) {value^=value>>16;value*=0x7feb352du;value^=value>>15;value*=0x846ca68bu;return value^(value>>16);}
// Street blocks share a land use. Industry clusters on an outer city sector.
inline int UrbanZone(int x,int y,int cx,int cy,int radius,std::uint32_t seed,float riverOffset) {
    if(x>kRiverMinX && x<kRiverMaxX && riverOffset<22.f) return 3;
    const int dx=x-cx,dy=y-cy;
    const float radial=float(dx*dx+dy*dy)/float(radius*radius);
    if(radial<.10f) return 1;
    const unsigned city=UrbanHash(seed^unsigned(cx*701u)^unsigned(cy*109u));
    const int industrialSide=(city&1)?dx:dy;
    if(radial>.38f && ((city&2)?industrialSide>radius/5:industrialSide< -radius/5)) return 2;
    const int bx=int(std::floor(dx/23.f)),by=int(std::floor(dy/23.f));
    return UrbanHash(city^unsigned(bx*1009u)^unsigned(by*7919u))%7==0?1:0;
}
inline int UrbanFacilityWeight(const char* category,int zone) {
    const bool home=std::strcmp(category,"주거 시설")==0;
    const bool shop=std::strcmp(category,"상업 시설")==0 || std::strcmp(category,"차량 서비스 시설")==0;
    const bool industry=std::strcmp(category,"제조·정비 시설")==0 || std::strcmp(category,"창고·물류 시설")==0 || std::strcmp(category,"에너지 시설")==0;
    const bool civic=std::strcmp(category,"행정·기록 시설")==0 || std::strcmp(category,"교육·자료 시설")==0 || std::strcmp(category,"의료 시설")==0;
    if(zone==2) return industry?5:home?1:2;
    if(zone==1) return shop||civic?5:home?3:industry?1:2;
    if(zone==3) return std::strcmp(category,"항만·수산 시설")==0?6:home||shop?3:2;
    return home?5:civic?4:shop?3:industry?1:2;
}
struct FacilityArchitecture {unsigned variant; int form;float widthScale,heightScale;};
inline FacilityArchitecture Architecture(unsigned seed,unsigned variant) {
    const unsigned h=UrbanHash(seed);
    return {variant,int(h%3),.90f+float((h>>4)%101)*.001f,.88f+float((h>>12)%241)*.001f};
}
}
