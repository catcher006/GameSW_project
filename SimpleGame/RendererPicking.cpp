#include "stdafx.h"
#include "RendererInternal.h"

void Renderer::BeginPicking(const void* owner,int site,int floor,bool canPickBackpack)
{
    m_PickOwner=owner;
    m_PickSite=site;
    m_PickFloor=floor;
    m_CanPickBackpack=canPickBackpack;
}

unsigned Renderer::RegisterPick(PickKind kind,int index,bool inReach)
{
    // Zero belongs to scenery. 32767 is reserved for the ground backpack.
    if(!m_PickOwner || m_PickTargets.size()>=32766) return 0;
    m_PickTargets.push_back({kind,index});
    return unsigned(m_PickTargets.size())|(inReach?0x8000u:0u);
}

void Renderer::TagLoot(unsigned pick,int item,float distance,float x,float y)
{
    const unsigned id=pick&32767u;
    if(!id || id>m_PickTargets.size() || item<0 || item>ItemArt::Count) return;
    if(m_LootRows.size()<=id) m_LootRows.resize(id+1);
    m_LootRows[id]=static_cast<unsigned char>(item+1);
    if((pick&32768u) && (!m_ClosePick || distance<m_CloseDistance)) {
        m_CloseItem=item;m_ClosePick=id;m_CloseDistance=distance;
        m_CloseX=m_WindowSizeX*.5f+x*m_ViewZoom;
        m_CloseY=m_WindowSizeY*.5f+y*m_ViewZoom;
    }
}

Renderer::Pick Renderer::FocusedLoot(const void* owner,int site,int floor) const
{
    if(!owner || owner!=m_PickOwner || site!=m_PickSite || floor!=m_PickFloor || m_LootRows.empty()) return {};
    if(m_PointerX>=0 && m_PointerY>=0 && m_PointerX<1 && m_PointerY<1) {
        const auto hit=PickAt(owner,site,floor,float((m_PointerX-.5)*ViewWidth()),float((.5-m_PointerY)*ViewHeight()));
        for(size_t i=1;i<m_LootRows.size();++i)
            if(m_LootRows[i] && m_PickTargets[i-1].kind==hit.kind && m_PickTargets[i-1].index==hit.index) return hit;
    }
    return m_ClosePick?m_PickTargets[m_ClosePick-1]:Pick{};
}

