#pragma once
#include <array>
#include <cmath>
#include <vector>

// Pattern dimensions in metres in the player's rest pose. The topology is
// independent of the base mesh. Only the skeleton weights come from the rig.
namespace TailoredClothing {
struct Ring {float z, width, depth, centreY;};

template<class Vertex>
void Append(std::vector<Vertex>& vertices,std::vector<unsigned>& indices,int bodyCount,bool coat)
{
    std::array<std::vector<unsigned>,36> slices;
    for(int i=0;i<bodyCount;++i) {
        const auto& p=vertices[i].position;
        if(std::abs(p[0])>.23f || p[2]<.80f || p[2]>1.65f) continue;
        slices[int(p[2]*20)].push_back(i);
    }
    auto point=[&](float x,float y,float z,float nx,float ny,float nz,int fabric) {
        const int centre=int(z*20);
        float best=1.e9f;
        unsigned source=0;
        for(int i=centre-1;i<=centre+1;++i) for(unsigned id:slices[i]) {
            const auto& p=vertices[id].position;
            float dx=p[0]-x,dy=p[1]-y,dz=p[2]-z;
            float d=dx*dx+dy*dy+dz*dz;
            if(d<best) {best=d;source=id;}
        }
        Vertex v=vertices[source];
        v.position[0]=x;v.position[1]=y;v.position[2]=z;
        v.normal[0]=nx;v.normal[1]=ny;v.normal[2]=nz;
        v.uv[0]=-float(fabric);v.uv[1]=0;
        vertices.push_back(v);
    };
    auto tube=[&](float cx,int count,int fabric,std::initializer_list<Ring> rows) {
        unsigned previous=0;
        for(const auto& r:rows) {
            const unsigned start=unsigned(vertices.size());
            for(int i=0;i<count;++i) {
                const float angle=6.2831853f*i/count;
                const float x=std::sin(angle),y=-std::cos(angle);
                point(cx+x*r.width,r.centreY+y*r.depth,r.z,x*r.depth,y*r.width,0,fabric);
                if(previous) {
                    const unsigned j=(i+1)%count;
                    indices.insert(indices.end(),{previous+i,previous+j,start+i,start+i,previous+j,start+j});
                }
            }
            previous=start;
        }
    };
    // Quilted storm jacket, shorter utility vest, reinforced folded hems.
    if(coat) {
        tube(0,32,2,{{.915f,.17f,.126f,.027f},{.925f,.222f,.177f,.027f},
            {.964f,.217f,.174f,.027f},{1.075f,.191f,.155f,.018f},
            {1.16f,.184f,.151f,.014f},{1.26f,.195f,.149f,.018f},
            {1.36f,.213f,.158f,.021f},{1.431f,.218f,.146f,.032f},
            {1.49f,.177f,.131f,.036f},{1.514f,.096f,.102f,.036f}});
        tube(0,32,4,{{1.475f,.145f,.132f,.032f},{1.54f,.129f,.112f,.024f},
            {1.571f,.12f,.104f,.023f},{1.575f,.089f,.078f,.023f}});
    } else {
        tube(0,28,2,{{.974f,.17f,.125f,.024f},{.981f,.202f,.151f,.024f},
            {1.03f,.201f,.149f,.024f},{1.12f,.173f,.139f,.014f},
            {1.22f,.181f,.135f,.014f},{1.35f,.203f,.145f,.022f},
            {1.428f,.208f,.123f,.022f},{1.49f,.153f,.103f,.039f},
            {1.504f,.092f,.081f,.034f}});
        tube(0,28,4,{{.989f,.204f,.155f,.022f},{1.025f,.205f,.155f,.022f}});
    }
    for(float side:{-1.f,1.f}) {
        const float x=.087f*side,y=coat?-.121f:-.109f;
        tube(x,12,3,{{1.154f,0,0,y},{1.165f,.057f,.033f,y},
            {1.238f,.059f,.032f,y},{1.25f,0,0,y}});
        tube(x,12,4,{{1.221f,.057f,.034f,y},{1.25f,.061f,.036f,y},{1.26f,0,0,y}});
        tube(x,8,5,{{1.223f,0,0,y-.036f},{1.23f,.008f,.005f,y-.036f},{1.237f,0,0,y-.036f}});
    }
}
}
