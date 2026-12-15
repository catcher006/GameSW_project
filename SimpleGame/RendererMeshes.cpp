#include "stdafx.h"
#include "RendererInternal.h"

void Renderer::PrepareBuildingMaterials()
{
    if(m_BuildingAlbedoTexture) return;
    namespace Pack=BuildingMaterialPack;
    std::wstring exe(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,&exe[0],DWORD(exe.size()));
    if(!n || n>=exe.size()) throw std::runtime_error("Cannot locate building materials");
    exe.resize(n);exe.resize(exe.find_last_of(L"\\/")+1);
    std::ifstream pack(exe+Pack::FileName,std::ios::binary|std::ios::ate);
    Pack::Header header={};
    if(pack.tellg()!=Pack::FileSize || !pack.seekg(0).read(reinterpret_cast<char*>(&header),sizeof(header)) ||
       header.magic!=Pack::Magic || header.version!=1 || header.checksum!=Pack::Checksum(&header,offsetof(Pack::Header,checksum)))
        throw std::runtime_error("Invalid building material pack header");
    std::vector<unsigned char> pixels(Pack::LayerBytes);
    GLuint textures[2]={};
    glGenTextures(2,textures);
    for(int map=0;map<2;++map) {
        glActiveTexture(GL_TEXTURE0+(map?kBuildingSurfaceTextureUnit:kBuildingAlbedoTextureUnit));
        glBindTexture(GL_TEXTURE_2D_ARRAY,textures[map]);
        glTexImage3D(GL_TEXTURE_2D_ARRAY,0,map?GL_RGBA8:GL_SRGB8_ALPHA8,Pack::Side,Pack::Side,Pack::Layers,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        for(int layer=0;layer<Pack::Layers;++layer) {
            if(layer==0) {
                std::fill(pixels.begin(),pixels.end(),map?128:255);
                if(map) for(size_t i=3;i<pixels.size();i+=4) pixels[i]=255;
            } else if(!pack.read(reinterpret_cast<char*>(pixels.data()),pixels.size()) ||
                      Pack::Checksum(pixels.data(),pixels.size())!=header.pixels[map][layer-1]) {
                glDeleteTextures(2,textures);
                glActiveTexture(GL_TEXTURE0);
                throw std::runtime_error("Invalid building material pixels");
            }
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,Pack::Side,Pack::Side,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        }
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    }
    std::copy_n(header.means,m_BuildingTextureMeans.size(),m_BuildingTextureMeans.begin());
    m_BuildingAlbedoTexture=textures[0];m_BuildingSurfaceTexture=textures[1];
    // Keep the model-specific sampler complete for models that use only the
    // shared material array; some OpenGL drivers inspect inactive branches.
    const unsigned char white[]={255,255,255,255};
    glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);
    glGenTextures(1,&m_ModelFallbackTexture);glBindTexture(GL_TEXTURE_2D,m_ModelFallbackTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::PrepareLivingModel(int id, const ModularBuildings::Model& model)
{
    if(m_LivingGpu[id].vao) return;
    const auto uploadBegin=SubmissionClock::now();
    if(!m_LivingOpaqueProgram.id) {
        PrepareBuildingMaterials();
        // Two RGBA texels per part store the XY yaw and XYZ translation.
        const std::array<float,8> identity={{1.f,0.f,0.f,0.f,0.f,0.f,0.f,0.f}};
        glGenBuffers(1,&m_DoorMotionBuffer);
        glBindBuffer(GL_TEXTURE_BUFFER,m_DoorMotionBuffer);
        glBufferData(GL_TEXTURE_BUFFER,sizeof(identity),identity.data(),GL_STREAM_DRAW);
        glGenTextures(1,&m_DoorMotionTexture);
        glActiveTexture(GL_TEXTURE0+kDoorMotionTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_DoorMotionTexture);
        glTexBuffer(GL_TEXTURE_BUFFER,GL_RGBA32F,m_DoorMotionBuffer);
        glBindBuffer(GL_TEXTURE_BUFFER,0);
        glActiveTexture(GL_TEXTURE0);
        const auto initialize=[this](LivingProgram& program,const char* fragmentDefine) {
            program.id=CompileShaders("./Shaders/LivingBuilding.vs","./Shaders/LivingBuilding.fs",fragmentDefine);
            if(!program.id) throw std::runtime_error("Living building shader unavailable; restore Shaders/LivingBuilding.vs and .fs");
            const auto uniform=[&](const char* name) {return glGetUniformLocation(program.id,name);};
            glUniformBlockBinding(program.id,glGetUniformBlockIndex(program.id,"BuildingMaterials"),kBuildingMaterialBlockBinding);
            program.viewport=uniform("u_Viewport");
            program.origin=uniform("u_Origin");
            program.facing=uniform("u_Facing");
            program.pixelsPerMetre=uniform("u_PixelsPerMetre");
            program.rootDepth=uniform("u_RootDepth");
            program.sun=uniform("u_Sun");
            program.tint=uniform("u_Tint");
            program.room=uniform("u_Room");
            program.sunStrength=uniform("u_SunStrength");program.sunColor=uniform("u_SunColor");program.ambient=uniform("u_Ambient");program.life=uniform("u_SiteLife");
            program.hasGroundColor=uniform("u_HasGroundColor");
            program.hasSunShadow=uniform("u_HasSunShadow");program.lightFromLocal=uniform("u_LightFromLocal");
            program.shadowBias=uniform("u_ShadowBias");program.time=uniform("u_Time");
            program.surfaceEffects=uniform("u_SurfaceEffects");
            program.skipPartOpacity=uniform("u_SkipPartOpacity");
            program.useDoorMotion=uniform("u_UseDoorMotion");
            program.held=uniform("u_HandPose");
            program.wheelRoll=uniform("u_WheelRoll");
            program.pick=uniform("u_Pick");
            program.guard=uniform("u_Guard");
            program.joints=uniform("u_Joints[0]");
            glUseProgram(program.id);
            glUniform1i(uniform("u_RoomMap"),7);
            glUniform1i(uniform("u_BaseColor"),kBuildingAlbedoTextureUnit);
            glUniform1i(uniform("u_Surface"),kBuildingSurfaceTextureUnit);
            glUniform1i(uniform("u_ModelBaseColor"),kModelBaseColorTextureUnit);
            glUniform1i(uniform("u_GroundColor"),kBuildingGroundTextureUnit);
            glUniform1i(uniform("u_SunShadow"),kBuildingSunTextureUnit);
            glUniform1i(uniform("u_DoorMotion"),kDoorMotionTextureUnit);
            glUniform2f(uniform("u_ShadowTexel"),1.f/kBuildingSunSize,1.f/kBuildingSunSize);
            glUniform4fv(uniform("u_TextureMean"),9,m_BuildingTextureMeans.data());
        };
        initialize(m_LivingOpaqueProgram,"OPAQUE_LIVING_BUILDING");
        initialize(m_LivingCoverageProgram,nullptr);
        glUseProgram(m_LivingCoverageProgram.id);
        glUniform1i(glGetUniformLocation(m_LivingCoverageProgram.id,"u_PartOpacity"),kLivingPartTextureUnit);
        auto& shadow=m_BuildingShadowProgram;
        shadow.id=CompileShaders("./Shaders/BuildingShadow.vs","./Shaders/BuildingShadow.fs");
        if(!shadow.id)throw std::runtime_error("Building ground shadow shader unavailable");
        const auto uniform=[&](const char* name) {return glGetUniformLocation(shadow.id,name);};
        shadow.viewport=uniform("u_Viewport");shadow.origin=uniform("u_Origin");shadow.facing=uniform("u_Facing");
        shadow.pixelsPerMetre=uniform("u_PixelsPerMetre");shadow.sun=uniform("u_Sun");shadow.depth=uniform("u_GroundDepth");
        shadow.opacity=uniform("u_Opacity");shadow.skipPartOpacity=uniform("u_SkipPartOpacity");
        shadow.useDoorMotion=uniform("u_UseDoorMotion");
        glUseProgram(shadow.id);glUniform1i(uniform("u_PartOpacity"),kLivingPartTextureUnit);
        glUniform1i(uniform("u_DoorMotion"),kDoorMotionTextureUnit);
        auto& sun=m_BuildingSunProgram;
        sun.id=CompileShaders("./Shaders/BuildingSun.vs","./Shaders/BuildingSun.fs");
        if(!sun.id)throw std::runtime_error("Building surface shadow shader unavailable");
        sun.lightFromLocal=glGetUniformLocation(sun.id,"u_LightFromLocal");
        sun.skipPartOpacity=glGetUniformLocation(sun.id,"u_SkipPartOpacity");
        sun.useDoorMotion=glGetUniformLocation(sun.id,"u_UseDoorMotion");
        glUseProgram(sun.id);glUniform1i(glGetUniformLocation(sun.id,"u_PartOpacity"),kLivingPartTextureUnit);
        glUniform1i(glGetUniformLocation(sun.id,"u_DoorMotion"),kDoorMotionTextureUnit);
    }
    const bool hasModelTexture=std::any_of(model.materials.begin(),model.materials.end(),
        [](const ModularBuildings::Material& material){return material.textureLayer==9;});
    // The LFBM format caps the table at 256 materials. Its std140 array fits
    // within the minimum 16 KiB uniform block guaranteed by OpenGL 3.3.
    std::array<std::array<float,12>,256> materials={};
    for(size_t i=0;i<model.materials.size();++i) {
        const auto& material=model.materials[i];
        materials[i]={{material.roughness,material.metallic,material.normalStrength,material.textureScale,
            material.detailStrength,material.weathering,material.aoStrength,material.specularLevel,
            float(material.textureLayer),float(material.mappingMode),float(material.flags),
            material.name=="INFRASTRUCTURE_water"?1.f:0.f}};
    }
    LivingGpuModel gpu;
    struct GpuVertex {ModularBuildings::Vertex vertex;GLuint attributes;};
    static_assert(sizeof(GpuVertex)==56,"Building vertex layout");
    size_t drawableVertices=0,drawableCorners=0;
    for(size_t part=0;part<model.parts.size();++part) {
        const auto& range=model.parts[part];
        if(range.collisionOnly || !range.count) continue;
        const size_t end=part+1<model.parts.size()?model.FirstVertex(model.parts[part+1]):model.vertices.size();
        drawableVertices+=end-model.FirstVertex(range);
        drawableCorners+=range.count;
    }
    // Triangle soup can cost less as a direct stream than a second buffer of indices.
    const bool direct=drawableCorners*sizeof(GpuVertex)<=drawableVertices*sizeof(GpuVertex)+drawableCorners*sizeof(GLuint);
    std::vector<GpuVertex> vertices;
    vertices.reserve(direct?drawableCorners:drawableVertices);
    std::vector<GLuint> indices;
    if(!direct) indices.reserve(drawableCorners);
    const auto* door=id<ModularBuildings::ModelCount?BuildingDoors::Get(id):nullptr;
    for(unsigned part=0;part<model.parts.size();part++) {
        const auto& range=model.parts[part];
        if(range.collisionOnly || !range.count) continue;
        if(range.interiorOnly) ++gpu.interiorParts;
        else {
            const GLint first=GLint(direct?vertices.size():indices.size());
            const bool adjacent=!gpu.exteriorFirsts.empty() &&
                gpu.exteriorFirsts.back()+gpu.exteriorCounts.back()==first;
            if(adjacent) gpu.exteriorCounts.back()+=range.count;
            else {
                gpu.exteriorCounts.push_back(GLsizei(range.count));
                gpu.exteriorFirsts.push_back(first);
                if(!direct) gpu.exteriorOffsets.push_back(reinterpret_cast<const void*>(size_t(first)*sizeof(GLuint)));
            }
            gpu.exteriorIndices+=range.count;
        }
        // LFBM permits at most 20,000 parts and 256 materials. The two shadow
        // programs need only the door and transmissive flags, not the material table.
        const bool movingPart=door && part<door->partLeaf.size() && door->partLeaf[part]>=0;
        const GLuint attributes=part | (range.material<<16) | (movingPart?1u<<24:0u) |
            ((model.materials[range.material].flags&1u)<<25);
        const unsigned first=model.FirstVertex(range);
        const size_t end=part+1<model.parts.size()?model.FirstVertex(model.parts[part+1]):model.vertices.size();
        const GLuint base=GLuint(vertices.size());
        const size_t count=direct?range.count:end-first;
        for(size_t i=0;i<count;++i) {
            const auto& vertex=model.vertices[first+(direct?model.LocalIndex(range,range.first+unsigned(i)):i)];
            vertices.push_back({vertex,attributes});
            if(vertex.a!=1.f) {
                gpu.opaque=false;
                if(!range.interiorOnly) gpu.exteriorOpaque=false;
            }
        }
        if(!direct) {
            for(unsigned i=range.first;i<range.first+range.count;++i)
                indices.push_back(base+model.LocalIndex(range,i));
        }
    }
    if(hasModelTexture) {
        // The image is an explicit sibling of the LFBM, so the same asset
        // lookup root that selected the mesh also selects its own texture.
        if(model.source.size()<5 || model.source.substr(model.source.size()-5)!=".lfbm")
            throw std::runtime_error("Model-specific building texture has no LFBM source");
        const auto path=model.source.substr(0,model.source.size()-5)+".basecolor.png";
        const std::wstring wide=ModularBuildings::NativeModelPath(path);
        struct ImageRuntime {
            ULONG_PTR token=0;
            ImageRuntime() {Gdiplus::GdiplusStartupInput input;
                if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)
                    throw std::runtime_error("Building model image decoder unavailable");}
            ~ImageRuntime() {if(token)Gdiplus::GdiplusShutdown(token);}
        } runtime;
        Gdiplus::Bitmap bitmap(wide.c_str());
        const auto width=bitmap.GetWidth(),height=bitmap.GetHeight();
        if(bitmap.GetLastStatus()!=Gdiplus::Ok || !width || !height || width>8192 || height>8192)
            throw std::runtime_error("Model-specific building texture missing or invalid: "+path);
        // GDI+ exposes 32bpp ARGB as little-endian BGRA. Upload that layout
        // directly. Only non-contiguous scanlines need a temporary copy.
        std::vector<unsigned char> packed;
        Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,INT(width),INT(height));
        if(bitmap.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)
            throw std::runtime_error("Model-specific building texture decode failed: "+path);
        const size_t rowBytes=size_t(width)*4;
        const void* pixels=data.Scan0;
        if(data.Stride!=INT(rowBytes)) {
            packed.resize(rowBytes*height);
            for(UINT y=0;y<height;++y)
                std::memcpy(packed.data()+size_t(y)*rowBytes,
                    static_cast<const unsigned char*>(data.Scan0)+ptrdiff_t(y)*data.Stride,rowBytes);
            pixels=packed.data();
        }
        glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);
        glGenTextures(1,&gpu.basecolor);glBindTexture(GL_TEXTURE_2D,gpu.basecolor);
        glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,GLsizei(width),GLsizei(height),0,GL_BGRA,GL_UNSIGNED_BYTE,pixels);
        bitmap.UnlockBits(&data);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D);
        glActiveTexture(GL_TEXTURE0);
    }
    glGenBuffers(1,&gpu.materialBuffer);
    glBindBuffer(GL_UNIFORM_BUFFER,gpu.materialBuffer);
    glBufferData(GL_UNIFORM_BUFFER,sizeof(materials),materials.data(),GL_STATIC_DRAW);
    glGenVertexArrays(1,&gpu.vao);glGenBuffers(1,&gpu.vbo);
    glBindVertexArray(gpu.vao);glBindBuffer(GL_ARRAY_BUFFER,gpu.vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(GpuVertex),vertices.data(),GL_STATIC_DRAW);
    if(!direct) {
        glGenBuffers(1,&gpu.ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gpu.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(GLuint),indices.data(),GL_STATIC_DRAW);
    }
    const int components[]={3,3,4,1,2,1};const size_t offsets[]={0,12,24,52,40,48};
    for(int a=0;a<6;a++) {
        glEnableVertexAttribArray(a);
        if(a==3) glVertexAttribIPointer(a,1,GL_UNSIGNED_INT,sizeof(GpuVertex),reinterpret_cast<void*>(offsets[a]));
        else glVertexAttribPointer(a,components[a],GL_FLOAT,GL_FALSE,sizeof(GpuVertex),reinterpret_cast<void*>(offsets[a]));
    }
    gpu.indices=GLsizei(drawableCorners);
    m_LivingGpu[id]=std::move(gpu);
    m_LivingStats.meshMs+=SubmissionMilliseconds(uploadBegin,SubmissionClock::now());
}

