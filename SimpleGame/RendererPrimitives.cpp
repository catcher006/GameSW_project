#include "stdafx.h"
#include "RendererInternal.h"

void Renderer::DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a)
{
	if (!m_Initialized || !points || pointCount < 3) return;

	const float scaleX = 2.f / ViewWidth();
	const float scaleY = 2.f / ViewHeight();

	for (int index = 1; index < pointCount - 1; ++index)
	{
		SubmitTriangle(
			points[0] * scaleX, points[1] * scaleY,
			points[index * 2] * scaleX, points[index * 2 + 1] * scaleY,
			points[(index + 1) * 2] * scaleX, points[(index + 1) * 2 + 1] * scaleY,
			r, g, b, a);
	}
}

void Renderer::DrawRoadPaintQuad(const float* points,float r,float g,float b,float a)
{
    if(!m_Initialized || !points) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            r,g,b,a,0.f,0.f,1.f,0.f,1.f,1.f,2050.f);
}

bool Renderer::HasLandCover(int firstX,int firstY,int side,unsigned seed) const
{
    return m_LandCoverTexture!=0 && m_LandCoverSeed==seed && m_LandCoverSide==side &&
        m_LandCoverX==firstX && m_LandCoverY==firstY;
}

void Renderer::SetLandCover(const unsigned char* weights,int firstX,int firstY,int side,unsigned seed)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !weights || side<=0) return;
    FlushBatch();
    glActiveTexture(GL_TEXTURE8);
    if(m_LandCoverTexture==0) {
        glGenTextures(1,&m_LandCoverTexture);
        glBindTexture(GL_TEXTURE_2D,m_LandCoverTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    } else glBindTexture(GL_TEXTURE_2D,m_LandCoverTexture);
    if(m_LandCoverSide==side)
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,weights);
    else glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,side,side,0,GL_RGBA,GL_UNSIGNED_BYTE,weights);
    glActiveTexture(GL_TEXTURE0);
    m_LandCoverX=firstX;
    m_LandCoverY=firstY;
    m_LandCoverSide=side;
    m_LandCoverSeed=seed;
}

void Renderer::DrawLandCoverQuad(const float* points)
{
    if(m_LandCoverTexture==0) return;
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    DrawTexturedQuad(points,uv,kLandCoverLayer);
}

void Renderer::DrawWaterQuad(const float* points,WaterBody body)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            1.f,1.f,1.f,1.f,0.f,0.f,1.f,0.f,1.f,1.f,static_cast<float>(body));
}

void Renderer::DrawCoastalGroundQuad(const float* points)
{
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    DrawTexturedQuad(points,uv,kCoastalGroundLayer);
}

void Renderer::DrawTexturedQuad(const float* points,const float* uv,int layer,
    float r,float g,float b,float a)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points || !uv || layer<0 ||
        (layer!=kCoastalGroundLayer && layer!=kLandCoverLayer && layer!=4096 && (layer<8192 || layer>=8204) && (layer<3072 || layer>=3072+kPlayerLayerCount) && layer>=kSpriteLayerOffset+kSpriteCellCount && (layer<512 || layer>=768) &&
            (layer<1024 || layer>=1024+kPlayerLayerCount) &&
            (layer<kReflectionLayerOffset || layer>=kReflectionLayerOffset+kSpriteLayerOffset+kSpriteCellCount))) return;
    if(layer>=512 && layer<768) {
        const int slot=layer-512,page=slot/AddressPageLayers;
        if(page!=m_AddressPage) {FlushBatch();m_AddressPage=page;}
        layer=512+slot%AddressPageLayers;
    }
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            r,g,b,a,uv[0],uv[1],uv[index*2],uv[index*2+1],
            uv[(index+1)*2],uv[(index+1)*2+1],float(layer));
}

void Renderer::DrawTerrainQuad(const float* points,const float* uv,int layer,
    int edgeMask,float seed,float tint)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points || !uv ||
       layer<0 || (layer>1 && layer!=17 && layer!=50 && layer!=51) || edgeMask<0 || edgeMask>15) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    const float encodedLayer=float(layer)+(float(edgeMask)+
        (std::max)(0.f,(std::min)(0.99f,seed)))/32.f;
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            tint,tint,tint,1.f,uv[0],uv[1],uv[index*2],uv[index*2+1],
            uv[(index+1)*2],uv[(index+1)*2+1],encodedLayer);
}

