#include "stdafx.h"
#include "WorldRenderingInternal.h"

void PrototypeWorld::DrawWorldBackground() {
    CameraProjection::Camera camera;camera.pixelsPerMetre=WorldContent::kPixelsPerMetre;
    camera.center={(m_CameraX-m_BackgroundCenterX)*4,(m_CameraY-m_BackgroundCenterY)*4,
        WorldContent::kCameraGroundOffsetPixels/(CameraProjection::Fixed35().up.z*camera.pixelsPerMetre)};
    const bool groundLighting=m_BackgroundPilotEnabled && m_GroundLightingEnabled;
    m_Renderer->DrawWorldBackground(nullptr,camera,DayLighting::WorldHour(m_WorldSeconds),groundLighting,
        DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
}

void PrototypeWorld::DrawFacadeShadows() {
    const auto light=DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
    const float horizontal=hypotf(light.direction.x,light.direction.y);
    if(light.strength<.04f || horizontal<.02f || light.direction.z<.03f) return;
    const float dx=-light.direction.x/horizontal,dy=-light.direction.y/horizontal;
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    for(const auto& wall:m_BackgroundOccluders) {
        const float length=(std::min)(18.f,wall.height*horizontal/light.direction.z)*.85f;
        const float halfLength=length*.58f+(wall.halfX*fabsf(dx)+wall.halfY*fabsf(dy))*.6f;
        const float halfWidth=(std::min)(8.f,(wall.halfX*fabsf(dy)+wall.halfY*fabsf(dx))*.76f)+.38f;
        const float cx=m_BackgroundCenterX+(wall.x+dx*length*.48f)*.25f;
        const float cy=m_BackgroundCenterY+(wall.y+dy*length*.48f)*.25f;
        float sx,sy;
        WorldToScreen(cx,cy,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+230.f*WorldContent::kGameplayZoom ||
           fabsf(sy)>m_WindowHeight*.5f+152.f*WorldContent::kGameplayZoom) continue;
        float corners[8];
        constexpr int side[]={-1,1,1,-1},along[]={-1,-1,1,1};
        for(int i=0;i<4;++i)
            WorldToScreen(cx+(dx*halfLength*along[i]-dy*halfWidth*side[i])*.25f,
                cy+(dy*halfLength*along[i]+dx*halfWidth*side[i])*.25f,&corners[i*2],&corners[i*2+1]);
        m_Renderer->DrawTexturedQuad(corners,uv,16,.045f,.057f,.069f,.36f*light.strength);
    }
}

void PrototypeWorld::DrawLandCover(int centerX,int centerY,int radius)
{
    // Keep spare samples beyond the view so the shader can blend and distort
    // the material boundary before the next camera-aligned upload.
    constexpr int step=12,pad=6;
    const int firstX=int(floorf(float(centerX)/step))*step-radius-pad;
    const int firstY=int(floorf(float(centerY)/step))*step-radius-pad;
    const int side=(radius+pad)*2+step+1;
    if(!m_Renderer->HasLandCover(firstX,firstY,side,m_WorldSeed)) {
        std::vector<unsigned char> weights(size_t(side)*side*4,0);
        auto sampleRow=[&](int y,int beginX,int endX) {
            auto* sample=weights.data()+(size_t(y-firstY)*side+(beginX-firstX))*4;
            for(int x=beginX;x<endX;++x,sample+=4) {
                const bool inMap=abs(x)<kWorldExtent-2 && abs(y)<kWorldExtent-2;
                Terrain ground=inMap?GetTerrain(x,y):GetBaseTerrain(x,y);
                if(ground==Terrain::Road || ground==Terrain::Bridge) ground=GetBaseTerrain(x,y);
                const bool openLot=IsOpenLotGround(x,y,ground);
                if(openLot) ground=Terrain::Field;
                switch(ground) {
                case Terrain::Forest: sample[0]=244; break;
                case Terrain::Mountain: sample[1]=240; break;
                case Terrain::Chasm: sample[1]=170; sample[2]=61; break;
                case Terrain::Water: sample[2]=190; break;
                case Terrain::Ruin: sample[3]=224; break;
                case Terrain::Rubble: sample[3]=191; sample[2]=42; break;
                default: sample[2]=49; break;
                }
                const float bankClearance=RiverBankClearance(float(x),float(y));
                if(ground==Terrain::Field && bankClearance<6.f)
                    sample[2]=static_cast<unsigned char>(49.f+127.f*(1.f-(std::max)(0.f,bankClearance)/6.f));
                else if((openLot || ground==Terrain::Field) && inMap &&
                        abs(x)<kWorldExtent-2 && abs(y)<kWorldExtent-2) {
                    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
                    // Fade the worn verge over two cells on the natural side.
                    // Keep the kerb and the traffic surface at their true width.
                    float verge=0;
                    for(int d:{1,-1,kWorldSide,-kWorldSide}) {
                        if(m_BlockGround[cell+d] || m_SidewalkTiles[cell+d]) {verge=1.f;break;}
                        if(m_BlockGround[cell+2*d] || m_SidewalkTiles[cell+2*d]) verge=.45f;
                    }
                    const float wear=.5f+.5f*sinf(x*.22f+y*.16f)*cosf(x*.11f-y*.18f);
                    const float base=openLot?58.f+70.f*wear:49.f;
                    sample[2]=static_cast<unsigned char>(base+verge*(113.f+58.f*wear-base));
                }
            }
        };
        // Each sample is pinned to a world tile, so only the uncovered part
        // of the new window needs to be classified again.
        const auto& previous=m_LandCoverSamples;
        const int sharedStart=(std::max)(firstX,previous.firstX);
        const int sharedEnd=(std::min)(firstX+side,previous.firstX+previous.side);
        for(int y=firstY;y<firstY+side;++y) {
            if(sharedStart>=sharedEnd || y<previous.firstY || y>=previous.firstY+previous.side) {
                sampleRow(y,firstX,firstX+side);
                continue;
            }
            const auto* oldRow=previous.bytes.data()+
                (size_t(y-previous.firstY)*previous.side+(sharedStart-previous.firstX))*4;
            auto* newRow=weights.data()+(size_t(y-firstY)*side+(sharedStart-firstX))*4;
            std::copy_n(oldRow,(sharedEnd-sharedStart)*4,newRow);
            sampleRow(y,firstX,sharedStart);
            sampleRow(y,sharedEnd,firstX+side);
        }
        m_Renderer->SetLandCover(weights.data(),firstX,firstY,side,m_WorldSeed);
        if(m_BackgroundPreparer) m_LandCoverSamples={firstX,firstY,side,std::move(weights)};
    }
    const float x=m_WindowWidth*.5f,y=m_WindowHeight*.5f;
    const float corners[]={-x,-y,x,-y,x,y,-x,y};
    m_Renderer->DrawLandCoverQuad(corners);
}

void PrototypeWorld::DrawGround(double* backgroundDrawMs)
{
    if(backgroundDrawMs) *backgroundDrawMs=0;
	const int cx = static_cast<int>(floorf(m_CameraX));
	const int cy = static_cast<int>(floorf(m_CameraY));
	const int radius=VisibleTileRadius();
    const bool photo=m_Renderer->HasPhotoAssets();
    if(photo) DrawLandCover(cx,cy,radius);
    for(int x=cx-radius;x<=cx+radius;++x) for(int y=cy-radius;y<=cy+radius;++y) {
        float sx,sy;
        WorldToScreen(float(x),float(y),&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+WorldContent::kTileHalfWidthPixels+1.f ||
           fabsf(sy)>m_WindowHeight*.5f+WorldContent::kTileHalfHeightPixels+1.f) continue;
        const Terrain ground=GetTerrain(x,y);
        const bool inMap=abs(x)<=kWorldExtent && abs(y)<=kWorldExtent;
        const int cell=inMap?(y+kWorldExtent)*kWorldSide+x+kWorldExtent:0;
        const bool approachPaving=inMap && m_BridgeApproachPaving[cell];
        const bool legacyWalk=photo && !m_BackgroundPilotEnabled && inMap && (m_SidewalkTiles[cell] || approachPaving);
        if(photo && ground!=Terrain::Road && ground!=Terrain::Chasm && !legacyWalk) continue;

        float corners[8];
        constexpr float offsets[4][2]={{.5f,.5f},{.5f,-.5f},{-.5f,-.5f},{-.5f,.5f}};
        for(int corner=0;corner<4;++corner)
            WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
                &corners[corner*2],&corners[corner*2+1]);
        if(!photo) {
            float r=.24f,g=.25f,b=.25f;
            switch(ground) {
            case Terrain::Road: r=.25f; g=.27f; b=.28f; break;
            case Terrain::Bridge: r=.43f; g=.41f; b=.34f; break;
            case Terrain::Ruin: r=.16f; g=.19f; b=.20f; break;
            case Terrain::Rubble: r=.29f; g=.27f; b=.23f; break;
            case Terrain::Chasm: r=.04f; g=.08f; b=.10f; break;
            case Terrain::Water: r=.05f; g=.16f; b=.21f; break;
            case Terrain::Forest: r=.13f; g=.23f; b=.17f; break;
            case Terrain::Field:
                if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
                   fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f) {r=.34f; g=.32f; b=.25f;}
                else {r=.31f; g=.31f; b=.21f;}
                break;
            case Terrain::Mountain: r=.28f; g=.32f; b=.33f; break;
            }
            if(approachPaving) {r=.39f;g=.39f;b=.36f;}
            const float variation=Noise(x/7,y/7,307)*.035f+Noise(x,y,308)*.018f;
            m_Renderer->DrawPolygon(corners,4,r+variation,g+variation,b+variation);
            continue;
        }

        auto atlasUv=[](int quadrant,float* uv) {
            const float u=(quadrant%2)*.5f,v=(quadrant/2)*.5f;
            const float values[]={u+.008f,v+.008f,u+.492f,v+.008f,
                u+.492f,v+.492f,u+.008f,v+.492f};
            std::copy(values,values+8,uv);
        };
        if(ground==Terrain::Road && !approachPaving) {
            float uv[8];
            atlasUv(inMap && m_RoadClasses[cell]==0?2:0,uv);
            int edges=0;
            constexpr int dx[]={1,0,-1,0},dy[]={0,-1,0,1};
            for(int edge=0;edge<4;++edge) {
                const auto neighbor=GetTerrain(x+dx[edge],y+dy[edge]);
                if((neighbor!=Terrain::Road && neighbor!=Terrain::Bridge) ||
                    BridgeApproachPavingAt(x+dx[edge],y+dy[edge])) edges|=1<<edge;
            }
            m_Renderer->DrawTerrainQuad(corners,uv,0,edges,Noise(x,y,391),.94f);
        } else if(ground==Terrain::Chasm) {
            float uv[8];
            atlasUv(3,uv);
            m_Renderer->DrawTexturedQuad(corners,uv,1,.89f,.89f,.89f);
        }
        if(legacyWalk) {
            const auto paving=WorldContent::SidewalkGround(WorldContent::GroundBlock(m_WorldSeed,x,y));
            float walkUv[8];
            atlasUv(paving.quadrant,walkUv);
            m_Renderer->DrawTexturedQuad(corners,walkUv,paving.layer,.94f,.94f,.94f);
            constexpr int sideX[]={1,0,-1,0},sideY[]={0,1,0,-1};
            constexpr int first[]={0,3,2,1},second[]={1,0,3,2};
            for(int edge=0;edge<4;++edge) {
                const auto neighbor=GetTerrain(x+sideX[edge],y+sideY[edge]);
                if((neighbor!=Terrain::Road && neighbor!=Terrain::Bridge) ||
                    BridgeApproachPavingAt(x+sideX[edge],y+sideY[edge])) continue;
                const int a=first[edge]*2,b=second[edge]*2;
                m_Renderer->DrawLine(corners[a],corners[a+1],corners[b],corners[b+1],
                    1.5f,.52f,.50f,.44f,.45f);
            }
        }
    }
    // One surface covers the view of both bodies, including their meeting at
    // the river mouth. The bounds check avoids the pass in inland scenes.
    bool waterVisible=false;
    if(photo)
    {
        const float halfWidth=m_WindowWidth*.5f,halfHeight=m_WindowHeight*.5f;
        const float delta=halfWidth/(WorldContent::kTileHalfWidthPixels);
        const float lo=(WorldContent::kCameraGroundOffsetPixels-halfHeight)/(WorldContent::kTileHalfHeightPixels);
        const float hi=(WorldContent::kCameraGroundOffsetPixels+halfHeight)/(WorldContent::kTileHalfHeightPixels);
        const float minX=m_CameraX+(lo-delta)*.5f,maxX=m_CameraX+(hi+delta)*.5f;
        const float minY=m_CameraY+(lo-delta)*.5f,maxY=m_CameraY+(hi+delta)*.5f;
        constexpr float shoreMargin=4.f;
        const auto viewMeetsCoast=[&](float margin){
            return (minX<WorldContent::CoastWest(m_Layout)+13.f+margin && maxY>WorldContent::kCoastNorthGate-margin) ||
                (maxY>WorldContent::CoastSouth(m_Layout)-16.f-margin &&
                 (minX< -WorldContent::kCoastBayHalfWidth+margin || maxX>WorldContent::kCoastBayHalfWidth-margin));
        };
        const float corners[]={-halfWidth,-halfHeight,halfWidth,-halfHeight,
            halfWidth,halfHeight,-halfWidth,halfHeight};
        constexpr float dryShoreMargin=19.f; // Up to 72 m, including the shore normal's slope.
        if(viewMeetsCoast(dryShoreMargin)) m_Renderer->DrawCoastalGroundQuad(corners);
        waterVisible=viewMeetsCoast(shoreMargin);
        const int riverFirst=(std::max)(int(WorldContent::kRiverMinX),int(floorf(minX-shoreMargin)));
        const int riverLast=(std::min)(int(WorldContent::kRiverMaxX),int(ceilf(maxX+shoreMargin)));
        for(int x=riverFirst;!waterVisible && x<=riverLast;++x) {
            const float center=RiverCenterAt(x),reach=RiverHalfWidthAt(x)+shoreMargin;
            waterVisible=minY<center+reach && maxY>center-reach;
        }
        if(waterVisible) m_Renderer->DrawWaterQuad(corners,WaterBody::World);
    }
	// The deck covers the riverbed. Exposed piers are added only beneath
	// its camera-facing edge, with their tops ending at the deck line.
	if(m_Renderer->HasPhotoAssets())
	{
        // Cast one soft outline for each continuous deck interior. All of the
        // deck textures then render over their shadows, including the approaches.
        const auto light=DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
        if(waterVisible && light.strength>.03f && light.direction.z>.03f) {
            const float reach=(std::min)(2.5f,1.4f/light.direction.z);
            const float shadowUv[]={0,0,1,0,1,1,0,1};
            for(size_t first=0;first<m_BridgeSpans.size();) {
                if(m_BridgeSpans[first].approach) {++first;continue;}
                size_t last=first;
                while(last+1<m_BridgeSpans.size() && !m_BridgeSpans[last+1].approach) ++last;
                float corners[8],centerX=0.f,centerY=0.f;
                for(int corner=0;corner<4;++corner) {
                    const auto& edge=m_BridgeSpans[corner<2?last:first];
                    WorldToScreen(edge.corners[corner*2]-reach*light.direction.x,
                        edge.corners[corner*2+1]-reach*light.direction.y,&corners[corner*2],&corners[corner*2+1]);
                    centerX+=corners[corner*2]*.25f;centerY+=corners[corner*2+1]*.25f;
                }
                if(std::abs(centerX)<m_WindowWidth*.5f+240.f && std::abs(centerY)<m_WindowHeight*.5f+165.f) {
                    for(int corner=0;corner<4;++corner) {
                        corners[corner*2]=centerX+(corners[corner*2]-centerX)*1.17f;
                        corners[corner*2+1]=centerY+(corners[corner*2+1]-centerY)*1.17f;
                    }
                    m_Renderer->DrawTexturedQuad(corners,shadowUv,16,.024f,.039f,.052f,.46f*light.strength);
                }
                first=last+1;
            }
        }
        const float deckUv[]={0.008f,0.008f,0.492f,0.008f,
            0.492f,0.492f,0.008f,0.492f};
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            if(span.vehicle) continue;
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f*WorldContent::kGameplayZoom ||
               fabsf(my)>m_WindowHeight*0.5f+110.f*WorldContent::kGameplayZoom) continue;
            const float crossA=hypotf(span.corners[6]-span.corners[4],
                span.corners[7]-span.corners[5]);
            const float crossB=hypotf(span.corners[0]-span.corners[2],
                span.corners[1]-span.corners[3]);
            const int strips=(std::max)(1,int(ceilf(
                (std::max)(crossA,crossB))));
            for(int strip=0;strip<strips;++strip)
            {
                const float low=float(strip)/float(strips);
                const float high=float(strip+1)/float(strips);
                float world[8],screen[8];
                for(int axis=0;axis<2;++axis)
                {
                    const float bLow=span.corners[2+axis];
                    const float bHigh=span.corners[axis];
                    const float aLow=span.corners[4+axis];
                    const float aHigh=span.corners[6+axis];
                    world[axis]=bLow+(bHigh-bLow)*high;
                    world[2+axis]=bLow+(bHigh-bLow)*low;
                    world[4+axis]=aLow+(aHigh-aLow)*low;
                    world[6+axis]=aLow+(aHigh-aLow)*high;
                }
                for(int corner=0;corner<4;++corner)
                    WorldToScreen(world[corner*2],world[corner*2+1],
                        &screen[corner*2],&screen[corner*2+1]);
                m_Renderer->DrawTexturedQuad(screen,deckUv,1,
                    0.89f,0.88f,0.85f);
                if(span.approach)
                    m_Renderer->DrawTexturedQuad(screen,deckUv,0,
                        0.80f,0.80f,0.79f,0.23f);
            }
        }
		for(int x=cx-radius;x<=cx+radius;++x)
			for(int y=cy-radius;y<=cy+radius;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge) continue;
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent) {
                    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
                    if(m_BridgeRunTiles[cell] || m_RoadClasses[cell]) continue;
                }
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+30) continue;
				float corners[8];
				const float offsets[4][2]={{0.5f,0.5f},{0.5f,-0.5f},
					{-0.5f,-0.5f},{-0.5f,0.5f}};
				for(int corner=0;corner<4;++corner)
					WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
						&corners[corner*2],&corners[corner*2+1]);
				const float uv[]={0.008f,0.008f,0.492f,0.008f,
					0.492f,0.492f,0.008f,0.492f};
				m_Renderer->DrawTexturedQuad(corners,uv,1,0.91f,0.91f,0.91f);
                const bool shoreApproach=
                    GetTerrain(x+1,y)==Terrain::Road ||
                    GetTerrain(x-1,y)==Terrain::Road ||
                    GetTerrain(x,y+1)==Terrain::Road ||
                    GetTerrain(x,y-1)==Terrain::Road;
                if(shoreApproach)
                {
                    const float roadUv[]={0.008f,0.008f,0.492f,0.008f,
                        0.492f,0.492f,0.008f,0.492f};
                    m_Renderer->DrawTexturedQuad(corners,roadUv,0,
                        0.85f,0.85f,0.85f,0.32f);
                }
			}
		for(int x=cx-radius;x<=cx+radius;++x)
			for(int y=cy-radius;y<=cy+radius;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge ||
					GetBaseTerrain(x,y)!=Terrain::Water) continue;
				if(m_RoadClasses[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) continue;
				const bool frontEdge=GetTerrain(x-1,y)!=Terrain::Bridge ||
					GetTerrain(x,y-1)!=Terrain::Bridge;
				if(!frontEdge ||
					GetBaseTerrain(x-1,y)!=Terrain::Water ||
					GetBaseTerrain(x,y-1)!=Terrain::Water) continue;
				const bool alongY=GetTerrain(x,y-2)==Terrain::Bridge &&
					GetTerrain(x,y+2)==Terrain::Bridge;
				if((alongY?y:x)%5!=0) continue;
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+65) continue;
				m_Renderer->DrawGroundShadow(sx+5.f,sy-55.f,35.f,13.f,0.46f);
				m_Renderer->DrawSprite(12,0,sx+3.f,sy-56.f,38.f,41.f,0.78f);
			}
	}
	// Surface details are a separate pass so patches can cross cell seams.
	for (int x = cx - radius; x <= cx + radius; ++x)
		for (int y = cy - radius; y <= cy + radius; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+40 || fabsf(sy)>m_WindowHeight*0.5f+24) continue;
            const Terrain terrain=GetTerrain(x,y);
            const float n=Noise(x,y,310);
            if(terrain==Terrain::Bridge)
            {
                if(m_Renderer->HasPhotoAssets() &&
                   x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_BridgeRunTiles[(y+kWorldExtent)*kWorldSide+
                       x+kWorldExtent]) continue;
                // A distinct deck and two guard rails make the crossing
                // legible above water, including on damaged rail routes.
                const bool photo=m_Renderer->HasPhotoAssets();
                if(!photo)
                    m_Renderer->DrawDiamond(sx,sy+4,65,32,0.47f,0.46f,0.39f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    if(GetTerrain(x+dx[edge],y+dy[edge])==Terrain::Bridge ||
                       (photo && GetBaseTerrain(x,y)!=Terrain::Water)) continue;
                    const float* e=edges[edge];
                    m_Renderer->DrawLine(sx+e[0],sy+e[1]+5,
                        sx+e[2],sy+e[3]+5,photo?2.3f:3.5f,
                        photo?0.29f:0.78f,photo?0.32f:0.67f,
                        photo?0.30f:0.43f);
                    const float mx=sx+(e[0]+e[2])*0.5f;
                    const float my=sy+(e[1]+e[3])*0.5f;
                    m_Renderer->DrawLine(mx,my,mx,my+(photo?11.f:17.f),
                        photo?1.6f:2.8f,photo?0.34f:0.60f,
                        photo?0.35f:0.56f,photo?0.31f:0.43f);
                }
                if((x+y)%4==0)
                {
                    const bool alongX=
                        GetTerrain(x-1,y)==Terrain::Bridge &&
                        GetTerrain(x+1,y)==Terrain::Bridge;
                    m_Renderer->DrawLine(sx-9,sy+(alongX?-4.f:4.f),
                        sx+9,sy+(alongX?4.f:-4.f),1.2f,
                        0.62f,0.58f,0.43f,0.24f);
                }
                continue;
            }
            if(terrain==Terrain::Water)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.68f) m_Renderer->DrawLine(sx-17,sy-1,sx+14,sy+4,1.2f,0.28f,0.48f,0.52f,0.45f);
                continue;
            }
            if(terrain==Terrain::Forest)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.74f)
                    LandscapePatch(m_Renderer,sx+6,sy-3,24,9,n,0.06f,0.13f,0.10f,0.43f);
                continue;
            }
            if(terrain==Terrain::Field)
            {
                const bool bank=x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
                    fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f;
                if(m_Renderer->HasPhotoAssets()) continue;
                if(bank)
                {
                    if(n>0.55f)
                    {
                        m_Renderer->DrawLine(sx-12,sy-3,sx-14,sy+8,1.2f,0.45f,0.48f,0.31f);
                        m_Renderer->DrawLine(sx+8,sy-2,sx+10,sy+7,1.f,0.43f,0.46f,0.30f);
                        LandscapePatch(m_Renderer,sx+3,sy-4,11,4,n,0.42f,0.39f,0.31f,0.52f);
                    }
                }
                else if(n>0.45f)
                    for(int furrow=0;furrow<3;++furrow)
                        m_Renderer->DrawLine(sx-21,sy-7+furrow*6,sx+17,sy+1+furrow*6,
                            1.4f,0.49f,0.44f,0.27f,0.42f);
                continue;
            }
            if(terrain==Terrain::Mountain) continue;
			if (terrain==Terrain::Road)
			{
                if(BridgeApproachPavingAt(x,y)) continue;
				if (!m_Renderer->HasPhotoAssets() && n>0.88f)
					LandscapePatch(m_Renderer,sx+7*(n-0.5f),sy,26,9,n*17,0.35f,0.37f,0.38f,0.24f);
				if (!m_Renderer->HasPhotoAssets() && n<0.13f)
				{
					m_Renderer->DrawLine(sx-14,sy-3,sx-3,sy+2,0.8f,0.17f,0.19f,0.17f,0.65f);
					m_Renderer->DrawLine(sx-3,sy+2,sx+6,sy-1,0.8f,0.17f,0.19f,0.17f,0.65f);
				}
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_RailTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent] &&
                   !m_JunctionTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent] && (x+y)%3==0)
                    m_Renderer->DrawLine(sx-10,sy-5,sx+10,sy+5,1.8f,
                        0.57f,0.53f,0.36f,0.45f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    const Terrain adjacent=GetTerrain(x+dx[edge],y+dy[edge]);
                    if((adjacent==Terrain::Road || adjacent==Terrain::Bridge) &&
                       !BridgeApproachPavingAt(x+dx[edge],y+dy[edge]))
                        continue;
                    const float* e=edges[edge];
                    if(!m_Renderer->HasPhotoAssets())
                    {
                        m_Renderer->DrawLine(sx+e[0],sy+e[1],
                            sx+e[2],sy+e[3],2.5f,0.40f,0.44f,0.44f);
                        continue;
                    }
                    if(Noise(x+dx[edge],y+dy[edge],312)<0.82f) continue;
                    const float ax=sx+e[0]*0.65f+e[2]*0.35f;
                    const float ay=sy+e[1]*0.65f+e[3]*0.35f;
                    const float bx=sx+e[0]*0.25f+e[2]*0.75f;
                    const float by=sy+e[1]*0.25f+e[3]*0.75f;
                    m_Renderer->DrawLine(ax,ay,bx,by,1.0f,
                        0.43f,0.43f,0.40f,0.24f);
                }
			}
			else
			{
				if (terrain==Terrain::Chasm && !m_Renderer->HasPhotoAssets())
				{
					if(n>0.65f)
						m_Renderer->DrawLine(sx-13,sy,sx+9,sy+1,1,0.27f,0.38f,0.34f,0.40f);
					const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
					for(int edge=0;edge<4;++edge)
						if(GetTerrain(x+dx[edge],y+dy[edge])!=Terrain::Chasm)
						{
							const float bx=sx+(dx[edge]-dy[edge])*16.f;
							const float by=sy+(dx[edge]+dy[edge])*8.f;
							LandscapePatch(m_Renderer,bx,by,15,7,n,0.25f,0.29f,0.30f);
							m_Renderer->DrawLine(bx,by,bx-3,by+11,1.4f,0.47f,0.31f,0.22f);
						}
				}
				else if(n>0.40f && !m_Renderer->HasPhotoAssets())
					LandscapePatch(m_Renderer,sx-5,sy,34,14,n*20,0.23f,0.26f,0.28f,0.35f);
			}
		}
    if(m_Renderer->HasPhotoAssets()) {
        if(backgroundDrawMs) {
            const auto started=std::chrono::steady_clock::now();
            DrawWorldBackground();
            *backgroundDrawMs=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
        } else {
            DrawWorldBackground();
        }
    }
    if(m_Renderer->HasPhotoAssets())
    {
        const float halfScreenWidth=m_WindowWidth*.5f,halfScreenHeight=m_WindowHeight*.5f;
        // World-space paint uses the measured asphalt centre and both road edges.
        auto paint=[&](const RoadPaintSegment& road,float a0,float a1,
                       float b0,float b1,float opacity) {
            // Reject the complete polygon if any covered cell belongs to a junction.
            const float wx0=road.x+(road.alongX?a0:b0),wx1=road.x+(road.alongX?a1:b1);
            const float wy0=road.y+(road.alongX?b0:a0),wy1=road.y+(road.alongX?b1:a1);
            for(int y=int(floorf(wy0+.5f));y<=int(floorf(wy1+.5f));++y)
                for(int x=int(floorf(wx0+.5f));x<=int(floorf(wx1+.5f));++x) {
                    if(abs(x)>=kWorldExtent || abs(y)>=kWorldExtent) return;
                    if(m_JunctionTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) return;
                }
            const float local[8]={a0,b0,a1,b0,a1,b1,a0,b1};
            float points[8];
            for(int i=0;i<4;++i) {
                const float wx=road.x+(road.alongX?local[i*2]:local[i*2+1]);
                const float wy=road.y+(road.alongX?local[i*2+1]:local[i*2]);
                const int tx=int(floorf(wx+0.5f)),ty=int(floorf(wy+0.5f));
                const Terrain ground=GetTerrain(tx,ty);
                if(!road.bridgeDeck && ((ground!=Terrain::Road && ground!=Terrain::Bridge) ||
                    m_RoadClasses[(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent]==0)) return;
                WorldToScreen(wx,wy,&points[i*2],&points[i*2+1]);
            }
            const auto horizontal=std::minmax({points[0],points[2],points[4],points[6]});
            const auto vertical=std::minmax({points[1],points[3],points[5],points[7]});
            if(horizontal.second < -halfScreenWidth || horizontal.first > halfScreenWidth ||
                vertical.second < -halfScreenHeight || vertical.first > halfScreenHeight) return;
            m_Renderer->DrawRoadPaintQuad(points,.56f,.70f,.75f,opacity);
        };
        const float paintRadius=radius+2.f;
        auto drawRoad=[&](const RoadPaintSegment& road) {
            if(fabsf(road.x-m_CameraX)>paintRadius || fabsf(road.y-m_CameraY)>paintRadius) return;
            if(!IsRoadPaintVisible(road)) return;
            const int roadX=int(floorf(road.x+.5f)),roadY=int(floorf(road.y+.5f));
            const auto carriageway=GetTerrain(roadX,roadY);
            const bool detailedRoad=m_BackgroundPilotEnabled &&
                (road.bridgeDeck || carriageway==Terrain::Road || carriageway==Terrain::Bridge);
            const float alpha=.90f;
            const float edge=road.halfWidth-.10f;
            if(road.crossingDirection) {
                const bool negativeSide=(road.crossingDirection>0)==road.alongX;
                const float from=negativeSide?-edge:.13f,to=negativeSide?-.13f:edge;
                if(detailedRoad) {
                    // Twin inset strips and short threshold marks delimit the pedestrian zone.
                    paint(road,-.52f,-.44f,-edge,edge,alpha);
                    paint(road,.44f,.52f,-edge,edge,alpha);
                    for(int sign:{-1,1}) for(int bar=0;bar<3;++bar) {
                        const float lateral=sign*(edge-.13f-bar*.19f);
                        paint(road,-.27f,.27f,lateral-.028f,lateral+.028f,.64f);
                    }
                    const float stop=road.crossingDirection>0?-.89f:.89f;
                    paint(road,stop-.033f,stop+.033f,from,to,alpha);
                    return;
                }
                // Zebra bars run ALONG traffic, repeated ACROSS the road width.
                const int bars=int(floorf((2.f*edge)/0.25f));
                const float start=-float(bars-1)*0.125f;
                for(int bar=0;bar<bars;++bar) {
                    const float b=start+bar*0.25f;
                    paint(road,-0.50f,0.50f,b-0.065f,b+0.065f,alpha);
                }
                // Stop lines are outside the crossing, one per incoming half-road.
                // Only the incoming carriageway gets a stop line, behind its crossing.
                if(road.crossingDirection>0)
                    paint(road,-0.92f,-0.85f,from,to,alpha);
                else paint(road,0.85f,0.92f,from,to,alpha);
                return;
            }
            if(road.nearJunction) return;
            const float station=road.alongX?road.x:road.y;
            // Keep the service lamps and arrows at the outer edges unobstructed.
            const int lanes=road.lanes();
            if(lanes<1) return;
            paint(road,-.50f,.50f,-.033f,.033f,alpha);
            if(int(floorf(station))%2!=0) for(int lane=1;lane<lanes;++lane) {
                const float b=road.boundary(lane);
                for(int sign:{-1,1}) paint(road,-.34f,.34f,sign*b-.026f,sign*b+.026f,.82f);
            }
        };
        if(m_RenderIndex.roadOrder.empty() || m_RenderIndex.roadOrder.size()!=m_RoadPaintSegments.size()) {
            for(const auto& road:m_RoadPaintSegments) drawRoad(road);
        } else {
            auto& nearby=m_RenderIndex.visiblePaint;
            nearby.clear();
            const auto first=std::lower_bound(m_RenderIndex.roadOrder.begin(),m_RenderIndex.roadOrder.end(),-paintRadius,
                [this](size_t index,float edge) {return m_RoadPaintSegments[index].x-m_CameraX<edge;});
            for(auto it=first;it!=m_RenderIndex.roadOrder.end();++it) {
                const auto& road=m_RoadPaintSegments[*it];
                if(road.x-m_CameraX>paintRadius) break;
                if(fabsf(road.y-m_CameraY)<=paintRadius) nearby.push_back(*it);
            }
            // The paint polygons blend, so keep their original submission order.
            std::sort(nearby.begin(),nearby.end());
            for(size_t index:nearby) drawRoad(m_RoadPaintSegments[index]);
        }
    }
    if(m_Renderer->HasPhotoAssets())
    {
        // Continuous fascia and guardrails follow the same smoothed band
        // as the deck. Posts are sparse and stop at shore approaches.
        int visibleSpan=0;
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            if(span.vehicle) continue;
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f*WorldContent::kGameplayZoom ||
               fabsf(my)>m_WindowHeight*0.5f+110.f*WorldContent::kGameplayZoom) continue;
            const int sides[][2]={{0,6},{2,4}};
            for(unsigned side=0;side<2;++side)
            {
                if(!(span.shoulderSides&(1u<<side))) continue;
                const auto& edge=sides[side];
                const int a=edge[0],b=edge[1];
                m_Renderer->DrawLine(projected[a],projected[a+1]-3.f,
                    projected[b],projected[b+1]-3.f,3.2f,
                    0.25f,0.28f,0.27f,0.55f);
                m_Renderer->DrawLine(projected[a],projected[a+1]+6.f,
                    projected[b],projected[b+1]+6.f,2.0f,
                    0.41f,0.44f,0.40f,0.74f);
                if(!span.approach && visibleSpan%3==0)
                    m_Renderer->DrawLine(projected[a],
                        projected[a+1]-3.f,projected[a],
                        projected[a+1]+16.f,1.6f,
                        0.38f,0.40f,0.35f,0.73f);
            }
            ++visibleSpan;
        }
    }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled) {
        const float uv[]={0.008f,0.008f,0.492f,0.008f,0.492f,0.492f,0.008f,0.492f};
        auto paving=[&](float x0,float y0,float x1,float y1) {
            float corners[8];
            WorldToScreen(x0,y0,&corners[0],&corners[1]);
            WorldToScreen(x1,y0,&corners[2],&corners[3]);
            WorldToScreen(x1,y1,&corners[4],&corners[5]);
            WorldToScreen(x0,y1,&corners[6],&corners[7]);
            m_Renderer->DrawTexturedQuad(corners,uv,0,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,1.f);
        };
        for(int y=cy-radius;y<=cy+radius;++y) for(int x=cx-radius;x<=cx+radius;++x) {
            if(abs(x)>=kWorldExtent-1 || abs(y)>=kWorldExtent-1) continue;
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(!m_FacilityAccess[cell] || GetTerrain(x,y)==Terrain::Road || GetTerrain(x,y)==Terrain::Bridge) continue;
            auto joins=[&](int nx,int ny) {
                return m_FacilityAccess[(ny+kWorldExtent)*kWorldSide+nx+kWorldExtent] || GetTerrain(nx,ny)==Terrain::Road;
            };
            paving(x-0.30f,y-0.30f,x+0.30f,y+0.30f);
            if(joins(x+1,y)) paving(x+0.30f,y-0.30f,x+0.53f,y+0.30f);
            if(joins(x-1,y)) paving(x-0.53f,y-0.30f,x-0.30f,y+0.30f);
            if(joins(x,y+1)) paving(x-0.30f,y+0.30f,x+0.30f,y+0.53f);
            if(joins(x,y-1)) paving(x-0.30f,y-0.53f,x+0.30f,y-0.30f);
        }
    }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled)
        for(const auto& site:m_Facilities) {
            if(std::abs(site.x-cx)>31 || std::abs(site.y-cy)>31) continue;
            DrawBuildingFootpath(site.x+WorldContent::FacilityAccessOffset(site.type).x,site.y+WorldContent::FacilityAccessOffset(site.type).y+2,0,-1,3);
        }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled)
        for(const BuildingParcel& parcel:m_Buildings)
        {
            if(std::abs(parcel.x-cx)>31 || std::abs(parcel.y-cy)>31)
                continue;
            float sx,sy;
            WorldToScreen(float(parcel.x),float(parcel.y),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+95.f ||
               fabsf(sy)>m_WindowHeight*0.5f+90.f) continue;
            DrawBuildingFootpath(parcel.x,parcel.y,
                parcel.facingX,parcel.facingY,parcel.roadDistance);
        }
    if(m_Renderer->HasPhotoAssets() && m_BackgroundPilotEnabled && m_GroundLightingEnabled) {
        DrawFacadeShadows();
    }
}
