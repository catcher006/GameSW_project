#include "stdafx.h"
#include "Renderer.h"
#include "PlayerAnimation.h"
#include "TailoredClothing.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

void Renderer::DeletePlayerModel()
{
    const auto& rig=m_PlayerRig;
    glDeleteVertexArrays(1,&rig.vao);
    const GLuint rigBuffers[]={rig.vertices,rig.indices,rig.palette,rig.strapBuffer};
    glDeleteBuffers(4,rigBuffers);
    if(rig.albedo) glDeleteTextures(1,&rig.albedo);
    if(rig.strapPoses) glDeleteTextures(1,&rig.strapPoses);
    if(rig.program) glDeleteProgram(rig.program);
}

bool Renderer::LoadPlayerModel()
{
    auto& rig=m_PlayerRig;
    rig.attempted=true;
    wchar_t module[MAX_PATH]={};
    GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);
    dir.resize(dir.find_last_of(L"\\/")+1);
    struct Header {char magic[4];uint32_t vertices,indices,bones,samples,textureSide;};
    struct Vertex {float position[3],normal[3],uv[2];uint8_t joints[4];float weights[4];};
    // PRG2 appends the draw ranges for the body, backpack shell and remaining straps.
    struct Wearable {uint32_t bodyIndices,shellIndices,bone;};
    static_assert(sizeof(Vertex)==52 && sizeof(Header)==24 && sizeof(Wearable)==12,"Player rig file layout");
    Header h={};
    Wearable wearable={};
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<unsigned char> colors;
    auto readRig=[&](const std::wstring& path,bool withBackpack) {
        std::ifstream input(path,std::ios::binary|std::ios::ate);
        if(!input) return false;
        const auto bytes=input.tellg();
        input.seekg(0);
        input.read(reinterpret_cast<char*>(&h),sizeof(h));
        if(!input || std::memcmp(h.magic,withBackpack?"PRG2":"PRG1",4) || !h.bones || h.bones>128 ||
            h.samples<2 || h.samples>120 || !h.vertices || h.vertices>500000 ||
            !h.indices || h.indices%3 || h.indices>1500000 || h.textureSide<4 || h.textureSide>2048)
            return false;
        const size_t matrixFloats=size_t(3)*h.samples*h.bones*16;
        const size_t colorBytes=size_t(h.textureSide)*h.textureSide*3;
        const size_t expected=sizeof(h)+h.vertices*sizeof(Vertex)+h.indices*sizeof(uint32_t)+
            matrixFloats*sizeof(float)+colorBytes+(withBackpack?sizeof(Wearable):0);
        if(bytes!=std::streamoff(expected)) return false;
        vertices.resize(h.vertices);
        indices.resize(h.indices);
        colors.resize(colorBytes);
        rig.clips.resize(matrixFloats);
        auto read=[&](auto& values) {
            input.read(reinterpret_cast<char*>(values.data()),values.size()*sizeof(values[0]));
        };
        read(vertices);read(indices);read(rig.clips);read(colors);
        wearable={h.indices,0,0};
        if(withBackpack) {
            input.read(reinterpret_cast<char*>(&wearable),sizeof(wearable));
            if(!wearable.bodyIndices || wearable.bodyIndices%3 || wearable.bodyIndices>=h.indices ||
                !wearable.shellIndices || wearable.shellIndices%3 ||
                wearable.shellIndices>=h.indices-wearable.bodyIndices || wearable.bone>=h.bones) return false;
        }
        if(!input || *std::max_element(indices.begin(),indices.end())>=h.vertices) return false;
        for(const auto& v:vertices) for(auto index:v.joints) if(index>=h.bones) return false;
        return true;
    };
    auto loadRig=[&](const std::wstring& filename,bool withBackpack) {
        return readRig(filename,withBackpack) || readRig(dir+filename,withBackpack) ||
            readRig(L"SimpleGame/"+filename,withBackpack);
    };
    if(!loadRig(L"Assets/Models/Player/player_male_e01.rig",true) &&
        !loadRig(L"Assets/Models/Player/player_male.rig",false)) return false;
    rig.program=CompileShaders("./Shaders/PlayerRig.vs","./Shaders/PlayerRig.fs");
    if(!rig.program) return false;
    glUseProgram(rig.program);
    auto uniform=[&](const char* name){return glGetUniformLocation(rig.program,name);};
    rig.viewport=uniform("viewport");rig.origin=uniform("origin");rig.yaw=uniform("yaw");
    rig.scale=uniform("pixelsPerMetre");rig.depth=uniform("rootDepth");rig.sun=uniform("sun");
    rig.bodyLimit=1+int(*(std::max_element)(indices.begin(),indices.begin()+wearable.bodyIndices));
    rig.clothes=uniform("clothes");
    rig.tint=uniform("tint");rig.shadow=uniform("shadowPass");rig.sunStrength=uniform("sunStrength");
    rig.packMatrix=uniform("packMatrix");rig.poseMode=uniform("poseMode");
    rig.strapFrame=uniform("strapFrame");rig.strapMix=uniform("strapMix");rig.strapTranslation=uniform("strapTranslation");
    glUniform1i(uniform("albedo"),0);
    glUniform1i(uniform("strapPoses"),1);
    glUniformBlockBinding(rig.program,glGetUniformBlockIndex(rig.program,"Pose"),0);
    rig.boneCount=h.bones;rig.samples=h.samples;rig.indexCount=h.indices;
    rig.bodyIndices=wearable.bodyIndices;rig.backpackShellIndices=wearable.shellIndices;
    if(rig.backpackShellIndices) {
        const unsigned end=rig.bodyIndices+rig.backpackShellIndices;
        for(int axis=0;axis<3;++axis) {
            float low=vertices[indices[rig.bodyIndices]].position[axis],high=low;
            for(unsigned i=rig.bodyIndices+1;i<end;++i) {
                const float value=vertices[indices[i]].position[axis];
                low=(std::min)(low,value);high=(std::max)(high,value);
            }
            rig.backpackGroundOrigin[axis]=axis==2?low:(low+high)*.5f;
        }
        const auto range=std::minmax_element(indices.begin()+end,indices.end());
        LoadBackpackAction(dir,*range.first,*range.second-*range.first+1);
    }
    // Build independent, skinned garment surfaces once. Reuse the original
    // vertex weights and preserve the exact PRG body/strap index ranges.
    auto unit=[](float f){return (std::min)(1.f,(std::max)(0.f,f));};
    auto clothing=[&](int piece) {
        std::vector<unsigned> garment(rig.bodyLimit,0);

        for(unsigned i=0;i+2<rig.bodyIndices;i+=3) {
            float x=0,z=0;
            for(int j=0;j<3;++j) {
                const auto& v=vertices[indices[i+j]];
                x+=std::abs(v.position[0])/3.f;z+=v.position[2]/3.f;
            }
            const bool sleeve=x>.225f && z>1.30f;
            const bool coat=sleeve?x<.675f:(z>.912f && z<1.524f);
            const bool work=sleeve?x<.663f:(z>.265f && z<1.524f);
            if(!(piece==0?coat:piece==1?work:(z>.018f && z<.247f))) continue;
            for(unsigned j=0;j<3;++j) {
                const auto index=indices[i+j];
                auto& out=garment[index];
                if(!out) {
                    Vertex v=vertices[index];
                    const float h=v.position[2],u=std::abs(v.position[0]);
                    // Tailor the outer silhouette in bind space. Preserve all
                    // joint influences and original body/backpack vertices.
                    if(piece==2) {
                        if(h<.085f) {
                            v.position[1]-=.023f*unit(-v.position[1]/.14f);
                            v.position[2]=(std::max)(.014f,h-.009f);
                        }
                    } else if(u<.225f && h>.9f) {
                        const float pleat=unit((1.25f-h)*3.f);
                        v.position[1]*=1.f+(piece==0?.16f:.06f)*pleat;
                        if(h>1.42f && u<.117f) {
                            const float collar=unit((h-1.42f)*10.f);
                            v.position[2]+=collar*(piece==0?.033f:.012f);
                            v.position[1]-=collar*.012f;
                        }
                    }
                    out=unsigned(vertices.size());
                    vertices.push_back(v);
                }
                indices.push_back(out);
            }
        }
        if(piece<2)
            TailoredClothing::Append(vertices,indices,rig.bodyLimit,piece==0);
        return unsigned(indices.size());
    };
    rig.jacketEnd=clothing(0);
    rig.workEnd=clothing(1);
    rig.bootsEnd=clothing(2);
    // Preserve the same skeleton and outfit at distance. Weld vertices
    // within 45 mm cells in bind space, discarding collapsed triangles.
    std::unordered_map<uint64_t,unsigned> cells;
    std::vector<unsigned> simplified(rig.bodyLimit);
    for(int i=0;i<rig.bodyLimit;++i) {
        const auto& v=vertices[i];
        auto bin=[](float x){return uint64_t(int(std::floor(x/.045f))&65535);};
        const auto key=bin(v.position[0])|(bin(v.position[1])<<16)|(bin(v.position[2])<<32);
        simplified[i]=cells.emplace(key,unsigned(i)).first->second;
    }
    for(unsigned i=0;i+2<rig.bodyIndices;i+=3) {
        const unsigned a=simplified[indices[i]],b=simplified[indices[i+1]],c=simplified[indices[i+2]];
        if(a!=b && b!=c && a!=c) indices.insert(indices.end(),{a,b,c});
    }
    rig.distantCount=unsigned(indices.size())-rig.bootsEnd;
    rig.pose.resize(h.bones*16);
    glGenBuffers(1,&rig.palette);
    glBindBuffer(GL_UNIFORM_BUFFER,rig.palette);
    glBufferData(GL_UNIFORM_BUFFER,128*16*sizeof(float),nullptr,GL_STREAM_DRAW);
    glGenVertexArrays(1,&rig.vao);glBindVertexArray(rig.vao);
    glGenBuffers(1,&rig.vertices);glBindBuffer(GL_ARRAY_BUFFER,rig.vertices);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
    glGenBuffers(1,&rig.indices);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,rig.indices);
    if(vertices.size()<=65536u) {
        const std::vector<uint16_t> compact(indices.begin(),indices.end());
        rig.indexType=GL_UNSIGNED_SHORT;
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,compact.size()*sizeof(uint16_t),compact.data(),GL_STATIC_DRAW);
    } else {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(uint32_t),indices.data(),GL_STATIC_DRAW);
    }
    for(GLuint i=0;i<5;i++) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,normal));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,uv));
    glVertexAttribIPointer(3,4,GL_UNSIGNED_BYTE,sizeof(Vertex),(void*)offsetof(Vertex,joints));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,weights));
    glGenTextures(1,&rig.albedo);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,rig.albedo);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,h.textureSide,h.textureSide,0,GL_RGB,GL_UNSIGNED_BYTE,colors.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    return true;
}

