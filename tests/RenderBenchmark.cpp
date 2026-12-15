#include "../SimpleGame/FrameProfile.h"
#include "../SimpleGame/AlleySurface.h"
#include "../SimpleGame/FacilityArtRules.h"
#include "../SimpleGame/WorldBackground.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <climits>
#include <Windows.h>
#include "../SimpleGame/FacilityBalance.h"
#include <algorithm>
#include <chrono>
#include "../SimpleGame/GameLayout.h"
#include <cstring>
#include <cstdio>
#include <iostream>
#include <fstream>
#include <vector>
#include <set>
#include <cassert>
#include "../SimpleGame/Renderer.h"
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/BuildingInterior.h"
#include "../SimpleGame/BuildingModel.h"
#include "../SimpleGame/ScreenScale.h"
#include "../SimpleGame/PlayerAnimation.h"
#include "../SimpleGame/GlfwWindow.h"
namespace {
int captureWidth=1280,captureHeight=720;
unsigned RenderedTriangles(const ModularBuildings::Model& model,ModularBuildings::Visibility visibility={}) {
    unsigned count=0;
    for(const auto& part:model.parts)
        if(!part.collisionOnly && !(visibility.activeFloor<0 && part.interiorOnly)) count+=part.count/3;
    return count;
}
unsigned HiddenRenderedParts(const ModularBuildings::Model& model,const ModularBuildings::Visibility& visibility) {
    unsigned count=0;
    for(const auto& part:model.parts)if(!part.collisionOnly && !ModularBuildings::PartVisible(part,visibility))++count;
    return count;
}
namespace GlDiagnostics {
bool enabled=false;
int modelId=-1;
const char* phase="startup";
const char* ErrorName(GLenum error) {
    switch(error) {
    case GL_NO_ERROR:return "GL_NO_ERROR";
    case GL_INVALID_ENUM:return "GL_INVALID_ENUM";
    case GL_INVALID_VALUE:return "GL_INVALID_VALUE";
    case GL_INVALID_OPERATION:return "GL_INVALID_OPERATION";
    case GL_STACK_OVERFLOW:return "GL_STACK_OVERFLOW";
    case GL_STACK_UNDERFLOW:return "GL_STACK_UNDERFLOW";
    case GL_OUT_OF_MEMORY:return "GL_OUT_OF_MEMORY";
    case GL_INVALID_FRAMEBUFFER_OPERATION:return "GL_INVALID_FRAMEBUFFER_OPERATION";
    case GL_CONTEXT_LOST:return "GL_CONTEXT_LOST";
    default:return "UNKNOWN_GL_ERROR";
    }
}
void Stage(const char* name,int id=-1) {
    if(!enabled)return;
    phase=name;modelId=id;
    MEMORYSTATUSEX memory={};memory.dwLength=sizeof(memory);
    const BOOL valid=GlobalMemoryStatusEx(&memory);
    std::fprintf(stderr,"GL_STAGE phase=%s model=%d pointer_bytes=%zu memory_valid=%d avail_virtual=%llu total_virtual=%llu\n",
        phase,modelId,sizeof(void*),int(valid),static_cast<unsigned long long>(memory.ullAvailVirtual),
        static_cast<unsigned long long>(memory.ullTotalVirtual));
    std::fflush(stderr);
}
GLenum Error(const char* checkpoint) {
    const GLenum first=glGetError();
    if(enabled && first!=GL_NO_ERROR) {
        // Preserve the first error as the assertion result, while recording all queued enums.
        for(GLenum error=first;error!=GL_NO_ERROR;error=glGetError()) {
            std::fprintf(stderr,"GL_ERROR phase=%s checkpoint=%s model=%d enum=0x%04X name=%s\n",
                phase,checkpoint,modelId,unsigned(error),ErrorName(error));
            std::fflush(stderr);
        }
    }
    return first;
}
void Check(const char* checkpoint) {
    if(enabled)assert(Error(checkpoint)==GL_NO_ERROR);
}
void GLAPIENTRY Message(GLenum source,GLenum type,GLuint id,GLenum severity,GLsizei length,const GLchar* message,const void*) {
    std::fprintf(stderr,"GL_DEBUG phase=%s model=%d source=0x%04X type=0x%04X severity=0x%04X id=%u message=%.*s\n",
        phase,modelId,unsigned(source),unsigned(type),unsigned(severity),unsigned(id),int(length),message);
    std::fflush(stderr);
}
void Install() {
    if(!enabled)return;
    Stage("after-glew");Check("after-glew");
    const bool supported=(GLEW_VERSION_4_3 || GLEW_KHR_debug) && glDebugMessageCallback && glDebugMessageControl;
    std::fprintf(stderr,"GL_DEBUG_SUPPORT supported=%d version=%s vendor=%s\n",int(supported),
        reinterpret_cast<const char*>(glGetString(GL_VERSION)),reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
    std::fflush(stderr);
    if(supported) {
        glEnable(GL_DEBUG_OUTPUT);glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(Message,nullptr);
        glDebugMessageControl(GL_DONT_CARE,GL_DONT_CARE,GL_DONT_CARE,0,nullptr,GL_TRUE);
        Check("debug-callback-install");
    }
}
}
std::vector<unsigned char> ReadFramePixels() {
    std::vector<unsigned char> pixels(size_t(captureWidth)*captureHeight*3);
    glReadBuffer(GL_BACK);
    glReadPixels(0,0,captureWidth,captureHeight,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
    return pixels;
}
bool SaveFrameBitmap(const char* path,const std::vector<unsigned char>& pixels) {
    BITMAPFILEHEADER file={};BITMAPINFOHEADER info={};
    file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);
    file.bfSize=file.bfOffBits+static_cast<DWORD>(pixels.size());
    info.biSize=sizeof(info);info.biWidth=captureWidth;info.biHeight=captureHeight;
    info.biPlanes=1;info.biBitCount=24;info.biCompression=BI_RGB;
    std::ofstream output(path,std::ios::binary);
    output.write(reinterpret_cast<const char*>(&file),sizeof(file));
    output.write(reinterpret_cast<const char*>(&info),sizeof(info));
    output.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
    return bool(output);
}
}
struct RendererAssetTests {
    // Read the ID attachment once for tests only; gameplay reads one pixel per click.
    static std::vector<unsigned short> PickPixels(Renderer& r) {
        GLint old=0;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&old);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,r.m_SceneFrameBuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT1);
        std::vector<unsigned short> pixels(r.m_WindowSizeX*r.m_WindowSizeY);
        glReadPixels(0,0,r.m_WindowSizeX,r.m_WindowSizeY,GL_RED_INTEGER,GL_UNSIGNED_SHORT,pixels.data());
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,old);
        assert(glGetError()==GL_NO_ERROR);
        return pixels;
    }
    static size_t PickPixel(Renderer& r,Renderer::PickKind kind,int index) {
        const auto pixels=PickPixels(r);
        for(size_t n=0;n<pixels.size();++n) {
            const unsigned id=pixels[n]&0x7fff;
            if(!id || id>r.m_PickTargets.size()) continue;
            const auto& entry=r.m_PickTargets[id-1];
            if(entry.kind==kind && entry.index==index) return n;
        }
        return pixels.size();
    }
    static void CheckPickCoverage(Renderer& r) {
        using Kind=Renderer::PickKind;
        const int owner=1;
        for(float zoom:{1.f,3.f,5.f}) {
            r.SetViewZoom(zoom);
            r.BeginFrame(1.f);
            r.BeginPicking(&owner,3,0,false);
            const auto a=r.RegisterPick(Kind::Supply,15,true);
            r.DrawSupply(ItemArt::Water,0,0,0,a);
            r.EndFrame();
            auto pixels=PickPixels(r);
            const auto first=std::find(pixels.begin(),pixels.end(),a);
            assert(first!=pixels.end());
            const int pixel=int(first-pixels.begin());
            const float x=((pixel%captureWidth)+.5f-captureWidth*.5f)/zoom;
            const float y=((pixel/captureWidth)+.5f-captureHeight*.5f)/zoom;
            glPixelStorei(GL_PACK_SKIP_ROWS,1);
            glPixelStorei(GL_PACK_SKIP_PIXELS,2);
            glPixelStorei(GL_PACK_SWAP_BYTES,1);
            const auto picked=r.PickAt(&owner,3,0,x,y);
            GLint state=0;
            glGetIntegerv(GL_PACK_SKIP_ROWS,&state);assert(state==1);
            glGetIntegerv(GL_PACK_SKIP_PIXELS,&state);assert(state==2);
            glGetIntegerv(GL_PACK_SWAP_BYTES,&state);assert(state==1);
            glPixelStorei(GL_PACK_SKIP_ROWS,0);
            glPixelStorei(GL_PACK_SKIP_PIXELS,0);
            glPixelStorei(GL_PACK_SWAP_BYTES,0);
            assert(picked.kind==Kind::Supply && picked.index==15);
            assert(r.PickAt(&owner,3,0,x,y-1.f/zoom).kind==Kind::Empty);
            assert(r.PickAt(&owner,4,0,x,y).kind==Kind::Empty);
            assert(r.PickAt(&owner,3,1,x,y).kind==Kind::Empty);
            assert(r.PickAt(&r,3,0,x,y).kind==Kind::Empty);
            r.BeginFrame(2.f);
            r.BeginPicking(&owner,3,0,false);
            r.DrawSupply(ItemArt::Water,0,0,0,r.RegisterPick(Kind::Supply,15,true));
            r.DrawRect(x,y,2.f,2.f,1.f,1.f,1.f);
            r.EndFrame();
            assert(r.PickAt(&owner,3,0,x,y).kind==Kind::Empty);
            assert(glGetError()==GL_NO_ERROR);
        }
        r.Resize(captureWidth/2,captureHeight/2);
        assert(r.PickAt(&owner,3,0,0,0).kind==Kind::Empty);
        r.Resize(captureWidth,captureHeight);
        r.SetViewZoom(1.f);
        r.BeginFrame(3.f);
        r.BeginPicking(&owner,-1,0,false);
        const auto door=r.RegisterPick(Kind::Door,42,true);
        for(int dx:{-1,0,1}) {
            const int dy=dx==0?-1:0;
            r.DrawBuildingModel(0,dx*300.f,0,dx,dy,{50.f,50.f,0},{},door);
        }
        r.EndFrame();
        const auto ids=PickPixels(r);
        const auto area=std::count(ids.begin(),ids.end(),door);
        assert(area>0 && area<10000);
        std::cout<<"PASS: pixel edge, furniture occlusion, door leaves, stale views, zoom and resize\n";
    }
    static void CheckPlayerRig(Renderer& renderer,const char* previewPrefix,bool requireBackpack=false) {
        // The initial frame must have selected the skinned player.
        assert(renderer.m_PlayerRig.vao && !renderer.m_PlayerRig.pose.empty());
        assert(!requireBackpack || renderer.m_PlayerRig.backpackShellIndices);
        renderer.SetViewZoom(12.f);
        auto frame=[&](int motion,float phase,BackpackMotion::Visual backpack={},bool ground=false) {
            renderer.BeginFrame(1.f);
            assert(renderer.DrawPlayerModel(0,-8,0,motion,7,phase,false,0,0.f,1.f,backpack));
            if(ground) assert(renderer.DrawGroundBackpack(-7,-11,0,7,false));
            renderer.EndFrame();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        std::vector<unsigned char> previous;
        for(int motion=0;motion<3;motion++) {
            const auto start=frame(motion,0);
            assert(start!=previous && start!=frame(motion,.25f));
            assert(start==frame(motion,1.f));
            previous=start;
        }
        const auto& rig=renderer.m_PlayerRig;
        if(rig.backpackShellIndices) {
            const auto worn=frame(0,0.f);
            const unsigned wornTriangles=renderer.m_TriangleInstancesThisFrame;
            const auto wornPose=rig.pose;
            const auto bare=frame(0,0.f,{false});
            const unsigned bareTriangles=renderer.m_TriangleInstancesThisFrame;
            assert(wornTriangles-bareTriangles==(rig.indexCount-rig.bodyIndices)/3 && worn!=bare);
            const auto grounded=frame(0,0.f,{false},true);
            assert(renderer.m_TriangleInstancesThisFrame>=wornTriangles && grounded!=bare);
            if(requireBackpack) {
                assert(rig.actionSamples && rig.strapBuffer && rig.strapCount);
                const size_t stride=size_t(rig.strapCount)*8;
                std::vector<float> resting(stride);
                glBindBuffer(GL_TEXTURE_BUFFER,rig.strapBuffer);
                glGetBufferSubData(GL_TEXTURE_BUFFER,(rig.actionSamples-1)*stride*sizeof(float),stride*sizeof(float),resting.data());
                glBindBuffer(GL_TEXTURE_BUFFER,0);
                for(unsigned side=0;side<2;++side) {
                    float low=1.f,high=0.f;
                    for(unsigned vertex=side*rig.strapCount/2;vertex<(side+1)*rig.strapCount/2;++vertex) {
                        const float z=resting[vertex*8+2];
                        low=(std::min)(low,z); high=(std::max)(high,z);
                    }
                    assert(low>=0.f && low<.01f && high>.25f);
                }
                const auto reaching=frame(0,0.f,{false,false,.24f});
                assert(rig.pose!=wornPose && reaching!=worn);
                const auto bending=frame(0,0.f,{false,false,.73f});
                assert(bending!=reaching && bending!=grounded);
                assert(frame(0,0.f,{false,false,.24f})==reaching);
            }
            assert(frame(0,0.f)==worn);
            std::cout<<"PASS: worn and grounded backpack, reaching, lowering and pickup on GPU\n";
        }
        if(previewPrefix) for(int i=0;i<60;++i) {
            renderer.BeginFrame(1.f);
            renderer.DrawRect(0,0,renderer.ViewWidth(),renderer.ViewHeight(),.39f,.41f,.43f);
            const float t=i/30.f;
            for(int state=0;state<3;++state) {
                const float cycles[]={t/3.f,t/PlayerMotion::WalkCycleSeconds,t/PlayerMotion::RunCycleSeconds};
                assert(renderer.DrawPlayerModel((state-1)*24.f,-8,0,state,7,cycles[state],false));
            }
            renderer.EndFrame();
            char suffix[16];std::snprintf(suffix,sizeof(suffix),"-%02d.bmp",i);
            assert(SaveFrameBitmap((std::string(previewPrefix)+suffix).c_str(),ReadFramePixels()));
        }
        std::cout<<"PASS: game uses 3D player; idle, walk and run animate and wrap on GPU\n";
    }
    static void CaptureBackpackAction(Renderer& renderer,const std::string& prefix) {
        renderer.SetViewZoom(24.f);
        for(int i=0;i<=50;++i) {
            const float t=i/50.f;
            renderer.BeginFrame(1.f);
            renderer.DrawRect(0,0,renderer.ViewWidth(),renderer.ViewHeight(),.26f,.29f,.32f);
            for(int facing:{2,5}) {
                const float x=facing==2?-12.f:12.f,y=-7.f;
                assert(renderer.DrawPlayerModel(x,y,0,0,facing,0,false,0,0,1,{false,false,t}));
                if(t>=BackpackMotion::GroundContact) {
                    float gx,gy;
                    BackpackMotion::PlacementOffset(facing,gx,gy);
                    const auto camera=CameraProjection::Fixed35();
                    const auto point=CameraProjection::Point{gx,gy,0.f};
                    assert(renderer.DrawGroundBackpack(x+CameraProjection::Dot(camera.right,point)*WorldContent::kPixelsPerMetre,
                        y+CameraProjection::Dot(camera.up,point)*WorldContent::kPixelsPerMetre,0,facing,false,t));
                }
            }
            renderer.EndFrame();
            char name[20];std::snprintf(name,sizeof(name),"-%02d.bmp",i);
            assert(SaveFrameBitmap((prefix+name).c_str(),ReadFramePixels()));
        }
    }
    static void DisableGroundShadowColor(Renderer& renderer) {
        auto& shadow=renderer.m_BuildingShadowProgram;assert(shadow.id && shadow.opacity>=0);
        glUseProgram(shadow.id);glUniform1f(shadow.opacity,0.f);
        // Diagnostic process only: leave depth/geometry unchanged while the
        // cached -1 location makes subsequent opacity uploads harmless no-ops.
        shadow.opacity=-1;
    }
    static std::vector<unsigned char> ReadLargeFrame(Renderer& renderer) {
        // Windows can clamp a hidden window to the monitor size. Preserve the
        // full inspection resolution by applying the game's same post pass to
        // an offscreen target instead of reading a clipped default framebuffer.
        GLuint target=0,color=0;GLint previousVao=0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
        glGenFramebuffers(1,&target);glBindFramebuffer(GL_FRAMEBUFFER,target);
        glGenTextures(1,&color);glBindTexture(GL_TEXTURE_2D,color);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,captureWidth,captureHeight,0,GL_RGB,GL_UNSIGNED_BYTE,nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
        assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
        glViewport(0,0,captureWidth,captureHeight);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);
        glUseProgram(renderer.m_PostProcessShader);glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,renderer.m_SceneTexture);glBindVertexArray(renderer.m_FullscreenVao);
        glDrawArrays(GL_TRIANGLES,0,6);glReadBuffer(GL_COLOR_ATTACHMENT0);
        std::vector<unsigned char> pixels(size_t(captureWidth)*captureHeight*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,captureWidth,captureHeight,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
        glBindVertexArray(previousVao);glBindFramebuffer(GL_FRAMEBUFFER,0);
        glDeleteTextures(1,&color);glDeleteFramebuffers(1,&target);assert(glGetError()==GL_NO_ERROR);
        return pixels;
    }
    static bool LoadHouseCandidate(const char* path) {
        ModularBuildings::Model candidate;std::string error;
        std::ifstream source(path,std::ios::binary);
        if(!ModularBuildings::Load(source,candidate,&error)) {
            std::cerr<<"House candidate: "<<error<<std::endl;return false;
        }
        candidate.source=path;
        *const_cast<ModularBuildings::Model*>(ModularBuildings::Get(0))=std::move(candidate);
        return true;
    }
    static void LoadCandidateLibrary(const char* directory) {
        unsigned triangles=0;
        for(int id=0;id<ModularBuildings::Count;++id) {
            const std::string path=std::string(directory)+"/"+ModularBuildings::DefinitionAt(id).slug+".lfbm";
            std::ifstream input(path,std::ios::binary);ModularBuildings::Model model;std::string error;
            if(!ModularBuildings::Load(input,model,&error)) {std::cerr<<path<<": "<<error<<std::endl;assert(false);}
            assert(model.version==2);model.source=path;triangles+=unsigned(model.CornerCount()/3);
            *const_cast<ModularBuildings::Model*>(ModularBuildings::Get(id))=std::move(model);
        }
        std::cout<<"PBR candidate library: 40 models, "<<triangles<<" triangles (source assets unchanged)\n";
    }
    static void CheckPbrTextureFormats(Renderer& renderer) {
        for(int map=0;map<2;++map) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D_ARRAY,map?renderer.m_BuildingSurfaceTexture:renderer.m_BuildingAlbedoTexture);
            GLint format=0,width=0,layers=0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
            glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_WIDTH,&width);
            glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_DEPTH,&layers);
            assert(format==(map?GL_RGBA8:GL_SRGB8_ALPHA8) && width==1024 && layers==9);
        }
        for(int layer=1;layer<=8;++layer) {
            std::cout<<"PBR_MAP_MEAN "<<layer;
            for(int c=0;c<4;++c)std::cout<<' '<<renderer.m_BuildingTextureMeans[layer*4+c];
            std::cout<<'\n';
        }
        assert(glGetError()==GL_NO_ERROR);
    }
    static void CheckPbrCandidate(Renderer& renderer,const char* path,int id) {
        using namespace ModularBuildings;
        assert(id>=0 && id<Count);
        Model candidate;std::string error;std::ifstream source(path,std::ios::binary);
        if(!Load(source,candidate,&error)) {std::cerr<<error<<std::endl;assert(false);}
        assert(candidate.version==2);
        candidate.source=path;
        // This benchmark process owns the library. Replace only its in-memory
        // sample, leaving the authored runtime assets and other models intact.
        auto& model=*const_cast<Model*>(Get(id));model=std::move(candidate);
        const auto originalMaterials=model.materials;
        const auto originalVertices=model.vertices;
        auto clearGpu=[&]() {
            auto& gpu=renderer.m_LivingGpu[id];
            if(gpu.vao)glDeleteVertexArrays(1,&gpu.vao);
            if(gpu.vbo)glDeleteBuffers(1,&gpu.vbo);
            if(gpu.ebo)glDeleteBuffers(1,&gpu.ebo);
            if(gpu.materialBuffer)glDeleteBuffers(1,&gpu.materialBuffer);
            if(gpu.basecolor)glDeleteTextures(1,&gpu.basecolor);
            gpu={};
        };
        const auto box=Envelope(id);const float scale=(std::min)(1120.f/WorldContent::ProjectedWidth(box.x,box.y),
            580.f/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
        const float ground=-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
        const std::string prefix=std::string("../Release/pbr-")+DefinitionAt(id).slug;
        std::vector<Background::WorldTile> tiles;
        for(int y=-15;y<=15;++y)for(int x=-15;x<=15;++x) {
            Background::WorldTile tile={x,y,y==-4,false,false,false,0,WorldContent::DevelopmentStage::Restored};
            tile.detailedGround=true;tile.blockFloor=y!=-4;tile.roadAlongX=true;tile.roadNeighbors=5u;tiles.push_back(tile);
        }
        const auto backdrop=Background::BuildWorldBackground(tiles,0,0,20260915u);
        auto draw=[&](const char* suffix,Visibility filter=Visibility{},int facingX=0,int facingY=-1,bool onGround=false,bool reflection=true,bool shadow=true,
                      Point player={1000,1000,1.55f}) {
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            if(onGround) {
                CameraProjection::Camera camera;camera.pixelsPerMetre=WorldContent::kPixelsPerMetre*scale;
                camera.center.z=-ground/(camera.pixelsPerMetre*CameraProjection::Fixed35().up.z);
                renderer.DrawWorldBackground(&backdrop,camera,14.f,false);
                if(!reflection)renderer.m_BuildingGroundReady=false;
            }
            renderer.SetWorldLight(DayLighting::At(14.f));
            if(!shadow)renderer.m_WorldShadows=false;
            renderer.SetObjectScale(0,ground,scale);
            assert(renderer.DrawBuildingModel(id,0,ground,facingX,facingY,player,filter));
            renderer.ResetObjectScale();renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().triangles==RenderedTriangles(model,filter));
            auto pixels=ReadFramePixels();assert(SaveFrameBitmap((prefix+suffix+".bmp").c_str(),pixels));return pixels;
        };
        const auto full=draw("-full");draw("-rear",{},0,1);
        const auto faded=draw("-selective-fade",{},0,-1,false,true,true,{2,2,1.55f});
        assert(faded!=full && renderer.ModelStats().fadedParts>0 &&
            renderer.ModelStats().fadedParts<renderer.ModelStats().parts);
        Visibility cut;cut.hideRoof=true;cut.hiddenRoles=(1u<<Wall)|(1u<<Window)|(1u<<Door);
        assert(draw("-cutaway",cut)!=full && renderer.ModelStats().hiddenParts>0);
        const bool hasCollisionOnly=std::any_of(model.parts.begin(),model.parts.end(),
            [](const Part& part) {return part.collisionOnly;});
        if(hasCollisionOnly) {
            renderer.m_BuildingSunShadowsEnabled=true;renderer.ClearBuildingShadowCache();
            const auto withCollisionGeometry=draw("-collision-only-kept");
            const auto casters=renderer.m_BuildingLightingStats.shadowCasterTriangles;
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 && casters>0);
            const auto originalParts=model.parts;
            // A zero-length range with the same index is the diagnostic
            // equivalent of physically omitting the collision-only triangles.
            for(auto& part:model.parts)if(part.collisionOnly) {part.collisionOnly=false;part.count=0;}
            clearGpu();renderer.ClearBuildingShadowCache();
            const auto withoutCollisionGeometry=draw("-collision-only-omitted");
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 &&
                renderer.m_BuildingLightingStats.shadowCasterTriangles==casters &&
                withoutCollisionGeometry==withCollisionGeometry);
            model.parts=originalParts;clearGpu();renderer.ClearBuildingShadowCache();
            assert(draw("-collision-only-restored")==withCollisionGeometry);
            std::cout<<"PASS: collision-only geometry has no screen or shadow contribution\n";
        }
        if(!hasCollisionOnly) {
            // Duplicate visible geometry as a collision-only proxy. Rendering
            // and shadow output must remain identical after adding it.
            const auto visible=std::find_if(model.parts.begin(),model.parts.end(),
                [](const Part& part) {return !part.collisionOnly && !part.interiorOnly && part.count>0;});
            assert(visible!=model.parts.end());
            renderer.m_BuildingSunShadowsEnabled=true;renderer.ClearBuildingShadowCache();
            const auto withoutProxy=draw("-collision-proxy-absent");
            const auto casters=renderer.m_BuildingLightingStats.shadowCasterTriangles;
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 && casters>0);
            Part proxy=*visible;proxy.name="test_collision_proxy";proxy.role=Detail;
            proxy.collisionOnly=true;proxy.visualOnly=false;proxy.interiorOnly=false;proxy.exteriorOnly=false;
            model.parts.push_back(proxy);clearGpu();renderer.ClearBuildingShadowCache();
            const auto withProxy=draw("-collision-proxy-present");
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 &&
                renderer.m_BuildingLightingStats.shadowCasterTriangles==casters && withProxy==withoutProxy);
            model.parts.pop_back();clearGpu();renderer.ClearBuildingShadowCache();
            assert(draw("-collision-proxy-restored")==withoutProxy);
            std::cout<<"PASS: synthetic collision-only proxy affects neither screen nor shadow\n";
        }
        const bool hasInteriorOnly=std::any_of(model.parts.begin(),model.parts.end(),
            [](const Part& part) {return part.interiorOnly;});
        const bool hasExteriorOnly=std::any_of(model.parts.begin(),model.parts.end(),
            [](const Part& part) {return part.exteriorOnly;});
        if(hasInteriorOnly && hasExteriorOnly) {
            renderer.m_BuildingSunShadowsEnabled=true;renderer.ClearBuildingShadowCache();
            const auto originalParts=model.parts;
            const auto outside=draw("-visibility-outside");
            const auto outsideCasters=renderer.m_BuildingLightingStats.shadowCasterTriangles;
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 && outsideCasters>0);
            for(auto& part:model.parts)if(part.interiorOnly)part.count=0;
            clearGpu();renderer.ClearBuildingShadowCache();
            assert(draw("-visibility-outside-omitted")==outside &&
                renderer.m_BuildingLightingStats.shadowCasterTriangles==outsideCasters);
            model.parts=originalParts;clearGpu();renderer.ClearBuildingShadowCache();
            Visibility inside;inside.activeFloor=0;inside.hideRoof=true;
            const auto interior=draw("-visibility-inside",inside);
            const auto insideCasters=renderer.m_BuildingLightingStats.shadowCasterTriangles;
            assert(renderer.m_BuildingLightingStats.shadowMapsRendered==1 && interior!=outside);
            for(auto& part:model.parts)if(part.exteriorOnly)part.count=0;
            clearGpu();renderer.ClearBuildingShadowCache();
            assert(draw("-visibility-inside-omitted",inside)==interior &&
                renderer.m_BuildingLightingStats.shadowCasterTriangles==insideCasters);
            model.parts=originalParts;clearGpu();renderer.ClearBuildingShadowCache();
            assert(draw("-visibility-restored")==outside);
            std::cout<<"PASS: interior/exterior-only parts are excluded from opposing screen and shadow modes\n";
        }
        const bool customTexture=std::any_of(model.materials.begin(),model.materials.end(),
            [](const Material& material) {return material.textureLayer==9;});
        if(customTexture) {
            const auto texture=renderer.m_LivingGpu[id].basecolor;
            assert(texture && glIsTexture(texture));
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
            GLint format=0,width=0,height=0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
            assert(format==GL_SRGB8_ALPHA8 && width>0 && height>0 && glGetError()==GL_NO_ERROR);
            for(auto& material:model.materials)if(material.textureLayer==9)material.textureLayer=0;
            clearGpu();assert(draw("-custom-texture-disabled")!=full);
            model.materials=originalMaterials;clearGpu();
            std::cout<<"PASS: model-specific sRGB basecolor loads and changes rendered pixels; role cutaway\n";
            return;
        }
        for(auto& material:model.materials) {material.textureLayer=0;material.normalStrength=0;material.weathering=0;}
        for(auto& vertex:model.vertices)vertex.ao=1;
        clearGpu();assert(draw("-surface-disabled")!=full);
        model.materials=originalMaterials;model.vertices=originalVertices;
        for(auto& material:model.materials)material.normalStrength=0;
        clearGpu();assert(draw("-normal-disabled")!=full);
        model.materials=originalMaterials;
        for(auto& material:model.materials)material.aoStrength=0;
        for(auto& vertex:model.vertices)vertex.ao=1;
        clearGpu();assert(draw("-ao-disabled")!=full);
        model.materials=originalMaterials;model.vertices=originalVertices;
        for(auto& material:model.materials) {material.roughness=.08f;material.metallic=.95f;}
        clearGpu();const auto metal=draw("-test-polished");
        for(auto& material:model.materials) {material.roughness=.95f;material.metallic=0;}
        clearGpu();assert(draw("-test-matte")!=metal);
        model.materials=originalMaterials;clearGpu();
        const auto reflected=draw("-ground-reflection",{},0,-1,true);
        assert(draw("-ground-reflection-disabled",{},0,-1,true,false)!=reflected);
        assert(draw("-ground-shadow-disabled",{},0,-1,true,true,false)!=reflected);
        std::cout<<"PASS: v2 PBR candidate "<<DefinitionAt(id).slug<<", UV/normal/texture/AO visible, roughness/metal response and cutaway\n";
    }
    static void SetBuildingLighting(Renderer& renderer,bool shadows,bool surfaces) {
        renderer.m_BuildingSunShadowsEnabled=shadows;
        renderer.m_BuildingSurfaceEffects=surfaces;
    }
    static void LogBuildingLighting(const Renderer& renderer,int model,float hour,int frame,double milliseconds) {
        const auto& stats=renderer.m_BuildingLightingStats;
        std::cout<<"LIGHTING_WARM model="<<model<<" hour="<<hour<<" frame="<<frame
            <<" models="<<renderer.ModelStats().models<<" shadow_maps="<<stats.shadowMapsRendered
            <<" shadow_hits="<<stats.shadowCacheHits<<" caster_triangles="<<stats.shadowCasterTriangles
            <<" frame_ms="<<milliseconds<<'\n';
    }
    static unsigned ChangedPixels(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b) {
        assert(a.size()==b.size());unsigned count=0;
        for(size_t i=0;i<a.size();i+=3)
            count+=a[i]!=b[i] || a[i+1]!=b[i+1] || a[i+2]!=b[i+2];
        return count;
    }
    static void CheckBuildingGlassDepth(Renderer& renderer,const char* prefix) {
        using namespace ModularBuildings;
        // Synthetic camera-facing panes isolate depth/coverage from complex
        // authored interiors. Published asset bytes are never changed.
        std::array<Model,3> originals;
        std::array<Model*,3> targets;
        std::array<Renderer::LivingGpuModel,3> originalGpu;
        renderer.ClearBuildingShadowCache();
        for(int id=0;id<3;++id) {
            targets[id]=const_cast<Model*>(Get(id));assert(targets[id]);
            originals[id]=std::move(*targets[id]);
            originalGpu[id]=renderer.m_LivingGpu[id];renderer.m_LivingGpu[id]={};
        }
        const auto frame=CameraProjection::Fixed35();const Point center={0,0,4};
        const auto panel=[&](Point origin,float halfWidth,float halfHeight,Point color,bool glass) {
            Model model;model.version=2;Material material;material.name=glass?"test_glass":"test_painted_panel";
            material.flags=glass?1u:0u;material.roughness=glass?.09f:.75f;model.materials.push_back(material);
            const Point corners[4]={
                CameraProjection::Add(origin,CameraProjection::Add(CameraProjection::Scale(frame.right,-halfWidth),CameraProjection::Scale(frame.up,-halfHeight))),
                CameraProjection::Add(origin,CameraProjection::Add(CameraProjection::Scale(frame.right, halfWidth),CameraProjection::Scale(frame.up,-halfHeight))),
                CameraProjection::Add(origin,CameraProjection::Add(CameraProjection::Scale(frame.right, halfWidth),CameraProjection::Scale(frame.up, halfHeight))),
                CameraProjection::Add(origin,CameraProjection::Add(CameraProjection::Scale(frame.right,-halfWidth),CameraProjection::Scale(frame.up, halfHeight)))};
            for(int i:{0,1,2,0,2,3}) {
                const auto p=corners[i];model.bounds.Add(p);
                model.vertices.push_back({p.x,p.y,p.z,frame.eye.x,frame.eye.y,frame.eye.z,color.x,color.y,color.z,1});
            }
            model.parts.push_back({glass?"glass_pane":"opaque_panel",0,glass?unsigned(Window):unsigned(Detail),0,0,6,model.bounds,false,0});
            return model;
        };
        *targets[0]=panel(center,2.5f,2.5f,{.22f,.37f,.38f},true);
        *targets[1]=panel(CameraProjection::Add(center,CameraProjection::Scale(frame.eye,-1.f)),3,3,{.03f,.58f,.08f},false);
        *targets[2]=panel(CameraProjection::Add(center,
            CameraProjection::Add(CameraProjection::Scale(frame.eye,1.f),CameraProjection::Scale(frame.right,1.25f))),.6f,.6f,{.65f,.025f,.015f},false);
        const auto clearFixtureGpu=[&](int id) {
            auto& gpu=renderer.m_LivingGpu[id];
            if(gpu.vao)glDeleteVertexArrays(1,&gpu.vao);
            if(gpu.vbo)glDeleteBuffers(1,&gpu.vbo);
            if(gpu.ebo)glDeleteBuffers(1,&gpu.ebo);
            if(gpu.materialBuffer)glDeleteBuffers(1,&gpu.materialBuffer);
            gpu={};
        };
        const float originY=-CameraProjection::Dot(center,frame.up)*WorldContent::kPixelsPerMetre;
        const auto draw=[&](const std::vector<int>& order,const char* suffix=nullptr) {
            SetBuildingLighting(renderer,false,true);renderer.BeginFrame(2.f);
            renderer.DrawRect(0,0,float(captureWidth),float(captureHeight),.13f,.16f,.18f);
            renderer.SetWorldLight(DayLighting::At(14.f));renderer.m_WorldShadows=false;
            for(int id:order)assert(renderer.DrawBuildingModel(id,0,originY,0,-1,{1000,1000,1.55f}));
            renderer.EndFrame();glFinish();assert(glGetError()==GL_NO_ERROR);
            if(suffix)assert(SaveFrameBitmap((std::string(prefix)+suffix+".bmp").c_str(),ReadLargeFrame(renderer)));
            // Inspect scene pixels before bloom can spread a pane's
            // highlights into an otherwise uncovered neighboring pixel.
            glBindFramebuffer(GL_READ_FRAMEBUFFER,renderer.m_SceneFrameBuffer);glReadBuffer(GL_COLOR_ATTACHMENT0);
            std::vector<unsigned char> pixels(size_t(captureWidth)*captureHeight*3);
            glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,captureWidth,captureHeight,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
            glBindFramebuffer(GL_READ_FRAMEBUFFER,0);assert(glGetError()==GL_NO_ERROR);return pixels;
        };
        const auto withoutGlass=draw({1,2});const auto frontOnly=draw({2});
        for(float coverage:{1.f,.08f,.18f}) {
            for(auto& vertex:targets[0]->vertices)vertex.a=coverage;
            clearFixtureGpu(0);renderer.ClearBuildingShadowCache();
            const std::string suffix="-glass-depth-"+std::to_string(int(std::lround(coverage*100)));
            const auto expected=draw({0,1,2},suffix.c_str());
            std::array<int,3> order={{0,1,2}};
            do {assert(expected==draw(std::vector<int>(order.begin(),order.end())));}
            while(std::next_permutation(order.begin(),order.end()));
            const int frontX=captureWidth/2+int(std::lround(1.25f*WorldContent::kPixelsPerMetre));
            for(int y=captureHeight/2-3;y<=captureHeight/2+3;++y)for(int x=frontX-3;x<=frontX+3;++x)
                for(int channel=0;channel<3;++channel) {
                    const size_t p=(size_t(y)*captureWidth+x)*3+channel;assert(expected[p]==frontOnly[p]);
                }
            unsigned open=0,covered=0;
            const int backX=captureWidth/2-int(std::lround(WorldContent::kPixelsPerMetre));
            for(int y=captureHeight/2-20;y<captureHeight/2+20;++y)for(int x=backX-20;x<backX+20;++x) {
                const size_t p=(size_t(y)*captureWidth+x)*3;
                const bool same=expected[p]==withoutGlass[p] && expected[p+1]==withoutGlass[p+1] && expected[p+2]==withoutGlass[p+2];
                if(same)++open;else ++covered;
            }
            assert(covered>0);
            if(coverage<1.f)assert(open>0);else assert(open==0);
            std::cout<<"GLASS_DEPTH coverage="<<coverage<<" open_pixels="<<open<<" covered_pixels="<<covered<<" submission_orders=6\n";
        }
        renderer.ClearBuildingShadowCache();
        for(int id=0;id<3;++id) {
            clearFixtureGpu(id);*targets[id]=std::move(originals[id]);renderer.m_LivingGpu[id]=originalGpu[id];
        }
        SetBuildingLighting(renderer,true,true);
        std::cout<<"PASS: opaque reflective panes and authored clear coverage preserve front/back depth in all six submission orders; original model/GPU state restored\n";
    }
    static void CheckBuildingShadowWorkingSet(Renderer& renderer,const char* prefix) {
        using namespace ModularBuildings;
        const std::array<int,7> ids={{0,7,35,36,34,1,2}};
        renderer.ClearBuildingShadowCache();SetBuildingLighting(renderer,true,true);
        const auto draw=[&]() {
            renderer.BeginFrame(2.f);renderer.DrawRect(0,0,float(captureWidth),float(captureHeight),.13f,.16f,.18f);
            renderer.SetWorldLight(DayLighting::At(14.f));
            const float cellWidth=captureWidth/4.f,cellHeight=captureHeight/2.f;
            for(size_t index=0;index<ids.size();++index) {
                const int id=ids[index];const auto box=Envelope(id);
                const float scale=(std::min)((cellWidth-50.f)/WorldContent::ProjectedWidth(box.x,box.y),
                    (cellHeight-100.f)/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
                const float x=-captureWidth*.5f+cellWidth*(float(index%4)+.5f);
                const float y=captureHeight*.5f-cellHeight*(float(index/4)+.5f)-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
                renderer.SetObjectScale(x,y,scale);
                assert(renderer.DrawBuildingModel(id,x,y,0,-1,{1000,1000,1.55f}));renderer.ResetObjectScale();
            }
            renderer.EndFrame();glFinish();assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().models==ids.size());
            return ReadLargeFrame(renderer);
        };
        const auto first=draw();
        assert(renderer.m_BuildingLightingStats.shadowMapsRendered==ids.size() && renderer.m_BuildingLightingStats.shadowCacheHits==0);
        const auto second=draw();
        assert(renderer.m_BuildingLightingStats.shadowMapsRendered==0 && renderer.m_BuildingLightingStats.shadowCacheHits==ids.size());
        assert(renderer.m_BuildingLightingStats.shadowCasterTriangles==0 && first==second);
        assert(SaveFrameBitmap((std::string(prefix)+"-shadow-working-set.bmp").c_str(),second));
        std::cout<<"PASS: seven distinct model shadow keys fit the repeated working set; warm frame regenerates zero maps with seven hits\n";
    }
    static void CheckBuildingLighting(Renderer& renderer,const char* prefix) {
        using namespace ModularBuildings;
        const Point away={1000,1000,1.55f};
        struct Frame {
            std::vector<unsigned char> pixels;
            unsigned maps,hits,casters,hidden,faded;
        };
        const auto save=[&](int id,const char* suffix,const Frame& frame) {
            const std::string path=std::string(prefix)+"-"+DefinitionAt(id).slug+"-"+suffix+".bmp";
            assert(SaveFrameBitmap(path.c_str(),frame.pixels));
        };
        const auto expectedCasters=[&](int id,Visibility filter,Point player) {
            unsigned count=0;const auto& model=*Get(id);const auto eye=CameraProjection::Fixed35().eye;
            for(const auto& part:model.parts) {
                if(part.collisionOnly || (model.materials[part.material].flags&1u) || model.Corner(part,part.first).a<.5f ||
                    PartOpacity(part,filter,player,eye)<.5f)continue;
                count+=part.count/3;
            }
            return count;
        };
        const auto draw=[&](int id,float hour,float time,Visibility filter,Point player,bool shadows=true,bool surfaces=true) {
            SetBuildingLighting(renderer,shadows,surfaces);
            renderer.BeginFrame(time);
            renderer.DrawRect(0,0,float(captureWidth),float(captureHeight),.13f,.16f,.18f);
            renderer.SetWorldLight(DayLighting::At(hour));
            const auto box=Envelope(id);
            const float scale=(std::min)((captureWidth-160.f)/WorldContent::ProjectedWidth(box.x,box.y),
                (captureHeight-160.f)/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
            const float ground=-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
            renderer.SetObjectScale(0,ground,scale);
            assert(renderer.DrawBuildingModel(id,0,ground,0,-1,player,filter));
            renderer.ResetObjectScale();renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            const auto& model=*Get(id);const auto stats=renderer.ModelStats();
            assert(stats.models==1 && stats.parts==model.parts.size() && stats.triangles==RenderedTriangles(model,filter));
            const unsigned hidden=HiddenRenderedParts(model,filter);
            assert(stats.hiddenParts==hidden);
            const auto lighting=renderer.m_BuildingLightingStats;
            if(lighting.shadowMapsRendered) {
                assert(lighting.shadowMapsRendered==1);
                assert(lighting.shadowCasterTriangles==expectedCasters(id,filter,player));
            } else assert(lighting.shadowCasterTriangles==0);
            if(!shadows || DayLighting::At(hour).direction.z<=.05f)
                assert(lighting.shadowMapsRendered==0 && lighting.shadowCacheHits==0);
            return Frame{ReadLargeFrame(renderer),lighting.shadowMapsRendered,lighting.shadowCacheHits,
                lighting.shadowCasterTriangles,stats.hiddenParts,stats.fadedParts};
        };
        for(int id:{0,7,35,36,34}) {
            const auto full=draw(id,14.f,2.f,{},away);
            assert(full.maps==1 && full.casters>0);save(id,"day",full);
            const auto repeat=draw(id,14.f,2.f,{},away);
            assert(full.pixels==repeat.pixels && repeat.maps==0 && repeat.hits==1);
            const auto noShadow=draw(id,14.f,2.f,{},away,false);
            assert(full.pixels!=noShadow.pixels);save(id,"self-shadow-disabled",noShadow);
            const auto noSurface=draw(id,14.f,2.f,{},away,true,false);
            assert(full.pixels!=noSurface.pixels);save(id,"surface-effects-disabled",noSurface);

            Visibility roof;roof.hideRoof=true;
            const auto roofFrame=draw(id,14.f,2.f,roof,away);
            assert(roofFrame.maps==1 && roofFrame.hidden>0 && roofFrame.casters<full.casters);
            save(id,"roof-hidden",roofFrame);
            const auto roofRepeat=draw(id,14.f,2.f,roof,away);
            assert(roofFrame.pixels==roofRepeat.pixels && roofRepeat.maps==0 && roofRepeat.hits==1);

            Visibility cut=roof;cut.activeFloor=0;cut.hiddenRoles=(1u<<Wall)|(1u<<Window)|(1u<<Door);
            const auto cutFrame=draw(id,14.f,2.f,cut,away);
            assert(cutFrame.maps==1 && cutFrame.hidden>=roofFrame.hidden && cutFrame.casters<full.casters);
            save(id,"cutaway",cutFrame);
            const auto cutRepeat=draw(id,14.f,2.f,cut,away);
            assert(cutFrame.pixels==cutRepeat.pixels && cutRepeat.maps==0 && cutRepeat.hits==1);
            const auto cutNoShadow=draw(id,14.f,2.f,cut,away,false);
            save(id,"cutaway-self-shadow-disabled",cutNoShadow);
            const auto restored=draw(id,14.f,2.f,{},away);
            assert(restored.pixels==full.pixels && restored.maps==0 && restored.hits==1);

            const auto night=draw(id,22.f,2.f,{},away);
            assert(night.pixels!=full.pixels);save(id,"night",night);
            assert(night.pixels==draw(id,22.f,2.f,{},away).pixels);
            if(id==0) {
                const auto fade=draw(id,14.f,2.f,{},Point{2,2,1.55f});
                assert(fade.maps==1 && fade.faded>0 && fade.casters<full.casters);
                save(id,"selective-fade",fade);
                assert(fade.pixels==draw(id,14.f,2.f,{},Point{2,2,1.55f}).pixels);
                assert(full.pixels==draw(id,14.f,2.f,{},away).pixels);
            }
            if(id==36) {
                const auto later=draw(id,14.f,8.f,{},away);
                assert(later.maps==0 && later.hits==1);
                assert(later.pixels!=full.pixels);save(id,"water-time-8",later);
                const auto still2=draw(id,14.f,2.f,{},away,true,false);
                const auto still8=draw(id,14.f,8.f,{},away,true,false);
                assert(still2.pixels==still8.pixels);
                std::cout<<"BUILDING_WATER changed_pixels="<<ChangedPixels(full.pixels,later.pixels)
                    <<" control_changed_pixels="<<ChangedPixels(still2.pixels,still8.pixels)<<'\n';
            }
            std::cout<<"BUILDING_LIGHTING id="<<id<<" slug="<<DefinitionAt(id).slug
                <<" full_casters="<<full.casters<<" roof_hidden_casters="<<roofFrame.casters<<" cut_casters="<<cutFrame.casters
                <<" shadow_changed_pixels="<<ChangedPixels(full.pixels,noShadow.pixels)
                <<" surface_changed_pixels="<<ChangedPixels(full.pixels,noSurface.pixels)
                <<" cut_shadow_changed_pixels="<<ChangedPixels(cutFrame.pixels,cutNoShadow.pixels)<<'\n';
        }
        SetBuildingLighting(renderer,true,true);
        std::cout<<"PASS: five building lighting scenes, stable fixed times, filtered shadow casters/cache restoration, selective fade, night and animated facility water\n";
        CheckBuildingGlassDepth(renderer,prefix);
        CheckBuildingShadowWorkingSet(renderer,prefix);
    }
    static void CheckCategoryModels(Renderer& renderer,ModularBuildings::Category category) {
        using namespace ModularBuildings;
        const char* categoryName=category==Category::Industrial?"industrial":category==Category::PublicSafety?"public-safety":
            category==Category::Research?"research":"infrastructure";
        std::vector<int> ids;
        for(int id=LivingCount;id<Count;++id)if(DefinitionAt(id).category==category)ids.push_back(id);
        assert(!ids.empty());
        const Point away={1000,1000,1.55f};
        auto draw=[&](int id,float x,float y,float width,float height,Visibility filter={}) {
            const auto box=Envelope(id);
            const float scale=(std::min)(width/WorldContent::ProjectedWidth(box.x,box.y),
                height/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
            const float ground=y-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
            renderer.SetObjectScale(x,ground,scale);
            assert(renderer.DrawBuildingModel(id,x,ground,0,-1,away,filter));
            renderer.ResetObjectScale();
        };
        for(int id:ids) {
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            draw(id,0,0,1120,580);renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            assert(renderer.ModelStats().models==1 && renderer.ModelStats().parts==Get(id)->parts.size());
            assert(renderer.ModelStats().triangles==RenderedTriangles(*Get(id)));
            const auto full=ReadFramePixels();
            const std::string prefix=std::string("../Release/")+categoryName+"-model-"+DefinitionAt(id).slug;
            assert(SaveFrameBitmap((prefix+".bmp").c_str(),full));
            Visibility filter;filter.hideRoof=true;filter.hiddenRoles=(1u<<Wall)|(1u<<Window)|(1u<<Door);
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            draw(id,0,0,1120,580,filter);renderer.EndFrame();glFinish();
            const unsigned hidden=HiddenRenderedParts(*Get(id),filter);
            assert(renderer.ModelStats().hiddenParts==hidden && hidden>0 && hidden<Get(id)->parts.size());
            assert(glGetError()==GL_NO_ERROR && full!=ReadFramePixels());
            assert(SaveFrameBitmap((prefix+"-cutaway.bmp").c_str(),ReadFramePixels()));
        }
        renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
        const int columns=ids.size()>6?4:ids.size()>4?3:2,rows=int((ids.size()+columns-1)/columns);
        const float width=1280.f/columns,height=720.f/rows;
        for(size_t i=0;i<ids.size();++i)draw(ids[i],-640+width*(float(i%columns)+.5f),360-height*(float(i/columns)+.5f),width-30,height-30);
        renderer.EndFrame();glFinish();assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().models==ids.size());
        const std::string gallery=std::string("../Release/")+categoryName+"-model-gallery.bmp";
        assert(SaveFrameBitmap(gallery.c_str(),ReadFramePixels()));
        std::cout<<"PASS: "<<ids.size()<<' '<<categoryName<<" GPU models, exact triangle counts and all roof/wall filters\n";
    }
    static void CheckLivingModels(Renderer& renderer,bool sample=false) {
        using namespace ModularBuildings;
        const Point away={1000,1000,1.55f};
        auto draw=[&](int id,float x,float y,float scale,Point player,Visibility filter={}) {
            GlDiagnostics::Stage("living.draw-model",id);
            renderer.SetObjectScale(x,y,scale);
            assert(renderer.DrawLivingModel(id,x,y,0,-1,player,filter));
            renderer.ResetObjectScale();
            GlDiagnostics::Check("living.draw-model.complete");
        };
        const int count=sample?1:LivingCount;
        for(int id=0;id<count;id++) {
            assert(renderer.HasLivingModel(id));
            const auto* model=Get(id);const auto box=Envelope(id);
            const float scale=(std::min)(1120.f/WorldContent::ProjectedWidth(box.x,box.y),
                580.f/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
            const float ground=-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
            GlDiagnostics::Stage("living.full.begin",id);
            if(GlDiagnostics::enabled) {
                std::fprintf(stderr,"GL_MODEL_BEGIN id=%d slug=%s version=%u parts=%zu vertices=%zu triangles=%zu materials=%zu vertex_bytes=%zu source=%s\n",
                    id,DefinitionAt(id).slug,model->version,model->parts.size(),model->vertices.size(),model->CornerCount()/3,
                    model->materials.size(),model->vertices.size()*sizeof(Vertex),model->source.c_str());
                std::fflush(stderr);
            }
            GlDiagnostics::Check("living.full.before-frame");
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            GlDiagnostics::Check("living.full.background");
            draw(id,0,ground,scale,away);
            GlDiagnostics::Stage("living.full.end-frame",id);
            renderer.EndFrame();GlDiagnostics::Check("living.full.end-frame");
            glFinish();
            assert(GlDiagnostics::Error("living.full.finish")==GL_NO_ERROR);
            const auto stats=renderer.ModelStats();
            assert(stats.models==1 && stats.parts==model->parts.size() &&
                stats.hiddenParts==HiddenRenderedParts(*model,{}) && stats.fadedParts==0);
            assert(stats.triangles==RenderedTriangles(*model));
            const std::string path=std::string("../Release/living-model-")+DefinitionAt(id).slug+".bmp";
            assert(SaveFrameBitmap(path.c_str(),ReadFramePixels()));
            GlDiagnostics::Check("living.full.readback");
            GlDiagnostics::Stage("living.full.complete",id);
            if(GlDiagnostics::enabled) {
                std::fprintf(stderr,"GL_MODEL_COMPLETE id=%d slug=%s models=%u parts=%u hidden=%u faded=%u triangles=%u\n",
                    id,DefinitionAt(id).slug,stats.models,stats.parts,stats.hiddenParts,stats.fadedParts,stats.triangles);
                std::fflush(stderr);
            }
        }
        auto house=[&](const char* path,Point player,Visibility filter) {
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            draw(0,0,-125,.67f,player,filter);renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            const auto pixels=ReadFramePixels();assert(SaveFrameBitmap(path,pixels));return pixels;
        };
        const auto full=house("../Release/living-modular-full.bmp",away,{});
        Visibility cut;cut.activeFloor=0;cut.hideRoof=true;
        const auto cutaway=house("../Release/living-modular-cutaway.bmp",away,cut);
        assert(full!=cutaway && renderer.ModelStats().hiddenParts>0 && renderer.ModelStats().hiddenParts<renderer.ModelStats().parts);
        const auto fade=house("../Release/living-modular-selective-fade.bmp",{2,2,1.55f},{});
        assert(fade!=full && renderer.ModelStats().fadedParts>0 && renderer.ModelStats().fadedParts<renderer.ModelStats().parts);
        // With the player far away, an NPC at the same point must reveal exactly
        // the same pieces, including openings that should stay opaque.
        renderer.AddActorSightline({2.f-away.x,2.f-away.y,1.55f-away.z});
        const auto npcFade=house("../Release/living-npc-selective-fade.bmp",away,{});
        renderer.ClearActorSightlines();
        assert(npcFade==fade);
        if(sample) {std::cout<<"PASS: sample model GPU triangles, role/floor cutaway and selective coverage\n";return;}
        Visibility roofOnly;roofOnly.hideRoof=true;
        renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
        draw(13,0,-70,.4f,away,roofOnly);renderer.EndFrame();glFinish();
        unsigned roofGroup=0,attached=0;
        for(const auto& part:Get(13)->parts) {roofGroup+=!part.collisionOnly && (part.role==Roof || part.roofAttached);attached+=!part.collisionOnly && part.roofAttached;}
        assert(attached>0 && renderer.ModelStats().hiddenParts==roofGroup);
        assert(SaveFrameBitmap("../Release/living-shelter-roof-group-hidden.bmp",ReadFramePixels()));
        renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
        for(int id=0;id<LivingCount;id++) {
            const auto box=Envelope(id);
            const float scale=(std::min)(275.f/WorldContent::ProjectedWidth(box.x,box.y),
                150.f/WorldContent::ProjectedBuildingHeight(box.x,box.y,box.z));
            const float x=-480.f+320.f*(id%4),y=270.f-180.f*(id/4)-box.z*WorldContent::kVerticalPixelsPerMetre*scale*.5f;
            draw(id,x,y,scale,away);
        }
        renderer.EndFrame();glFinish();assert(renderer.ModelStats().models==LivingCount);
        assert(SaveFrameBitmap("../Release/living-model-gallery.bmp",ReadFramePixels()));
        // A tall and short building touch at their reservation edges. Shared
        // mesh depth must produce identical pixels in either submission order.
        const Point roots[2]={{0,6,0},{0,-11,0}};
        auto pair=[&](bool reverse,Point player,bool actor,int forcedActorOrder=0,bool machine=false) {
            renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
            renderer.SetWorldLight(DayLighting::At(14.f));
            const auto frame=CameraProjection::Fixed35();const float zoom=.27f;
            auto drawActor=[&]() {
                renderer.SetObjectScale(0,0,zoom);
                const float x=CameraProjection::Dot(player,frame.right)*WorldContent::kPixelsPerMetre;
                const float foot=CameraProjection::Dot(player,frame.up)*WorldContent::kPixelsPerMetre-420;
                if(machine) {
                    renderer.BeginActorDepth(foot,0.f);
                    renderer.DrawRect(x,foot+WorldContent::kNpcScreenHeight*.4f,WorldContent::kNpcScreenHeight*.6f,
                        WorldContent::kNpcScreenHeight*.8f,.46f,.51f,.48f);
                    renderer.EndActorDepth();
                } else renderer.DrawPlayerSprite(x,foot,WorldContent::kPlayerScreenHeight);
                renderer.ResetObjectScale();
            };
            bool actorDrawn=false;
            if(actor && forcedActorOrder==1) {drawActor();actorDrawn=true;}
            for(int i=0;i<2;i++) {
                const int index=reverse?1-i:i,id=index==0?1:0;const auto root=roots[index];
                if(actor && !actorDrawn && !forcedActorOrder && player.x+player.y>root.x+root.y) {drawActor();actorDrawn=true;}
                const float sx=CameraProjection::Dot(root,frame.right)*WorldContent::kPixelsPerMetre;
                const float sy=CameraProjection::Dot(root,frame.up)*WorldContent::kPixelsPerMetre-420;
                renderer.SetObjectScale(0,0,zoom);
                assert(renderer.DrawLivingModel(id,sx,sy,0,-1,{player.x-root.x,player.y-root.y,1.55f}));
                renderer.ResetObjectScale();
            }
            if(actor && !actorDrawn)drawActor();
            renderer.EndFrame();glFinish();assert(glGetError()==GL_NO_ERROR);return ReadFramePixels();
        };
        const auto forward=pair(false,away,false),reverse=pair(true,away,false);
        assert(forward==reverse);
        assert(SaveFrameBitmap("../Release/living-neighbors-depth.bmp",forward));
        const Point positions[]={{0,-18,0},{-15,6,0},{0,17,0},{15,6,0},{-10,16,0}};
        for(int side=0;side<5;side++) {
            const auto pixels=pair(false,positions[side],true);
            const auto first=pair(false,positions[side],true,1),last=pair(false,positions[side],true,2);
            assert(first==last && pixels==first);
            const auto empty=pair(false,positions[side],false);
            assert(pixels!=empty);
            const auto machine=pair(false,positions[side],true,1,true);
            assert(machine!=empty && machine==pair(false,positions[side],true,2,true));
            const std::string path="../Release/living-neighbors-player-"+std::to_string(side)+".bmp";
            assert(SaveFrameBitmap(path.c_str(),pixels));
        }
        std::cout<<"PASS: 14 GPU models, exact mesh draw counts, modular filters, selective coverage, model and player depth independent of draw order at five sides\n";
    }
    static void CheckBackgroundWorldLock(Renderer& renderer) {
        constexpr int yardX=-373,yardY=-422;
        std::vector<Background::WorldTile> tiles;
        for(int dy=-3;dy<=3;++dy) for(int dx=-3;dx<=3;++dx) {
            const bool road=dy==0;
            Background::WorldTile tile={yardX+dx,yardY+dy,road,false,false,false,0,
                WorldContent::DevelopmentStage::Ruined};
            tile.detailedGround=true;
            tile.blockFloor=!road;
            tile.roadAlongX=road;
            tile.roadNeighbors=road?5u:0u;
            tiles.push_back(tile);
        }
        auto frame=[&](int originX,int originY) {
            const auto mesh=Background::BuildWorldBackground(tiles,originX,originY,3224230917u);
            CameraProjection::Camera view;
            view.pixelsPerMetre=38.f;
            view.center={float((yardX-originX)*4),float((yardY-originY)*4),0.f};
            renderer.BeginFrame(1.f);
            renderer.DrawWorldBackground(&mesh,view,14.f);
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        // Both origins use the same simplified mesh away from the detail radius.
        const auto initial=frame(yardX-12,yardY+16),rebased=frame(yardX+12,yardY-16);
        unsigned total=0,channels=0;
        for(int y=210;y<510;++y) for(int x=390;x<890;++x) {
            const size_t pixel=(size_t(y)*1280+x)*3;
            for(int c=0;c<3;++c) total+=std::abs(int(initial[pixel+c])-int(rebased[pixel+c]));
            channels+=3;
        }
        const float mean=float(total)/float(channels);
        std::cout<<"Background material camera-origin mean difference: "<<mean<<std::endl;
        assert(mean<1.f);
    }
    static void CheckExposedGroundLighting(Renderer& renderer) {
        constexpr int side=65,cameraX=10,cameraY=-7;
        const std::vector<unsigned char> grass(side*side*4,0);
        Background::RenderMesh scene;
        scene.groundLight=Background::BuildGroundLightField(32,{{0,0,3,3,12}});
        renderer.UploadWorldBackground(scene,cameraX*4.f,cameraY*4.f);
        renderer.SetLandCover(grass.data(),cameraX-side/2,cameraY-side/2,side,113u);
        const float plane[]={-640,-360,640,-360,640,360,-640,360};
        const float halfHeight=32.f*std::sin(35.f*3.14159265f/180.f);
        auto frame=[&](bool lighting) {
            renderer.BeginFrame(1.f);
            renderer.SetTerrainCamera(float(cameraX),float(cameraY),halfHeight);
            renderer.SetWorldLight(DayLighting::At(14.f));
            renderer.SetLandLighting(lighting);
            renderer.DrawLandCoverQuad(plane);
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        const auto plain=frame(false),shaded=frame(true);
        auto distanceAt=[&](int x,int y) {
            int difference=0;
            for(int dy=-3;dy<=3;++dy) for(int dx=-3;dx<=3;++dx) for(int c=0;c<3;++c) {
                const size_t channel=(size_t(y+dy)*1280+x+dx)*3+c;
                difference+=std::abs(int(plain[channel])-int(shaded[channel]));
            }
            return difference;
        };
        const int atFacade=distanceAt(640,332),outsideLight=distanceAt(1056,332+int(13.f*halfHeight));
        std::cout<<"Exposed grass building shadow pixels: "<<atFacade<<" near, "<<outsideLight<<" distant\n";
        assert(atFacade>147 && outsideLight==0 && plain==frame(false));
    }
    static void CheckLandCover(Renderer& renderer) {
        constexpr int side=65,first=-32;
        std::vector<unsigned char> weights(side*side*4,0);
        const float corners[]={-640.f,-360.f,640.f,-360.f,640.f,360.f,-640.f,360.f};
        const float halfTileHeight=32.f*std::sin(35.f*3.14159265f/180.f);
        auto frame=[&](float cameraX,float cameraY) {
            renderer.BeginFrame(2.f);
            renderer.SetTerrainCamera(cameraX,cameraY,halfTileHeight);
            renderer.SetWorldLight(DayLighting::At(14.f));
            renderer.DrawLandCoverQuad(corners);
            renderer.ResetWorldLight();
            renderer.EndFrame();glFinish();
            // The final composite has a screen-space grain and vignette.
            // Compare the actual surface before those screen-space effects.
            std::vector<unsigned char> pixels(1280*720*3);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,renderer.m_SceneFrameBuffer);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glReadPixels(0,0,1280,720,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
            glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
            assert(glGetError()==GL_NO_ERROR);
            return pixels;
        };
        auto upload=[&](int rockStartsAt) {
            for(int y=0;y<side;++y)
                for(int x=0;x<side;++x)
                    weights[(y*side+x)*4+1]=x+first>=rockStartsAt?255:0;
            renderer.SetLandCover(weights.data(),first,first,side,20260915u);
        };
        upload(first+side);
        const auto grass=frame(0.f,0.f);
        upload(first);
        const auto rock=frame(0.f,0.f);
        upload(1);
        const auto edge=frame(0.f,0.f);
        auto pixel=[&](float x,float y) {
            const int sx=640+int(std::floor((x-y)*32.f));
            const int sy=360+int(std::floor((x+y)*halfTileHeight-28.f));
            return (size_t(sy)*1280+sx)*3;
        };
        auto difference=[](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,size_t i) {
            return std::abs(int(a[i])-int(b[i]))+std::abs(int(a[i+1])-int(b[i+1]))+
                std::abs(int(a[i+2])-int(b[i+2]));
        };
        int mixedRows=0,grassSamples=0,rockSamples=0;
        for(int row=-24;row<=24;++row) {
            const float y=float(row)*.25f;
            if(difference(grass,edge,pixel(-8.f,y))<=6) ++grassSamples;
            if(difference(rock,edge,pixel(8.f,y))<=6) ++rockSamples;
            for(int col=-24;col<=28;++col) {
                const size_t i=pixel(float(col)*.125f,y);
                const int paletteDifference=difference(grass,rock,i);
                if(paletteDifference>24 && difference(grass,edge,i)<paletteDifference*.82f &&
                   difference(rock,edge,i)<paletteDifference*.82f) {++mixedRows;break;}
            }
        }
        const auto moved=frame(.25f,-.25f);
        size_t cameraError=0,samples=0;
        // Equal, opposite camera offsets translate by exactly 16 pixels horizontally.
        for(int y=160;y<560;y+=2) for(int x=250;x<1030;x+=2) {
            const size_t i=(size_t(y)*1280+x)*3;
            for(int channel=0;channel<3;++channel)
                cameraError+=std::abs(int(moved[i+channel])-int(edge[i+16*3+channel]));
            samples+=3;
        }
        const float meanCameraError=float(cameraError)/float(samples);
        const bool stable=frame(0.f,0.f)==edge;
        std::cout<<"Land-cover merge rows "<<mixedRows<<", grass/rock plateaus "<<grassSamples<<"/"<<rockSamples
            <<", camera mean byte difference "<<meanCameraError<<", fixed camera stable "<<stable<<std::endl;
        assert(grassSamples>=44 && rockSamples>=44 && mixedRows>=32);
        assert(meanCameraError<1.f && stable);
    }
    static void CheckPathLampLighting(Renderer& renderer) {
        std::vector<Background::WorldTile> paving;
        for(int y=-2;y<=2;++y) for(int x=-2;x<=2;++x) {
            Background::WorldTile tile={x,y,false,true,false,false,0,WorldContent::DevelopmentStage::Ruined};
            tile.detailedGround=true;
            paving.push_back(tile);
        }
        auto mesh=Background::BuildWorldBackground(paving,0,0,712383);
        CameraProjection::Camera view;
        view.pixelsPerMetre=32.f;
        auto render=[&](bool lamp) {
            mesh.groundLight=lamp?Background::BuildGroundLightField(5,{},{{0.f,0.f,1.f,0.f}}):Background::GroundLightField{};
            renderer.BeginFrame(1.f);
            renderer.SetWorldLight(DayLighting::At(22.f));
            renderer.DrawWorldBackground(&mesh,view,22.f,true);
            renderer.ResetWorldLight();
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        const auto dark=render(false);
        const auto lit=render(true);
        int warmPixels=0;
        for(int y=0;y<720;++y) for(int x=0;x<1280;++x) {
            const size_t i=(size_t(y)*1280+x)*3;
            const int blue=int(lit[i])-int(dark[i]);
            const int red=int(lit[i+2])-int(dark[i+2]);
            if(red>=8 && red>=blue+4) {
                assert(std::abs(x-640)<190 && std::abs(y-360)<190);
                ++warmPixels;
            }
        }
        assert(warmPixels>100 && render(false)==dark);
    }
    static void CheckGroundSpriteReflection(Renderer& renderer) {
        Background::WorldTile road={0,0,true,false,false,true,0,WorldContent::DevelopmentStage::Ruined};
        road.detailedGround=true;
        const auto mesh=Background::BuildWorldBackground({road},0,0,123);
        CameraProjection::Camera view;view.pixelsPerMetre=65.f;
        auto frame=[&](bool reflect,float x) {
            renderer.BeginFrame(1.f);
            renderer.SetWorldLight(DayLighting::At(14.f));
            renderer.DrawRect(0,0,1280,720,.2f,.2f,.2f,1.f);
            renderer.DrawWorldBackground(&mesh,view,14.f,true);
            if(reflect) renderer.DrawSprite(5,0,x,38.f,128.f,128.f,1.f,1.f,false,true);
            renderer.ResetWorldLight();
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        const auto unreflected=frame(false,0.f);
        assert(frame(true,0.f)!=unreflected);
        assert(frame(true,380.f)==unreflected);
    }
    static void CheckGroundReflectionMask(Renderer& renderer) {
        assert(renderer.m_WorldBackground);
        // A close gameplay view can be entirely paved. Frame the same uploaded
        // world mesh with a visible outer margin so both covered and uncovered
        // mask pixels remain part of this material-contract fixture.
        const auto& mesh=renderer.m_WorldBackground->SceneMesh();
        assert(!mesh.vertices.empty());
        const auto axes=CameraProjection::Fixed35();
        float minX=1.e30f,minY=1.e30f,minDepth=1.e30f,maxX=-1.e30f,maxY=-1.e30f,maxDepth=-1.e30f;
        for(const auto& vertex:mesh.vertices) {
            const float x=CameraProjection::Dot(vertex.position,axes.right);
            const float y=CameraProjection::Dot(vertex.position,axes.up);
            const float depth=CameraProjection::Dot(vertex.position,axes.eye);
            minX=(std::min)(minX,x);maxX=(std::max)(maxX,x);
            minY=(std::min)(minY,y);maxY=(std::max)(maxY,y);
            minDepth=(std::min)(minDepth,depth);maxDepth=(std::max)(maxDepth,depth);
        }
        assert(maxX>minX && maxY>minY);
        CameraProjection::Camera view;view.pixelsPerMetre=WorldContent::kPixelsPerMetre;
        view.center=CameraProjection::Add(CameraProjection::Scale(axes.right,(minX+maxX)*.5f),
            CameraProjection::Scale(axes.up,(minY+maxY)*.5f));
        view.center=CameraProjection::Add(view.center,CameraProjection::Scale(axes.eye,(minDepth+maxDepth)*.5f));
        view.zoom=(std::min)(1.f,(std::min)(1120.f/((maxX-minX)*view.pixelsPerMetre),
            560.f/((maxY-minY)*view.pixelsPerMetre)));
        const auto before=renderer.WorldBackgroundStats();
        renderer.BeginFrame(1.f);renderer.SetWorldLight(DayLighting::At(14.f));
        renderer.DrawWorldBackground(nullptr,view,14.f,true);
        renderer.EndFrame();glFinish();
        const auto after=renderer.WorldBackgroundStats();
        assert(before.sceneRevision==after.sceneRevision && before.geometryRevision==after.geometryRevision);
        const unsigned texture=renderer.m_WorldBackground->ReflectionTexture();
        assert(texture!=0);
        GLint binding=0,width=0,height=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
        glBindTexture(GL_TEXTURE_2D,texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
        assert(width==1280 && height==720);
        std::vector<unsigned char> mask(size_t(width)*height*4);
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,mask.data());
        glBindTexture(GL_TEXTURE_2D,unsigned(binding));
        int lowStrength=255,highStrength=0,lowRoughness=255,highRoughness=0;
        size_t reflective=0,uncovered=0;
        for(size_t i=0;i<mask.size();i+=4) {
            if(mask[i+3]==0) {++uncovered;continue;}
            if(mask[i]==0) continue;
            ++reflective;
            lowStrength=(std::min)(lowStrength,int(mask[i]));
            highStrength=(std::max)(highStrength,int(mask[i]));
            lowRoughness=(std::min)(lowRoughness,int(mask[i+1]));
            highRoughness=(std::max)(highRoughness,int(mask[i+1]));
        }
        assert(glGetError()==GL_NO_ERROR);
        std::cout<<"GROUND_REFLECTION_MASK reflective="<<reflective<<" uncovered="<<uncovered
            <<" strength="<<lowStrength<<','<<highStrength<<" roughness="<<lowRoughness<<','<<highRoughness
            <<" pixels_per_metre="<<view.pixelsPerMetre*view.zoom<<std::endl;
        assert(reflective>1000 && uncovered>1000);
        assert(highStrength>lowStrength && highRoughness>lowRoughness);
    }
    static void CheckFutureProps(Renderer& renderer) {
        assert(renderer.HasFutureProps());
        std::vector<std::vector<unsigned char>> variants;
        for(int kind=0;kind<4;++kind) for(int state=0;state<3;++state) {
            renderer.BeginFrame(0);renderer.ResetWorldLight();renderer.DrawRect(0,0,1280,720,.7f,.7f,.7f,1);
            renderer.DrawFutureProp(kind,state,0,-100,180,220);renderer.EndFrame();glFinish();
            std::vector<unsigned char> pixels(256*256*3);
            glReadBuffer(GL_BACK);glReadPixels(512,240,256,256,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
            assert(glGetError()==GL_NO_ERROR);
            int occupied=0;for(auto a:renderer.m_FuturePropMasks[kind*3+state]) if(a>24) ++occupied;
            assert(occupied>150 && occupied<4000);
            if(state>0) assert(pixels!=variants.back());variants.push_back(std::move(pixels));
        }
        std::cout<<"PASS: 12 isolated transparent future props render, each restoration variant differs"<<std::endl;
    }
    static void CheckPlayerShadow(Renderer& renderer) {
        renderer.SetPlayerAnimation(0,0,0);
        auto frame=[&](float hour,bool shadow) {
            renderer.BeginFrame(0);
            renderer.ResetWorldLight();renderer.DrawRect(0,0,500,300,.7f,.7f,.7f,1);
            renderer.SetWorldLight(DayLighting::At(hour));
            if(shadow) renderer.DrawPlayerShadow(0,0,WorldContent::kPlayerScreenHeight);
            renderer.ResetWorldLight();renderer.EndFrame();glFinish();
            std::vector<unsigned char> pixels(1280*720*3);
            glReadBuffer(GL_BACK);glReadPixels(0,0,1280,720,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
            assert(glGetError()==GL_NO_ERROR);return pixels;
        };
        const auto baseline=frame(12,false),morning=frame(9,true),afternoon=frame(15,true),night=frame(22,true);
        const float displayScale=WorldContent::kPixelsPerMetre/11.3137085f;
        const int contactDepth=int(std::ceil(4.f*displayScale));
        auto center=[&](const std::vector<unsigned char>& pixels) {
            double xSum=0;int count=0;
            for(int y=80;y<640;++y) for(int x=100;x<1180;++x) {
                if(std::abs(y-360)<=contactDepth) continue; // Exclude the stationary contact patch.
                const int index=(y*1280+x)*3;
                if(int(baseline[index])-int(pixels[index])>8) {xSum+=x-640;++count;}
            }
            return std::make_pair(count?xSum/count:0.,count);
        };
        const auto a=center(morning),b=center(afternoon),n=center(night);
        assert(a.second>6 && b.second>6 && a.first*b.first<0 && n.second==0);
        assert(std::abs(b.first)>2.f*displayScale && std::abs(b.first)<25.f*displayScale);
        const int foot=(360*1280+640)*3;
        assert(int(baseline[foot])-int(night[foot])>8);
        std::cout<<"PASS: animated player silhouette casts opposite morning/afternoon shadows; night retains foot contact only"<<std::endl;
    }
    static void CheckMetricActor(Renderer& renderer) {
        CameraProjection::Camera camera;
        camera.pixelsPerMetre=WorldContent::kPixelsPerMetre;
        const auto foot=camera.Project({0,0,0});
        const auto head=camera.Project({0,0,WorldContent::kPlayerHeightMetres});
        assert(std::abs(head.y-foot.y-WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres))<.0001f);
        assert(std::abs(PlayerMotion::WalkSpeed*WorldContent::kTileMetres-1.254f)<.001f);
        assert(std::abs(PlayerMotion::RunSpeed*WorldContent::kTileMetres-3.956f)<.001f);
        auto frame=[&](bool actor,int item=-1) {
            renderer.BeginFrame(0);
            renderer.ResetWorldLight();
            renderer.DrawRect(0,0,1280,720,.65f,.65f,.65f,1);
            if(actor) renderer.DrawPlayerSprite(0,0,WorldContent::kPlayerScreenHeight);
            if(item>=0) renderer.DrawSupply(item,0,0);
            renderer.EndFrame();glFinish();
            return ReadFramePixels();
        };
        renderer.SetPlayerAnimation(0,0,0);
        for(int level : {0,WorldContent::kStreetZoomLevel,WorldContent::kClosestZoomLevel}) {
            const float zoom=WorldContent::SceneZoom(1280,720,level);
            renderer.SetViewZoom(zoom);
            const auto blank=frame(false),body=frame(true);
            const float expected=WorldContent::kPlayerScreenHeight*zoom;
            auto bounds=[&](const std::vector<unsigned char>& pixels) {
                int bottom=720,top=-1,left=1280,right=-1;
                const int extent=int(std::ceil(expected));
                for(int y=360-extent;y<360+extent+6;++y)
                    for(int x=640-extent;x<640+extent;++x) {
                    const size_t index=(size_t(y)*1280+x)*3;
                    int difference=0;
                    for(int c=0;c<3;++c) difference+=std::abs(int(blank[index+c])-int(pixels[index+c]));
                    if(difference<45) continue;
                    bottom=(std::min)(bottom,y);top=(std::max)(top,y);
                    left=(std::min)(left,x);right=(std::max)(right,x);
                }
                return std::array<int,4>{{left,bottom,right,top}};
            };
            // A projected footprint extends below its ground origin and adds
            // depth to both dimensions. Measure the actual vertices, keeping
            // the two-pixel raster tolerance at every supported camera scale.
            for(int item:{ItemArt::Water,ItemArt::Ration,ItemArt::Crate,ItemArt::Chip}) {
                const auto& mesh=SupplyMesh::asset(item);
                const auto actual=bounds(frame(false,item));
                assert(actual[0]<=actual[2] && actual[1]<=actual[3]);
                CameraProjection::Camera view=camera;
                view.zoom=zoom;
                float minX=1280.f,minY=720.f,maxX=0.f,maxY=0.f;
                for(const auto& vertex:mesh.vertices) {
                    const auto p=view.Project({vertex.x,vertex.y,vertex.z});
                    minX=(std::min)(minX,640.f+p.x);maxX=(std::max)(maxX,640.f+p.x);
                    minY=(std::min)(minY,360.f+p.y);maxY=(std::max)(maxY,360.f+p.y);
                }
                const int width=actual[2]-actual[0]+1,height=actual[3]-actual[1]+1;
                std::cout<<"3D supply "<<item<<" zoom "<<zoom<<" raster "<<width<<"x"<<height
                    <<" projected "<<maxX-minX<<"x"<<maxY-minY<<std::endl;
                assert(std::abs(mesh.bounds.minimum.z)<.0001f);
                assert(std::abs(width-(maxX-minX))<=2 && std::abs(height-(maxY-minY))<=2);
                assert(std::abs(actual[0]-minX)<=2 && std::abs(actual[1]-minY)<=2);
                assert(std::abs(actual[2]+1-maxX)<=2 && std::abs(actual[3]+1-maxY)<=2);
            }
            const auto actor=bounds(body);
            const int left=actor[0],bottom=actor[1],right=actor[2],top=actor[3];
            const int rasterHeight=top-bottom+1;
            std::cout<<"Player raster bounds ["<<left<<","<<bottom<<"]–["<<right<<","<<top
                <<"], target "<<expected<<" px"<<std::endl;
            if(level==WorldContent::kStreetZoomLevel) assert(SaveFrameBitmap("../Release/hero-player-raster.bmp",body));
            // Animation sheets share a ground root and motion envelope. The standing
            // reference should occupy the projected adult height within raster precision.
            assert(rasterHeight>=int(std::floor(expected))-1 &&
                rasterHeight<=int(std::ceil(expected))+2);
            assert(right-left+1>2 && right-left+1<expected);
            assert(std::abs(bottom-360)<=2);
            assert(glGetError()==GL_NO_ERROR);
            std::cout<<"PASS: street-view actor billboard targets "<<expected
                <<" px, raster silhouette "<<rasterHeight<<" px, ground contact and metric movement\n";
        }
        renderer.SetViewZoom(1.f);
    }
    static GLint PhotoSlot(const Renderer& renderer,int logicalLayer) {
        const std::string name="u_PhotoSlots["+std::to_string(logicalLayer)+"]";
        const GLint location=glGetUniformLocation(renderer.m_SolidShader,name.c_str());
        assert(location>=0);
        GLint slot=-1;
        glGetUniformiv(renderer.m_SolidShader,location,&slot);
        return slot;
    }
    static void CheckSurfaces(Renderer& renderer) {
        glBindTexture(GL_TEXTURE_2D_ARRAY,renderer.m_PhotoTextureArray);
        GLint depth=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_DEPTH,&depth);
        // 14 world sheets, the contact shadow and the blank fallback. The
        // inventory-only icon sheet (legacy layer 52) must not be uploaded.
        assert(depth==16 && PhotoSlot(renderer,16)==depth-2 && PhotoSlot(renderer,52)==depth-1);
        assert(PhotoSlot(renderer,50)!=PhotoSlot(renderer,51));
        for(int ground:{50,51}) assert(PhotoSlot(renderer,ground)>=0 && PhotoSlot(renderer,ground)<depth-2);
        GLuint surfaceReadFbo=0;glGenFramebuffers(1,&surfaceReadFbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,surfaceReadFbo);
        std::vector<unsigned char> groundPixels(size_t(1024)*1024*4);
        for(int layer:{50,51}) {
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,renderer.m_PhotoTextureArray,0,PhotoSlot(renderer,layer));
            assert(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,groundPixels.data());
            assert(glGetError()==GL_NO_ERROR);
            for(size_t pixel=0;pixel<1024*1024;++pixel) assert(groundPixels[pixel*4+3]==255);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER,0);glDeleteFramebuffers(1,&surfaceReadFbo);
        const float points[]={-300,-180,300,-180,300,180,-300,180};
        const float uv[]={.008f,.008f,.492f,.008f,.492f,.492f,.008f,.492f};
        auto frame=[&](float time,bool water,float cameraX,float cameraY) {
            renderer.SetTerrainCamera(cameraX,cameraY);
            renderer.BeginFrame(time);
            renderer.SetWorldLight(DayLighting::At(14.f));
            if(water) renderer.DrawWaterQuad(points,WaterBody::River);
            else renderer.DrawTexturedQuad(points,uv,0);
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            std::vector<unsigned char> pixels(1280*720*3);
            glReadBuffer(GL_BACK);glReadPixels(0,0,1280,720,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
            return pixels;
        };
        const float riverY=WorldContent::RiverCenter(0.f);
        const auto first=frame(1.f,true,0.f,riverY),still=frame(1.f,true,0.f,riverY),moving=frame(5.f,true,0.f,riverY);
        assert(first==still);
        int changed=0;
        for(size_t i=0;i<first.size();++i) if(std::abs(int(first[i])-int(moving[i]))>3) ++changed;
        assert(changed>1000);
        // Opposite tile-axis offsets cancel vertical motion at the metric
        // camera and translate the world by exactly sixteen screen pixels.
        constexpr int driftPixels=16;
        const float cameraDelta=driftPixels/(2.f*WorldContent::kTileHalfWidthPixels);
        const auto before=frame(1.f,false,0.f,riverY),after=frame(1.f,false,cameraDelta,riverY-cameraDelta);
        long error=0;int samples=0;
        for(int y=330;y<390;++y) for(int x=590;x<690;++x) for(int channel=0;channel<3;++channel) {
            error+=std::abs(int(before[(y*1280+x)*3+channel])-int(after[(y*1280+x-driftPixels)*3+channel]));
            ++samples;
        }
        assert(float(error)/samples<4.f);
        std::cout<<"PASS: animated water, stable paused surface, camera-anchored scanned ground; changed channels "<<changed
            <<", river Y "<<riverY<<", horizontal drift "<<driftPixels<<", mean pixel error "<<float(error)/samples<<std::endl;
    }
    static void CheckResize(Renderer& renderer) {
        for(const auto& size:std::vector<std::pair<int,int>>{{1920,1080},{640,360},{1024,900},{1280,720}}) {
            renderer.Resize(size.first,size.second);
            glBindFramebuffer(GL_FRAMEBUFFER,renderer.m_SceneFrameBuffer);
            assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
            glBindTexture(GL_TEXTURE_2D,renderer.m_SceneTexture);
            GLint width=0,height=0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
            assert(width==size.first && height==size.second);
            renderer.BeginFrame(1.f);renderer.DrawRect(0,0,100,60,1,1,1,1);
            float minX=1,maxX=-1,minY=1,maxY=-1;
            for(const auto& t:renderer.m_Instances) {
                for(float x:{t.ax,t.bx,t.cx}) {minX=(std::min)(minX,x);maxX=(std::max)(maxX,x);}
                for(float y:{t.ay,t.by,t.cy}) {minY=(std::min)(minY,y);maxY=(std::max)(maxY,y);}
            }
            assert(std::abs((maxX-minX)*width*.5f-100)<.01f);
            assert(std::abs((maxY-minY)*height*.5f-60)<.01f);
            renderer.EndFrame();
            GLint viewport[4]={};glGetIntegerv(GL_VIEWPORT,viewport);
            assert(viewport[2]==width && viewport[3]==height);
        }
        renderer.Resize(0,0);assert(renderer.m_WindowSizeX==1280 && renderer.m_WindowSizeY==720);
    }
    static void Check(Renderer& renderer) {
        // A queued sprite keeps its blend when the next actor changes animation.
        // Compare with an explicit submission at each boundary, including a mixed batch.
        const auto actorBatch=[&](bool separate,bool drawActors) {
            const float left[]={-130,-70,-10,-70,-10,70,-130,70},right[]={-30,-70,90,-70,90,70,-30,70};
            const float uv[]={0,1,1,1,1,0,0,0};
            renderer.BeginFrame(2.f);
            renderer.DrawRect(0,0,320,200,.25f,.3f,.4f);
            if(separate) renderer.FlushBatch();
            renderer.SetPlayerAnimation(PlayerMotion::Walk,3,.17f);
            if(drawActors) renderer.DrawTexturedQuad(left,uv,1024+renderer.m_PlayerFrame);
            if(separate) renderer.FlushBatch();
            renderer.SetPlayerAnimation(PlayerMotion::Walk,5,.71f);
            if(drawActors) renderer.DrawTexturedQuad(right,uv,1024+renderer.m_PlayerFrame);
            renderer.EndFrame();
            return ReadFramePixels();
        };
        const auto split=actorBatch(true,true);
        assert(split!=actorBatch(false,false));
        assert(split==actorBatch(false,true));
        renderer.BeginActorDepth(0.f,0.f,1.f);
        glUseProgram(renderer.m_PostProcessShader);
        renderer.EndActorDepth();
        GLint actorDepth=-1;
        glGetUniformiv(renderer.m_SolidShader,glGetUniformLocation(renderer.m_SolidShader,"u_ActorDepth"),&actorDepth);
        assert(actorDepth==0 && glGetError()==GL_NO_ERROR);

        assert(renderer.HasPlayerAnimation());
        for(int i=0;i<Renderer::kPlayerLayerCount;++i) {
            assert(renderer.m_PlayerMasks[i].size()==4096);
            int visible=0;for(auto alpha:renderer.m_PlayerMasks[i]) if(alpha>48) ++visible;
            assert(visible>20);
        }
        for(int state=1;state<=2;++state) for(int direction=0;direction<8;++direction)
            assert(renderer.m_PlayerMasks[(state*8+direction)*Renderer::kPlayerFramesPerDirection]==
                renderer.m_PlayerMasks[direction*Renderer::kPlayerFramesPerDirection]);
        for(int state=1;state<=2;++state) for(int direction:{0,2,4,6}) {
            const int base=(state*8+direction)*Renderer::kPlayerFramesPerDirection;
            const auto& first=renderer.m_PlayerMasks[base+1];
            const auto& opposite=renderer.m_PlayerMasks[base+9];
            int changed=0,body=0;
            for(size_t i=0;i<first.size();++i) {
                const bool a=first[i]>48,b=opposite[i]>48;
                changed+=a!=b;body+=a||b;
            }
            assert(body>100 && changed*10>body);
        }
        std::cout<<"PASS: 408 player layers (three states x eight directions x seventeen slots) loaded"<<std::endl;
        // Transparent canvas and nearby characters cannot trigger silhouette coverage.
        auto oldMask=renderer.m_AlphaMasks[5][0];
        renderer.m_AlphaMasks[5][0].assign(4096,0);
        assert(!renderer.SpriteCoversPlayer(5,0,0,0,200,200,false,0,30));
        renderer.m_AlphaMasks[5][0].assign(4096,255);
        assert(renderer.SpriteCoversPlayer(5,0,0,0,200,200,false,0,30));
        assert(!renderer.SpriteCoversPlayer(5,0,0,0,200,200,false,400,30));
        renderer.m_AlphaMasks[5][0]=oldMask;
        renderer.DrawAddressSprite(12345,true,0,0,82,56);
        renderer.DrawAddressSprite(12345,true,0,0,82,56);
        assert(renderer.m_AddressSlots.size()==1);
        assert(renderer.m_Instances.size()==4); // One quad per complete numbered sign.
        renderer.BeginFrame(0.f);
        std::set<int> isolated;
        for(int layer:{5,7,8,11,12,13,23,35,36}) {
            const bool atlas=layer!=11 && layer!=12;
            for(int q=0;q<(atlas?4:1);++q) {
                const auto& r=renderer.m_SpriteBounds[layer][q];
                assert(r.valid && r.u0>=0 && r.v0>=0 && r.u1<=1 && r.v1<=1);
                assert(r.u0<r.u1 && r.v0<r.v1);
                if(atlas) {
                    assert(r.textureLayer>=Renderer::kSpriteLayerOffset && r.textureLayer<Renderer::kSpriteLayerOffset+Renderer::kSpriteCellCount);
                    assert(isolated.insert(r.textureLayer).second);
                } else assert(r.textureLayer==layer);
            }
        }
        assert(isolated.size()==Renderer::kSpriteCellCount);
        glBindTexture(GL_TEXTURE_2D_ARRAY,renderer.m_SpriteTextureArray);
        GLint layers=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_DEPTH,&layers);
        assert(layers==Renderer::kSpriteCellCount);
        auto checkObject=[](const unsigned char* rgba,int side,int index) {
            std::vector<unsigned char> visited(size_t(side)*side,0);
            int components=0;
            for(int cell=0;cell<side*side;++cell) {
                if(visited[cell] || rgba[size_t(cell)*4+3]<32) continue;
                ++components; visited[cell]=1;
                std::vector<int> queue(1,cell);
                for(size_t head=0;head<queue.size();++head) {
                    const int x=queue[head]%side,y=queue[head]/side;
                    for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                        const int nx=x+dx,ny=y+dy;
                        if(nx<0 || nx>=side || ny<0 || ny>=side) continue;
                        const int next=ny*side+nx;
                        if(visited[next] || rgba[size_t(next)*4+3]<32) continue;
                        visited[next]=1;queue.push_back(next);
                    }
                }
            }
            if(components!=1) std::cerr<<"Sprite index "<<index<<" side "<<side<<" components "<<components<<std::endl;
            assert(components==1);
        };
        // Read one texture layer at a time: whole-array readback can exhaust the
        // 32-bit test process after the dedicated player array is allocated.
        GLuint readFbo=0;glGenFramebuffers(1,&readFbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);
        auto readObject=[&](GLuint texture,int layer,int side) {
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,texture,0,layer);
            assert(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            std::vector<unsigned char> pixels(size_t(side)*side*4);
            glReadPixels(0,0,side,side,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
            assert(glGetError()==GL_NO_ERROR);
            checkObject(pixels.data(),side,layer);
        };
        for(int layer=0;layer<Renderer::kSpriteCellCount;++layer) readObject(renderer.m_SpriteTextureArray,layer,512);
        for(int layer:{11,12}) readObject(renderer.m_PhotoTextureArray,PhotoSlot(renderer,layer),1024);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,0);glDeleteFramebuffers(1,&readFbo);
        for(int layer:{2,3,4,6,9,10,14,15,18,24,25,26,27,28,29,30,31,32,33,34,37,38,39,40,41,42,43,44,45,46,47,48,49})
            for(const auto& region:renderer.m_SpriteBounds[layer])assert(!region.valid);
        std::cout<<"PASS: scenery sprites loaded; legacy building atlases absent"<<std::endl;
    }
    static void CheckLoop(Renderer& renderer) {
        auto capture=[&](int state,int direction,float phase) {
            renderer.BeginFrame(1.f);
            renderer.SetPlayerAnimation(state,direction,phase);
            const int base=(state*8+direction)*Renderer::kPlayerFramesPerDirection;
            if(phase>.9f) {
                assert(renderer.m_PlayerFrame==base+(state==0?15:16));
                assert(renderer.m_PlayerNextFrame==base+(state==0?0:1));
                assert(renderer.m_PlayerBlend>.99f);
            } else if(phase==0.f) {
                assert(renderer.m_PlayerFrame==base+(state==0?0:1));
                assert(renderer.m_PlayerNextFrame==base+(state==0?1:2));
                assert(renderer.m_PlayerBlend==0.f);
            }
            renderer.DrawPlayerSprite(0.f,-45.f,120.f);
            renderer.EndFrame();glFinish();
            std::vector<unsigned char> result(size_t(160)*160*3);
            glReadBuffer(GL_BACK);
            glReadPixels(560,290,160,160,GL_BGR,GL_UNSIGNED_BYTE,result.data());
            assert(glGetError()==GL_NO_ERROR);
            return result;
        };
        for(int state=0;state<3;++state) for(int direction=0;direction<8;++direction) {
            auto last=capture(state,direction,.9999f);
            auto first=capture(state,direction,0.f);
            unsigned long long delta=0;
            for(size_t i=0;i<last.size();++i)
                delta+=unsigned(std::abs(int(last[i])-int(first[i])));
            const double mean=double(delta)/last.size();
            if(mean>1.5) std::cerr<<"Player loop seam "<<state<<","<<direction<<" mean "<<mean<<"\n";
            assert(mean<=1.5);
        }
        std::cout<<"PASS: 24 loop seams are continuous on GPU"<<std::endl;
    }
};
struct WorldExplorationTests {
    static void CheckWeather(PrototypeWorld& w,Renderer& r,const char* preview) {
        using namespace DayLighting;
        const auto seed=w.GetWorldSeed();
        assert(WeatherAt(seed,0.f).rain==0.f);
        int days[4]{};
        bool snow=false,nightRain=false;
        float snowAt=0.f;
        float lastSunrise=CalendarAt(0.f).sunrise;
        for(int day=0;day<365;++day) {
            const auto season=CalendarAt(day*SecondsPerDay);
            ++days[season.season];
            assert(season.day==day+1 && season.year==1 && season.sunset-season.sunrise>=14.49f);
            assert(std::abs(season.sunrise-lastSunrise)<.02f);
            lastSunrise=season.sunrise;
            for(int hour=0;hour<24;++hour) {
                const auto sky=WeatherAt(seed,day*SecondsPerDay+hour*SecondsPerHour);
                if(sky.snow>.5f) {snow=true;snowAt=day*SecondsPerDay+hour*SecondsPerHour;}
                if(WithWeather(WorldHour(day*SecondsPerDay+hour*SecondsPerHour),sky).lamps>.9f && sky.rain>.25f) nightRain=true;
                assert(sky.snow>=0 && sky.rain+sky.snow<=1.0001f);
            }
        }
        assert(days[0]==92 && days[1]==92 && days[2]==91 && days[3]==90 && snow);
        assert(CalendarAt(365*SecondsPerDay).day==1 && CalendarAt(365*SecondsPerDay).year==2);
        w.m_WorldSeconds=DaysPerYear*SecondsPerDay;
        for(int frame=0;frame<1440;++frame) w.AdvanceClock(1.f/144.f);
        assert(w.m_WorldSeconds==DaysPerYear*SecondsPerDay+10.f);
        w.m_WorldSeconds=0.f;w.m_ClockRemainder=0.;
        float peak=0,peakAt=0;
        bool drying=false;
        for(int frame=0;frame<14400;++frame) {
            const float t=frame*.25f;
            const auto sky=WeatherAt(seed,t);
            const auto again=WeatherAt(seed,t);
            assert(sky.cloud>=0 && sky.cloud<=1 && sky.rain>=0 && sky.rain<=1);
            assert(sky.rain==again.rain && sky.wetness==again.wetness);
            assert(std::abs(sky.rain-WeatherAt(seed,t+.25f).rain)<.04f);
            if(sky.rain>peak && t<300.f) {peak=sky.rain;peakAt=t;}
            if(sky.rain==0.f && sky.wetness>.1f) drying=true;
        }
        std::cerr<<"Weather peak "<<peak<<" drying "<<drying<<" night "<<nightRain<<std::endl;
        assert(peak>.6f);
        assert(drying);
        assert(nightRain);
        auto sky=WeatherAt(seed,peakAt);
        const auto storm=WithWeather(14.f,sky);
        assert(storm.strength<At(14.f).strength && WithWeather(0.f,sky).lamps==1.f);
        r.SetViewZoom(1.f);
        auto frame=[&](float t,bool raining,bool inside) {
            r.BeginFrame(1.f);r.BeginPicking(&w,-1,0,false);
            r.DrawRect(0,0,float(captureWidth),float(captureHeight),.17f,.22f,.19f);
            const auto id=r.RegisterPick(Renderer::PickKind::Water,0,true);
            r.SetBatchPick(id);r.DrawRect(0,0,360,240,.15f,.29f,.30f);r.SetBatchPick(0);
            if(raining) r.DrawRain(sky,t);
            if(inside) {
                r.BeginInteriorLayer();
                r.SetBatchPick(id);r.DrawRect(0,0,360,240,.15f,.29f,.30f);r.SetBatchPick(0);
            }
            r.EndFrame();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        const auto dry=frame(peakAt,false,false);
        const auto ids=RendererAssetTests::PickPixels(r);
        const auto wet=frame(peakAt,true,false);
        assert(dry!=wet && wet!=frame(peakAt+.1f,true,false) && wet==frame(peakAt,true,false));
        assert(ids==RendererAssetTests::PickPixels(r));
        const auto sheltered=frame(peakAt,true,true);
        assert(sheltered!=wet && sheltered!=dry && ids==RendererAssetTests::PickPixels(r));
        for(size_t i=0;i<ids.size();++i) for(int ch=0;ch<3;++ch)
            assert(sheltered[i*3+ch]==(ids[i]?dry:wet)[i*3+ch]);
        const auto rainSky=sky;
        sky=WeatherAt(seed,snowAt);
        auto flakes=frame(snowAt,true,false);
        assert(flakes!=dry && flakes!=frame(snowAt+.2f,true,false) && ids==RendererAssetTests::PickPixels(r));
        sky=rainSky;
        // Hold clock, ambient light and wave phase fixed to isolate impacts.
        auto water=[&](float rain) {
            auto light=storm;light.rain=rain;
            r.SetViewZoom(3.f);
            r.SetTerrainCamera(WorldContent::kCoastWest-18.f,225.f);
            r.BeginFrame(2.f);r.SetWorldLight(light);
            const float plane[]={-640,-360,640,-360,640,360,-640,360};
            r.DrawWaterQuad(plane,WaterBody::World);
            r.EndFrame();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        const auto calm=water(0.f);
        assert(calm!=water(1.f) && calm==water(0.f));
        r.SetViewZoom(1.f);
        // Same camera, two times of day. Include CPU submission and wait for
        // GPU completion, skipping warm-up frames at each sun angle.
        for(float hourSample:{0.f,peakAt}) {
            w.m_WorldSeconds=hourSample;
            std::array<double,31> timings{};
            for(int i=-5;i<int(timings.size());++i) {
                const auto begin=std::chrono::steady_clock::now();
                w.Render(3.f+.016f*(i+5));glFinish();
                if(i>=0) timings[i]=std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-begin).count();
            }
            std::sort(timings.begin(),timings.end());
            std::cout<<"WEATHER rain="<<w.SoundScene().rain<<" median_ms="<<timings[15]
                <<" p95_ms="<<timings[29]<<"\n";
        }
        if(std::getenv("REASCEND_CAPTURE_HINTS")) {
            for(int day:{45,137,228,320,-1}) {
                w.m_WorldSeconds=day<0?snowAt:day*SecondsPerDay;
                w.Render(1.f);
                assert(SaveFrameBitmap(("../Release/season"+std::to_string(day)+".bmp").c_str(),ReadFramePixels()));
            }
        }
        w.m_WorldSeconds=peakAt;
        assert(w.SoundScene().rain==peak && !w.SoundScene().inside);
        w.Render(1.f);
        if(preview) assert(SaveFrameBitmap(preview,ReadFramePixels()));
        auto& shop=w.m_CityWorkshops.front();
        assert(shop.site>=0);
        w.m_Interior=w.HomeEntrance(shop.site);
        shop.stage=PrototypeWorld::WorkshopStage::Idle;
        assert(w.SoundScene().inside && !w.SoundScene().workshop);
        shop.stage=PrototypeWorld::WorkshopStage::Powered;
        assert(w.SoundScene().workshop && w.SoundScene().rain==peak);
        for(auto& city:w.m_CityWorkshops) {
            assert(city.site>=0);
            w.m_Interior=w.HomeEntrance(city.site);
            city.stage=PrototypeWorld::WorkshopStage::Powered;
            assert(w.SoundScene().workshop);
        }
        std::cout<<"PASS: stable weather, night rain, drying, lighting, protected picks and room, powered workshop ambience\n";
    }
    static void CheckStraightRoad(PrototypeWorld& w,Renderer& r)
    {
        r.SetViewZoom(1.15f);
        Position(w,-355.f,-609.f,w.ActiveChunkRadius());
        w.Render(.1f);
        assert(SaveFrameBitmap("../Release/road-straight.bmp",ReadFramePixels()));
        int counts[SupplyMesh::AssetCount]={};
        int center=-1,best=-1;
        const int stride=w.kWorldSide;
        for(int p=0;p<int(w.m_Streetscape.size());++p) {
            if(!w.m_Streetscape[p]) continue;
            const int id=SupplyMesh::StreetLamp+w.m_Streetscape[p]-1;
            assert(id<SupplyMesh::AssetCount);
            ++counts[id];
            if(id>=SupplyMesh::BayX) {
                assert(w.m_Traffic[p]&w.Curb);
                continue;
            }
            assert(!w.m_RoadClasses[p] && !w.m_AlleyLinks[p] && !w.m_SidewalkTiles[p]);
            assert(!w.m_BuildingFootprints[p] && !w.m_FacilityFootprints[p]);
            assert(!w.m_RailTiles[p] && !w.m_BackgroundCrossings[p]);
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                const int neighbor=p+dy*stride+dx;
                assert(!w.m_BuildingAccess[neighbor] && !w.m_FacilityAccess[neighbor]);
            }
            if(id!=SupplyMesh::StreetLamp) continue;
            int score=0;
            for(int y=-6;y<=6;++y) for(int x=-6;x<=6;++x)
                if(w.m_Streetscape[p+x+y*stride]) ++score;
            if(score>best) {best=score;center=p;}
        }
        for(int i=SupplyMesh::StreetLamp;i<SupplyMesh::AssetCount;++i) {
            std::cout<<"Street asset "<<i<<" count "<<counts[i]<<std::endl;
            assert(counts[i]>0);
        }
        assert(center>=0);
        r.SetViewZoom(1.45f);
        Position(w,float(center%stride-w.kWorldExtent),float(center/stride-w.kWorldExtent),w.ActiveChunkRadius());
        w.Render(.1f);
        assert(SaveFrameBitmap("../Release/urban-day.bmp",ReadFramePixels()));
        w.m_WorldSeconds=8*DayLighting::SecondsPerHour;
        w.Render(.1f);
        assert(SaveFrameBitmap("../Release/urban-night.bmp",ReadFramePixels()));
        w.m_WorldSeconds=0;
        assert(GlDiagnostics::Error("street fixtures")==GL_NO_ERROR);
    }
    static void CheckCar(PrototypeWorld& w,Renderer& r,const char* movie)
    {
        auto& car=w.m_Cars.front();
        w.m_Interior={};w.m_PlayerFloor=0;w.m_PlayerElevation=0;w.m_PlayerUsesBuildingSurface=false;
        // Also cover a multi-lane section; the first car often starts on
        // a narrow street with no same-direction lane separators.
        const PrototypeWorld::RoadPaintSegment* wide=nullptr;
        float nearest=1e9f;
        for(const auto& road:w.m_RoadPaintSegments) {
            if(road.lanes()<2 || road.nearJunction || road.crossingDirection || road.bridgeDeck) continue;
            const float d=std::hypot(road.x-car.X(),road.y-car.Y());
            if(d<nearest) {nearest=d;wide=&road;}
        }
        if(wide) {
            r.SetViewZoom(2.4f);
            Position(w,wide->x,wide->y,w.ActiveChunkRadius());
            w.Render(.1f);
            assert(SaveFrameBitmap("../Release/lane-wide.bmp",ReadFramePixels()));
        }
        // Inspect a wide approach ending at a narrower cross street.
        const int stride=w.kWorldSide;
        std::vector<unsigned char> widths(w.m_RoadClasses.size());
        for(const auto& s:w.m_RoadCorridors) {
            auto& width=widths[(s.y+w.kWorldExtent)*stride+s.x+w.kWorldExtent];
            width=(std::max)(int(width),s.halfWidth);
        }
        for(const auto& s:w.m_RoadCorridors) {
            const int at=(s.y+w.kWorldExtent)*stride+s.x+w.kWorldExtent;
            if(widths[at+1] || widths[at+stride] || widths[at-1]!=2 || widths[at-stride]!=1) continue;
            bool straight=true;
            for(int n=1;n<=6;++n) if(widths[at-n]!=2 || widths[at-n*stride]!=1) straight=false;
            if(!straight) continue;
            r.SetViewZoom(1.8f);
            Position(w,float(s.x),float(s.y),w.ActiveChunkRadius());
            w.Render(.1f);
            assert(SaveFrameBitmap("../Release/road-bend.bmp",ReadFramePixels()));
            break;
        }
        for(const auto& s:w.m_RoadCorridors) {
            const int at=(s.y+w.kWorldExtent)*stride+s.x+w.kWorldExtent;
            if(widths[at+stride] || !widths[at-1] || widths[at-1]!=widths[at+1] ||
               widths[at-stride]<=widths[at-1] || w.m_RoadClasses[at+(widths[at]+1)*stride]) continue;
            if(w.m_Terrain[at+widths[at-1]*stride]!=PrototypeWorld::Terrain::Road) continue;
            bool straight=true;
            for(int n=1;n<=6;++n) if(widths[at-n]!=widths[at-1] ||
                widths[at+n]!=widths[at-1] || widths[at-n*stride]!=widths[at-stride]) straight=false;
            if(!straight) continue;
            assert(!w.m_RoadClasses[at+widths[at-1]*stride]);
            r.SetViewZoom(2.4f);
            Position(w,float(s.x),float(s.y),w.ActiveChunkRadius());
            w.Render(.1f);
            assert(SaveFrameBitmap("../Release/road-tee.bmp",ReadFramePixels()));
            break;
        }
        r.SetViewZoom(5.f);
        for(float dx:{2.f,.5f}) {
            Position(w,car.X()+dx,car.Y(),w.ActiveChunkRadius());
            w.Render(.1f);
            const int p=int(RendererAssetTests::PickPixel(r,Renderer::PickKind::Transit,0));
            assert(p>=0 && p<captureWidth*captureHeight);
            w.InteractAt(((p%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom(),
                ((p/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom());
            assert(w.TransitOpen()==(dx<1.f));
        }
        if(movie) {
            GameSound::Mixer mixer;
            std::ofstream pcm(std::string(movie)+".pcm",std::ios::binary);
            std::int16_t samples[2*GameSound::Rate/30];
            int frame=0;
            auto capture=[&](int count) {
                while(count-->0) {
                    w.Render(w.WorldSeconds());
                    mixer.render(samples,GameSound::Rate/30,w.SoundScene(),w.TakeSoundEvents(),.86f);
                    pcm.write(reinterpret_cast<const char*>(samples),sizeof(samples));
                    assert(pcm.good() && SaveFrameBitmap((std::string(movie)+std::to_string(frame++)+".bmp").c_str(),ReadFramePixels()));
                }
            };
            capture(22);
            for(int row=0;row<PrototypeWorld::StreetMap::Rows;++row) {
                w.SelectTransit(row);
                if(w.TransitPlan().ready && w.m_TripRoute.size()>=12 && w.m_TripRoute.size()<60) break;
            }
            if(!w.TransitPlan().ready || w.m_TripRoute.size()>=60) {
                for(int i=0;i<int(w.m_StreetMap.places.size());++i) {
                    const auto& place=w.m_StreetMap.places[i];
                    const float distance=hypotf(place.x-car.X(),place.y-car.Y());
                    if(distance<8 || distance>28) continue;
                    w.PlanTrip(place);
                    if(w.TransitPlan().ready && w.m_TripRoute.size()<60) break;
                }
            }
            assert(w.TransitPlan().ready);
            capture(19);
            w.DepartTransit();assert(w.Riding());
            for(int n=0;n<540 && w.Riding();++n) {
                w.Update(1.f/30);
                capture(1);
            }
            assert(!w.Riding());
            capture(36);
            std::cout<<"PASS: transit audio frames "<<frame<<std::endl;
            return;
        }
        assert(SaveFrameBitmap("../Release/car41.bmp",ReadFramePixels()));
        for(int row=0;row<PrototypeWorld::StreetMap::Rows && !w.TransitPlan().ready;++row) w.SelectTransit(row);
        assert(w.TransitPlan().ready);
        w.DepartTransit();w.Update(.20f);w.Render(.2f);
        assert(w.Riding() && glGetError()==GL_NO_ERROR);
        assert(SaveFrameBitmap("../Release/ride41.bmp",ReadFramePixels()));
        const float phase=car.wheelAngle;
        assert(phase>0.f);
        car.wheelAngle=phase+1.05f;
        w.Render(.2f);
        assert(SaveFrameBitmap("../Release/wheel-phase.bmp",ReadFramePixels()));
        car.wheelAngle=phase;
        // Capture the same occupied car with its indicators lit and dark.
        for(int step=0;step<800 && w.Riding();++step) {
            if(w.TransitSignal(car) && fmodf(w.WorldSeconds(),.66f)<.36f) {
                w.Render(.05f);
                assert(glGetError()==GL_NO_ERROR);
                assert(SaveFrameBitmap("../Release/turn-lit.bmp",ReadFramePixels()));
                const float seconds=w.m_WorldSeconds;
                w.m_WorldSeconds+=.50f-fmodf(seconds,.66f);
                w.Render(.05f);
                assert(SaveFrameBitmap("../Release/turn-dark.bmp",ReadFramePixels()));
                w.m_WorldSeconds=seconds;
                break;
            }
            w.Update(.05f);
        }
        std::cout<<"PASS: vehicle mesh reach, boarding, driving and camera"<<std::endl;
    }
    static void CheckResidents(PrototypeWorld& w,Renderer& r,const char* preview) {
        using Kind=Renderer::PickKind;
        BackpackMotion::Visual noPack;
        noPack.worn=false;
        r.SetViewZoom(11.f);
        std::vector<unsigned char> previous;
        for(int i=0;i<6;++i) {
            r.BeginFrame(1.f);r.BeginPicking(&w,-1,0,false);
            const auto tag=r.RegisterPick(Kind::Resident,i,true);
            r.SetClothing(4+i,0,false,tag);
            assert(r.DrawPlayerModel(0,-9,0,0,7,0.f,false,0,0.f,1.f,noPack));
            r.SetClothing(0,0,false);
            r.EndFrame();
            const auto ids=RendererAssetTests::PickPixels(r);
            assert(std::count(ids.begin(),ids.end(),tag)>500);
            assert(std::all_of(ids.begin(),ids.end(),[&](unsigned short p){return !p || p==tag;}));
            auto pixels=ReadFramePixels();
            assert(pixels!=previous && glGetError()==GL_NO_ERROR);
            previous.swap(pixels);
            if(i==0) for(int action:{3,4,8,9,10,11,12,13}) {
                r.BeginFrame(1.f);r.BeginPicking(&w,-1,0,false);
                r.SetGesture(action,.45f);
                r.SetClothing(4,0,false,r.RegisterPick(Kind::Resident,i,true));
                assert(r.DrawPlayerModel(0,-9,0,0,7,0.f,false,0,0.f,1.f,noPack));
                r.SetGesture(0,0.f);r.SetClothing(0,0,false);
                r.EndFrame();
                assert(RendererAssetTests::PickPixels(r)!=ids && ReadFramePixels()!=previous);
            }
        }
        if(preview) {
            r.BeginFrame(2.f);
            for(int i=0;i<6;++i) {
                r.SetClothing(4+i,0,false);
                r.SetGesture(i==4?3:i==2?4:0,.45f);
                assert(r.DrawPlayerModel((i-2.5f)*18.f,-9,0,i%2,7,i*.143f,false,0,0.f,1.f,noPack));
                r.SetGesture(0,0.f);
            }
            r.SetClothing(0,0,false);
            r.EndFrame();
            assert(SaveFrameBitmap(preview,ReadFramePixels()));
        }
        int index=-1;
        for(int i=0;i<int(w.m_Residents.size());++i) {
            auto& npc=w.m_Residents[i];
            if(!w.CanTalkToResident(i) || npc.interior.model>=0) continue;
            Position(w,npc.worldX-WorldContent::MetresToTiles(1.45f),npc.worldY,w.ActiveChunkRadius());
            if(!w.CanWalk(w.m_PlayerX,w.m_PlayerY) || !w.CanClickResident(i)) continue;
            index=i;break;
        }
        assert(index>=0);
        auto& npc=w.m_Residents[index];
        const float nearX=w.m_PlayerX;
        auto click=[&]() {
            w.Render(2.f);
            const int p=int(RendererAssetTests::PickPixel(r,Kind::Resident,index));
            assert(p<captureWidth*captureHeight);
            w.InteractAt(((p%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom(),
                ((p/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom());
        };
        Position(w,npc.worldX-WorldContent::MetresToTiles(4.f),npc.worldY,w.ActiveChunkRadius());
        r.SetViewZoom(1.12f);
        click();assert(w.m_ConversingResident<0);
        Position(w,nearX,npc.worldY,w.ActiveChunkRadius());
        r.SetViewZoom(3.f);
        w.OpenStreetMap();
        click();assert(!w.MapOpen() && w.m_ConversingResident==index && w.ResidentMenuOpen() && glGetError()==GL_NO_ERROR);
        w.DismissDialogue();
        npc.drinkingWater=1;npc.health=0;
        w.FinishResidentDeath(index,PrototypeWorld::Dehydration);
        const int body=int(w.m_Remains.size())-1;
        const auto capture=[&](const char* path) {
            if(std::getenv("REASCEND_CAPTURE_HINTS")) assert(SaveFrameBitmap(path,ReadFramePixels()));
        };
        w.m_WorldSeconds+=.54f;
        w.Render(2.f);
        capture("../Release/collapse.bmp");
        assert(glGetError()==GL_NO_ERROR);
        w.m_WorldSeconds+=4.f;
        w.Render(2.f);
        assert(body>=0 && RendererAssetTests::PickPixel(r,Kind::Memorial,body)<captureWidth*captureHeight);
        assert(RendererAssetTests::PickPixel(r,Kind::EstateBag,body)<captureWidth*captureHeight);
        capture("../Release/shroud.bmp");
        const int water=w.m_Resources[ItemArt::Water];
        Position(w,npc.worldX,npc.worldY,w.ActiveChunkRadius());
        w.ShowMemorial(true);
        assert(npc.interred && w.m_Remains[body].items[ItemArt::Water]==1);
        Position(w,nearX,npc.worldY,w.ActiveChunkRadius());
        w.Render(2.f);
        assert(RendererAssetTests::PickPixel(r,Kind::Memorial,body)<captureWidth*captureHeight);
        assert(RendererAssetTests::PickPixel(r,Kind::EstateBag,body)<captureWidth*captureHeight);
        capture("../Release/memorial.bmp");
        Position(w,npc.worldX,npc.worldY,w.ActiveChunkRadius());
        assert(w.RecoverRemains(body) && w.m_Resources[ItemArt::Water]==water+1);
        assert(!w.RecoverRemains(body) && w.m_Resources[ItemArt::Water]==water+1);
        assert(glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: six resident outfits, rig pick mask, distance detail and conversation range\n";
        const int owner=index==0?1:0;
        auto& host=w.m_Residents[owner];
        const auto& paths=w.RoutesForHome(host.home);
        w.m_Interior=host.interior=w.ResidentHomeEntrance(host);
        w.m_PlayerFloor=host.floor=0;
        w.m_PlayerUsesBuildingSurface=host.usesBuildingSurface=true;
        host.walking=host.running=false;
        for(bool seated:{true,false}) {
            const auto& route=seated?paths.sofa:paths.bed;
            assert(!route.steps.empty());
            const auto feet=route.steps.back();
            host.rest=seated?PrototypeWorld::ResidentRest::Sitting:PrototypeWorld::ResidentRest::Sleeping;
            host.worldX=feet.x;host.worldY=feet.y;host.elevation=w.m_PlayerElevation=feet.z;
            w.m_SceneGraph.FindActor(w.m_ResidentActors[owner])->SetPosition(feet.x,feet.y);
            Position(w,route.steps.front().x,route.steps.front().y,w.ActiveChunkRadius());
            w.m_CameraX=route.furniture.x;w.m_CameraY=route.furniture.y;
            r.SetViewZoom(7.f);
            w.Render(0.f);
            capture(seated?"../Release/seated39.bmp":"../Release/asleep39.bmp");
            assert(RendererAssetTests::PickPixel(r,Kind::Resident,owner)<captureWidth*captureHeight);
            assert(glGetError()==GL_NO_ERROR);
        }
        std::cout<<"PASS: seated and sleeping resident at actual home furniture"<<std::endl;
    }
    static void CheckGuards(PrototypeWorld& w,Renderer& r,const char* preview) {
        using Kind=Renderer::PickKind;
        const float metre=WorldContent::kPixelsPerMetre;
        const float zoom=captureWidth/(7.f*metre);
        r.SetViewZoom(zoom);
        const GuardMesh::Motion states[]={
            {0,0,0,0,0,0,true,false,false}, {1,.3f,0,0,0,0,false,false,false},
            {2,.6f,.86f,0,0,0,true,true,false}, {2.2f,.6f,1,0,0,0,true,true,false},
            {3,.6f,0,0,.5f,0,true,false,false}, {4,.6f,0,0,0,.45f,true,false,false},
            {5,.6f,0,0,0,1,true,false,false}, {6,.6f,0,0,0,1,true,false,true}
        };
        std::vector<unsigned short> previous;
        for(const auto& state:states) {
            r.BeginFrame(state.seconds);r.BeginPicking(&w,-1,0,false);
            r.DrawGuard(0,-.74f*metre,0,false,GuardMesh::animate(state),r.RegisterPick(Kind::Wreck,0,true));
            r.EndFrame();
            auto pixels=RendererAssetTests::PickPixels(r);
            assert(glGetError()==GL_NO_ERROR);
            assert(std::count_if(pixels.begin(),pixels.end(),[](unsigned short n){return n!=0;})>10000);
            assert(previous!=pixels);
            previous.swap(pixels);
        }
        if(preview) {
            r.SetViewZoom(captureWidth/(9.f*metre));
            r.BeginFrame(5.f);
            for(int i=0;i<8;++i)
                r.DrawGuard((i%4-1.5f)*2.2f*metre,(i<4?.4f:-1.88f)*metre,0,i%2!=0,GuardMesh::animate(states[i]),0,i==2 || i==5);
            r.EndFrame();
            assert(SaveFrameBitmap(preview,ReadFramePixels()));
        }
        r.SetViewZoom(3.f);
        w.m_Resources.fill(0);
        int index=-1;
        for(int i=0;i<int(w.m_Guards.size());++i) {
            auto& g=w.m_Guards[i];
            const auto pos=g.Position();
            g.disabled=true;g.health=0;
            Position(w,pos[0]-WorldContent::MetresToTiles(1.12f),pos[1],w.ActiveChunkRadius());
            if(w.CanSalvage(i)) {index=i;break;}
            g.disabled=false;g.health=100;
        }
        assert(index>=0);
        auto& g=w.m_Guards[index];
        // Capture the same world and camera through the complete hit sequence.
        const auto pos=g.Position();
        if(preview && std::string(preview).find("guard-film")!=std::string::npos) {
            using Attack=PrototypeWorld::GuardAttack;
            using State=PrototypeWorld::GuardState;
            g.disabled=false;g.health=100;
            GameSound::Mixer mixer;
            std::ofstream audio(std::string(preview)+".pcm",std::ios::binary);
            std::int16_t samples[2*GameSound::Rate/30];
            int frame=0;
            for(auto kind:{Attack::Pulse,Attack::Laser,Attack::Drop}) {
                const float gap=kind==Attack::Pulse?.68f:1.32f;
                const auto it=std::find_if(w.m_Guards.begin(),w.m_Guards.end(),[&](const auto& bot){
                    if(bot.Attack()!=kind) return false;
                    auto p=bot.Position();
                    for(int i=1;i<=12;++i) if(!w.CanWalk(p[0]-gap*i/12,p[1])) return false;
                    return true;
                });
                assert(it!=w.m_Guards.end());
                auto& bot=*it;
                const auto p=bot.Position();
                Position(w,p[0]-gap,p[1],w.ActiveChunkRadius());
                r.SetViewZoom(6.f);
                w.m_CameraX=p[0]-gap*.5f-.19f;w.m_CameraY=p[1]-.19f;
                bot.state=State::Warning;bot.timer=.45f;bot.target=PrototypeWorld::PlayerTarget;
                const float hp=w.m_Health;
                w.TakeSoundEvents();
                for(int n=0;n<87;++n,++frame) {
                    w.m_WorldSeconds+=1.f/30;
                    w.UpdateSupplyGuard(bot,1.f/30);
                    w.Render(w.m_WorldSeconds);
                    mixer.render(samples,GameSound::Rate/30,{},w.TakeSoundEvents(),.8f);
                    audio.write(reinterpret_cast<const char*>(samples),sizeof(samples));
                    assert(SaveFrameBitmap((std::string(preview)+std::to_string(frame)+".bmp").c_str(),ReadFramePixels()));
                }
                assert(bot.state==State::Recovering && fabsf(hp-w.m_Health-bot.Damage())<.001f);
            }
            return;
        }
        if(preview && std::string(preview).find("combat-film")!=std::string::npos) {
            Position(w,pos[0]-1.18f,pos[1],w.ActiveChunkRadius());
            r.SetViewZoom(8.f);
            w.m_CameraX=pos[0]-.815f;w.m_CameraY=pos[1]-.225f;
            g.disabled=false;g.health=88;
            w.m_Weapons.hasGun=true;
            w.m_Weapons.ammo=2;w.m_Weapons.reserve=6;
            GameSound::Mixer mixer;
            std::ofstream audio(std::string(preview)+".pcm",std::ios::binary);
            std::int16_t samples[2*GameSound::Rate/30];
            w.TakeSoundEvents();
            if(std::string(preview).find("actions")!=std::string::npos) {
                w.m_Thirst=20;w.m_Satiety=10;
                r.SetViewZoom(11.f);
                w.m_CameraX=w.m_PlayerX-.22f;w.m_CameraY=w.m_PlayerY-.22f;
                for(int frame=0;frame<168;++frame) {
                    w.m_WorldSeconds+=1.f/30;
                    if(frame%42==0) {
                        const int items[]={ItemArt::Water,ItemArt::Carrot,ItemArt::Soup,ItemArt::Ration};
                        const int item=items[frame/42];
                        w.m_Resources[item]=1;
                        if(item==ItemArt::Water || item==ItemArt::Ration) w.UseLootSupply(item);
                        else w.TryHouseholdItem(item);
                        assert(!w.m_Resources[item]);
                        w.DismissDialogue();
                    }
                    w.Render(w.m_WorldSeconds);
                    mixer.render(samples,GameSound::Rate/30,{},w.TakeSoundEvents(),.8f);
                    audio.write(reinterpret_cast<const char*>(samples),sizeof(samples));
                    assert(SaveFrameBitmap((std::string(preview)+std::to_string(frame)+".bmp").c_str(),ReadFramePixels()));
                }
                return;
            }
            for(int frame=0;frame<315;++frame) {
                w.m_WorldSeconds+=1.f/30;
                if(g.disabled || g.impactRemaining>0) w.UpdateSupplyGuard(g,1.f/30);
                float x,y;
                w.ActorWorldToScreen(w.m_PlayerX,w.m_PlayerY,&x,&y,true);
                if(frame==0) assert(w.SelectCombat());
                w.AdvanceReload(1.f/30);
                if(frame==80) assert(w.m_Weapons.reloading && !w.m_Weapons.ammo);
                if(frame==110) assert(!w.m_Weapons.reloading && w.m_Weapons.ammo==6);
                if(frame==171) w.EndCombat();
                if(frame>=215 && frame<=260) {
                    const float f=(frame-215)/45.f;
                    w.m_PlayerX=pos[0]-1.18f+.90f*f;
                    w.SyncSceneActors();
                    w.m_SceneGraph.Cull(w.m_PlayerX,w.m_PlayerY,16,w.ActiveChunkRadius());
                    w.m_PlayerMoving=frame<260;
                    w.m_PlayerPoseSpeed=w.m_PlayerMoving?1.f:0.f;
                    w.m_PlayerGaitPhase=fmodf(2.f*f,1.f);
                }
                if(frame==275) {
                    const int pixel=RendererAssetTests::PickPixel(r,Kind::Wreck,index);
                    assert(pixel<captureWidth*captureHeight);
                    const float sx=((pixel%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom();
                    const float sy=((pixel/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom();
                    w.InteractAt(sx,sy);
                    w.InteractAt(sx,sy);
                }
                w.PointCombat(x+WorldContent::kTileHalfWidthPixels,
                    y+WorldContent::ProjectedHeight(.9f)+WorldContent::kTileHalfHeightPixels,
                    frame==21 || frame==50 || frame==123 || frame==157);
                w.Render(w.m_WorldSeconds);
                mixer.render(samples,GameSound::Rate/30,{},w.TakeSoundEvents(),.8f);
                audio.write(reinterpret_cast<const char*>(samples),sizeof(samples));
                assert(audio.good());
                assert(SaveFrameBitmap((std::string(preview)+std::to_string(frame)+".bmp").c_str(),ReadFramePixels()));
            }
            assert(g.disabled && g.salvaged && w.m_Resources[ItemArt::MachinePart]==1);
            return;
        }
        const float nearX=w.m_PlayerX;
        for(float gap:{1.5f,1.f,.5f,.28f}) {
            Position(w,pos[0]-gap,pos[1],w.ActiveChunkRadius());
            g.disabled=false;g.health=44;
            w.m_Weapons.hasGun=true;w.m_Weapons.ammo=2;
            float x,y;
            w.ActorWorldToScreen(w.m_PlayerX,w.m_PlayerY,&x,&y,true);
            assert(w.AimAt(x+WorldContent::kTileHalfWidthPixels,
                y+WorldContent::ProjectedHeight(.9f)+WorldContent::kTileHalfHeightPixels,true));
            if(w.TraceAttack().guard==index) break;
        }
        assert(w.TraceAttack().guard==index);
        auto capture=[&](const char* suffix) {
            w.Render(w.m_WorldSeconds);
            assert(glGetError()==GL_NO_ERROR);
            if(preview) assert(SaveFrameBitmap((std::string(preview)+suffix).c_str(),ReadFramePixels()));
        };
        capture(".aim.bmp");
        w.RangedAttack();
        assert(!g.disabled && w.m_Attack.guard==index && w.m_Weapons.ammo==1);
        w.m_WorldSeconds+=.08f;w.UpdateSupplyGuard(g,.08f);
        capture(".stagger.bmp");
        w.m_WorldSeconds+=.7f;w.UpdateSupplyGuard(g,.7f);
        w.RangedAttack();
        assert(g.disabled && w.m_Weapons.ammo==0);
        w.m_WorldSeconds+=.07f;w.UpdateSupplyGuard(g,.07f);
        capture(".hit.bmp");
        w.m_WorldSeconds+=.48f;w.UpdateSupplyGuard(g,.48f);
        capture(".collapse.bmp");
        w.m_WorldSeconds+=.8f;w.UpdateSupplyGuard(g,.8f);
        Position(w,nearX,pos[1],w.ActiveChunkRadius());
        auto visible=[&]() {w.Render(1.f);return int(RendererAssetTests::PickPixel(r,Kind::Wreck,index));};
        g.collapseRemaining=.8f;
        assert(visible()==captureWidth*captureHeight);
        g.collapseRemaining=0;
        const int pixel=visible();
        assert(pixel<captureWidth*captureHeight);
        const float x=((pixel%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom();
        const float y=((pixel/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom();
        w.m_PlayerX-=WorldContent::MetresToTiles(1.f);
        w.InteractAt(x,y);
        assert(!g.salvaged);
        w.m_PlayerX+=WorldContent::MetresToTiles(1.f);
        w.InteractAt(x,y);w.InteractAt(x,y);
        assert(g.salvaged && w.m_Resources[ItemArt::Scrap]==1 && w.m_Resources[ItemArt::MachinePart]==1);
        assert(visible()==captureWidth*captureHeight && glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: guard rig, collapse, exact wreck selection, reach and single salvage\n";
    }
    static void CheckNightHome(PrototypeWorld& w,Renderer& r,const char* prefix) {
        w.StartAtHome();
        assert(w.StarterItemsVisible());
        w.m_WorldSeconds=(23.f-DayLighting::WorldStartHour)*DayLighting::SecondsPerHour;
        w.m_Resources[ItemArt::Flashlight]=1;w.m_FlashlightCharge=80.f;
        w.m_FlashlightOn=false;
        w.Render(0.f);
        auto before=ReadFramePixels();
        w.m_FlashlightOn=true;
        bool blocked=false;
        for(int f=0;f<8;++f) {
            w.m_PlayerFacing=f;
            w.m_PlayerYaw=PlayerMotion::FacingAngle(f);
            w.Render(0.f);
            const auto hand=r.BeamHand();
            assert(hand.z>.4f && hand.z<1.95f && std::hypot(hand.x,hand.y)<1.3f);
            for(int i=0;i<17;++i) {
                assert(r.BeamLimits()[i]>0.f && r.BeamLimits()[i]<=8.f);
                blocked|=r.BeamLimits()[i]<7.5f;
            }
            if(f==0 || f==4) {
                const auto frame=ReadFramePixels();
                assert(frame!=before);
                if(prefix) assert(SaveFrameBitmap((std::string(prefix)+std::to_string(f)+".bmp").c_str(),frame));
            }
        }
        assert(blocked && glGetError()==GL_NO_ERROR);
        w.ToggleSleep();
        assert(w.IsSleeping() && !w.LightOn());
        w.Render(0.f);
        auto asleep=ReadFramePixels();
        if(prefix) assert(SaveFrameBitmap((std::string(prefix)+"rest.bmp").c_str(),asleep));
        w.ToggleSleep();
        w.Render(0.f);
        assert(!w.IsSleeping() && ReadFramePixels()!=asleep);
        if(prefix) {
            w.m_WorldSeconds=0.f;w.m_FlashlightOn=false;
            w.Render(0.f);
            for(int i=0;i<int(w.m_Loot.size());++i) {
                const auto at=RendererAssetTests::PickPixel(r,Renderer::PickKind::Ground,i);
                if(at>=size_t(captureWidth*captureHeight)) continue;
                r.SetPointer((at%captureWidth+.5)/captureWidth,1.-(at/captureWidth+.5)/captureHeight);
                w.Render(0.f);
                assert(r.FocusedLoot(&w,w.HomeAddress(w.m_Interior),0).index==i);
                assert(SaveFrameBitmap((std::string(prefix)+"pantry.bmp").c_str(),ReadFramePixels()));
                r.SetPointer(-1,-1);
                break;
            }
        }
        std::cout<<"PASS: starting home, lamp attached and beam occluded by room geometry"<<std::endl;
        const auto& room=w.RoomDecorations();
        auto fridge=std::find_if(room.begin(),room.end(),[](const auto& d){return d.asset==SupplyMesh::Fridge;});
        assert(fridge!=room.end());
        const int index=int(fridge-room.begin());
        auto clickFridge=[&] {
            w.SyncSceneActors();
            w.Render(1.f);
            const int pixel=int(RendererAssetTests::PickPixel(r,Renderer::PickKind::Furniture,index));
            assert(pixel>=0 && pixel<captureWidth*captureHeight);
            w.InteractAt((pixel%captureWidth+.5f-captureWidth*.5f)/r.ViewZoom(),
                         (pixel/captureWidth+.5f-captureHeight*.5f)/r.ViewZoom());
        };
        w.DismissDialogue();
        if(!w.CanReachFurniture(index,1.5f)) {
            clickFridge();
            assert(!w.StorageOpen());
            w.DismissDialogue();
        }
        w.m_PlayerX=fridge->x+WorldContent::MetresToTiles(.9f);
        w.m_PlayerY=fridge->y;w.m_PlayerElevation=fridge->z;
        assert(w.CanReachFurniture(index,1.5f));
        clickFridge();
        assert(w.StorageOpen() && w.m_OpenBox.second==index);
        w.DismissDialogue();
        for(auto& f:w.m_Facilities)
            if(f.type==int(WorldContent::FacilityType::IntegratedPowerFacility)) f.powerRestored=true;
        assert(w.FridgePowered());
        clickFridge();
        assert(w.StorageOpen() && w.m_OpenBox.second==index && glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: fridge pixel picking, reach and powered mesh"<<std::endl;
    }
    static void CheckWorldClicks(PrototypeWorld& w,Renderer& r) {
        using Kind=Renderer::PickKind;
        // Locate two unobstructed points on an actual indoor floor.
        bool ready=false;
        for(int site=0;site<int(w.m_Facilities.size()) && !ready;++site) {
            if(w.m_Facilities[site].type!=5) continue;
            w.m_Interior=w.HomeEntrance(site);
            w.m_PlayerFloor=0;
            if(w.SupplyKey()<0) continue;
            const auto* layout=BuildingInterior::Get(w.m_Interior.model);
            if(!layout) continue;
            w.PrepareRoom();
            w.m_Decor.clear();
            for(int i=-12;i<=12 && !ready;++i) for(int j=-12;j<=12 && !ready;++j) {
                float z;int floor;
                if(!layout->TryMove(float(i),float(j),layout->entry.z,z,0.f,&floor) || floor!=0) continue;
                w.m_PlayerX=w.m_Interior.x+WorldContent::MetresToTiles(float(i));
                w.m_PlayerY=w.m_Interior.y+WorldContent::MetresToTiles(float(j));
                w.m_PlayerElevation=z;w.m_PlayerUsesBuildingSurface=true;
                w.m_SupplyCache.clear();
                for(float dx:{-.8f,1.15f}) {
                    const float x=w.m_PlayerX+WorldContent::MetresToTiles(dx);
                    w.m_SupplyCache.push_back({{i+dx,float(j),z},x,w.m_PlayerY,
                        dx<0?ItemArt::Water:ItemArt::Ration});
                }
                ready=w.NearbySupply()==0 && w.CanClickSupply(1);
            }
        }
        assert(ready);
        w.m_Resources.fill(0);
        w.SyncSceneActors();
        r.SetViewZoom(3.f);
        w.Render(1.f);
        assert(glGetError()==GL_NO_ERROR);
        const int pixel=int(RendererAssetTests::PickPixel(r,Kind::Supply,1));
        assert(pixel<captureWidth*captureHeight);
        const float x=((pixel%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom();
        const float y=((pixel/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom();
        const auto pick=[&] { w.InteractAt(x,y); };
        assert(r.NearLootItem()==ItemArt::Water && w.RenderedPrompt().find(ItemArt::Name(ItemArt::Water))!=std::wstring::npos);
        const auto nearbyPixels=ReadFramePixels();
        const auto hover=[&] {
            const auto at=RendererAssetTests::PickPixel(r,Kind::Supply,1);
            assert(at<size_t(captureWidth*captureHeight));
            r.SetPointer((at%captureWidth+.5)/captureWidth,1.-(at/captureWidth+.5)/captureHeight);
            w.Render(1.f);
            const auto selected=r.FocusedLoot(&w,w.HomeAddress(w.m_Interior),0);
            assert(selected.kind==Kind::Supply && selected.index==1);
            assert(r.FocusedLoot(&w,w.HomeAddress(w.m_Interior),1).kind==Kind::Empty);
        };
        hover();
        const auto hovered=ReadFramePixels();
        assert(hovered!=nearbyPixels && glGetError()==GL_NO_ERROR);
        if(std::getenv("REASCEND_CAPTURE_HINTS")) {
            assert(SaveFrameBitmap("../Release/nearloot.bmp",nearbyPixels));
            assert(SaveFrameBitmap("../Release/hoverloot.bmp",hovered));
        }
        r.SetPointer(-1,-1);
        w.InteractAt(-r.ViewWidth()*.48f,-r.ViewHeight()*.48f);
        assert(w.ResourceLoad()==0);
        w.m_PlayerFloor=1;
        w.OpenCrafting();
        assert(w.CraftingOpen());pick();
        assert(!w.ResourceLoad() && !w.CraftingOpen());
        w.m_PlayerFloor=0;
        assert(w.ResourceLoad()==0);
        // A is still nearby, B is now too far away. Never substitute A.
        const float saved=w.m_PlayerX;
        w.m_PlayerX-=WorldContent::MetresToTiles(.4f);
        assert(w.NearbySupply()==0 && !w.CanClickSupply(1));
        pick();assert(w.ResourceLoad()==0);
        w.Render(1.f);hover();
        w.CollectFocusedLoot();
        assert(w.ResourceLoad()==0);
        if(std::getenv("REASCEND_CAPTURE_HINTS")) assert(SaveFrameBitmap("../Release/farloot.bmp",ReadFramePixels()));
        w.m_PlayerX=saved;
        w.ShowResources();
        assert(w.BagOpen());
        w.Render(1.f);hover();
        pick();
        assert(!w.BagOpen());
        r.SetPointer(-1,-1);
        std::cout<<"PASS: proximity key, hovered item priority, out-of-range F denial and direct pickup with inventory open\\n";
        assert(w.m_Resources[ItemArt::Ration]==1 && !w.m_Resources[ItemArt::Water]);
        pick();assert(w.ResourceLoad()==1);
        w.Render(2.f);
        assert(RendererAssetTests::PickPixel(r,Kind::Supply,1)==size_t(captureWidth*captureHeight));
        w.CollectFocusedLoot();
        assert(w.m_Resources[ItemArt::Water]==1 && w.m_Resources[ItemArt::Ration]==1);
        w.m_Resources[ItemArt::Water]=0;
        assert(glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: exact indoor target despite nearer pickup, range, wrong floor, duplicate click and removal\n";
        w.m_Interior={};w.m_PlayerFloor=0;w.m_PlayerElevation=0;w.m_PlayerUsesBuildingSurface=false;
        w.m_Thirst=10.f;
        bool clicked=false;
        for(int i=0;i<int(w.m_NeighborhoodWater.size()) && !clicked;++i) {
            auto& outlet=w.m_NeighborhoodWater[i];
            const auto t=outlet.access;
            if(!outlet.placed || !w.CanWalk(t[0]+.31f,float(t[1]))) continue;
            w.m_CameraX=w.m_PlayerX=t[0]+.31f;
            w.m_CameraY=w.m_PlayerY=float(t[1]);
            if(w.ReachableOutlet(i)!=i) continue;
            w.SyncSceneActors();w.m_SceneGraph.Cull(w.m_CameraX,w.m_CameraY,16,w.ActiveChunkRadius());
            w.Render(3.f);
            const int tap=int(RendererAssetTests::PickPixel(r,Kind::Outlet,i));
            if(tap>=captureWidth*captureHeight) continue;
            assert(w.PumpGuide()[1].find(L"급수전")!=std::wstring::npos);
            const float tx=((tap%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom();
            const float ty=((tap/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom();
            w.m_PlayerX=t[0]+.4f;w.InteractAt(tx,ty);
            assert(!outlet.stock.resourceTaken && !w.m_Resources[ItemArt::Water]);
            w.m_PlayerX=t[0]+.31f;w.InteractAt(tx,ty);
            assert(outlet.stock.resourceTaken==2 && w.m_Resources[ItemArt::Water]==2);
            clicked=true;
        }
        assert(clicked && glGetError()==GL_NO_ERROR);
        auto& shop=w.m_CityWorkshops[w.m_StartCity];
        using Stage=PrototypeWorld::WorkshopStage;
        using Order=PrototypeWorld::OreOrder;
        w.m_Interior=w.HomeEntrance(shop.site);
        w.PrepareRoom();
        if(w.m_ProductionDesk<0) {
            const auto p=w.WorkshopBench(w.m_Interior.model);
            std::cout<<"Missing production desk "<<shop.site<<" model "<<w.m_Interior.model<<" at "
                     <<p.x<<","<<p.y<<","<<p.z<<" decor "<<w.m_Decor.size()<<" key "<<w.m_DecorKey<<std::endl;
        }
        assert(w.m_ProductionDesk>=0);
        const auto desk=w.m_Decor[w.m_ProductionDesk];
        w.m_PlayerUsesBuildingSurface=true;w.m_PlayerElevation=desk.z;
        w.m_CameraX=w.m_PlayerX=desk.x-WorldContent::MetresToTiles(1.32f);
        w.m_CameraY=w.m_PlayerY=desk.y;
        shop.stage=Stage::DrillReady;shop.oreOrder=Order::Ready;
        w.SyncSceneActors();w.m_SceneGraph.Cull(w.m_CameraX,w.m_CameraY,16,w.ActiveChunkRadius());
        w.Render(4.f);
        auto product=[&](int item) {
            const int n=int(RendererAssetTests::PickPixel(r,Kind::BenchOutput,item));
            assert(n<captureWidth*captureHeight);
            w.InteractAt(((n%captureWidth)+.5f-captureWidth*.5f)/r.ViewZoom(),
                         ((n/captureWidth)+.5f-captureHeight*.5f)/r.ViewZoom());
        };
        assert(w.CanCollectBenchOutput(ItemArt::MachinePart));
        w.m_PlayerX+=2.f;product(ItemArt::MachinePart);w.m_PlayerX-=2.f;
        assert(shop.oreOrder==Order::Ready && !w.m_Resources[ItemArt::MachinePart]);
        product(ItemArt::MachinePart);product(ItemArt::MachinePart);
        assert(shop.stage==Stage::DrillReady && shop.oreOrder==Order::None &&
               w.m_Resources[ItemArt::MachinePart]==1 && w.m_Resources[ItemArt::EmptyCell]==1);
        product(ItemArt::Drill);product(ItemArt::Drill);
        assert(shop.stage==Stage::DrillCollected && w.HasDrill() && !w.HasBenchOutput(ItemArt::Drill));
        w.Render(5.f);
        assert(RendererAssetTests::PickPixel(r,Kind::BenchOutput,ItemArt::Drill)==size_t(captureWidth*captureHeight));
        assert(glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: distinct workshop outputs, stale pick, reach and one-time collection"<<std::endl;
        std::cout<<"PASS: rendered neighborhood outlet, hydration guide, 1.6m refusal and 1.24m shared stock"<<std::endl;
    }
    static void CheckPlayerActions(PrototypeWorld& world,Renderer& renderer,const char* previewPrefix) {
        renderer.SetViewZoom(WorldContent::SceneZoom(captureWidth,captureHeight,WorldContent::kClosestZoomLevel));
        world.Resize(int(std::lround(renderer.ViewWidth())),int(std::lround(renderer.ViewHeight())));
        for(int frame=0;frame<183;++frame) {
            if(frame==10) world.SetMoveKey(1,true);
            if(frame==24) world.SetRunKey(true);
            if(frame==35) {world.SetMoveKey(1,false);world.SetMoveKey(3,true);}
            if(frame==46) {world.SetMoveKey(3,false);world.SetRunKey(false);}
            if(frame==62) {world.ShowResources();world.ToggleBackpack();assert(world.BackpackBusy());}
            if(frame==121) {assert(world.BackpackOnGround());world.QuickCollect();assert(world.BackpackBusy());}
            world.Update(1.f/30.f);
            world.Render(frame/30.f);
            assert(glGetError()==GL_NO_ERROR);
            if(previewPrefix) {
                char suffix[16];std::snprintf(suffix,sizeof(suffix),"-%03d.bmp",frame);
                assert(SaveFrameBitmap((std::string(previewPrefix)+suffix).c_str(),ReadFramePixels()));
            }
        }
        assert(world.BackpackEquipped() && !world.BackpackOnGround());
        std::cout<<"PASS: rendered acceleration, Shift run, cornering, braking, backpack placement and pickup in the world\n";
    }

    static void StandOutsideNeighborhoodShop(PrototypeWorld& world) {
        const PrototypeWorld::BuildingParcel* nearest=nullptr;
        int best=INT_MAX;
        for(const auto& lot:world.m_Buildings) {
            if(lot.model!=ModularBuildings::NeighborhoodShop) continue;
            const int x=lot.x+lot.facingX*lot.roadDistance,y=lot.y+lot.facingY*lot.roadDistance;
            const int cell=(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;
            if(world.m_RoadClasses[cell]!=1 || !world.CanWalk(float(x-lot.facingX),float(y-lot.facingY)))continue;
            const int dx=x-world.m_StartX,dy=y-world.m_StartY;
            if(dx*dx+dy*dy<best) {best=dx*dx+dy*dy;nearest=&lot;}
        }
        assert(nearest);
        Position(world,float(nearest->x+nearest->facingX*(nearest->roadDistance-1)),float(nearest->y+nearest->facingY*(nearest->roadDistance-1)),1);
    }

    static void CheckInteriorFrame(PrototypeWorld& world,Renderer& renderer,const char* capturePrefix,int level,bool profile=false) {
        using namespace ModularBuildings;
        const float zoom=WorldContent::SceneZoom(captureWidth,captureHeight,level);
        renderer.SetViewZoom(zoom);
        world.Resize(int(std::lround(renderer.ViewWidth())),int(std::lround(renderer.ViewHeight())));
        auto draw=[&](const char* stage,int model) {
            const double start=profile?glfwGetTime():0.;
            RenderStageProfile stages;
            world.Render(2.f,profile?&stages:nullptr);
            const double submitted=profile?glfwGetTime():0.;
            glFinish();
            assert(GlDiagnostics::Error("world-interior.frame")==GL_NO_ERROR);
            if(profile) {
                if(std::strcmp(stage,"dense-steady")!=0)
                    std::cout<<"TIMES prep "<<stages.backgroundPreparationMs<<" viewport "<<world.m_WindowWidth<<" "<<world.m_WindowHeight
                        <<" cached "<<world.m_BackgroundWidth<<" "<<world.m_BackgroundHeight
                        <<" offset "<<world.m_CameraX-world.m_BackgroundCenterX<<" "<<world.m_CameraY-world.m_BackgroundCenterY
                        <<" setup "<<stages.setupMs<<" ground "<<stages.groundMs<<" background "
                        <<stages.backgroundDrawMs<<" actors "<<stages.actorsMs<<" meshes "<<renderer.ModelStats().meshMs
                        <<" post "<<stages.frameEndMs
                        <<" wait "<<(glfwGetTime()-submitted)*1000.<<std::endl;
                const auto pos=world.GetFrameProfilePositions();
                std::cout<<"SCENE "<<stage<<" "<<model<<" "<<(glfwGetTime()-start)*1000.
                         <<" "<<pos[2]<<" "<<pos[3]<<std::endl;
            }
            return ReadFramePixels();
        };
        auto check=[&](int x,int y,int facingX,int facingY,int model,int index,bool facility) {
            const auto& entry=MainEntry(model);
            assert(WorldContent::ProjectedHeight(entry.height)>WorldContent::kPlayerScreenHeight);
            assert(entry.width>2*BuildingInterior::Detail::PlayerRadius);
            const auto door=entry.position;
            const auto outside=Rotate({door.x,door.y-1.f,0.f},facingX,facingY);
            world.m_PlayerX=world.m_CameraX=x+WorldContent::MetresToTiles(outside.x);
            world.m_PlayerY=world.m_CameraY=y+WorldContent::MetresToTiles(outside.y);
            const auto target=world.FindInteriorEntrance();
            if(target.model!=model || target.index!=index || target.facility!=facility) return false;
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
            const auto outdoor=draw("first-view",model);
            if(profile) {
                const auto pos=world.GetFrameProfilePositions();
                Position(world,int(world.m_Cities.size())-1);
                world.Render(2.f);glFinish();
                // The doorway fixture places the camera at the player's position.
                Position(world,pos[0],pos[1],world.ActiveChunkRadius());
                draw("return-view",model);
            }
            const auto outsideStats=renderer.ModelStats();
            const auto positions=world.GetFrameProfilePositions();
            world.Interact();
            assert(world.GetFrameProfilePositions()==positions && world.m_Interior.model<0);
            assert(world.IsInteriorDoorOpen(facility,index));
            assert(world.DoorProgress(facility,index)==0.f);
            world.AdvanceDoors(.10f);
            const float progress=world.DoorProgress(facility,index);
            assert(progress>0.f && progress<1.f);
            const auto moving=draw("door-moving",model);
            const auto movingStats=renderer.ModelStats();
            for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
            assert(world.DoorProgress(facility,index)==1.f);
            const auto opened=draw("door-open",model);
            const auto openedStats=renderer.ModelStats();
            const auto& asset=*Get(model);
            assert(moving!=outdoor && moving!=opened && opened!=outdoor);
            assert(openedStats.models==outsideStats.models && movingStats.parts==outsideStats.parts &&
                openedStats.parts==outsideStats.parts);
            assert(movingStats.hiddenParts==outsideStats.hiddenParts && openedStats.hiddenParts==outsideStats.hiddenParts);
            if(capturePrefix) {
                const std::string path=std::string(capturePrefix)+"-"+DefinitionAt(model).slug+"-door";
                assert(SaveFrameBitmap((path+"-closed.bmp").c_str(),outdoor));
                assert(SaveFrameBitmap((path+"-moving.bmp").c_str(),moving));
                assert(SaveFrameBitmap((path+"-open.bmp").c_str(),opened));
            }

            auto walk=[&](int localX,int localY,float metres) {
                const auto direction=Rotate({float(localX),float(localY),0},facingX,facingY);
                const int horizontal=direction.x-direction.y>0?1:0;
                const int vertical=direction.x+direction.y>0?2:3;
                const float seconds=metres/WorldContent::TilesToMetres(PlayerMotion::WalkSpeed);
                const int steps=int(std::ceil(seconds/.1f));
                world.SetMoveKey(horizontal,true);
                world.SetMoveKey(vertical,true);
                for(int i=0;i<steps;++i) world.Update(seconds/steps);
                world.SetMoveKey(horizontal,false);
                world.SetMoveKey(vertical,false);
            };
            auto captureFloor=[&](int floor) {
                assert(world.m_Interior.model==model && world.m_PlayerFloor==floor);
                const auto frame=draw("interior-floor",model);
                if(profile) {
                    const auto metrics=renderer.ModelStats();
                    std::cout<<"ROOM "<<model<<" marks_ms "<<metrics.marksMs<<" meshes_ms "<<metrics.meshMs
                             <<" parts "<<metrics.parts<<std::endl;
                    draw("interior-steady",model);
                }
                Visibility visibility;
                visibility.activeFloor=floor;
                visibility.hideRoof=true;
                const auto hidden=HiddenRenderedParts(asset,visibility);
                const auto stats=renderer.ModelStats();
                const auto outdoorTargetHidden=HiddenRenderedParts(asset,{});
                if(capturePrefix) {
                    const std::string path=std::string(capturePrefix)+"-"+DefinitionAt(model).slug+
                        "-floor-"+std::to_string(floor+1)+".bmp";
                    assert(SaveFrameBitmap(path.c_str(),frame));
                }
                std::cerr<<"INTERIOR_FRAME model="<<model<<" floor="<<floor
                    <<" changed="<<(frame!=opened)<<" models="<<stats.models
                    <<" hidden_total="<<stats.hiddenParts<<" hidden_target="<<hidden
                    <<" hidden_outdoor_target="<<outdoorTargetHidden
                    <<" outdoor_models="<<outsideStats.models<<'\n';
                // The moving camera may cull other buildings, so whole-scene
                // counters cannot be compared by subtracting the target alone.
                assert(frame!=opened && stats.models>0 && stats.hiddenParts>=hidden && hidden>0);
                assert(renderer.WorldBackgroundStats().triangles>0);
                // Draw just the selected model with the exact same visibility
                // filter, ensuring that its own count matches independently of
                // the other buildings present in the world frame.
                renderer.BeginFrame(2.f);renderer.DrawRect(0,0,1280,720,.13f,.16f,.18f);
                renderer.SetWorldLight(DayLighting::At(14.f));
                renderer.SetObjectScale(0,-125,.67f);
                assert(renderer.DrawBuildingModel(model,0,-125,0,-1,{1000,1000,1.55f},visibility));
                renderer.ResetObjectScale();renderer.EndFrame();glFinish();assert(glGetError()==GL_NO_ERROR);
                assert(renderer.ModelStats().models==1 && renderer.ModelStats().hiddenParts==hidden);
                if(capturePrefix) {
                    const std::string path=std::string(capturePrefix)+"-"+DefinitionAt(model).slug+
                        "-target-floor-"+std::to_string(floor+1)+".bmp";
                    assert(SaveFrameBitmap(path.c_str(),ReadFramePixels()));
                }
            };
            const float insideY=model==0?-2.02f:door.y+1.0f;
            const float travel=insideY-door.y+1.f;
            walk(0,1,travel);
            captureFloor(0);
            if(model==0) {
                constexpr float stairX=.60f,upperLandingY=3.65f;
                walk(-1,0,door.x-stairX);
                walk(0,1,upperLandingY-insideY);
                captureFloor(1);
                walk(0,-1,upperLandingY-insideY);
                walk(1,0,door.x-stairX);
            }
            walk(0,-1,travel);
            assert(world.m_Interior.model<0);
            world.Interact();
            if(world.IsInteriorDoorOpen(facility,index)) {
                const auto feet=world.InteriorLocalPosition(target,world.m_PlayerX,world.m_PlayerY,world.m_PlayerElevation);
                const float pose=world.DoorPose(facility,index);
                std::cerr<<"Exit blocked model="<<model<<" pose="<<pose<<" local="<<feet.x-door.x<<","<<feet.y-door.y
                         <<" player="<<BuildingDoors::Sweeps(model,feet,pose,0.f)
                         <<" occupied="<<world.DoorSweepBlocked(target,pose,0.f)<<std::endl;
            }
            assert(!world.IsInteriorDoorOpen(facility,index));
            for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
            assert(world.DoorProgress(facility,index)==0.f);
            if(model==0 && !profile) {
                const auto inside=Rotate({door.x,door.y+.65f,door.z},facingX,facingY);
                world.m_Interior=target;
                world.m_PlayerElevation=door.z;
                Position(world,x+WorldContent::MetresToTiles(inside.x),y+WorldContent::MetresToTiles(inside.y),world.ActiveChunkRadius());
                const auto closed=draw("door-inside-closed",model);
                assert(world.AtInteriorDoor());
                assert(RendererAssetTests::PickPixel(renderer,Renderer::PickKind::Door,world.HomeAddress(target))<captureWidth*captureHeight);
                world.ContextAction();
                for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
                assert(world.DoorPose(facility,index)==1.f);
                const auto swung=draw("door-inside-open",model);
                assert(swung!=closed);
                if(capturePrefix) {
                    assert(SaveFrameBitmap((std::string(capturePrefix)+"-inside-closed.bmp").c_str(),closed));
                    assert(SaveFrameBitmap((std::string(capturePrefix)+"-inside-open.bmp").c_str(),swung));
                }
                world.ContextAction();
                for(int i=0;i<40;++i) world.AdvanceDoors(.05f);
                assert(world.DoorPose(facility,index)==0.f);
                world.m_Interior={};world.m_PlayerElevation=0.f;
                Position(world,positions[0],positions[1],world.ActiveChunkRadius());
            }
            draw("exit",model);
            assert(renderer.ModelStats().models>0 && renderer.ModelStats().hiddenParts>=HiddenRenderedParts(asset,{}));
            return true;
        };

        bool residence=false;
        for(size_t i=0;i<world.m_Buildings.size() && !residence;++i) {
            const auto& parcel=world.m_Buildings[i];
            if(parcel.facingX!=-1 || parcel.model!=0) continue;
            // Use an unoccupied house so the owner does not come to the door during the stair walk.
            if(world.HomeResident(int(world.m_Facilities.size()+i))>=0) continue;
            residence=check(parcel.x,parcel.y,parcel.facingX,parcel.facingY,0,int(i),false);
        }
        bool shop=false,workshop=false;
        for(size_t i=0;i<world.m_Facilities.size() && (!shop || !workshop);++i) {
            const auto& site=world.m_Facilities[i];
            const int model=ForFacility(site.type);
            if(!shop && model==2) shop=check(site.x,site.y,0,-1,model,int(i),true);
            if(!workshop && model==LivingCount) workshop=check(site.x,site.y,0,-1,model,int(i),true);
        }
        assert(residence && shop && workshop);
        std::cout<<"PASS: hinge, sliding and shutter frames preserve geometry during motion; outdoor map and floor-specific cutaways persist\n";
        if(profile) {
            int most=0;
            float centerX=0.f,centerY=0.f;
            for(const auto& center:world.m_Residents) {
                int count=0;
                for(const auto& npc:world.m_Residents)
                    if(std::hypot(npc.worldX-center.worldX,npc.worldY-center.worldY)<=8.f) ++count;
                if(count<=most) continue;
                most=count;
                centerX=center.worldX;
                centerY=center.worldY;
            }
            assert(most>1 && world.m_Interior.model<0);
            Position(world,centerX,centerY,world.ActiveChunkRadius());
            std::cout<<"DENSE_RESIDENTS "<<most<<std::endl;
            for(int i=0;i<61;++i) draw(i?"dense-steady":"dense-first",-1);
        }
    }
    static void CaptureBuildingLightingMaps(PrototypeWorld& world,Renderer& renderer,const char* prefix,bool effects=true) {
        assert(world.GetWorldSeed()==20260915u);
        RendererAssetTests::SetBuildingLighting(renderer,effects,effects);
        for(int id:{0,7,35,36,34}) {
            bool found=false;
            for(const auto& site:world.m_Facilities)if(ModularBuildings::ForFacility(site.type)==id) {
                const auto& bounds=ModularBuildings::Get(id)->bounds;
                const CameraProjection::Point center={(bounds.minimum.x+bounds.maximum.x)*.5f,
                    (bounds.minimum.y+bounds.maximum.y)*.5f,(bounds.minimum.z+bounds.maximum.z)*.5f};
                const auto frame=CameraProjection::Fixed35();
                const float advance=(frame.up.z*center.z-WorldContent::kCameraGroundOffsetPixels/WorldContent::kPixelsPerMetre)/(2*frame.up.x);
                world.m_CameraX=site.x+WorldContent::MetresToTiles(center.x+advance);
                world.m_CameraY=site.y+WorldContent::MetresToTiles(center.y+advance);
                const auto access=WorldContent::FacilityAccessOffset(site.type);
                world.m_PlayerX=float(site.x+access.x);world.m_PlayerY=float(site.y+access.y);
                assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
                world.SyncSceneActors();world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
                for(float hour:{14.f,22.f}) {
                    // World time controls daylight; the independent render time
                    // is fixed so before/after images use the same water phase.
                    world.m_WorldSeconds=(hour-14.f)/.02f;
                    for(int warm=0;warm<3;++warm) {
                        const auto started=std::chrono::steady_clock::now();world.Render(2.f);glFinish();
                        const double milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
                        RendererAssetTests::LogBuildingLighting(renderer,id,hour,warm,milliseconds);
                    }
                    glFinish();assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().models>0);
                    const auto pixels=RendererAssetTests::ReadLargeFrame(renderer);
                    world.Render(2.f);glFinish();
                    assert(glGetError()==GL_NO_ERROR && pixels==RendererAssetTests::ReadLargeFrame(renderer));
                    const std::string path=std::string(prefix)+"-"+ModularBuildings::DefinitionAt(id).slug+
                        (hour<18.f?"-day.bmp":"-night.bmp");
                    assert(SaveFrameBitmap(path.c_str(),pixels));
                    std::cout<<"LIGHTING_MAP seed="<<world.GetWorldSeed()<<" model="<<id<<" site="<<site.x<<','<<site.y
                        <<" camera="<<world.m_CameraX<<','<<world.m_CameraY<<" player="<<world.m_PlayerX<<','<<world.m_PlayerY
                        <<" hour="<<hour<<" render_time=2 effects="<<effects<<" pixels_per_metre="<<WorldContent::kPixelsPerMetre
                        <<" framebuffer="<<captureWidth<<'x'<<captureHeight<<'\n';
                }
                found=true;break;
            }
            assert(found);
        }
        RendererAssetTests::SetBuildingLighting(renderer,true,true);
        std::cout<<"PASS: five fixed-seed actual-map scenes at day/night, walkable access, stable animation phase and unchanged metric camera\n";
    }
    static void CaptureWideBuildingMaps(PrototypeWorld& world,Renderer& renderer,const char* prefix,bool publicOnly=false,bool researchOnly=false,bool infrastructureOnly=false) {
        std::vector<int> types={0,WorldContent::TypeId(WorldContent::FacilityType::FabricationRepairWorkshop),7,36};
        if(publicOnly || researchOnly || infrastructureOnly) {
            types.clear();
            const int first=infrastructureOnly?ModularBuildings::InfrastructureBegin:researchOnly?ModularBuildings::ResearchBegin:ModularBuildings::PublicSafetyBegin;
            const int count=infrastructureOnly?5:researchOnly?4:6;
            for(int id=first;id<first+count;++id) {
                for(const auto& site:world.m_Facilities)if(ModularBuildings::ForFacility(site.type)==id) {types.push_back(site.type);break;}
            }
            assert(types.size()==count);
        }
        for(int type:types) {
            bool found=false;
            for(const auto& site:world.m_Facilities)if(site.type==type) {
                const int id=ModularBuildings::ForFacility(type);const auto* model=ModularBuildings::Get(id);assert(model);
                const auto& a=model->bounds.minimum;const auto& b=model->bounds.maximum;
                const CameraProjection::Point center={(a.x+b.x)*.5f,(a.y+b.y)*.5f,(a.z+b.z)*.5f};
                const auto frame=CameraProjection::Fixed35();
                const float advance=(frame.up.z*center.z-WorldContent::kCameraGroundOffsetPixels/WorldContent::kPixelsPerMetre)/(2*frame.up.x);
                world.m_CameraX=site.x+WorldContent::MetresToTiles(center.x+advance);
                world.m_CameraY=site.y+WorldContent::MetresToTiles(center.y+advance);
                const auto entry=ModularBuildings::MainEntry(id).position;
                world.m_PlayerX=site.x+WorldContent::MetresToTiles(entry.x);
                const float approachY=(publicOnly || researchOnly || infrastructureOnly)?(std::min)(entry.y-2.f,model->bounds.minimum.y-2.f):entry.y-2.f;
                world.m_PlayerY=site.y+WorldContent::MetresToTiles(approachY);
                assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
                world.SyncSceneActors();world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
                world.Render(2);glFinish();assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().models>0);
                const std::string suffix=(publicOnly || researchOnly || infrastructureOnly)?std::string("-")+ModularBuildings::DefinitionAt(id).slug+"-wide.bmp":
                    type==0?"-city-wide.bmp":type==7?"-crop-wide.bmp":type==36?"-water-wide.bmp":"-industrial-wide.bmp";
                const std::string path=std::string(prefix)+suffix;
                assert(SaveFrameBitmap(path.c_str(),RendererAssetTests::ReadLargeFrame(renderer)));found=true;break;
            }
            assert(found);
        }
        std::cout<<"PASS: "<<(infrastructureOnly?"5 infrastructure":researchOnly?"4 research":publicOnly?"6 public-safety":"wide")<<" actual-map inspection at unchanged "<<WorldContent::kPixelsPerMetre<<" pixels/metre\n";
    }
    static void CheckModelCounts(PrototypeWorld& world) {
        unsigned facilities[ModularBuildings::Count]={},ordinary[ModularBuildings::Count]={};
        for(const auto& site:world.m_Facilities) {const int id=ModularBuildings::ForFacility(site.type);if(id>=0)++facilities[id];}
        for(const auto& site:world.m_Buildings) {const int id=site.model;if(id>=0)++ordinary[ModularBuildings::SourceModel(id)];}
        std::cout<<"MODEL_COUNTS seed "<<world.GetWorldSeed()<<" (facility,ordinary):";
        for(int type=0;type<WorldContent::kSiteTypeCount;++type) {
            const int id=ModularBuildings::ForFacility(type);
            assert((facilities[id]>0)==WorldContent::SiteAvailable(type,world.m_Layout));
        }
        for(int id=0;id<ModularBuildings::Count;++id) {std::cout<<' '<<ModularBuildings::DefinitionAt(id).slug<<'='<<facilities[id]<<','<<ordinary[id];}
        std::cout<<std::endl;
    }
    static void CheckIndustrialMap(PrototypeWorld& world,Renderer& renderer) {
        using namespace ModularBuildings;
        unsigned facilities[IndustrialCount]={},ordinary[IndustrialCount]={};
        for(const auto& site:world.m_Facilities) {
            const int id=ForFacility(site.type);if(id>=LivingCount && id<PublicSafetyBegin)++facilities[id-LivingCount];
        }
        for(const auto& site:world.m_Buildings) {
            const int id=site.model;if(id>=LivingCount && id<PublicSafetyBegin)++ordinary[id-LivingCount];
        }
        for(int i=0;i<IndustrialCount;++i)std::cout<<"Industry "<<DefinitionAt(LivingCount+i).slug
            <<": facilities="<<facilities[i]<<", ordinary="<<ordinary[i]<<"\n";
        PositionSite(world,WorldContent::TypeId(WorldContent::FacilityType::FabricationRepairWorkshop));
        assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
        for(const auto& site:world.m_Facilities)if(site.type==WorldContent::TypeId(WorldContent::FacilityType::FabricationRepairWorkshop)) {
            const auto entry=MainEntry(ForFacility(site.type)).position;
            world.m_PlayerX=site.x+WorldContent::MetresToTiles(entry.x);
            world.m_PlayerY=site.y+WorldContent::MetresToTiles(entry.y-2.f);
            world.m_CameraX=site.x+WorldContent::MetresToTiles(entry.x-2.f);
            world.m_CameraY=site.y+WorldContent::MetresToTiles(entry.y+4.f);
            assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
            world.SyncSceneActors();world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
            break;
        }
        world.Render(2);glFinish();assert(glGetError()==GL_NO_ERROR && renderer.ModelStats().models>0);
        assert(SaveFrameBitmap("../Release/industrial-main-map.bmp",ReadFramePixels()));
        std::cout<<"PASS: seed 20260915 industrial map, connected external approach, "<<renderer.ModelStats().models<<" visible modular models\n";
    }
    static void CheckLivingMap(PrototypeWorld& world,Renderer& renderer,int measurementFrames=10) {
        const PrototypeWorld::BuildingParcel* selected=nullptr;float best=1e20f;
        const auto city=world.m_Cities[0];
        for(const auto& parcel:world.m_Buildings) {
            if(parcel.model!=0 || parcel.facingX+parcel.facingY>=0)continue;
            const auto size=WorldContent::OrdinaryBuildingDimensions(parcel.model);
            const float approach=WorldContent::MetresToTiles(size.depthMetres*.5f)+.8f;
            if(!world.CanWalk(parcel.x+parcel.facingX*approach,parcel.y+parcel.facingY*approach))continue;
            const float score=std::hypot(float(parcel.x-city.x),float(parcel.y-city.y));
            if(score<best) {selected=&parcel;best=score;}
        }
        assert(selected);
        const auto size=WorldContent::OrdinaryBuildingDimensions(selected->model);
        const float frontage=WorldContent::MetresToTiles(size.depthMetres*.5f)+.8f;
        world.m_PlayerX=selected->x+selected->facingX*frontage;
        world.m_PlayerY=selected->y+selected->facingY*frontage;
        world.m_CameraX=world.m_PlayerX;world.m_CameraY=world.m_PlayerY;
        world.SyncSceneActors();world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
        world.Render(2);glFinish();assert(glGetError()==GL_NO_ERROR);
        assert(renderer.ModelStats().models>0);
        assert(SaveFrameBitmap("../Release/living-main-map.bmp",ReadFramePixels()));
        const auto start=std::chrono::steady_clock::now();
        for(int frame=0;frame<measurementFrames;frame++) {world.Render(2.f+(frame+1)/60.f);glFinish();}
        const double frameMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/measurementFrames;
        std::cout<<"PASS: main map draws "<<renderer.ModelStats().models<<" living meshes and "
            <<renderer.ModelStats().triangles<<" submitted triangles; "<<world.m_Buildings.size()
            <<" ordinary sites and "<<world.m_Facilities.size()<<" gameplay facilities; warmed render "<<frameMs<<" ms/frame ("<<measurementFrames<<" frames)\n";
    }
    static void CheckMetricScale(PrototypeWorld& world,Renderer& renderer,bool heroFocus=false,
        const char* outputPrefix=nullptr) {
        const float mapWidth=WorldContent::TilesToMetres(float(world.PlayableExtentX()*2+1));
        assert(mapWidth==5004.f);
        float x0,y0,x1,y1;
        world.WorldToScreen(world.m_CameraX,world.m_CameraY,&x0,&y0);
        world.WorldToScreen(world.m_CameraX+1.f,world.m_CameraY,&x1,&y1);
        CameraProjection::Camera projection;
        projection.pixelsPerMetre=WorldContent::kPixelsPerMetre;
        const auto tile=projection.Project({WorldContent::kTileMetres,0,0});
        assert(std::abs((x1-x0)-tile.x)<.001f && std::abs((y1-y0)-tile.y)<.001f);
        auto position=[&](float x,float y,float playerX,float playerY) {
            world.m_CameraX=x;world.m_CameraY=y;
            world.m_PlayerX=playerX;world.m_PlayerY=playerY;
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(x,y,16,world.ActiveChunkRadius());
        };
        auto capture=[&](const char* path) {
            world.Render(2.f);glFinish();
            assert(glGetError()==GL_NO_ERROR);
            std::string output=path;
            if(outputPrefix) {
                const auto start=output.find("hero-focus");
                if(start!=std::string::npos) output.replace(start,10,outputPrefix);
            }
            assert(SaveFrameBitmap(output.c_str(),ReadFramePixels()));
        };
        const PrototypeWorld::BuildingParcel* selected=nullptr;
        float best=1e20f;
        const auto& city=world.m_Cities[0];
        for(const auto& parcel:world.m_Buildings) {
            const auto size=WorldContent::OrdinaryBuildingDimensions(parcel.model);
            const float frontage=WorldContent::MetresToTiles(size.depthMetres*.5f)+.7f;
            if(heroFocus && (parcel.facingX+parcel.facingY>=0 || size.heightMetres>13.f ||
                !world.CanWalk(parcel.x+parcel.facingX*frontage,parcel.y+parcel.facingY*frontage))) continue;
            const float score=std::hypot(float(parcel.x-city.x),float(parcel.y-city.y));
            if(score<best) {selected=&parcel;best=score;}
        }
        assert(selected);
        const auto dimensions=WorldContent::OrdinaryBuildingDimensions(selected->model);
        const float frontage=heroFocus?WorldContent::MetresToTiles(dimensions.depthMetres*.5f)+.7f:
            float(selected->roadDistance);
        const float playerX=selected->x+selected->facingX*frontage;
        const float playerY=selected->y+selected->facingY*frontage;
        position(heroFocus?playerX:(selected->x+playerX)*.5f,
            heroFocus?playerY:(selected->y+playerY)*.5f,playerX,playerY);
        capture(heroFocus?"../Release/hero-focus-frontage.bmp":"../Release/metric-scale-neighborhood.bmp");
        if(heroFocus) {
            assert(WorldContent::kPlayerScreenHeight==WorldContent::ProjectedHeight(1.8f));
            assert(WorldContent::kNpcScreenHeight==WorldContent::kPlayerScreenHeight);
            const auto& bottle=SupplyMesh::asset(ItemArt::Water).bounds;
            const auto& ration=SupplyMesh::asset(ItemArt::Ration).bounds;
            const auto& chip=SupplyMesh::asset(ItemArt::Chip).bounds;
            const auto& crate=SupplyMesh::asset(ItemArt::Crate).bounds;
            assert(std::abs(bottle.maximum.z-bottle.minimum.z-.65f)<.001f);
            assert(std::abs(ration.maximum.x-ration.minimum.x-.56f)<.001f);
            assert(std::abs(crate.maximum.x-crate.minimum.x-.76f)<.001f);
            assert(chip.maximum.z-chip.minimum.z<bottle.maximum.z-bottle.minimum.z);
            assert(crate.maximum.x-crate.minimum.x<WorldContent::kPlayerHeightMetres);
            float footX,footY;world.WorldToScreen(playerX,playerY,&footX,&footY);
            assert(std::abs(footX)<.01f && std::abs(footY)<100.f);
            const float originX=world.m_CameraX,originY=world.m_CameraY;
            const auto projectedGround=[&](float wx,float wy) {
                CameraProjection::Camera view;
                view.pixelsPerMetre=WorldContent::kPixelsPerMetre;
                view.center={WorldContent::TilesToMetres(world.m_CameraX-world.m_BackgroundCenterX),
                    WorldContent::TilesToMetres(world.m_CameraY-world.m_BackgroundCenterY),
                    -footY/(CameraProjection::Fixed35().up.z*view.pixelsPerMetre)};
                return view.Project({WorldContent::TilesToMetres(wx-world.m_BackgroundCenterX),
                    WorldContent::TilesToMetres(wy-world.m_BackgroundCenterY),0});
            };
            for(float dy:{-2.f,0.f,2.f}) for(float dx:{-2.f,0.f,2.f}) {
                const float wx=originX+dx,wy=originY+dy;
                float screenX,screenY;world.WorldToScreen(wx,wy,&screenX,&screenY);
                const auto projected=projectedGround(wx,wy);
                assert(std::abs(screenX-projected.x)<.01f && std::abs(screenY-projected.y)<.01f);
            }
            position(playerX+.375f,playerY-.125f,playerX+.375f,playerY-.125f);
            capture("../Release/hero-focus-follow.bmp");
            float followX,followY;world.WorldToScreen(world.m_PlayerX,world.m_PlayerY,&followX,&followY);
            assert(std::abs(followX-footX)<.01f && std::abs(followY-footY)<.01f);
            position(originX,originY,playerX,playerY);
            capture("../Release/hero-focus-frontage.bmp");
        }
        {
            // Road scale is independent of which building silhouette happens
            // to be nearest the city center; center a full carriageway first.
            float roadX=0.f,roadY=0.f,nearestRoad=1e20f;
            for(const auto& road:world.m_RoadPaintSegments) {
                if(road.halfWidth!=1.f || road.nearJunction || road.crossingDirection ||
                    road.bridgeDeck || road.bridgeApproach || !world.CanWalk(road.x,road.y)) continue;
                const float distance=std::hypot(road.x-playerX,road.y-playerY);
                if(distance<nearestRoad) {nearestRoad=distance;roadX=road.x;roadY=road.y;}
            }
            assert(nearestRoad<1e20f);
            assert(world.CanWalk(roadX,roadY));
            position(roadX,roadY,roadX,roadY);
            capture(heroFocus?"../Release/hero-focus-road.bmp":"../Release/metric-scale-road.bmp");
        }
        int measuredRoads=0;
        for(const auto& road:world.m_RoadPaintSegments) {
            if(road.nearJunction || road.bridgeDeck || road.bridgeApproach || road.crossingDirection ||
                std::abs(road.x-world.m_CameraX)>12.f || std::abs(road.y-world.m_CameraY)>12.f) continue;
            {
                // The background only builds a camera-local mesh. Measure full
                // visible cross-sections, not its clipped offscreen boundary.
                float lowX,lowY,highX,highY;
                world.WorldToScreen(road.x-(road.alongX?0.f:road.halfWidth),
                    road.y-(road.alongX?road.halfWidth:0.f),&lowX,&lowY);
                world.WorldToScreen(road.x+(road.alongX?0.f:road.halfWidth),
                    road.y+(road.alongX?road.halfWidth:0.f),&highX,&highY);
                if(std::abs(lowX)>640.f || std::abs(highX)>640.f ||
                    std::abs(lowY)>360.f || std::abs(highY)>360.f) continue;
            }
            const float along=road.alongX?road.x:road.y,across=road.alongX?road.y:road.x;
            const auto surfaces=SurfaceIntervalsAt(world,road.alongX,along+.13f,26);
            const auto interval=std::find_if(surfaces.begin(),surfaces.end(),[&](const auto& span) {
                return span.first<across && span.second>across;
            });
            if(interval==surfaces.end()) continue;
            const float width=WorldContent::TilesToMetres(interval->second-interval->first);
            if(std::abs(width-WorldContent::TilesToMetres(road.halfWidth*2.f))>=.01f)
                std::cerr<<"Road scale sample "<<road.x<<","<<road.y<<" alongX="<<road.alongX
                    <<" surface="<<width<<" expected="<<WorldContent::TilesToMetres(road.halfWidth*2.f)<<std::endl;
            assert(std::abs(width-WorldContent::TilesToMetres(road.halfWidth*2.f))<.01f);
            ++measuredRoads;
        }
        assert(measuredRoads>0);
        const PrototypeWorld::BridgeSpan* bridge=nullptr;
        for(const auto& span:world.m_BridgeSpans) {
            if(!span.vehicle) continue;
            const float x=(span.corners[0]+span.corners[2]+span.corners[4]+span.corners[6])*.25f;
            const float y=(span.corners[1]+span.corners[3]+span.corners[5]+span.corners[7])*.25f;
            if(world.IsRiverWater(x,y)) {bridge=&span;break;}
        }
        assert(bridge);
        const float bridgeX=(bridge->corners[0]+bridge->corners[2]+bridge->corners[4]+bridge->corners[6])*.25f;
        const float bridgeY=(bridge->corners[1]+bridge->corners[3]+bridge->corners[5]+bridge->corners[7])*.25f;
        float bridgePlayerX=bridgeX,bridgePlayerY=bridgeY;
        if(heroFocus) {
            const bool alongX=bridge->corners[0]==bridge->corners[2];
            const int cross=alongX?1:0;
            const float edge=(std::min)(bridge->corners[cross],bridge->corners[2+cross]);
            if(alongX) bridgePlayerY=edge+.7f;
            else bridgePlayerX=edge+.7f;
        }
        position(bridgePlayerX,bridgePlayerY,bridgePlayerX,bridgePlayerY);
        capture(heroFocus?"../Release/hero-focus-bridge.bmp":"../Release/metric-scale-bridge.bmp");
        const float coastY=float(world.m_Cities[5].y);
        const float coastX=WorldContent::kCoastWest+13.f*std::sin(coastY*.014f/WorldContent::kGeographyScale+.6f);
        const float coastPlayerX=coastX+(heroFocus?1.2f:8.f);
        position(heroFocus?coastPlayerX:coastX+4.f,coastY,coastPlayerX,coastY);
        capture(heroFocus?"../Release/hero-focus-coast.bmp":"../Release/metric-scale-coast.bmp");
        std::cout<<"PASS: "<<mapWidth<<" m world, metric tile/35-degree projection, "<<measuredRoads
            <<" rendered road sections; selected building "<<dimensions.widthMetres<<" x "
            <<dimensions.depthMetres<<" x "<<dimensions.heightMetres<<" m; neighborhood, bridge and coast captures\n";
    }
    static void CheckCompactWorld(PrototypeWorld& world,Renderer& renderer,bool provinceMode=false) {
        const int extent=world.kWorldExtent,side=world.kWorldSide,total=side*side;
        const auto index=[&](int x,int y) {return (y+extent)*side+x+extent;};
        const auto motorRoad=[&](int cell) {
            const auto terrain=world.m_Terrain[cell];
            return world.m_RoadClasses[cell]>0 &&
                (terrain==PrototypeWorld::Terrain::Road || terrain==PrototypeWorld::Terrain::Bridge);
        };
        // Measure links between the declared administrative borders. The
        // inset used to test internal provincial routes includes city blocks
        // and can overstate the length of an intercity connection.
        const auto cityRoads=[&](int city,int inset,auto visit) {
            const auto bounds=WorldContent::CityBounds(city);
            for(int y=int(bounds.minY)+inset;y<=int(bounds.maxY)-inset;++y)
                for(int x=int(bounds.minX)+inset;x<=int(bounds.maxX)-inset;++x) {
                    const int cell=index(x,y);
                    if(motorRoad(cell)) visit(cell);
                }
        };
        const int offsets[]={1,-1,side,-side};
        std::vector<int> distance(total,-1),pending;
        int distanceOrigin=-1;
        const std::string prefix=provinceMode?"../Release/province-world":"../Release/compact-world";
        std::ofstream metrics(prefix+"-verification.json",std::ios::binary);
        metrics<<"{\"mapWidthMeters\":"<<WorldContent::TilesToMetres(float(world.PlayableExtentX()*2+1))
            <<",\"mapHeightMeters\":"<<WorldContent::TilesToMetres(float(world.PlayableExtentY()*2+1))
            <<",\"cityCount\":10,\"districtCount\":29,\"links\":[";
        int checkedLinks=0,boundaryCell=-1;
        float smallestGap=1e20f,largestGap=0.f;
        for(const auto& link:WorldContent::kCityLinks) {
            const int from=link[0],to=link[1];
            if(distanceOrigin!=from) {
                std::fill(distance.begin(),distance.end(),-1);
                pending.clear();
                cityRoads(from,0,[&](int cell) {distance[cell]=0;pending.push_back(cell);});
                assert(!pending.empty());
                for(size_t head=0;head<pending.size();++head) {
                    const int cell=pending[head];
                    for(int offset:offsets) {
                        const int next=cell+offset;
                        if(next<0 || next>=total || distance[next]>=0 || !motorRoad(next)) continue;
                        distance[next]=distance[cell]+1;
                        pending.push_back(next);
                    }
                }
                for(const auto& city:world.m_Cities) assert(distance[index(city.x,city.y)]>=0);
                distanceOrigin=from;
            }
            const auto& a=WorldContent::kCityLayout[from];
            const auto& b=WorldContent::kCityLayout[to];
            const float gapX=float((std::max)(0,std::abs(a.x-b.x)-a.halfWidth-b.halfWidth));
            const float gapY=float((std::max)(0,std::abs(a.y-b.y)-a.halfHeight-b.halfHeight));
            const float edgeGap=WorldContent::TilesToMetres(std::hypot(gapX,gapY));
            const bool internal=WorldContent::ProvinceForCity(from)>=0 &&
                WorldContent::ProvinceForCity(from)==WorldContent::ProvinceForCity(to);
            assert(edgeGap>=200.f && edgeGap<=(internal?400.f:600.f));
            smallestGap=(std::min)(smallestGap,edgeGap);
            largestGap=(std::max)(largestGap,edgeGap);
            int closest=-1,steps=total;
            cityRoads(to,0,[&](int cell) {
                if(distance[cell]>=0 && distance[cell]<steps) {closest=cell;steps=distance[cell];}
            });
            assert(closest>=0 && steps>0 && steps<total);
            const float roadMetres=WorldContent::TilesToMetres(float(steps));
            if(roadMetres>600.f) std::cerr<<"City link "<<from<<" -> "<<to<<": road "<<roadMetres<<" m, boundary gap "<<edgeGap<<" m\n";
            assert(roadMetres>=edgeGap-.001f && roadMetres<=600.f);
            if(boundaryCell<0) {
                int cell=closest;
                while(distance[cell]>steps/2) {
                    bool advanced=false;
                    for(int offset:offsets) if(distance[cell+offset]==distance[cell]-1) {
                        cell+=offset;advanced=true;break;
                    }
                    assert(advanced);
                }
                boundaryCell=cell;
            }
            if(checkedLinks++) metrics<<',';
            metrics<<"{\"from\":"<<from<<",\"to\":"<<to<<",\"edgeGapMeters\":"<<edgeGap
                <<",\"motorRoadDistanceMeters\":"<<WorldContent::TilesToMetres(float(steps))
                <<",\"sameProvince\":"<<(internal?"true":"false")<<'}';
        }
        metrics<<"],\"provinces\":[";
        for(int province=0;province<3;++province) {
            std::vector<unsigned char> blocked(total,0);
            for(int city=0;city<10;++city) {
                if(WorldContent::ProvinceForCity(city)==province) continue;
                const auto bounds=WorldContent::CityBounds(city);
                for(int y=int(bounds.minY);y<=int(bounds.maxY);++y)
                    std::fill(blocked.begin()+index(int(bounds.minX),y),
                        blocked.begin()+index(int(bounds.maxX),y)+1,1);
            }
            const int origin=1+province*3;
            std::fill(distance.begin(),distance.end(),-1);pending.clear();
            cityRoads(origin,2,[&](int cell) {
                assert(!blocked[cell]);distance[cell]=0;pending.push_back(cell);
            });
            assert(!pending.empty());
            for(size_t head=0;head<pending.size();++head) {
                const int cell=pending[head];
                for(int offset:offsets) {
                    const int next=cell+offset;
                    if(next<0 || next>=total || distance[next]>=0 || blocked[next] || !motorRoad(next)) continue;
                    distance[next]=distance[cell]+1;pending.push_back(next);
                }
            }
            if(province) metrics<<',';
            metrics<<"{\"provinceId\":"<<province<<",\"cityIds\":[";
            for(int local=0;local<3;++local) {
                const int city=origin+local;
                assert(WorldContent::ProvinceForCity(city)==province);
                assert(distance[index(world.m_Cities[city].x,world.m_Cities[city].y)]>=0);
                if(local) metrics<<',';
                metrics<<city;
            }
            metrics<<"],\"connectedWithoutForeignCities\":true}";
        }
        metrics<<"]}";metrics.close();
        assert(metrics.good() && checkedLinks==16);
        assert(smallestGap==240.f && largestGap==448.f);
        std::ofstream snapshot(prefix+"-snapshot.json",std::ios::binary);
        snapshot<<world.GetMonitoringJson();snapshot.close();assert(snapshot.good());
        CheckMetricScale(world,renderer,true,provinceMode?"province-world":nullptr);
        assert(boundaryCell>=0);
        const float x=float(boundaryCell%side-extent),y=float(boundaryCell/side-extent);
        Position(world,x,y,world.ActiveChunkRadius());
        world.Render(2.f);glFinish();
        assert(glGetError()==GL_NO_ERROR && world.CanWalk(x,y));
        assert(SaveFrameBitmap((prefix+"-city-link.bmp").c_str(),ReadFramePixels()));
        std::cout<<"PASS: "<<checkedLinks<<" real intercity road connections, city boundary gaps "
            <<smallestGap<<" to "<<largestGap
            <<" m; all provinces connected without entering other province cities or the capital\n";
    }
    static void CheckFutureProps(PrototypeWorld& world,Renderer& renderer) {
        int counts[4]={};
        for(int y=-PrototypeWorld::kWorldExtent;y<=PrototypeWorld::kWorldExtent;++y)
            for(int x=-PrototypeWorld::kWorldExtent;x<=PrototypeWorld::kWorldExtent;++x) {
                const int cell=(y+PrototypeWorld::kWorldExtent)*PrototypeWorld::kWorldSide+x+PrototypeWorld::kWorldExtent;
                if(!world.HasPlacedStreetProp(cell)) continue;
                PrototypeWorld::StreetPropSpec prop;assert(world.StreetPropAt(x,y,&prop));
                assert(prop.futureKind>=0 && prop.futureKind<4);++counts[prop.futureKind];
                assert(!world.m_BlockGround[cell] && !world.m_AlleyLinks[cell] &&
                    !world.m_FacilityAccess[cell] && !world.m_BuildingAccess[cell]);
                assert(!world.CanWalk(float(x),float(y)));
            }
        for(int kind=0;kind<4;++kind) std::cout<<"Future prop "<<kind<<": "<<counts[kind]<<" exterior placements\n";
        auto& site=world.m_Facilities.front();const auto before=site.developmentStage;
        for(int state=0;state<4;++state) {
            site.developmentStage=static_cast<WorldContent::DevelopmentStage>(state);
            assert(world.FuturePropStateAt(site.x,site.y)==(state>1?2:state));
        }
        site.developmentStage=before;
        for(int city=0;city<10;++city) {Position(world,city);world.Render(0);glFinish();assert(glGetError()==GL_NO_ERROR);}
        std::cout<<"PASS: exterior placement, collision, access clearance, restoration binding, rendering in 10 cities"<<std::endl;
    }
    static void CheckWorldBackground(PrototypeWorld& world,Renderer& renderer) {
        auto pixel=[&](int x,int y) {std::array<unsigned char,3> p;glReadBuffer(GL_BACK);glReadPixels(x,y,1,1,GL_RGB,GL_UNSIGNED_BYTE,p.data());return p;};
        renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,1,0,0);renderer.EndFrame();glFinish();const auto red=pixel(640,360),redCorner=pixel(40,40);
        Background::WorldTile road={0,0,true,false,false,false,0,WorldContent::DevelopmentStage::Ruined};
        road.detailedGround=true;
        const auto isolated=Background::BuildWorldBackground({road},0,0,123);
        CameraProjection::Camera view;view.pixelsPerMetre=30;
        renderer.BeginFrame(1);renderer.DrawRect(0,0,1280,720,1,0,0);renderer.DrawWorldBackground(&isolated,view,14);renderer.EndFrame();glFinish();
        const auto covered=pixel(640,360),uncovered=pixel(40,40);
        assert(covered!=red);
        for(int c=0;c<3;c++) assert(std::abs(int(uncovered[c])-int(redCorner[c]))<=1);
        std::cout<<"PASS: real background color composited and transparent regions preserve the original game layer\n";
        assert(world.m_BackgroundPilotEnabled && !world.m_BackgroundReferenceLook);
        const int nonpilotCity=world.m_StartCity==1?2:1;
        for(int city=0;city<10;city++) {
            Position(world,city);world.Render(1);glFinish();
            const auto initial=renderer.WorldBackgroundStats();assert(initial.triangles>0 && initial.triangles<200000);
            const float originalX=world.m_CameraX,originalY=world.m_CameraY;
            float closest=1e30f,inlayX=0,inlayY=0;unsigned inlayVertices=0;
            for(const auto& vertex:world.m_BackgroundMesh.vertices) {
                assert(vertex.emissiveR==0 && vertex.emissiveG==0 && vertex.emissiveB==0);
                if(int(vertex.material)!=-1 || vertex.g-vertex.r<=.20f || vertex.b-vertex.r<=.30f)continue;
                ++inlayVertices;
                const float x=world.m_BackgroundCenterX+vertex.position.x*.25f;
                const float y=world.m_BackgroundCenterY+vertex.position.y*.25f;
                const float distance=(x-originalX)*(x-originalX)+(y-originalY)*(y-originalY);
                if(distance<closest) {closest=distance;inlayX=x;inlayY=y;}
            }
            if(!inlayVertices)std::cerr<<"City "<<city<<" has no nonemissive blue inlay in the initial mesh ("
                <<initial.triangles<<" triangles); camera selection cannot supply missing geometry\n"<<std::flush;
            assert(inlayVertices>0);
            // A metric play camera covers much less than the generated ground
            // mesh. Frame existing geometry instead of assuming the city root
            // still includes the old overview camera's sidewalk features.
            world.m_CameraX=inlayX;world.m_CameraY=inlayY;
            world.m_SceneGraph.Cull(inlayX,inlayY,16,1);world.Render(1);glFinish();
            assert(glGetError()==GL_NO_ERROR);
            std::cout<<"BACKGROUND_VIEW city="<<city<<" initial_camera="<<originalX<<','<<originalY
                <<" inlay_camera="<<inlayX<<','<<inlayY<<" source_inlay_vertices="<<inlayVertices
                <<" shift_metres="<<WorldContent::TilesToMetres(std::sqrt(closest))<<std::endl;
            const auto first=renderer.WorldBackgroundStats();assert(first.triangles>0 && first.triangles<200000);
            std::array<bool,4> groundMaterials={};
            bool visibleOpticalGuidance=false;
            for(const auto& v:world.m_BackgroundMesh.vertices) {
                const int material=int(v.material);
                if(material>=26 && material<=29) groundMaterials[material-26]=true;
                assert(v.emissiveR==0 && v.emissiveG==0 && v.emissiveB==0);
                // The inlay must read as blue glass during normal play, even with no power.
                if(!visibleOpticalGuidance && material==-1 && v.g-v.r>.20f && v.b-v.r>.30f) {
                    float sx,sy;
                    world.WorldToScreen(world.m_BackgroundCenterX+v.position.x*.25f,
                        world.m_BackgroundCenterY+v.position.y*.25f,&sx,&sy);
                    visibleOpticalGuidance=std::abs(sx)<world.m_WindowWidth*.5f &&
                        std::abs(sy)<world.m_WindowHeight*.5f;
                }
            }
            for(size_t i=0;i<groundMaterials.size();i++) {
                if(!groundMaterials[i]) std::cerr<<"City "<<city<<" missing ground material "<<26+i<<"\n";
                assert(groundMaterials[i]);
            }
            if(!visibleOpticalGuidance) std::cerr<<"City "<<city<<" missing visible unpowered blue inlays\n";
            assert(visibleOpticalGuidance);
            world.Render(1);glFinish();assert(renderer.WorldBackgroundStats().sceneRevision==first.sceneRevision);
            if(city==0) assert(SaveFrameBitmap("../Release/world-reference-street-capital.bmp",ReadFramePixels()));
            if(city==nonpilotCity) {
                const auto& center=world.m_Cities[city];
                assert(!world.IsBackgroundPilot(center.x,center.y));
                const auto ground=ReadFramePixels();
                assert(SaveFrameBitmap("../Release/world-reference-street-other-city.bmp",ground));
                world.SetBackgroundReferenceLook(true);world.Render(1);glFinish();
                assert(ReadFramePixels()==ground);
                world.SetBackgroundReferenceLook(false);
            }
            assert(glGetError()==GL_NO_ERROR);
            std::cout<<"Background city "<<city<<": "<<first.triangles<<" triangles\n";
        }
        Position(world,0);world.Render(1);glFinish();
        const auto originalFrame=ReadFramePixels();
        const auto currentScene=renderer.WorldBackgroundStats();
        Background::BackgroundRenderer::ValidateMesh(world.m_BackgroundMesh);
        renderer.StageWorldBackground(world.m_BackgroundMesh);
        renderer.AdvanceWorldBackgroundUpload();
        world.Render(1);glFinish();
        assert(renderer.WorldBackgroundStats().sceneRevision==currentScene.sceneRevision);
        assert(ReadFramePixels()==originalFrame);
        renderer.CommitWorldBackground(world.m_BackgroundCenterX*4.f,world.m_BackgroundCenterY*4.f);
        world.Render(1);glFinish();
        const auto base=renderer.WorldBackgroundStats();
        assert(base.sceneRevision==currentScene.sceneRevision+1);
        assert(ReadFramePixels()==originalFrame && glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: staged mesh leaves the active frame intact and commits identical pixels\n";
        world.m_CameraX+=.25f;world.Render(1);assert(renderer.WorldBackgroundStats().sceneRevision==base.sceneRevision);
        world.m_CameraX+=8;world.Render(1);assert(renderer.WorldBackgroundStats().sceneRevision>base.sceneRevision);
        world.m_BackgroundPilotEnabled=false;
        auto& site=world.m_Facilities.front();const auto old=site.developmentStage;
        world.m_CameraX=float(site.x);world.m_CameraY=float(site.y);world.Render(1);
        for(const auto& v:world.m_BackgroundMesh.vertices) assert(v.material<26);
        site.developmentStage=WorldContent::DevelopmentStage::Restored;world.Render(1);
        bool restored=false;for(const auto& v:world.m_BackgroundMesh.vertices) restored|=v.material==17 || v.material==19;
        assert(restored);
        site.developmentStage=WorldContent::DevelopmentStage::Advanced;world.Render(1);
        bool advanced=false;for(const auto& v:world.m_BackgroundMesh.vertices) advanced|=v.material==20 || v.material==21;
        assert(advanced);site.developmentStage=old;
        world.m_BackgroundPilotEnabled=true;
        const float seconds=world.m_WorldSeconds;world.m_WorldSeconds=400;world.Render(1);glFinish();
        assert(glGetError()==GL_NO_ERROR);world.m_WorldSeconds=seconds;
        std::cout<<"PASS: roads, paving, curbs, drains and visible unpowered blue inlays across 10 cities, bounded mesh, cache reuse, legacy restoration states and night rendering\n";

        Position(world,0);
        world.Render(1);glFinish();
        const auto linearSearchFrame=ReadFramePixels();
        world.EnableBackgroundPrefetch();
        world.Render(1);glFinish();
        assert(ReadFramePixels()==linearSearchFrame && glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: runtime spatial lookup preserves building signs, reflection and road paint pixels ("
            <<world.m_RoadPaintSegments.size()<<" road segments)\n";
    }
    static void CheckRoadMarkVisibility(PrototypeWorld& world,Renderer& renderer,GLFWwindow* window) {
        auto pick=[&](bool crossing,bool alongX) {
            const PrototypeWorld::RoadPaintSegment* candidate=nullptr;
            float closest=1e10f;
            for(const auto& road:world.m_RoadPaintSegments) {
                if(bool(road.crossingDirection)!=crossing || road.alongX!=alongX || road.bridgeDeck ||
                   road.halfWidth<(crossing?2.5f:3.f)) continue;
                const float station=road.alongX?road.x:road.y;
                if(!crossing && (road.nearJunction || int(std::floor(station))%2==0)) continue;
                const float distance=std::hypot(road.x-world.m_StartX,road.y-world.m_StartY);
                if(distance<closest) {candidate=&road;closest=distance;}
            }
            if(!candidate) std::cerr<<"No generated road fixture: crossing="<<crossing<<" alongX="<<alongX<<'\n';
            assert(candidate);
            return *candidate;
        };
        const auto crossing=pick(true,true),lane=pick(false,false);
        world.m_RoadPaintSegments={crossing};
        world.EnableBackgroundPrefetch();
        const auto frame=[&] {
            world.Render(1.f);
            glFinish();
            assert(GlDiagnostics::Error("road-mark-visibility")==GL_NO_ERROR);
            return ReadFramePixels();
        };
        for(const auto& size:std::array<std::array<int,2>,2>{{{{1280,720}},{{1920,840}}}}) {
            glfwSetWindowSize(window,size[0],size[1]);
            glfwPollEvents();
            glfwGetFramebufferSize(window,&captureWidth,&captureHeight);
            if(captureWidth!=size[0] || captureHeight!=size[1]) std::cerr<<"Framebuffer resize expected "
                <<size[0]<<'x'<<size[1]<<" but got "<<captureWidth<<'x'<<captureHeight<<'\n';
            assert(captureWidth==size[0] && captureHeight==size[1]);
            renderer.Resize(captureWidth,captureHeight);
            world.Resize(captureWidth,captureHeight);
            for(const auto& road:{crossing,lane}) {
                unsigned revisionAtCenter=0;
                // Place the lane/stop marks across the viewport edge using the current metric projection.
                const float edge=captureWidth*.5f;
                const float inset=WorldContent::kTileHalfWidthPixels*.30f;
                const float outside=(road.halfWidth+2.f)*WorldContent::kTileHalfWidthPixels;
                for(float screenX:{0.f,edge+inset,edge-inset,-edge-inset,edge+outside,-edge-outside}) {
                    const float shift=screenX/(2.f*WorldContent::kTileHalfWidthPixels);
                    world.m_CameraX=road.x-shift;
                    world.m_CameraY=road.y+shift;
                    world.m_PlayerX=world.m_CameraX-.2f;
                    world.m_PlayerY=world.m_CameraY+.2f;
                    world.SyncSceneActors();
                    world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,world.ActiveChunkRadius());
                    const bool intersects=std::abs(screenX)<edge+outside;
                    if(intersects!=world.IsRoadPaintVisible(road)) std::cerr<<"Rejected road fixture center x="<<screenX
                        <<" half-width="<<road.halfWidth<<'\n';
                    assert(world.IsRoadPaintVisible(road)==intersects);
                    std::vector<unsigned char> painted,unpainted;
                    unsigned paintedRevision=0,unpaintedRevision=0;
                    for(int attempt=0;attempt<3;++attempt) {
                        world.m_RoadPaintSegments={road};
                        painted=frame();
                        paintedRevision=renderer.WorldBackgroundStats().sceneRevision;
                        world.m_RoadPaintSegments.clear();
                        unpainted=frame();
                        unpaintedRevision=renderer.WorldBackgroundStats().sceneRevision;
                        if(paintedRevision==unpaintedRevision) break;
                    }
                    if(paintedRevision!=unpaintedRevision) std::cerr<<"Mesh keeps changing during pixel comparison\n";
                    assert(paintedRevision==unpaintedRevision);
                    if(screenX==0.f) revisionAtCenter=paintedRevision;
                    int markedPixels=0;
                    for(size_t i=0;i<painted.size();i+=3) {
                        const int delta=std::abs(int(painted[i])-int(unpainted[i]))+
                            std::abs(int(painted[i+1])-int(unpainted[i+1]))+
                            std::abs(int(painted[i+2])-int(unpainted[i+2]));
                        if(delta>=8) ++markedPixels;
                    }
                    if(intersects && markedPixels<=10) std::cerr<<"Missing road mark at "<<road.x<<','<<road.y
                        <<" crossing="<<road.crossingDirection<<" window="<<captureWidth<<'x'<<captureHeight
                        <<" projected centre x="<<screenX<<" paint pixels="<<markedPixels<<'\n';
                    assert(intersects?markedPixels>10:markedPixels==0);
                    if(captureWidth==1920 && screenX==-edge-outside) {
                        if(paintedRevision<=revisionAtCenter) std::cerr<<"Camera sweep did not rebase world mesh\n";
                        assert(paintedRevision>revisionAtCenter);
                    }
                }
            }
        }
        std::cout<<"PASS: generated lane and crossing paint remains visible after its center leaves two aspect ratios and the background mesh rebases\n";
    }
    static void CheckGroundLighting(PrototypeWorld& world,Renderer& renderer) {
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses,access=world.m_BuildingAccess,facilityAccess=world.m_FacilityAccess;
        const auto buildings=world.m_Buildings;
        const auto facilities=world.m_Facilities;
        assert(world.m_GroundLightingEnabled && world.m_BackgroundPilotEnabled && !world.m_BackgroundReferenceLook);
        RendererAssetTests::CheckGroundSpriteReflection(renderer);
        RendererAssetTests::CheckPathLampLighting(renderer);

        auto frame=[&](float seconds) {
            world.m_WorldSeconds=seconds;
            world.Render(1.f);glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        auto changedPixels=[](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b) {
            size_t changed=0;
            for(size_t i=0;i<a.size();i+=3)
                if(std::abs(int(a[i])-int(b[i]))+std::abs(int(a[i+1])-int(b[i+1]))+std::abs(int(a[i+2])-int(b[i+2]))>=6)
                    ++changed;
            return changed;
        };
        auto checkField=[&]() {
            const auto& light=world.m_BackgroundMesh.groundLight;
            assert(light.width>1 && light.height>1 && light.extentX>0 && light.extentY>0);
            assert(light.pixels.size()==size_t(light.width)*light.height*4);
            bool occlusion=false,bounce=false;
            for(size_t i=0;i<light.pixels.size();i+=4) {
                occlusion=occlusion || light.pixels[i]>0;
                bounce=bounce || light.pixels[i+1]>0 || light.pixels[i+2]>0 || light.pixels[i+3]>0;
            }
            assert(occlusion && bounce);
            const float localX=(world.m_CameraX-world.m_BackgroundCenterX)*4.f;
            const float localY=(world.m_CameraY-world.m_BackgroundCenterY)*4.f;
            const int x=(std::max)(0,(std::min)(light.width-1,int((localX-light.minX)/light.extentX*light.width)));
            const int y=(std::max)(0,(std::min)(light.height-1,int((localY-light.minY)/light.extentY*light.height)));
            const size_t pixel=(size_t(y)*light.width+x)*4;
            std::cout<<"GROUND_LIGHT_FIELD camera="<<world.m_CameraX<<','<<world.m_CameraY
                <<" center_occlusion="<<int(light.pixels[pixel])<<" center_bounce="
                <<int(light.pixels[pixel+1])<<','<<int(light.pixels[pixel+2])<<','<<int(light.pixels[pixel+3])<<std::endl;
        };
        const auto positionFrontage=[&](int city) {
            const auto& center=world.m_Cities[city];
            const PrototypeWorld::BuildingParcel* frontage=nullptr;
            float best=1e30f,cameraX=0,cameraY=0;
            for(const auto& parcel:buildings) {
                if(parcel.facingX+parcel.facingY>=0 || !WorldContent::CityContains(city,float(parcel.x),float(parcel.y)))continue;
                const int roadX=parcel.x+parcel.facingX*parcel.roadDistance;
                const int roadY=parcel.y+parcel.facingY*parcel.roadDistance;
                if(world.GetTerrain(roadX,roadY)!=PrototypeWorld::Terrain::Road)continue;
                const int id=parcel.model;
                const auto* model=ModularBuildings::Get(id);assert(model);
                const auto entry=ModularBuildings::MainEntry(id).position;
                const float proxyFront=-ModularBuildings::Envelope(id).y*.5f;
                // The diffuse field uses a conservative footprint. Select a
                // facade whose real front and this footprint are close enough
                // to inspect both the building and its exterior ground at 1x.
                if(std::abs(proxyFront-model->bounds.minimum.y)>3.f)continue;
                const auto local=ModularBuildings::Rotate({entry.x,(std::min)(proxyFront,model->bounds.minimum.y)-1.5f,0},
                    parcel.facingX,parcel.facingY);
                const float x=parcel.x+WorldContent::MetresToTiles(local.x),y=parcel.y+WorldContent::MetresToTiles(local.y);
                if(!world.CanWalk(x,y) || !world.CanWalk(float(roadX),float(roadY)))continue;
                const float dx=x-center.x,dy=y-center.y,score=dx*dx+dy*dy;
                if(score<best) {best=score;frontage=&parcel;cameraX=x;cameraY=y;}
            }
            if(!frontage)std::cerr<<"City "<<city<<" has no walkable, camera-facing building frontage for ground-light inspection\n"<<std::flush;
            assert(frontage);
            world.m_CameraX=cameraX;world.m_CameraY=cameraY;
            world.m_PlayerX=float(frontage->x+frontage->facingX*frontage->roadDistance);
            world.m_PlayerY=float(frontage->y+frontage->facingY*frontage->roadDistance);
            world.SyncSceneActors();world.m_SceneGraph.Cull(cameraX,cameraY,16,1);
            std::cout<<"GROUND_LIGHT_VIEW city="<<city<<" model="<<frontage->model
                <<" root="<<frontage->x<<','<<frontage->y<<" camera="<<cameraX<<','<<cameraY
                <<" player="<<world.m_PlayerX<<','<<world.m_PlayerY<<" pixels_per_metre="<<WorldContent::kPixelsPerMetre<<std::endl;
            return frontage;
        };

        positionFrontage(0);
        const auto day=frame(0.f);
        const auto dayStats=renderer.WorldBackgroundStats();
        checkField();RendererAssetTests::CheckGroundReflectionMask(renderer);
        const auto twilight=frame(175.f);
        const auto night=frame(400.f);
        assert(day!=twilight && twilight!=night);
        assert(renderer.WorldBackgroundStats().sceneRevision==dayStats.sceneRevision);
        assert(renderer.WorldBackgroundStats().geometryRevision==dayStats.geometryRevision);
        assert(SaveFrameBitmap("../Release/world-ground-lighting-day.bmp",day));
        assert(SaveFrameBitmap("../Release/world-ground-lighting-twilight.bmp",twilight));
        assert(SaveFrameBitmap("../Release/world-ground-lighting-night.bmp",night));

        world.m_GroundLightingEnabled=false;
        const auto original=frame(0.f);
        std::cout<<"GROUND_LIGHT_COMPARE city=0 changed_day_pixels="<<changedPixels(day,original)<<std::endl;
        assert(SaveFrameBitmap("../Release/world-ground-lighting-before.bmp",original));
        assert(changedPixels(day,original)>256);
        world.m_GroundLightingEnabled=true;
        assert(frame(0.f)==day);
        world.m_GroundLightingEnabled=false;
        assert(frame(0.f)==original);
        world.m_GroundLightingEnabled=true;

        // Frame a building entrance and the facing road well outside the initial district.
        const int city=world.m_StartCity==1?2:1;
        const auto* frontage=positionFrontage(city);
        assert(!world.IsBackgroundPilot(frontage->x,frontage->y));
        const auto otherCity=frame(0.f);
        checkField();RendererAssetTests::CheckGroundReflectionMask(renderer);
        assert(SaveFrameBitmap("../Release/world-ground-lighting-other-city.bmp",otherCity));
        world.m_GroundLightingEnabled=false;
        const auto otherOriginal=frame(0.f);
        std::cout<<"GROUND_LIGHT_COMPARE city="<<city<<" changed_day_pixels="<<changedPixels(otherCity,otherOriginal)<<std::endl;
        assert(SaveFrameBitmap("../Release/world-ground-lighting-other-city-before.bmp",otherOriginal));
        assert(changedPixels(otherCity,otherOriginal)>256);
        world.m_GroundLightingEnabled=true;
        assert(frame(0.f)==otherCity);

        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads);
        assert(world.m_BuildingAccess==access && world.m_FacilityAccess==facilityAccess);
        assert(world.m_Buildings.size()==buildings.size() && world.m_Facilities.size()==facilities.size());
        for(size_t i=0;i<buildings.size();++i) {
            const auto& a=buildings[i];const auto& b=world.m_Buildings[i];
            assert(a.x==b.x && a.y==b.y && a.facingX==b.facingX && a.facingY==b.facingY &&
                a.appearance==b.appearance && a.architectureSeed==b.architectureSeed && a.developmentStage==b.developmentStage);
        }
        for(size_t i=0;i<facilities.size();++i) {
            const auto& a=facilities[i];const auto& b=world.m_Facilities[i];
            assert(a.x==b.x && a.y==b.y && a.type==b.type &&
                a.architectureSeed==b.architectureSeed && a.developmentStage==b.developmentStage);
        }
        std::cout<<"PASS: ground material reflection mask, building proximity lighting, day/twilight/night cache reuse and exact toggle restore in two cities; "
            <<changedPixels(day,original)<<" changed day pixels\n";
    }
    static void CheckJunctionPilot(PrototypeWorld& world,Renderer& renderer) {
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses,access=world.m_BuildingAccess,facilityAccess=world.m_FacilityAccess;
        const auto buildings=world.m_Buildings;const auto facilities=world.m_Facilities;
        assert(world.m_BackgroundPilotHalfX>0 && world.m_BackgroundPilotHalfY>0);
        assert(world.m_BackgroundPilotHalfX<=13 && world.m_BackgroundPilotHalfY<=13);
        const auto place=world.BackgroundPilotLocation();
        assert(world.IsBackgroundPilot(place[0],place[1]));
        assert(!world.IsBackgroundPilot(place[0]+30,place[1]));
        world.FocusBackgroundPilot();world.m_WorldSeconds=0;
        world.m_BackgroundPilotEnabled=false;world.Render(1);glFinish();const auto before=ReadFramePixels();
        assert(SaveFrameBitmap("../Release/junction-pilot-before.bmp",before));
        world.m_BackgroundPilotEnabled=true;world.Render(1);glFinish();const auto after=ReadFramePixels();
        assert(SaveFrameBitmap("../Release/junction-pilot-after.bmp",after));
        size_t changes=0;for(size_t i=0;i<after.size();i+=3)
            if(std::abs(int(after[i])-int(before[i]))+std::abs(int(after[i+1])-int(before[i+1]))+std::abs(int(after[i+2])-int(before[i+2]))>18) ++changes;
        assert(changes>2000);
        const auto stats=renderer.WorldBackgroundStats();assert(stats.triangles<200000);
        size_t pilotVertices=0;for(const auto& v:world.m_BackgroundMesh.vertices) if(v.material>=26 && v.material<30) ++pilotVertices;
        assert(pilotVertices>100);
        auto hasLitGuidance=[&]() {
            for(const auto& v:world.m_BackgroundMesh.vertices)
                if(v.emissiveB>0.01f && v.emissiveG>v.emissiveR) return true;
            return false;
        };
        assert(!hasLitGuidance());
        world.Render(1);glFinish();assert(ReadFramePixels()==after);
        assert(renderer.WorldBackgroundStats().sceneRevision==stats.sceneRevision);
        for(int y=place[1]-world.m_BackgroundPilotHalfY;y<=place[1]+world.m_BackgroundPilotHalfY;y++)
            for(int x=place[0]-world.m_BackgroundPilotHalfX;x<=place[0]+world.m_BackgroundPilotHalfX;x++) {
                const int cell=(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;
                if(access[cell] || facilityAccess[cell] || world.m_CrosswalkTiles[cell]) assert(world.CanWalk(float(x),float(y)));
            }
        world.m_WorldSeconds=400;world.Render(1);glFinish();
        assert(SaveFrameBitmap("../Release/junction-pilot-night.bmp",ReadFramePixels()));
        assert(glGetError()==GL_NO_ERROR);world.m_WorldSeconds=0;
        // Verify the real region's boundary, including camera cache rebuilds.
        world.m_CameraX=float(place[0]+world.m_BackgroundPilotHalfX);world.Render(1);glFinish();
        assert(glGetError()==GL_NO_ERROR);
        assert(SaveFrameBitmap("../Release/junction-pilot-boundary.bmp",ReadFramePixels()));
        world.FocusBackgroundPilot();
        world.SetBackgroundReferenceLook(true);
        world.Render(1);glFinish();const auto reference=ReadFramePixels();
        const auto referenceStats=renderer.WorldBackgroundStats();
        assert(glGetError()==GL_NO_ERROR && hasLitGuidance());
        assert(reference!=after && referenceStats.sceneRevision>stats.sceneRevision && referenceStats.triangles<200000);
        assert(SaveFrameBitmap("../Release/junction-reference-day.bmp",reference));
        world.Render(1);glFinish();assert(reference==ReadFramePixels());
        world.m_WorldSeconds=400;world.Render(1);glFinish();
        assert(glGetError()==GL_NO_ERROR && hasLitGuidance());
        assert(SaveFrameBitmap("../Release/junction-reference-night.bmp",ReadFramePixels()));
        world.m_WorldSeconds=0;
        world.SetBackgroundReferenceLook(false);
        world.Render(1);glFinish();assert(!hasLitGuidance() && ReadFramePixels()==after);
        world.SetBackgroundReferenceLook(true);
        for(int i=0;i<3;i++){world.Render(1);glFinish();}
        const auto start=std::chrono::steady_clock::now();
        for(int i=0;i<20;i++){world.Render(1);glFinish();}
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20;
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads);
        assert(world.m_BuildingAccess==access && world.m_FacilityAccess==facilityAccess);
        assert(world.m_Buildings.size()==buildings.size() && world.m_Facilities.size()==facilities.size());
        for(size_t i=0;i<buildings.size();i++) {
            const auto&a=buildings[i];const auto&b=world.m_Buildings[i];
            assert(a.x==b.x && a.y==b.y && a.facingX==b.facingX && a.facingY==b.facingY &&
                a.appearance==b.appearance && a.architectureSeed==b.architectureSeed && a.developmentStage==b.developmentStage);
        }
        for(size_t i=0;i<facilities.size();i++) {
            const auto&a=facilities[i];const auto&b=world.m_Facilities[i];
            assert(a.x==b.x && a.y==b.y && a.type==b.type &&
                a.architectureSeed==b.architectureSeed && a.developmentStage==b.developmentStage);
        }
        std::ofstream metrics("../Release/junction-pilot-metrics.json");
        metrics<<"{\"seed\":"<<world.GetWorldSeed()<<",\"x\":"<<place[0]<<",\"y\":"<<place[1]
            <<",\"halfTilesX\":"<<world.m_BackgroundPilotHalfX<<",\"halfTilesY\":"<<world.m_BackgroundPilotHalfY
            <<",\"triangles\":"<<referenceStats.triangles<<",\"pilotVertices\":"<<pilotVertices
            <<",\"changedPixels\":"<<changes<<",\"meanRenderMs\":"<<ms<<"}";
        std::cout<<"PASS: one real-world junction, reference lighting and reset, unchanged terrain/buildings/access/stages, stable pixels/cache, night/boundary; "
            <<changes<<" changed pixels, "<<referenceStats.triangles<<" triangles, "<<ms<<" ms\n";
    }
    static void CheckDistrictBlock(PrototypeWorld& world,Renderer& renderer) {
        using Terrain=PrototypeWorld::Terrain;
        auto capture=[&](float x,float y,const char* path) {
            Position(world,x,y,1);
            world.Render(1.f);glFinish();
            assert(glGetError()==GL_NO_ERROR);
            assert(renderer.WorldBackgroundStats().triangles>0);
            assert(SaveFrameBitmap(path,ReadFramePixels()));
        };
        int cuts=0;
        struct Crossing {
            float x,y;
            bool alongX;
            const char* output;
        };
        // The current administrative centres define these district boundaries.
        // Select a three-tile road from the simulation footprint before inspecting its mesh.
        auto crossingAt=[&](int city,bool alongX,int nearStation,const char* output) {
            const auto bounds=WorldContent::CityBounds(city,world.m_Layout);
            const auto& layout=WorldContent::CityAt(city,world.m_Layout);
            const int seam=alongX?layout.x:layout.y;
            int best=world.kWorldSide,station=0;
            for(int t=int(alongX?bounds.minY:bounds.minX)+3;t<int(alongX?bounds.maxY:bounds.maxX)-2;++t) {
                bool straight=true;
                for(int along=-3;along<=3 && straight;++along) for(int across=-2;across<=2;++across) {
                    const int x=alongX?seam+along:t+across,y=alongX?t+across:seam+along;
                    const int cell=(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;
                    const bool road=world.GetTerrain(x,y)==Terrain::Road;
                    if(std::abs(across)<=1) straight=straight && road && world.m_RoadClasses[cell]==1 && !world.m_SidewalkTiles[cell];
                    else straight=straight && !road;
                }
                if(straight && std::abs(t-nearStation)<best) {best=std::abs(t-nearStation);station=t;}
            }
            assert(best<world.kWorldSide);
            return Crossing{float(alongX?seam:station),float(alongX?station:seam),alongX,output};
        };
        const Crossing crossings[]={
            crossingAt(4,true,-411,"../Release/district-seam-finished.bmp"),
            crossingAt(3,false,503,"../Release/district-seam-vertical.bmp")
        };
        constexpr float halfWidth=1.5f;
        for(const auto& crossing:crossings) {
            capture(crossing.x,crossing.y,crossing.output);
            const float seam=crossing.alongX?crossing.x:crossing.y;
            const float center=crossing.alongX?crossing.y:crossing.x;
            const float low=center-halfWidth,high=center+halfWidth;
            for(float offset:{-1.375f,-.375f,.125f,.375f,1.375f}) {
                const auto asphalt=SurfaceIntervalsAt(world,crossing.alongX,seam+offset,26);
                const auto road=std::find_if(asphalt.begin(),asphalt.end(),[&](const auto& interval) {
                    return interval.first<center && interval.second>center;
                });
                assert(road!=asphalt.end());
                const bool widthMatches=std::abs(road->first-low)<.004f && std::abs(road->second-high)<.004f;
                if(!widthMatches) std::cerr<<"District pavement at "<<crossing.x<<','<<crossing.y<<" offset "<<offset
                    <<" expected ["<<low<<", "<<high<<"], found ["<<road->first<<", "<<road->second<<"]\n";
                assert(widthMatches);
                const auto curbs=SurfaceIntervalsAt(world,crossing.alongX,seam+offset,28);
                const bool lowCurb=std::any_of(curbs.begin(),curbs.end(),[&](const auto& interval) {
                    return interval.first<low && std::abs(interval.second-low)<.03f;
                });
                const bool highCurb=std::any_of(curbs.begin(),curbs.end(),[&](const auto& interval) {
                    return interval.second>high && std::abs(interval.first-high)<.03f;
                });
                if(!lowCurb || !highCurb) std::cerr<<"District curbs at "<<crossing.x<<','<<crossing.y<<" offset "<<offset
                    <<" edge presence "<<lowCurb<<'/'<<highCurb<<'\n';
                assert(lowCurb && highCurb);
                ++cuts;
            }
        }
        capture(-373.f,-422.f,"../Release/district-block-paving.bmp");
        std::cout<<"PASS: "<<cuts<<" rendered cross-sections across horizontal and vertical district seams, "
            <<halfWidth*8.f<<" m of asphalt and aligned curbs at both edges\n";
    }
    static void CheckWorldCohesion(PrototypeWorld& world,Renderer& renderer) {
        using Terrain=PrototypeWorld::Terrain;
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses,sidewalks=world.m_SidewalkTiles;
        const auto buildingAccess=world.m_BuildingAccess,facilityAccess=world.m_FacilityAccess;
        RendererAssetTests::CheckBackgroundWorldLock(renderer);
        RendererAssetTests::CheckExposedGroundLighting(renderer);
        const int extent=world.kWorldExtent,side=world.kWorldSide;
        auto setView=[&](int cameraX,int cameraY,int actorX,int actorY,bool roadAnchor) {
            world.m_CameraX=float(cameraX);world.m_CameraY=float(cameraY);
            int closest=1000,visiblePaths=0,visibleRoad=0,visibleNatural=0;
            const int scan=roadAnchor?4:8;
            for(int y=actorY-scan;y<=actorY+scan;++y) for(int x=actorX-scan;x<=actorX+scan;++x) {
                const int distance=(x-actorX)*(x-actorX)+(y-actorY)*(y-actorY);
                if(distance>=closest || (roadAnchor && world.GetTerrain(x,y)!=Terrain::Road) ||
                    !world.CanWalk(float(x),float(y))) continue;
                closest=distance;
                world.m_PlayerX=float(x);world.m_PlayerY=float(y);
            }
            assert(closest<1000);
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
            for(int y=cameraY-20;y<=cameraY+20;++y) for(int x=cameraX-20;x<=cameraX+20;++x) {
                float sx,sy;world.WorldToScreen(float(x),float(y),&sx,&sy);
                if(std::abs(sx)>610.f || std::abs(sy)>325.f) continue;
                const auto ground=world.GetTerrain(x,y);
                const int cell=(y+extent)*side+x+extent;
                visiblePaths+=buildingAccess[cell]!=0 || facilityAccess[cell]!=0;
                visibleRoad+=ground==Terrain::Road;
                visibleNatural+=ground==Terrain::Forest || ground==Terrain::Field || ground==Terrain::Mountain;
            }
            std::cout<<"Cohesion view "<<cameraX<<","<<cameraY<<": road "<<visibleRoad
                <<", entrance paths "<<visiblePaths<<", natural "<<visibleNatural<<std::endl;
            assert(visibleRoad>0 && (roadAnchor?visiblePaths>0:visibleNatural>0));
        };
        auto frame=[&](float seconds) {
            world.m_WorldSeconds=seconds;
            world.Render(1.f);glFinish();
            assert(glGetError()==GL_NO_ERROR && renderer.WorldBackgroundStats().triangles>0);
            return ReadFramePixels();
        };
        setView(-373,-422,-380,-428,true);
        frame(0.f);
        const auto day=frame(0.f);
        const auto revision=renderer.WorldBackgroundStats().sceneRevision;
        const auto dusk=frame(185.f);
        assert(day!=dusk && frame(0.f)==day);
        assert(renderer.WorldBackgroundStats().sceneRevision==revision);
        assert(SaveFrameBitmap("../Release/world-cohesion-courtyard-day.bmp",day));
        assert(SaveFrameBitmap("../Release/world-cohesion-courtyard-dusk.bmp",dusk));
        // Anchor the edge view to the nearest road adjoining natural ground in the same city.
        const auto edgeCity=WorldContent::CityBounds(7,world.m_Layout);
        int edgeX=0,edgeY=0,best=INT_MAX;
        for(int y=int(edgeCity.minY);y<=int(edgeCity.maxY);++y) for(int x=int(edgeCity.minX);x<=int(edgeCity.maxX);++x) {
            const int distance=(x-387)*(x-387)+(y-316)*(y-316);
            if(distance>=best || world.GetTerrain(x,y)!=Terrain::Road) continue;
            for(const auto& step:std::array<std::array<int,2>,4>{{{{1,0}},{{-1,0}},{{0,1}},{{0,-1}}}}) {
                const auto neighbor=world.GetTerrain(x+step[0],y+step[1]);
                if(neighbor==Terrain::Forest || neighbor==Terrain::Field || neighbor==Terrain::Mountain) {
                    best=distance;edgeX=x;edgeY=y;break;
                }
            }
        }
        assert(best!=INT_MAX);
        setView(edgeX,edgeY,edgeX,edgeY,false);
        assert(SaveFrameBitmap("../Release/world-cohesion-city-edge.bmp",frame(0.f)));
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads && world.m_SidewalkTiles==sidewalks);
        assert(world.m_BuildingAccess==buildingAccess && world.m_FacilityAccess==facilityAccess);
        std::cout<<"PASS: world-locked surfaces, fixed gameplay camera day/dusk, entrance paths and urban edge\n";
    }
    static void CheckBlockAlleys(PrototypeWorld& world,Renderer& renderer) {
        const int extent=world.kWorldExtent,side=world.kWorldSide;
        const auto index=[&](int x,int y) {return (y+extent)*side+x+extent;};
        constexpr int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
        const int offsets[]={1,side,-1,-side};
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses,sidewalks=world.m_SidewalkTiles;
        const auto buildingAccess=world.m_BuildingAccess,facilityAccess=world.m_FacilityAccess;
        const auto block=world.m_BlockGround,links=world.m_AlleyLinks;
        const auto surfaceEdges=world.m_AlleySurfaceEdges,depths=world.m_AlleyDepthCm;
        const auto buildings=world.m_Buildings;
        const auto facilities=world.m_Facilities;
        assert(block.size()==terrain.size() && links.size()==terrain.size());
        assert(surfaceEdges.size()==terrain.size() && depths.size()==terrain.size());
        constexpr float maximumDepth=Background::AlleySurface::MaximumDepth;
        constexpr int maximumDepthCm=int(maximumDepth*100.f+.5f);
        std::vector<unsigned char> visited(links.size(),0);
        std::vector<int> pending;
        int connections=0,linkedCells=0,shortcuts=0,rampJoins=0;
        int routeX=0,routeY=0,routeDistance=1000000;
        int portalX=0,portalY=0,portalEdge=-1,portalDistance=1000000;
        for(size_t start=0;start<links.size();++start) {
            if(block[start]) assert(!world.HasPlacedStreetProp(start));
            assert(depths[start]<=maximumDepthCm);
            if(!links[start]) assert(!depths[start]);
            if((surfaceEdges[start]&3)==3 && (surfaceEdges[start+1]&6)==6 &&
               (surfaceEdges[start+side]&9)==9 && (surfaceEdges[start+side+1]&12)==12) {
                assert(!depths[start] && !depths[start+1] && !depths[start+side] && !depths[start+side+1]);
            }
            if(roads[start] || sidewalks[start] || world.m_BuildingFootprints[start] ||
                world.m_FacilityFootprints[start]) assert(depths[start]==0);
            if(!depths[start] && surfaceEdges[start] && !roads[start] &&
                !world.m_BuildingFootprints[start] && !world.m_FacilityFootprints[start]) {
                const int x=int(start%side)-extent,y=int(start/side)-extent;
                const int distance=(x+368)*(x+368)+(y+452)*(y+452);
                for(int edge=0;edge<4 && distance<portalDistance;++edge) if(surfaceEdges[start]&(1u<<edge)) {
                    const int next=int(start)+offsets[edge];
                    if(!depths[next] || !(surfaceEdges[next]&(1u<<((edge+2)&3)))) continue;
                    if(!world.CanWalk(x+.39f*dx[edge],y+.39f*dy[edge]) ||
                        !world.CanWalk(x+.61f*dx[edge],y+.61f*dy[edge])) continue;
                    portalX=x;portalY=y;portalEdge=edge;portalDistance=distance;
                }
            }
            if(!links[start] || visited[start]) continue;
            int anchors=0;
            pending.clear();
            pending.push_back(int(start));
            visited[start]=1;
            for(size_t head=0;head<pending.size();++head) {
                const int cell=pending[head],x=cell%side-extent,y=cell/side-extent;
                const bool entrance=buildingAccess[cell] || facilityAccess[cell];
                ++linkedCells;
                anchors+=entrance;
                const int distance=(x+368)*(x+368)+(y+452)*(y+452);
                if(!entrance && depths[cell]==maximumDepthCm && distance<routeDistance) {
                    routeX=x;routeY=y;routeDistance=distance;
                }
                assert(!roads[cell] && !sidewalks[cell] && !world.HasPlacedStreetProp(cell) &&
                    !world.m_BuildingFootprints[cell] && !world.m_FacilityFootprints[cell]);
                assert(world.CanWalk(float(x),float(y)));
                int exits=0;
                for(int edge=0;edge<4;++edge) if(links[cell]&(1u<<edge)) {
                    const int next=cell+offsets[edge];
                    assert(next>=0 && size_t(next)<links.size() && (links[next]&(1u<<((edge+2)&3))));
                    assert(surfaceEdges[cell]&(1u<<edge));
                    const int grade=std::abs(int(depths[cell])-int(depths[next]));
                    assert(grade<=7);
                    rampJoins+=grade>0;
                    const auto a=world.AlleyProfileAt(cell),b=world.AlleyProfileAt(next);
                    assert(std::abs(a.seams[edge]-b.seams[(edge+2)&3])<.0001f);
                    for(float lateral:{-.075f,0.f,.075f})
                        assert(world.CanWalk(x+.5f*dx[edge]+lateral*dy[edge],y+.5f*dy[edge]+lateral*dx[edge]));
                    ++exits;
                    ++connections;
                    if(!visited[next]) {visited[next]=1;pending.push_back(next);}
                }
                assert(entrance || exits>=2);
            }
            assert(anchors>=2);
            ++shortcuts;
        }
        assert(shortcuts>0 && connections>0 && rampJoins>0);
        assert(routeDistance<1000000 && portalEdge>=0);

        auto setView=[&](int cameraX,int cameraY,int actorX,int actorY) {
            world.m_CameraX=float(cameraX);world.m_CameraY=float(cameraY);
            int closest=1000;
            for(int y=actorY-4;y<=actorY+4;++y) for(int x=actorX-4;x<=actorX+4;++x) {
                const int distance=(x-actorX)*(x-actorX)+(y-actorY)*(y-actorY);
                if(distance>=closest || !world.CanWalk(float(x),float(y))) continue;
                closest=distance;world.m_PlayerX=float(x);world.m_PlayerY=float(y);
            }
            assert(closest<1000);
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
        };
        auto frame=[&](float time) {
            world.m_WorldSeconds=time;
            world.Render(1.f);glFinish();
            assert(glGetError()==GL_NO_ERROR && renderer.WorldBackgroundStats().triangles>0);
            return ReadFramePixels();
        };
        int pavingTriangles=0,alleyTriangles=0,rampTriangles=0,fasciaTriangles=0;
        float lowestTread=1.f,deepestFascia=0.f;
        constexpr float flatPaving=.12f,flatTread=.126f;
        constexpr float flamedStone=float(Background::PavingFinish::FlamedStone);
        constexpr float granite=float(Background::PavingFinish::Granite);
        constexpr float plain=float(Background::PavingFinish::Plain);
        const auto checkGround=[&]() {
            const auto& mesh=world.m_BackgroundMesh;
            assert(mesh.groundLight.pathLamps.empty());
            for(size_t i=0;i+2<mesh.vertices.size();i+=3) {
                const auto& a=mesh.vertices[i];
                const auto& b=mesh.vertices[i+1];
                const auto& c=mesh.vertices[i+2];
                const int x=world.m_BackgroundCenterX+int(std::floor((a.position.x+b.position.x+c.position.x)/12.f+.5f));
                const int y=world.m_BackgroundCenterY+int(std::floor((a.position.y+b.position.y+c.position.y)/12.f+.5f));
                const int cell=index(x,y);
                if(!(block[cell] || links[cell] || buildingAccess[cell] || facilityAccess[cell]) ||
                    roads[cell] || sidewalks[cell] || world.m_BackgroundCrossings[cell]) continue;
                const float low=(std::min)({a.position.z,b.position.z,c.position.z});
                const float high=(std::max)({a.position.z,b.position.z,c.position.z});
                for(const auto* point:{&a,&b,&c}) {
                    bool streetFixture=false;
                    if(point->material==28.f || point->material==29.f) {
                        const float mx=point->position.x-(x-world.m_BackgroundCenterX)*4.f;
                        const float my=point->position.y-(y-world.m_BackgroundCenterY)*4.f;
                        const float toEdge[]={2.f-mx,2.f-my,2.f+mx,2.f+my};
                        for(int edge=0;edge<4;++edge) {
                            const int next=cell+offsets[edge];
                            using Terrain=PrototypeWorld::Terrain;
                            streetFixture|=toEdge[edge]<=1.441f && roads[next] &&
                                (terrain[next]==Terrain::Road || terrain[next]==Terrain::Bridge) &&
                                !world.m_BridgeApproachPaving[next];
                        }
                    }
                    const float upper=streetFixture?.175f:flatTread+.001f;
                    if(point->position.z>upper || point->material==-3.f)
                        std::cerr<<"Interior surface at "<<x<<","<<y<<" has height "<<point->position.z
                            <<", material "<<point->material<<", finish "<<point->pavingFinish<<"\n";
                    assert(point->position.z<=upper && point->material!=-3.f);
                    assert(point->position.z>=flatPaving-maximumDepth-.001f);
                    assert(point->pavingFinish!=float(Background::PavingFinish::Basalt));
                }
                ++pavingTriangles;
                if(a.pavingFinish==granite) assert(high<=flatPaving+.001f);
                if(a.pavingFinish==flamedStone) {
                    ++alleyTriangles;
                    lowestTread=(std::min)(lowestTread,low);
                    if(a.normal.z>.85f && high-low>.01f) ++rampTriangles;
                } else if(a.material==27.f && a.pavingFinish==plain && low<flatPaving-.03f && a.normal.z<.8f) {
                    ++fasciaTriangles;
                    deepestFascia=(std::max)(deepestFascia,high-low);
                }
            }
        };

        const auto meshHeight=[&](float x,float y,bool stoneOnly) {
            const float localX=(x-world.m_BackgroundCenterX)*4.f;
            const float localY=(y-world.m_BackgroundCenterY)*4.f;
            float height=-1.f;
            const auto& vertices=world.m_BackgroundMesh.vertices;
            for(size_t i=0;i+2<vertices.size();i+=3) {
                const auto& stone=vertices[i];
                if(stone.normal.z<=0.f || (stoneOnly && stone.pavingFinish!=flamedStone)) continue;
                const auto& a=stone.position;
                const auto& b=vertices[i+1].position;
                const auto& c=vertices[i+2].position;
                const float area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
                if(area<=.00001f) continue;
                const float u=((localX-a.x)*(c.y-a.y)-(localY-a.y)*(c.x-a.x))/area;
                const float v=((b.x-a.x)*(localY-a.y)-(b.y-a.y)*(localX-a.x))/area;
                if(u>=-.0001f && v>=-.0001f && u+v<=1.0001f)
                    height=(std::max)(height,a.z+u*(b.z-a.z)+v*(c.z-a.z));
            }
            return height;
        };

        setView(-373,-422,-380,-428);
        const auto court=frame(0.f);
        checkGround();
        assert(SaveFrameBitmap("../Release/world-alley-recess-court-after.bmp",court));
        setView(-368,-452,-368,-452);
        const auto walk=frame(0.f);
        checkGround();
        assert(SaveFrameBitmap("../Release/world-alley-recess-walk-after.bmp",walk));
        const auto walkRevision=renderer.WorldBackgroundStats().sceneRevision;
        const auto dusk=frame(185.f);
        assert(walk!=dusk && renderer.WorldBackgroundStats().sceneRevision==walkRevision);
        assert(SaveFrameBitmap("../Release/world-alley-recess-walk-dusk-after.bmp",dusk));
        setView(-347,-450,-347,-450);
        const auto entry=frame(0.f);
        checkGround();
        assert(SaveFrameBitmap("../Release/world-alley-recess-entry-after.bmp",entry));
        setView(routeX,routeY,routeX,routeY);
        const auto route=frame(0.f);
        assert(int(world.m_PlayerX)==routeX && int(world.m_PlayerY)==routeY);
        checkGround();
        const auto checkTread=[&](float x,float y) {
            assert(world.CanWalk(x,y));
            const float expected=world.AlleyHeightOffsetAt(x,y);
            const float tread=meshHeight(x,y,true);
            assert(std::abs(tread-flatTread-expected)<.004f);
            // A stone triangle at the intended depth does not count if the
            // surrounding flat paving still lies over it.
            assert(std::abs(meshHeight(x,y,false)-tread)<.004f);
            float groundX,groundY,actorX,actorY;
            world.WorldToScreen(x,y,&groundX,&groundY);
            world.ActorWorldToScreen(x,y,&actorX,&actorY);
            const float pixelOffset=expected*CameraProjection::Fixed35().up.z*WorldContent::kPixelsPerMetre;
            assert(std::abs(actorX-groundX)<.001f && std::abs(actorY-groundY-pixelOffset)<.005f);
        };
        checkTread(float(routeX),float(routeY));
        assert(world.AlleyHeightOffsetAt(float(routeX),float(routeY))<=-maximumDepth+.001f);
        const int routeCell=index(routeX,routeY);
        for(int edge=0;edge<4;++edge) if(links[routeCell]&(1u<<edge)) {
            for(float along:{.39f,.495f,.505f,.61f})
                checkTread(routeX+along*dx[edge],routeY+along*dy[edge]);
        }
        assert(world.AlleyHeightOffsetAt(routeX+.45f,routeY+.45f)==0.f);
        // Broad courtyard slabs use a 5.80 m staggered bond. Check the joint
        // and the adjacent plate separately at the same ungraded corner.
        const float sampleY=routeY+.45f;
        const int slabRow=int(std::floor((sampleY*4.-.34)/3.10));
        const double phaseX=.47+(slabRow%2?2.90:0.);
        const float jointX=float((std::round(((routeX+.45)*4.-phaseX)/5.80)*5.80+phaseX)/4.);
        const float plateX=jointX+.02f;
        assert(world.AlleyHeightOffsetAt(jointX,sampleY)==0.f && world.AlleyHeightOffsetAt(plateX,sampleY)==0.f);
        assert(std::abs(meshHeight(jointX,sampleY,false)-(flatPaving-.011f))<.003f);
        assert(std::abs(meshHeight(plateX,sampleY,false)-flatPaving)<.003f);
        assert(SaveFrameBitmap("../Release/world-alley-recess-detail-after.bmp",route));
        setView(portalX,portalY,portalX,portalY);
        frame(0.f);
        for(float along:{.39f,.495f,.505f,.61f}) {
            const float x=portalX+along*dx[portalEdge],y=portalY+along*dy[portalEdge];
            checkTread(x,y);
            if(along<.5f) assert(world.AlleyHeightOffsetAt(x,y)==0.f);
            else assert(world.AlleyHeightOffsetAt(x,y)<0.f);
        }
        assert(pavingTriangles>0 && alleyTriangles>0 && rampTriangles>0 && fasciaTriangles>0);
        assert(lowestTread<=flatTread-maximumDepth+.001f && deepestFascia>=.23f);
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads && world.m_SidewalkTiles==sidewalks);
        assert(world.m_BuildingAccess==buildingAccess && world.m_FacilityAccess==facilityAccess &&
            world.m_BlockGround==block && world.m_AlleyLinks==links &&
            world.m_AlleySurfaceEdges==surfaceEdges && world.m_AlleyDepthCm==depths);
        assert(world.m_Buildings.size()==buildings.size() && world.m_Facilities.size()==facilities.size());
        for(size_t i=0;i<buildings.size();++i) {
            const auto& a=buildings[i];const auto& b=world.m_Buildings[i];
            assert(a.x==b.x && a.y==b.y && a.appearance==b.appearance && a.number==b.number &&
                a.facingX==b.facingX && a.facingY==b.facingY);
        }
        for(size_t i=0;i<facilities.size();++i) {
            const auto& a=facilities[i];const auto& b=world.m_Facilities[i];
            assert(a.x==b.x && a.y==b.y && a.type==b.type && a.number==b.number);
        }
        std::cout<<"PASS: "<<shortcuts<<" connected alley networks, "<<linkedCells<<" linked cells, "
            <<connections/2<<" walkable joins ("<<rampJoins/2<<" graded); "<<pavingTriangles<<" interior triangles, "
            <<alleyTriangles<<" visible alley triangles, "<<rampTriangles<<" ramp triangles and "
            <<fasciaTriangles<<" side triangles; deepest tread "<<flatTread-lowestTread
            <<"m, deepest visible side "<<deepestFascia<<"m, open recess and flush entrance\n";
    }
    static void Position(PrototypeWorld& world,float x,float y,int activeRadius) {
        world.m_PlayerX=world.m_CameraX=x;
        world.m_PlayerY=world.m_CameraY=y;
        world.SyncSceneActors();
        world.m_SceneGraph.Cull(x,y,16,activeRadius);
    }
    static void Position(PrototypeWorld& world,int city) {
        const auto& center=world.m_Cities[city];
        Position(world,float(center.x),float(center.y),1);
    }
    static void PositionSite(PrototypeWorld& world,int type) {
        for(const auto& site:world.m_Facilities) {
            if(site.type!=type) continue;
            world.m_PlayerX=world.m_CameraX=float(site.x+WorldContent::FacilityAccessOffset(site.type).x);
            world.m_PlayerY=world.m_CameraY=float(site.y+WorldContent::FacilityAccessOffset(site.type).y);
            if(type==WorldContent::TypeId(WorldContent::FacilityType::FabricationRepairWorkshop) && !world.m_Residents.empty()) {
                world.m_Residents[0].worldX=world.m_PlayerX+1.5f;
                world.m_Residents[0].worldY=world.m_PlayerY;
            }
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
            std::cout<<"Registered buildings: "<<world.m_Buildings.size()<<"; facilities: "<<world.m_Facilities.size()<<std::endl;
            std::cout<<"Site preview at "<<site.x<<","<<site.y
                <<" type "<<type<<std::endl;
            float probeX=0,probeY=0;world.WorldToScreen(float(site.x),float(site.y),&probeX,&probeY);
            std::cout<<"SITE_PROJECTION origin="<<probeX<<','<<probeY<<" camera="<<world.m_CameraX<<','<<world.m_CameraY
                <<" time="<<world.m_WorldSeconds<<'\n';
            return;
        }
    }
    static void PositionIndustrial(PrototypeWorld& world) {
        const auto& capital=world.m_Cities[0];
        const PrototypeWorld::BuildingParcel* selected=nullptr;
        int best=10000000;
        for(const auto& parcel:world.m_Buildings) {
            if(ModularBuildings::DefinitionAt(parcel.model).category!=ModularBuildings::Category::Industrial)continue;
            const int distance=(parcel.x-capital.x)*(parcel.x-capital.x)+
                (parcel.y-capital.y)*(parcel.y-capital.y);
            if(distance<best) {best=distance;selected=&parcel;}
        }
        if(!selected) return;
        world.m_CameraX=float(selected->x);
        world.m_CameraY=float(selected->y);
        world.m_PlayerX=float(selected->x+
            selected->facingX*selected->roadDistance);
        world.m_PlayerY=float(selected->y+
            selected->facingY*selected->roadDistance);
        world.SyncSceneActors();
        world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
        std::cout<<"Industrial preview at "<<selected->x<<","<<selected->y
            <<" shape "<<selected->appearance<<std::endl;
    }
    static void PositionCoast(PrototypeWorld& world) {
        Position(world,WorldContent::kCoastWest+6.f,225.f,1);
    }
    static void PositionBridge(PrototypeWorld& world) {
        const auto& capital=world.m_Cities[0];
        int bestX=capital.x,bestY=capital.y,best=10000000;
        for(int y=-850;y<=850;++y) for(int x=-850;x<=850;++x) {
            if(world.GetTerrain(x,y)!=PrototypeWorld::Terrain::Bridge ||
               world.GetBaseTerrain(x,y)!=PrototypeWorld::Terrain::Water ||
               !world.m_ProtectedRoads[(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent]) continue;
            int deep=0;
            for(int offset=-3;offset<=3;++offset)
                if(world.GetBaseTerrain(x,y+offset)==PrototypeWorld::Terrain::Water) ++deep;
            if(deep<6) continue;
            const int distance=(x-capital.x)*(x-capital.x)+(y-capital.y)*(y-capital.y);
            if(distance<best) {best=distance; bestX=x; bestY=y;}
        }
        int supports=0,frontTiles=0;
        for(int x=bestX-30;x<=bestX+30;++x)
            for(int y=bestY-30;y<=bestY+30;++y) {
                if(world.GetTerrain(x,y)!=PrototypeWorld::Terrain::Bridge ||
                   world.GetBaseTerrain(x,y)!=PrototypeWorld::Terrain::Water) continue;
                const bool front=world.GetTerrain(x-1,y)!=PrototypeWorld::Terrain::Bridge ||
                    world.GetTerrain(x,y-1)!=PrototypeWorld::Terrain::Bridge;
                if(!front ||
                   world.GetBaseTerrain(x-1,y)!=PrototypeWorld::Terrain::Water ||
                   world.GetBaseTerrain(x,y-1)!=PrototypeWorld::Terrain::Water) continue;
                ++frontTiles;
                const bool alongY=world.GetTerrain(x,y-2)==PrototypeWorld::Terrain::Bridge &&
                    world.GetTerrain(x,y+2)==PrototypeWorld::Terrain::Bridge;
                if((alongY?y:x)%5==0) ++supports;
            }
        std::cout<<"Bridge preview at "<<bestX<<","<<bestY
            <<" front "<<frontTiles<<" supports "<<supports<<std::endl;
        Position(world,float(bestX),float(bestY),1);
    }
    static void PositionVehicleBridge(PrototypeWorld& world) {
        // The general preview can show a footbridge. These checks exercise carriageway paint and dry approaches.
        const auto& capital=world.m_Cities[0];
        const PrototypeWorld::RoadPaintSegment* closest=nullptr;
        float distance=(std::numeric_limits<float>::max)();
        for(const auto& road:world.m_RoadPaintSegments) {
            if(!road.bridgeDeck) continue;
            const int x=int(std::floor(road.x+.5f)),y=int(std::floor(road.y+.5f));
            if(!world.m_BridgeRunTiles[(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent] ||
               world.GetTerrain(x,y)!=PrototypeWorld::Terrain::Bridge ||
               world.GetBaseTerrain(x,y)!=PrototypeWorld::Terrain::Water) continue;
            const float d=std::hypot(road.x-capital.x,road.y-capital.y);
            if(d<distance) {distance=d;closest=&road;}
        }
        assert(closest);
        Position(world,closest->x,closest->y,1);
    }
    static void CheckWorldBridgeFinish(PrototypeWorld& world,Renderer& renderer,bool rebuild=false) {
        using Terrain=PrototypeWorld::Terrain;
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses;
        const auto bridgeTiles=world.m_BridgeRunTiles;
        const auto paint=world.m_RoadPaintSegments;
        const auto bridges=world.m_BridgeSpans;
        const int side=world.kWorldSide,extent=world.kWorldExtent;
        PositionVehicleBridge(world);
        const int bridgeX=int(std::floor(world.m_CameraX+.5f)),bridgeY=int(std::floor(world.m_CameraY+.5f));
        assert(world.GetTerrain(bridgeX,bridgeY)==Terrain::Bridge &&
            world.CanWalk(float(bridgeX),float(bridgeY)));
        if(rebuild) {
            assert(world.m_BridgeRunTiles[(bridgeY+extent)*side+bridgeX+extent]);
            int deckStations=0,roadSeams=0,widthMismatches=0;
            for(const auto& span:bridges) {
                if(!span.vehicle) continue;
                const auto& corner=span.corners;
                const bool alongX=corner[0]==corner[2];
                const int axis=alongX?0:1,cross=1-axis;
                const float station=(corner[axis]+corner[4+axis])*.5f;
                const float center=(corner[cross]+corner[2+cross])*.5f;
                const float halfWidth=(corner[cross]-corner[2+cross])*.5f;
                const float x=alongX?station:center,y=alongX?center:station;
                if(std::abs(x-bridgeX)>16.f || std::abs(y-bridgeY)>16.f) continue;
                auto paintAt=[&](float at) -> const PrototypeWorld::RoadPaintSegment* {
                    const PrototypeWorld::RoadPaintSegment* nearest=nullptr;
                    float distance=halfWidth;
                    for(const auto& line:paint) {
                        if(line.alongX!=alongX || line.nearJunction || line.crossingDirection ||
                            std::abs((alongX?line.x:line.y)-at)>.001f) continue;
                        const float lateral=std::abs((alongX?line.y:line.x)-center);
                        if(lateral>=distance) continue;
                        nearest=&line;distance=lateral;
                    }
                    return nearest;
                };
                const auto* deckPaint=paintAt(station);
                if(!deckPaint || !deckPaint->bridgeDeck) continue;
                assert(std::abs(corner[cross]-corner[6+cross])<.002f);
                assert(std::abs(corner[2+cross]-corner[4+cross])<.002f);
                assert(std::abs((alongX?deckPaint->y:deckPaint->x)-center)<.002f);
                assert(std::abs(deckPaint->halfWidth-halfWidth)<.002f);
                ++deckStations;
                for(float direction:{-1.f,1.f}) {
                    const auto* roadPaint=paintAt(station+direction);
                    if(!roadPaint || world.GetTerrain(int(floorf(roadPaint->x+.5f)),
                        int(floorf(roadPaint->y+.5f)))!=Terrain::Road) continue;
                    if(std::abs((alongX?roadPaint->y:roadPaint->x)-center)>=.002f ||
                        std::abs(roadPaint->halfWidth-halfWidth)>=.002f) {
                        std::cerr<<"Bridge section "<<(alongX?'X':'Y')<<" at "<<x<<","<<y
                            <<" half width "<<halfWidth<<" differs from road paint at "
                            <<roadPaint->x<<","<<roadPaint->y<<" half width "<<roadPaint->halfWidth<<"\n";
                        ++widthMismatches;
                    }
                    ++roadSeams;
                }
            }
            std::cout<<"Bridge lane parity: "<<deckStations<<" deck stations and "<<roadSeams
                <<" dry-road seams, "<<widthMismatches<<" width or alignment mismatches"<<std::endl;
            assert(deckStations>0 && roadSeams>0 && widthMismatches==0);
        }
        auto frame=[&]() {
            world.Render(2.f);glFinish();
            assert(glGetError()==GL_NO_ERROR && renderer.WorldBackgroundStats().triangles>0);
            return ReadFramePixels();
        };
        frame();
        const auto painted=frame();
        world.m_RoadPaintSegments.clear();
        const auto unpainted=frame();
        world.m_RoadPaintSegments=paint;
        assert(painted==frame());

        auto hasRoadAsphalt=[&](float x,float y) {
            const float sampleX=(x-world.m_BackgroundCenterX)*4.f;
            const float sampleY=(y-world.m_BackgroundCenterY)*4.f;
            const auto& vertices=world.m_BackgroundMesh.vertices;
            for(size_t i=0;i<vertices.size();i+=3) {
                const auto& a=vertices[i];const auto& b=vertices[i+1];const auto& c=vertices[i+2];
                if(int(a.material)!=26 || a.normal.z<.9f) continue;
                const float dx1=b.position.x-a.position.x,dy1=b.position.y-a.position.y;
                const float dx2=c.position.x-a.position.x,dy2=c.position.y-a.position.y;
                const float determinant=dx1*dy2-dy1*dx2;
                if(determinant<=.00001f) continue;
                const float localX=sampleX-a.position.x,localY=sampleY-a.position.y;
                const float p=(localX*dy2-localY*dx2)/determinant;
                const float q=(dx1*localY-dy1*localX)/determinant;
                if(p<-.0001f || q<-.0001f || p+q>1.0001f) continue;
                const float u=a.u+p*(b.u-a.u)+q*(c.u-a.u);
                const float v=a.v+p*(b.v-a.v)+q*(c.v-a.v);
                if(std::abs(u-x)<.002f && std::abs(v-y)<.002f) return true;
            }
            return false;
        };

        int asphaltSamples[2]={},mineralSamples[2]={},warmSamples[2]={};
        for(const auto& segment:paint) {
            if(segment.nearJunction || segment.crossingDirection ||
               std::abs(segment.x-bridgeX)>16.f || std::abs(segment.y-bridgeY)>16.f) continue;
            const int x=int(std::floor(segment.x+.5f)),y=int(std::floor(segment.y+.5f));
            const int cell=(y+extent)*side+x+extent;
            const bool deck=world.GetTerrain(x,y)==Terrain::Bridge;
            if(!roads[cell] || (deck && !bridgeTiles[cell])) continue;
            float sx,sy;world.WorldToScreen(segment.x,segment.y,&sx,&sy);
            if(std::abs(sx)>560.f || std::abs(sy)>270.f) continue;
            if(hasRoadAsphalt(segment.x,segment.y)) ++asphaltSamples[deck];
            for(float station:{-.24f,0.f,.24f}) {
                const float wx=segment.x+(segment.alongX?station:0.f);
                const float wy=segment.y+(segment.alongX?0.f:station);
                world.WorldToScreen(wx,wy,&sx,&sy);
                const int screenX=int(std::floor(sx+640.f)),screenY=int(std::floor(sy+360.f));
                for(int py=screenY-2;py<=screenY+2;++py) for(int px=screenX-2;px<=screenX+2;++px) {
                    const size_t pixel=(size_t(py)*1280+px)*3;
                    const int blue=int(painted[pixel])-int(unpainted[pixel]);
                    const int red=int(painted[pixel+2])-int(unpainted[pixel+2]);
                    if(blue-red>=5) ++mineralSamples[deck];
                    if(red-blue>=12) ++warmSamples[deck];
                }
            }
        }
        std::cout<<"Approach and bridge asphalt samples "<<asphaltSamples[0]<<"/"<<asphaltSamples[1]
            <<", mineral paint "<<mineralSamples[0]<<"/"<<mineralSamples[1]
            <<", warm paint "<<warmSamples[0]<<"/"<<warmSamples[1]<<std::endl;
        for(int part=0;part<2;++part) {
            assert(asphaltSamples[part]>0 && mineralSamples[part]>0);
            assert(mineralSamples[part]>warmSamples[part]*2);
        }
        assert(SaveFrameBitmap(rebuild?"../Release/world-rebuild-bridge-after.bmp":
            "../Release/world-finish-bridge-day.bmp",painted));
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads && world.m_BridgeRunTiles==bridgeTiles);
        assert(world.m_BridgeSpans.size()==bridges.size());
        for(size_t i=0;i<bridges.size();++i) {
            assert(world.m_BridgeSpans[i].approach==bridges[i].approach);
            for(int corner=0;corner<8;++corner)
                assert(world.m_BridgeSpans[i].corners[corner]==bridges[i].corners[corner]);
        }
        std::cout<<"PASS: world-locked asphalt and matching lane markings across vehicle bridge and approaches\n";
    }
    static std::vector<std::pair<float,float>> SurfaceIntervalsAt(const PrototypeWorld& world,bool alongX,float station,int material) {
        const float axisOrigin=alongX?float(world.m_BackgroundCenterX):float(world.m_BackgroundCenterY);
        const float sideOrigin=alongX?float(world.m_BackgroundCenterY):float(world.m_BackgroundCenterX);
        const float cut=(station-axisOrigin)*4.f;
        const auto& vertices=world.m_BackgroundMesh.vertices;
        std::vector<std::pair<float,float>> intervals;
        for(size_t i=0;i<vertices.size();i+=3) {
            if(int(vertices[i].material)!=material || vertices[i].normal.z<=.8f) continue;
            float edges[2]={},coordinate[3],lateral[3];
            for(int j=0;j<3;++j) {
                const auto& p=vertices[i+j].position;
                coordinate[j]=alongX?p.x:p.y;
                lateral[j]=alongX?p.y:p.x;
            }
            int crossings=0;
            for(int j=0;j<3;++j) {
                const int k=(j+1)%3;
                if((coordinate[j]<=cut)==(coordinate[k]<=cut)) continue;
                const float t=(cut-coordinate[j])/(coordinate[k]-coordinate[j]);
                edges[crossings++]=lateral[j]+t*(lateral[k]-lateral[j]);
            }
            if(crossings!=2 || edges[0]==edges[1]) continue;
            intervals.emplace_back(sideOrigin+(std::min)(edges[0],edges[1])*.25f,
                sideOrigin+(std::max)(edges[0],edges[1])*.25f);
        }
        std::sort(intervals.begin(),intervals.end());
        std::vector<std::pair<float,float>> merged;
        for(const auto& interval:intervals) {
            if(!merged.empty() && interval.first<=merged.back().second+.001f)
                merged.back().second=(std::max)(merged.back().second,interval.second);
            else merged.push_back(interval);
        }
        return merged;
    }

    static void CheckWorldBridgeSeams(PrototypeWorld& world,Renderer& renderer) {
        using Terrain=PrototypeWorld::Terrain;
        PositionVehicleBridge(world);
        const float mainX=world.m_CameraX,mainY=world.m_CameraY;
        auto frame=[&]() {
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
            world.Render(2.f);glFinish();
            assert(glGetError()==GL_NO_ERROR && renderer.WorldBackgroundStats().triangles>0);
            return ReadFramePixels();
        };
        assert(SaveFrameBitmap("../Release/world-bridge-seams-after.bmp",frame()));

        // Slice the drawn triangles directly. Old paint bounds were already
        // equal even though extra asphalt still extended past them on land.
        int checkedBanks=0,mainBanks=0,asphaltFailures=0,curbFailures=0,beltFailures=0,measuredCuts=0,junctionCuts=0;
        for(const auto& span:world.m_BridgeSpans) {
            if(!span.vehicle || !span.approach) continue;
            const auto& corner=span.corners;
            const bool alongX=corner[0]==corner[2];
            const int axis=alongX?0:1,across=1-axis;
            const float station=(corner[axis]+corner[4+axis])*.5f;
            const float low=corner[2+across],high=corner[across],center=(low+high)*.5f;
            const float mainStation=alongX?mainX:mainY,mainAcross=alongX?mainY:mainX;
            const bool nearMain=std::abs(station-mainStation)<16.f && std::abs(center-mainAcross)<8.f;
            for(int towardBank:{-1,1}) {
                const int next=int(station)+towardBank,mid=int(std::floor(center+.5f));
                if((alongX?world.GetTerrain(next,mid):world.GetTerrain(mid,next))!=Terrain::Road) continue;
                const float seam=station+towardBank*.5f;
                world.m_CameraX=alongX?seam:center;
                world.m_CameraY=alongX?center:seam;
                const auto bank=frame();
                if(nearMain) {
                    ++mainBanks;
                    assert(SaveFrameBitmap(towardBank<0?"../Release/world-bridge-seams-bank-low.bmp":
                        "../Release/world-bridge-seams-bank-high.bmp",bank));
                }
                ++checkedBanks;
                std::vector<float> offsets={-.375f,-.125f,.125f,.375f,.875f};
                for(const auto& paint:world.m_RoadPaintSegments) {
                    if(!paint.bridgeApproach || paint.alongX!=alongX) continue;
                    const float location=alongX?paint.x:paint.y,lateral=alongX?paint.y:paint.x;
                    const float distance=(location-seam)*towardBank;
                    if(distance>1.f && distance<16.f && std::abs(lateral-center)<.004f &&
                       std::abs(paint.halfWidth-(high-low)*.5f)<.004f) offsets.push_back(distance-.125f);
                }
                for(float offset:offsets) {
                    const float cut=seam+towardBank*offset;
                    const int at=int(std::floor(cut+.5f));
                    const int x=alongX?at:mid,y=alongX?mid:at;
                    const int cell=(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;
                    // An approach can itself be the first row of a junction.
                    // Inspect the actual road arm on each side of this cut.
                    const bool junction=world.m_JunctionTiles[cell]!=0;
                    auto openArm=[&](int lateral) {
                        const int ax=alongX?at:lateral,ay=alongX?lateral:at;
                        const int side=(ay+world.kWorldExtent)*world.kWorldSide+ax+world.kWorldExtent;
                        return junction && world.GetTerrain(ax,ay)==Terrain::Road &&
                            world.m_RoadClasses[side] && !world.m_BridgeApproachPaving[side];
                    };
                    const bool openLow=openArm(int(std::floor(low))),openHigh=openArm(int(std::ceil(high)));
                    const auto asphalt=SurfaceIntervalsAt(world,alongX,cut,26);
                    const auto actual=std::find_if(asphalt.begin(),asphalt.end(),[&](const auto& interval) {
                        return interval.first<=center && interval.second>=center;
                    });
                    ++measuredCuts;
                    if(junction) ++junctionCuts;
                    // A real intersecting road stays open. At that seam the
                    // complete deck width must still land within the junction.
                    const bool matches=actual!=asphalt.end() &&
                        (openLow?actual->first<=low-.996f:std::abs(actual->first-low)<.004f) &&
                        (openHigh?actual->second>=high+.996f:std::abs(actual->second-high)<.004f);
                    if(!matches) {
                        ++asphaltFailures;
                        std::cerr<<"Asphalt slice at "<<(alongX?'X':'Y')<<" "<<cut<<" near "<<center
                            <<" expected ["<<low<<", "<<high<<"]";
                        if(actual==asphalt.end()) std::cerr<<", asphalt missing\n";
                        else std::cerr<<", found ["<<actual->first<<", "<<actual->second<<"]\n";
                    }
                    if(!junction && (offset==.375f || offset==.875f)) {
                        const auto curbs=SurfaceIntervalsAt(world,alongX,cut,28);
                        const bool lowCurb=std::any_of(curbs.begin(),curbs.end(),[&](const auto& interval) {
                            return interval.first<low && std::abs(interval.second-low)<.03f;
                        });
                        const bool highCurb=std::any_of(curbs.begin(),curbs.end(),[&](const auto& interval) {
                            return interval.second>high && std::abs(interval.first-high)<.03f;
                        });
                        if(!lowCurb || !highCurb) {
                            ++curbFailures;
                            std::cerr<<"Misplaced approach curb at "<<(alongX?'X':'Y')<<" "<<cut
                                <<" near "<<center<<", present at expected low/high edge "<<lowCurb<<"/"<<highCurb<<"\n";
                        }
                    }
                    if(std::abs(offset)==.375f) {
                        const auto trim=SurfaceIntervalsAt(world,alongX,cut,29);
                        const auto beltAt=[&](float lateral) {
                            return std::any_of(trim.begin(),trim.end(),[&](const auto& interval) {
                                return interval.first<lateral && interval.second>lateral;
                            });
                        };
                        // The inner steel band of the service belt sits .82m
                        // in from the asphalt boundary, clear of deck rails.
                        // The tiled road intentionally clears metal strips
                        // across pedestrian ramps and intersections. On the
                        // deck only the shoulder facing a live arm opens.
                        const bool plain=offset<0.f || (!junction && !world.m_BackgroundCrossings[cell]);
                        if(beltAt(low+.205f)!=(plain && !openLow) ||
                           beltAt(high-.205f)!=(plain && !openHigh)) {
                            ++beltFailures;
                            std::cerr<<"Misplaced service belt at "<<(alongX?'X':'Y')<<" "<<cut<<" near "<<center<<"\n";
                        }
                    }
                }
            }
        }
        std::cout<<"Bridge surface parity: "<<checkedBanks<<" dry banks ("<<mainBanks
            <<" at the main crossing), "<<measuredCuts<<" asphalt cross-sections, "
            <<junctionCuts<<" at genuine junctions, "
            <<asphaltFailures<<"/"<<curbFailures<<"/"<<beltFailures<<" asphalt/curb/belt mismatches"<<std::endl;
        assert(checkedBanks>=4 && mainBanks==2 && asphaltFailures==0 && curbFailures==0 && beltFailures==0);
    }
    static void CheckWorldLand(PrototypeWorld& world,Renderer& renderer) {
        using Terrain=PrototypeWorld::Terrain;
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses;
        const auto buildingAccess=world.m_BuildingAccess;
        const auto facilityAccess=world.m_FacilityAccess;
        const auto sidewalks=world.m_SidewalkTiles;
        struct Scene {
            int x,y;
            Terrain requiredCover;
            const char* output;
        };
        Scene scenes[]={
            {0,0,Terrain::Forest,"../Release/world-land-forest-meadow.bmp"},
            {0,0,Terrain::Mountain,"../Release/world-land-rocky-slope.bmp"},
            {0,0,Terrain::Road,"../Release/world-land-city-edge.bmp"}
        };
        std::array<CameraProjection::Point,49> screenSamples;
        unsigned sample=0;
        for(int row=-3;row<=3;++row)for(int column=-3;column<=3;++column) {
            const float sx=column*(captureWidth*.4f/3.f),sy=row*(captureHeight*.32f/3.f);
            const float sum=(sy+WorldContent::kCameraGroundOffsetPixels)/WorldContent::kTileHalfHeightPixels;
            const float delta=sx/WorldContent::kTileHalfWidthPixels;
            screenSamples[sample++]={(sum+delta)*.5f,(sum-delta)*.5f,0};
        }
        const auto natural=[](Terrain cover) {return cover==Terrain::Forest || cover==Terrain::Field || cover==Terrain::Mountain;};
        for(auto& scene:scenes) {
            const auto searchStarted=std::chrono::steady_clock::now();
            int bestScore=-1,visibleRequired=0,visibleNatural=0,selectedCity=-1;unsigned candidates=0,neighborhoods=0;
            // Keep the original surrounding-land requirements. Only select a
            // representative camera from this seed instead of relying on old
            // coordinates that may now lie inside a regenerated city.
            for(int y=-world.kWorldExtent+32;y<=world.kWorldExtent-32;y+=4)
                for(int x=-world.kWorldExtent+32;x<=world.kWorldExtent-32;x+=4) {
                    const Terrain center=world.GetTerrain(x,y);
                    if(scene.requiredCover==Terrain::Road?center!=Terrain::Road:
                        (center!=Terrain::Forest && center!=Terrain::Field))continue;
                    int edgeCity=-1;
                    if(scene.requiredCover==Terrain::Road) {
                        for(int city=0;city<10;++city)
                            if(std::abs(WorldContent::UrbanFootprintClearance(city,float(x),float(y)))<=8.f) {edgeCity=city;break;}
                        if(edgeCity<0)continue;
                    }
                    ++candidates;
                    int required=0,nature=0,meadow=0,blocked=0,water=0;
                    for(const auto& offset:screenSamples) {
                        const int px=int(std::lround(x+offset.x)),py=int(std::lround(y+offset.y));
                        const Terrain cover=world.GetTerrain(px,py);
                        const int cell=(py+world.kWorldExtent)*world.kWorldSide+px+world.kWorldExtent;
                        required+=cover==scene.requiredCover;nature+=natural(cover);meadow+=cover==Terrain::Field;water+=cover==Terrain::Water;
                        blocked+=world.m_BuildingFootprints[cell] || world.m_FacilityFootprints[cell];
                    }
                    const int contrasting=scene.requiredCover==Terrain::Forest?meadow:
                        scene.requiredCover==Terrain::Mountain?nature-required:nature;
                    if(required==0 || contrasting==0 || water || blocked)continue;
                    const int score=required*contrasting;
                    if(score<=bestScore)continue;
                    int surroundingRequired=0,surroundingNatural=0;++neighborhoods;
                    for(int dy=-20;dy<=20;++dy)for(int dx=-20;dx<=20;++dx) {
                        if(std::abs(dx+dy)>16 || std::abs(dx-dy)>18)continue;
                        const Terrain cover=world.GetTerrain(x+dx,y+dy);
                        surroundingRequired+=cover==scene.requiredCover;surroundingNatural+=natural(cover);
                    }
                    if(surroundingRequired<15 || surroundingNatural<100 || !world.CanWalk(float(x),float(y)))continue;
                    bestScore=score;scene.x=x;scene.y=y;visibleRequired=required;visibleNatural=nature;selectedCity=edgeCity;
                }
            assert(bestScore>=0);
            const double searchMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-searchStarted).count();
            // These are projected terrain-label samples for framing, not a
            // claim that CPU labels prove the rendered material appearance.
            std::cout<<"LAND_SCENE_SELECTION cover="<<int(scene.requiredCover)<<" camera="<<scene.x<<','<<scene.y
                <<" city_edge="<<selectedCity<<" candidate_count="<<candidates<<" neighborhood_checks="<<neighborhoods
                <<" projected_samples=49 projected_required="<<visibleRequired<<" projected_natural="<<visibleNatural
                <<" search_ms="<<searchMs<<std::endl;
            world.m_CameraX=float(scene.x);
            world.m_CameraY=float(scene.y);
            int closest=1000,requiredCells=0,naturalCells=0;
            for(int dy=-20;dy<=20;++dy) for(int dx=-20;dx<=20;++dx) {
                if(std::abs(dx+dy)>16 || std::abs(dx-dy)>18) continue;
                const int x=scene.x+dx,y=scene.y+dy;
                const Terrain cover=world.GetTerrain(x,y);
                if(cover==scene.requiredCover) ++requiredCells;
                if(cover==Terrain::Forest || cover==Terrain::Field || cover==Terrain::Mountain) ++naturalCells;
                if(dx*dx+dy*dy>=closest || !world.CanWalk(float(x),float(y))) continue;
                closest=dx*dx+dy*dy;
                world.m_PlayerX=float(x);
                world.m_PlayerY=float(y);
            }
            std::cout<<"Land scene "<<scene.x<<","<<scene.y<<" cover cells "<<requiredCells
                <<", natural ground cells "<<naturalCells<<std::endl;
            assert(closest<1000 && requiredCells>=15 && naturalCells>=100);
            world.m_WorldSeconds=0.f;
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
            auto frame=[&]() {
                world.Render(2.f);glFinish();
                assert(glGetError()==GL_NO_ERROR);
                return ReadFramePixels();
            };
            frame();
            const auto day=frame();
            assert(SaveFrameBitmap(scene.output,day));
            assert(frame()==day);
            world.m_WorldSeconds=330.f;
            assert(frame()!=day);
        }
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads && world.m_SidewalkTiles==sidewalks);
        assert(world.m_BuildingAccess==buildingAccess && world.m_FacilityAccess==facilityAccess);
        assert(renderer.WorldBackgroundStats().triangles>0);
        std::cout<<"PASS: continuous terrain blending and fixed world coordinates, game captures of forest, rocky slope and urban transition, stable topology under rendering\n";
    }
    static void CheckWorldWater(PrototypeWorld& world,Renderer& renderer) {
        using Terrain=PrototypeWorld::Terrain;
        const auto terrain=world.m_Terrain;
        const auto roads=world.m_RoadClasses;
        const auto bridges=world.m_BridgeSpans;
        const auto bridgeTiles=world.m_BridgeRunTiles;

        auto frame=[&](float time) {
            world.Render(time);glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        auto position=[&](float x,float y,int landX,int landY) {
            world.m_CameraX=x;world.m_CameraY=y;
            world.m_PlayerX=float(landX);world.m_PlayerY=float(landY);
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(x,y,16,1);
            std::cout<<"Water camera at "<<x<<","<<y<<"\n";
        };
        auto difference=[&](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,float x,float y) {
            float sx,sy;world.WorldToScreen(x,y,&sx,&sy);
            const int px=int(sx+640),py=int(sy+360);
            assert(px>=2 && px<1278 && py>=2 && py<718);
            int total=0;
            for(int yy=py-2;yy<=py+2;++yy) for(int xx=px-2;xx<=px+2;++xx)
                for(int channel=0;channel<3;++channel) {
                    const size_t i=(size_t(yy)*1280+xx)*3+channel;
                    total+=std::abs(int(a[i])-int(b[i]));
                }
            return total;
        };

        const float plane[]={-640,-360,640,-360,640,360,-640,360};
        auto coverage=[&](float x,float y,bool water,bool land=false) {
            world.m_CameraX=x;world.m_CameraY=y;
            renderer.SetTerrainCamera(x,y);
            renderer.BeginFrame(2.f);
            renderer.SetWorldLight(DayLighting::At(14.f));
            renderer.DrawRect(0,0,1280,720,.55f,.14f,.08f,1.f);
            if(land) renderer.DrawCoastalGroundQuad(plane);
            if(water) renderer.DrawWaterQuad(plane,WaterBody::World);
            renderer.EndFrame();glFinish();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        unsigned coastProbe=0;
        auto checkCoastEdge=[&](float wetX,float wetY,float dryX,float dryY) {
            assert(world.GetBaseTerrain(int(std::lround(wetX)),int(std::lround(wetY)))!=Terrain::Water);
            const auto dry=coverage(wetX,wetY,false),wet=coverage(wetX,wetY,true);
            const int wetChange=difference(dry,wet,wetX,wetY);
            // An eight-tile inland sample is outside the current metric camera.
            // Capture it at the same screen position instead of sampling beyond
            // the framebuffer or mixing the old and current projection scales.
            const auto inlandDry=coverage(dryX,dryY,false),inlandWet=coverage(dryX,dryY,true);
            const int dryChange=difference(inlandDry,inlandWet,dryX,dryY);
            const std::string probe="../Release/world-water-coast-probe-"+std::to_string(coastProbe++);
            assert(SaveFrameBitmap((probe+"-dry.bmp").c_str(),dry));
            assert(SaveFrameBitmap((probe+"-wet.bmp").c_str(),wet));
            assert(SaveFrameBitmap((probe+"-inland-dry.bmp").c_str(),inlandDry));
            assert(SaveFrameBitmap((probe+"-inland-wet.bmp").c_str(),inlandWet));
            std::cout<<"COAST_COVERAGE wet="<<wetX<<','<<wetY<<" dry="<<dryX<<','<<dryY
                <<" wet_clearance_metres="<<WorldContent::TilesToMetres(WorldContent::CoastClearance(wetX,wetY))
                <<" wet_rgb_sum_5x5="<<wetChange<<" dry_rgb_sum_5x5="<<dryChange<<std::endl;
            assert(wetChange>250);
            assert(dryChange==0);
        };
        const auto westShore=[](float y) {
            return WorldContent::kCoastWest+13.f*std::sin(y*.014f/WorldContent::kGeographyScale+.6f);
        };
        const auto southShore=[](float x) {
            return WorldContent::kCoastSouth+16.f*std::sin(x*.012f/WorldContent::kGeographyScale+.6f);
        };
        // Probe the swash on dry terrain, 2.8 metres inland of the current
        // continuous coast. Positions follow geography, never screenshot colour.
        const float wetWestY=69.f*WorldContent::kGeographyScale,wetWestX=westShore(wetWestY)+.7f;
        const float wetSouthX=343.f*WorldContent::kGeographyScale,wetSouthY=southShore(wetSouthX)-.7f;
        checkCoastEdge(wetWestX,wetWestY,wetWestX+8.f,wetWestY);
        checkCoastEdge(wetSouthX,wetSouthY,wetSouthX,wetSouthY-8.f);
        // Coordinates are seaward only when the respective coast gate opens.
        const float outsideCoasts[][2]={{WorldContent::kCoastWest-20.f,WorldContent::kCoastNorthGate-16.f},
            {0.f,WorldContent::kCoastSouth+20.f}};
        for(const auto& point:outsideCoasts) {
            const auto dry=coverage(point[0],point[1],false),wet=coverage(point[0],point[1],true);
            assert(difference(dry,wet,point[0],point[1])==0);
        }

        // The dry shoreline covers continuous land independently of surface
        // animation. It should leave offshore and inland samples untouched.
        const float westY=225.f*WorldContent::kGeographyScale;
        const float westX=westShore(westY);
        for(const float offset:{-4.f,3.f,10.f,21.f}) {
            const float x=westX+offset;
            const auto base=coverage(x,westY,false),shore=coverage(x,westY,false,true);
            const int change=difference(base,shore,x,westY);
            if(offset>0.f && offset<20.f) assert(change>250);
            else assert(change==0);
        }

        // Select a broad bend away from bridges, then inspect its surface at
        // the current play camera rather than the old overview scale.
        float best=-1.e6f;
        int riverX=0,bankY=0;
        const int firstRiverX=(std::max)(-world.kWorldExtent+32,int(std::ceil(WorldContent::kRiverMinX))+32);
        const int lastRiverX=(std::min)(world.kWorldExtent-32,int(std::floor(WorldContent::kRiverMaxX))-32);
        for(int x=firstRiverX;x<=lastRiverX;x+=3) {
            const float center=world.RiverCenterSmooth(float(x));
            const int y=int(std::floor(center-world.RiverHalfWidthSmooth(float(x))-2.f));
            if(!world.CanWalk(float(x),float(y))) continue;
            bool bridgeNearby=false;
            for(int xx=x-25;xx<=x+25 && !bridgeNearby;++xx) {
                const int riverY=int(std::lround(world.RiverCenterSmooth(float(xx))));
                for(int yy=riverY-7;yy<=riverY+7;++yy)
                    if(world.GetTerrain(xx,yy)==Terrain::Bridge) {bridgeNearby=true;break;}
            }
            if(bridgeNearby) continue;
            const float bend=std::abs(world.RiverCenterSmooth(x-14.f)+world.RiverCenterSmooth(x+14.f)-2.f*center);
            const float score=world.RiverHalfWidthSmooth(float(x))+bend*1.5f;
            if(score>best) {best=score;riverX=x;bankY=y;}
        }
        assert(best>0.f);
        position(float(riverX),world.RiverCenterSmooth(float(riverX)),riverX,bankY);
        world.m_WorldSeconds=0.f;
        world.Render(2.f);glFinish(); // Populate the isolated terrain textures before taking the baseline.
        const auto river=frame(2.f);
        assert(river==frame(2.f));
        const auto riverLater=frame(8.f);
        int movingRiverSamples=0;
        for(int dx=-8;dx<=8;++dx) {
            // Half-metre spacing keeps all 17 independent samples on screen.
            const float x=riverX+dx*.125f;
            if(difference(river,riverLater,x,world.RiverCenterSmooth(x))>60) ++movingRiverSamples;
        }
        assert(movingRiverSamples>=3);
        assert(SaveFrameBitmap("../Release/world-water-river.bmp",river));

        int landingX=0,landingY=0;
        float landingScore=-1.f;
        const auto cell=[&](int x,int y) {return (y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent;};
        for(int x=firstRiverX;x<=lastRiverX;++x) {
            const int center=int(world.RiverCenterSmooth(float(x)));
            for(int y=center-11;y<=center+11;++y) {
                const int here=cell(x,y),landward=y<center?y-1:y+1;
                if(!world.m_RiverRoadLandings[here] || !world.m_RoadClasses[cell(x,landward)] ||
                    !world.CanWalk(float(x),float(y)) || world.m_BackgroundCrossings[here] ||
                    world.m_BuildingAccess[here] || world.m_FacilityAccess[here]) continue;
                const float clearance=world.RiverBankClearance(float(x),float(y));
                if(clearance<2.55f || clearance>3.45f) continue;
                int built=0;
                for(int dy=-8;dy<=8;++dy) for(int dx=-9;dx<=9;++dx) {
                    const int nearbyCell=cell(x+dx,y+dy);
                    built+=world.m_BuildingFootprints[nearbyCell] || world.m_FacilityFootprints[nearbyCell];
                }
                const float score=float(built)-std::abs(clearance-3.f);
                if(score>landingScore) {landingX=x;landingY=y;landingScore=score;}
            }
        }
        assert(landingScore>-1.f);
        position(float(landingX),float(landingY),landingX,landingY);
        assert(SaveFrameBitmap("../Release/world-river-landing.bmp",frame(2.f)));
        int left=landingX,right=landingX;
        while(world.m_RiverRoadLandings[cell(left-1,landingY)]) --left;
        while(world.m_RiverRoadLandings[cell(right+1,landingY)]) ++right;
        const auto asphalt=SurfaceIntervalsAt(world,false,float(landingY)+.125f,26);
        assert(std::none_of(asphalt.begin(),asphalt.end(),[&](const auto& interval) {
            return interval.first<float(right)+.4f && interval.second>float(left)-.4f;
        }));
        const auto& vertices=world.m_BackgroundMesh.vertices;
        assert(std::any_of(vertices.begin(),vertices.end(),[&](const auto& vertex) {
            const float x=world.m_BackgroundCenterX+vertex.position.x*.25f;
            const float y=world.m_BackgroundCenterY+vertex.position.y*.25f;
            return std::abs(x-landingX)<.51f && std::abs(y-landingY)<.51f &&
                vertex.normal.z>.8f && vertex.a>.01f && vertex.a<.99f;
        }));

        const float beachY=westY,beachX=westX;
        int beachPlayerX=int(std::ceil(beachX+3.f));
        while(beachPlayerX<int(beachX)+16 && !world.CanWalk(float(beachPlayerX),beachY)) ++beachPlayerX;
        position(beachX-.5f,beachY,beachPlayerX,int(beachY));
        const auto coast=frame(2.f);
        const auto coastLater=frame(8.f);
        int movingCoastSamples=0;
        for(int dy=-6;dy<=6;++dy) {
            if(difference(coast,coastLater,beachX-1.f,beachY+dy*.125f)>60) ++movingCoastSamples;
        }
        assert(movingCoastSamples>=3 && coast==frame(2.f));
        assert(SaveFrameBitmap("../Release/world-water-coast.bmp",coast));
        world.m_WorldSeconds=177.f;
        const auto sunset=frame(2.f);
        assert(difference(coast,sunset,beachX-1.f,beachY)>100);
        assert(SaveFrameBitmap("../Release/world-water-coast-sunset.bmp",sunset));

        world.m_WorldSeconds=0.f;
        position(beachX+10.f,beachY,beachPlayerX,int(beachY));
        assert(SaveFrameBitmap("../Release/world-coastal-city-west.bmp",frame(2.f)));
        constexpr float southernCityX=480.f*WorldContent::kGeographyScale;
        const float southernCityY=southShore(southernCityX);
        int southCityPlayerY=int(std::floor(southernCityY-9.f));
        while(southCityPlayerY>int(southernCityY)-24 && !world.CanWalk(southernCityX,float(southCityPlayerY))) --southCityPlayerY;
        position(southernCityX,southernCityY-10.f,int(southernCityX),southCityPlayerY);
        assert(SaveFrameBitmap("../Release/world-coastal-city-south.bmp",frame(2.f)));

        constexpr float southernX=343.f*WorldContent::kGeographyScale;
        const float southernY=southShore(southernX);
        int southPlayerY=int(std::floor(southernY-3.f));
        while(southPlayerY>int(southernY)-16 && !world.CanWalk(southernX,float(southPlayerY))) --southPlayerY;
        position(southernX,southernY-1.f,int(southernX),southPlayerY);
        world.m_WorldSeconds=0.f;
        assert(SaveFrameBitmap("../Release/world-water-south.bmp",frame(2.f)));

        PositionBridge(world);
        assert(world.GetTerrain(int(world.m_CameraX),int(world.m_CameraY))==Terrain::Bridge);
        world.m_WorldSeconds=0.f;
        assert(SaveFrameBitmap("../Release/world-water-bridge.bmp",frame(2.f)));
        assert(world.m_Terrain==terrain && world.m_RoadClasses==roads && world.m_BridgeRunTiles==bridgeTiles);
        assert(world.m_BridgeSpans.size()==bridges.size());
        for(size_t i=0;i<bridges.size();++i) {
            assert(world.m_BridgeSpans[i].approach==bridges[i].approach);
            for(int corner=0;corner<8;++corner)
                assert(world.m_BridgeSpans[i].corners[corner]==bridges[i].corners[corner]);
        }
        std::cout<<"PASS: continuous coasts, animated river and sea, river landing paving fades without asphalt, fixed-time stability, sunset lighting and preserved bridge data\n";
    }
};
int main(int argc, char** argv) {
    _set_error_mode(_OUT_TO_STDERR);
    // Remove this optional switch wherever it appears, preserving every existing positional mode.
    for(int i=1;i<argc;) {
        if(std::strcmp(argv[i],"--gl-debug")==0) {
            GlDiagnostics::enabled=true;
            for(int j=i;j<argc;++j)argv[j]=argv[j+1];
            --argc;
        } else ++i;
    }
    const bool livingDiagnostics=argc>1 && std::strcmp(argv[1],"living-diagnostics")==0;
    if(livingDiagnostics)GlDiagnostics::enabled=true;
    const bool ownedVao=argc>1 && std::strcmp(argv[argc-1],"--owned-vao")==0;
    if(ownedVao) --argc;
    const bool backpackCheck=argc>=2 && std::strcmp(argv[1],"player-backpack")==0;
    const bool locomotionCheck=argc>=2 && std::strcmp(argv[1],"player-locomotion")==0;
    const bool playerActions=argc>=2 && std::strcmp(argv[1],"player-actions")==0;
    const bool publicMaps=argc>1 && std::strcmp(argv[1],"public-maps")==0;
    const bool researchMaps=argc>1 && std::strcmp(argv[1],"research-maps")==0;
    const bool infrastructureMaps=argc>1 && std::strcmp(argv[1],"infrastructure-maps")==0;
    const bool lightingMaps=argc>1 && std::strcmp(argv[1],"lighting-maps")==0;
    const bool buildingLighting=argc>1 && std::strcmp(argv[1],"building-lighting")==0;
    const bool wideMaps=argc>1 && (std::strcmp(argv[1],"wide-maps")==0 || publicMaps || researchMaps || infrastructureMaps);
    if(wideMaps) {captureWidth=3840;captureHeight=2160;}
    if(publicMaps || researchMaps || infrastructureMaps) {captureWidth=5760;captureHeight=4608;}
    if(lightingMaps) {captureWidth=5760;captureHeight=4608;}
    if(buildingLighting) {captureWidth=1920;captureHeight=1440;}
    GlfwWindow context(captureWidth,captureHeight,"Render benchmark",false);
    GLFWwindow* window=context.Get();
    if(!window) {std::cerr<<"Failed to create GLFW window"<<std::endl;return 1;}
    glewExperimental=GL_TRUE;
    if(glewInit()!=GLEW_OK) {std::cerr<<"OpenGL loader unavailable"<<std::endl;return 1;}
    GlDiagnostics::Install();
    std::cout<<"OpenGL GPU: "<<glGetString(GL_RENDERER)<<std::endl;
    const auto startup=std::chrono::steady_clock::now();
    GlDiagnostics::Stage("renderer.construct");
    Renderer renderer(captureWidth,captureHeight,(ownedVao || backpackCheck || locomotionCheck || playerActions)?Renderer::VertexArrayState::Owned:Renderer::VertexArrayState::Preserve);
    GlDiagnostics::Check("renderer.construct.complete");
    GlDiagnostics::Stage("renderer.ready");
    const auto assetsReady=std::chrono::steady_clock::now();
    if(!renderer.IsInitialized()) return 2;
    if(!renderer.HasPhotoAssets()) {
        std::cerr<<"Photo assets failed to load"<<std::endl;
        return 5;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-outfit")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        renderer.SetViewZoom(10.f);
        auto capture=[&](int outfit,int bandage,bool beam,int facing,int tool=-1) {
            renderer.BeginFrame(1.f);
            renderer.SetClothing(outfit,bandage,beam);
            renderer.SetHandTool(tool);
            assert(renderer.DrawPlayerModel(0,-8,0,0,facing,0.f,false));
            renderer.EndFrame();
            assert(glGetError()==GL_NO_ERROR);
            return ReadFramePixels();
        };
        auto base=capture(0,0,false,7);
        for(int i=1;i<=3;++i) {
            auto worn=capture(i,0,false,7);
            assert(worn!=base && worn!=capture(i,i,false,7));
            if(argc==3) assert(SaveFrameBitmap((std::string(argv[2])+std::to_string(i)+".bmp").c_str(),worn));
        }
        for(int action=1;action<=7;++action) {
            renderer.SetGesture(action,.46f);
            assert(capture(0,0,false,7)!=base);
        }
        renderer.SetGesture(0,0);
        assert(capture(17,0,false,7)!=capture(1,0,false,7));
        const auto dual=capture(18,0,true,7,ItemArt::Drill);
        assert(dual!=capture(18,0,true,7) && dual!=capture(18,0,true,7,ItemArt::Pick));
        if(argc==3) assert(SaveFrameBitmap((std::string(argv[2])+"dual.bmp").c_str(),dual));
        auto on=capture(0,0,true,7);
        if(argc==3) assert(SaveFrameBitmap((std::string(argv[2])+"beam.bmp").c_str(),on));
        assert(on!=base && base==capture(0,0,false,7));
        assert(capture(0,0,true,3)!=capture(0,0,false,3));
        std::cout<<"PASS: three outfits, wraps, rotating light and off frame\n";
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-weather")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckWeather(world,renderer,argc>=3?argv[2]:nullptr);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-transit")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        {
            PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
            WorldExplorationTests::CheckCar(world,renderer,argc>2?argv[2]:nullptr);
        }
        PrototypeWorld outerStreet(&renderer,captureWidth,captureHeight,1u);
        WorldExplorationTests::CheckStraightRoad(outerStreet,renderer);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-residents")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckResidents(world,renderer,argc>=3?argv[2]:nullptr);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"night-home")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckNightHome(world,renderer,argc>=3?argv[2]:nullptr);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-guard")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckGuards(world,renderer,argc>=3?argv[2]:nullptr);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"world-click")==0) {
        assert(!glfwGetWindowAttrib(window,GLFW_VISIBLE));
        RendererAssetTests::CheckPickCoverage(renderer);
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckWorldClicks(world,renderer);
        return 0;
    }
    if(backpackCheck || locomotionCheck) {
        renderer.BeginFrame(1.f);
        assert(renderer.DrawPlayerModel(0,-8,0,0,7,0.f,false));
        renderer.EndFrame();
        RendererAssetTests::CheckPlayerRig(renderer,locomotionCheck && argc==3?argv[2]:nullptr,true);
        if(backpackCheck && argc==3) RendererAssetTests::CaptureBackpackAction(renderer,argv[2]);
        return 0;
    }
    if(playerActions) {
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CheckPlayerActions(world,renderer,argc==3?argv[2]:nullptr);
        return 0;
    }
    if(argc>=2 && std::strcmp(argv[1],"player-rig")==0) {
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        world.Render(1.f);
        RendererAssetTests::CheckPlayerRig(renderer,argc>2?argv[2]:nullptr);
        return 0;
    }
    const bool closeDoorway=argc>=2 && std::strcmp(argv[1],"world-interior-close")==0;
    const bool warmHome=argc==2 && std::strcmp(argv[1],"profile-home-ready")==0;
    const bool profileInterior=warmHome || (argc==2 && std::strcmp(argv[1],"profile-interior")==0);
    if(profileInterior || closeDoorway || (argc>=2 && std::strcmp(argv[1],"world-interior")==0)) {
        assert(argc<=4);
        if(argc==4 && !RendererAssetTests::LoadHouseCandidate(argv[3])) return 3;
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        if(warmHome) {
            const double begin=glfwGetTime();
            renderer.WarmSceneAssets(true);
            glFinish();
            std::cout<<"HOME prepare_ms "<<(glfwGetTime()-begin)*1000.<<std::endl;
        }
        WorldExplorationTests::CheckInteriorFrame(world,renderer,argc>=3?argv[2]:nullptr,
            closeDoorway?WorldContent::kClosestZoomLevel:WorldContent::kStreetZoomLevel,profileInterior);
        return 0;
    }
    if(argc>=3 && std::strcmp(argv[1],"street-view")==0) {
        const unsigned seed=argc>3?unsigned(std::stoul(argv[3])):20260915u;
        PrototypeWorld world(&renderer,captureWidth,captureHeight,seed);
        if(argc>4 && std::strcmp(argv[4],"shop")==0)WorldExplorationTests::StandOutsideNeighborhoodShop(world);
        world.Render(1.f);glFinish();
        assert(glGetError()==GL_NO_ERROR);
        assert(SaveFrameBitmap(argv[2],ReadFramePixels()));
        return 0;
    }
    if(lightingMaps) {
        assert(argc==3 || (argc==4 && std::strcmp(argv[3],"effects-off")==0));
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CaptureBuildingLightingMaps(world,renderer,argv[2],argc==3);return 0;
    }
    if(buildingLighting) {
        assert(argc==3);RendererAssetTests::CheckBuildingLighting(renderer,argv[2]);return 0;
    }
    if(wideMaps && argc>=3) {
        if(argc>=4)RendererAssetTests::LoadCandidateLibrary(argv[3]);
        PrototypeWorld world(&renderer,captureWidth,captureHeight,20260915u);
        WorldExplorationTests::CaptureWideBuildingMaps(world,renderer,argv[2],publicMaps,researchMaps,infrastructureMaps);return 0;
    }
    if(argc==3 && std::strcmp(argv[1],"pbr-world")==0) {
        RendererAssetTests::LoadCandidateLibrary(argv[2]);
        PrototypeWorld world(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckLivingMap(world,renderer,60);
        WorldExplorationTests::CheckIndustrialMap(world,renderer);return 0;
    }
    if(argc>=2 && argc<=3 && std::strcmp(argv[1],"house-world")==0) {
        if(argc==3 && !RendererAssetTests::LoadHouseCandidate(argv[2])) return 3;
        PrototypeWorld world(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckLivingMap(world,renderer,60);return 0;
    }
    if(argc==4 && std::strcmp(argv[1],"pbr-candidate")==0) {RendererAssetTests::CheckPbrCandidate(renderer,argv[2],std::atoi(argv[3]));return 0;}
    if(argc>1 && std::strcmp(argv[1],"living-model-sample")==0) {RendererAssetTests::CheckLivingModels(renderer,true);return 0;}
    if(livingDiagnostics) {RendererAssetTests::CheckLivingModels(renderer);return 0;}
    if(argc>1 && std::strcmp(argv[1],"model-counts")==0) {
        const unsigned seed=argc>2?unsigned(std::strtoul(argv[2],nullptr,10)):20260915u;
        PrototypeWorld world(&renderer,1280,720,seed);
        WorldExplorationTests::CheckModelCounts(world);return 0;
    }
    if(argc>1 && std::strcmp(argv[1],"industrial-map")==0) {
        PrototypeWorld world(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckIndustrialMap(world,renderer);return 0;
    }
    if(argc>1 && std::strcmp(argv[1],"building-models")==0) {
        RendererAssetTests::CheckLivingModels(renderer);
        RendererAssetTests::CheckPbrTextureFormats(renderer);
        for(auto category:{ModularBuildings::Category::Industrial,ModularBuildings::Category::PublicSafety,
            ModularBuildings::Category::Research,ModularBuildings::Category::Infrastructure})RendererAssetTests::CheckCategoryModels(renderer,category);
        PrototypeWorld world(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckLivingMap(world,renderer);
        WorldExplorationTests::CheckIndustrialMap(world,renderer);WorldExplorationTests::CheckModelCounts(world);return 0;
    }
    if(argc>1 && std::strcmp(argv[1],"living-models")==0) {
        RendererAssetTests::CheckLivingModels(renderer);
        PrototypeWorld world(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckLivingMap(world,renderer);return 0;
    }
    if(argc>1 && std::strcmp(argv[1],"vao-state")==0) {
        GLuint foreignVao=0;
        glGenVertexArrays(1,&foreignVao);
        glBindVertexArray(foreignVao);
        renderer.BeginFrame(0.f);
        renderer.DrawRect(0.f,0.f,64.f,64.f,1.f,1.f,1.f);
        renderer.EndFrame();
        GLint actualVao=0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&actualVao);
        glDeleteVertexArrays(1,&foreignVao);
        assert(actualVao==(ownedVao?0:GLint(foreignVao)));
        assert(glGetError()==GL_NO_ERROR);
        std::cout<<"PASS: expected vertex array binding after scene and post-process draws\n";
        return 0;
    }
    const bool startupOnly=argc>1 && std::strcmp(argv[1],"startup")==0;
    const bool resizeOnly=argc>1 && std::strcmp(argv[1],"resize")==0;
    const bool groundProfile=argc>1 && std::strcmp(argv[1],"ground-profile")==0;
    const bool metricScale=argc>1 && std::strcmp(argv[1],"metric-scale")==0;
    const bool heroFocus=argc>1 && std::strcmp(argv[1],"hero-focus")==0;
    const bool compactWorld=argc>1 && std::strcmp(argv[1],"compact-world")==0;
    const bool provinceWorld=argc>1 && std::strcmp(argv[1],"province-world")==0;
    if(argc>1 && std::strcmp(argv[1],"surfaces")==0) {RendererAssetTests::CheckSurfaces(renderer);return 0;}
    if(argc>1 && std::strcmp(argv[1],"player-shadow")==0) {RendererAssetTests::CheckPlayerShadow(renderer);return 0;}
    const bool backgroundOnly=argc>1 && std::strcmp(argv[1],"world-background")==0;
    const bool roadMarksOnly=argc>1 && std::strcmp(argv[1],"world-road-mark-visibility")==0;
    const bool lightingOnly=argc>1 && std::strcmp(argv[1],"ground-lighting")==0;
    const bool districtOnly=argc>1 && std::strcmp(argv[1],"district-block")==0;
    const bool cohesionOnly=argc>1 && std::strcmp(argv[1],"world-cohesion")==0;
    const bool finishOnly=argc>1 && std::strcmp(argv[1],"world-finish")==0;
    const bool rebuildOnly=argc>1 && std::strcmp(argv[1],"world-rebuild")==0;
    const bool alleysOnly=argc>1 && (std::strcmp(argv[1],"world-alley-recess")==0 ||
        std::strcmp(argv[1],"world-alley-rise")==0 ||
        std::strcmp(argv[1],"world-block-alleys")==0 ||
        std::strcmp(argv[1],"block-frontage")==0 || std::strcmp(argv[1],"world-grade")==0 ||
        std::strcmp(argv[1],"world-block-realism")==0 || std::strcmp(argv[1],"world-block-terraces")==0);
    const bool bridgeSeamsOnly=argc>1 && std::strcmp(argv[1],"world-bridge-seams")==0;
    const bool landOnly=argc>1 && std::strcmp(argv[1],"world-land")==0;
    const bool waterOnly=argc>1 && std::strcmp(argv[1],"world-water")==0;
    const bool junctionOnly=argc>1 && std::strcmp(argv[1],"junction-pilot")==0;
    const bool futureOnly=argc>1 && std::strcmp(argv[1],"future-props")==0;
    const bool previewOnly=junctionOnly || futureOnly || backgroundOnly || roadMarksOnly || lightingOnly || districtOnly || cohesionOnly ||
        alleysOnly || finishOnly || rebuildOnly || bridgeSeamsOnly || landOnly || waterOnly || startupOnly || resizeOnly || groundProfile || metricScale || heroFocus || compactWorld || provinceWorld ||
        (argc>4 && (std::strcmp(argv[4],"preview")==0 || std::strcmp(argv[4],"verify")==0));
    if(!previewOnly || (argc>4 && std::strcmp(argv[4],"verify")==0)) {
        RendererAssetTests::Check(renderer);
        RendererAssetTests::CheckLoop(renderer);
    }
    if(landOnly) RendererAssetTests::CheckLandCover(renderer);
    if(metricScale || heroFocus || compactWorld || provinceWorld) RendererAssetTests::CheckMetricActor(renderer);
    if(finishOnly || rebuildOnly) {
        {
            PrototypeWorld block(&renderer,1280,720,3224230917u);
            WorldExplorationTests::CheckBlockAlleys(block,renderer);
        }
        PrototypeWorld bridge(&renderer,1280,720,20260915u);
        WorldExplorationTests::CheckWorldBridgeFinish(bridge,renderer,rebuildOnly);
        return 0;
    }
    PrototypeWorld world(&renderer,1280,720,(districtOnly || cohesionOnly || alleysOnly)?3224230917u:20260915u);
    const auto worldReady=std::chrono::steady_clock::now();
    if(metricScale) {WorldExplorationTests::CheckMetricScale(world,renderer);return 0;}
    if(heroFocus) {WorldExplorationTests::CheckMetricScale(world,renderer,true);return 0;}
    if(compactWorld) {WorldExplorationTests::CheckCompactWorld(world,renderer);return 0;}
    if(provinceWorld) {WorldExplorationTests::CheckCompactWorld(world,renderer,true);return 0;}
    if(bridgeSeamsOnly) {WorldExplorationTests::CheckWorldBridgeSeams(world,renderer);return 0;}
    if(junctionOnly) {WorldExplorationTests::CheckJunctionPilot(world,renderer);return 0;}
    if(backgroundOnly) {WorldExplorationTests::CheckWorldBackground(world,renderer);return 0;}
    if(roadMarksOnly) {WorldExplorationTests::CheckRoadMarkVisibility(world,renderer,window);return 0;}
    if(lightingOnly) {WorldExplorationTests::CheckGroundLighting(world,renderer);return 0;}
    if(districtOnly) {WorldExplorationTests::CheckDistrictBlock(world,renderer);return 0;}
    if(cohesionOnly) {WorldExplorationTests::CheckWorldCohesion(world,renderer);return 0;}
    if(alleysOnly) {WorldExplorationTests::CheckBlockAlleys(world,renderer);return 0;}
    if(landOnly) {WorldExplorationTests::CheckWorldLand(world,renderer);return 0;}
    if(waterOnly) {WorldExplorationTests::CheckWorldWater(world,renderer);return 0;}
    if(futureOnly) {RendererAssetTests::CheckFutureProps(renderer);WorldExplorationTests::CheckFutureProps(world,renderer);return 0;}
    if(groundProfile) {
        for(int scene=0;scene<3;++scene) {
            if(scene==0) WorldExplorationTests::Position(world,0);
            else if(scene==1) WorldExplorationTests::PositionBridge(world);
            else WorldExplorationTests::PositionCoast(world);
            for(int i=0;i<3;++i) {world.Render(1.f);glFinish();}
            const auto start=std::chrono::steady_clock::now();
            for(int i=0;i<20;++i) {world.Render(1.f+i/60.f);glFinish();}
            assert(glGetError()==GL_NO_ERROR);
            std::cout<<"Ground scene "<<scene<<" render ms: "<<
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20<<std::endl;
        }
        return 0;
    }
    if(resizeOnly) {
        RendererAssetTests::CheckResize(renderer);
        for(const auto& size:std::vector<std::pair<int,int>>{{1280,720},{1920,1080},{640,360},{1024,900},{1280,720}}) {
            const int w=size.first,h=size.second;
            for(bool inspection:{false,true}) {
                const auto layout=GameLayout::ForWindow(w,h,inspection);
                for(const auto& r:{layout.status,layout.equipment,layout.logo,layout.dialogue}) {
                    assert(r.x>=0 && r.y>=0 && r.x+r.width<=w && r.y+r.height<=h);
                }
                const auto panelWidth=int(std::lround(layout.equipment.width/layout.scale));
                for(int i=0;i<GameLayout::MaxActions;++i) {
                    const auto b=GameLayout::MenuButton(i,2,panelWidth,119);
                    assert(b.x>=0 && b.x+b.width<=panelWidth && b.y+b.height<=GameLayout::MenuHeight);
                    assert(layout.equipment.y+layout.equipment.height+std::lround((8+b.y+b.height)*layout.scale)<=h);
                }
                assert(layout.status.x+layout.status.width<=layout.logo.x);
                assert(layout.logo.x+layout.logo.width<=layout.equipment.x);
                assert(std::abs(layout.equipment.x+layout.equipment.width-(w-layout.status.x))<=1);
                assert(std::abs(layout.dialogue.x*2+layout.dialogue.width-w)<=1);
            }
            renderer.Resize(w,h);world.Resize(w,h);world.Render(1.f);glFinish();
            assert(glGetError()==GL_NO_ERROR);
        }
        std::cout<<"PASS: resize GPU buffers, constant pixel scale, responsive HUD bounds, repeated world rendering"<<std::endl;
        return 0;
    }
    if(startupOnly) {
        if(argc>2) {
            renderer.SetViewZoom(WorldContent::SceneZoom(captureWidth,captureHeight,WorldContent::kDefaultZoomLevel));
            world.Resize(int(std::lround(renderer.ViewWidth())),int(std::lround(renderer.ViewHeight())));
            world.Render(1.f);
            if(!SaveFrameBitmap(argv[2],ReadFramePixels())) return 4;
        }
        world.Render(1.f);glFinish();glfwSwapBuffers(window);
        const auto firstFrame=std::chrono::steady_clock::now();
        auto seconds=[](auto duration){return std::chrono::duration<double>(duration).count();};
        std::cout<<"STARTUP assets="<<seconds(assetsReady-startup)<<" world="<<seconds(worldReady-assetsReady)
                 <<" first_frame="<<seconds(firstFrame-startup)<<" seconds"<<std::endl;
        return 0;
    }
    for(int district=0;district<(previewOnly?0:10);++district) {
    WorldExplorationTests::Position(world,district);
    for(int i=0;i<3;++i) { world.Render(1.f); glFinish(); }
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<20;++i) { world.Update(0.31f); world.Render(1.f); glFinish(); }
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20;
    std::cout<<"District "<<district<<" average render ms: "<<ms<<"\n";
    }
    auto capture=[](const char* path) {return SaveFrameBitmap(path,ReadFramePixels());};
    if(argc>2 && std::strcmp(argv[2],"player-closeups")==0) {
        renderer.BeginFrame(1.f);
        const int keys[]={0,1,3,5,7,9,11,13,15};
        for(int state=1;state<=2;++state) for(int sample=0;sample<9;++sample) {
            renderer.SetPlayerAnimation(state,0,keys[sample]);
            renderer.DrawPlayerSprite(-535.f+sample*133.f,state==1?175.f:-165.f,150.f);
        }
        renderer.EndFrame();glFinish();
        return capture(argv[1])?0:4;
    }
    if(argc>2 && std::strcmp(argv[2],"player-motion")==0) {
        for(int sample=0;sample<28;++sample) {
            renderer.BeginFrame(1.f);
            const float phase=float(sample)/28.f;
            for(int state=1;state<=2;++state) for(int direction:{0,2}) {
                renderer.SetPlayerAnimation(state,direction,phase);
                renderer.DrawPlayerSprite(-450.f+(state-1)*300.f+(direction==2?600.f:0.f),
                    -30.f,190.f);
            }
            renderer.EndFrame();glFinish();
            char number[8];std::snprintf(number,sizeof(number),"%02d",sample);
            const std::string path=std::string(argv[1])+"-"+number+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"player-loops")==0) {
        // First column is idle frame zero; subsequent samples cover both feet.
        for(int state=1;state<=2;++state) {
            renderer.BeginFrame(1.f);
            for(int direction=0;direction<8;++direction)
                for(int sample=0;sample<16;++sample) {
                    if(sample==0) renderer.SetPlayerAnimation(state,direction,0);
                    else renderer.SetPlayerAnimation(state,direction,float(sample-1)/15.f);
                    renderer.DrawPlayerSprite(-600.f+sample*80.f,290.f-direction*80.f,64.f);
                }
            renderer.EndFrame();glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(state)+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"players")==0) {
        for(int state=0;state<3;++state) {
            renderer.BeginFrame(1.f);
            for(int direction=0;direction<8;++direction) for(int frame=0;frame<17;++frame) {
                renderer.SetPlayerAnimation(state,direction,frame);
                renderer.DrawPlayerSprite(-580.f+frame*72.f,275.f-direction*86.f,70.f);
            }
            renderer.EndFrame();glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(state)+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"cities")==0) {
        for(int city=0;city<10;++city) {
            WorldExplorationTests::Position(world,city);
            world.Render(1.f);glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(city)+".bmp";
            if(!capture(path.c_str())) return 4;
            std::cout<<"City "<<city<<" road preview saved"<<std::endl;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"coast")==0) WorldExplorationTests::PositionCoast(world);
    else if(argc>2 && std::strcmp(argv[2],"bridge")==0) WorldExplorationTests::PositionBridge(world);
    else if(argc>2 && std::strcmp(argv[2],"industrial")==0)
        WorldExplorationTests::PositionIndustrial(world);
    else if(argc>2 && std::strcmp(argv[2],"site")==0)
        WorldExplorationTests::PositionSite(world,argc>3?std::atoi(argv[3]):0);
    else WorldExplorationTests::Position(world,argc>2 && std::strcmp(argv[2],"city")==0 && argc>3?std::atoi(argv[3]):0);
    if(argc>2 && std::strcmp(argv[2],"future-prop-sheet")==0) {
        renderer.BeginFrame(0);renderer.ResetWorldLight();renderer.DrawRect(0,0,1280,720,.2f,.24f,.27f,1);
        for(int kind=0;kind<4;++kind) for(int state=0;state<3;++state)
            renderer.DrawFutureProp(kind,state,-440+state*440,190-kind*165,220,150);
        renderer.EndFrame();glFinish();
    } else if(argc>2 && std::strcmp(argv[2],"sprites")==0) {
        renderer.BeginFrame(1.f);
        int index=0;
        for(int layer:{5,7,8,11,12,13,23,35,36}) {
            const bool atlas=layer!=11 && layer!=12;
            for(int q=0;q<(atlas?4:1);++q) {
                const float x=-600.f+float(index%16)*80.f;
                const float y=320.f-float(index/16)*86.f;
                renderer.DrawSprite(layer,q,x,y-70.f,64.f,74.f);
                ++index;
            }
        }
        renderer.EndFrame(); glFinish();
    } else { world.Render(1.f); glFinish(); }
    if(argc>4 && std::strcmp(argv[4],"no-ground-shadow")==0) {
        RendererAssetTests::DisableGroundShadowColor(renderer);world.Render(1.f);glFinish();
    }
    if(argc>1 && !capture(argv[1])) return 4;
    return glGetError()==GL_NO_ERROR?0:3;
}
