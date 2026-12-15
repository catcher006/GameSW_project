#include "stdafx.h"
#include "RendererInternal.h"

bool Renderer::LoadPlayerAnimation()
{
    std::cout<<"Loading player animation sheets"<<std::endl;
    Gdiplus::GdiplusStartupInput startup;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return false;
    wchar_t module[MAX_PATH]={};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);dir.resize(dir.find_last_of(L"\\/")+1);
    constexpr int side=kPlayerCellSize;
    std::vector<unsigned char> frames(size_t(kPlayerLayerCount)*side*side*4);
    int left=side-1,right=0,top=side-1;bool ok=true;
    auto sheetPath=[&](const std::wstring& name)->std::wstring {
        // In a source checkout, prefer the freshly baked atlas over a stale
        // copy left beside a Debug or x64/Debug executable. Packaged builds
        // still load their own Assets directory.
        for(const auto& root:{dir+L"..\\SimpleGame\\Assets\\",
            dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",
            std::wstring(L"SimpleGame\\Assets\\"),std::wstring(L"Assets\\")}) {
            if(GetFileAttributesW((root+name).c_str())!=INVALID_FILE_ATTRIBUTES) return root+name;
        }
        return L"";
    };
    auto decodeCell=[&](const unsigned char* sheet,int col,int row,int index) {
        auto dst=frames.data()+size_t(index)*side*side*4;
        const size_t stride=size_t(16)*side*4;
        for(int y=0;y<side;++y)
            std::memcpy(dst+size_t(y)*side*4,sheet+size_t(row*side+y)*stride+col*side*4,side*4);
        int count=0;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) if(dst[(y*side+x)*4+3]>48) {
            ++count;left=(std::min)(left,x);right=(std::max)(right,x);top=(std::min)(top,y);
        }
        if(count<150) {std::cerr<<"Empty player animation cell "<<index<<"\n";ok=false;}
    };
    const wchar_t* names[]={L"player-rig-idle-8dir-16-v1.png",
        L"player-rig-walk-8dir-16-v1.png",L"player-rig-run-8dir-16-v1.png"};
    for(int state=0;state<3 && ok;++state) {
        const auto sourcePath=sheetPath(names[state]);
        const size_t stateBytes=size_t(8*kPlayerFramesPerDirection)*side*side*4;
        std::vector<unsigned char> cachedFrames(stateBytes+3*sizeof(int));
        int bounds[3]={};
        if(AssetCache::Load(sourcePath,cachedFrames)) {
            std::memcpy(bounds,cachedFrames.data(),sizeof(bounds));
            if(bounds[0]>=0 && bounds[0]<side && bounds[1]>=bounds[0] && bounds[1]<side && bounds[2]>=0 && bounds[2]<side) {
                left=(std::min)(left,bounds[0]);right=(std::max)(right,bounds[1]);top=(std::min)(top,bounds[2]);
                std::memcpy(frames.data()+state*stateBytes,cachedFrames.data()+sizeof(bounds),stateBytes);
                std::cout<<"Player rig state "<<state<<" cache hit"<<std::endl;
                continue;
            }
        }
        auto sheet=std::make_unique<Gdiplus::Bitmap>(sourcePath.c_str());
        if(sheet->GetLastStatus()!=Gdiplus::Ok || sheet->GetWidth()!=16*side || sheet->GetHeight()!=8*side) {
            std::cerr<<"Missing or invalid player rig sheet "<<state<<"\n";ok=false;break;
        }
        const int oldLeft=left,oldRight=right,oldTop=top;
        left=side-1;right=0;top=side-1;
        std::cout<<"Player rig state "<<state<<" decoding"<<std::endl;
        // Composite once at the source resolution. The existing per-state cache scratch fits the entire sheet.
        const int width=16*side,height=8*side;
        {
            Gdiplus::Bitmap target(width,height,width*4,PixelFormat32bppARGB,cachedFrames.data());
            Gdiplus::Graphics g(&target);
            g.Clear(Gdiplus::Color(0,0,0,0));g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            if(g.DrawImage(sheet.get(),Gdiplus::RectF(0,0,float(width),float(height)),0,0,float(width),float(height),
                           Gdiplus::UnitPixel)!=Gdiplus::Ok) {ok=false;break;}
        }
        for(int direction=0;direction<8;++direction) for(int frame=0;frame<16;++frame) {
            const int index=state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection+frame+(state==0?0:1);
            decodeCell(cachedFrames.data(),frame,direction,index);
        }
        if(ok) {
            bounds[0]=left;bounds[1]=right;bounds[2]=top;
            std::memcpy(cachedFrames.data(),bounds,sizeof(bounds));
            std::memcpy(cachedFrames.data()+sizeof(bounds),frames.data()+state*stateBytes,stateBytes);
            AssetCache::Save(sourcePath,cachedFrames);
        }
        left=(std::min)(left,oldLeft);right=(std::max)(right,oldRight);top=(std::min)(top,oldTop);
    }
    for(int direction=0;direction<8;++direction) {
        const size_t idle= size_t(direction*kPlayerFramesPerDirection)*side*side*4;
        const size_t duplicate=size_t(direction*kPlayerFramesPerDirection+16)*side*side*4;
        std::memcpy(frames.data()+duplicate,frames.data()+idle,size_t(side)*side*4);
        for(int state=1;state<=2;++state) {
            const size_t moving=size_t(state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection)*side*side*4;
            std::memcpy(frames.data()+moving,frames.data()+idle,size_t(side)*side*4);
        }
    }
    std::cout<<"Player animation CPU frames ready"<<std::endl;
    Gdiplus::GdiplusShutdown(token);
    if(!ok) {std::cerr<<"Player animation assets missing or invalid\n";return false;}
    m_PlayerU0=float((std::max)(0,left-2))/side;m_PlayerU1=float((std::min)(side,right+3))/side;
    m_PlayerV0=float((std::max)(0,top-2))/side;m_PlayerV1=1.f;
    // Frame zero is the standing pose. Other poses share its scale and foot root.
    int crown=0;
    for(int y=0;y<side;++y) {
        bool opaque=false;
        for(int x=0;x<side && !opaque;++x) opaque=frames[(y*side+x)*4+3]>=128;
        if(opaque) {crown=y;break;}
    }
    m_StandingSpriteHeight=.94f-float(crown)/side;
    constexpr int maskSide = 64;
    std::array<int, maskSide> sampleX, sampleY;
    for (int i = 0; i < maskSide; ++i) {
        sampleX[i] = (std::min)(side - 1, int((m_PlayerU0 + (m_PlayerU1 - m_PlayerU0) * (i + .5f) / maskSide) * side));
        sampleY[i] = (std::min)(side - 1, int((m_PlayerV0 + (m_PlayerV1 - m_PlayerV0) * (i + .5f) / maskSide) * side));
    }
    for (int frame = 0; frame < kPlayerLayerCount; ++frame) {
        auto& mask = m_PlayerMasks[frame];
        mask.resize(maskSide * maskSide);
        const auto* pixels = frames.data() + size_t(frame) * side * side * 4;
        for (int y = 0; y < maskSide; ++y) {
            const auto* row = pixels + sampleY[y] * side * 4;
            for (int x = 0; x < maskSide; ++x)
                mask[y * maskSide + x] = row[sampleX[x] * 4 + 3];
        }
    }
    std::cout<<"Uploading player animation textures"<<std::endl;
    glGenTextures(1,&m_PlayerTextureArray);glBindTexture(GL_TEXTURE_2D_ARRAY,m_PlayerTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,kPlayerLayerCount,0,GL_BGRA,GL_UNSIGNED_BYTE,frames.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);glBindTexture(GL_TEXTURE_2D_ARRAY,0);
    std::cout<<"Player animation ready"<<std::endl;
    return true;
}
void Renderer::SetPlayerAnimation(int state,int direction,int frame)
{
    // Queued player quads still use the previous frame blend.
    if(m_BatchUsesPlayerFrames) FlushBatch();
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+(state==PlayerMotion::Idle?(frame+1)%16:
        (frame>=16?1:frame+1));
    m_PlayerBlend=0.f;
}
void Renderer::SetPlayerAnimation(int state,int direction,float phase,float entryBlend)
{
    if(m_BatchUsesPlayerFrames) FlushBatch();
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    const auto motion=static_cast<PlayerMotion::State>(state);
    if(state!=PlayerMotion::Idle && entryBlend<1.f) {
        m_PlayerFrame=base;
        m_PlayerNextFrame=base+1;
        m_PlayerBlend=(std::max)(0.f,entryBlend);
        return;
    }
    const int frame=PlayerMotion::Frame(phase,motion);
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+PlayerMotion::NextFrame(phase,motion);
    m_PlayerBlend=PlayerMotion::Blend(phase,motion);
}
void Renderer::DrawPlayerShadow(float cx,float ground,float height,bool castSunShadow)
{
    if(!m_PlayerAnimationReady) return;
    // Contact remains at the feet even after sunset; it must not move with the sun.
    const float uvContact[]={0,1,1,1,1,0,0,0};
    const float halfContactWidth=.3f*WorldContent::kPixelsPerMetre;
    const float halfContactDepth=halfContactWidth*std::sin(35.f*3.14159265f/180.f);
    const float contact[]={cx-halfContactWidth,ground-halfContactDepth,cx+halfContactWidth,ground-halfContactDepth,
        cx+halfContactWidth,ground+halfContactDepth,cx-halfContactWidth,ground+halfContactDepth};
    DrawTexturedQuad(contact,uvContact,16,.025f,.03f,.035f,.85f);
    if(!castSunShadow || !m_WorldShadows || m_WorldSun.z<=.03f || m_WorldSunStrength<=.01f) return;
    const float casterHeight=WorldContent::kPlayerHeightMetres;
    const float reach=(std::min)(casterHeight*4.f,casterHeight/m_WorldSun.z);
    const float dx=-(m_WorldSun.x-m_WorldSun.y)*reach*WorldContent::kGroundAxisPixelsPerMetre;
    const float dy=-(m_WorldSun.x+m_WorldSun.y)*reach*WorldContent::kGroundDepthPixelsPerMetre;
    const float length=std::sqrt(dx*dx+dy*dy);
    if(length<.1f) return;
    const float halfWidth=height*(m_PlayerU1-m_PlayerU0)/m_StandingSpriteHeight*.5f;
    const float shadowSpan=(.94f-m_PlayerV0)/m_StandingSpriteHeight;
    const float acrossX=-dy/length*halfWidth,acrossY=dx/length*halfWidth;
    const float p[]={cx-acrossX,ground-acrossY,cx+acrossX,ground+acrossY,
        cx+dx*shadowSpan+acrossX,ground+dy*shadowSpan+acrossY,cx+dx*shadowSpan-acrossX,ground+dy*shadowSpan-acrossY};
    // Project the current animation alpha onto the ground, rooted at the common feet UV.
    const float uv[]={m_PlayerU0,.94f,m_PlayerU1,.94f,m_PlayerU1,m_PlayerV0,m_PlayerU0,m_PlayerV0};
    DrawTexturedQuad(p,uv,3072+m_PlayerFrame,.025f,.03f,.035f,.58f*m_WorldSunStrength);
}

