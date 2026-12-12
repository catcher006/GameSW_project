#pragma once
#include "ModularBuildingModel.h"
#include "ItemArt.h"
#include <array>

// Metre-scale, opaque meshes. Each model is built once and uploaded through
// the same vertex, material and depth path as the modular buildings.
namespace SupplyMesh {
using namespace ModularBuildings;
enum Fixture { Clinic=ItemArt::Count, Counter, Workbench, Desk, Bed, Seats, Sofa, Shelves, Books, ToolRack, Register, Terminal, ToolDesk, Planter, Freight, LockerBank, ReadingTable, WardCart, SideTable, Cartons, FileDrawers, Trolley, BaseCount };
constexpr int Styles=5, StyleSize=BaseCount-Bed, Scatter=BaseCount+(Styles-1)*StyleSize, AssetCount=Scatter+4;
inline float lamp(int id) {
    const int style=(id-Bed)/StyleSize,kind=id-style*StyleSize;
    if(style==3) return 0.f;
    return kind==SideTable?1.f:kind==Terminal?.55f:kind==ReadingTable && style==2?.8f:0.f;
}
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
            round(0,0,0,.245f,.42f,0x98654d);
            round(0,0,.37f,.28f,.09f,0xc48c65);
            round(0,0,.45f,.24f,.025f,0x4d392a);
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