// One byte per pick ID followed by cached Korean glyph masks. Hover never
// stalls the render loop with a synchronous read of the selection buffer.
void Renderer::BindLootLabels(bool hover)
{
    // E targets the door. Keep the pick data for explicit clicks and F.
    if(m_HideLootLabels) {
        glUniform4i(m_LootHintLocation,0,0,0,0);
        return;
    }
    const bool mouse=hover && !m_LootRows.empty();
    glUniform4i(m_LootHintLocation,m_CloseItem+1,int(m_CloseX),int(m_CloseY),mouse?int(m_LootRows.size()):0);
    if(!mouse && !m_ClosePick) return;
    glActiveTexture(GL_TEXTURE2);
    if(!m_LootAtlas) {
        constexpr int w=256,h=32*(ItemArt::Count+2);
        BITMAPINFO info={};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        unsigned char* bits=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&bits),nullptr,0);
        HFONT font=CreateFontW(-16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"맑은 고딕");
        if(!dc || !bitmap || !font || !bits) {
            if(font) DeleteObject(font);
            if(bitmap) DeleteObject(bitmap);
            if(dc) DeleteDC(dc);
            glUniform4i(m_LootHintLocation,0,0,0,0);glActiveTexture(GL_TEXTURE0);return;
        }
        auto prevBitmap=SelectObject(dc,bitmap),prevFont=SelectObject(dc,font);
        PatBlt(dc,0,0,w,h,BLACKNESS);
        SetTextColor(dc,RGB(255,255,255));SetBkMode(dc,TRANSPARENT);
        for(int i=0;i<=ItemArt::Count+1;++i) {
            RECT key={0,i*32,32,i*32+32},name={41,i*32,251,i*32+32};
            DrawTextW(dc,L"E",1,&key,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
            const wchar_t* label=i>ItemArt::Count?L"가까이 다가가세요":i==ItemArt::Count?L"고철 · 기계부품":ItemArt::Name(i);
            DrawTextW(dc,label,-1,&name,
                DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            if(i<=ItemArt::Count) {
                RECT action={151,i*32,193,i*32+32};
                DrawTextW(dc,i==ItemArt::Cache?L"열기":i==ItemArt::Count?L"회수":L"줍기",-1,&action,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
            }
        }
        GdiFlush();
        std::vector<unsigned char> mask(w*h);
        for(int i=0;i<w*h;++i) mask[i]=bits[4*i];
        SelectObject(dc,prevFont);SelectObject(dc,prevBitmap);
        DeleteObject(font);DeleteObject(bitmap);DeleteDC(dc);
        glGenTextures(1,&m_LootAtlas);
        glBindTexture(GL_TEXTURE_2D,m_LootAtlas);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,w,128+h,0,GL_RED,GL_UNSIGNED_BYTE,nullptr);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,128,w,h,GL_RED,GL_UNSIGNED_BYTE,mask.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    } else glBindTexture(GL_TEXTURE_2D,m_LootAtlas);
    if(mouse) {
        const auto count=m_LootRows.size();
        const int rows=(int(count)+255)/256;
        m_LootRows.resize(rows*256);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,256,rows,GL_RED,GL_UNSIGNED_BYTE,m_LootRows.data());
        m_LootRows.resize(count);
    }
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::SetBatchPick(unsigned id)
{
    if(id==m_BatchPick) return;
    FlushBatch();
    m_BatchPick=id;
}

Renderer::Pick Renderer::PickAt(const void* owner,int site,int floor,float x,float y) const
{
    if(!owner || owner!=m_PickOwner || site!=m_PickSite || floor!=m_PickFloor) return {};
    const double u=double(x)/ViewWidth()+.5,v=.5-double(y)/ViewHeight();
    if(!(u>=0 && v>=0 && u<1 && v<1)) return {};
    // Only deliberate input (click or F) reads a pixel. Hover stays on the GPU.
    GLint previous=0,pack=0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&previous);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
    if(pack) glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    // Pixel pack skips are global. Never let a capture reader redirect
    // this one-pixel read past our four-byte destination.
    GLint rows=0,pixels=0,swap=0;
    glGetIntegerv(GL_PACK_SKIP_ROWS,&rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&pixels);
    glGetIntegerv(GL_PACK_SWAP_BYTES,&swap);
    if(rows) glPixelStorei(GL_PACK_SKIP_ROWS,0);
    if(pixels) glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    if(swap) glPixelStorei(GL_PACK_SWAP_BYTES,0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,m_SceneFrameBuffer);
    GLint sceneReadBuffer=0;
    glGetIntegerv(GL_READ_BUFFER,&sceneReadBuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    GLuint id=0;
    glReadPixels(int(u*m_WindowSizeX),int(m_WindowSizeY)-1-int(v*m_WindowSizeY),
        1,1,GL_RED_INTEGER,GL_UNSIGNED_INT,&id);
    glReadBuffer(sceneReadBuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,previous);
    if(rows) glPixelStorei(GL_PACK_SKIP_ROWS,rows);
    if(pixels) glPixelStorei(GL_PACK_SKIP_PIXELS,pixels);
    if(swap) glPixelStorei(GL_PACK_SWAP_BYTES,swap);
    if(pack) glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    id&=0x7fffu;
    if(id==32767) return {PickKind::Backpack,0};
    return id && id<=m_PickTargets.size()?m_PickTargets[id-1]:Pick{};
}