void Renderer::BeginActorDepth(float ground,float groundHeightMetres,float displayHeight)
{
    FlushBatch();glUseProgram(m_SolidShader);
    const auto frame=CameraProjection::Fixed35();
    const float rootDepth=-frame.eye.y/frame.up.y*ground/WorldContent::kPixelsPerMetre-
        groundHeightMetres/frame.eye.z;
    const float py=m_ObjectPivotY*ViewHeight()*.5f;
    const float scaledFoot=py+(ground-py)*m_ObjectScale;
    glUniform1i(m_SceneUniforms.actorDepth,1);
    const float depthScale=displayHeight>0.f?WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres)/displayHeight:1.f;
    glUniform3f(m_SceneUniforms.actorProjection,rootDepth,
        scaledFoot*2.f/ViewHeight(),
        depthScale*frame.eye.z*ViewHeight()*.5f/(frame.up.z*WorldContent::kPixelsPerMetre*m_ObjectScale));
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);
}

void Renderer::EndActorDepth()
{
    FlushBatch();glDisable(GL_DEPTH_TEST);
    glUseProgram(m_SolidShader);
    glUniform1i(m_SceneUniforms.actorDepth,0);
}

void Renderer::DrawPlayerSprite(float cx,float ground,float height,float groundHeightMetres,float red,float green,float blue)
{
    if(!m_PlayerAnimationReady || m_PlayerFrame<0 || m_PlayerFrame>=kPlayerLayerCount) return;
    BeginActorDepth(ground,groundHeightMetres,height);
    const float cropHeight=m_PlayerV1-m_PlayerV0;
    const float sourceHeight=m_StandingSpriteHeight;
    const float canvasHeight=height*cropHeight/sourceHeight;
    const float width=height*(m_PlayerU1-m_PlayerU0)/sourceHeight;
    // A common root is preserved for every frame; airborne feet never reset the crop.
    ground-=height*(m_PlayerV1-.94f)/sourceHeight;
    float p[]={cx-width*.5f,ground,cx+width*.5f,ground,cx+width*.5f,ground+canvasHeight,cx-width*.5f,ground+canvasHeight};
    float uv[]={m_PlayerU0,m_PlayerV1,m_PlayerU1,m_PlayerV1,m_PlayerU1,m_PlayerV0,m_PlayerU0,m_PlayerV0};
    DrawTexturedQuad(p,uv,1024+m_PlayerFrame,red,green,blue,1.f);
    EndActorDepth();
}
