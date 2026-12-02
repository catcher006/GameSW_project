#pragma once
#include <algorithm>
#include <cmath>
// Four metres per tile. Administrative bounds enclose the developable land.
namespace WorldContent {
enum class LayoutVersion { Original=0, Compact=1, IndividualHomes=2, PhaseOneShops=3, Rebuild=4, StreetFronts=5, NeighborhoodBlocks=6, WalkableDistricts=7 };
constexpr int kMapExtent=874;
// The terrain cache includes a border for neighbourhood and rendering queries.
// The playable rectangle encloses every administrative plot and its road edges.
constexpr int kPlayableExtentX=847, kPlayableExtentY=867;
constexpr int kRebuildExtent=625;
constexpr int kReferenceSmallCitySide=172;
constexpr float kGeographyScale=3.2f*(7.f/15.f);
constexpr float kCoastWest=-597.f,kCoastSouth=579.f;
constexpr float kCoastNorthGate=-330.f*kGeographyScale,kCoastBayHalfWidth=180.f*kGeographyScale;
constexpr float kRiverMinX=-900.f*kGeographyScale,kRiverMaxX=850.f*kGeographyScale;
constexpr float kCoastalSetbackMin=10.f;

inline float RiverCenter(float x) {
    const float sample=x/kGeographyScale;
    return kGeographyScale*(-95.f+.13f*sample+27.f*std::sin(sample*.010f+.8f)+
        8.f*std::sin(sample*.033f+1.36f));
}
inline float RiverHalfWidth(float x) {
    return 5.f+1.4f*std::sin(x*.018f/kGeographyScale+1.2f);
}
inline float RiverSlope(float x) {
    const float sample=x/kGeographyScale;
    return .13f+.27f*std::cos(sample*.010f+.8f)+.264f*std::cos(sample*.033f+1.36f);
}
inline float RiverBankSlope(float x,float bankSide) {
    return RiverSlope(x)+bankSide*.0252f/kGeographyScale*
        std::cos(x*.018f/kGeographyScale+1.2f);
}

// Matches the continuous coastal contour in SolidRect.fs. Positive values
// are dry land. The legacy tile terrain remains the source for crossings.
inline float CoastWest(LayoutVersion v) { return v>=LayoutVersion::Rebuild?kCoastWest:-817.f; }
inline float CoastSouth(LayoutVersion v) { return v>=LayoutVersion::Rebuild?kCoastSouth:798.f; }
inline float CoastClearance(float x,float y, LayoutVersion version=LayoutVersion::Rebuild) {
    const float westPhase=y*.014f/kGeographyScale+.6f,southPhase=x*.012f/kGeographyScale+.6f;
    const float westSlope=.182f/kGeographyScale*std::cos(westPhase);
    const float southSlope=.192f/kGeographyScale*std::cos(southPhase);
    const float west=(CoastWest(version)+13.f*std::sin(westPhase)-x)/std::sqrt(1.f+westSlope*westSlope);
    const float south=(y-CoastSouth(version)-16.f*std::sin(southPhase))/std::sqrt(1.f+southSlope*southSlope);
    auto softMinimum=[](float a,float b) {
        const float overlap=(std::max)(0.f,.85f-std::abs(a-b));
        return (std::min)(a,b)-overlap*overlap/(4.f*.85f);
    };
    return softMinimum(-softMinimum(west,y-kCoastNorthGate),
        -softMinimum(south,std::abs(x)-kCoastBayHalfWidth));
}

inline bool WithinCoast(float x,float y,float distance, LayoutVersion version=LayoutVersion::Rebuild) {
    // Reject the interior before evaluating the sinuous shoreline.
    const float reach=(std::max)(0.f,distance)*1.03f+1.f;
    if(!((x<CoastWest(version)+13.f+reach && y>kCoastNorthGate-reach) ||
         (y>CoastSouth(version)-16.f-reach && std::abs(x)>kCoastBayHalfWidth-reach))) return false;
    return CoastClearance(x,y,version)<=distance;
}

inline float CoastalDevelopmentSetback(float x,float y) {
    // Different lengths of natural shore separate built-up pockets.
    return kCoastalSetbackMin+4.5f+2.7f*std::sin(x*.031f+y*.019f)+
        1.8f*std::sin(x*.077f-y*.043f+.6f);
}

inline bool WithinCoastalSetback(float x,float y,float extra=0.f, LayoutVersion version=LayoutVersion::Rebuild) {
    return WithinCoast(x,y,kCoastalSetbackMin+9.f+extra,version) &&
        CoastClearance(x,y,version)<=CoastalDevelopmentSetback(x,y)+extra;
}
struct CityLayout { int x,y,halfWidth,halfHeight,districts; };
constexpr CityLayout kLegacyCityLayout[10]={
    {0,0,499,312,5},
    {574,-612,250,250,4}, {0,-612,250,125,2}, {717,-12,125,250,2},
    {-574,-612,250,250,4}, {-717,-12,125,250,2}, {-717,588,125,250,2},
    {574,612,250,250,4}, {-200,612,125,250,2}, {125,612,125,250,2}
};
constexpr CityLayout kCityLayout[10]={
    {0,0,344,215,5},
    {427,-447,172,172,4},
    {0,-447,172,86,2},
    {533,-9,86,172,2},
    {-427,-447,172,172,4},
    {-533,-9,86,172,2},
    {-533,429,86,172,2},
    {427,447,172,172,4},
    {-149,447,86,172,2},
    {93,447,86,172,2}
};
inline const CityLayout& CityAt(int city, LayoutVersion version) {
    return version>=LayoutVersion::Rebuild?kCityLayout[city]:kLegacyCityLayout[city];
}
// City IDs retain their administrative identity when their plots are rotated.
inline int ProvinceForCity(int city) {
    return city>0 && city<10 ? (city-1)/3 : -1;
}
inline bool CityContains(int city,float x,float y, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);
    return x>c.x-c.halfWidth+1 && x<c.x+c.halfWidth-1 &&
        y>c.y-c.halfHeight+1 && y<c.y+c.halfHeight-1;
}

