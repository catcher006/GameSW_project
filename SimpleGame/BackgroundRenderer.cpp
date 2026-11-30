#include "stdafx.h"
#include "BackgroundRenderer.h"
#include "Dependencies/glew.h"
#include <Windows.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>

namespace Background {
namespace {
void Require(bool value,const char* reason) {if(!value) throw std::runtime_error(reason);}
void CheckGL(const char* stage) {
    const GLenum error=glGetError();
    if(error!=GL_NO_ERROR) throw std::runtime_error(std::string(stage)+": OpenGL error "+std::to_string(error));
}
// Restore the caller's draw state so the renderer can coexist with 2D UI and other passes.
struct GLState {
    GLint drawFbo,readFbo,program,vao,arrayBuffer,renderbuffer,activeTexture,viewport[4];
    static constexpr int TextureUnits=7;
    GLint texture2D[TextureUnits],textureArray[TextureUnits],sampler[TextureUnits],depthFunc,cullMode,frontFace;
    GLboolean depth,blend,cull,offset,scissor,stencil,multisample,depthMask,colorMask[4];
    GLint polygonMode[2];
    GLint unpackBuffer,unpack[6];
    GLfloat clearColor[4],offsetFactor,offsetUnits;GLdouble clearDepth,depthRange[2];
    GLState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&drawFbo);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readFbo);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&arrayBuffer);glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE,&activeTexture);glGetIntegerv(GL_VIEWPORT,viewport);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);glGetIntegerv(GL_FRONT_FACE,&frontFace);
        depth=glIsEnabled(GL_DEPTH_TEST);blend=glIsEnabled(GL_BLEND);cull=glIsEnabled(GL_CULL_FACE);offset=glIsEnabled(GL_POLYGON_OFFSET_FILL);
        scissor=glIsEnabled(GL_SCISSOR_TEST);glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpackBuffer);
        stencil=glIsEnabled(GL_STENCIL_TEST);glGetIntegerv(GL_POLYGON_MODE,polygonMode);
        multisample=glIsEnabled(GL_MULTISAMPLE);
        const GLenum unpackKeys[]={GL_UNPACK_ALIGNMENT,GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,GL_UNPACK_IMAGE_HEIGHT,GL_UNPACK_SKIP_IMAGES};
        for(int i=0;i<6;i++) glGetIntegerv(unpackKeys[i],&unpack[i]);
        glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);glGetBooleanv(GL_COLOR_WRITEMASK,colorMask);
        glGetFloatv(GL_COLOR_CLEAR_VALUE,clearColor);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clearDepth);
        glGetDoublev(GL_DEPTH_RANGE,depthRange);
        glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&offsetFactor);glGetFloatv(GL_POLYGON_OFFSET_UNITS,&offsetUnits);
        for(int i=0;i<TextureUnits;i++) {glActiveTexture(GL_TEXTURE0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture2D[i]);glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY,&textureArray[i]);glGetIntegerv(GL_SAMPLER_BINDING,&sampler[i]);}
        glActiveTexture(activeTexture);
    }
    static void Enable(GLenum value,GLboolean enabled) {if(enabled) glEnable(value);else glDisable(value);}
    ~GLState() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,drawFbo);glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);
        glUseProgram(program);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,arrayBuffer);glBindRenderbuffer(GL_RENDERBUFFER,renderbuffer);
        glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glDepthFunc(depthFunc);glCullFace(cullMode);glFrontFace(frontFace);
        Enable(GL_DEPTH_TEST,depth);Enable(GL_BLEND,blend);Enable(GL_CULL_FACE,cull);Enable(GL_POLYGON_OFFSET_FILL,offset);
        Enable(GL_SCISSOR_TEST,scissor);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,unpackBuffer);
        Enable(GL_STENCIL_TEST,stencil);
        Enable(GL_MULTISAMPLE,multisample);
        if(polygonMode[0]==polygonMode[1]) glPolygonMode(GL_FRONT_AND_BACK,polygonMode[0]);
        else {glPolygonMode(GL_FRONT,polygonMode[0]);glPolygonMode(GL_BACK,polygonMode[1]);}
        const GLenum unpackKeys[]={GL_UNPACK_ALIGNMENT,GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,GL_UNPACK_IMAGE_HEIGHT,GL_UNPACK_SKIP_IMAGES};
        for(int i=0;i<6;i++) glPixelStorei(unpackKeys[i],unpack[i]);
        glDepthMask(depthMask);glColorMask(colorMask[0],colorMask[1],colorMask[2],colorMask[3]);
        glClearColor(clearColor[0],clearColor[1],clearColor[2],clearColor[3]);glClearDepth(clearDepth);glPolygonOffset(offsetFactor,offsetUnits);
        glDepthRange(depthRange[0],depthRange[1]);
        for(int i=0;i<TextureUnits;i++) {glActiveTexture(GL_TEXTURE0+i);glBindTexture(GL_TEXTURE_2D,texture2D[i]);glBindTexture(GL_TEXTURE_2D_ARRAY,textureArray[i]);glBindSampler(i,sampler[i]);}
        glActiveTexture(activeTexture);
    }
};
void ResetUnpack() {
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    for(GLenum key:{GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,GL_UNPACK_IMAGE_HEIGHT,GL_UNPACK_SKIP_IMAGES}) glPixelStorei(key,0);
}
bool SamePoint(CameraProjection::Point a,CameraProjection::Point b) {return a.x==b.x && a.y==b.y && a.z==b.z;}
}
struct BackgroundRenderer::Impl {
    using Vertex=RenderVertex;
    using Point=CameraProjection::Point;
    RenderMesh sceneData;
    RenderMesh stagedMesh;
    size_t stagedBytes=0;
    size_t sceneBufferCapacity=0,stagingBufferCapacity=0;
    bool hasStagedMesh=false;
    std::vector<Vertex>& scene=sceneData.vertices;
    std::vector<int>& sceneLayers=sceneData.layers;
    std::array<Point,2>& lampPositions=sceneData.lamps;
    GLuint shader=0,shadowShader=0,vbo=0,vao=0,materials=0,materialNormals=0,materialRoughness=0;
    struct Uniforms {
        GLint shadowClip=-1, clip=-1, light=-1, shadows=-1, screenPass=-1, screenScale=-1, screenOffset=-1;
        GLint sun=-1, surfaceResponse=-1, microNormals=-1, materialMaps=-1, toneMap=-1, groundLighting=-1;
        GLint hasGroundLight=-1, groundLightBounds=-1, hasGroundPathLamps=-1, groundPathLampBounds=-1;
        GLint sunColor=-1, ambient=-1, sunStrength=-1, lamps=-1, lampCount=-1, lampPositions=-1, lampFromWorld=-1;
    } uniforms;
    GLuint sceneFbo=0,sceneColor=0,sceneDepth=0,shadowFbo=0,shadowDepth=0,lampFbo=0,lampDepth=0;
    GLuint aaFbo=0,aaColor=0,aaDepth=0;
    GLuint reflectionMask=0,aaReflectionMask=0,groundLight=0,groundPathLamps=0;
    GLuint screenVbo=0,painterEbo=0,stagingVbo=0;
    std::vector<float> projected;std::vector<GLuint> painterIndices;
    double lastPreparationMs=0;
    bool painterCacheReady=false,lampShadowsReady=false,initialized=false,hasSpace=false;
    unsigned painterCacheBuilds=0,lampShadowPasses=0,sceneRevision=0,geometryRevision=0,appearanceRevision=0;
    int width=1,height=1;
    ULONG_PTR gdiToken=0;HGLRC owner=nullptr;
    RendererConfig config;
    Space space;Appearance appearance;
    void CheckContext() const {Require(initialized && owner==wglGetCurrentContext(),"Background renderer requires its initialized current OpenGL context");}
std::string Read(const std::string& file) {
    std::ifstream input(file);Require(bool(input),file.c_str());
    return std::string(std::istreambuf_iterator<char>(input),{});
}
GLuint Compile(GLenum type,const std::string& source) {
    GLuint s=glCreateShader(type);const char* text=source.c_str();
    glShaderSource(s,1,&text,nullptr);glCompileShader(s);
    GLint okay=0;glGetShaderiv(s,GL_COMPILE_STATUS,&okay);
    if(!okay) {char log[4096]={};glGetShaderInfoLog(s,sizeof(log),nullptr,log);glDeleteShader(s);throw std::runtime_error(log);}
    return s;
}
GLuint Program(const char* fs) {
    GLuint p=glCreateProgram();
    GLuint vs=0,fragment=0;
    try {
        vs=Compile(GL_VERTEX_SHADER,Read(config.shaderDirectory+"/Background.vs"));fragment=Compile(GL_FRAGMENT_SHADER,Read(fs));
        glAttachShader(p,vs);glAttachShader(p,fragment);glLinkProgram(p);
        GLint okay=0;glGetProgramiv(p,GL_LINK_STATUS,&okay);Require(okay!=0,"Shader link failed");
        glDeleteShader(vs);glDeleteShader(fragment);return p;
    } catch(...) {if(vs) glDeleteShader(vs);if(fragment) glDeleteShader(fragment);glDeleteProgram(p);throw;}
}
void InitializeUniforms() {
    const auto location=[this](const char* name) { return glGetUniformLocation(shader,name); };
    uniforms={glGetUniformLocation(shadowShader,"u_ClipFromWorld"),location("u_ClipFromWorld"),
        location("u_LightFromWorld"),location("u_Shadows"),location("u_ScreenPass"),
        location("u_ScreenScale"),location("u_ScreenOffset"),location("u_Sun"),location("u_SurfaceResponse"),
        location("u_MicroNormals"),location("u_MaterialMaps"),location("u_ToneMap"),location("u_GroundLighting"),
        location("u_HasGroundLight"),location("u_GroundLightBounds"),location("u_HasGroundPathLamps"),
        location("u_GroundPathLampBounds"),location("u_SunColor"),location("u_Ambient"),location("u_SunStrength"),
        location("u_Lamps"),location("u_LampCount"),location("u_LampPositions"),location("u_LampFromWorld")};
    glUseProgram(shader);
    const auto eye=CameraProjection::Fixed35().eye;
    glUniform3f(location("u_View"),eye.x,eye.y,eye.z);
    const char* samplers[]={"u_Materials","u_Shadow","u_LampShadow","u_NormalMaps","u_RoughnessMaps",
        "u_GroundLight","u_GroundPathLamps"};
    for(int i=0;i<GLState::TextureUnits;++i) glUniform1i(location(samplers[i]),i);
}
void PreparePainter() {
    if(painterCacheReady) return;
    const auto start=std::chrono::steady_clock::now();
    const CameraProjection::Camera originCamera;
    projected.resize(scene.size()*2);
    for(size_t i=0;i<scene.size();i++) {
        const auto screen=originCamera.Project(scene[i].position);
        projected[i*2]=screen.x/originCamera.pixelsPerMetre;
        projected[i*2+1]=screen.y/originCamera.pixelsPerMetre;
    }
    struct Item {size_t triangle;int layer;float depth;};
    std::vector<Item> order;order.reserve(sceneLayers.size());
    for(size_t i=0;i<sceneLayers.size();i++) {
        Point center={0,0,0};for(int p=0;p<3;p++) center=CameraProjection::Add(center,scene[i*3+p].position);
        order.push_back({i,sceneLayers[i],originCamera.Project(CameraProjection::Scale(center,1.f/3)).z});
    }
    // The existing pipeline draws ground first, then paints objects from back to front.
    // Sorting each triangle strengthens that approach for the new height-aware geometry.
    std::stable_sort(order.begin(),order.end(),[](const Item& a,const Item& b) {
        return a.layer!=b.layer?a.layer<b.layer:a.depth>b.depth;
    });
    painterIndices.clear();painterIndices.reserve(scene.size());
    for(const auto& item:order) for(GLuint p=0;p<3;p++) painterIndices.push_back(GLuint(item.triangle*3)+p);
    glBindBuffer(GL_ARRAY_BUFFER,screenVbo);glBufferData(GL_ARRAY_BUFFER,projected.size()*sizeof(float),projected.data(),GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,painterEbo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,painterIndices.size()*sizeof(GLuint),painterIndices.data(),GL_STREAM_DRAW);
    lastPreparationMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    painterCacheReady=true;
    painterCacheBuilds++;
}
static const int materialSize=512;
std::vector<unsigned char> DecodeMaterial(const std::wstring& relative,int legacyCell=-1) {
    const auto path=config.assetRoot+L"/"+relative;Gdiplus::Bitmap source(path.c_str());
    Require(source.GetLastStatus()==Gdiplus::Ok,"Background material map missing");
    Require(source.GetWidth()==source.GetHeight() && source.GetWidth()>=2,"Material must be square");
    const int side=int(source.GetWidth()),cellSide=legacyCell<0?side:side/2;
    // Clone before filtering: bicubic filtering cannot reach a neighboring atlas cell.
    const Gdiplus::Rect crop(legacyCell<0?0:(legacyCell%2)*cellSide,
        legacyCell<0?0:(legacyCell/2)*cellSide,cellSide,cellSide);
    std::unique_ptr<Gdiplus::Bitmap> isolated(source.Clone(crop,PixelFormat32bppARGB));
    Require(isolated && isolated->GetLastStatus()==Gdiplus::Ok,"Material isolation failed");
    Gdiplus::Bitmap canvas(materialSize,materialSize,PixelFormat32bppARGB);
    {Gdiplus::Graphics g(&canvas);Gdiplus::ImageAttributes edge;edge.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(isolated.get(),Gdiplus::Rect(0,0,materialSize,materialSize),0,0,cellSide,cellSide,Gdiplus::UnitPixel,&edge);}
    Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,materialSize,materialSize);
    Require(canvas.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)==Gdiplus::Ok,"Image decode failed");
    std::vector<unsigned char> pixels(size_t(materialSize)*materialSize*4);
    // OpenGL V=0 is the image bottom; normal green therefore follows world +Y.
    for(int y=0;y<materialSize;y++) std::memcpy(pixels.data()+size_t(y)*materialSize*4,
        static_cast<unsigned char*>(data.Scan0)+ptrdiff_t(materialSize-1-y)*data.Stride,materialSize*4);
    canvas.UnlockBits(&data);return pixels;
}
void FinishMaterialTexture() {
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
    // Array layers never mix, including at the final 1x1 mip level.
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
}
void LoadMaterials() {
    glGenTextures(1,&materials);glBindTexture(GL_TEXTURE_2D_ARRAY,materials);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_SRGB8_ALPHA8,materialSize,materialSize,30,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
    const auto old=Background::PreviewAtlasPaths();const auto folders=Background::PilotMaterialFolders();const auto reference=Background::ReferenceMaterialPaths();
    const auto junction=Background::JunctionPilotMaterialFolders();
    for(int layer=0;layer<30;layer++) {
        const auto pixels=layer<16?DecodeMaterial(old[layer/4],layer%4):layer<20?DecodeMaterial(std::wstring(folders[layer-16])+L"/basecolor.png"):
            layer<22?DecodeMaterial(reference[layer-20]):layer<26?DecodeMaterial(L"Assets/terrain-variants-natural-v2.png",layer-22):
            DecodeMaterial(std::wstring(junction[layer-26])+L"/basecolor.png");
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,materialSize,materialSize,1,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
    }
    FinishMaterialTexture();
    glGenTextures(1,&materialNormals);glBindTexture(GL_TEXTURE_2D_ARRAY,materialNormals);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGB8,materialSize,materialSize,8,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
    for(int layer=0;layer<8;layer++) {
        const auto pixels=DecodeMaterial(std::wstring(layer<4?folders[layer]:junction[layer-4])+L"/normal.png");
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,materialSize,materialSize,1,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
    }
    FinishMaterialTexture();
    glGenTextures(1,&materialRoughness);glBindTexture(GL_TEXTURE_2D_ARRAY,materialRoughness);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_R8,materialSize,materialSize,8,0,GL_RED,GL_UNSIGNED_BYTE,nullptr);
    for(int layer=0;layer<8;layer++) {
        const auto pixels=DecodeMaterial(std::wstring(layer<4?folders[layer]:junction[layer-4])+L"/roughness.png");
        std::vector<unsigned char> red(size_t(materialSize)*materialSize);
        for(size_t i=0;i<red.size();i++) red[i]=pixels[i*4+2];
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,materialSize,materialSize,1,GL_RED,GL_UNSIGNED_BYTE,red.data());
    }
    FinishMaterialTexture();
}
void SetLinearClamp() {
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
}
void ResizeReflectionMask() {
    glBindTexture(GL_TEXTURE_2D,reflectionMask);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER,aaReflectionMask);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_RGBA8,width,height);
}
void CreateReflectionMask() {
    ResetUnpack();
    glGenTextures(1,&reflectionMask);glBindTexture(GL_TEXTURE_2D,reflectionMask);SetLinearClamp();
    glGenRenderbuffers(1,&aaReflectionMask);
    ResizeReflectionMask();
    glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,reflectionMask,0);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Ground reflection framebuffer incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER,aaFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_RENDERBUFFER,aaReflectionMask);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Antialias reflection framebuffer incomplete");
}
void UploadGroundLight(const GroundLightField& field) {
    if(field.pixels.empty() && field.pathLamps.empty()) return;
    ResetUnpack();
    if(!field.pixels.empty()) {
        glActiveTexture(GL_TEXTURE5);
        if(!groundLight) glGenTextures(1,&groundLight);
        glBindTexture(GL_TEXTURE_2D,groundLight);SetLinearClamp();
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,field.width,field.height,0,GL_RGBA,GL_UNSIGNED_BYTE,field.pixels.data());
    }
    if(!field.pathLamps.empty()) {
        glActiveTexture(GL_TEXTURE6);
        if(!groundPathLamps) glGenTextures(1,&groundPathLamps);
        glBindTexture(GL_TEXTURE_2D,groundPathLamps);SetLinearClamp();
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,field.pathLampWidth,field.pathLampHeight,0,GL_RED,GL_UNSIGNED_BYTE,field.pathLamps.data());
    }
}
void Resize(int w,int h) {
    if(w<=0 || h<=0) return;width=w;height=h;
    ResetUnpack();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,sceneColor);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER,sceneDepth);glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
    if(reflectionMask) ResizeReflectionMask();
    glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Scene framebuffer incomplete");
    glBindRenderbuffer(GL_RENDERBUFFER,aaColor);glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_RGBA8,w,h);
    glBindRenderbuffer(GL_RENDERBUFFER,aaDepth);glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_DEPTH_COMPONENT24,w,h);
    glBindFramebuffer(GL_FRAMEBUFFER,aaFbo);Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Antialias framebuffer incomplete");
    
}
void Draw(const CameraProjection::Camera& camera,const DayLighting::State& state,const FrameOptions& options,bool checkStages) {
    if(checkStages) CheckGL("Before render");
    glDepthMask(GL_TRUE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDepthRange(0,1);
    glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    for(int i=0;i<GLState::TextureUnits;i++) glBindSampler(i,0);
    glActiveTexture(GL_TEXTURE0);
    if(options.groundLighting && !reflectionMask) CreateReflectionMask();
    const bool painterMode=options.mode==RenderMode::Composition2D;
    const bool shadows=options.shadows,lampsEnabled=options.lamps,reverse=options.reverseSubmission;
    const float lampStrength=lampsEnabled?state.lamps:0.f;
    const int visibleLampCount=lampStrength>0.f?sceneData.lampCount:0;
    const auto light=CameraProjection::ClipMatrix(CameraProjection::LightFrame(state.direction),camera.center,
        config.sunShadowHalfExtent,config.sunShadowHalfExtent,config.sunShadowDepth);
    glBindVertexArray(vao);glDisableVertexAttribArray(4);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    if(shadows && state.strength>0) {
        glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo);glViewport(0,0,config.sunShadowSize,config.sunShadowSize);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT);
        glUseProgram(shadowShader);glUniformMatrix4fv(uniforms.shadowClip,1,GL_FALSE,light.data());
        glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(2.f,4.f);
        glDrawArrays(GL_TRIANGLES,0,GLsizei(scene.size()));
        glDisable(GL_POLYGON_OFFSET_FILL);
        if(checkStages) CheckGL("Shadow pass");
    }
    std::array<float,32> lampMatrices;
    for(int i=0;i<visibleLampCount;i++) {
        const auto m=DayLighting::LampMatrix(lampPositions[i]);
        std::copy(m.begin(),m.end(),lampMatrices.begin()+i*16);
    }
    // Static geometry and lamp positions let their shadows be reused as time changes.
    if(shadows && visibleLampCount>0 && !lampShadowsReady) {
        glUseProgram(shadowShader);
        glBindFramebuffer(GL_FRAMEBUFFER,lampFbo);glViewport(0,0,config.lampShadowSize,config.lampShadowSize);
        glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(2.f,4.f);
        for(int i=0;i<visibleLampCount;i++) {
            glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,lampDepth,0,i);
            Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Lamp shadow framebuffer incomplete");
            glClear(GL_DEPTH_BUFFER_BIT);
            glUniformMatrix4fv(uniforms.shadowClip,1,GL_FALSE,lampMatrices.data()+i*16);
            glDrawArrays(GL_TRIANGLES,0,GLsizei(scene.size()));
            lampShadowPasses++;
        }
        glDisable(GL_POLYGON_OFFSET_FILL);lampShadowsReady=true;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,options.antialias?aaFbo:sceneFbo);glViewport(0,0,width,height);
    const GLenum targets[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
    glDrawBuffers(options.groundLighting?2:1,targets);
    if(options.antialias) glEnable(GL_MULTISAMPLE);else glDisable(GL_MULTISAMPLE);
    glClearColor(options.transparentBackground?0.f:state.background.x,options.transparentBackground?0.f:state.background.y,
        options.transparentBackground?0.f:state.background.z,options.transparentBackground?0.f:1.f);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    if(options.groundLighting && !options.transparentBackground) {
        const GLfloat empty[]={0,0,0,0};
        glClearBufferfv(GL_COLOR,1,empty);
    }
    glUseProgram(shader);const auto matrix=camera.Matrix(width,height);
    glUniformMatrix4fv(uniforms.clip,1,GL_FALSE,matrix.data());
    glUniformMatrix4fv(uniforms.light,1,GL_FALSE,light.data());
    glUniform1i(uniforms.shadows,shadows);
    glUniform1i(uniforms.screenPass,painterMode);
    const auto basis=CameraProjection::Fixed35();
    const float sx=2*camera.pixelsPerMetre*camera.zoom/width,sy=2*camera.pixelsPerMetre*camera.zoom/height;
    glUniform2f(uniforms.screenScale,sx,sy);
    glUniform2f(uniforms.screenOffset,-CameraProjection::Dot(basis.right,camera.center)*sx,
        -CameraProjection::Dot(basis.up,camera.center)*sy);
    const auto sun=state.direction;
    glUniform3f(uniforms.sun,sun.x,sun.y,sun.z);
    glUniform1i(uniforms.surfaceResponse,options.surfaceResponse);
    glUniform1i(uniforms.microNormals,options.microNormals);
    glUniform1i(uniforms.materialMaps,options.materialMaps);
    glUniform1i(uniforms.toneMap,options.toneMap);
    glUniform1i(uniforms.groundLighting,options.groundLighting);
    const auto& field=sceneData.groundLight;
    glUniform1i(uniforms.hasGroundLight,options.groundLighting && !field.pixels.empty());
    glUniform4f(uniforms.groundLightBounds,field.minX,field.minY,field.extentX,field.extentY);
    glUniform1i(uniforms.hasGroundPathLamps,options.groundLighting && lampsEnabled && !field.pathLamps.empty());
    glUniform4f(uniforms.groundPathLampBounds,field.pathLampMinX,field.pathLampMinY,field.pathLampExtentX,field.pathLampExtentY);
    glUniform3f(uniforms.sunColor,state.sunColor.x,state.sunColor.y,state.sunColor.z);
    glUniform3f(uniforms.ambient,state.ambient.x,state.ambient.y,state.ambient.z);
    glUniform1f(uniforms.sunStrength,state.strength);
    glUniform1f(uniforms.lamps,lampStrength);
    glUniform1i(uniforms.lampCount,visibleLampCount);
    if(visibleLampCount>0) {
        glUniform3fv(uniforms.lampPositions,visibleLampCount,&lampPositions[0].x);
        glUniformMatrix4fv(uniforms.lampFromWorld,visibleLampCount,GL_FALSE,lampMatrices.data());
    }
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D_ARRAY,materials);
    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,shadowDepth);
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,lampDepth);
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D_ARRAY,materialNormals);
    glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D_ARRAY,materialRoughness);
    glActiveTexture(GL_TEXTURE5);glBindTexture(GL_TEXTURE_2D,groundLight);
    glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_2D,groundPathLamps);
    glActiveTexture(GL_TEXTURE0);
    // Both candidates use the same back-face rejection for the opaque test mesh.
    glEnable(GL_CULL_FACE);glCullFace(GL_BACK);glFrontFace(GL_CCW);
    if(painterMode) {
        glDisable(GL_DEPTH_TEST);PreparePainter();glEnableVertexAttribArray(4);
        glDrawElements(GL_TRIANGLES,GLsizei(painterIndices.size()),GL_UNSIGNED_INT,nullptr);
    } else if(reverse) for(int i=int(scene.size())-3;i>=0;i-=3) glDrawArrays(GL_TRIANGLES,i,3);
    else glDrawArrays(GL_TRIANGLES,0,GLsizei(scene.size()));
    glDisableVertexAttribArray(4);
    if(checkStages) CheckGL("World pass");
    if(options.antialias) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,aaFbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,sceneFbo);
        glReadBuffer(GL_COLOR_ATTACHMENT0);glDrawBuffer(GL_COLOR_ATTACHMENT0);
        GLbitfield resolve=GL_COLOR_BUFFER_BIT;
        if(options.resolveDepth) resolve|=GL_DEPTH_BUFFER_BIT;
        glBlitFramebuffer(0,0,width,height,0,0,width,height,resolve,GL_NEAREST);
        if(options.groundLighting) {
            glReadBuffer(GL_COLOR_ATTACHMENT1);glDrawBuffer(GL_COLOR_ATTACHMENT1);
            glBlitFramebuffer(0,0,width,height,0,0,width,height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
            glReadBuffer(GL_COLOR_ATTACHMENT0);glDrawBuffer(GL_COLOR_ATTACHMENT0);
        }
        if(checkStages) CheckGL("Background resolve");
    }
    if(!checkStages) CheckGL("Background frame");
}
void BindGeometryBuffer() {
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,vbo);
    for(int attr=0;attr<4;attr++) {
        const int count[]={3,3,4,3};const size_t offset[]={0,sizeof(Point),2*sizeof(Point),2*sizeof(Point)+4*sizeof(float)};
        glEnableVertexAttribArray(attr);glVertexAttribPointer(attr,count[attr],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offset[attr]));
    }
    glEnableVertexAttribArray(5);glVertexAttribPointer(5,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,roughness)));
    glEnableVertexAttribArray(6);glVertexAttribPointer(6,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,emissiveR)));
    glEnableVertexAttribArray(7);glVertexAttribPointer(7,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,drainageProximity)));
}
void Create() {
    ResetUnpack();
    glActiveTexture(GL_TEXTURE0);
    Gdiplus::GdiplusStartupInput input;Require(Gdiplus::GdiplusStartup(&gdiToken,&input,nullptr)==Gdiplus::Ok,"GDI+ failed");
    shader=Program((config.shaderDirectory+"/Background.fs").c_str());shadowShader=Program((config.shaderDirectory+"/BackgroundShadow.fs").c_str());
    InitializeUniforms();
    glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);
    BindGeometryBuffer();
    glBufferData(GL_ARRAY_BUFFER,scene.size()*sizeof(Vertex),scene.data(),GL_STATIC_DRAW);
    glGenBuffers(1,&screenVbo);glBindBuffer(GL_ARRAY_BUFFER,screenVbo);
    glBufferData(GL_ARRAY_BUFFER,scene.size()*2*sizeof(float),nullptr,GL_STREAM_DRAW);
    glDisableVertexAttribArray(4);glVertexAttribPointer(4,2,GL_FLOAT,GL_FALSE,2*sizeof(float),nullptr);
    glGenBuffers(1,&painterEbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,painterEbo);
    LoadMaterials();
    glGenFramebuffers(1,&sceneFbo);glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);
    glGenTextures(1,&sceneColor);glBindTexture(GL_TEXTURE_2D,sceneColor);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,sceneColor,0);
    glGenRenderbuffers(1,&sceneDepth);glBindRenderbuffer(GL_RENDERBUFFER,sceneDepth);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,sceneDepth);
    glGenFramebuffers(1,&aaFbo);glBindFramebuffer(GL_FRAMEBUFFER,aaFbo);
    glGenRenderbuffers(1,&aaColor);glBindRenderbuffer(GL_RENDERBUFFER,aaColor);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,aaColor);
    glGenRenderbuffers(1,&aaDepth);glBindRenderbuffer(GL_RENDERBUFFER,aaDepth);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,aaDepth);
    Resize(width,height);
    glGenFramebuffers(1,&shadowFbo);glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo);glGenTextures(1,&shadowDepth);glBindTexture(GL_TEXTURE_2D,shadowDepth);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,config.sunShadowSize,config.sunShadowSize,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    const float border[]={1,1,1,1};glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadowDepth,0);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Shadow framebuffer incomplete");
    glGenFramebuffers(1,&lampFbo);glBindFramebuffer(GL_FRAMEBUFFER,lampFbo);
    glGenTextures(1,&lampDepth);glBindTexture(GL_TEXTURE_2D_ARRAY,lampDepth);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_DEPTH_COMPONENT24,config.lampShadowSize,config.lampShadowSize,2,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    glTexParameterfv(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_BORDER_COLOR,border);
    glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
}
void Release() {
    GLuint buffers[]={vbo,screenVbo,painterEbo,stagingVbo};glDeleteBuffers(4,buffers);glDeleteVertexArrays(1,&vao);
    if(shader) glDeleteProgram(shader);if(shadowShader) glDeleteProgram(shadowShader);
    GLuint textures[]={materials,sceneColor,shadowDepth,lampDepth,materialNormals,materialRoughness,reflectionMask,groundLight,groundPathLamps};glDeleteTextures(9,textures);
    GLuint fbos[]={sceneFbo,shadowFbo,lampFbo,aaFbo};glDeleteFramebuffers(4,fbos);
    GLuint renderbuffers[]={sceneDepth,aaColor,aaDepth,aaReflectionMask};glDeleteRenderbuffers(4,renderbuffers);
    if(gdiToken) Gdiplus::GdiplusShutdown(gdiToken);
    shader=shadowShader=vbo=vao=materials=materialNormals=materialRoughness=sceneFbo=sceneColor=sceneDepth=shadowFbo=shadowDepth=lampFbo=lampDepth=screenVbo=painterEbo=0;
    aaFbo=aaColor=aaDepth=0;
    reflectionMask=aaReflectionMask=groundLight=groundPathLamps=0;
    gdiToken=0;owner=nullptr;initialized=hasSpace=painterCacheReady=lampShadowsReady=false;
}
void ResetCPU() {
    sceneData=RenderMesh{};space=Space{};appearance=Appearance{};projected.clear();painterIndices.clear();
    stagedMesh=RenderMesh{};stagingVbo=0;stagedBytes=0;hasStagedMesh=false;
    sceneBufferCapacity=stagingBufferCapacity=0;
    painterCacheBuilds=lampShadowPasses=sceneRevision=geometryRevision=appearanceRevision=0;lastPreparationMs=0;
    shader=shadowShader=vbo=vao=materials=materialNormals=materialRoughness=sceneFbo=sceneColor=sceneDepth=shadowFbo=shadowDepth=lampFbo=lampDepth=screenVbo=painterEbo=0;
    aaFbo=aaColor=aaDepth=0;
    gdiToken=0;owner=nullptr;initialized=hasSpace=painterCacheReady=lampShadowsReady=false;
}
};
BackgroundRenderer::BackgroundRenderer():impl(new Impl) {}
BackgroundRenderer::~BackgroundRenderer() {Shutdown();}
void BackgroundRenderer::Initialize(int w,int h,const RendererConfig& config) {
    Require(!impl->initialized,"Background renderer is already initialized");
    Require(w>0 && h>0 && config.sunShadowSize>0 && config.lampShadowSize>0 &&
        std::isfinite(config.sunShadowHalfExtent+config.sunShadowDepth) && config.sunShadowHalfExtent>0 && config.sunShadowDepth>0,"Invalid renderer configuration");
    Require(wglGetCurrentContext()!=nullptr,"OpenGL context must be current before initialization");
    Require(GLEW_VERSION_3_3!=0,"Background renderer requires initialized GLEW and OpenGL 3.3");
    GLState state;impl->config=config;impl->width=w;impl->height=h;impl->owner=wglGetCurrentContext();
    try {impl->Create();CheckGL("Background renderer initialization");impl->initialized=true;}
    catch(...) {impl->Release();impl->ResetCPU();throw;}
}
void BackgroundRenderer::Shutdown() noexcept {
    if(!impl) return;
    if(impl->owner && impl->owner==wglGetCurrentContext()) impl->Release();
    else if(impl->gdiToken) Gdiplus::GdiplusShutdown(impl->gdiToken);
    impl->ResetCPU();
}
bool BackgroundRenderer::IsInitialized() const {return impl->initialized;}
void BackgroundRenderer::Resize(int w,int h) {
    impl->CheckContext();
    if(w<=0 || h<=0 || (w==impl->width && h==impl->height)) return;
    GLState state;
    impl->Resize(w,h);
}
void BackgroundRenderer::ValidateMesh(const RenderMesh& mesh) {
    Require(mesh.vertices.size()%3==0 && mesh.layers.size()==mesh.vertices.size()/3 && mesh.lampCount>=0 && mesh.lampCount<=2,"Invalid render mesh");
    const auto& ground=mesh.groundLight;
    Require(ground.pixels.empty() || (ground.width>0 && ground.height>0 && ground.extentX>0 && ground.extentY>0 &&
        std::isfinite(ground.minX+ground.minY+ground.extentX+ground.extentY) &&
        ground.pixels.size()==size_t(ground.width)*ground.height*4),"Invalid ground lighting field");
    Require(ground.pathLamps.empty() || (ground.pathLampWidth>0 && ground.pathLampHeight>0 &&
        ground.pathLampExtentX>0 && ground.pathLampExtentY>0 &&
        std::isfinite(ground.pathLampMinX+ground.pathLampMinY+ground.pathLampExtentX+ground.pathLampExtentY) &&
        ground.pathLamps.size()==size_t(ground.pathLampWidth)*ground.pathLampHeight),"Invalid ground path lamp field");
    for(const auto& v:mesh.vertices) Require(std::isfinite(v.position.x+v.position.y+v.position.z+v.normal.x+v.normal.y+v.normal.z+
        v.r+v.g+v.b+v.a+v.u+v.v+v.material+v.roughness+v.normalStrength+v.detailMeters+v.metallic+
        v.emissiveR+v.emissiveG+v.emissiveB+v.occlusion+v.drainageProximity+v.pavingFinish) &&
        v.material<30 && v.metallic>=0 && v.metallic<=1 && v.roughness>=.08f && v.roughness<=1 && v.normalStrength>=0 && v.normalStrength<=1 && v.detailMeters>0 &&
        v.emissiveR>=0 && v.emissiveG>=0 && v.emissiveB>=0 && v.occlusion>=0 && v.occlusion<=1 &&
        v.drainageProximity>=0 && v.drainageProximity<=1 &&
        v.pavingFinish>=0 && v.pavingFinish<=static_cast<float>(PavingFinish::Granite) &&
        (v.pavingFinish==0 || v.material==27.f) &&
        v.normal.x*v.normal.x+v.normal.y*v.normal.y+v.normal.z*v.normal.z>0,
        "Nonfinite or invalid render vertex");
}

