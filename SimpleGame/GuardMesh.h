#pragma once
#include "SupplyMesh.h"
#include <array>
#include <cmath>

// Parts share a single static vertex buffer. The last row of each rigid
// transform carries a per-part paint multiplier for the inspection lights.
namespace GuardMesh {
enum Joint { LeftTrack,RightTrack,LeftRoller,RightRoller,Body,Scanner,Lenses,Emitter,Panel,Beacon,Count };
struct Pose { std::array<float,16*Count> matrix{}; };
struct Motion {
    float seconds, tread, windup, recovery, impact, collapse;
    bool right, alert, salvaged;
    float turn=0.f;
    bool patrol=false,survey=false;
    float detect=0.f,discharge=0.f;
};
inline float unit(float x) { return (std::min)(1.f,(std::max)(0.f,x)); }
inline float ease(float x) { x=unit(x);return x*x*(3.f-2.f*x); }
inline Pose animate(const Motion& m) {
    Pose pose;
    const float hit=std::sin(m.impact*3.141593f);
    const float drop=ease((m.collapse-.12f)/.62f);
    const float shake=std::sin(m.seconds*67.f)*hit*.065f;
    const float roll=6.283185f*m.tread;
    const float heave=(.012f*std::sin(roll)+.009f*std::sin(m.seconds*4.f))*(1.f-drop);
    const float heading=(m.right?.06f:-1.63f)+m.turn;
    const float lift=ease(m.windup);
    const float follow=ease(1.f-m.recovery);
    const float pulse=.5f+.5f*std::sin(m.seconds*(m.alert?21.f:3.f));
    for(int j=0;j<Count;++j) {
        float yaw=heading,pitch=0.f,py=0.f,pz=0.f;
        float x=0.f,y=0.f,z=0.f;
        float red=1.f,green=1.f,blue=1.f;
        if(j<=RightRoller) {
            x=(j%2?1.f:-1.f)*.208f*drop;
            if(j>=LeftRoller) {pitch=roll;pz=.215f;}
        } else {
            x=shake; y=.13f*hit; z=heave-.28f*drop-.065f*hit;
            yaw+=.14f*hit*sinf(m.seconds*35.f);
            py=0.f;pz=.48f;
            const float lock=std::sin(m.detect*3.141593f);
            const float recoil=std::sin(m.discharge*3.141593f);
            pitch=-.29f*hit-(m.survey?.24f:.12f)*lift+.22f*drop+.16f*recoil;
            z+=.055f*lock+(m.survey?.11f:-.078f)*recoil;
            if(m.patrol) yaw+=.15f*hit*(m.right?1.f:-1.f);
            if(j==Scanner || j==Lenses || j==Beacon) {
                yaw+=(m.alert?0.f:.28f*std::sin(m.seconds*1.73f))*(1.f-drop)+.9f*drop;
                // The scanner tears free and bounces ahead of the chassis.
                const float fall=ease((m.collapse-.08f)/.83f);
                y=.15f*hit-.99f*fall;
                z+=.28f*std::sin(fall*3.141593f)-.59f*fall;
                yaw+=lock*(m.survey?.88f:m.patrol?.47f:.27f)*cosf(m.detect*10.f);
                z+=lock*(m.survey?.21f:.09f);
                pitch+=.17f*lock*sinf(m.detect*7.f);
                pz=1.2f;
                pitch+=.31f*drop;
            }
            if(j==Emitter) {
                pz=.87f;
                const float active=lift+.45f*(1.f-follow);
                z+=(m.survey?.32f:m.patrol?.06f:.15f)*active;
                z+=.07f*lock+.046f*lift*sinf(m.seconds*(m.survey?15.f:26.f));
                yaw+=m.survey?lift*2.9f:0.f;
                pitch+=m.survey?-.36f*active:m.patrol?.10f*active:0.f;
                yaw+=m.patrol?0.f:active*3.14159f;
                red+=.45f*active;green+=.7f*active;blue+=active;
            }
            if(j==Panel) {
                const float detach=ease((m.collapse-.04f)/.87f);
                x-=.57f*detach;
                z+=.46f*std::sin(detach*3.141593f)-.275f*detach;
                pz=.768f; pitch=3.141593f*detach;
            }
            if(j==Lenses || j==Beacon) {
                red=m.alert?2.6f+pulse:1.3f+pulse;
                green=m.alert?.13f:.84f+.53f*pulse;
                blue=.1f;
                if(m.collapse>0.f) red=green=blue=.08f;
            }
            if(m.salvaged && (j==Panel || j==Emitter || j==Beacon || j==Lenses || j==Scanner)) {
                // Zero-area triangles remove recovered components from depth and ID.
                continue;
            }
        }
        const float c=std::cos(yaw),s=std::sin(yaw),u=std::cos(pitch),v=std::sin(pitch);
        const float dy=y+py*(1.f-u)+pz*v;
        const float shade=1.f-.58f*drop;
        const float mat[16]={c,s,0,shade*red+1.5f*hit, -s*u,c*u,v,shade*green+.5f*hit,
            s*v,-c*v,u,shade*blue, c*x-s*dy,s*x+c*dy,z+pz*(1.f-u)-py*v,1.f};
        std::copy(mat,mat+16,pose.matrix.begin()+16*j);
    }
    return pose;
}

inline ModularBuildings::Model build(bool patrol,bool survey=false) {
    using namespace ModularBuildings;
    SupplyMesh::Builder b;
    auto& mesh=b.mesh;
    unsigned first=0;
    auto joint=[&](Joint id) {
        Part part{};
        part.first=first;
        part.count=unsigned(mesh.vertices.size())-first;
        part.role=Equipment;
        for(;first<mesh.vertices.size();++first) {
            const auto& v=mesh.vertices[first];
            part.bounds.Add({v.x,v.y,v.z});
        }
        mesh.parts.at(id)=part;
    };
    mesh.parts.resize(Count);
    const unsigned dark=0x263437,rubber=0x1d2528,steel=0x788984,brass=0xcf8737,ivory=0xd8ceb1;
    const unsigned enamel=survey?0x35558b:patrol?0xaf6635:0x567e79;
    for(int i=0;i<2;++i) {
        const int side=i?1:-1;
        const float x=.48f*side;
        b.box(x,0,.035f,.31f,1.12f,.355f,rubber);
        for(int k=-5;k<=5;++k) {
            b.box(x,k*.106f,.369f,.327f,.073f,.06f,dark);
            b.box(x,k*.106f,.012f,.327f,.08f,.048f,dark);
        }
        for(int end:{-1,1}) for(int k=0;k<4;++k)
            b.box(x,end*.566f,.07f+k*.079f,.326f,.054f,.048f,0x374648);
        // Revolve cans onto their sides so bearings sit across the treads.
        auto hub=[&](float y,float depth,float radius,unsigned color) {
            const size_t start=mesh.vertices.size();
            b.round(0,0,0,radius,depth,color);
            for(size_t k=start;k<mesh.vertices.size();++k) {
                auto& p=mesh.vertices[k];
                float px=p.x,nx=p.nx;
                p.x=x+side*(.15f+p.z);p.z=.215f-side*px;p.y+=y;
                p.nx=side*p.nz;p.nz=-side*nx;
                mesh.bounds.Add({p.x,p.y,p.z});
            }
        };
        for(int k:{-1,1}) {
            hub(k*.36f,.038f,.14f,0x475556);hub(k*.36f,.046f,.075f,steel);
        }
        joint(i?RightTrack:LeftTrack);
        hub(0,.05f,.169f,steel);hub(0,.064f,.125f,dark);hub(0,.075f,.055f,brass);
        for(int k=0;k<6;++k)
            b.box(x+side*.219f,.094f*std::cos(1.0472f*k),.197f+.094f*std::sin(1.0472f*k),.017f,.036f,.036f,ivory);
        joint(i?RightRoller:LeftRoller);
    }
    b.box(0,0,.267f,.84f,.9f,.24f,dark);
    b.box(0,0,.47f,.80f,.84f,.449f,enamel);
    b.box(0,0,.9f,.83f,.86f,.055f,steel);
    b.box(0,-.437f,.57f,.65f,.046f,.259f,dark);
    for(int i=-3;i<=3;++i)
        b.box(.082f*i,-.47f,.602f,.028f,.038f,.19f,steel);
    b.box(0,-.506f,.44f,.92f,.116f,.119f,brass);
    for(int i=-3;i<=3;++i) b.box(i*.126f,-.568f,.45f,.063f,.014f,.097f,rubber);
    for(int side:{-1,1}) {
        b.box(.317f*side,-.17f,.953f,.085f,.29f,.023f,ivory);
        b.round(.317f*side,-.27f,.976f,.024f,.016f,steel);
        b.round(.317f*side,-.06f,.976f,.024f,.016f,steel);
        b.box(.292f*side,.194f,.958f,.102f,.36f,.067f,dark);
        for(int i=0;i<4;++i)b.box(.292f*side,.06f+i*.08f,1.02f,.088f,.046f,.016f,steel);
    }
    b.round(0,-.082f,.932f,.215f,.146f,dark);
    b.round(0,-.082f,1.075f,.147f,.014f,brass);
    b.round(0,-.082f,1.085f,.094f,.012f,rubber);
    b.box(.46f,.01f,.789f,.18f,.192f,.151f,dark);
    if(survey) {
        for(float side:{-1.f,1.f}) {
            b.box(.392f*side,.18f,.54f,.16f,.39f,.39f,ivory);
            b.box(.402f*side,.18f,.716f,.17f,.405f,.048f,enamel);
        }
        b.box(0,.39f,.87f,.51f,.16f,.24f,dark);
    }
    joint(Body);
    b.box(0,-.077f,1.044f,.674f,.531f,.268f,dark);
    b.box(0,-.075f,1.3f,.704f,.563f,.063f,enamel);
    b.box(0,-.365f,1.095f,.565f,.062f,.165f,rubber);
    for(int side:{-1,1}) {
        b.box(.35f*side,-.074f,1.103f,.08f,.288f,.142f,ivory);
        b.round(.263f*side,.105f,1.36f,.034f,.015f,dark);
    }
    b.box(0,.103f,1.362f,.29f,.124f,.011f,steel);
    for(int k=-2;k<=2;++k)b.box(.053f*k,.103f,1.372f,.033f,.092f,.017f,dark);
    b.box(0,-.286f,1.362f,.534f,.046f,.011f,ivory);
    b.round(0,-.085f,1.36f,.116f,.043f,dark);
    if(survey) {
        b.round(0,.017f,1.37f,.065f,.24f,steel);
        b.round(0,.017f,1.57f,.266f,.086f,ivory);
        b.round(0,.017f,1.605f,.27f,.025f,0x46ced8);
        b.round(0,.017f,1.652f,.21f,.03f,enamel);
    } else if(patrol) {
        b.round(-.258f,.11f,1.36f,.018f,.253f,steel);
        b.round(-.258f,.11f,1.58f,.036f,.061f,brass);
    }
    joint(Scanner);
    for(int i=-1;i<=1;++i)b.box(i*.173f,-.404f,1.13f,.141f,.024f,.099f,0xfffedd);
    joint(Lenses);
    const unsigned glow=survey?0xcf80ff:patrol?0xff6149:0x64f3ff;
    if(patrol && !survey) {
        b.box(0,-.43f,.91f,.42f,.17f,.21f,dark);
        b.box(0,-.53f,.91f,.33f,.04f,.075f,glow);
        for(int i:{-1,1}) b.box(.19f*i,-.51f,.91f,.04f,.08f,.20f,steel);
    } else {
        for(int i:{-1,1}) {
            b.box(.36f*i,0,1.28f,.12f,.32f,.16f,dark);
            b.box(.36f*i,0,1.38f,.084f,.27f,.06f,glow);
            if(survey) b.box(.36f*i,0,1.5f,.047f,.085f,.21f,glow);
        }
    }
    joint(Emitter);
    b.box(-.434f,0,.549f,.091f,.71f,.407f,brass);
    b.box(-.489f,0,.617f,.026f,.55f,.247f,enamel);
    for(int i=-2;i<=2;++i)b.box(-.506f,i*.089f,.651f,.023f,.036f,.169f,dark);
    joint(Panel);
    b.round(0,-.085f,1.401f,.08f,.104f,0xffe6ae);
    joint(Beacon);
    mesh.materials.emplace_back();
    // Conservative envelope covers the active emitter and the detached panel.
    mesh.bounds.Add({-1.63f,-1.63f,0});mesh.bounds.Add({1.63f,1.63f,1.83f});
    return std::move(mesh);
}
inline const ModularBuildings::Model& asset(int variant) {
    static const ModularBuildings::Model machines[]={build(false),build(true),build(true,true)};
    return machines[variant];
}
}