inline float UrbanFootprintClearance(int city,float x,float y, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);
    const float corner=float((std::min)(c.halfWidth,c.halfHeight))*.27f;
    const float dx=std::abs(x-c.x)-c.halfWidth+corner;
    const float dy=std::abs(y-c.y)-c.halfHeight+corner;
    const float outsideX=(std::max)(0.f,dx),outsideY=(std::max)(0.f,dy);
    const float edge=corner-std::sqrt(outsideX*outsideX+outsideY*outsideY)-
        (std::min)(0.f,(std::max)(dx,dy));
    if(edge>24.f) return edge-6.f;
    const float phase=float(city)*1.618f;
    const float setback=6.f+2.7f*std::sin(x*.035f+y*.022f+phase)+
        1.9f*std::sin(x*.071f-y*.057f-phase);
    return edge-setback;
}
inline int DistrictLocalAt(int city,float x,float y, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);
    if(city==0) {
        if(y<c.y-c.halfHeight+c.halfHeight*1.2f) {
            const int col=(std::max)(0,(std::min)(2,int((x-c.x+c.halfWidth)*3/(c.halfWidth*2))));
            return col==0?1:col==1?0:2;
        }
        return x<c.x?3:4;
    }
    if(c.districts==2) return c.halfWidth>=c.halfHeight?(x<c.x?0:1):(y<c.y?0:1);
    if(c.halfWidth>c.halfHeight) {
        const int col=(std::max)(0,(std::min)(3,int((x-c.x+c.halfWidth)*4/(c.halfWidth*2))));
        return col==0?1:col==1?0:col;
    }
    return (x<c.x?0:1)+(y<c.y?0:2);
}
inline void DistrictCenter(int city,int local,int& x,int& y, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);x=c.x;y=c.y;
    if(city==0) {
        if(local<3) {
            x+=local==0?0:local==1?-c.halfWidth*2/3:c.halfWidth*2/3;
            y-=c.halfHeight*2/5;
        } else {x+=local==3?-c.halfWidth/2:c.halfWidth/2;y+=c.halfHeight*3/5;}
    } else if(c.districts==2) {
        if(c.halfWidth>=c.halfHeight) x+=(local==0?-1:1)*c.halfWidth/2;
        else y+=(local==0?-1:1)*c.halfHeight/2;
    }
    else if(c.halfWidth>c.halfHeight) {
        const int col=local==0?1:local==1?0:local;
        x+=(col*2-3)*c.halfWidth/4;
    } else {x+=(local%2==0?-1:1)*c.halfWidth/2;y+=(local<2?-1:1)*c.halfHeight/2;}
}
struct RegionBounds { float minX,minY,maxX,maxY; };
inline RegionBounds CityBounds(int city, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);
    return {float(c.x-c.halfWidth),float(c.y-c.halfHeight),float(c.x+c.halfWidth),float(c.y+c.halfHeight)};
}
inline RegionBounds DistrictBounds(int city,int local, LayoutVersion version=LayoutVersion::Rebuild) {
    const auto& c=CityAt(city,version);auto b=CityBounds(city,version);
    if(city==0) {
        const float split=b.minY+c.halfHeight*1.2f;
        if(local<3) {
            const int col=local==0?1:local==1?0:2;
            b.minX+=col*c.halfWidth*2.f/3.f;b.maxX=b.minX+c.halfWidth*2.f/3.f;b.maxY=split;
        } else {b.minY=split;if(local==3)b.maxX=float(c.x);else b.minX=float(c.x);}
    } else if(c.districts==2) {
        if(c.halfWidth>=c.halfHeight) {if(local==0)b.maxX=float(c.x);else b.minX=float(c.x);}
        else {if(local==0)b.maxY=float(c.y);else b.minY=float(c.y);}
    } else if(c.halfWidth>c.halfHeight) {
        const int col=local==0?1:local==1?0:local;
        b.minX+=col*c.halfWidth*.5f;b.maxX=b.minX+c.halfWidth*.5f;
    } else {
        if(local%2==0)b.maxX=float(c.x);else b.minX=float(c.x);
        if(local<2)b.maxY=float(c.y);else b.minY=float(c.y);
    }
    return b;
}
constexpr int kCityLinks[][2]={
    {0,1},{0,4},{0,7},
    {1,2},{1,3},{4,5},{5,6},{7,9},{9,8},
    {2,4},{3,7},{0,3},{0,5},{0,6},{0,8},{0,9}
};
}
