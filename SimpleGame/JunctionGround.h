#pragma once
#include "BackgroundRenderMesh.h"
#include "AssetDevelopment.h"
#include "AlleySurface.h"
#include <functional>

// Low, render-only street modules shared by the world adapter and focused studies.
// Surface patterns are anchored in world metres, never in the camera or tile cuts.
namespace Background { namespace JunctionGround {
using WalkGrade=std::function<float(float,float)>; // Absolute tile position to metre displacement.

struct Tile {
    Rect bounds;
    int originX,originY;
    unsigned id,roadEdges,roadNeighbors;
    bool road,walk,junction,crossing;
    WorldContent::DevelopmentStage stage;
    bool roadAlongX=false,guidancePowered=false;
    bool blockFloor=false,alley=false;
    unsigned alleyEdges=0;
    AlleySurface::Profile alleyProfile={};
};
class Builder {
    static constexpr float DrainWidth=.86f;
    static constexpr float WalkServiceWidth=1.44f;
    RenderMesh& output;
    const Tile& tile;
    const WalkGrade& walkGrade;
    Appearance appearance=JunctionPilotAppearance();
    bool ruined,stabilized,powered;
    static float Clamp(float v,float a,float b) {return (std::max)(a,(std::min)(b,v));}
    static bool Valid(Rect r) {return r.maxX-r.minX>.0001f && r.maxY-r.minY>.0001f;}
    float TerrainGradeAt(Point p) const {
        return walkGrade?walkGrade(tile.originX+p.x*.25f,tile.originY+p.y*.25f):0.f;
    }
    float DrainageProximity(Point p) const {
        const unsigned edges=tile.road ? (~tile.roadNeighbors&15u)&(tile.roadAlongX?10u:5u) : tile.roadEdges;
        const Rect r=tile.bounds;
        float distance=4.f;
        if(edges&1u) distance=(std::min)(distance,r.maxX-p.x);
        if(edges&2u) distance=(std::min)(distance,r.maxY-p.y);
        if(edges&4u) distance=(std::min)(distance,p.x-r.minX);
        if(edges&8u) distance=(std::min)(distance,p.y-r.minY);
        return Clamp(1.f-distance*.25f,0.f,1.f);
    }
    Look Material(Role role,unsigned variation) const {
        Look look=appearance.For(role);
        if(role==Role::YellowPaint) {look.color={.48f,.31f,.105f};look.roughness=.71f;}
        if(role==Role::Boundary) {
            // Use the stone grain under the darker utility paving's mineral finish.
            look=appearance.For(Role::Paving);
            look.color={.58f,.54f,.48f};
            look.roughness=.67f;
        }
        if(role==Role::Ground) look=CourtyardGraniteLook();
        unsigned finish=variation*747796405u+2891336453u;finish^=finish>>16;
        const bool stone=role==Role::Paving || role==Role::Ground || role==Role::AlleyStone;
        const bool continuous=role==Role::Road || stone;
        float mottling=.92f+float((finish>>3)%17)*.01f;
        if(role==Role::Road) mottling=1.f;
        else if(role==Role::Ground) mottling=.982f+float((finish>>3)%17)*.00225f;
        else if(role==Role::Paving || role==Role::AlleyStone) mottling=.946f+float((finish>>3)%17)*.00675f;
        if(stone && role!=Role::Ground) {
            const float grain=float((finish>>11)%13)/12.f-.5f;
            look.color.x*=1.f+.10f*grain;
            look.color.z*=1.f-.12f*grain;
            look.roughness+=.13f*grain;
        }
        if(role!=Role::Joint && role!=Role::Guidance) {
            const float wear=continuous?1.f:ruined?.79f:stabilized?.85f:1.f;
            look.color={look.color.x*wear*mottling,look.color.y*wear*mottling,look.color.z*wear*mottling};
            if(!continuous && (ruined || stabilized)) {
                look.roughness=(std::min)(1.f,look.roughness+.16f);look.metallic*=.72f;
            }
        }
        return look;
    }
    void Triangle(Point a,Point b,Point c,Role role,unsigned variation,float ao=1.f) {
        if(walkGrade && !tile.road) for(Point* p:{&a,&b,&c})
            p->z+=TerrainGradeAt(*p);
        const Point u={b.x-a.x,b.y-a.y,b.z-a.z},v={c.x-a.x,c.y-a.y,c.z-a.z};
        Point n={u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
        const float length=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
        if(length<.0000001f) return;
        n={n.x/length,n.y/length,n.z/length};
        Look look=Material(role,variation);
        const Point points[]={a,b,c};
        for(const auto& p:points) {
            const float wx=p.x+tile.originX*4.f,wy=p.y+tile.originY*4.f;
            float U=wx,V=wy;
            // Vertical faces use their own plane, rather than collapsed XY UVs.
            // A stable threshold keeps 45-degree chamfers on XY despite float rounding.
            if(std::abs(n.z)<.25f && std::abs(n.x)>=std::abs(n.y)) {U=wy;V=p.z;}
            else if(std::abs(n.z)<.25f) {U=wx;V=p.z;}
            RenderVertex vertex={{p.x,p.y,p.z},{n.x,n.y,n.z},look.color.x,look.color.y,look.color.z,1.f,
                U/look.repeatMeters,V/look.repeatMeters,float(look.cell),look.roughness,
                look.normalStrength,look.detailMeters,look.metallic};
            vertex.occlusion=ao;
            vertex.pavingFinish=static_cast<float>(look.pavingFinish);
            if(role==Role::Road || role==Role::Paving || role==Role::Boundary || role==Role::Ground ||
                role==Role::AlleyStone)
                vertex.drainageProximity=DrainageProximity(p);
            if(role==Role::Guidance && powered && !tile.crossing && !tile.junction) {
                vertex.emissiveR=.14f;vertex.emissiveG=.42f;vertex.emissiveB=.57f;
            }
            output.vertices.push_back(vertex);
        }
    }
    void Quad(Point a,Point b,Point c,Point d,Role role,unsigned variation,float ao=1.f) {
        Triangle(a,b,c,role,variation,ao);Triangle(a,c,d,role,variation,ao);
    }
    void Flat(Rect r,float z,Role role,unsigned variation,float ao=1.f) {
        if(Valid(r)) Quad({r.minX,r.minY,z},{r.maxX,r.minY,z},{r.maxX,r.maxY,z},{r.minX,r.maxY,z},role,variation,ao);
    }
    struct HeightPlane {float x,y,c;};
    float Height(const HeightPlane& plane,Point point) const {
        return plane.x*(point.x-tile.bounds.minX)+plane.y*(point.y-tile.bounds.minY)+plane.c;
    }
    void WalkTriangle(Point a,Point b,Point c,Role role,unsigned variation,float ao) {
        // Input z is an offset from the walking surface. Split at every ramp/flat
        // boundary, including diagonal valleys where two lowered edges meet.
        if(!tile.crossing || !tile.roadEdges) {
            a.z+=.12f;b.z+=.12f;c.z+=.12f;
            Triangle(a,b,c,role,variation,ao);
            return;
        }
        HeightPlane planes[5]={{0,0,.12f}};
        size_t planeCount=1;
        if(tile.roadEdges&1) planes[planeCount++]={-.085f,0,.358f};
        if(tile.roadEdges&2) planes[planeCount++]={0,-.085f,.358f};
        if(tile.roadEdges&4) planes[planeCount++]={.085f,0,.018f};
        if(tile.roadEdges&8) planes[planeCount++]={0,.085f,.018f};
        for(size_t selected=0;selected<planeCount;selected++) {
            // Clipping a convex triangle against four half-planes yields at most seven vertices.
            Point polygon[8]={a,b,c},clipped[8];
            size_t count=3;
            for(size_t other=0;other<planeCount && count;other++) {
                if(other==selected) continue;
                auto distance=[&](Point p) {return Height(planes[selected],p)-Height(planes[other],p);};
                bool allOnBoundary=true;for(size_t i=0;i<count;++i) allOnBoundary&=std::abs(distance(polygon[i]))<.0000005f;
                // Vertical faces on a shared plane belong to one partition only.
                if(allOnBoundary) {if(other<selected) count=0;continue;}
                size_t used=0;Point previous=polygon[count-1];float before=distance(previous);
                for(size_t i=0;i<count;++i) {
                    const auto& current=polygon[i];
                    const float after=distance(current);const bool inBefore=before<=0,inAfter=after<=0;
                    if(inBefore!=inAfter) {
                        const float t=before/(before-after);
                        clipped[used++]={previous.x+(current.x-previous.x)*t,
                            previous.y+(current.y-previous.y)*t,previous.z+(current.z-previous.z)*t};
                    }
                    if(inAfter) clipped[used++]=current;
                    previous=current;before=after;
                }
                std::copy_n(clipped,used,polygon);
                count=used;
            }
            for(size_t i=0;i<count;++i) polygon[i].z+=Height(planes[selected],polygon[i]);
            for(size_t i=1;i+1<count;i++)
                Triangle(polygon[0],polygon[i],polygon[i+1],role,variation,ao);
        }
    }
    void WalkQuad(Point a,Point b,Point c,Point d,Role role,unsigned variation,float ao=1.f) {
        WalkTriangle(a,b,c,role,variation,ao);WalkTriangle(a,c,d,role,variation,ao);
    }
    void Slab(Rect r,float top,float thickness,float bevel,Role role,unsigned variation,bool followsWalk=false) {
        if(!Valid(r)) return;
        bevel=(std::min)(bevel,(std::min)(r.maxX-r.minX,r.maxY-r.minY)*.20f);
        auto face=[&](Point a,Point b,Point c,Point d,float ao=1.f) {
            if(followsWalk) WalkQuad(a,b,c,d,role,variation,ao);else Quad(a,b,c,d,role,variation,ao);
        };
        Point rim[4]={{r.minX,r.minY,0},{r.maxX,r.minY,0},{r.maxX,r.maxY,0},{r.minX,r.maxY,0}};
        Point cap[4]={{r.minX+bevel,r.minY+bevel,0},{r.maxX-bevel,r.minY+bevel,0},
            {r.maxX-bevel,r.maxY-bevel,0},{r.minX+bevel,r.maxY-bevel,0}};
        for(int i=0;i<4;i++) {rim[i].z=top-bevel;cap[i].z=top;}
        face(cap[0],cap[1],cap[2],cap[3]);
        for(int i=0;i<4;i++) {
            const int j=(i+1)%4;
            face(rim[i],rim[j],cap[j],cap[i]);
            if(thickness>bevel) {
                Point a=rim[i],b=rim[j];a.z=top-thickness;b.z=top-thickness;
                face(a,b,rim[j],rim[i],.88f);
            }
        }
    }
    Rect Edge(int edge,float a,float b,float inner,float outer) const {
        const Rect r=tile.bounds;
        if(edge==0) return {r.maxX-outer,r.minY+a,r.maxX-inner,r.minY+b};
        if(edge==1) return {r.minX+a,r.maxY-outer,r.minX+b,r.maxY-inner};
        if(edge==2) return {r.minX+inner,r.minY+a,r.minX+outer,r.minY+b};
        return {r.minX+a,r.minY+inner,r.minX+b,r.minY+outer};
    }
    Point RoadEdgePoint(int edge,float along,float inset,float z) const {
        const Rect r=tile.bounds;
        if(edge==0) return {r.maxX-inset,r.minY+along,z};
        if(edge==1) return {r.minX+along,r.maxY-inset,z};
        if(edge==2) return {r.minX+inset,r.minY+along,z};
        return {r.minX+along,r.minY+inset,z};
    }
    unsigned EdgeFinish(int edge) const {
        const Point p=RoadEdgePoint(edge,0,0,0);
        const int axis=edge%2==0?int(std::lround(p.x+tile.originX*4.0)):
            int(std::lround(p.y+tile.originY*4.0));
        return unsigned(axis)*73856093u^unsigned(edge%2)*19349663u;
    }
    void WalkingPatch(Rect r,float offset,Role role,unsigned variation,float ao=1.f) {
        if(!Valid(r)) return;
        auto patch=[&](float minX,float minY,float maxX,float maxY) {
            WalkQuad({minX,minY,offset},{maxX,minY,offset},
                {maxX,maxY,offset},{minX,maxY,offset},role,variation,ao);
        };
        if(!walkGrade || tile.road) {patch(r.minX,r.minY,r.maxX,r.maxY);return;}
        // The grade field interpolates between tile centres. Use the same
        // breakpoints for the tread, paving and adjoining joints.
        const float midX=(tile.bounds.minX+tile.bounds.maxX)*.5f;
        const float midY=(tile.bounds.minY+tile.bounds.maxY)*.5f;
        const float cutX=Clamp(midX,r.minX,r.maxX),cutY=Clamp(midY,r.minY,r.maxY);
        const float xs[]={r.minX,cutX,r.maxX},ys[]={r.minY,cutY,r.maxY};
        for(int y=0;y<2;++y) for(int x=0;x<2;++x)
            if(Valid({xs[x],ys[y],xs[x+1],ys[y+1]})) patch(xs[x],ys[y],xs[x+1],ys[y+1]);
    }
    void Paving(Rect area,Role role=Role::Paving,float offset=0.f) {
        // The bond is longer in X, shifted by half a plate every row. Clip each
        // real plate after its joints are inset, so cell cuts never add seams.
        const double length=role==Role::Ground?5.80:3.18;
        const double width=role==Role::Ground?3.10:1.36;
        constexpr double phaseX=.47,phaseY=.34;
        const double baseX=double(tile.originX)*4,baseY=double(tile.originY)*4;
        const bool broad=role==Role::Ground;
        const double gap=broad?.034:ruined?.021:stabilized?.0185:.016;
        const int firstRow=int(std::floor((area.minY+baseY-phaseY)/width));
        const int lastRow=int(std::floor((area.maxY+baseY-phaseY)/width));
        WalkingPatch(area,offset-(broad?.011f:.0035f),role,0,broad?.73f:.71f);
        for(int row=firstRow;row<=lastRow;row++) {
            const double y=phaseY+row*width-baseY;
            const double shift=phaseX+(row%2!=0?length*.5:0);
            const int firstCol=int(std::floor((area.minX+baseX-shift)/length));
            const int lastCol=int(std::floor((area.maxX+baseX-shift)/length));
            for(int col=firstCol;col<=lastCol;col++) {
                const double x=shift+col*length-baseX;
                const Rect plate={(std::max)(area.minX,float(x+gap)),(std::max)(area.minY,float(y+gap)),
                    (std::min)(area.maxX,float(x+length-gap)),(std::min)(area.maxY,float(y+width-gap))};
                const unsigned finish=unsigned(col)*73856093u^unsigned(row)*19349663u;
                WalkingPatch(plate,offset,role,finish);
            }
        }
    }
    using SurfacePolygon=std::vector<Point>;
    static Rect Intersect(Rect a,Rect b) {
        return {(std::max)(a.minX,b.minX),(std::max)(a.minY,b.minY),
            (std::min)(a.maxX,b.maxX),(std::min)(a.maxY,b.maxY)};
    }
    static Rect SurfaceBounds(const SurfacePolygon& surface) {
        const auto p=surface.front();
        Rect bounds={p.x,p.y,p.x,p.y};
        for(const auto& point:surface) {
            bounds.minX=(std::min)(bounds.minX,point.x);bounds.maxX=(std::max)(bounds.maxX,point.x);
            bounds.minY=(std::min)(bounds.minY,point.y);bounds.maxY=(std::max)(bounds.maxY,point.y);
        }
        return bounds;
    }
    static SurfacePolygon ClipSurface(SurfacePolygon surface,Rect bounds) {
        const float limits[]={bounds.minX,bounds.minY,bounds.maxX,bounds.maxY};
        for(int side=0;side<4 && !surface.empty();++side) {
            const auto distance=[&](Point p) {
                const float coordinate=side%2==0?p.x:p.y;
                return side<2?coordinate-limits[side]:limits[side]-coordinate;
            };
            SurfacePolygon part;
            Point previous=surface.back();
            float before=distance(previous);
            for(const Point current:surface) {
                const float after=distance(current);
                if((before>=0.f)!=(after>=0.f)) {
                    const float t=before/(before-after);
                    Point cut={previous.x+(current.x-previous.x)*t,previous.y+(current.y-previous.y)*t,
                        previous.z+(current.z-previous.z)*t};
                    if(side%2==0) cut.x=limits[side];else cut.y=limits[side];
                    part.push_back(cut);
                }
                if(after>=0.f) part.push_back(current);
                previous=current;before=after;
            }
            surface.swap(part);
        }
        return surface;
    }
    void AlleyPatches(const SurfacePolygon& surface,const std::vector<Rect>& floor,bool alongX) {
        const auto bounds=SurfaceBounds(surface);
        const float midX=(tile.bounds.minX+tile.bounds.maxX)*.5f;
        const float midY=(tile.bounds.minY+tile.bounds.maxY)*.5f;
        for(const auto& area:floor) {
            const Rect available=Intersect(bounds,area);
            if(!Valid(available)) continue;
            // Match the same grade breakpoints as the adjoining sidewalk.
            const float x=Clamp(midX,available.minX,available.maxX),y=Clamp(midY,available.minY,available.maxY);
            const Rect graded[]={{available.minX,available.minY,x,y},{x,available.minY,available.maxX,y},
                {available.minX,y,x,available.maxY},{x,y,available.maxX,available.maxY}};
            if(!walkGrade) AlleyMasonry(surface,available,alongX);
            else for(const auto& part:graded) if(Valid(part)) AlleyMasonry(surface,part,alongX);
        }
    }
    void AlleyMasonry(const SurfacePolygon& outline,Rect area,bool alongX) {
        const auto surface=ClipSurface(outline,area);
        if(surface.size()<3) return;
        const auto fill=[&](const SurfacePolygon& polygon,float offset,unsigned finish,float occlusion) {
            for(size_t i=1;i+1<polygon.size();++i) {
                Point a=polygon.front(),b=polygon[i],c=polygon[i+1];
                a.z+=offset;b.z+=offset;c.z+=offset;
                WalkTriangle(a,b,c,Role::AlleyStone,finish,occlusion);
            }
        };
        // Stagger ashlar courses along the direction of travel. Clip each stone
        // to the landing and tile cuts without repeating joints at the seam.
        constexpr double length=1.96,width=.76,phaseU=.31,phaseV=.22,gap=.014;
        const double baseU=double(alongX?tile.originX:tile.originY)*4.;
        const double baseV=double(alongX?tile.originY:tile.originX)*4.;
        const double loU=alongX?area.minX:area.minY,hiU=alongX?area.maxX:area.maxY;
        const double loV=alongX?area.minY:area.minX,hiV=alongX?area.maxY:area.maxX;
        fill(surface,-.003f,0,.86f);
        const int firstRow=int(std::floor((loV+baseV-phaseV)/width));
        const int lastRow=int(std::floor((hiV+baseV-phaseV)/width));
        for(int row=firstRow;row<=lastRow;++row) {
            const double v=phaseV+row*width-baseV;
            const double shift=phaseU+(row%2!=0?length*.5:0.);
            const int firstCol=int(std::floor((loU+baseU-shift)/length));
            const int lastCol=int(std::floor((hiU+baseU-shift)/length));
            for(int col=firstCol;col<=lastCol;++col) {
                const double u=shift+col*length-baseU;
                const float left=float(u+gap),right=float(u+length-gap);
                const float bottom=float(v+gap),top=float(v+width-gap);
                const Rect stone=alongX?Rect{left,bottom,right,top}:Rect{bottom,left,top,right};
                const unsigned finish=unsigned(col)*73856093u^unsigned(row)*19349663u;
                fill(ClipSurface(surface,stone),0.f,finish,1.f);
            }
        }
    }
    bool RecessedAlley() const {
        if(!tile.alley) return false;
        for(float seam:tile.alleyProfile.seams) if(seam<0.f) return true;
        return tile.alleyProfile.center<0.f;
    }
    template<class Visit>
    void AlleyCells(Visit visit) const {
        const auto& breaks=AlleySurface::Breaks;
        constexpr size_t count=sizeof(breaks)/sizeof(float);
        const float x=(tile.bounds.minX+tile.bounds.maxX)*.5f,y=(tile.bounds.minY+tile.bounds.maxY)*.5f;
        const unsigned edges=tile.alleyEdges&15u;
        const auto corner=[&](float dx,float dy) {
            return Point{x+dx,y+dy,AlleySurface::LatticeOffset(edges,tile.alleyProfile,dx,dy)};
        };
        for(size_t j=0;j+1<count;++j) for(size_t i=0;i+1<count;++i) {
            const float x0=breaks[i],x1=breaks[i+1],y0=breaks[j],y1=breaks[j+1];
            const bool tread=AlleySurface::TreadContains(edges,(x0+x1)*.5f,(y0+y1)*.5f);
            visit(corner(x0,y0),corner(x1,y0),corner(x1,y1),corner(x0,y1),tread);
        }
    }
    void Alley(const std::vector<Rect>& floor,bool recessed) {
        constexpr float halfWidth=AlleySurface::HalfWidth;
        constexpr float surfaceOffset=.006f;
        const Rect r=tile.bounds;
        const float x=(r.minX+r.maxX)*.5f,y=(r.minY+r.maxY)*.5f;
        const unsigned edges=tile.alleyEdges&15u;
        const auto tread=[&](float localX,float localY) {
            const float height=AlleySurface::LatticeOffset(edges,tile.alleyProfile,localX,localY);
            return Point{x+localX,y+localY,height+surfaceOffset};
        };
        const auto pave=[&](Rect patch,bool alongX) {
            AlleyPatches({tread(patch.minX,patch.minY),tread(patch.maxX,patch.minY),
                tread(patch.maxX,patch.maxY),tread(patch.minX,patch.maxY)},floor,alongX);
        };
        bool raised=tile.alleyProfile.center>0.f;
        for(float seam:tile.alleyProfile.seams) raised|=seam>0.f;
        if(!raised && !recessed && edges==5u) {
            pave({-2.f,-halfWidth,2.f,halfWidth},true);
        } else if(!raised && !recessed && edges==10u) {
            pave({-halfWidth,-2.f,halfWidth,2.f},false);
        } else {
            // The pad stays level while each full-width arm joins its neighbor.
            pave({-halfWidth,-halfWidth,halfWidth,halfWidth},(edges&5u)!=0 || edges==0u);
            const Rect arms[]={{halfWidth,-halfWidth,2.f,halfWidth},{-halfWidth,halfWidth,halfWidth,2.f},
                {-2.f,-halfWidth,-halfWidth,halfWidth},{-halfWidth,-2.f,halfWidth,-halfWidth}};
            for(int edge=0;edge<4;++edge) if(edges&(1u<<edge)) pave(arms[edge],edge%2==0);
        }
        if(!raised && !recessed) return;

        // Mesh the narrow sloping stone shoulder with the same triangle
        // split used by the walking-height query, including concave turns.
        const auto fascia=[&](Point a,Point b,Point c,bool replacesBase) {
            const float deepest=(std::min)({a.z,b.z,c.z});
            const bool level=deepest==0.f && (std::max)({a.z,b.z,c.z})==0.f;
            if(level && !replacesBase) return;
            // A level half of a cut cell restores the surrounding stone.
            // The lower stone face gathers a little contact shadow at its foot.
            const Role role=level?(tile.blockFloor?Role::Ground:Role::Paving):Role::Boundary;
            const float ao=level?1.f:deepest<0.f?Clamp(.99f+.21f*deepest,.90f,.99f):.88f;
            if(!level) for(Point* p:{&a,&b,&c})
                if(AlleySurface::TreadContains(edges,p->x-x,p->y-y)) p->z+=surfaceOffset;
            for(const auto& area:floor) {
                const auto visible=ClipSurface({a,b,c},area);
                for(size_t k=1;k+1<visible.size();++k)
                    WalkTriangle(visible.front(),visible[k],visible[k+1],role,0,ao);
            }
        };
        AlleyCells([&](Point a,Point b,Point c,Point d,bool isTread) {
            if(isTread || (a.z==0.f && b.z==0.f && c.z==0.f && d.z==0.f)) return;
            const bool replacesBase=(std::min)({a.z,b.z,c.z,d.z})<0.f;
            fascia(a,b,c,replacesBase);
            fascia(a,c,d,replacesBase);
        });
    }
    void WalkBand(int edge,float a,float b,float inner,float outer,float top,float thickness,
        float bevel,Role role,unsigned variation) {
        // Shape the profile across the street, without bevels at 4 m cuts along it.
        bevel=(std::min)(bevel,(outer-inner)*.20f);
        auto quad=[&](float lo,float hi,float lower,float upper,float ao=1.f) {
            const auto p=RoadEdgePoint(edge,a,lo,lower),q=RoadEdgePoint(edge,b,lo,lower);
            const auto r=RoadEdgePoint(edge,b,hi,upper),s=RoadEdgePoint(edge,a,hi,upper);
            if(edge==0 || edge==3) WalkQuad(p,q,r,s,role,variation,ao);
            else WalkQuad(p,s,r,q,role,variation,ao);
        };
        quad(inner+bevel,outer-bevel,top,top);
        quad(inner,inner+bevel,top-bevel,top);
        quad(outer-bevel,outer,top,top-bevel);
        quad(inner,inner,top-thickness,top-bevel,.89f);
        quad(outer,outer,top-bevel,top-thickness,.85f);
    }
    void Hatch(Rect r,float top,unsigned variation) {
        // A dark gasket, metallic rim and recessed fixing pockets read separately.
        Flat(r,top,Role::Joint,variation,.57f);
        Rect lid={r.minX+.065f,r.minY+.065f,r.maxX-.065f,r.maxY-.065f};
        Slab(lid,top+.004f,.01f,.014f,Role::Metal,variation);
        const float width=lid.maxX-lid.minX,height=lid.maxY-lid.minY;
        for(float offset:{.29f,.50f,.71f}) {
            const float x=lid.minX+width*offset;
            Flat({x-.045f,lid.minY+.20f*height,x+.045f,lid.maxY-.20f*height},top+.006f,Role::Joint,variation,.63f);
        }
        for(float x:{lid.minX+.09f,lid.maxX-.09f}) for(float y:{lid.minY+.09f,lid.maxY-.09f})
            Flat({x-.035f,y-.035f,x+.035f,y+.035f},top+.006f,Role::Joint,variation,.68f);
    }
    void RoadChevron(int edge,float center,float inset,int direction) {
        // Project over the carriageway as two coplanar inlays, not a raised sign.
        auto p=[&](float along,float across) {return RoadEdgePoint(edge,center+direction*along,inset+across,.015f);};
        auto leg=[&](Point a,Point b,Point c,Point d) {
            const float cross=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
            if(cross>0) Quad(a,b,c,d,Role::Guidance,tile.id);
            else Quad(a,d,c,b,Role::Guidance,tile.id);
        };
        leg(p(-.34f,-.40f),p(-.08f,-.40f),p(.40f,0),p(.12f,0));
        leg(p(.12f,0),p(.40f,0),p(-.08f,.40f),p(-.34f,.40f));
    }
    bool RoadServiceBelt(int edge) {
        const unsigned id=EdgeFinish(edge);
        // Long and short lens cassettes sit in a graphite track shared by adjacent cells.
        Flat(Edge(edge,0,4,.11f,.91f),.009f,Role::Joint,id,.84f);
        Flat(Edge(edge,0,4,.15f,.23f),.011f,Role::Metal,id);
        Flat(Edge(edge,0,4,.78f,.86f),.011f,Role::Metal,id);
        auto cassette=[&](float start,float end) {
            Flat(Edge(edge,start,end,.29f,.72f),.012f,Role::Metal,id);
            Flat(Edge(edge,start+.10f,end-.10f,.35f,.66f),.014f,Role::Guidance,id);
        };
        cassette(.18f,2.39f);
        cassette(2.80f,3.80f);
        Flat(Edge(edge,2.53f,2.68f,.36f,.59f),.012f,Role::YellowPaint,id);

        // Chevron stations remain visible in distant tiles and stationary through camera rebuilds.
        const bool runsAlongY=edge%2==0;
        const int origin=runsAlongY?tile.originY:tile.originX;
        const double lo=runsAlongY?tile.bounds.minY:tile.bounds.minX;
        const double hi=runsAlongY?tile.bounds.maxY:tile.bounds.maxX;
        const int station=int(std::lround(origin+(lo+hi)/8.0));
        if((station+int(id%5u))%5!=0) return false;
        const int direction=(edge==0 || edge==3)?1:-1;
        for(float along:{.95f,1.98f,3.01f}) RoadChevron(edge,along,1.60f,direction);
        return true;
    }
    void Road() {
        const Rect r=tile.bounds;
        // A continuous carriageway shares height, finish and UVs across tile cuts.
        Flat(r,.008f,Role::Road,0);
        const bool alongX=tile.roadAlongX;
        if(tile.junction || tile.crossing) return;
        const unsigned exposed=~tile.roadNeighbors&15u;
        const unsigned parallel=exposed&(alongX?10u:5u);
        bool hasChevrons=false;
        for(int edge=0;edge<4;edge++) {
            const unsigned side=1u<<edge;
            if(parallel&side) hasChevrons=RoadServiceBelt(edge) || hasChevrons;
            else if(!parallel && (exposed&side))
                Flat(Edge(edge,.22f,3.78f,.12f,.23f),.010f,Role::Metal,tile.id,.82f);
        }
        if(!hasChevrons && tile.id%17==0)
            Hatch({r.minX+1.10f,r.minY+1.09f,r.minX+2.42f,r.minY+1.99f},.011f,tile.id);
    }
    void Drain(int edge,float a,float b) {
        if(b-a<.1f) return;
        const unsigned id=EdgeFinish(edge);
        WalkingPatch(Edge(edge,a,b,0,DrainWidth),-.075f,Role::Joint,id,.58f);
        // The structural kerb face reaches the road and leaves the deeper channel behind it.
        WalkBand(edge,a,b,0,.22f,tile.crossing?0.f:.01f,tile.crossing?.065f:.13f,.028f,Role::Curb,id);
        WalkingPatch(Edge(edge,a,b,.22f,.27f),-.008f,Role::Joint,id,.70f);
        WalkBand(edge,a,b,.27f,.35f,0,.054f,.012f,Role::Metal,id);
        WalkBand(edge,a,b,.69f,.77f,0,.054f,.012f,Role::Metal,id);
        WalkingPatch(Edge(edge,a,b,.77f,DrainWidth),-.009f,Role::Joint,id,.73f);
        WalkingPatch(Edge(edge,a,b,DrainWidth,WalkServiceWidth-.06f),-.003f,
            tile.crossing?Role::Paving:Role::Boundary,id,.90f);
        WalkingPatch(Edge(edge,a,b,WalkServiceWidth-.06f,WalkServiceWidth),.001f,Role::Curb,id);
        if(tile.crossing) {
            // Covered grates stay flush with the ramp. Dark openings are inlays here.
            WalkingPatch(Edge(edge,a,b,.35f,.69f),-.004f,Role::Metal,id);
            for(float t=a+.13f;t<b-.08f;t+=.37f)
                WalkingPatch(Edge(edge,t-.037f,t+.037f,.39f,.65f),-.002f,Role::Joint,id,.64f);
            if(b-a>.8f) WalkingPatch(Edge(edge,a+.17f,b-.17f,.95f,1.13f),.002f,Role::YellowPaint,id,.88f);
        } else {
            const Rect r=tile.bounds;
            const double base=edge%2==0?r.minY+double(tile.originY)*4:r.minX+double(tile.originX)*4;
            constexpr double period=.34,bar=.118,phase=.07;
            for(int i=int(std::floor((base+a-phase)/period));phase+i*period<base+b;i++) {
                const float t=float(phase+i*period-base);
                WalkingPatch(Edge(edge,(std::max)(t,a),(std::min)(float(t+bar),b),.35f,.69f),-.006f,Role::Metal,id);
            }
            WalkingPatch(Edge(edge,a,b,.50f,.54f),-.004f,Role::Metal,id,.85f);
        }
    }
    void Walk() {
        const Rect r=tile.bounds;
        const unsigned streetEdges=tile.walk?tile.roadEdges:0u;
        std::vector<Rect> paving={r};
        for(int edge=0;edge<4;edge++) if(streetEdges&(1u<<edge)) {
            std::vector<Rect> next;
            for(const auto& p:paving) {const auto pieces=Exclude(p,Edge(edge,0,4,0,WalkServiceWidth));next.insert(next.end(),pieces.begin(),pieces.end());}
            paving=std::move(next);
        }
        if(RecessedAlley()) {
            // Cut the same cells whose tread or bevel now lies below grade.
            // Otherwise the regular paving would occlude the recessed floor.
            auto surrounding=paving;
            AlleyCells([&](Point a,Point b,Point c,Point d,bool) {
                if((std::min)({a.z,b.z,c.z,d.z})>=0.f) return;
                const Rect cut={a.x,a.y,c.x,c.y};
                std::vector<Rect> next;
                for(const auto& area:surrounding) {
                    const auto pieces=Exclude(area,cut);
                    next.insert(next.end(),pieces.begin(),pieces.end());
                }
                surrounding=std::move(next);
            });
            for(const auto& area:surrounding) Paving(area,tile.blockFloor?Role::Ground:Role::Paving);
            Alley(paving,true);
        } else {
            for(const auto& area:paving) Paving(area,tile.blockFloor?Role::Ground:Role::Paving);
            if(tile.alley) Alley(paving,false);
        }
        for(int edge=0;edge<4;edge++) if(streetEdges&(1u<<edge)) {
            const int low=(edge%2==0)?3:2,high=(edge%2==0)?1:0;
            Drain(edge,streetEdges&(1u<<low)?WalkServiceWidth:0.f,
                streetEdges&(1u<<high)?4.f-WalkServiceWidth:4.f);
        }
        // Join matching strips around each corner without a separate raised block.
        for(int xside=0;xside<2;xside++) for(int yside=0;yside<2;yside++) {
            const int xe=xside?0:2,ye=yside?1:3;
            if(!(streetEdges&(1u<<xe)) || !(streetEdges&(1u<<ye))) continue;
            auto cornerBand=[&](float lo,float hi,float z,Role role,float ao=1.f) {
                const float a=yside?4.f-WalkServiceWidth:lo,b=yside?4.f-lo:WalkServiceWidth;
                const float c=xside?4.f-WalkServiceWidth:hi,d=xside?4.f-hi:WalkServiceWidth;
                WalkingPatch(Edge(xe,a,b,lo,hi),z,role,EdgeFinish(xe),ao);
                if(hi<WalkServiceWidth) WalkingPatch(Edge(ye,c,d,lo,hi),z,role,EdgeFinish(ye),ao);
            };
            cornerBand(0,.22f,.01f,Role::Curb);
            cornerBand(.22f,.27f,-.008f,Role::Joint,.70f);
            cornerBand(.27f,.35f,0,Role::Metal);
            cornerBand(.35f,.69f,-.004f,Role::Metal);
            cornerBand(.69f,.77f,0,Role::Metal);
            cornerBand(.77f,DrainWidth,-.009f,Role::Joint,.73f);
            cornerBand(DrainWidth,WalkServiceWidth-.06f,-.003f,tile.crossing?Role::Paving:Role::Boundary,.90f);
            cornerBand(WalkServiceWidth-.06f,WalkServiceWidth,.001f,Role::Curb);
        }
        if(!tile.crossing && !tile.junction && !tile.alley && tile.id%19==0 && streetEdges) {
            const Rect hatch={r.minX+1.10f,r.minY+1.10f,r.minX+2.40f,r.minY+2.00f};
            for(const auto& area:paving) if(hatch.minX>=area.minX && hatch.minY>=area.minY &&
                hatch.maxX<=area.maxX && hatch.maxY<=area.maxY) {
                Hatch(hatch,.123f,tile.id);
                break;
            }
        }
    }
public:
    Builder(RenderMesh& out,const Tile& input,const WalkGrade& grade):output(out),tile(input),walkGrade(grade),
        ruined(input.stage==WorldContent::DevelopmentStage::Ruined),
        stabilized(input.stage==WorldContent::DevelopmentStage::Stabilized),
        powered(input.guidancePowered && (input.stage==WorldContent::DevelopmentStage::Restored || input.stage==WorldContent::DevelopmentStage::Advanced)) {}
    void Build() {
        if(tile.road) {Road();return;}
        if(tile.walk || tile.blockFloor) Walk();
        else if(tile.alley) Alley({tile.bounds},RecessedAlley());
    }
};
inline void AppendTile(RenderMesh& output,const Tile& tile,const WalkGrade& grade={}) {
    Builder(output,tile,grade).Build();
}
} }
