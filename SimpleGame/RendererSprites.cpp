#include "stdafx.h"
#include "RendererInternal.h"

bool Renderer::SpriteCoversPlayer(int layer,int q,float cx,float ground,float w,float h,
    bool mirror,float px,float py) const
{
    const bool future=layer>=8192 && layer<8204;
    if((!future && (layer<0 || layer>=kPhotoLayerCount)) || q<0 || q>3) return false;
    const auto& b=future?m_FuturePropBounds[layer-8192]:m_SpriteBounds[layer][q];
    const auto& mask=future?m_FuturePropMasks[layer-8192]:m_AlphaMasks[layer][q];
    const auto& actor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerFrame]:m_AlphaMasks[7][0];
    const auto& nextActor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerNextFrame]:m_AlphaMasks[7][0];
    auto ab=m_SpriteBounds[7][0];
    if(m_PlayerAnimationReady) {ab.u0=m_PlayerU0;ab.u1=m_PlayerU1;ab.v0=m_PlayerV0;ab.v1=m_PlayerV1;}
    if(!b.valid || !ab.valid || mask.empty() || actor.empty()) return false;
    float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    float ah=WorldContent::kPlayerScreenHeight;
    float aw=ah*1.5f,ar=(ab.u1-ab.u0)/(ab.v1-ab.v0);
    if(m_PlayerAnimationReady) ah*=(m_PlayerV1-m_PlayerV0)/m_StandingSpriteHeight;
    if(aw>ah*ar) aw=ah*ar;else ah=aw/ar;
    if(m_PlayerAnimationReady) py-=ah*.06f/(m_PlayerV1-m_PlayerV0);
    for(int y=0;y<13;++y) for(int x=0;x<9;++x) {
        float u=(x+.5f)/9,v=(y+.5f)/13;
        const int actorCell=int(v*64)*64+int(u*64);
        if(float(actor[actorCell])*(1.f-m_PlayerBlend)+
            float(nextActor[actorCell])*m_PlayerBlend<48.f) continue;
        float bu=(px+(u-.5f)*aw-cx)/w+.5f,bv=1.f-(py+(1-v)*ah-ground)/h;
        if(bu<0 || bu>=1 || bv<0 || bv>=1) continue;
        if(mirror) bu=1-bu;
        if(mask[int(bv*64)*64+(std::min)(63,int(bu*64))]>48) return true;
    }
    return false;
}
void Renderer::DrawAddressSprite(int number,bool available,float cx,float ground,float w,float h)
{
    if(!m_PhotoAssetsReady || m_AddressBase.empty()) return;
    int key=number*2+int(available),slot;auto found=m_AddressSlots.find(key);
    if(found==m_AddressSlots.end()) {
        FlushBatch();
        if(m_AddressSlots.size()>=256) m_AddressSlots.clear();
        slot=int(m_AddressSlots.size());
        auto& texture=m_AddressPages[slot/AddressPageLayers];
        if(!texture) {
            glActiveTexture(GL_TEXTURE2);
            glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
            glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,256,256,AddressPageLayers,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glActiveTexture(GL_TEXTURE0);
        }
        m_AddressSlots[key]=slot;auto bytes=m_AddressBase;
        Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;Gdiplus::GdiplusStartup(&token,&input,nullptr);
        {
            Gdiplus::Bitmap bitmap(256,256,1024,PixelFormat32bppARGB,bytes.data());
            Gdiplus::Graphics g(&bitmap);g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            const auto& b=m_SpriteBounds[11][0];float bw=(b.u1-b.u0)*256,bh=(b.v1-b.v0)*256;
            std::wstring text=std::to_wstring(number);
            float fs=(std::min)(bh*.29f,bw*.72f/(float(text.size())*.66f));
            Gdiplus::Font font(L"Bahnschrift",fs,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
            Gdiplus::StringFormat fmt;fmt.SetAlignment(Gdiplus::StringAlignmentCenter);fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::RectF face(b.u0*256+bw*.10f,b.v0*256+bh*.13f,bw*.80f,bh*.42f);
            Gdiplus::SolidBrush paint(Gdiplus::Color(255,235,231,204));g.DrawString(text.c_str(),-1,&font,face,&fmt,&paint);
        }
        Gdiplus::GdiplusShutdown(token);glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,slot%AddressPageLayers,256,256,1,GL_BGRA,GL_UNSIGNED_BYTE,bytes.data());glActiveTexture(GL_TEXTURE0);
    } else slot=found->second;
    const auto& b=m_SpriteBounds[11][0];float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    float points[]={cx-w*.5f,ground,cx+w*.5f,ground,cx+w*.5f,ground+h,cx-w*.5f,ground+h};
    float uv[]={b.u0,b.v1,b.u1,b.v1,b.u1,b.v0,b.u0,b.v0};DrawTexturedQuad(points,uv,512+slot,.97f,.985f,1.f,1.f);
}