void Renderer::DrawLivingMesh(const LivingGpuModel& mesh,bool exterior)
{
    glBindVertexArray(mesh.vao);
    if(exterior) {
        if(mesh.exteriorCounts.empty()) return;
        if(mesh.ebo) glMultiDrawElements(GL_TRIANGLES,mesh.exteriorCounts.data(),GL_UNSIGNED_INT,
            mesh.exteriorOffsets.data(),GLsizei(mesh.exteriorCounts.size()));
        else glMultiDrawArrays(GL_TRIANGLES,mesh.exteriorFirsts.data(),mesh.exteriorCounts.data(),GLsizei(mesh.exteriorCounts.size()));
        ++m_DrawCallsThisFrame;
        m_TriangleInstancesThisFrame+=mesh.exteriorIndices/3;
    } else {
        if(mesh.ebo) glDrawElements(GL_TRIANGLES,mesh.indices,GL_UNSIGNED_INT,nullptr);
        else glDrawArrays(GL_TRIANGLES,0,mesh.indices);
        ++m_DrawCallsThisFrame;
        m_TriangleInstancesThisFrame+=mesh.indices/3;
    }
}

const Renderer::BuildingSunShadow* Renderer::PrepareBuildingSunShadow(int id,const ModularBuildings::Model& model,
    int facingX,int facingY,bool exterior,bool usePartOpacity,float doorProgress,const ModularBuildings::Bounds& bounds)
{
    if(!m_BuildingSunShadowsEnabled || m_WorldSunStrength<=.01f || m_WorldSun.z<=.05f)return nullptr;
    // This cache is bounded independently of the number of authored parts.
    // Small sun steps avoid rerasterizing static geometry on every clock tick.
    const std::array<int,3> sun={{int(std::lround(m_WorldSun.x*512.f)),
        int(std::lround(m_WorldSun.y*512.f)),int(std::lround(m_WorldSun.z*512.f))}};
    std::uint64_t mask=1469598103934665603ull;
    unsigned casterTriangles=0;
    for(size_t i=0;i<model.parts.size();++i) {
        const auto& part=model.parts[i];const auto& material=model.materials[part.material];
        const bool caster=part.count && !part.collisionOnly && !(exterior && part.interiorOnly) && !(material.flags&1u) && model.Corner(part,part.first).a>=.5f &&
            (!usePartOpacity || m_LivingOpacity[i]>=.5f);
        mask=(mask^std::uint64_t(caster))*1099511628211ull;
        if(caster)casterTriangles+=part.count/3;
    }
    ++m_BuildingShadowClock;
    for(auto& entry:m_BuildingShadowCache)if(entry.model==id && entry.facingX==facingX &&
        entry.facingY==facingY && entry.sun==sun && entry.casterMask==mask && entry.doorProgress==doorProgress) {
        entry.lastUsed=m_BuildingShadowClock;++m_BuildingLightingStats.shadowCacheHits;return &entry;
    }
    auto& entry=*std::min_element(m_BuildingShadowCache.begin(),m_BuildingShadowCache.end(),
        [](const BuildingSunShadow& a,const BuildingSunShadow& b){return a.lastUsed<b.lastUsed;});
    const auto direction=ModularBuildings::InverseRotate(CameraProjection::Unit(
        {float(sun[0]),float(sun[1]),float(sun[2])}),facingX,facingY);
    const auto light=CameraProjection::LightFrame(direction);
    const auto lo=bounds.minimum,hi=bounds.maximum;
    const CameraProjection::Point center={(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f};
    const CameraProjection::Point half={(hi.x-lo.x)*.5f,(hi.y-lo.y)*.5f,(hi.z-lo.z)*.5f};
    const auto extent=[&](CameraProjection::Point axis) {
        return std::abs(axis.x)*half.x+std::abs(axis.y)*half.y+std::abs(axis.z)*half.z+.4f;
    };
    const float depth=extent(light.eye);
    entry.lightFromLocal=CameraProjection::ClipMatrix(light,center,extent(light.right),extent(light.up),depth);
    entry.bias=.018f/(2.f*depth);
    GLint oldDraw=0,oldRead=0,viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);
    glGetIntegerv(GL_VIEWPORT,viewport);
    glActiveTexture(GL_TEXTURE0+kBuildingSunTextureUnit);
    if(!entry.texture) {
        glGenTextures(1,&entry.texture);glBindTexture(GL_TEXTURE_2D,entry.texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,kBuildingSunSize,kBuildingSunSize,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
        const float border[]={1,1,1,1};glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
    }
    if(!m_BuildingSunFramebuffer)glGenFramebuffers(1,&m_BuildingSunFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,m_BuildingSunFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,entry.texture,0);
    glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Building surface shadow framebuffer incomplete");
    glViewport(0,0,kBuildingSunSize,kBuildingSunSize);glDepthMask(GL_TRUE);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    glUseProgram(m_BuildingSunProgram.id);
    glUniformMatrix4fv(m_BuildingSunProgram.lightFromLocal,1,GL_FALSE,entry.lightFromLocal.data());
    glUniform1i(m_BuildingSunProgram.skipPartOpacity,!usePartOpacity);
    glUniform1i(m_BuildingSunProgram.useDoorMotion,doorProgress!=0.f);
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.f,2.f);
    DrawLivingMesh(m_LivingGpu[id],exterior);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,oldDraw);glBindFramebuffer(GL_READ_FRAMEBUFFER,oldRead);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    entry.model=id;entry.facingX=facingX;entry.facingY=facingY;entry.sun=sun;entry.casterMask=mask;entry.lastUsed=m_BuildingShadowClock;
    entry.doorProgress=doorProgress;
    ++m_BuildingLightingStats.shadowMapsRendered;m_BuildingLightingStats.shadowCasterTriangles+=casterTriangles;
    return &entry;
}