void BackgroundRenderer::SetMesh(RenderMesh mesh) {
    impl->CheckContext();
    ValidateMesh(mesh);
    bool geometryChanged=impl->scene.size()!=mesh.vertices.size() || impl->sceneLayers!=mesh.layers || impl->sceneData.lampCount!=mesh.lampCount;
    if(!geometryChanged) for(size_t i=0;i<mesh.vertices.size();i++) if(!SamePoint(impl->scene[i].position,mesh.vertices[i].position) || !SamePoint(impl->scene[i].normal,mesh.vertices[i].normal)) {geometryChanged=true;break;}
    for(int i=0;i<mesh.lampCount;i++) if(!SamePoint(impl->lampPositions[i],mesh.lamps[i])) geometryChanged=true;
    impl->stagedMesh=RenderMesh{};
    impl->hasStagedMesh=false;
    GLState state;impl->sceneData=std::move(mesh);impl->hasSpace=false;
    impl->UploadGroundLight(impl->sceneData.groundLight);
    glBindVertexArray(impl->vao);glBindBuffer(GL_ARRAY_BUFFER,impl->vbo);
    impl->sceneBufferCapacity=impl->scene.size()*sizeof(RenderVertex);
    glBufferData(GL_ARRAY_BUFFER,impl->sceneBufferCapacity,impl->scene.data(),GL_STATIC_DRAW);
    if(geometryChanged) {impl->painterCacheReady=false;impl->lampShadowsReady=false;impl->geometryRevision++;}
    impl->sceneRevision++;impl->appearanceRevision++;CheckGL("Background scene upload");
}

