#include "stdafx.h"
#include "Renderer.h"
#include "PlayerAnimation.h"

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
    const GLuint rigBuffers[]={rig.vertices,rig.indices,rig.palette};
    glDeleteBuffers(3,rigBuffers);
    if(rig.albedo) glDeleteTextures(1,&rig.albedo);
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
    std::ifstream input;
    const std::wstring filename=L"Assets/Models/Player/player_male.rig";
    for(const auto& path:{filename,dir+filename,L"SimpleGame/"+filename}) {
        input.open(path,std::ios::binary|std::ios::ate);
        if(input) break;
        input.clear();
    }
    struct Header {char magic[4];uint32_t vertices,indices,bones,samples,textureSide;};
    struct Vertex {float position[3],normal[3],uv[2];uint8_t joints[4];float weights[4];};
    static_assert(sizeof(Vertex)==52 && sizeof(Header)==24,"Player rig file layout");
    const auto bytes=input.tellg();
    Header h={};
    input.seekg(0);
    input.read(reinterpret_cast<char*>(&h),sizeof(h));
    if(!input || std::memcmp(h.magic,"PRG1",4) || !h.bones || h.bones>128 ||
        h.samples<2 || h.samples>120 || !h.vertices || h.vertices>500000 ||
        !h.indices || h.indices%3 || h.indices>1500000 || h.textureSide<4 || h.textureSide>2048)
        return false;
    const size_t matrixFloats=size_t(3)*h.samples*h.bones*16;
    const size_t colorBytes=size_t(h.textureSide)*h.textureSide*3;
    const size_t expected=sizeof(h)+h.vertices*sizeof(Vertex)+h.indices*sizeof(uint32_t)+
        matrixFloats*sizeof(float)+colorBytes;
    if(bytes!=std::streamoff(expected)) return false;
    std::vector<Vertex> vertices(h.vertices);
    std::vector<uint32_t> indices(h.indices);
    std::vector<unsigned char> colors(colorBytes);
    rig.clips.resize(matrixFloats);
    auto read=[&](auto& values) {
        input.read(reinterpret_cast<char*>(values.data()),values.size()*sizeof(values[0]));
    };
    read(vertices);read(indices);read(rig.clips);read(colors);
    if(!input || *std::max_element(indices.begin(),indices.end())>=h.vertices) return false;
    for(const auto& v:vertices) for(auto index:v.joints) if(index>=h.bones) return false;
    rig.program=CompileShaders("./Shaders/PlayerRig.vs","./Shaders/PlayerRig.fs");
    if(!rig.program) return false;
    glUseProgram(rig.program);
    auto uniform=[&](const char* name){return glGetUniformLocation(rig.program,name);};
    rig.viewport=uniform("viewport");rig.origin=uniform("origin");rig.yaw=uniform("yaw");
    rig.scale=uniform("pixelsPerMetre");rig.depth=uniform("rootDepth");rig.sun=uniform("sun");
    rig.tint=uniform("tint");rig.shadow=uniform("shadowPass");rig.sunStrength=uniform("sunStrength");
    glUniform1i(uniform("albedo"),0);
    glUniformBlockBinding(rig.program,glGetUniformBlockIndex(rig.program,"Pose"),0);
    rig.boneCount=h.bones;rig.samples=h.samples;rig.indexCount=h.indices;
    rig.pose.resize(h.bones*16);
    glGenBuffers(1,&rig.palette);
    glBindBuffer(GL_UNIFORM_BUFFER,rig.palette);
    glBufferData(GL_UNIFORM_BUFFER,128*16*sizeof(float),nullptr,GL_STREAM_DRAW);
    glGenVertexArrays(1,&rig.vao);glBindVertexArray(rig.vao);
    glGenBuffers(1,&rig.vertices);glBindBuffer(GL_ARRAY_BUFFER,rig.vertices);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
    glGenBuffers(1,&rig.indices);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,rig.indices);
    if(h.vertices<=65536u) {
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

bool Renderer::DrawPlayerModel(float x,float ground,float elevation,int motion,int facing,
    float phase,bool outdoors,int previousMotion,float previousPhase,float transition)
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
    DrawPlayerShadow(x,ground,WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres),false);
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
    if(transition<1.f) sampleClip(previousMotion,previousPhase,1.f);
    sampleClip(motion,phase,transition);
    glBindBufferBase(GL_UNIFORM_BUFFER,0,rig.palette);
    glBufferSubData(GL_UNIFORM_BUFFER,0,stride*sizeof(float),rig.pose.data());
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,rig.albedo);
    glUseProgram(rig.program);glBindVertexArray(rig.vao);
    const auto camera=CameraProjection::Fixed35();
    const float width=ViewWidth(),height=ViewHeight();
    const float px=m_ObjectPivotX*width*.5f,py=m_ObjectPivotY*height*.5f;
    const float angle=-(1+facing)*.78539816339f; // local forward is -Y, facing zero is down-screen
    glUniform2f(rig.viewport,width,height);
    glUniform2f(rig.origin,px+(x-px)*m_ObjectScale,py+(ground-py)*m_ObjectScale);
    glUniform2f(rig.yaw,std::cos(angle),std::sin(angle));
    glUniform1f(rig.scale,WorldContent::kPixelsPerMetre*m_ObjectScale);
    glUniform1f(rig.depth,-camera.eye.y/camera.up.y*ground/WorldContent::kPixelsPerMetre-elevation/camera.eye.z);
    glUniform3f(rig.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
    glUniform3f(rig.tint,m_WorldTint.x,m_WorldTint.y,m_WorldTint.z);
    glUniform1f(rig.sunStrength,m_WorldSunStrength);
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
    auto draw=[&](bool shadow) {
        glUniform1i(rig.shadow,shadow);
        glDrawElements(GL_TRIANGLES,rig.indexCount,rig.indexType,nullptr);
        ++m_DrawCallsThisFrame;m_TriangleInstancesThisFrame+=rig.indexCount/3;
    };
    if(outdoors && m_WorldShadows && m_WorldSun.z>.03f && m_WorldSunStrength>.01f) {
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        draw(true);
    }
    glDisable(GL_BLEND);
    draw(false);
    glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);
    glBindVertexArray(previousVao);glBindBuffer(GL_ARRAY_BUFFER,0);
    return true;
}