bool Renderer::DrawLivingModel(int id,float sx,float sy,int facingX,int facingY,
    CameraProjection::Point player,ModularBuildings::Visibility visibility,unsigned pick)
{
    return id>=0 && id<ModularBuildings::ModelCount && DrawMeshAt(id,sx,sy,facingX,facingY,player,visibility,0,pick);
}

// The two channels hold local furniture contact and the spill from surviving
// desk lamps. Bake once per room, independent of the number of pixels on screen.
void Renderer::SetRoomMarks(unsigned seed,int key,int model,const std::vector<RoomMark>& marks)
{
    const auto roomBegin=SubmissionClock::now();
    m_RoomActive=!marks.empty();
    if(!m_RoomActive) return;
    m_RoomKey=key;m_RoomSeed=seed;m_RoomModel=model;
    constexpr int side=512;
    std::vector<unsigned char> data(side*side*4);
    // Compose shadows as minimum squared edge distance. Falloff decreases
    // monotonically, so only one reciprocal per pixel is needed after merging.
    std::vector<float> nearest(side*side,256.f);
    m_RoomExtent=8;
    for(const auto& m:marks)
        m_RoomExtent=(std::max)(m_RoomExtent,(std::max)(std::abs(m.x),std::abs(m.y))+4.f);
    const float scale=side/(2*m_RoomExtent);
    for(const auto& m:marks) {
        const float cx=side*.5f+m.x*scale,cy=side*.5f+m.y*scale;
        const int span=int((m.light>0?3.7f:2.2f)*scale)+1;
        const int left=(std::max)(0,int(cx)-span),right=(std::min)(side,int(cx)+span+1);
        float offsets[side],edges[side],weave[side];
        const bool rug=m.textile && m.floorZ>=0.f && m.floorZ<25.f;
        const bool entryMat=m.textile==3;
        for(int x=left;x<right;++x) {
            offsets[x]=(x+.5f-cx)/scale;
            const float edge=(std::max)(0.f,std::abs(offsets[x])-m.w*.87f);
            edges[x]=edge*edge;
            if(rug) weave[x]=std::abs(std::fmod(std::abs(offsets[x]),.52f)-.26f);
        }
        for(int y=(std::max)(0,int(cy)-span);y<(std::min)(side,int(cy)+span+1);++y) {
            const float dy=(y+.5f-cy)/scale;
            const float ay=(std::max)(0.f,std::abs(dy)-m.d*.87f);
            float* row=nearest.data()+y*side;
            for(int x=left;x<right;++x)
                row[x]=(std::min)(row[x],edges[x]+ay*ay);
            const float vOffset=std::abs(dy+(entryMat?.43f:.34f));
            const bool rugRow=rug && vOffset<(entryMat?.38f:.96f);
            if(!m.light && !rugRow) continue;
            const float weaveY=rugRow?std::abs(std::fmod(vOffset,.52f)-.26f):0.f;
            for(int x=left;x<right;++x) {
                const float dx=offsets[x];
                auto* v=&data[(y*side+x)*4];
                const float light=m.light*(std::max)(0.f,1.f-(dx*dx+dy*dy)/12.f);
                v[1]=(std::max)(v[1],static_cast<unsigned char>(255*light*light*light));
                // Woven mats are floor finishes, never pickable geometry.
                if(rugRow) {
                    const float u=std::abs(dx);
                    const float edge=(std::min)((entryMat?.78f:1.35f)-u,(entryMat?.38f:.96f)-vOffset);
                    if(edge>0.f) {
                        const float diamond=weave[x]+weaveY;
                        const bool stripe=edge<.045f || (edge>.11f && edge<.16f) ||
                            (!entryMat && edge>.24f && std::abs(diamond-.185f)<.03f);
                        const int dye=stripe?4:1+int((seed+unsigned(key)+m.textile)%3);
                        v[2]=static_cast<unsigned char>(dye*60);
                        v[3]=static_cast<unsigned char>(m.floorZ*10.f+.5f);
                    }
                }
            }
        }
    }
    for(int i=0;i<side*side;++i) if(nearest[i]<20.f)
        data[i*4]=static_cast<unsigned char>(255*(1.f/(1+13*nearest[i])));
    if(!m_RoomMap) glGenTextures(1,&m_RoomMap);
    glActiveTexture(GL_TEXTURE7);
    GLint old=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&old);
    glBindTexture(GL_TEXTURE_2D,m_RoomMap);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,side,side,0,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D,old);glActiveTexture(GL_TEXTURE0);
    m_LivingStats.marksMs=SubmissionMilliseconds(roomBegin,SubmissionClock::now());
}