void Renderer::LoadBackpackAction(const std::wstring& directory,unsigned strapBase,unsigned strapCount)
{
    auto& rig=m_PlayerRig;
    const std::wstring name=L"Assets/Models/Player/player_backpack_action.bin";
    for(const auto& path:{name,directory+name,L"SimpleGame/"+name}) {
        std::ifstream input(path,std::ios::binary|std::ios::ate);
        struct Header { char magic[4]; uint32_t bones,samples; float x,y,groundContact; } h{};
        const auto size=input.tellg();
        input.seekg(0);
        input.read(reinterpret_cast<char*>(&h),sizeof(h));
        const bool hasStraps=std::memcmp(h.magic,"BPK2",4)==0;
        if(!input || (!hasStraps && std::memcmp(h.magic,"BPK1",4)) || h.bones!=rig.boneCount || h.samples<2 || h.samples>120 ||
            h.x!=BackpackMotion::GroundX || h.y!=BackpackMotion::GroundY || h.groundContact!=BackpackMotion::GroundContact) continue;
        uint32_t band[2]={};
        if(hasStraps) {
            input.read(reinterpret_cast<char*>(band),sizeof(band));
            if(!input || band[0]!=strapBase || band[1]!=strapCount || band[1]>1024) continue;
        }
        const size_t elements=size_t(h.samples)*(h.bones+1)*16;
        const size_t strapElements=size_t(h.samples)*band[1]*8;
        if(size!=std::streamoff(sizeof(h)+(hasStraps?sizeof(band):0)+(elements+strapElements)*sizeof(float))) continue;
        rig.backpackAction.resize(elements);
        input.read(reinterpret_cast<char*>(rig.backpackAction.data()),elements*sizeof(float));
        const auto finite=[](float v){return std::isfinite(v);};
        if(!input || !std::all_of(rig.backpackAction.begin(),rig.backpackAction.end(),finite)) continue;
        if(hasStraps) {
            std::vector<float> frames(strapElements);
            input.read(reinterpret_cast<char*>(frames.data()),strapElements*sizeof(float));
            if(!input || !std::all_of(frames.begin(),frames.end(),finite)) continue;
            rig.strapBase=band[0];rig.strapCount=band[1];
            glGenBuffers(1,&rig.strapBuffer);
            glBindBuffer(GL_TEXTURE_BUFFER,rig.strapBuffer);
            glBufferData(GL_TEXTURE_BUFFER,frames.size()*sizeof(float),frames.data(),GL_STATIC_DRAW);
            glGenTextures(1,&rig.strapPoses);
            glBindTexture(GL_TEXTURE_BUFFER,rig.strapPoses);
            glTexBuffer(GL_TEXTURE_BUFFER,GL_RGBA32F,rig.strapBuffer);
            glBindTexture(GL_TEXTURE_BUFFER,0);
            glBindBuffer(GL_TEXTURE_BUFFER,0);
        }
        rig.actionSamples=h.samples;
        return;
    }
    rig.backpackAction.clear();
}

