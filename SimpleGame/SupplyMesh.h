#pragma once
#include "ModularBuildingModel.h"
#include "ItemArt.h"
#include <array>
#include <cmath>

// Metre-scale, opaque meshes. Each model is built once and uploaded through
// the same vertex, material and depth path as the modular buildings.
namespace SupplyMesh {
using namespace ModularBuildings;
enum Fixture { Clinic=ItemArt::Count, Counter, Workbench, Desk, Bed, Seats, Sofa, Shelves, Books, ToolRack, Register, Terminal, ToolDesk, Planter, Freight, LockerBank, ReadingTable, WardCart, SideTable, Cartons, FileDrawers, Trolley, HomeBed, Wardrobe, Kitchen, ShoeRack, WashBasin, BaseCount };
constexpr int Styles=5, StyleSize=BaseCount-Bed, Scatter=BaseCount+(Styles-1)*StyleSize, Cistern=Scatter+4, Tap=Cistern+1, Pantry=Tap+8, Outlet=Pantry+4, Shroud=Outlet+2, Memorial=Shroud+1, PropertyBag=Memorial+1, Plaque=PropertyBag+1, Fridge=Plaque+1, FridgeOn=Fridge+1, Car=FridgeOn+1, CarActive=Car+1, CarLeft=CarActive+1, CarRight=CarLeft+1;
constexpr int StreetLamp=CarRight+1, Garden=StreetLamp+1, Hedge=Garden+1, Bench=Hedge+1, Recycling=Bench+1, BayX=Recycling+1, BayY=BayX+1, AssetCount=BayY+1;
inline float pantryHeight(int variant) {return variant==0?.80f:variant==1?.46f:variant==2?.68f:.35f;}
inline int kind(int id) {
    return id>=Bed && id<Scatter?Bed+(id-Bed)%StyleSize:id;
}
inline bool isContainer(int id) {
    const int k=kind(id);
    return k==Fridge || k==Cartons || k==LockerBank || k==Wardrobe ||
           k==FileDrawers || k==Shelves || k==Freight || (id>=Pantry && id<Outlet);
}
inline bool isRest(int id) {
    const int base=kind(id);
    return base==Bed || base==Sofa || base==HomeBed;
}
inline float lamp(int id) {
    const int style=(id-Bed)/StyleSize,kind=id-style*StyleSize;
    if(style==3) return 0.f;
    return kind==SideTable?1.f:kind==Terminal?.55f:kind==ReadingTable && style==2?.8f:0.f;
}
constexpr float CarWheelRadius=.375f;
constexpr float CounterHeight=.84f;
struct Builder {
    Model mesh;
    void vertex(Point p,Point n,unsigned rgb) {
        mesh.bounds.Add(p);
        mesh.vertices.push_back({p.x,p.y,p.z,n.x,n.y,n.z,
            float(rgb>>16)/255,float((rgb>>8)&255)/255,float(rgb&255)/255,1});
    }
    void quad(Point a,Point b,Point c,Point d,Point n,unsigned color) {
        for(Point p:{a,b,c,a,c,d}) vertex(p,n,color);
    }
    void box(float x,float y,float z,float w,float d,float h,unsigned color) {
        float l=x-w/2,r=x+w/2,f=y-d/2,b=y+d/2,t=z+h;
        quad({l,f,z},{r,f,z},{r,f,t},{l,f,t},{0,-1,0},color);
        quad({r,b,z},{l,b,z},{l,b,t},{r,b,t},{0,1,0},color);
        quad({r,f,z},{r,b,z},{r,b,t},{r,f,t},{1,0,0},color);
        quad({l,b,z},{l,f,z},{l,f,t},{l,b,t},{-1,0,0},color);
        quad({l,f,t},{r,f,t},{r,b,t},{l,b,t},{0,0,1},color);
        quad({l,b,z},{r,b,z},{r,f,z},{l,f,z},{0,0,-1},color);
    }
    void round(float x,float y,float z,float r,float h,unsigned color) {
        for(int i=0;i<12;i++) {
            float a=i*.52359878f,b=(i+1)*.52359878f;
            Point p{x+r*std::cos(a),y+r*std::sin(a),z},q{x+r*std::cos(b),y+r*std::sin(b),z};
            Point u{p.x,p.y,z+h},v{q.x,q.y,z+h};
            quad(p,q,v,u,{std::cos((a+b)/2),std::sin((a+b)/2),0},color);
            for(Point k:{u,v,Point{x,y,z+h}}) vertex(k,{0,0,1},color);
            for(Point k:{q,p,Point{x,y,z}}) vertex(k,{0,0,-1},color);
        }
    }
    void page(float x,float y,float z,float angle,unsigned color) {
        const float c=std::cos(angle),s=std::sin(angle);
        auto corner=[&](float u,float v) {return Point{x+c*u-s*v,y+s*u+c*v,z};};
        quad(corner(-.113f,-.15f),corner(.113f,-.15f),corner(.113f,.15f),corner(-.113f,.15f),{0,0,1},color);
        for(int i=0;i<3;++i) {
            z+=.001f;
            float v=.08f-i*.035f;
            quad(corner(-.076f,v),corner(.066f,v),corner(.066f,v+.012f),corner(-.076f,v+.012f),{0,0,1},0x695f4d);
        }
    }
    Model finish() {
        Part part{};
        part.role=Equipment;part.bounds=mesh.bounds;part.count=unsigned(mesh.vertices.size());
        mesh.parts.push_back(part);mesh.materials.emplace_back();
        return std::move(mesh);
    }
    Model build(int item) {
        if(item>=StreetLamp) {
            constexpr unsigned iron=0x172e3b,trim=0x69909e,shell=0xe6f0ed,glass=0x143848;
            constexpr unsigned mint=0x48ffdb,amber=0xffac38;
            // Chamfered casings share the shuttle's ceramic shell and inset glass.
            auto pod=[&](float x,float y,float z,float w,float d,float h,unsigned color) {
                const float a=w*.5f,b=d*.5f,c=.24f*(std::min)(w,d);
                const float u[]={-a+c,a-c,a,a,a-c,-a+c,-a,-a};
                const float v[]={-b,-b,-b+c,b-c,b,b,b-c,-b+c};
                for(int k=0;k<8;++k) {
                    const int j=(k+1)%8;
                    const float dx=u[j]-u[k],dy=v[j]-v[k],len=std::hypot(dx,dy);
                    const Point p{x+u[k],y+v[k],z+h},q{x+u[j],y+v[j],z+h};
                    quad({p.x,p.y,z},{q.x,q.y,z},q,p,{dy/len,-dx/len,0},color);
                    for(Point t:{p,q,Point{x,y,z+h}}) vertex(t,{0,0,1},color);
                }
            };
            if(item==StreetLamp) {
                pod(0,0,0,.62f,.62f,.21f,iron);
                pod(0,0,.21f,.50f,.50f,.58f,shell);
                pod(0,0,.79f,.45f,.45f,.08f,mint);
                box(0,0,.87f,.24f,.27f,3.08f,iron);
                for(int sign:{-1,1}) {
                    box(sign*.16f,0,.87f,.09f,.29f,2.82f,shell);
                    box(0,sign*.14f,1.f,.07f,.015f,.77f,mint);
                }
                pod(0,0,3.81f,2.24f,.79f,.15f,iron);
                pod(0,0,3.96f,2.38f,.87f,.14f,shell);
                pod(0,0,4.1f,2.03f,.69f,.04f,glass);
                for(int sign:{-1,1}) {
                    pod(sign*.67f,0,3.71f,.84f,.60f,.10f,mint);
                    for(int i=1;i<4;++i) box(sign*.22f*i,0,4.14f,.022f,.64f,.01f,trim);
                }
            } else if(item==Garden || item==Hedge) {
                pod(0,0,0,3.74f,1.94f,.09f,iron);
                pod(0,0,.09f,3.54f,1.73f,.21f,shell);
                pod(0,0,.30f,3.32f,1.56f,.09f,glass);
                pod(0,0,.39f,3.11f,1.36f,.05f,0x443f36);
                for(int sign:{-1,1}) box(0,sign*.788f,.32f,.74f,.02f,.055f,mint);
                for(int i=0;i<7;++i) {
                    float x=(i-3)*.36f,y=(i%2?.17f:-.17f);
                    float h=(item==Hedge?.62f:.25f)+.07f*(i%3);
                    round(x,y,.36f,.32f,h,i%2?0x577f51:0x79974f);
                    if(item==Garden) round(x,y,.36f+h,.105f,.09f,i%2?0xf1b150:0xdf867c);
                }
                if(item==Garden) {
                    // A planted courtyard tree with three overlapping crowns.
                    round(0,0,.36f,.145f,2.46f,0x6e5141);
                    for(int i=-1;i<=1;++i) {
                        float z=i==0?2.75f:2.02f;
                        unsigned leaf=i<0?0x456747:i?0x537e52:0x759851;
                        // Stagger the lobes and taper each silhouette in three rings.
                        auto crown=[&](int k,int layer) {
                            const float a=.78539816f*(k+.23f*i);
                            const float r=(layer==0?.36f:layer==1?.96f:layer==2?.74f:.12f)
                                *(1.f+.11f*std::sin(3*a+i));
                            return Point{i*.74f+r*std::cos(a),i*.29f+r*std::sin(a),
                                z-.35f+.63f*layer+.12f*std::cos(2*a+i)};
                        };
                        for(int k=0;k<8;++k) for(int layer=0;layer<3;++layer) {
                            const float a=.78539816f*(k+.5f+.23f*i);
                            quad(crown(k,layer),crown(k+1,layer),crown(k+1,layer+1),crown(k,layer+1),
                                {.8f*std::cos(a),.8f*std::sin(a),.6f*(layer-1)},leaf);
                        }
                        for(int k=0;k<8;++k) {
                            vertex(crown(k,3),{0,0,1},leaf);
                            vertex(crown(k+1,3),{0,0,1},leaf);
                            vertex({i*.74f,i*.29f,z+1.65f},{0,0,1},leaf);
                        }
                    }
                }
            } else if(item==Bench) {
                pod(0,0,0,3.72f,2.14f,.055f,trim);
                pod(0,0,.055f,2.59f,.76f,.32f,iron);
                pod(0,0,.375f,2.84f,.96f,.15f,shell);
                for(int i=-1;i<=1;++i) {
                    pod(i*.79f,-.1f,.525f,.74f,.62f,.085f,trim);
                    pod(i*.79f,.33f,.525f,.74f,.17f,.48f,shell);
                    box(i*.79f,-.384f,.22f,.50f,.03f,.065f,mint);
                }
                for(int side:{-1,1}) {
                    pod(1.48f*side,0,.055f,.64f,1.16f,.69f,shell);
                    pod(1.48f*side,0,.745f,.54f,.96f,.07f,glass);
                    box(1.48f*side,0,.816f,.28f,.12f,.016f,mint);
                }
            } else if(item==Recycling) {
                pod(0,0,0,2.56f,1.18f,.17f,iron);
                for(int i=-1;i<=1;++i) {
                    const float x=i*.78f;
                    pod(x,0,.17f,.74f,.97f,.72f,shell);
                    pod(x,0,.89f,.71f,.89f,.39f,glass);
                    pod(x,0,1.28f,.75f,.98f,.12f,trim);
                    box(x,-.45f,1.09f,.43f,.046f,.10f,i<0?amber:i?mint:0x57a9ff);
                    box(x,-.49f,.38f,.12f,.02f,.35f,trim);
                }
            } else {
                // Four corner brackets leave the lane arrows unobstructed.
                auto mark=[&](float x,float y,float w,float d) {
                    if(item==BayX) box(x,y,.025f,w,d,.018f,0x8ae3cc);
                    else box(y,x,.025f,d,w,.018f,0x8ae3cc);
                };
                for(int i:{-1,1}) for(int j:{-1,1}) {
                    mark(i*1.42f,j*1.42f,.78f,.11f);
                    mark(i*1.75f,j*1.16f,.12f,.54f);
                }
            }
            return finish();
        }
        if(item>=Car && item<=CarRight) {
            // Lenticular canopy, continuous light belt and enclosed hub motors.
            // Local -Y faces forward. Rings taper into the windscreen and tail.
            const unsigned shell=0xe9f2ef,carbon=0x101d2a,glass=0x163446,alloy=0x91acb7;
            const unsigned signal=item==Car?0x48ffdb:0xc8f2ff;
            struct Ring {float z,width,nose,tail,corner;};
            auto ringPoint=[](Ring r,int i) {
                const float a=(i%24)*.261799388f;
                const float x=cosf(a),y=sinf(a);
                const float end=y<0?r.nose:r.tail;
                return Point{r.width*copysignf(powf(fabsf(x),r.corner),x),
                             end*copysignf(powf(fabsf(y),r.corner),y),r.z};
            };
            auto belt=[&](Ring low,Ring high,unsigned color,bool lamp=false) {
                for(int i=0;i<24;++i) {
                    const auto a=ringPoint(low,i),b=ringPoint(low,i+1),c=ringPoint(high,i+1),d=ringPoint(high,i);
                    const float nx=(b.y-a.y)*(d.z-a.z),ny=(a.x-b.x)*(d.z-a.z);
                    const float nz=(b.x-a.x)*(d.y-a.y)-(b.y-a.y)*(d.x-a.x);
                    const float l=1.f/sqrtf(nx*nx+ny*ny+nz*nz);
                    unsigned ink=color;
                    if(lamp && i>=3 && i<=8) ink=0xff4e48;
                    if(lamp && i>=15 && i<=20) ink=0xc5ffff;
                    quad(a,b,c,d,{nx*l,ny*l,nz*l},ink);
                }
            };
            const Ring keel{.16f,.75f,1.48f,1.41f,.60f},sill{.33f,.94f,1.80f,1.69f,.58f};
            const Ring lip{.47f,.97f,1.86f,1.73f,.55f},band{.59f,.98f,1.85f,1.74f,.55f};
            const Ring beam{.665f,.98f,1.85f,1.74f,.55f},waist{.82f,.96f,1.76f,1.67f,.61f};
            const Ring base{.91f,.926f,1.62f,1.59f,.66f},visor{1.02f,.915f,1.53f,1.55f,.66f};
            const Ring crown{1.47f,.80f,1.04f,1.26f,.75f},cap{1.55f,.74f,.93f,1.19f,.77f};
            const Ring roof{1.60f,.67f,.83f,1.09f,.77f},sky{1.64f,.51f,.64f,.90f,.77f};
            belt(keel,sill,carbon);belt(sill,lip,alloy);belt(lip,band,carbon);
            belt(band,beam,signal,true);belt(beam,waist,shell);belt(waist,base,0xbcd1d7);
            belt(base,visor,carbon);belt(visor,crown,glass);belt(crown,cap,0x3b6376);
            belt(cap,roof,shell);belt(roof,sky,shell);
            belt(sky,{1.665f,.455f,.58f,.84f,.78f},carbon);
            for(int i=0;i<24;++i) {
                const Ring top{1.665f,.455f,.58f,.84f,.78f};
                for(auto p:{ringPoint(top,i),ringPoint(top,i+1),Point{0,0,top.z}})
                    vertex(p,{0,0,1},0x26495c);
            }
            round(0,.48f,1.67f,.19f,.037f,carbon);
            round(0,.48f,1.707f,.164f,.055f,signal);
            round(0,.48f,1.762f,.115f,.02f,carbon);
            for(float side:{-1.f,1.f}) {
                // Local +X is the left normal of forward. Fit the amber
                // strip to the visor seam instead of protruding from it.
                if((item==CarLeft && side>0) || (item==CarRight && side<0)) {
                    const int start=side>0?24:12;
                    auto lens=[&](Ring r,int index) {
                        auto p=ringPoint(r,index);
                        p.x*=1.012f;p.y*=1.012f;
                        return p;
                    };
                    for(int k=-5;k<5;++k) {
                        if(k==-2 || k==1) continue;
                        const int index=start+k;
                        const auto a=lens(base,index),b=lens(base,index+1);
                        const auto c=lens(visor,index+1),d=lens(visor,index);
                        const float inv=1.f/std::hypot(b.x-a.x,b.y-a.y);
                        const Point n{(b.y-a.y)*inv,(a.x-b.x)*inv,.12f};
                        for(const auto p:{a,b,c,a,c,d})
                            mesh.vertices.push_back({p.x,p.y,p.z,n.x,n.y,n.z,3.f,.53f,.025f,1.f});
                    }
                }
                // Narrow white canopy rails curve over the tinted glass.
                const int i=side>0?23:13;
                for(int k=0;k<2;++k) {
                    const Ring low=k?visor:base,high=k?crown:visor;
                    auto rail=[&](Ring r,float shift) {
                        auto p=ringPoint(r,i);
                        p.x+=side*.014f;p.y+=shift;return p;
                    };
                    quad(rail(low,-.046f*side),rail(low,.046f*side),rail(high,.046f*side),
                         rail(high,-.046f*side),{side,0,.18f},shell);
                }
                box(.97f*side,0,.32f,.04f,1.32f,.095f,carbon);
                box(.99f*side,0,.36f,.02f,1.04f,.04f,signal);
                for(float end:{-1.f,1.f}) {
                    const float cy=end*1.105f;
                    const auto firstWheelVertex=mesh.vertices.size();
                    auto wheel=[&](float x,float radius,float depth,unsigned color) {
                        auto rim=[&](float a,float offset) {
                            return Point{side*(x+offset),cy+radius*cosf(a),.377f+radius*sinf(a)};
                        };
                        for(int k=0;k<16;++k) {
                            float a=side*k*.39269908f,b=a+side*.39269908f;
                            quad(rim(a,0),rim(b,0),rim(b,depth),rim(a,depth),
                                {0,cosf(a),sinf(a)},color);
                            for(auto p:{Point{side*(x+depth),cy,.377f},rim(a,depth),rim(b,depth)}) vertex(p,{side,0,0},color);
                        }
                    };
                    wheel(.70f,CarWheelRadius,.29f,carbon);
                    wheel(.99f,.277f,.017f,signal);
                    wheel(1.007f,.23f,.012f,carbon);
                    wheel(1.019f,.079f,.014f,alloy);
                    // Swept spokes and a single bright indexing mark make roll
                    // visible even when the tyre silhouette is nearly circular.
                    for(int spoke=0;spoke<3;++spoke) {
                        const float a=spoke*2.0943951f;
                        auto point=[&](float r,float angle) {
                            return Point{side*1.036f,cy+r*cosf(angle),.377f+r*sinf(angle)};
                        };
                        quad(point(.055f,a-.39f),point(.222f,a+.08f),point(.222f,a+.40f),
                             point(.055f,a+.39f),{side,0,0},spoke==0?0x91f5ff:0xa0b7c5);
                    }
                    // Untextured vehicle vertices use UV for the local axle pivot.
                    for(auto j=firstWheelVertex;j<mesh.vertices.size();++j) {
                        mesh.vertices[j].u=cy;mesh.vertices[j].v=.377f;
                    }
                }
            }
            return finish();
        }
        if(item==Fridge || item==FridgeOn) {
            // Enamel doors, gasket, recessed grille, handles and power lamp.
            box(0,0,.045f,.694f,.60f,1.67f,0x566461);
            box(0,0,1.715f,.704f,.61f,.048f,0xd4d2bc);
            for(int i=0;i<2;++i) {
                const float z=i?1.208f:.118f,h=i?.485f:1.05f;
                box(0,-.30f,z-.013f,.68f,.043f,h+.025f,0x293334);
                box(0,-.325f,z,.677f,.054f,h,0xc1c8b6);
                box(-.255f,-.363f,z+(i?.055f:.67f),.047f,.065f,.30f,0x4a5559);
            }
            for(int j=0;j<3;++j) box(0,-.303f,.05f+.018f*j,.57f,.018f,.009f,0x232b30);
            box(.188f,-.357f,1.54f,.201f,.018f,.083f,0x273536);
            const unsigned light=item==FridgeOn?0x41ffcf:0x995239;
            box(.194f,-.371f,1.565f,.117f,.01f,.032f,light);
            box(.19f,-.206f,1.766f,.17f,.049f,.009f,light);
            box(.025f,-.36f,.81f,.147f,.012f,.195f,0xeee0b5);
            box(.014f,-.373f,.975f,.055f,.018f,.048f,0xa45645);
            return finish();
        }
        if(item==Plaque) {
            // Flat remembrance plate for paved surfaces and occupied rooms.
            box(0,0,.008f,.58f,.39f,.022f,0x756654);
            box(0,0,.030f,.53f,.34f,.008f,0x434f4e);
            for(int i=0;i<3;++i) box(.054f,.058f-i*.057f,.038f,.17f+i*.032f,.015f,.003f,0xddca9f);
            box(-.165f,-.034f,.038f,.015f,.18f,.003f,0x96af87);
            for(int i=0;i<5;++i) round(-.165f+.039f*cosf(i*1.25664f),.055f+.039f*sinf(i*1.25664f),
                .04f,.032f,.012f,0xf3ebd8);
            round(-.165f,.055f,.045f,.024f,.014f,0xe8ae55);
            return finish();
        }
        if(item==Memorial) {
            box(0,0,.01f,.58f,.36f,.1f,0x626463);
            box(0,.05f,.1f,.41f,.14f,.48f,0x949792);
            box(0,-.028f,.27f,.32f,.03f,.19f,0x4e5857);
            for(int i=0;i<3;++i) box(0,-.048f,.315f+i*.044f,.16f+i*.035f,.012f,.009f,0xd0c4a7);
            round(.17f,-.12f,.105f,.047f,.12f,0xe7d7ae);
            return finish();
        }
        if(item==PropertyBag) {
            box(0,0,.02f,.44f,.31f,.29f,0x5f4939);
            box(0,0,.29f,.46f,.33f,.065f,0x987554);
            for(float x:{-.14f,.14f}) box(x,0,.028f,.046f,.35f,.34f,0x403b32);
            box(0,-.165f,.16f,.13f,.03f,.085f,0xd9cdac);
            return finish();
        }
        if(item==Shroud) {
            const float widths[]={.07f,.16f,.16f,.25f,.27f,.25f,.23f,.21f,.18f,.15f,.12f,.07f};
            auto fold=[&](int i,int j) {
                const float angle=j*3.141593f/8.f;
                return Point{widths[i]*std::cos(angle),-.88f+.16f*i,.015f+widths[i]*std::sin(angle)};
            };
            for(int i=0;i<11;++i) for(int j=0;j<8;++j) {
                const float angle=(j+.5f)*3.141593f/8.f;
                quad(fold(i,j),fold(i+1,j),fold(i+1,j+1),fold(i,j+1),
                    {std::cos(angle),0,std::sin(angle)},i==3 || i==8?0x867b68:0xc1b9a4);
            }
            return finish();
        }
        if(item>=Outlet) {
            // Public refill point. The blue tiled backboard distinguishes it
            // from the turquoise hand pump and its larger indoor reservoir.
            const unsigned paint=item==Outlet?0x456074:0x337eb8;
            const unsigned gauge=item==Outlet?0xb9603e:0x99e4e5;
            box(0,0,0,1.25f,.84f,.10f,0x847d72);
            box(0,.19f,.10f,1.04f,.36f,1.20f,paint);
            box(0,.19f,1.30f,1.12f,.44f,.075f,0x334950);
            box(0,-.012f,.56f,.97f,.055f,.57f,0xbad1d4);
            for(float x:{-.31f,-.10f,.10f,.31f}) box(x,-.041f,.56f,.012f,.004f,.57f,0x779da5);
            box(0,-.043f,.82f,.96f,.006f,.012f,0x779da5);
            box(0,-.13f,.36f,1.02f,.52f,.17f,0x536970);
            box(0,-.15f,.53f,.96f,.43f,.026f,0x243847);
            for(int i=-5;i<=5;++i) box(.08f*i,-.15f,.556f,.024f,.39f,.016f,0x90a8af);
            for(float x:{-.26f,.26f}) {
                box(x,-.13f,.985f,.072f,.23f,.075f,0x99b1b0);
                round(x,-.23f,.89f,.045f,.14f,0x7a979a);
                box(x,-.10f,1.06f,.15f,.046f,.05f,paint);
            }
            box(0,-.004f,1.16f,.60f,.035f,.07f,gauge);
            box(-.41f,-.01f,.15f,.055f,.035f,.18f,0x8ba4ad);
            return finish();
        }
        if(item>=Pantry) {
            const int style=item-Pantry;
            const unsigned wood[]={0xb68e63,0x6a8984,0x63665e,0x906649};
            const float h=pantryHeight(style);
            for(float side:{-1.f,1.f}) {
                box(.755f*side,0,0,.07f,.70f,h,wood[style]);
                box(0,0,side<0?.05f:h-.055f,1.62f,.73f,.055f,wood[style]);
            }
            if(style==0 || style==2) {
                box(0,.305f,.10f,1.50f,.05f,h-.16f,0x654e40);
                box(0,0,h*.54f,1.46f,.69f,.034f,wood[style]);
                for(int i=0;i<4;++i) {
                    round(-.51f+i*.23f,.05f,.11f,.095f,.175f,i%2?0x997755:0x85918a);
                    round(-.51f+i*.23f,.05f,.285f,.084f,.02f,0x51423a);
                }
            } else for(float x:{-.36f,.36f}) {
                box(x,-.01f,.115f,.69f,.64f,h-.185f,wood[style]);
                box(x,-.34f,h*.60f,.20f,.04f,.04f,0x443937);
            }
            return finish();
        }
        if(item>=Cistern) {
            const bool storage=item==Cistern;
            const int status=storage?0:item-Tap;
            const float r=storage?.49f:.135f;
            const float top=storage?1.60f:1.12f;
            box(0,0,0,2*r+.21f,2*r+.21f,.09f,0x5e6966);
            round(0,0,.09f,r,top-.09f,0x208487);
            for(float z:{.13f,top*.64f,top-.06f}) round(0,0,z,r+.025f,.05f,0xa1ada2);
            round(0,0,top,r*.82f,.035f,0x244343);
            round(0,0,top+.035f,r*.48f,.034f,0x7e9797);
            box(0,-r-.083f,.75f,.074f,.24f,.068f,0xcead70);
            round(0,-r-.18f,.65f,.042f,.104f,0x797a6d);
            box(0,-r-.06f,.85f,.18f,.035f,.042f,status>=2?0x4fc0c1:0xd66530);
            box(0,-r-.17f,.085f,.44f,.34f,.06f,0x394948);
            for(int n=-3;n<=3;++n) box(.05f*n,-r-.17f,.145f,.022f,.30f,.011f,0x758583);
            if(storage) {
                box(-.27f,-.43f,.32f,.068f,.075f,1.f,0x384959);
                box(-.27f,-.48f,.35f,.036f,.03f,.69f,0x9cdbda);
            } else {
                box(.01f,-r,.93f,.10f,.042f,.09f,status>=3?0x8bc875:0xd88840);
                if(status>=4) round(0,-r-.18f,.16f,.019f,.49f,0x95d5ea);
            }
            return finish();
        }
        if(item>=Scatter) {
            const int pattern=item-Scatter;
            if(pattern<2) {
                page(-.1f,.04f,.016f,pattern?.78f:-.41f,0xb9a780);
                page(.10f,-.09f,.024f,pattern?-.24f:.55f,0xe1d7b8);
                if(pattern) page(.21f,.12f,.032f,.24f,0x938971);
            } else {
                // Splinters, crumbled plaster and rust flakes, lying flush with the floor.
                for(int i=0;i<13;++i) {
                    const float a=i*2.4f+pattern,r=.024f*i;
                    const float x=std::cos(a)*r,y=std::sin(a)*r;
                    const float k=.024f+.014f*(i%4);
                    const float z=.014f+.001f*i;
                    quad({x-k,y-k,z},{x+k,y-.01f,z},{x+k*.5f,y+k,z},{x-k*.7f,y+.015f,z},{0,0,1},
                        pattern==2?(i%2?0x986546:0x493b30):(i%2?0xaba18a:0x514d43));
                }
            }
            return finish();
        }
        const int style=item<Bed?0:(item-Bed)/StyleSize;
        item-=style*StyleSize;
        using namespace ItemArt;
        const unsigned steel=0x80979e,dark=0x27363b,cream=0xf3e4bf,red=0xc64336,gold=0xe0ac50;
        // Low plinths and woven mats ground the silhouettes on large flat floors.
        if(item==Sofa || item==Bed || item==Seats) {
            const bool home=item==Sofa;
            box(0,0,.008f,2.06f,.99f,.009f,home?0x7a4939:0x515f62);
            box(0,0,.017f,1.98f,.91f,.008f,home?0xb9996f:0x768789);
            box(0,0,.025f,1.89f,.83f,.006f,home?0x905846:0x66797a);
        }
        switch(item) {
        case CleanCloth: {
            // Three folded sheets. The turn of the hem remains visible on the shelf.
            for(int i=0;i<3;++i) {
                const float z=.034f*i,x=i==1?-.012f:.006f;
                box(x,.004f*i,z,.35f,.264f,.031f,i==1?0xd9d9cd:0xf0ebdb);
                box(x,-.132f+.004f*i,z+.014f,.327f,.004f,.005f,0xbdb7a5);
            }
            box(.079f,.005f,.100f,.036f,.28f,.004f,0x70948c);
            box(.079f,-.136f,0,.036f,.005f,.103f,0x64887f);
            box(.079f,.032f,.105f,.068f,.049f,.004f,0xece0bd);
            box(.079f,.032f,.110f,.044f,.009f,.001f,0x4a706e);
            break;
        }
        case Jacket: case Workwear: {
            // Folded sleeves, contrasting placket, turned lapels and pocket flaps.
            const bool coat=item==Jacket;
            const unsigned cloth=coat?0xb95d32:0x316170,edge=coat?0x713326:0x193943;
            const unsigned trim=coat?0xe19a5b:0xe0bb61;
            box(0,0,0,.31f,.278f,.052f,edge);
            box(0,-.004f,.052f,.324f,.266f,.026f,cloth);
            box(0,.098f,.079f,.139f,.079f,.031f,dark);
            box(0,.128f,.108f,.114f,.018f,.023f,trim);
            box(0,-.04f,.079f,.019f,.198f,.006f,edge);
            for(float x:{-.134f,.134f}) {
                box(x,.026f,.068f,.083f,.189f,.035f,cloth);
                box(x,-.068f,.078f,.084f,.047f,.023f,edge);
                box(x,-.05f,.102f,.079f,.012f,.002f,trim);
                const float pocket=x*.48f;
                box(pocket,-.048f,.079f,.057f,.084f,.006f,edge);
                box(pocket,-.065f,.085f,.05f,.045f,.004f,cloth);
                box(pocket,-.018f,.087f,.058f,.019f,.005f,coat?0xcc7648:trim);
            }
            for(int i=0;i<4;++i) box(0,.009f-.042f*i,.085f,.01f,.012f,.004f,cream);
            quad({-.094f,.098f,.11f},{-.027f,.014f,.089f},{0,.042f,.092f},{-.047f,.132f,.133f},
                {0,-.35f,.94f},trim);
            quad({.047f,.132f,.133f},{0,.042f,.092f},{.027f,.014f,.089f},{.094f,.098f,.11f},
                {0,-.35f,.94f},trim);
            if(!coat) {
                box(-.061f,.012f,.083f,.055f,.013f,.004f,cream);
                box(.061f,.012f,.083f,.055f,.013f,.004f,cream);
            }
            break;
        }
        case Boots:
            for(float x:{-.082f,.082f}) {
                box(x,0,0,.14f,.28f,.04f,dark);
                box(x,0,.04f,.135f,.26f,.085f,0x745439);
                round(x,.058f,.11f,.078f,.135f,0x745439);
                round(x,.058f,.245f,.056f,.005f,dark);
            }
            break;
        case Thread: case Bandage: case ClothWrap:
            round(0,0,0,.113f,.018f,item==Thread?gold:cream);
            round(0,0,.018f,.095f,.13f,item==Thread?0x3f7687:item==Bandage?0xfffaf1:0xb8ae8c);
            round(0,0,.148f,.113f,.018f,item==Thread?gold:cream);
            round(0,0,.166f,.037f,.004f,dark);
            if(item==Bandage) {
                box(0,-.097f,.072f,.095f,.011f,.027f,red);
                box(0,-.098f,.041f,.026f,.012f,.086f,red);
            }
            break;
        case Battery: case SpentBattery:
            for(float x:{-.061f,.061f}) {
                round(x,0,0,.055f,.164f,item==Battery?0x386758:dark);
                round(x,0,.164f,.055f,.045f,item==Battery?gold:steel);
                round(x,0,.208f,.028f,.013f,steel);
            }
            break;
        case Flashlight:
            round(0,0,0,.078f,.21f,dark);
            box(0,-.079f,.115f,.036f,.018f,.049f,red);
            round(0,0,.21f,.112f,.081f,steel);
            round(0,0,.291f,.092f,.013f,0xffeda4);
            break;
        case Grain: case Flour:
            box(0,0,0,.245f,.185f,.268f,item==Grain?0xbd8952:cream);
            box(0,0,.268f,.27f,.07f,.03f,0x845530);
            box(0,-.097f,.08f,.16f,.014f,.12f,item==Grain?gold:0x678681);
            for(int i=-1;i<2;++i) box(.032f*i,-.105f,.1f,.012f,.005f,.075f,cream);
            break;
        case Bread: case Dough: case Potato:
            for(int i=-1;i<=1;++i) {
                const float x=.106f*i,y=item==Potato?.049f*i:0.f;
                round(x,y,0,.101f,.095f,item==Dough?cream:item==Potato?0xad874d:0xbc692c);
                round(x,y,.095f,.075f,.024f,item==Dough?cream:item==Potato?0x8b6336:gold);
                if(item==Bread) box(x,0,.119f,.025f,.111f,.009f,cream);
            }
            break;
        case Carrot:
            for(int i=-1;i<=1;++i) {
                const float x=.092f*i;
                box(x,0,0,.068f,.23f,.107f,0xe37921);
                box(x,-.142f,.013f,.039f,.064f,.043f,0xdb611e);
                box(x,.156f,.015f,.037f,.1f,.06f,0x50854a);
            }
            break;
        case Soup: case Pot:
            round(0,0,0,.151f,.137f,item==Soup?cream:steel);
            round(0,0,.137f,.136f,.005f,item==Soup?0xcf8335:dark);
            if(item==Pot) box(0,0,.071f,.421f,.054f,.036f,dark);
            else for(float x:{-.067f,.012f,.072f}) box(x,x*.6f,.141f,.044f,.044f,.017f,cream);
            break;
        case Wire:
            for(int i=0;i<10;++i) round(.094f*std::cos(.628f*i),.094f*std::sin(.628f*i),0,.035f,.108f,0xa44931);
            box(.145f,0,.01f,.136f,.024f,.024f,gold);
            break;
        case Needle:
            box(0,0,0,.235f,.19f,.098f,0x733332);
            for(int i=-1;i<=1;++i) box(i*.044f,0,.098f,.011f,.23f,.012f,steel);
            break;
        case Glass:
            for(int i=0;i<3;++i) box(i*.019f,0,i*.038f,.281f,.221f,.036f,i==2?0x98d6dc:0x4e949f);
            break;
        case EmptyBottle:
            round(0,0,0,.089f,.22f,0x89aeb2);
            round(0,0,.22f,.049f,.066f,0xbddfe0);
            round(0,0,.286f,.032f,.003f,dark);
            break;
        case LockerBank:
            for(int i=-1;i<=1;++i) {
                const float x=i*.61f;
                box(x,0,0,.60f,.62f,1.74f,0x4b585a);
                box(x,-.323f,.08f,.55f,.04f,1.59f,i==0?0x627e80:0x798e89);
                for(int j=0;j<4;++j) box(x,-.35f,1.37f+j*.05f,.32f,.02f,.024f,dark);
                box(x+.18f,-.36f,.78f,.055f,.06f,.19f,steel);
                box(x,-.35f,1.18f,.19f,.02f,.08f,cream);
            }
            break;
        case ReadingTable:
            for(float x:{-.83f,.83f}) for(float y:{-.22f,.32f}) box(x,y,0,.07f,.07f,.76f,dark);
            box(0,.09f,.75f,1.93f,.66f,.065f,0x926640);
            for(float x:{-.49f,.49f}) {
                for(float u:{-.18f,.18f}) for(float v:{-.15f,.15f})
                    box(x+u,v-.30f,0,.04f,.04f,.43f,dark);
                box(x,-.30f,.43f,.47f,.37f,.065f,0x607c72);
                box(x,-.47f,.49f,.47f,.05f,.41f,0x46635b);
                box(x,0,.82f,.43f,.29f,.042f,cream);
                box(x,0,.863f,.013f,.29f,.006f,0x907c60);
                round(x+.26f,.28f,.82f,.062f,.15f,steel);
                for(int j=-1;j<=1;++j) round(x+.26f+j*.03f,.28f,.97f,.01f,.09f,j?gold:red);
            }
            break;
        case WardCart:
            for(float x:{-.27f,.27f}) for(float y:{-.21f,.21f}) {
                round(x,y,0,.05f,.09f,dark);round(x,y,.09f,.024f,.91f,steel);
            }
            for(float h:{.14f,.48f,.83f}) box(0,0,h,.68f,.54f,.05f,0x9bb9b7);
            for(float h:{.19f,.53f})
                for(int i=0;i<3;++i) box(0,0,h+i*.068f,.5f,.39f,.065f,i%2?0x78a6a4:0xe9eee5);
            for(int i=-1;i<=1;++i) {
                round(.16f*i,.08f,.88f,.068f,.20f,i?cream:0x986745);
                round(.16f*i,.08f,1.08f,.045f,.04f,0x477f86);
            }
            break;
        case SideTable:
            box(0,0,.03f,.61f,.53f,.58f,0x764d33);
            for(int i=0;i<2;++i) {
                box(0,-.28f,.08f+.25f*i,.55f,.04f,.22f,0xad8258);
                box(0,-.31f,.18f+.25f*i,.13f,.05f,.038f,gold);
            }
            box(0,0,.61f,.72f,.63f,.055f,0xc49766);
            round(.13f,.05f,.67f,.105f,.04f,steel);
            round(.13f,.05f,.71f,.022f,.26f,dark);
            round(.13f,.05f,.97f,.16f,.19f,style==3?0x645e53:0xffc36a);
            box(-.16f,-.06f,.67f,.18f,.26f,.04f,0x496464);
            break;
        case Cartons:
            for(int i=0;i<3;++i) {
                float x=i==1?.055f:-.035f;
                box(x,0,.32f*i,.57f,.54f,.31f,i==1?0x92704d:0xbc9363);
                box(x,0,.32f*i,.09f,.55f,.317f,0xe2c496);
                box(x-.15f,-.28f,.32f*i+.12f,.13f,.02f,.095f,cream);
            }
            break;
        case FileDrawers:
            box(0,0,0,.65f,.59f,1.1f,0x465256);
            for(int i=0;i<4;++i) {
                box(0,-.295f,.05f+i*.26f,.60f,.04f,.236f,0x748788);
                box(0,-.33f,.16f+i*.26f,.24f,.04f,.09f,cream);
                box(0,-.36f,.115f+i*.26f,.16f,.04f,.03f,dark);
            }
            for(int j=0;j<3;++j) box(.03f*j,0,1.10f+.045f*j,.44f,.31f,.042f,j==1?0x794935:cream);
            break;
        case Trolley:
            for(float x:{-.26f,.26f}) for(float y:{-.23f,.23f}) round(x,y,0,.056f,.115f,dark);
            box(0,0,.11f,.66f,.54f,.73f,0x923f2b);
            for(int i=0;i<5;++i) {
                box(0,-.275f,.16f+i*.13f,.6f,.03f,.12f,0xba5734);
                box(0,-.30f,.23f+i*.13f,.42f,.04f,.032f,steel);
            }
            box(0,0,.84f,.71f,.6f,.06f,dark);
            for(int i=-1;i<=1;++i) round(.16f*i,.1f,.9f,.063f,.10f+i*.03f,steel);
            break;
        case HomeBed: {
            const unsigned linen[]={0xd4b47d,0x577675,0x385064,0x927d78,0x864734};
            const unsigned oak=0x855c40;
            for(float x:{-.90f,.90f}) for(float y:{-.39f,.39f}) box(x,y,0,.09f,.09f,.29f,oak);
            box(0,0,.23f,2.f,.96f,.15f,oak);
            box(-.97f,0,.16f,.08f,.98f,.77f,0x654331);
            box(.965f,0,.23f,.065f,.97f,.27f,oak);
            box(0,0,.38f,1.87f,.90f,.16f,0xece5cf);
            box(-.70f,.025f,.54f,.39f,.69f,.11f,cream);
            const float fold=style==3?.27f:.04f;
            box(.22f+fold*.5f,0,.54f,1.41f-fold,.945f,.085f,linen[style]);
            box(-.41f+fold,0,.62f,.17f,.95f,.043f,0xe1cfab);
            for(float y:{-.465f,.465f}) {
                box(.22f+fold*.5f,y,.34f,1.41f-fold,.026f,.25f,linen[style]);
                box(.68f,y,.34f,.045f,.029f,.29f,cream);
                box(.68f,y*.5f,.626f,.045f,.465f,.008f,cream);
            }
            break;
        }
        case Wardrobe: {
            const unsigned wood=style%2?0x825940:0x76574a;
            box(0,0,.05f,1.59f,.58f,1.62f,0x533b30);
            box(0,0,1.67f,1.65f,.63f,.066f,wood);
            for(int side:{-1,1}) {
                box(.396f*side,-.31f,.34f,.77f,.05f,1.30f,wood);
                box(.396f*side,-.34f,.49f,.64f,.012f,1.01f,0x916947);
                box(.075f*side,-.37f,.88f,.035f,.06f,.16f,gold);
                box(.71f*side,0,0,.09f,.48f,.10f,wood);
            }
            box(0,-.31f,.085f,1.56f,.05f,.23f,wood);
            box(0,-.36f,.17f,.22f,.055f,.035f,gold);
            box(.29f,0,1.736f,.62f,.42f,.21f,0x617473);
            box(.29f,0,1.946f,.65f,.44f,.035f,0xa6a18b);
            break;
        }
        case WashBasin: {
            // Cabinet, enamel rim, recessed basin, faucet and folded towel.
            box(0,0,.06f,.70f,.53f,.69f,0x6b807d);
            for(float x:{-.17f,.17f}) {
                box(x,-.272f,.12f,.325f,.04f,.57f,0x91a89d);
                box(x*.30f,-.30f,.54f,.027f,.04f,.085f,steel);
            }
            box(0,0,.75f,.78f,.61f,.07f,0xe2e4d6);
            box(0,-.035f,.821f,.57f,.34f,.007f,0x7a9ea1);
            for(float x:{-.34f,.34f}) box(x,-.035f,.82f,.102f,.34f,.064f,0xe4e7df);
            for(float y:{-.253f,.183f}) box(0,y,.82f,.78f,.10f,.064f,0xe4e7df);
            round(0,.18f,.88f,.025f,.25f,steel);
            box(0,.105f,1.11f,.045f,.19f,.042f,steel);
            round(0,-.03f,.828f,.038f,.005f,dark);
            box(.256f,.184f,.885f,.14f,.087f,.041f,cream);
            box(-.20f,-.31f,.62f,.20f,.03f,.265f,0x3c757f);
            box(-.20f,-.328f,.646f,.20f,.007f,.016f,cream);
            break;
        }
        case Kitchen: {
            box(0,0,0,1.82f,.66f,.80f,0x695345);
            box(0,0,.80f,1.92f,.74f,.07f,0xd0bca2);
            box(0,.33f,.87f,1.92f,.06f,.23f,0x8e948c);
            for(int door=-1;door<=1;door++) {
                box(.60f*door,-.34f,.08f,.575f,.036f,.68f,0x6b7a72);
                box(.60f*door,-.378f,.65f,.21f,.05f,.027f,steel);
            }
            box(-.4f,0,.87f,.76f,.46f,.025f,steel);
            box(-.4f,0,.896f,.69f,.39f,.005f,0x50606a);
            round(-.4f,.26f,.87f,.025f,.32f,steel);
            box(-.4f,.175f,1.17f,.05f,.19f,.045f,steel);
            box(.45f,0,.87f,.67f,.50f,.039f,dark);
            round(.43f,0,.909f,.20f,.21f,0x86888a);
            round(.43f,0,1.119f,.216f,.025f,steel);
            round(.43f,0,1.144f,.065f,.04f,dark);
            for(float x:{.20f,.66f}) box(x,0,1.03f,.12f,.07f,.045f,steel);
            break;
        }
        case ShoeRack: {
            for(float x:{-.31f,.31f}) box(x,0,0,.05f,.36f,.54f,0x755543);
            for(float z:{.03f,.26f,.50f}) box(0,0,z,.67f,.38f,.044f,0x976d4c);
            for(int row=0;row<2;row++) for(float x:{-.18f,-.06f,.09f,.21f}) {
                const float z=row?.304f:.074f;
                box(x,0,z,.10f,.26f,.029f,0x443628);
                box(x,-.028f,z+.029f,.10f,.20f,.063f,(x>0)==(row==0)?0x8e5338:0x445769);
            }
            break;
        }
        case Bed: {
            // Reading light, call panel and adjustable pole at the headboard.
            round(-.91f,.39f,.7f,.022f,1.05f,steel);
            box(-.8f,.39f,1.73f,.32f,.04f,.04f,steel);
            box(-.69f,.39f,1.40f,.15f,.075f,.30f,0xb2cfc9);
            box(-.69f,.345f,1.48f,.13f,.02f,.07f,cream);
            box(-.94f,-.13f,.98f,.13f,.35f,.21f,0x637778);
            box(-.865f,-.13f,1.02f,.03f,.26f,.13f,0x33494b);
            for(float x:{-.83f,.83f}) for(float y:{-.37f,.37f}) {
                round(x,y,0,.065f,.11f,dark);box(x,y,.11f,.055f,.055f,.43f,steel);
            }
            box(0,0,.41f,2.f,.93f,.10f,steel);
            box(0,0,.51f,1.94f,.9f,.19f,0xe7e6dc);
            const unsigned cloth[]={0x599c9e,0x627675,0x84918b,0x766856,0x658191};
            const float fold=style==3?.58f:style==1?.26f:0.f;
            box(.28f+fold*.5f,0,.69f,1.34f-fold,.92f,.07f,cloth[style]);
            box(-.33f+fold,0,.75f,.15f,.92f,.04f,style==3?0xaca28d:0x93c3be);
            if(style==2) page(.33f,-.14f,.77f,-.42f,cream);
            if(style!=3) box(-.69f,style==4?.11f:0.f,.7f,.38f,.63f,.12f,0xf1eee2);
            for(float x:{-.99f,.99f}) box(x,0,.46f,.05f,.96f,x<0?.54f:.37f,0xa4c6c6);
            break;
        }
        case Seats: case Sofa: {
            const bool soft=item==Sofa;
            for(float x:{-.81f,.81f}) for(float y:{-.24f,.24f}) box(x,y,0,.08f,.08f,.41f,dark);
            box(0,0,.32f,1.96f,.58f,.09f,soft?0x705143:steel);
            for(int i=-1;i<=1;++i) {
                unsigned hue=soft?0xa7825d:i?0x3d727c:0x53878d;
                box(.65f*i,-.055f,.41f,.62f,.59f,.12f,hue);
                box(.65f*i,.276f,.44f,.62f,.145f,.54f,hue);
            }
            for(float x:{-.98f,.98f}) box(x,0,.38f,.078f,.69f,.32f,soft?0x795944:steel);
            if(soft) box(-.66f,.09f,.53f,.4f,.19f,.36f,0x596962);
            break;
        }
        case Shelves: case Books: case ToolRack: {
            for(float x:{-.94f,.94f}) for(float y:{-.29f,.29f})
                box(x,y,0,.065f,.065f,1.54f,item==Books?0x724e35:dark);
            for(int i=0;i<4;++i) {
                float h=.12f+.45f*i;
                box(0,0,h,1.93f,.63f,.06f,item==Books?0x976d4c:steel);
                if(i==3) break;
                const unsigned shades[]={0x996548,0xd0ad75,0x516f73,0x97604a,0xa69c77};
                if(item==Books) {
                    for(int j=0;j<16;++j) if(j!=i*4+2 && (style!=3 || (j+2*i)%7<3))
                        box(-.81f+j*.107f,0,h+.06f,.098f,.38f,.24f+.04f*((i+j)%4),shades[(j+i*2)%5]);
                } else if(item==ToolRack) {
                    for(int j=-2;j<=2;++j) {
                        box(j*.35f,0,h+.06f,.32f,.48f,.235f,i==1?0xb76134:0x435462);
                        box(j*.35f,-.245f,h+.18f,.14f,.02f,.05f,cream);
                    }
                } else for(int j=-3;j<=3;++j) {
                    if(style==3 && (i+j)%3!=0) continue;
                    box(j*.247f,0,h+.06f,.22f,.46f,.265f,shades[(i+j/3+5)%5]);
                    box(j*.247f,0,h+.21f,.225f,.47f,.048f,cream);
                }
            }
            break;
        }
        case Register: case Terminal: case ToolDesk: {
            box(0,0,.04f,1.85f,.79f,.1f,dark);
            box(0,item==Terminal?.18f:0,.14f,1.8f,item==Terminal?.39f:.75f,.68f,item==ToolDesk?0x69747b:0x886646);
            box(0,0,.82f,1.94f,.88f,.08f,item==ToolDesk?0x414951:0xcfbda1);
            for(float x:{-.43f,.43f}) {
                if(item==Terminal && x<0) continue;
                box(x,-.38f,.19f,.818f,.035f,.56f,item==ToolDesk?0x954f32:0x745039);
                box(x,-.41f,.61f,.2f,.04f,.04f,steel);
            }
            if(item==ToolDesk) {
                box(0,.365f,.9f,1.83f,.05f,.72f,0x485055);
                for(int i=-3;i<=3;++i) {
                    box(i*.22f,.31f,1.23f,.045f,.06f,.29f,steel);
                    box(i*.22f,.31f,1.06f,.067f,.08f,.18f,i%2?gold:red);
                }
                box(-.66f,-.1f,.90f,.31f,.36f,.17f,steel);
            } else {
                if(item==Terminal) {
                    for(float x:{-.52f,-.16f}) for(float y:{-.42f,-.12f}) box(x,y,.02f,.04f,.04f,.43f,dark);
                    box(-.34f,-.30f,.43f,.48f,.39f,.07f,0x354449);
                    box(-.34f,-.47f,.5f,.48f,.055f,.46f,0x405157);
                    round(.17f,.21f,.9f,.07f,.17f,cream);
                }
                box(-.34f,.10f,.9f,.14f,.13f,.36f,dark);
                box(-.34f,.10f,1.12f,.69f,.09f,.44f,dark);
                box(-.34f,.045f,1.16f,.6f,.02f,.35f,0x486369);
                box(-.34f,-.19f,.90f,.53f,.2f,.04f,dark);
                if(item==Register) {
                    box(.54f,.02f,.90f,.47f,.43f,.22f,steel);
                    box(.54f,-.21f,1.01f,.33f,.05f,.055f,dark);
                } else for(int i=0;i<4;++i) box(.54f,.03f,.9f+.04f*i,.43f,.31f,.038f,i%2?cream:0x5f777b);
            }
            break;
        }
        case Planter:
            round(0,0,0,.23f,.07f,0x162935);
            round(0,0,.07f,.255f,.30f,0xd4e1e0);
            round(0,0,.37f,.27f,.075f,0x284653);
            round(0,0,.445f,.265f,.022f,0x54d6c8);
            round(0,0,.467f,.235f,.014f,0x263d38);
            for(int i=0;i<7;++i) {
                const float x=.19f*std::cos(.898f*i),y=.19f*std::sin(.898f*i);
                round(x,y,.47f,.025f,.41f,0x42583b);
                round(x,y,.69f,.115f,.16f+.09f*(i%3),i%2?0x577c4e:0x729360);
            }
            round(0,0,.48f,.13f,.73f,0x496d46);
            break;
        case Freight:
            for(float x:{-.73f,0.f,.73f}) box(x,0,0,.15f,.9f,.12f,0x694b36);
            for(int i=-2;i<=2;++i) box(0,.18f*i,.12f,1.85f,.155f,.055f,0xb59063);
            for(int i=-1;i<=1;++i) for(int j=0;j<(i==1?1:2);++j) {
                box(.59f*i,0,.18f+j*.43f,.56f,.8f,.424f,i?0xa57a4f:0xb69168);
                box(.59f*i,0,.18f+j*.43f,.075f,.81f,.43f,0xd2b891);
                box(.59f*i-.13f,-.408f,.38f+j*.43f,.13f,.018f,.09f,cream);
            }
            break;
        case Clinic: case Counter: case Workbench: case Desk: {
            const unsigned trim=item==Clinic?0x368786:item==Workbench?0xae5727:item==Desk?0x744f38:0x415163;
            const unsigned surface=item==Clinic?0xd9e8e4:item==Workbench?0x69747b:0xb38859;
            for(float x:{-.52f,.52f}) for(float y:{-.28f,.28f}) box(x,y,0,.075f,.075f,.78f,dark);
            box(0,0,.75f,1.25f,.78f,CounterHeight-.75f,surface);
            box(0,0,.69f,1.17f,.70f,.06f,trim);
            if(item==Clinic || item==Workbench) {
                box(0,0,.1f,1.12f,.65f,.59f,trim);
                for(int i=0;i<3;i++) {
                    box(0,-.335f,.13f+i*.185f,1.02f,.035f,.16f,item==Clinic?0xb7ccc8:dark);
                    box(0,-.366f,.22f+i*.185f,.34f,.045f,.03f,steel);
                }
                if(item==Clinic) {
                    box(.59f,0,.39f,.025f,.29f,.075f,cream);
                    box(.59f,0,.39f-.105f,.025f,.075f,.285f,cream);
                } else {
                    box(-.51f,0,.84f,.17f,.42f,.13f,dark);
                    box(-.51f,0,.97f,.2f,.36f,.04f,steel);
                }
            } else if(item==Counter) {
                for(float z:{.11f,.42f}) {
                    box(0,0,z,1.14f,.67f,.05f,trim);
                    for(int i=-2;i<=2;++i) box(i*.20f,0,z+.05f,.17f,.42f,.18f,i%2?cream:0xa36b44);
                }
            } else {
                box(-.38f,0,.15f,.34f,.62f,.54f,trim);
                box(-.38f,-.32f,.54f,.18f,.04f,.04f,gold);
            }
            break;
        }
        case Ammo:
            box(0,0,0,.56f,.35f,.23f,0x273948);
            box(0,0,.23f,.60f,.39f,.06f,0x465668);
            for(int stripe=-1;stripe<=1;++stripe)
                box(stripe*.13f,0,.29f,.065f,.24f,.015f,0xffbd57);
            break;
        case Pistol:
            box(0,0,-.04f,.072f,.088f,.17f,0x182633);
            box(0,0,.14f,.105f,.126f,.28f,0x202f40);
            box(0,.027f,.196f,.114f,.095f,.294f,0xbacbd2);
            box(0,0,.326f,.116f,.143f,.07f,0x263646);
            box(0,0,.366f,.069f,.076f,.018f,0x55f4df);
            for(float side:{-1.f,1.f}) {
                box(side*.058f,.02f,.18f,.008f,.037f,.19f,0x364e63);
                box(side*.063f,.02f,.2f,.006f,.013f,.125f,0x6affec);
                for(int i=0;i<3;++i) box(side*.056f,-.035f,.08f+.035f*i,.008f,.035f,.014f,0x607c8e);
            }
            break;
        case Pick:
            round(0,0,-.16f,.033f,.86f,0xa47d51);
            round(0,0,.02f,.039f,.17f,0x493c32);
            box(0,0,.60f,.44f,.106f,.092f,0x627678);
            for(float side:{-1.f,1.f}) {
                box(side*.245f,0,.56f,.09f,.08f,.078f,0x748586);
                box(side*.305f,0,.52f,.055f,.06f,.068f,0x8b9d9e);
            }
            break;
        case Drill:
            box(0,0,0,.11f,.09f,.29f,0x313a3f);
            box(0,0,.20f,.21f,.165f,.33f,0xc28032);
            for(int i=0;i<4;++i) box(0,-.083f,.27f+.045f*i,.15f,.013f,.019f,0x373b3b);
            round(0,0,.53f,.079f,.12f,0x485554);
            round(0,0,.65f,.029f,.22f,0x99a199);
            break;
        case RawWater: case Water:
            round(0,0,0,.19f,.49f,item==Water?0x369bd1:0x617d70);
            round(0,0,.18f,.196f,.15f,cream);round(0,0,.49f,.12f,.08f,steel);
            round(0,0,.57f,.09f,.08f,0x205581);break;
        case MedicalSupplies: case Medkit:
            box(0,0,0,.65f,.44f,.32f,item==Medkit?red:0x467e80);
            box(0,0,.32f,.68f,.47f,.07f,cream);
            box(0,0,.39f,.30f,.09f,.015f,red);box(0,0,.39f,.09f,.31f,.016f,red);
            box(0,-.23f,.15f,.16f,.04f,.18f,steel);break;
        case Electronics: case Chip: case Upgrade:
            box(0,0,0,.65f,.49f,.08f,item==Upgrade?0x684c92:0x247355);
            box(-.09f,0,.08f,.26f,.26f,.07f,dark);
            for(int i=-3;i<=3;++i) box(i*.075f,-.19f,.08f,.04f,.10f,.018f,gold);
            for(int i=-1;i<=1;++i) round(.2f,i*.13f,.08f,.05f,.14f,steel);
            break;
        case Record:
            for(int i=0;i<3;++i) {
                box(.03f*i,0,i*.095f,.5f,.38f,.09f,i==1?0x904733:0x33506a);
                box(.03f*i,-.014f,i*.095f+.015f,.51f,.36f,.06f,cream);
            }
            box(.06f,0,.28f,.28f,.10f,.02f,gold);break;
        case Herb: case Crop: case Fish: case Crate:
            box(0,0,0,.72f,.49f,.22f,0x855231);
            box(0,0,.19f,.76f,.53f,.07f,0xbb8854);
            for(int i=-1;i<=1;++i) for(int j:{-1,1})
                round(.21f*i,.11f*j,.26f,.099f,.10f+.04f*(i+1),
                    item==Herb?0x64a653:item==Fish?steel:j==1?gold:red);
            break;
        case MachinePart: case Scrap:
            round(0,0,0,.24f,.18f,dark);
            for(int i=0;i<8;++i) box(.24f*std::cos(i*.7854f),.24f*std::sin(i*.7854f),.04f,.14f,.14f,.13f,item==Scrap?0x996044:steel);
            round(0,0,.18f,.145f,.09f,steel);round(0,0,.27f,.075f,.01f,dark);break;
        case Wood: case BuildingMaterial:
            for(int i=0;i<3;++i) box(0,0,i*.095f,.81f,.38f,.09f,item==Wood?0xb97c45:steel);
            for(float x:{-.23f,.23f}) box(x,0,0,.06f,.4f,.3f,dark);
            break;
        case Stone: case Ore: case Clay:
            for(int i=-1;i<=1;++i) round(i*.18f,i==0?.09f:-.08f,0,.163f,i==0?.32f:.21f,
                item==Stone?0x959896:item==Ore?0x6c5966:0xb96742);
            break;
        case Shaft:
            box(0,0,.045f,.68f,.105f,.105f,steel);
            for(float x:{-.27f,.27f}) {
                box(x,0,0,.082f,.20f,.20f,dark);
                box(x,0,.20f,.056f,.12f,.013f,gold);
            }
            break;
        case Seed:
            box(0,0,0,.26f,.11f,.31f,0xbba36c);
            box(0,0,.31f,.26f,.076f,.037f,cream);
            box(0,-.058f,.075f,.21f,.012f,.18f,0x50734a);
            for(float x:{-.052f,0.f,.052f}) box(x,-.066f,.127f,.031f,.006f,.067f,gold);
            break;
        case EmptyCell:
            for(float x:{-.14f,.14f}) {
                round(x,0,0,.135f,.37f,0x545c5f);
                round(x,0,.13f,.14f,.12f,dark);
                box(x,-.143f,.18f,.11f,.009f,.02f,red);
                round(x,0,.37f,.07f,.03f,steel);
            }
            break;
        case Fiber: case Ration: case Cell:
            for(float x:{-.14f,.14f}) {
                round(x,0,0,.135f,.37f,item==Cell?0x387983:item==Fiber?cream:red);
                round(x,0,.13f,.14f,.12f,item==Fiber?0x916746:gold);
                round(x,0,.37f,item==Cell?.07f:.135f,.03f,steel);
            }
            break;
        case Fuel:
            box(0,0,0,.47f,.31f,.5f,red);box(0,0,.5f,.27f,.10f,.10f,dark);
            round(.15f,0,.5f,.06f,.06f,gold);break;
        default:
            box(0,0,0,.8f,.54f,.42f,0x48583f);box(0,0,.42f,.84f,.58f,.09f,dark);
            for(float x:{-.25f,.25f}) box(x,0,.01f,.08f,.60f,.52f,steel);
            box(0,-.29f,.23f,.15f,.06f,.18f,gold);
        }
        if(item>=Bed) {
            if(style==2 && item==ReadingTable) {
                round(0,.26f,.82f,.1f,.035f,dark);round(0,.26f,.85f,.02f,.36f,steel);
                round(0,.26f,1.21f,.13f,.12f,0xffc46d);
            }
            if(style==1 && (item==Seats || item==Sofa)) {
                page(-.58f,-.08f,.54f,.13f,cream);page(-.46f,-.01f,.55f,-.35f,0xbfa37e);
            }
            const float fade[]={.91f,.79f,.97f,.56f,.72f};
            const float angle=(item==Planter || item==SideTable || item==Trolley || item==Cartons ||
                item==WardCart)?(style-2)*.072f:0.f;
            const float c=std::cos(angle),s=std::sin(angle);
            mesh.bounds={};
            for(auto& v:mesh.vertices) {
                const float x=v.x,nx=v.nx;
                const float scale=angle==0.f?1.f:.89f;
                v.x=scale*(c*x-s*v.y);v.y=scale*(s*x+c*v.y);
                v.nx=c*nx-s*v.ny;v.ny=s*nx+c*v.ny;
                const float f=fade[style]*(.69f+.31f*(std::min)(v.z*2.f,1.f));
                v.r*=f;v.g*=f*(style==3?.84f:1.f);v.b*=f*(style==3?.68f:1.f);
                mesh.bounds.Add({v.x,v.y,v.z});
            }
        }
        return finish();
    }
};
inline const Model& asset(int item) {
    static const auto models=[] {
        std::array<Model,AssetCount> result;
        for(int i=0;i<AssetCount;++i) result[i]=Builder{}.build(i);
        return result;
    }();
    return models[item];
}
}