void Renderer::DrawTransit(float x,float y,float dx,float dy,bool occupied,int signal,float wheelAngle,float steering,unsigned pick)
{
    const int model=!occupied?SupplyMesh::Car:signal>0?SupplyMesh::CarLeft:
        signal<0?SupplyMesh::CarRight:SupplyMesh::CarActive;
    DrawMeshAt(ModularBuildings::ModelCount+model,
        x,y,0,-1,{0,0,0},{},0.f,pick,nullptr,dx,dy,wheelAngle,steering);
}

void Renderer::DrawStreetFixture(int item,float x,float ground,CameraProjection::Point viewer)
{
    if(item>=SupplyMesh::StreetLamp && item<SupplyMesh::AssetCount)
        DrawMeshAt(ModularBuildings::ModelCount+item,x,ground,0,-1,viewer,{},0.f,0);
}

void Renderer::DrawSupply(int item,float x,float ground,float elevation,unsigned pick)
{
    if(item>=0 && item<SupplyMesh::AssetCount)
        DrawMeshAt(ModularBuildings::ModelCount+item,x,ground,0,-1,{0,0,0},{},elevation,pick);
}

void Renderer::DrawGuard(float x,float ground,float elevation,bool patrol,const GuardMesh::Pose& pose,unsigned pick,bool survey)
{
    static_assert(GuardMesh::Count==10,"Update LivingBuilding.vs joint count");
    const int model=ModularBuildings::ModelCount+SupplyMesh::AssetCount+(survey?2:int(patrol));
    DrawMeshAt(model,x,ground,0,-1,{0,0,0},{},elevation,pick,&pose);
}