bool Renderer::LoadFutureProps()
{
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return false;
    wchar_t module[MAX_PATH]={};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);dir.resize(dir.find_last_of(L"\\/")+1);
    const wchar_t* kinds[]={L"smart_lamp",L"retractable_bollard",L"irrigated_planter",L"utility_node"};
    const wchar_t* states[]={L"ruined",L"stabilized",L"restored"};
    constexpr int side=512;
    std::vector<unsigned char> pixels(size_t(12)*side*side*4,0);bool ok=true;
    for(int kind=0;kind<4 && ok;++kind) for(int state=0;state<3 && ok;++state) {
        const int slot=kind*3+state;
        const std::wstring name=std::wstring(L"Background\\Props\\")+kinds[kind]+L"\\"+states[state]+L".png";
        std::wstring path;
        for(const auto& root:{dir+L"..\\SimpleGame\\Assets\\",dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",std::wstring(L"Assets\\"),std::wstring(L"SimpleGame\\Assets\\")})
            if(GetFileAttributesW((root+name).c_str())!=INVALID_FILE_ATTRIBUTES) {path=root+name;break;}
        if(path.empty()) {ok=false;break;}
        Gdiplus::Bitmap source(path.c_str());
        if(source.GetLastStatus()!=Gdiplus::Ok) {ok=false;break;}
        auto* bytes=pixels.data()+size_t(slot)*side*side*4;
        {Gdiplus::Bitmap target(side,side,side*4,PixelFormat32bppARGB,bytes);
         Gdiplus::Graphics g(&target);g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
         g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
         const float scale=float(side)/(std::max)(source.GetWidth(),source.GetHeight());
         const int w=int(source.GetWidth()*scale),h=int(source.GetHeight()*scale);
         if(g.DrawImage(&source,(side-w)/2,side-h,w,h)!=Gdiplus::Ok) {ok=false;break;}}
        int left=side,right=-1,top=side,bottom=-1;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) if(bytes[(y*side+x)*4+3]>24) {
            left=(std::min)(left,x);right=(std::max)(right,x);top=(std::min)(top,y);bottom=(std::max)(bottom,y);
        }
        if(right<left || bottom<top || (left==0 && right==side-1 && top==0 && bottom==side-1)) {ok=false;break;}
        auto& b=m_FuturePropBounds[slot];
        b.u0=float((std::max)(0,left-2))/side;b.u1=float((std::min)(side,right+3))/side;
        b.v0=float((std::max)(0,top-2))/side;b.v1=float((std::min)(side,bottom+3))/side;
        b.valid=true;b.textureLayer=8192+slot;
        auto& mask=m_FuturePropMasks[slot];mask.resize(64*64);
        for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
            const int ix=(std::min)(side-1,int((b.u0+(b.u1-b.u0)*(x+.5f)/64)*side));
            const int iy=(std::min)(side-1,int((b.v0+(b.v1-b.v0)*(y+.5f)/64)*side));
            mask[y*64+x]=bytes[(iy*side+ix)*4+3];
        }
    }
    Gdiplus::GdiplusShutdown(token);
    if(!ok) {std::cout<<"Future prop set missing or invalid; using existing props"<<std::endl;return false;}
    glActiveTexture(GL_TEXTURE6);glGenTextures(1,&m_FuturePropTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_FuturePropTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,12,0,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);glActiveTexture(GL_TEXTURE0);
    if(glGetError()==GL_NO_ERROR) return true;
    glDeleteTextures(1,&m_FuturePropTextureArray); m_FuturePropTextureArray=0;
    return false;
}

void Renderer::DrawFutureProp(int kind,int state,float cx,float ground,float w,float h,bool mirror,float alpha)
{
    if(!m_FuturePropsReady || kind<0 || kind>=4 || state<0 || state>=3) return;
    const auto& b=m_FuturePropBounds[kind*3+state];
    const float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    const float p[]={cx-w*.5f,ground,cx+w*.5f,ground,cx+w*.5f,ground+h,cx-w*.5f,ground+h};
    const float left=mirror?b.u1:b.u0,right=mirror?b.u0:b.u1;
    const float uv[]={left,b.v1,right,b.v1,right,b.v0,left,b.v0};
    DrawTexturedQuad(p,uv,8192+kind*3+state,1.f,1.f,1.f,alpha);
}