void BackgroundRenderer::StageMesh(RenderMesh mesh) {
    impl->CheckContext();
    if(!impl->stagingVbo) glGenBuffers(1,&impl->stagingVbo);
    const size_t bytes=mesh.vertices.size()*sizeof(RenderVertex);
    if(bytes>impl->stagingBufferCapacity) {
        constexpr size_t granularity=4*1024*1024;
        const size_t capacity=(bytes+granularity-1)/granularity*granularity;
        GLint previous=0;
        glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING,&previous);
        glBindBuffer(GL_COPY_WRITE_BUFFER,impl->stagingVbo);
        glBufferData(GL_COPY_WRITE_BUFFER,capacity,nullptr,GL_STATIC_DRAW);
        glBindBuffer(GL_COPY_WRITE_BUFFER,previous);
        impl->stagingBufferCapacity=capacity;
    }
    impl->stagedMesh=std::move(mesh);
    impl->stagedBytes=0;
    impl->hasStagedMesh=true;
    CheckGL("Stage world background allocation");
}

void BackgroundRenderer::AdvanceMeshUpload() {
    if(!impl->hasStagedMesh) return;
    const size_t bytes=impl->stagedMesh.vertices.size()*sizeof(RenderVertex);
    if(impl->stagedBytes==bytes) return;
    impl->CheckContext();
    // A short transfer keeps the active VBO available while the next cell uploads.
    constexpr size_t bytesPerFrame=512*1024;
    const size_t count=(std::min)(bytesPerFrame,bytes-impl->stagedBytes);
    const auto* data=reinterpret_cast<const char*>(impl->stagedMesh.vertices.data());
    GLint previous=0;
    glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING,&previous);
    glBindBuffer(GL_COPY_WRITE_BUFFER,impl->stagingVbo);
    glBufferSubData(GL_COPY_WRITE_BUFFER,impl->stagedBytes,count,data+impl->stagedBytes);
    glBindBuffer(GL_COPY_WRITE_BUFFER,previous);
    impl->stagedBytes+=count;
    CheckGL("Stage world background transfer");
}