bool Renderer::DrawMeshAt(int id,float sx,float sy,int facingX,int facingY,
    CameraProjection::Point player,ModularBuildings::Visibility visibility,float elevation,unsigned pick,const GuardMesh::Pose* pose,float vehicleX,float vehicleY,float wheelAngle,float steering)
{
    if(std::abs(facingX)+std::abs(facingY)!=1) return false;
    const bool supply=id>=ModularBuildings::ModelCount;
    const auto* model=pose?&GuardMesh::asset(id-ModularBuildings::ModelCount-SupplyMesh::AssetCount):
        supply?&SupplyMesh::asset(id-ModularBuildings::ModelCount):ModularBuildings::Get(id);
    if(!model) return false;

    const auto* door=visibility.doorProgress!=0.f?BuildingDoors::Get(id):nullptr;
    const bool useDoorMotion=door && !door->leaves.empty();
    const float doorProgress=useDoorMotion?visibility.doorProgress:0.f;
    auto drawBounds=model->bounds;
    if(useDoorMotion) {
        for(const auto& leaf:door->leaves) {
            const auto motion=BuildingDoors::LeafTransform(*door,leaf,doorProgress);
            const auto bounds=DoorPosedBounds(leaf.bounds,motion);
            drawBounds.Add(bounds.minimum);
            drawBounds.Add(bounds.maximum);
        }
    }

    const float width=ViewWidth(),height=ViewHeight();
    const float px=m_ObjectPivotX*width*.5f,py=m_ObjectPivotY*height*.5f;
    const float originX=px+(sx-px)*m_ObjectScale,originY=py+(sy+WorldContent::ProjectedHeight(elevation)-py)*m_ObjectScale;
    const float pixelsPerMetre=WorldContent::kPixelsPerMetre*m_ObjectScale;
    static const auto frame=CameraProjection::Fixed35();
    const auto& lo=drawBounds.minimum;
    const auto& hi=drawBounds.maximum;
    const auto center=ModularBuildings::Rotate({(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f},facingX,facingY);
    const bool castsShadow=!visibility.cutaway && !supply && m_WorldShadows && m_WorldSunStrength>.01f && m_WorldSun.z>.05f;
    const float xyHalf=(hi.x-lo.x+hi.y-lo.y)*.5f,zHalf=(hi.z-lo.z)*.5f;
    const float bodyX=CameraProjection::Dot(center,frame.right);
    const float bodyY=CameraProjection::Dot(center,frame.up);
    const float halfX=frame.right.x*xyHalf,halfY=frame.up.x*xyHalf;
    const float scale=std::abs(pixelsPerMetre);
    const auto overlaps=[&](float x,float y,float rx,float ry) {
        return std::abs(originX+x*pixelsPerMetre)<=width*.5f+rx*scale+1.f &&
            std::abs(originY+y*pixelsPerMetre)<=height*.5f+ry*scale+1.f;
    };
    const bool bodyVisible=overlaps(bodyX,bodyY,halfX,halfY+frame.up.z*zHalf);
    bool shadowVisible=false;
    if(castsShadow) {
        // BuildingShadow.vs projects each posed corner onto z=0 along the sun.
        // The same signed slopes translate its centre and expand its half extents.
        const float slopeX=(frame.right.x*m_WorldSun.x+frame.right.y*m_WorldSun.y)/m_WorldSun.z;
        const float slopeY=(frame.up.x*m_WorldSun.x+frame.up.y*m_WorldSun.y)/m_WorldSun.z;
        shadowVisible=overlaps(bodyX-slopeX*center.z,bodyY-(frame.up.z+slopeY)*center.z,
            halfX+std::abs(slopeX)*zHalf,halfY+std::abs(slopeY)*zHalf);
    }
    if(!bodyVisible && !shadowVisible) {
        // The world already narrows this list to nearby parcels. Prepare their
        // buffers during the hidden first frame so the viewport edge does not
        // move the first upload into gameplay.
        if(m_WarmNearbyModels && !m_LivingGpu[id].vao) {
            GLint previousVao=0;
            if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
            PrepareLivingModel(id,*model);
            glBindVertexArray(previousVao);
        }
        return true;
    }

    FlushBatch();
    GLint previousVao=0;
    if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
    PrepareLivingModel(id,*model);
    const auto& gpu=m_LivingGpu[id];
    const auto eye=ModularBuildings::InverseRotate(frame.eye,facingX,facingY);
    m_BuildingSightlines.clear();
    auto addSightline=[&](CameraProjection::Point p) {
        p=ModularBuildings::InverseRotate(p,facingX,facingY);
        if(ModularBuildings::Occludes(drawBounds,p,eye) ||
           ModularBuildings::Occludes(drawBounds,{p.x,p.y,p.z-.65f},eye)) m_BuildingSightlines.push_back(p);
    };
    const int fixtureId=id-ModularBuildings::ModelCount;
    const bool tallFixture=fixtureId==SupplyMesh::Garden || fixtureId==SupplyMesh::StreetLamp;
    if(!supply || tallFixture) {
        addSightline(player);
        for(const auto& offset:m_ActorSightlines) addSightline({player.x+offset.x,player.y+offset.y,player.z+offset.z});
    }
    const bool exterior=gpu.interiorParts && visibility.activeFloor<0;
    const bool hasVisibilityFilter=visibility.activeFloor>=0 || visibility.hideRoof || visibility.hiddenRoles!=0;
    bool usePartOpacity=tallFixture && !m_BuildingSightlines.empty();
    if(usePartOpacity) {
        m_LivingOpacity.assign(model->parts.size(),.26f);
        m_LivingStats.fadedParts+=unsigned(model->parts.size());
    }
    m_LivingStats.parts+=unsigned(model->parts.size());
    if(useDoorMotion) m_DoorMotion.resize(model->parts.size());
    if(!supply && (!m_BuildingSightlines.empty() || hasVisibilityFilter || useDoorMotion)) {
        m_LivingOpacity.clear();
        m_LivingOpacity.reserve(model->parts.size());
        for(size_t i=0;i<model->parts.size();++i) {
            const auto& part=model->parts[i];
            // Collision-only ranges were never uploaded to the GPU. They must
            // not force the coverage shader or participate in player fading.
            if(part.collisionOnly) {
                m_LivingOpacity.push_back(0.f);
                if(useDoorMotion)m_DoorMotion[i]={{1.f,0.f,0.f,0.f,0.f,0.f,0.f,0.f}};
                continue;
            }
            ModularBuildings::Bounds posed;
            const bool moves=useDoorMotion && i<door->partLeaf.size() && door->partLeaf[i]>=0;
            if(moves) {
                const auto motion=BuildingDoors::PartTransform(id,i,doorProgress);
                m_DoorMotion[i]={{motion.cosine,motion.sine,motion.offset.x,motion.offset.y,
                    motion.offset.z,0.f,0.f,0.f}};
                posed=DoorPosedBounds(part.bounds,motion);
            }
            float alpha=ModularBuildings::PartVisible(part,visibility)?1.f:0.f;
            for(const auto& actor:m_BuildingSightlines) {
                if(alpha<1.f || (visibility.cutaway && part.role==ModularBuildings::Floor)) break;
                alpha=ModularBuildings::PartOpacity(part,visibility,actor,eye,moves?&posed:nullptr);
            }
            m_LivingOpacity.push_back(alpha);
            if(alpha==0.f) ++m_LivingStats.hiddenParts;
            else if(alpha<1.f) ++m_LivingStats.fadedParts;
            usePartOpacity=usePartOpacity || (alpha<1.f && !(exterior && part.interiorOnly));
        }
    } else if(exterior) m_LivingStats.hiddenParts+=gpu.interiorParts;
    if(useDoorMotion) {
        glBindBuffer(GL_TEXTURE_BUFFER,m_DoorMotionBuffer);
        glBufferData(GL_TEXTURE_BUFFER,m_DoorMotion.size()*sizeof(m_DoorMotion.front()),m_DoorMotion.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0+kDoorMotionTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_DoorMotionTexture);
    }
    const auto& program=(exterior?gpu.exteriorOpaque:gpu.opaque) && !usePartOpacity?m_LivingOpaqueProgram:m_LivingCoverageProgram;
    if(usePartOpacity) {
        const bool initialize=m_LivingPartTexture==0;
        if(initialize) {
            glGenBuffers(1,&m_LivingPartBuffer);
            glGenTextures(1,&m_LivingPartTexture);
        }
        glBindBuffer(GL_TEXTURE_BUFFER,m_LivingPartBuffer);
        glBufferData(GL_TEXTURE_BUFFER,m_LivingOpacity.size()*sizeof(float),m_LivingOpacity.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0+kLivingPartTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_LivingPartTexture);
        if(initialize) glTexBuffer(GL_TEXTURE_BUFFER,GL_R32F,m_LivingPartBuffer);
    }
    const auto* sunShadow=bodyVisible && !supply?PrepareBuildingSunShadow(id,*model,facingX,facingY,exterior,usePartOpacity,doorProgress,drawBounds):nullptr;
    if(m_VertexArrayState==VertexArrayState::Preserve) glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
    if(shadowVisible) {
        const auto& shadow=m_BuildingShadowProgram;
        glUseProgram(shadow.id);glUniform2f(shadow.viewport,width,height);glUniform2f(shadow.origin,originX,originY);
        glUniform2f(shadow.facing,float(facingX),float(facingY));glUniform1f(shadow.pixelsPerMetre,pixelsPerMetre);
        glUniform3f(shadow.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
        const float groundDepth=-frame.eye.y/frame.up.y;
        // The ground depth expression depends only on the common camera/zoom,
        // never the caster root. Overlapping triangles therefore blend once.
        const float depthBase=groundDepth*(1.f-1.f/m_ObjectScale)*py/WorldContent::kPixelsPerMetre;
        glUniform2f(shadow.depth,depthBase/500.f+.500001f,groundDepth/(pixelsPerMetre*500.f));
        glUniform1f(shadow.opacity,.32f*m_WorldSunStrength);glUniform1i(shadow.skipPartOpacity,!usePartOpacity);
        glUniform1i(shadow.useDoorMotion,useDoorMotion);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        DrawLivingMesh(gpu,exterior);
    }
    if(bodyVisible) {
        glUseProgram(program.id);
        if(program.skipPartOpacity>=0) glUniform1i(program.skipPartOpacity,!usePartOpacity);
        glUniform1i(program.useDoorMotion,useDoorMotion);
        if(vehicleX!=0.f || vehicleY!=0.f)
            glUniform4f(program.wheelRoll,cosf(wheelAngle),sinf(wheelAngle),cosf(steering),sinf(steering));
        else glUniform4f(program.wheelRoll,0.f,0.f,1.f,0.f);
        if(m_DrawingHand) glUniform3f(program.held,1.f,cosf(m_HandTilt),sinf(m_HandTilt));
        else glUniform3f(program.held,0.f,1.f,0.f);
        glUniform1i(program.pick,supply?int(pick):-int(pick));
        glUniform1i(program.guard,pose!=nullptr);
        if(pose) glUniformMatrix4fv(program.joints,GuardMesh::Count,GL_FALSE,pose->matrix.data());
        glUniform2f(program.viewport,width,height);
        glUniform2f(program.origin,originX,originY);
        if(m_DrawingHand) {
            const float angle=m_HandYaw;
            glUniform2f(program.facing,sinf(angle),-cosf(angle));
        } else if(vehicleX!=0.f || vehicleY!=0.f) glUniform2f(program.facing,vehicleX,vehicleY);
        else glUniform2f(program.facing,float(facingX),float(facingY));
        glUniform1f(program.pixelsPerMetre,pixelsPerMetre);
        // Every ground origin uses one camera and elevation. Convert its projected
        // Y back to ground depth, preserving the same basis across separate meshes.
        glUniform1f(program.rootDepth,-frame.eye.y/frame.up.y*sy/WorldContent::kPixelsPerMetre-frame.eye.z*elevation);
        glUniform3f(program.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
        // The PBR pass already receives linear sun and sky radiance. The sprite
        // tint also contains daylight attenuation and would apply it a second time.
        glUniform3f(program.tint,1.f,1.f,1.f);
        const bool room=m_RoomActive && !supply && visibility.activeFloor>=0 && id==m_RoomModel;
        GLint oldRoomTexture=0;
        if(room) {
            glActiveTexture(GL_TEXTURE7);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldRoomTexture);
            glBindTexture(GL_TEXTURE_2D,m_RoomMap);
        }
        const int assetId=id-ModularBuildings::ModelCount;
        float finish=0.f;
        if(!pose && assetId>=SupplyMesh::Bed) {
            finish=1.f;
            if(assetId<SupplyMesh::Scatter && SupplyMesh::lamp(assetId)>0.f) {
                const int kind=SupplyMesh::Bed+(assetId-SupplyMesh::Bed)%SupplyMesh::StyleSize;
                finish=kind==SupplyMesh::SideTable?2.f:kind==SupplyMesh::ReadingTable?3.f:4.f;
            }
        }
        if(assetId==SupplyMesh::CarLeft || assetId==SupplyMesh::CarRight) finish=5.f;
        if(!pose && assetId>=SupplyMesh::StreetLamp && assetId<SupplyMesh::BayX)
            finish=assetId==SupplyMesh::StreetLamp?6.f:7.f;
        const float roomFactor=room?.5f/m_RoomExtent:(supply && m_RoomActive && !pose?-1.f:0.f);
        // Switching the indicator mesh must not animate the body's wear mask.
        const float surfaceId=finish==5.f?float(SupplyMesh::CarActive):finish*assetId;
        glUniform3f(program.room,roomFactor,finish,float(m_RoomSeed%113u)+surfaceId*.73f);
        glUniform1f(program.sunStrength,m_WorldSunStrength);
        glUniform3f(program.sunColor,m_WaterSunColor.x,m_WaterSunColor.y,m_WaterSunColor.z);
        glUniform3f(program.ambient,m_WaterAmbient.x,m_WaterAmbient.y,m_WaterAmbient.z);
        if(program.life>=0) glUniform3f(program.life,supply?0.f:m_SiteWear,supply?0.f:m_Occupied,supply?0.f:m_Powered);
        glUniform1i(program.hasGroundColor,m_BuildingGroundReady);
        glUniform1i(program.hasSunShadow,sunShadow!=nullptr);
        if(sunShadow) {
            glUniformMatrix4fv(program.lightFromLocal,1,GL_FALSE,sunShadow->lightFromLocal.data());
            glUniform1f(program.shadowBias,sunShadow->bias);
        }
        glUniform1f(program.time,m_CurrentFrameSeconds);glUniform1i(program.surfaceEffects,m_BuildingSurfaceEffects);
        glActiveTexture(GL_TEXTURE0+kBuildingSunTextureUnit);glBindTexture(GL_TEXTURE_2D,sunShadow?sunShadow->texture:0);
        glActiveTexture(GL_TEXTURE0+kBuildingAlbedoTextureUnit);glBindTexture(GL_TEXTURE_2D_ARRAY,m_BuildingAlbedoTexture);
        glActiveTexture(GL_TEXTURE0+kBuildingSurfaceTextureUnit);glBindTexture(GL_TEXTURE_2D_ARRAY,m_BuildingSurfaceTexture);
        glActiveTexture(GL_TEXTURE0+kBuildingGroundTextureUnit);glBindTexture(GL_TEXTURE_2D,m_BuildingGroundReady?m_WorldBackground->ColorTexture():0);
        glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);glBindTexture(GL_TEXTURE_2D,gpu.basecolor?gpu.basecolor:m_ModelFallbackTexture);
        if(m_VertexArrayState==VertexArrayState::Preserve) glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
        // Living meshes share frame depth, including their distinct world origins.
        // Existing photo sprites still use their original diagonal painter order.
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
        glBindBufferBase(GL_UNIFORM_BUFFER,kBuildingMaterialBlockBinding,gpu.materialBuffer);
        DrawLivingMesh(gpu,exterior);
        if(room) {
            glActiveTexture(GL_TEXTURE7);glBindTexture(GL_TEXTURE_2D,oldRoomTexture);
        }
        ++m_LivingStats.models;
        m_LivingStats.triangles+=(exterior?gpu.exteriorIndices:gpu.indices)/3;
    }
    glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(previousVao);glBindBuffer(GL_ARRAY_BUFFER,0);glActiveTexture(GL_TEXTURE0);
    return true;
}