void Renderer::DrawSprite(int layer,int quadrant,float centerX,float groundY,
    float width,float height,float tint,float alpha,bool mirror,bool groundReflection)
{
    if(!m_PhotoAssetsReady || layer<2 || layer==16 ||
       layer==17 || layer>=kPhotoLayerCount || quadrant<0 || quadrant>=4 || width<=0.f || height<=0.f) return;
    if(groundReflection && !m_GroundReflectionReady) return;
    const SpriteBounds& region=m_SpriteBounds[layer][quadrant];
    if(!region.valid) return;
    if(layer!=16) {
        // New silhouettes retain their source proportions inside the existing
        // parcel envelope; a bungalow must not stretch into a tower.
        const float aspect=(region.u1-region.u0)/(region.v1-region.v0);
        if(width>height*aspect) width=height*aspect;
        else height=width/aspect;
    }
    const float left=mirror?region.u1:region.u0;
    const float right=mirror?region.u0:region.u1;
    if(groundReflection) {
        // The same facade and anchor are mirrored about the ground plane. The
        // short tail and lateral padding let the blurred silhouette dissolve.
        const float length=(std::min)(height,78.f);
        const float padding=(std::min)(width*.12f,8.f);
        const float padUv=padding*(right-left)/width;
        const float extent=width*.5f+padding;
        const float farV=region.v1+(region.v0-region.v1)*length/height;
        const float corners[]={centerX-extent,groundY,centerX-extent,groundY-length,
            centerX+extent,groundY-length,centerX+extent,groundY};
        const float uv[]={left-padUv,region.v1,left-padUv,farV,right+padUv,farV,right+padUv,region.v1};
        DrawTexturedQuad(corners,uv,kReflectionLayerOffset+region.textureLayer,tint,tint,tint,alpha);
        return;
    }
    const float corners[]={centerX-width*0.5f,groundY,
        centerX+width*0.5f,groundY,
        centerX+width*0.5f,groundY+height,
        centerX-width*0.5f,groundY+height};
    const float uv[]={left,region.v1,right,region.v1,
        right,region.v0,left,region.v0};
    // Every cutout receives the same cool ambient fill; its local tint
    // then expresses wear without changing the scene light direction.
    DrawTexturedQuad(corners,uv,region.textureLayer,tint*0.97f,tint*0.985f,
        tint,alpha);
}

void Renderer::DrawGroundShadow(float centerX,float centerY,
    float width,float height,float opacity)
{
    if(!m_PhotoAssetsReady) return;
    if(m_DetailedGroundShadows) {
        const float uv[]={0.f,1.f,1.f,1.f,1.f,0.f,0.f,0.f};
        auto shadow=[&](float x,float y,float alongX,float alongY,float acrossX,float acrossY,float alpha) {
            const float points[]={x-alongX-acrossX,y-alongY-acrossY,
                x+alongX-acrossX,y+alongY-acrossY,x+alongX+acrossX,y+alongY+acrossY,
                x-alongX+acrossX,y-alongY+acrossY};
            DrawTexturedQuad(points,uv,16,.022f,.028f,.037f,alpha);
        };
        if(m_WorldShadows && m_WorldSun.z>.03f && m_WorldSunStrength>.01f) {
            const auto camera=CameraProjection::Fixed35();
            const CameraProjection::Point sunOnGround={m_WorldSun.x,m_WorldSun.y,0};
            const float casterHeight=(std::max)(.5f,(std::min)(5.f,width*.045f));
            const float reach=(std::min)(8.f,casterHeight/m_WorldSun.z);
            const float dx=-CameraProjection::Dot(camera.right,sunOnGround)*reach*11.3137f;
            const float dy=-CameraProjection::Dot(camera.up,sunOnGround)*reach*11.3137f;
            const float length=std::sqrt(dx*dx+dy*dy);
            if(length>.1f) {
                const float dirX=dx/length,dirY=dy/length;
                const float halfLength=length*.64f+width*.18f;
                const float halfWidth=(std::max)(height*.55f,width*.16f);
                const float strength=m_WorldSunStrength*opacity;
                shadow(centerX+dx*.48f,centerY+dy*.48f,dirX*halfLength,dirY*halfLength,
                    -dirY*halfWidth,dirX*halfWidth,strength*.8f);
            }
        }
        // The shadow from the sun moves. The softer penumbra and dense contact
        // shadow remain at the object footprint, also when the scene is dark.
        shadow(centerX,centerY,width*.64f,0,0,height*.78f,opacity*.40f);
        shadow(centerX,centerY,width*.48f,0,0,height*.48f,opacity*.76f);
        return;
    }
    if(m_WorldShadows) {
        if(m_WorldSun.z<=.03f) return;
        const float objectHeight=(std::min)(5.f,(std::max)(.5f,width*.045f));
        const float reach=(std::min)(8.f,objectHeight/m_WorldSun.z);
        centerX-=(m_WorldSun.x-m_WorldSun.y)*reach*11.3137f*.70710678f;
        centerY-=(m_WorldSun.x+m_WorldSun.y)*reach*11.3137f*.70710678f*std::sin(35.f*3.14159265f/180.f);
        width*=1.f+(1.f-m_WorldSun.z)*.7f;
    }
    const float corners[]={centerX-width*0.5f,centerY-height*0.5f,
        centerX+width*0.5f,centerY-height*0.5f,
        centerX+width*0.5f,centerY+height*0.5f,
        centerX-width*0.5f,centerY+height*0.5f};
    const float uv[]={0.f,1.f,1.f,1.f,1.f,0.f,0.f,0.f};
    DrawTexturedQuad(corners,uv,16,0.03f,0.04f,0.045f,opacity);
}