bool Renderer::DrawGroundBackpack(float x,float ground,float elevation,int facing,bool outdoors,float action)
{
    return DrawPlayerModel(x,ground,elevation,0,facing,0.f,outdoors,0,0.f,1.f,{false,true,action,0.f});
}

bool Renderer::DrawPlayerModel(float x,float ground,float elevation,int motion,int facing,
    float phase,bool outdoors,int previousMotion,float previousPhase,float transition,BackpackMotion::Visual backpack)
{
    auto& rig=m_PlayerRig;
    if(rig.attempted && !rig.vao) return false;
    // Loading the rig changes GL state. Once loaded, its contact shadow can
    // follow the queued triangles in the same batch, in submission order.
    if(!rig.attempted) FlushBatch();
    GLint previousVao=0;
    if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
    if(!rig.attempted && !LoadPlayerModel()) {
        std::cerr<<"Player rig unavailable, using sprite fallback\n";
        return false;
    }
    if(backpack.groundOnly && !rig.backpackShellIndices) {
        glBindVertexArray(previousVao);
        return false;
    }
    DrawPlayerShadow(x,ground,WorldContent::ProjectedHeight(backpack.groundOnly?.45f:WorldContent::kPlayerHeightMetres),false);
    FlushBatch();
    const auto stride=rig.pose.size();
    auto sampleClip=[&](int clip,float cycle,float mix) {
        const float sample=PlayerMotion::WrappedPhase(cycle)*rig.samples;
        const unsigned frame=unsigned(sample)%rig.samples;
        const float fraction=sample-std::floor(sample);
        const auto clipData=rig.clips.data()+clip*rig.samples*stride;
        const float* first=clipData+frame*stride;
        const float* next=clipData+(frame+1)%rig.samples*stride;
        for(size_t i=0;i<stride;i++) {
            const float posed=first[i]+(next[i]-first[i])*fraction;
            rig.pose[i]=mix==1.f?posed:rig.pose[i]+(posed-rig.pose[i])*mix;
        }
    };
    const bool duringAction=!backpack.groundOnly && backpack.action>=0.f;
    std::array<float,16> packMatrix={{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};
    std::array<float,3> strapTranslation={};
    unsigned actionFrame=0;
    float actionMix=0.f;
    if(rig.actionSamples && (duringAction || backpack.groundOnly)) {
        const float sample=(std::max)(0.f,(std::min)(1.f,backpack.action))*(rig.actionSamples-1);
        actionFrame=(std::min)(unsigned(sample),rig.actionSamples-2);
        actionMix=sample-actionFrame;
        const float* from=rig.backpackAction.data()+actionFrame*(stride+16);
        const float* to=from+stride+16;
        if(duringAction)
            for(size_t i=0;i<stride;++i) rig.pose[i]=from[i]+(to[i]-from[i])*actionMix;
        for(unsigned i=0;i<16;++i) packMatrix[i]=from[stride+i]+(to[stride+i]-from[stride+i])*actionMix;
        if(backpack.groundOnly) {
            strapTranslation[0]=-BackpackMotion::GroundX;
            strapTranslation[1]=-BackpackMotion::GroundY;
        } else {
            const float contact=(std::max)(0.f,(std::min)(1.f,(backpack.action-.5f)/(BackpackMotion::GroundContact-.5f)));
            strapTranslation[2]=backpack.landingLift*contact;
        }
        for(unsigned axis=0;axis<3;++axis) packMatrix[12+axis]+=strapTranslation[axis];
    } else if(backpack.groundOnly) {
        for(int axis=0;axis<3;++axis) packMatrix[12+axis]=-rig.backpackGroundOrigin[axis];
    } else {
        if(transition<1.f) sampleClip(previousMotion,previousPhase,1.f);
        sampleClip(motion,phase,transition);
    }
    // The PRG2 bind pose has contiguous shoulder-to-fingertip subtrees.
    // Rotate after locomotion sampling, leaving the bag transfer clip untouched.
    const bool arms=rig.backpackShellIndices && stride>=64*16 && !duringAction &&
        !backpack.groundOnly && (m_Torch || m_ArmAction || m_RightTool>=0);
    float hand[3]={},rightHand[3]={};
    const bool eating=m_ArmAction==14 || m_ArmAction==PlayerMotion::Bite ||
        m_ArmAction==PlayerMotion::Sip || m_ArmAction==PlayerMotion::Bowl;
    const bool flinch=m_ArmAction>=PlayerMotion::ElectricHit && m_ArmAction<=PlayerMotion::Brace;
    const float take=float(m_ActionTake)-1.f;
    if(arms) {
        auto point=[&](int bone,float x,float* out) {
            const auto* b=rig.pose.data()+16*bone;
            for(int i=0;i<3;++i) out[i]=b[i]*x+b[i+4]*.05f+b[i+8]*1.46f+b[i+12];
        };
        auto rotateChain=[&](int first,int end,const float* p,float pitch,float swing) {
            const float c=cosf(pitch),s=sinf(pitch),u=cosf(swing),v=sinf(swing);
            for(int i=first;i<end;++i) for(int j=0;j<4;++j) {
                float* b=rig.pose.data()+i*16+j*4;
                const float a=b[0]-p[0]*b[3],d=b[1]-p[1]*b[3],h=b[2]-p[2]*b[3];
                const float y=c*d-s*h;
                b[0]=u*a-v*y+p[0]*b[3];
                b[1]=v*a+u*y+p[1]*b[3];
                b[2]=s*d+c*h+p[2]*b[3];
            }
        };
        auto bend=[&](int first,int end,float x,float pitch,float swing) {
            float p[3];point(first,x,p);
            rotateChain(first,end,p,pitch,swing);
        };
        const bool charging=m_ArmAction==18;
        const float cycle=PlayerMotion::Unit(m_ArmProgress);
        auto ramp=[&](float a,float b){return PlayerMotion::Ease(PlayerMotion::Unit((cycle-a)/(b-a)));};
        const float fold=ramp(.08f,.32f)-ramp(.68f,.98f);
        const float lift=ramp(0,.32f)-ramp(.69f,1);
        const float snap=ramp(0,.105f)-ramp(.16f,.9f);
        if(eating || flinch || m_ArmAction==5) {
            const float pivot[3]={0,.045f,1.f};
            const float twist=m_ArmAction==PlayerMotion::BeamHit?.46f:
                m_ArmAction==PlayerMotion::ElectricHit?.16f*sinf(cycle*49.f):-.14f;
            const float pitch=m_ArmAction==PlayerMotion::HeavyHit?.4f:
                m_ArmAction==PlayerMotion::Brace?.22f:-.19f;
            rotateChain(11,64,pivot,flinch?pitch*snap:(m_ArmAction==PlayerMotion::Sip?-.082f:.105f)*lift,
                flinch?twist*snap:.09f*lift);
        }
        if(charging || m_ArmAction==2) {
            const float load=charging?fold:0.f;
            const float kick=charging?0.f:ramp(0,.055f)-ramp(.055f,.30f);
            const float weight=charging?1.f:1.f-ramp(.47f,1.f);
            // Layer the stance over the sampled gait. Keep the feet on the ground.
            const float dip=.028f*weight+.042f*load+.012f*kick;
            for(int leg:{1,6}) {
                float hip[3]={leg==1?.115f:-.115f,.045f,.99f};
                const float angle=.18f*weight+.12f*load+.04f*kick;
                rotateChain(leg,leg+1,hip,-angle,0);
                float knee[3]={hip[0],hip[1],.52f};
                rotateChain(leg+1,leg+2,knee,angle,0);
                rig.pose[leg*16+14]-=dip;
                rig.pose[(leg+1)*16+13]-=.47f*sinf(angle);
                rig.pose[(leg+1)*16+14]-=dip*.5f;
            }
            const float pivot[3]={0,.045f,.99f};
            rotateChain(11,64,pivot,.085f*weight+.11f*load-(.065f+.025f*take)*kick,.13f*weight+.088f*take*kick-.22f*load);
            for(int i=0;i<64;++i) if(i==0 || i>=11) rig.pose[16*i+14]-=dip;
        }
        if(m_Torch) {
            bend(15,38,.18f,-.47f,0);
            bend(16,38,.425f,-1.05f,0);
            point(17,.731f,hand);
        }
        const float t=(std::max)(0.f,(std::min)(1.f,m_ArmProgress));
        const float stroke=m_ArmAction==3?(t<.38f?.5f*t/.38f:.5f+.5f*(t-.38f)/.62f):t;
        const float w=flinch?snap:eating?lift:charging?1.f:m_ArmAction==2?1.f-PlayerMotion::Ease(PlayerMotion::Unit((t-.42f)/.58f)):
            sinf(3.14159f*stroke);
        float raise=0,flex=0,arc=0;
        switch(m_ArmAction) {
        case 18: {
            const float reach=ramp(.22f,.47f)-ramp(.61f,.84f);
            const float pulse=sinf(3.14159f*PlayerMotion::Unit((t-.46f)/.16f));
            raise=1.31f-.87f*fold+.07f*pulse;
            flex=.19f+.91f*fold;arc=.18f+.30f*fold;
            if(!m_Torch) {
                bend(15,38,.18f,-.31f+.19f*fold-.49f*reach,-.12f-.38f*reach);
                bend(16,38,.425f,-.67f-.48f*reach,-.35f-.14f*reach);
            }
            break;
        }
        case 2: {
            const float kick=PlayerMotion::Unit(t/.055f)*(1.f-PlayerMotion::Ease(PlayerMotion::Unit((t-.055f)/.25f)));
            raise=1.31f+(.085f+.032f*take)*kick;flex=.19f+(.13f+.05f*take)*kick;arc=.18f+.09f*take*kick;
            if(!m_Torch) {
                bend(15,38,.18f,-.31f*w,-.12f*w);
                bend(16,38,.425f,-(.67f+.05f*kick)*w,-.35f*w);
            }
            break;
        }
        case 3:raise=2.25f-1.86f*sinf(1.57f*t*t);flex=.25f+.50f*(1.f-t);arc=.36f*(.6f-t);break;
        case 4:raise=.52f;flex=.72f;arc=.34f;break;
        case 5:
            raise=.45f;flex=1.27f+.24f*sinf(t*18.f);arc=.76f;
            bend(15,38,.18f,-.71f*w,-.26f*w);bend(16,38,.425f,-.72f*w,-.21f*w);break;
        case 6:raise=.88f+.06f*sinf(60*t);flex=.28f+.09f*sinf(54*t);arc=.09f*cosf(51*t);break;
        case 7:raise=1.f;flex=1.27f;arc=.45f;break;
        case 10: // Reach forward as the knees buckle.
            raise=.86f;flex=.45f;arc=-.22f;
            bend(15,38,.18f,-w*.58f,.18f*w);
            break;
        case 11: // Hold the injured side while walking.
            bend(42,64,-.18f,-.38f-.08f*w,.52f);
            bend(43,64,-.425f,-1.04f,.42f);
            break;
        case 12: // Mourning
            bend(42,64,-.18f,-.46f,.33f);
            bend(43,64,-.425f,-1.73f-.12f*w,.22f);
            break;
        case 13:raise=.24f;flex=.61f;arc=-.23f;break;
        case PlayerMotion::Sip:
            raise=.71f+.17f*ramp(.36f,.62f);flex=1.88f;arc=.44f;
            break;
        case PlayerMotion::Bowl:
            raise=.81f;flex=1.88f+.09f*sinf(13*t);arc=.51f;
            bend(15,38,.18f,-.81f*w,-.39f*w);bend(16,38,.425f,-1.88f*w,-.08f*w);
            break;
        case PlayerMotion::Bite:case 14:
            raise=.81f+.055f*take;flex=1.96f+(m_ArmAction==PlayerMotion::Bite?.17f:.07f)*sinf(t*17.f);arc=.42f+.04f*take;
            bend(15,38,.18f,-.42f*w,-.31f*w);break;
        case PlayerMotion::ElectricHit:
            raise=.56f+.26f*sinf(t*51.f);flex=.86f;arc=-.73f;
            bend(15,38,.18f,-.34f*w,.77f*w);break;
        case PlayerMotion::BeamHit:
            raise=.37f;flex=1.4f;arc=.62f;
            bend(15,38,.18f,-.6f*w,-.65f*w);break;
        case PlayerMotion::HeavyHit:case PlayerMotion::Brace:
            raise=1.02f;flex=1.24f;arc=.34f;
            bend(15,38,.18f,-1.01f*w,-.31f*w);bend(16,38,.425f,-1.18f*w,0);break;
        case 15:raise=1.06f;flex=.38f;arc=.17f;break;
        case 16:bend(15,38,.18f,-.18f,-.36f-.19f*w);break;
        case 17:
            bend(15,38,.18f,-.45f,-.39f);
            bend(16,38,.425f,-1.24f,-.25f);
            break;
        }
        if(m_ArmAction) {
            bend(42,64,-.18f,-w*raise,w*arc);
            bend(43,64,-.425f,-w*flex,0);
        } else if(m_RightTool>=0) {
            bend(42,64,-.18f,m_RightTool==ItemArt::Drill?-.52f:-.30f,-.14f);
            bend(43,64,-.425f,-.64f,0);
        }
        if(m_RightTool>=0) point(44,-.73f,rightHand);
    }
    if(m_ArmAction==10 && !backpack.groundOnly) {
        const float t=(std::max)(0.f,(std::min)(1.f,m_ArmProgress));
        const float fall=t*t*(3.f-2.f*t);
        if(rig.actionSamples>=2) {
            // Reuse the planted-foot crouch from the same skeleton before ground contact.
            const float sample=(rig.actionSamples-1)*.48f;
            const auto frame=unsigned(sample);
            const auto first=rig.backpackAction.data()+frame*(stride+16);
            const auto next=first+stride+16;
            const float crouch=.78f*sinf(3.14159265f*t);
            for(size_t i=0;i<stride;++i) {
                const float bent=first[i]+(next[i]-first[i])*(sample-frame);
                rig.pose[i]+=(bent-rig.pose[i])*crouch;
            }
        }
        const float c=cosf(1.5707963f*fall),s=sinf(1.5707963f*fall);
        for(size_t i=0;i<stride;i+=4) {
            float* v=rig.pose.data()+i;
            const float y=v[1],z=v[2];
            v[1]=c*y+s*(z-.87f*v[3]);
            v[2]=c*z-s*y+.16f*fall*v[3];
        }
    }
    if(!backpack.groundOnly && m_ArmAction==9 && rig.backpackShellIndices && stride>=11*16) {
        // PRG2 legs: rotate each thigh about its sampled hip. Keep the shin
        // vertical by translating the knee and all of its children together.
        for(int thigh:{1,6}) {
            float* hip=rig.pose.data()+16*thigh;
            const float x=thigh==1?.115f:-.115f;
            const float y=hip[1]*x+hip[5]*.045f+hip[9]*.99f+hip[13];
            const float z=hip[2]*x+hip[6]*.045f+hip[10]*.99f+hip[14];
            for(int j=0;j<4;++j) {
                float* v=hip+j*4;
                const float d=v[1]-y*v[3];
                v[1]=y*v[3]+v[2]-z*v[3];
                v[2]=z*v[3]-d;
            }
            for(int i=thigh+1;i<thigh+5;++i) {
                float* v=rig.pose.data()+16*i;
                v[13]-=.47f;v[14]+=.47f;
            }
        }
        const float breath=.006f*sinf(m_ArmProgress*6.2831853f);
        for(size_t i=0;i<stride;i+=16) {
            rig.pose[i+13]-=.07f;
            rig.pose[i+14]+=-.335f+breath;
        }
    } else if(!backpack.groundOnly && (m_ArmAction==8 || m_ArmAction==9)) {
        // Recline the sampled skeleton in the bed frame. The interaction
        // location stays beside the mattress, including after a save/load.
        const float breath=.012f*std::sin(m_ArmProgress*6.2831853f);
        const bool sofa=m_ArmAction==9;
        for(size_t i=0;i<stride;i+=4) {
            auto* v=rig.pose.data()+i;
            const float x=v[0],y=v[1],z=v[2],w=v[3];
            v[0]=.895f*w-z;
            v[1]=x-(sofa?.082f:0.f)*w;
            v[2]=-y+breath*z*.66f;
        }
    }
    glBindBufferBase(GL_UNIFORM_BUFFER,0,rig.palette);
    if(!backpack.groundOnly) glBufferSubData(GL_UNIFORM_BUFFER,0,stride*sizeof(float),rig.pose.data());
    if(rig.strapPoses && (backpack.groundOnly || duringAction)) {
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_BUFFER,rig.strapPoses);
    }
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,rig.albedo);
    glUseProgram(rig.program);glBindVertexArray(rig.vao);
    const auto camera=CameraProjection::Fixed35();
    const float width=ViewWidth(),height=ViewHeight();
    const float px=m_ObjectPivotX*width*.5f,py=m_ObjectPivotY*height*.5f;
    const float angle=PlayerMotion::FacingAngle(facing)+backpack.facingOffset;
    glUniform2f(rig.viewport,width,height);
    glUniform2f(rig.origin,px+(x-px)*m_ObjectScale,py+(ground-py)*m_ObjectScale);
    glUniform4i(rig.clothes,m_Garment,m_Bandage,rig.bodyLimit,int(m_RigPick));
    if(m_Torch && !backpack.groundOnly && !m_RigPick) {
        const float pixels=WorldContent::kPixelsPerMetre*m_ObjectScale*m_ViewZoom;
        m_Beam[0]=.5f*m_WindowSizeX+(px+(x-px)*m_ObjectScale)*m_ViewZoom;
        m_Beam[1]=.5f*m_WindowSizeY+(py+(ground-py)*m_ObjectScale)*m_ViewZoom+.42f*pixels;
        m_Beam[2]=pixels*std::sin(angle+.78539816f);
        m_Beam[3]=-pixels*std::cos(angle+.78539816f);
    }
    glUniform2f(rig.yaw,std::cos(angle),std::sin(angle));
    glUniform1f(rig.scale,WorldContent::kPixelsPerMetre*m_ObjectScale);
    glUniform1f(rig.depth,-camera.eye.y/camera.up.y*ground/WorldContent::kPixelsPerMetre-elevation/camera.eye.z);
    glUniform3f(rig.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
    // Preserve the silhouette at night, especially at the bedside under a roof.
    const float bounce=outdoors?(m_Torch?.41f:.19f):(m_RigPick?.41f:.55f);
    glUniform3f(rig.tint,(std::max)(m_WorldTint.x,bounce),
        (std::max)(m_WorldTint.y,.94f*bounce),(std::max)(m_WorldTint.z,.87f*bounce));
    glUniform1f(rig.sunStrength,m_WorldSunStrength);
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
    const unsigned indexBytes=rig.indexType==GL_UNSIGNED_SHORT?sizeof(uint16_t):sizeof(uint32_t);
    glUniformMatrix4fv(rig.packMatrix,1,GL_FALSE,packMatrix.data());
    glUniform3i(rig.strapFrame,2*rig.strapCount*actionFrame,2*rig.strapCount,rig.strapBase);
    glUniform1f(rig.strapMix,actionMix);
    glUniform3fv(rig.strapTranslation,1,strapTranslation.data());
    enum PoseMode { Skinned, Rigid, SimulatedStraps, Outerwear, Footwear };
    auto drawRange=[&](unsigned first,unsigned count,PoseMode mode) {
        glUniform1i(rig.poseMode,mode);
        glDrawElements(GL_TRIANGLES,count,rig.indexType,reinterpret_cast<const void*>(size_t(first)*indexBytes));
        ++m_DrawCallsThisFrame;m_TriangleInstancesThisFrame+=count/3;
    };
    auto drawBackpack=[&](PoseMode base) {
        drawRange(rig.bodyIndices,rig.backpackShellIndices,base);
        const unsigned strapStart=rig.bodyIndices+rig.backpackShellIndices;
        drawRange(strapStart,rig.indexCount-strapStart,rig.strapPoses?SimulatedStraps:base);
    };
    auto draw=[&](bool shadow) {
        glUniform1i(rig.shadow,shadow);
        if(m_ReducedActor && rig.distantCount && !backpack.groundOnly) {
            drawRange(rig.bootsEnd,rig.distantCount,Skinned);
            return;
        }
        if(backpack.groundOnly) {
            drawBackpack(Rigid);
        } else if(!rig.backpackShellIndices || (!duringAction && backpack.worn)) {
            drawRange(0,rig.indexCount,Skinned);
        } else {
            drawRange(0,rig.bodyIndices,Skinned);
            if(duringAction && backpack.action<BackpackMotion::GroundContact) drawBackpack(rig.actionSamples?Rigid:Skinned);
        }
        if(!backpack.groundOnly) {
            const int garment=m_Garment&15;
            const bool resident=garment>=4 && garment<10;
            if(garment==1) drawRange(rig.indexCount,rig.jacketEnd-rig.indexCount,Outerwear);
            if(garment==2 || (resident && m_ViewZoom>=1.6f))
                drawRange(rig.jacketEnd,rig.workEnd-rig.jacketEnd,Outerwear);
            if((m_Garment&16) || garment==3 || (resident && m_ViewZoom>=1.6f))
                drawRange(rig.workEnd,rig.bootsEnd-rig.workEnd,Footwear);
        }
    };
    if(outdoors && m_WorldShadows && m_WorldSun.z>.03f && m_WorldSunStrength>.01f) {
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        draw(true);
    }
    glDisable(GL_BLEND);
    draw(false);
    glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);
    glBindVertexArray(previousVao);glBindBuffer(GL_ARRAY_BUFFER,0);
    if(arms && (m_RightTool==ItemArt::Pick || m_RightTool==ItemArt::Drill ||
                m_RightTool==ItemArt::Pistol)) {
        const float dx=cosf(angle)*rightHand[0]-sinf(angle)*rightHand[1];
        const float dy=sinf(angle)*rightHand[0]+cosf(angle)*rightHand[1];
        m_DrawingHand=true;
        m_HandYaw=angle;
        m_HandTilt=m_ArmAction==18?1.57f-.56f*sinf(3.14159f*PlayerMotion::Unit(m_ArmProgress)):
            m_RightTool==ItemArt::Pistol?1.57f-.105f*sinf(3.14159f*PlayerMotion::Unit(m_ArmProgress/.19f)):
            m_ArmAction==3?.28f+1.94f*m_ArmProgress:
            m_ArmAction==6?2.f:m_RightTool==ItemArt::Drill?1.34f:.94f;
        if(m_RightTool==ItemArt::Pistol && !m_RigPick) {
            // Same local transform as the held mesh, including its wrist pivot.
            const float tip=(.375f-.105f)*.8f;
            const float reach=tip*sinf(m_HandTilt);
            const float tx=dx+sinf(angle)*reach,ty=dy-cosf(angle)*reach;
            m_ShotX=x+.70710678f*(tx-ty)*WorldContent::kPixelsPerMetre;
            m_ShotY=ground+(.40557979f*(tx+ty)+.81915204f*(rightHand[2]+tip*cosf(m_HandTilt)))*WorldContent::kPixelsPerMetre;
            m_HasShotOrigin=true;
        }
        DrawSupply(m_RightTool,x+.70710678f*(dx-dy)*WorldContent::kPixelsPerMetre,
            ground+(.40557979f*(dx+dy)-.81915204f*elevation)*WorldContent::kPixelsPerMetre,elevation+rightHand[2]);
        m_DrawingHand=false;
    }
    if(arms && m_Torch) {
        const float dx=cosf(angle)*hand[0]-sinf(angle)*hand[1];
        const float dy=sinf(angle)*hand[0]+cosf(angle)*hand[1];
        const float sx=x+.70710678f*(dx-dy)*WorldContent::kPixelsPerMetre;
        const float sy=ground+(.40557979f*(dx+dy)-.81915204f*elevation)*WorldContent::kPixelsPerMetre;
        m_BeamHand={dx,dy,hand[2]};
        m_DrawingHand=true;
        m_HandYaw=angle;
        m_HandTilt=1.5707963f;
        DrawSupply(ItemArt::Flashlight,sx,sy,elevation+hand[2]);
        m_DrawingHand=false;
        m_Beam[0]+=(sx-x)*m_ObjectScale*m_ViewZoom;
        m_Beam[1]+=(.40557979f*(dx+dy)+.81915204f*hand[2]-.42f)*WorldContent::kPixelsPerMetre*m_ObjectScale*m_ViewZoom;
    }
    return true;
}