bool BackgroundRenderer::IsStagedMeshUploaded() const {
    return impl->hasStagedMesh && impl->stagedBytes==impl->stagedMesh.vertices.size()*sizeof(RenderVertex);
}

void BackgroundRenderer::CommitStagedMesh() {
    impl->CheckContext();
    Require(impl->hasStagedMesh,"No staged background to commit");
    const size_t bytes=impl->stagedMesh.vertices.size()*sizeof(RenderVertex);
    while(impl->stagedBytes<bytes) AdvanceMeshUpload();
    GLState state;
    std::swap(impl->vbo,impl->stagingVbo);
    std::swap(impl->sceneBufferCapacity,impl->stagingBufferCapacity);
    impl->BindGeometryBuffer();
    impl->sceneData=std::move(impl->stagedMesh);
    impl->hasStagedMesh=false;
    impl->hasSpace=false;
    impl->UploadGroundLight(impl->sceneData.groundLight);
    impl->painterCacheReady=false;
    impl->lampShadowsReady=false;
    ++impl->geometryRevision;
    ++impl->sceneRevision;
    ++impl->appearanceRevision;
    CheckGL("Commit staged world background");
}
void BackgroundRenderer::SetScene(const Space& space,const Appearance& appearance) {
    SetMesh(BuildRenderMesh(space,appearance));impl->space=space;impl->appearance=appearance;impl->hasSpace=true;
}
void BackgroundRenderer::SetAppearance(const Appearance& appearance) {
    impl->CheckContext();Require(impl->hasSpace,"SetAppearance requires a scene supplied by SetScene");
    const auto space=impl->space;SetScene(space,appearance);
}
void BackgroundRenderer::InvalidateShadows() {impl->CheckContext();impl->lampShadowsReady=false;}
void BackgroundRenderer::Render(const CameraProjection::Camera& camera,const DayLighting::State& lighting,const FrameOptions& options) {
    impl->CheckContext();
    GLState state;
    if(!options.shadows || lighting.strength<=0) {
        // The sun pass normally establishes these values. Standalone callers
        // may supply different ones when that pass is skipped.
        glClearDepth(1);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    RenderFrame(camera,lighting,options,true);
}
void BackgroundRenderer::RenderToTexture(const CameraProjection::Camera& camera,const DayLighting::State& lighting,const FrameOptions& options) {
#ifdef NDEBUG
    // The game owns the context for the whole frame. Report GL errors once
    // after completing the passes so queries do not interrupt submission.
    RenderFrame(camera,lighting,options,false);
#else
    RenderFrame(camera,lighting,options,true);
#endif
}
void BackgroundRenderer::RenderFrame(const CameraProjection::Camera& camera,const DayLighting::State& lighting,
    const FrameOptions& options,bool checkStages) {
    impl->CheckContext();Require(std::isfinite(camera.center.x+camera.center.y+camera.center.z+camera.zoom+camera.pixelsPerMetre) &&
        camera.zoom>0 && camera.pixelsPerMetre>0,"Invalid background camera");
    Require(std::isfinite(lighting.direction.x+lighting.direction.y+lighting.direction.z+lighting.strength+lighting.lamps+
        lighting.sunColor.x+lighting.sunColor.y+lighting.sunColor.z+lighting.ambient.x+lighting.ambient.y+lighting.ambient.z+
        lighting.background.x+lighting.background.y+lighting.background.z) &&
        CameraProjection::Dot(lighting.direction,lighting.direction)>1e-8f && lighting.strength>=0 && lighting.lamps>=0,
        "Invalid background lighting");
    impl->Draw(camera,lighting,options,checkStages);
}
void BackgroundRenderer::CompositeTo(unsigned framebuffer,int w,int h) {
    impl->CheckContext();if(w<=0 || h<=0) return;GLState state;
    glDisable(GL_SCISSOR_TEST);glBindFramebuffer(GL_READ_FRAMEBUFFER,impl->sceneFbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer);
    glBlitFramebuffer(0,0,impl->width,impl->height,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);CheckGL("Background composite");
}
unsigned BackgroundRenderer::Framebuffer() const {return impl->sceneFbo;}
unsigned BackgroundRenderer::ColorTexture() const {return impl->sceneColor;}
unsigned BackgroundRenderer::MaterialTexture() const {return impl->materials;}
unsigned BackgroundRenderer::ReflectionTexture() const {return impl->reflectionMask;}
unsigned BackgroundRenderer::GroundLightTexture() const {
    return impl->sceneData.groundLight.pixels.empty()?0:impl->groundLight;
}
const RenderMesh& BackgroundRenderer::SceneMesh() const {return impl->sceneData;}
RendererStats BackgroundRenderer::Stats() const {
    RendererStats result;result.sceneRevision=impl->sceneRevision;result.geometryRevision=impl->geometryRevision;
    result.appearanceRevision=impl->appearanceRevision;result.lampShadowPasses=impl->lampShadowPasses;
    result.painterCacheBuilds=impl->painterCacheBuilds;result.triangles=impl->scene.size()/3;
    result.painterPreparationMs=impl->lastPreparationMs;return result;
}
}