void Renderer::DrawRect(float x, float y, float width, float height, float r, float g, float b, float a)
{
	const float halfWidth = width * 0.5f;
	const float halfHeight = height * 0.5f;
	const float points[] = { x-halfWidth, y-halfHeight, x+halfWidth, y-halfHeight,
		x+halfWidth, y+halfHeight, x-halfWidth, y+halfHeight };
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawDiamond(float x, float y, float width, float height, float r, float g, float b, float a)
{
	const float halfWidth = width * 0.5f;
	const float halfHeight = height * 0.5f;
	const float points[] = { x, y+halfHeight, x+halfWidth, y, x, y-halfHeight, x-halfWidth, y };
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a)
{
	const float dx = endX - startX;
	const float dy = endY - startY;
	const float length = sqrtf(dx * dx + dy * dy);

	if (length <= std::numeric_limits<float>::epsilon()) return;

	const float offsetX = -dy / length * thickness * 0.5f;
	const float offsetY = dx / length * thickness * 0.5f;
	const float points[] =
	{
		startX + offsetX, startY + offsetY,
		endX + offsetX, endY + offsetY,
		endX - offsetX, endY - offsetY,
		startX - offsetX, startY - offsetY,
	};
	DrawPolygon(points, 4, r, g, b, a);
}

// Layer -2 is a procedural radial light, batched alongside solid shapes.
void Renderer::DrawGlow(float x,float y,float rx,float ry,float r,float g,float b,float alpha)
{
    if(!m_Initialized || alpha<=0 || rx<=0 || ry<=0) return;
    const float l=(x-rx)*2/ViewWidth(),right=(x+rx)*2/ViewWidth();
    const float low=(y-ry)*2/ViewHeight(),high=(y+ry)*2/ViewHeight();
    SubmitTriangle(l,low,right,low,right,high,r,g,b,alpha,-1,-1,1,-1,1,1,-2);
    SubmitTriangle(l,low,right,high,l,high,r,g,b,alpha,-1,-1,1,1,-1,1,-2);
}

void Renderer::DrawCircle(float x, float y, float radius, int segments, float r, float g, float b, float a)
{
	if (!m_Initialized || segments < 3) return;

	const std::vector<float>& points = CircleMesh(segments);
	const float scaleX = 2.f / ViewWidth();
	const float scaleY = 2.f / ViewHeight();

	for (int index = 1; index < segments - 1; ++index)
	{
		SubmitTriangle(
			(x + points[0] * radius) * scaleX, (y + points[1] * radius) * scaleY,
			(x + points[index * 2] * radius) * scaleX, (y + points[index * 2 + 1] * radius) * scaleY,
			(x + points[(index + 1) * 2] * radius) * scaleX, (y + points[(index + 1) * 2 + 1] * radius) * scaleY,
			r, g, b, a);
	}
}
