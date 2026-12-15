#include "stdafx.h"
#include "WorldRenderingInternal.h"

namespace {
    const auto kActorMargins=[] {
        std::array<float,3> margins={{190.f*WorldContent::kGameplayZoom,
            290.f*WorldContent::kGameplayZoom,100.f*WorldContent::kGameplayZoom}};
        for(int type=0;type<int(WorldContent::kSiteTypeCount);type++) {
            const auto size=WorldContent::FacilityPhysicalRule(type);
            margins[0]=(std::max)(margins[0],WorldContent::ProjectedWidth(size.lengthMeters,size.widthMeters)*.5f);
            margins[1]=(std::max)(margins[1],WorldContent::ProjectedBuildingHeight(
                size.lengthMeters,size.widthMeters,size.heightMeters));
            margins[2]=(std::max)(margins[2],WorldContent::ProjectedGroundDepth(size.lengthMeters,size.widthMeters)*.5f);
        }
        return margins;
    }();
	// Soft-edged, irregular silhouettes, all submitted through the existing batch renderer.
}

void PrototypeWorld::RenderIndex::Build(const std::vector<BuildingParcel>& buildings,const std::vector<RoadPaintSegment>& paint) {
    columns.resize(kWorldSide);
    for(int index=0;index<int(buildings.size());++index) {
        const auto& parcel=buildings[index];
        columns[parcel.x+kWorldExtent].push_back(index);
    }
    // The painted road layout stays fixed after world generation.
    roadOrder.resize(paint.size());
    for(size_t index=0;index<roadOrder.size();++index) roadOrder[index]=index;
    std::sort(roadOrder.begin(),roadOrder.end(),[&paint](size_t a,size_t b) {
        return paint[a].x<paint[b].x;
    });
}

void PrototypeWorld::RenderIndex::SelectBuildings(const std::vector<BuildingParcel>& buildings,int centerX,int centerY,int radius,std::vector<int>& candidates) const {
    candidates.clear();
    if(columns.empty()) {
        for(int index=0;index<int(buildings.size());++index) {
            const auto& parcel=buildings[index];
            if(std::abs(parcel.x-centerX)<=radius && std::abs(parcel.y-centerY)<=radius)
                candidates.push_back(index);
        }
        return;
    }
    const int firstX=(std::max)(-kWorldExtent,centerX-radius);
    const int lastX=(std::min)(kWorldExtent,centerX+radius);
    for(int x=firstX;x<=lastX;++x)
        for(int index:columns[x+kWorldExtent])
            if(std::abs(buildings[index].y-centerY)<=radius) candidates.push_back(index);
    // Stable depth sorts rely on the original parcel order for equal-depth objects.
    std::sort(candidates.begin(),candidates.end());
}

void PrototypeWorld::WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const
{
    const float localX=worldX-m_CameraX,localY=worldY-m_CameraY;
    *screenX=(localX-localY)*(WorldContent::kTileHalfWidthPixels);
    *screenY=((localX+localY)*(WorldContent::kTileHalfHeightPixels)-WorldContent::kCameraGroundOffsetPixels);
}

bool PrototypeWorld::IsRoadPaintVisible(const RoadPaintSegment& road) const
{
    float screenX,screenY;
    WorldToScreen(road.x,road.y,&screenX,&screenY);
    // The fixed projection gives both ground axes equal magnitude. Use the
    // full road width and the longest mark, including crossing stop bars.
    const float projectedExtent=road.halfWidth+(road.crossingDirection?.93f:.5f);
    return std::abs(screenX)<=m_WindowWidth*.5f+projectedExtent*WorldContent::kTileHalfWidthPixels &&
        std::abs(screenY)<=m_WindowHeight*.5f+projectedExtent*WorldContent::kTileHalfHeightPixels;
}

Background::AlleySurface::Profile PrototypeWorld::AlleyProfileAt(int cell) const {
    Background::AlleySurface::Profile profile;
    const int depth=m_AlleyDepthCm[cell];
    if(!depth) return profile;
    profile.center=-depth*.01f;
    constexpr int offsets[]={1,kWorldSide,-1,-kWorldSide};
    for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
        const int next=cell+offsets[edge];
        if(m_AlleyDepthCm[next] && (m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3))))
            profile.seams[edge]=-(depth+m_AlleyDepthCm[next])*.005f;
    }
    return profile;
}

float PrototypeWorld::AlleyHeightOffsetAt(float worldX,float worldY) const {
    if(m_AlleySurfaceEdges.empty() || std::abs(worldX)>=kWorldExtent-2 || std::abs(worldY)>=kWorldExtent-2) return 0.f;
    const int x=int(std::floor(worldX+.5f)),y=int(std::floor(worldY+.5f));
    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
    if(!m_AlleyDepthCm[cell]) return 0.f;
    return Background::AlleySurface::HeightOffsetAt(m_AlleySurfaceEdges[cell],AlleyProfileAt(cell),
        (worldX-x)*4.f,(worldY-y)*4.f);
}

float PrototypeWorld::PlayerRenderElevation() const {
    if(m_PlayerUsesBuildingSurface) return m_PlayerElevation;
    return m_BackgroundPilotEnabled && m_Renderer && m_Renderer->HasPhotoAssets() ?
        AlleyHeightOffsetAt(m_PlayerX,m_PlayerY) : 0.f;
}

float PrototypeWorld::BackpackRenderElevation() const {
    if(m_BackpackGround.usesBuildingSurface) return m_BackpackGround.elevation;
    return m_BackgroundPilotEnabled && m_Renderer->HasPhotoAssets()?
        AlleyHeightOffsetAt(m_BackpackGround.x,m_BackpackGround.y):0.f;
}

void PrototypeWorld::ActorWorldToScreen(float worldX,float worldY,float* screenX,float* screenY,bool player) const {
    WorldToScreen(worldX,worldY,screenX,screenY);
    if(player) {
        *screenY+=WorldContent::ProjectedHeight(PlayerRenderElevation());
    } else if(m_BackgroundPilotEnabled && m_Renderer && m_Renderer->HasPhotoAssets()) {
        *screenY+=WorldContent::ProjectedHeight(AlleyHeightOffsetAt(worldX,worldY));
    }
}

ModularBuildings::Visibility PrototypeWorld::BuildingVisibility(int model,int index,bool facility) const
{
    ModularBuildings::Visibility visibility;
    if(m_Interior.model>=0 && m_Interior.facility==facility && m_Interior.index==index) {
        visibility.activeFloor=m_PlayerFloor;
        visibility.hideRoof=true;
        visibility.cutaway=true;
        visibility.entranceModel=model;
    }
    visibility.doorProgress=DoorPose(facility,index);
    return visibility;
}

// Frame the entire active slab in the same isometric coordinates used by
// picking. The street zoom is kept separately and restored on exit.
void PrototypeWorld::FrameInterior()
{
    if(m_Interior.model<0) {
        if(m_Renderer->EndInteriorView() || m_FramedModel>=0) {
            m_CameraX=m_PlayerX;m_CameraY=m_PlayerY;
            m_FramedModel=-1;
            Resize(int(std::lround(m_Renderer->ViewWidth())),int(std::lround(m_Renderer->ViewHeight())));
        }
        return;
    }
    const auto& t=m_Interior;
    const bool changed=m_FramedModel!=t.model || m_FramedFloor!=m_PlayerFloor || m_FramedFacing!=t.facingX*2+t.facingY;
    if(changed) {
        const auto* model=ModularBuildings::Get(t.model);
        if(!model) return;
        ModularBuildings::Bounds floor;
        for(const auto& part:model->parts) {
            if(part.role!=ModularBuildings::Floor || part.roofAttached || part.visualOnly ||
               (std::max)(0,part.floor)!=m_PlayerFloor) continue;
            floor.Add(part.bounds.minimum);floor.Add(part.bounds.maximum);
        }
        if(floor.minimum.x>floor.maximum.x) floor=model->bounds;
        const auto bounds=ModularBuildings::RotateBounds(floor,t.facingX,t.facingY);
        const auto lo=bounds.minimum,hi=bounds.maximum;
        m_FrameX=WorldContent::MetresToTiles((lo.x+hi.x)*.5f);
        m_FrameY=WorldContent::MetresToTiles((lo.y+hi.y)*.5f);
        const float span=WorldContent::MetresToTiles(hi.x-lo.x+hi.y-lo.y);
        m_FrameWidth=span*WorldContent::kTileHalfWidthPixels+32.f;
        m_FrameHeight=span*WorldContent::kTileHalfHeightPixels+WorldContent::ProjectedHeight(hi.z-lo.z+3.f);
        m_FrameRise=WorldContent::ProjectedHeight((hi.z+lo.z)*.5f+1.f)-WorldContent::kCameraGroundOffsetPixels;
        m_FramedModel=t.model;m_FramedFloor=m_PlayerFloor;m_FramedFacing=t.facingX*2+t.facingY;
    }
    const bool follow=m_Renderer->SetInteriorView(m_FrameWidth,m_FrameHeight,changed);
    const float shift=m_FrameRise/(2.f*WorldContent::kTileHalfHeightPixels);
    m_CameraX=t.x+m_FrameX+shift;m_CameraY=t.y+m_FrameY+shift;
    if(follow) {
        const float rise=WorldContent::ProjectedHeight(m_PlayerElevation)/(2.f*WorldContent::kTileHalfHeightPixels);
        m_CameraX=m_PlayerX+rise;m_CameraY=m_PlayerY+rise;
    }
    const int width=int(std::lround(m_Renderer->ViewWidth())),height=int(std::lround(m_Renderer->ViewHeight()));
    Resize(width,height);
}

// World-space anchors keep the trail fixed while the camera follows the player.
void PrototypeWorld::DrawGuardAttack(const DistrictGuard& g,float x,float y)
{
    if(g.disabled || !g.locked || (g.state!=GuardState::Windup && g.flash<=0)) return;
    const bool laser=g.Attack()==GuardAttack::Laser,drop=g.Attack()==GuardAttack::Drop;
    const float px=1.f/m_Renderer->ViewZoom();
    const float glow=g.flash/DistrictGuard::FlashSeconds;
    const float charge=glow>0?1.f:GuardMesh::unit(1.f-g.timer/DistrictGuard::ChargeSeconds);
    const float red=laser?1.f:drop?.78f:.14f,green=laser?.26f:drop?.36f:.94f,blue=laser?.1f:1.f;
    const auto p=g.Position();
    const float dx=g.markX-p[0],dy=g.markY-p[1];
    const float X=x+(dx-dy)*WorldContent::kTileHalfWidthPixels;
    const float Y=y+(dx+dy)*WorldContent::kTileHalfHeightPixels;
    auto line=[&](float a,float b,float c,float d,float width,float alpha) {
        m_Renderer->DrawLine(a,b,c,d,width*px,red,green,blue,alpha);
    };
    const float h=WorldContent::ProjectedHeight(.92f);
    const float power=glow>0?glow:.42f+.55f*charge;
    const float phase=1.f-glow;
    const float tick=m_WorldSeconds*5.f;
    auto flare=[&](float a,float b,float r,float energy) {
        const float size=r*px;
        m_Renderer->DrawGlow(a,b,6*size,6*size,red,green,blue,.78f*energy);
        m_Renderer->DrawGlow(a,b,8*size,.49f*size,red,green,blue,energy);
        m_Renderer->DrawGlow(a,b,2*size,2*size,1,.95f,1,energy);
        m_Renderer->DrawCircle(a,b,size*.42f,16,1,.98f,1,energy);
    };
    flare(x,y+h,9+charge*12,power);
    const float burst=glow*glow;
    const float ground=laser?X:drop?X:x;
    const float spread=drop?.78f:laser?.66f:1.38f;
    const float halo=WorldContent::kTileHalfWidthPixels*spread;
    m_Renderer->DrawGlow(ground,Y,halo,halo*.57f,red,green,blue,
        glow>0?.95f*glow:.16f+.25f*charge);
    if(glow>0) {
        const float ox=laser?X:drop?X:x,oy=laser?Y+h:drop?Y:y+h;
        flare(ox,oy,22+burst*27,glow);
        // A fast white centre followed by a softer expanding shock front.
        const float ringRadius=halo*(.24f+.76f*sqrtf(phase));
        for(int i=0;i<48;++i) {
            const float a=i*.13089969f,b=a+.13f;
            line(ground+ringRadius*cosf(a),Y+ringRadius*.57f*sinf(a),
                 ground+ringRadius*cosf(b),Y+ringRadius*.57f*sinf(b),4+9*burst,.68f*glow);
        }
        for(int i=0;i<42;++i) {
            const float angle=2.39996f*i;
            const float speed=px*(68+(i*37)%165);
            const float vx=cosf(angle)*speed,vy=(sinf(angle)+.56f)*speed;
            const float t=sqrtf(phase),tail=fmaxf(0.f,t-.26f*glow);
            line(ox+vx*tail,oy+vy*tail-55*px*tail*tail,
                 ox+vx*t,oy+vy*t-55*px*phase,2.f+(i%3)*1.25f,glow);
            if(i%3==0) m_Renderer->DrawGlow(ox+vx*t,oy+vy*t-55*px*phase,13*px,13*px,1,1,1,glow);
        }
    } else {
        for(int i=0;i<10;++i) {
            const float angle=i*2.4f+tick;
            const float distance=px*(11+32*fmodf(i*.37f+1.f-charge,1.f));
            const float a=cosf(angle)*distance,b=sinf(angle)*distance;
            line(x+a,y+h+b,x+a*.79f,y+h+b*.79f,2,power);
        }
    }
    if(laser) {
        const float length=fmaxf(.001f,hypotf(dx,dy));
        const float u=(dy+dx)/length*DistrictGuard::BeamWidth*WorldContent::kTileHalfWidthPixels;
        const float v=(dy-dx)/length*DistrictGuard::BeamWidth*WorldContent::kTileHalfHeightPixels;
        for(float side:{-1.f,1.f}) line(x+side*u,y+side*v,X+side*u,Y+side*v,1.4f,power);
        if(glow>0) {
            for(int i=1;i<=6;++i) line(x,y+h,X,Y+h,i*17.f,glow*.85f/i);
            for(int j=1;j<8;++j) {
                const float k=j/8.f;
                m_Renderer->DrawGlow(x+(X-x)*k,y+h+(Y-y)*k,92*px,92*px,1,.16f,.035f,.48f*glow);
            }
            m_Renderer->DrawLine(x,y+h,X,Y+h,(6+8*burst)*px,1,.98f,.85f,glow);
            for(float side:{-1.f,1.f}) {
                float a=x,b=y+h;
                for(int i=1;i<=22;++i) {
                    const float t=i/22.f;
                    const float wave=side*sinf(t*3.14159f)*cosf(t*19.f+phase*16.f)*glow*1.12f;
                    const float c=x+t*(X-x)+u*wave,d=y+h+t*(Y-y)+v*wave;
                    line(a,b,c,d,4.6f,glow);a=c;b=d;
                }
            }
        } else {
            line(x,y+h,X,Y+h,1.8f,power);
            const float f=fmodf(charge*3,1.f);
            flare(x+f*(X-x),y+h+f*(Y-y),6,power);
        }
        return;
    }
    const float radius=(drop?DistrictGuard::DropRadius:DistrictGuard::PulseRadius)*1.414214f;
    const float rx=radius*WorldContent::kTileHalfWidthPixels,ry=radius*WorldContent::kTileHalfHeightPixels;
    auto ring=[&](float size,float width,float alpha) {
        float a=X+rx*size,b=Y;
        for(int i=1;i<=40;++i) {
            const float t=i*.157079633f,c=X+cosf(t)*rx*size,d=Y+sinf(t)*ry*size;
            line(a,b,c,d,width,alpha);a=c;b=d;
        }
    };
    ring(1,4,power);
    ring(1,17,power*.32f);
    for(int i=0;i<12;++i) {
        const float t=i*.523599f+tick*.34f;
        line(X+rx*cosf(t),Y+ry*sinf(t),X+rx*.90f*cosf(t),Y+ry*.90f*sinf(t),2.6f,power);
    }
    const float wave=g.WaveRadius(DistrictGuard::FlashSeconds-g.flash)/DistrictGuard::PulseRadius;
    ring(glow>0?(drop?1.f-.7f*glow:wave):drop?1-charge:charge,glow>0?8.f:2.f,power);
    if(drop) {
        const float top=Y+WorldContent::ProjectedHeight(6.4f);
        const float head=glow>0?Y:top-(top-Y)*charge*charge;
        m_Renderer->DrawGlow(X,(top+Y)*.5f,rx*1.9f,top-Y,red,green,blue,power*.68f);
        line(X,Y,X,top,glow>0?94.f:3.f,power*.38f);
        line(X,head,X,top,glow>0?53.f:10.f,power*.72f);
        m_Renderer->DrawLine(X,head,X,top,px*(glow>0?21:3),1,.87f,1,power);
        flare(X,head,12+10*charge,power);
        for(float side:{-1.f,1.f}) {
            float a=X,b=head;
            for(int i=1;i<=32;++i) {
                const float f=i/32.f;
                const float t=f*13.f+tick*2;
                const float c=X+rx*side*.93f*cosf(t)*sinf(f*3.14159f);
                const float d=head+f*(top-head);
                line(a,b,c,d,5,power);a=c;b=d;
            }
        }
    } else if(glow>0) {
        for(int i=0;i<10;++i) {
            const float t=i*.628319f+glow*.28f;
            float a=x,b=y+h;
            for(int j=1;j<=9;++j) {
                const float f=j/9.f;
                const float wiggle=sinf(f*3.14159f)*.11f*sinf(i*17.f+j*27.f+phase*14.f);
                const float c=X+rx*wave*(f*cosf(t)-wiggle*sinf(t));
                const float d=Y+h*(1-f)+ry*wave*(f*sinf(t)+wiggle*cosf(t));
                line(a,b,c,d,28,.22f*glow);
                line(a,b,c,d,13,.72f*glow);
                if(j==9) flare(c,d,10,glow);
                m_Renderer->DrawLine(a,b,c,d,4.5f*px,.83f,1,1,glow);
                a=c;b=d;
            }
        }
    }
}

void PrototypeWorld::DrawAttackTrace()
{
    if(m_Interior.model>=0 || Riding()) return;
    const float age=m_WorldSeconds-m_Attack.start;
    if(m_Weapons.reloading && age>.14f) {
        float x,y;
        if(m_Renderer->ShotOrigin(x,y)) {
            const float px=1.f/m_Renderer->ViewZoom();
            const float progress=m_Weapons.ReloadProgress();
            x+=22*px;y+=18*px;
            for(int i=0;i<32;++i) {
                const float a=i*.19634954f,b=a+.16f;
                const bool lit=i<progress*32;
                m_Renderer->DrawLine(x+cosf(a)*12*px,y+sinf(a)*12*px,x+cosf(b)*12*px,y+sinf(b)*12*px,
                    2.4f*px,.28f,1,.9f,lit?.98f:.25f);
            }
        }
        return;
    }
    if(!m_Aiming && (age<0.f || age>.38f)) return;
    const AttackTrace t=m_Aiming?TraceAttack():m_Attack;
    float x,y;
    WorldToScreen(t.x,t.y,&x,&y);
    y+=WorldContent::ProjectedHeight(.9f+PlayerRenderElevation());
    const float vx=(t.dx-t.dy)*WorldContent::kTileHalfWidthPixels;
    const float vy=(t.dx+t.dy)*WorldContent::kTileHalfHeightPixels;
    const float X=x+t.length*vx,Y=y+t.length*vy;
    const float pixel=1.f/m_Renderer->ViewZoom();
    const float inv=pixel/hypotf(vx,vy),ux=vx*inv,uy=vy*inv;
    const bool hit=t.guard>=0;
    auto line=[&](float a,float b,float c,float d,float size,float alpha) {
        m_Renderer->DrawLine(a,b,c,d,size*pixel,1.f,hit?.42f:.85f,hit?.19f:.53f,alpha);
    };
    if(m_Aiming) {
        float ax=x,ay=y;
        m_Renderer->ShotOrigin(ax,ay);
        const float distance=hypotf(X-ax,Y-ay)/pixel;
        const float count=fminf(distance,165.f);
        const float stepX=(X-ax)/fmaxf(1.f,distance),stepY=(Y-ay)/fmaxf(1.f,distance);
        for(float n=18;n<count;n+=10)
            m_Renderer->DrawLine(ax+stepX*n,ay+stepY*n,ax+stepX*(n+4),ay+stepY*(n+4),1.65f*pixel,.32f,1,1,.92f*(1.f-n/count));
        const float d=hit?distance:fminf(distance,175.f);
        const float cx=ax+stepX*d,cy=ay+stepY*d;
        for(float side:{-1.f,1.f}) {
            line(cx+side*5*pixel,cy,cx+side*11*pixel,cy,2,1);
            line(cx,cy+side*5*pixel,cx,cy+side*11*pixel,2,1);
        }
        m_Renderer->DrawCircle(cx,cy,1.6f*pixel,8,1,.9f,.66f,1);
        return;
    }
    float a=x,b=y;
    m_Renderer->ShotOrigin(a,b);
    const float glow=fmaxf(0.f,1.f-age/.115f);
    if(glow>0) {
        const float r=pixel*glow;
        for(int i=3;i>=1;--i)
            m_Renderer->DrawCircle(a,b,r*7*i,16,.26f,.86f,1,.3f/i);
        m_Renderer->DrawCircle(a,b,5*r,12,.9f,1,1,glow);
        for(int i=0;i<7;++i) {
            const float k=i*6.283185f/7.f;
            const float length=(i==0?26.f:6.f+i)*glow;
            m_Renderer->DrawLine(a,b,a+(ux*cosf(k)-uy*sinf(k))*length,
                b+(uy*cosf(k)+ux*sinf(k))*length,2*pixel,.65f,1,1,glow);
        }
        if(t.length>.24f) {
            m_Renderer->DrawLine(a,b,X,Y,4*pixel,.19f,.86f,1,.35f*glow);
            m_Renderer->DrawLine(a,b,X,Y,1.4f*pixel,.85f,1,1,glow);
        }
    }
    if(hit || t.blocked) {
        const float life=1.f-age/.38f;
        const float scale=pixel*(1.f-life*life);
        for(int i=0;i<(hit?13:6);++i) {
            const float k=i*2.4f+t.dx,dist=14.f+(i*17%32);
            const float sx=cosf(k)*dist,sy=sinf(k)*dist+10.f;
            const float ex=X+sx*scale,ey=Y+sy*scale-210.f*age*age*pixel;
            m_Renderer->DrawLine(ex,ey,ex-sx*pixel*.18f*life,ey-(sy-130.f*age)*pixel*.18f*life,
                1.8f*pixel,1,.48f+.21f*(i%3),.21f,life);
        }
        if(glow>0) m_Renderer->DrawCircle(X,Y,12*pixel*glow,14,1,.68f,.24f,.8f*glow);
    }
    if(hit) for(float i:{-1.f,1.f}) for(float j:{-1.f,1.f})
        line(X+i*4*pixel,Y+j*4*pixel,X+i*10*pixel,Y+j*10*pixel,2,1-age/.38f);
}

void PrototypeWorld::Render(float elapsedSeconds,RenderStageProfile* profile)
{
    using Clock=std::chrono::steady_clock;
    const auto started=profile?Clock::now():Clock::time_point{};
    FrameInterior();
    if(Riding()) {
        const auto pose=TransitPose(m_Cars[m_Riding]);
        m_CameraX=pose.x;m_CameraY=pose.y;
    }
    if(m_BlendStart>=0.f) {
        const float dt=(m_WorldSeconds-m_BlendStart)/.24f;
        if(dt>=0.f && dt<1.f) {
            const float t=dt*dt*(3.f-2.f*dt);
            if(m_Interior.model<0 && !Riding()) {m_CameraX=m_PlayerX;m_CameraY=m_PlayerY;}
            m_CameraX=m_FromX+(m_CameraX-m_FromX)*t;
            m_CameraY=m_FromY+(m_CameraY-m_FromY)*t;
            m_Renderer->BlendViewZoom(m_FromZoom,t);
        } else m_BlendStart=-1.f;
        Resize(int(std::lround(m_Renderer->ViewWidth())),int(std::lround(m_Renderer->ViewHeight())));
    }
    const bool indoors=m_Interior.model>=0;
    m_Renderer->SetTerrainCamera(m_CameraX,m_CameraY,WorldContent::kTileHalfHeightPixels);
    const float entryDistance=m_PlayerMotion==PlayerMotion::Run?.18f:.12f;
    const float entryBlend=(std::min)(1.f,m_PlayerEntryDistance/entryDistance);
    const float playerPhase=m_PlayerMotion==PlayerMotion::Idle?m_PlayerIdlePhase:m_PlayerGaitPhase;
    m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,playerPhase,entryBlend);
    m_Renderer->SetWorldLayout(m_Layout);
    m_Renderer->BeginFrame(elapsedSeconds);
    using Pick=Renderer::PickKind;
    const bool interactive=!m_Sleeping && !BackpackBusy() && !IsIncapacitated();
    m_Renderer->BeginPicking(interactive?this:nullptr,HomeAddress(m_Interior),m_PlayerFloor,
        interactive && BackpackWithinReach());
    const auto weather=DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds);
    auto streetLight=DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),weather);
    if(m_Lightning>0.f) {
        const float flash=m_Lightning*(m_Interior.model<0?1.f:.32f);
        streetLight.ambient.x+=flash*.6f;streetLight.ambient.y+=flash*.8f;streetLight.ambient.z+=flash;
    }
    m_Renderer->SetWorldLight(streetLight);
    const auto setupDone=profile?Clock::now():started;
    if(m_Renderer->HasPhotoAssets()) {
        if(!m_BackgroundWidth && !indoors)
            PrefetchBuildingModels(int(floorf(m_CameraX)),int(floorf(m_CameraY)),VisibleTileRadius());
        PrepareWorldBackground();
        m_Renderer->SetLandLighting(m_BackgroundPilotEnabled && m_GroundLightingEnabled);
    }
    for(int band=0;!m_Renderer->HasPhotoAssets() && band<8;++band)
    {
        const float y=-m_WindowHeight*.5f+(band+.5f)*m_WindowHeight/8.f;
        const float tint=float(band)/7.f;
        m_Renderer->DrawRect(0.f,y,float(m_WindowWidth),m_WindowHeight/8.f+2.f,
            0.025f+tint*0.025f,0.055f+tint*0.045f,0.072f+tint*0.052f);
    }
    const auto groundStart=profile?Clock::now():setupDone;
    DrawGround(profile?&profile->backgroundDrawMs:nullptr);
    const auto groundDone=profile?Clock::now():groundStart;
    const int centerX=int(floorf(m_CameraX)),centerY=int(floorf(m_CameraY));
    const int radius=VisibleTileRadius();
    constexpr int terrainDecoration=5;
    constexpr int droppedBackpack=10;
    auto& actors=m_VisibleRenderActors;
    actors.clear();
    actors.reserve(m_Residents.size()+m_Loot.size()+128);
    auto addActor=[&](ActorId id,int kind,int index) {
        if(indoors && kind==2 && m_Residents[index].interior.model>=0) {
            const auto& npc=m_Residents[index];
            if(HomeAddress(npc.interior)!=HomeAddress(m_Interior) || npc.floor!=m_PlayerFloor) return;
        }
        const Actor* actor=m_SceneGraph.FindActor(id);
        if(actor && actor->IsActive())
            actors.push_back({actor->GetWorldX(),actor->GetWorldY(),kind,index,actors.size()});
    };
    if(StarterItemsVisible()) {
        if(!m_Weapons.hasGun) addActor(m_EquipmentCacheActor,0,0);
        for(int index=0;index<int(m_Loot.size());++index)
            if(!m_Loot[index].collected) addActor(m_LootActors[index],1,index);
    }
    m_Occupied.clear();
    for(int index=0;index<int(m_Residents.size());++index) {
        const auto& n=m_Residents[index];
        if(!n.IsAutonomous()) continue;
        if(n.car<0) addActor(m_ResidentActors[index],2,index);
        if(n.interior.model>=0 && n.rest!=ResidentRest::Sleeping) m_Occupied.push_back(HomeAddress(n.interior));
    }
    std::sort(m_Occupied.begin(),m_Occupied.end());
    if(!m_WorldEnded && !Riding()) addActor(m_PlayerActor,4,0);
    constexpr int vehicle=12;
    for(int i=0;i<int(m_Cars.size());++i) {
        const auto& car=m_Cars[i];
        if(std::abs(car.X()-centerX)<=radius && std::abs(car.Y()-centerY)<=radius)
        {
            const auto pose=TransitPose(car);
            actors.push_back({pose.x,pose.y,vehicle,i,actors.size()});
        }
    }
    if(BackpackOnGround() && ((m_BackpackGround.interior.model<0) ||
        (m_Interior.model==m_BackpackGround.interior.model && m_Interior.index==m_BackpackGround.interior.index &&
         m_Interior.facility==m_BackpackGround.interior.facility && m_PlayerFloor==m_BackpackGround.floor))) {
        actors.push_back({m_BackpackGround.x,m_BackpackGround.y,droppedBackpack,0,actors.size()});
    }
    if(abs(m_WaterPoint[0]-centerX)<=radius && abs(m_WaterPoint[1]-centerY)<=radius)
        actors.push_back({float(m_WaterPoint[0]),float(m_WaterPoint[1]),6,0,actors.size()});
    constexpr int neighborhoodTap=11;
    for(int i=0;i<int(m_NeighborhoodWater.size());++i) {
        const auto& outlet=m_NeighborhoodWater[i];
        const auto t=outlet.access;
        if(outlet.placed && abs(t[0]-centerX)<=radius && abs(t[1]-centerY)<=radius)
            actors.push_back({float(t[0]),float(t[1]),neighborhoodTap,i,actors.size()});
    }
    for(int i=0;i<int(m_Guards.size());++i) addActor(m_Guards[i].actor,9,i);
    m_Renderer->ClearActorSightlines();
    const float playerHeight=PlayerRenderElevation();
    const auto& supplies=RoomSupplies();
    const unsigned taken=supplies.empty()?0:TakenSupplies();
    const auto& furnishings=RoomDecorations();
    if(!furnishings.empty() && !m_Renderer->UseCachedRoomMarks(m_WorldSeed,m_DecorKey,m_Interior.model)) {
        std::vector<Renderer::RoomMark> marks;
        marks.reserve(furnishings.size()+supplies.size());
        for(const auto& d:furnishings) {
            const int kind=SupplyMesh::kind(d.asset);
            const int textile=kind==SupplyMesh::HomeBed?1:kind==SupplyMesh::Sofa?2:kind==SupplyMesh::ShoeRack?3:0;
            marks.push_back({WorldContent::TilesToMetres(d.x-m_Interior.x),WorldContent::TilesToMetres(d.y-m_Interior.y),
                d.w,d.d,SupplyMesh::lamp(d.asset),textile,d.z});
        }
        for(const auto& s:supplies) if(s.fixture>=0)
            marks.push_back({WorldContent::TilesToMetres(s.x-m_Interior.x),WorldContent::TilesToMetres(s.y-m_Interior.y),.62f,.39f,0});
        m_Renderer->SetRoomMarks(m_WorldSeed,m_DecorKey,m_Interior.model,marks);
    }
    for(int i=0;i<int(supplies.size());++i) {
        if(taken&(1u<<i)) continue;
        const auto& item=supplies[i];
        const float dx=WorldContent::TilesToMetres(item.x-m_PlayerX);
        const float dy=WorldContent::TilesToMetres(item.y-m_PlayerY);
        if(dx*dx+dy*dy<100.f)
            m_Renderer->AddActorSightline({dx,dy,item.feet.z-playerHeight-1.35f+(item.fixture>=0?SupplyMesh::CounterHeight:0.f)});
    }
    auto elevation=[&](const RenderActor& actor) {
        if(actor.kind==2 && m_Residents[actor.index].usesBuildingSurface) return m_Residents[actor.index].elevation;
        return m_BackgroundPilotEnabled && m_Renderer->HasPhotoAssets()?AlleyHeightOffsetAt(actor.x,actor.y):0.f;
    };
    // Only expose world objects in the current space. Do not reveal stock behind closed doors.
    auto nearbyObject=[&](const MovementLocation& loc) {
        if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) return;
        const float x=WorldContent::TilesToMetres(loc.x-m_PlayerX),y=WorldContent::TilesToMetres(loc.y-m_PlayerY);
        if(x*x+y*y<=64.f) m_Renderer->AddActorSightline({x,y,loc.elevation-playerHeight-1.08f});
    };
    if(BackpackOnGround()) nearbyObject(m_BackpackGround);
    for(const auto& item:m_Dropped) nearbyObject(item.location);
    for(const auto& body:m_Remains) nearbyObject(body.bag);
    // Limit the full player rig and its sun pass at crowded sites. Reserve
    // priority for a conversation partner before ranking visible neighbours.
    const float detailRadius=WorldContent::MetresToTiles(m_Renderer->ViewZoom()>=1.6f?6.f:3.f);
    std::array<std::pair<float,int>,4> closeResidents;
    closeResidents.fill({detailRadius*detailRadius,-1});
    for(const auto& actor:actors) {
        const bool tap=actor.kind==neighborhoodTap || actor.kind==6;
        const bool loose=actor.kind==0 || actor.kind==1;
        if(tap || loose) {
            if(m_Interior.model>=0) continue;
            const float dx=WorldContent::TilesToMetres(actor.x-m_PlayerX);
            const float dy=WorldContent::TilesToMetres(actor.y-m_PlayerY);
            const float distance=tap?24.f:10.f;
            if(dx*dx+dy*dy<=distance*distance)
                m_Renderer->AddActorSightline({dx,dy,(tap?1.08f:.32f)-1.35f-playerHeight});
            continue;
        }
        if(actor.kind!=2 && actor.kind!=9) continue;
        float sx,sy; WorldToScreen(actor.x,actor.y,&sx,&sy);
        if(std::abs(sx)>m_WindowWidth*.5f+kActorMargins[0] || std::abs(sy)>m_WindowHeight*.5f+kActorMargins[2]) continue;
        if(actor.kind==2) {
            const float dx=actor.x-m_PlayerX,dy=actor.y-m_PlayerY;
            const float distance2=dx*dx+dy*dy;
            if(distance2<detailRadius*detailRadius) {
                auto farthest=std::max_element(closeResidents.begin(),closeResidents.end());
                const float rank=actor.index==m_ConversingResident?-1.f:distance2;
                if(rank<farthest->first) *farthest={rank,actor.index};
            }
        }
        m_Renderer->AddActorSightline({WorldContent::TilesToMetres(actor.x-m_PlayerX),
            WorldContent::TilesToMetres(actor.y-m_PlayerY),elevation(actor)-playerHeight});
    }
    const bool photo=m_Renderer->HasPhotoAssets();
    const bool cacheDecorations=photo && m_BackgroundPreparer!=nullptr;
    if(cacheDecorations && m_TerrainDecorations.empty())
        m_TerrainDecorations.resize(size_t(kWorldSide)*kWorldSide,TerrainDecorationState::Unknown);
    if(cacheDecorations) {
        for(const auto& actor:actors) if(actor.kind==neighborhoodTap || actor.kind==6)
            m_TerrainDecorations[(int(actor.y)+kWorldExtent)*kWorldSide+int(actor.x)+kWorldExtent]=TerrainDecorationState::Absent;
    }
    auto propOffset=[&](int x,int y,int salt) {
        return photo?(Noise(x,y,salt)-.5f)*.88f:0.f;
    };
    constexpr int adjacent[][2]={{-1,0},{1,0},{0,-1},{0,1}};
    for(int tileY=centerY-radius;tileY<=centerY+radius;++tileY)
    for(int tileX=centerX-radius;tileX<=centerX+radius;++tileX)
    {
        TerrainDecorationState* cached=nullptr;
        if(cacheDecorations && std::abs(tileX)<=kWorldExtent && std::abs(tileY)<=kWorldExtent)
            cached=&m_TerrainDecorations[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent];
        if(cached && *cached==TerrainDecorationState::Absent) continue;
        const bool present=cached && *cached==TerrainDecorationState::Present;
        const Terrain terrain=present?Terrain::Rubble:GetTerrain(tileX,tileY);
        const bool forest=terrain==Terrain::Forest,rock=terrain==Terrain::Mountain;
        const bool openLot=!present && photo && IsOpenLotGround(tileX,tileY,terrain);
        const bool field=photo && (terrain==Terrain::Field || openLot);
        if(!present && !forest && !rock && !field) {
            if(cached) *cached=TerrainDecorationState::Absent;
            continue;
        }

        const float x=float(tileX)+propOffset(tileX,tileY,857);
        const float y=float(tileY)+propOffset(tileX,tileY,859);
        float sx,sy;
        WorldToScreen(x,y,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+kActorMargins[0] ||
           sy< -m_WindowHeight*.5f-kActorMargins[1] || sy>m_WindowHeight*.5f+kActorMargins[2]) continue;
        if(present) {
            actors.push_back({x,y,terrainDecoration,0,actors.size()});
            continue;
        }

        const float prominence=Noise(tileX,tileY,310);
        int sameGround=0;
        if(photo) for(const auto& offset:adjacent) {
            const int ax=tileX+offset[0],ay=tileY+offset[1];
            const auto ground=GetTerrain(ax,ay);
            sameGround+=openLot?IsOpenLotGround(ax,ay,ground):ground==terrain;
        }
        const bool coastal=photo && WorldContent::WithinCoast(x,y,26.f,m_Layout);
        const float riverClearance=RiverBankClearance(x,y);
        const bool riverWalk=photo && riverClearance>2.55f && riverClearance<4.f &&
            MonitoringDistrictAt(x,y)>=0;
        const bool reeds=field && riverClearance>1.1f && riverClearance<5.f;
        float threshold=reeds?.86f:coastal?.99f:openLot?.89f:.95f;
        if(forest) threshold=photo?.86f-.034f*sameGround:.74f;
        else if(rock && photo) {
            const float exposed=sinf(tileX*.27f+tileY*.21f)*cosf(tileX*.13f-tileY*.24f);
            threshold=.915f-.017f*sameGround-.045f*exposed+(coastal?.045f:0.f);
        } else if(rock) threshold=.60f;
        if(prominence<=threshold || riverWalk ||
           (photo && (WorldContent::WithinCoast(x,y,field?5.5f:1.4f,m_Layout) || riverClearance<.9f))) {
            if(cached) *cached=TerrainDecorationState::Absent;
            continue;
        }

        bool blocked=false;
        const int clearance=openLot?1:2;
        for(int oy=-clearance;oy<=clearance && !blocked;++oy)
        for(int ox=-clearance;ox<=clearance;++ox)
        {
            const int ax=tileX+ox,ay=tileY+oy;
            if(abs(ax)>=kWorldExtent || abs(ay)>=kWorldExtent) continue;
            const int cell=(ay+kWorldExtent)*kWorldSide+ax+kWorldExtent;
            if(m_FacilityAccess[cell] || m_BuildingAccess[cell] || m_AlleyLinks[cell] ||
               m_RiverRoadLandings[cell] ||
               m_FacilityFootprints[cell] || m_BuildingFootprints[cell] ||
               (abs(ox)<=1 && abs(oy)<=1 && (m_SidewalkTiles[cell] ||
                 m_RoadClasses[cell] || GetTerrain(ax,ay)==Terrain::Bridge)))
            {
                blocked=true;
                break;
            }
        }
        if(photo && !blocked)
        {
            // Allow groves and outcrops, with enough clearance for each
            // silhouette to have its own contact patch.
            const float spacing=rock?1.85f:forest?.92f:.76f;
            for(int oy=-2;oy<=2 && !blocked;++oy)
            for(int ox=-2;ox<=2;++ox)
            {
                const int ax=tileX+ox,ay=tileY+oy;
                const auto ground=GetTerrain(ax,ay);
                if((openLot?!IsOpenLotGround(ax,ay,ground):ground!=terrain) || Noise(ax,ay,310)<=prominence) continue;
                const float dx=float(ax)+propOffset(ax,ay,857)-x;
                const float dy=float(ay)+propOffset(ax,ay,859)-y;
                if(dx*dx+dy*dy<spacing*spacing)
                {
                    blocked=true;
                    break;
                }
            }
        }
        if(cached) *cached=blocked?TerrainDecorationState::Absent:TerrainDecorationState::Present;
        if(!blocked) actors.push_back({x,y,terrainDecoration,0,actors.size()});
    }
    if(photo && abs(centerX-m_StartX)<=radius+10 && abs(centerY-m_StartY)<=radius+10) {
        // Stable, sparse wear around the junction. Avoid doors, lots and bridges.
        for(int ty=m_StartY-10;ty<=m_StartY+10;++ty)
        for(int tx=m_StartX-10;tx<=m_StartX+10;++tx) {
            if(abs(tx)>=kWorldExtent || abs(ty)>=kWorldExtent) continue;
            const int cell=(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent;
            if(m_FacilityFootprints[cell] || m_BuildingFootprints[cell] ||
                m_FacilityAccess[cell] || m_BuildingAccess[cell]) continue;
            const bool verge=m_SidewalkTiles[cell]!=0;
            const bool wall=verge && (m_BuildingFootprints[cell+1] || m_BuildingFootprints[cell+kWorldSide] ||
                m_FacilityFootprints[cell+1] || m_FacilityFootprints[cell+kWorldSide]);
            const float wear=Noise(tx,ty,4921);
            if(wear<(wall?.32f:verge?.68f:.88f) || (!verge && GetTerrain(tx,ty)!=Terrain::Road)) continue;
            float x,y;
            WorldToScreen(float(tx),float(ty),&x,&y);
            if(fabsf(x)>m_WindowWidth*.5f+48 || fabsf(y)>m_WindowHeight*.5f+48) continue;
            const float sign=Noise(tx,ty,4922)>.5f?1.f:-1.f;
            const float slope=Noise(tx,ty,4923)*9.f-4.5f;
            const int count=2+int(Noise(tx,ty,4924)*4);
            x-=sign*count*3.f;
            const float rootX=x,rootY=y;
            for(int i=0;i<count;++i) {
                const float nx=x+sign*(3+8*Noise(tx,ty,4930+i));
                const float ny=y+10*Noise(tx,ty,4940+i)-5+slope;
                m_Renderer->DrawLine(x,y,nx,ny,1.2f,.09f,.09f,.08f,.52f);
                if(i==1) m_Renderer->DrawLine(x,y,x+sign*9,y-slope*2-3,1,.10f,.10f,.09f,.41f);
                m_Renderer->DrawDiamond(nx+2,ny-2,3.f+i,1.5f+i*.4f,.53f,.50f,.43f,.49f);
                x=nx;y=ny;
            }
            if(verge || wear>.97f) {
                const float size=(verge?21.f:10.f)+Noise(tx,ty,4925)*9.f;
                m_Renderer->DrawGroundShadow(rootX,rootY,size,.27f*size,.76f);
                if(wall || wear>.92f)
                    m_Renderer->DrawSprite(23,0,rootX+sign*6,rootY-1,size*.81f,size*.54f,.77f,1.f,sign>0);
                m_Renderer->DrawSprite(23,wear>.83f?2:1,rootX,rootY-3,size,size*.81f,.89f,1.f,sign<0);
            }
        }
    }
    // Keep the active floor and its occupants together above the outdoor scene.
    auto insideActor=[&](const RenderActor& actor) {
        return actor.kind==0 || actor.kind==1 || actor.kind==4 || (actor.kind==2 && m_Residents[actor.index].interior.model>=0) ||
            (actor.kind==droppedBackpack && m_BackpackGround.interior.model>=0);
    };
    // Preserve equal-depth submission order without allocating a sort buffer.
    std::sort(actors.begin(),actors.end(),[&](const RenderActor& a,const RenderActor& b) {
        if(indoors && insideActor(a)!=insideActor(b)) return insideActor(b);
        const float depthA=a.x+a.y,depthB=b.x+b.y;
        return depthA==depthB?a.order<b.order:depthA>depthB;
    });
    size_t nextActor=0;
    const float npcHeight=WorldContent::kNpcScreenHeight;
    auto paintAt=[&](float x,float y,auto draw,bool groundActor=false,bool player=false) {
        float sx,sy;
        if(groundActor) ActorWorldToScreen(x,y,&sx,&sy,player);
        else WorldToScreen(x,y,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*0.5f+kActorMargins[0] ||
           sy< -m_WindowHeight*0.5f-kActorMargins[1] || sy>m_WindowHeight*0.5f+kActorMargins[2]) return;
        m_Renderer->SetObjectScale(sx,sy,1.f);
        m_Renderer->SetDetailedGroundShadows(m_BackgroundPilotEnabled);
        draw(sx,sy);
        m_Renderer->SetDetailedGroundShadows(false);
        m_Renderer->ResetObjectScale();
    };
    // Only the closest outdoor threshold gets a guide, including rear doors in older saves.
    float nearestDoorDistance=8.f*8.f,doorScreenX=0.f,doorScreenY=0.f;
    bool showDoor=false;
    auto considerDoor=[&](int x,int y,int model,int facingX,int facingY) {
        if(m_Interior.model>=0 || std::abs(x-m_PlayerX)>24.f || std::abs(y-m_PlayerY)>24.f) return;
        const auto& entry=ModularBuildings::MainEntry(model);
        auto point=entry.position;
        point.y-=.35f;
        point=ModularBuildings::Rotate(point,facingX,facingY);
        const float wx=x+WorldContent::MetresToTiles(point.x),wy=y+WorldContent::MetresToTiles(point.y);
        const float dx=wx-m_PlayerX,dy=wy-m_PlayerY,distance=dx*dx+dy*dy;
        if(distance>=nearestDoorDistance) return;
        nearestDoorDistance=distance;
        WorldToScreen(wx,wy,&doorScreenX,&doorScreenY);
        doorScreenY+=WorldContent::ProjectedHeight(point.z+entry.height);
        showDoor=true;
    };
    // The camera looks from the negative x+y direction. Process each world
    // diagonal back to front so buildings and actors share the same layers.
    auto drawOutdoorDiagonal=[&](int diagonal) {
        const int firstX=centerX-radius+(std::max)(diagonal,0);
        const int lastX=centerX+radius+(std::min)(diagonal,0);
        for(int tileX=firstX;tileX<=lastX;++tileX)
        {
            const int tileY=centerY+diagonal-(tileX-centerX);
            if(indoors && tileX==m_Interior.x && tileY==m_Interior.y) continue;
            float sx,sy;
            WorldToScreen(float(tileX),float(tileY),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+kActorMargins[0] ||
               sy< -m_WindowHeight*0.5f-kActorMargins[1] || sy>m_WindowHeight*0.5f+kActorMargins[2]) continue;
            if(abs(tileX)<kWorldExtent && abs(tileY)<kWorldExtent) {
                const int scene=m_Streetscape[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent];
                if(scene) paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    const int asset=SupplyMesh::StreetLamp+scene-1;
                    if(asset<SupplyMesh::BayX) m_Renderer->DrawGroundShadow(x,y,32.f,12.f,.52f);
                    if(asset==SupplyMesh::StreetLamp && streetLight.lamps>.01f) {
                        const float uv[]={0,1,1,1,1,0,0,0};
                        const float pool[]={x-86,y-47,x+86,y-47,x+86,y+47,x-86,y+47};
                        m_Renderer->DrawTexturedQuad(pool,uv,16,2.20f,2.53f,2.48f,.52f*streetLight.lamps);
                    }
                    m_Renderer->DrawStreetFixture(asset,x,y,
                        {WorldContent::TilesToMetres(m_PlayerX-tileX),
                         WorldContent::TilesToMetres(m_PlayerY-tileY),playerHeight+1.35f});
                });
            }
            const int facility=FacilityAt(tileX,tileY);
            if(facility>=0 && IsActorActive(m_FacilityActors[facility]))
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawFacility(facility,x,y);
                    considerDoor(tileX,tileY,ModularBuildings::ForFacility(m_Facilities[facility].type),0,-1);
                });
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               m_FacilityFootprints[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent]) continue;
            const int building=BuildingAt(tileX,tileY);
            if(building>=0)
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawBuilding(tileX,tileY,x,y);
                    const auto& parcel=m_Buildings[building];
                    considerDoor(tileX,tileY,parcel.model,parcel.facingX,parcel.facingY);
                    if(m_Buildings[building].crateCount>0) {
                        const auto access=GetWorkSite(int(m_Facilities.size())+building).access;
                        float crateX,crateY;
                        WorldToScreen(float(access[0]),float(access[1]),&crateX,&crateY);
                        m_Renderer->DrawSupply(ItemArt::Crate,crateX+WorldContent::kPixelsPerMetre*.75f,crateY);
                    }
                });
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               (m_BuildingFootprints[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_BuildingAccess[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_FacilityAccess[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent] ||
                m_AlleyLinks[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent] ||
                m_SidewalkTiles[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent])) continue;
            const Terrain terrain=GetTerrain(tileX,tileY);
            const bool blockInterior=abs(tileX)<kWorldExtent && abs(tileY)<kWorldExtent &&
                m_BlockGround[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent];
            if(blockInterior) continue;
            if(terrain==Terrain::Ruin && !IsOpenLotGround(tileX,tileY,terrain))
            {
                const float prominence=Noise(tileX,tileY,390);
                if(prominence>0.35f)
                    paintAt(float(tileX),float(tileY),[&](float x,float y) {
                        DrawUrbanDebris(tileX,tileY,x,y,prominence>0.86f);
                    });
            }
            else if(terrain==Terrain::Rubble && !IsOpenLotGround(tileX,tileY,terrain))
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawStreetProp(tileX,tileY,x,y,elapsedSeconds);
                });
        }
    };
    // Finish the street before drawing the cutaway. Keep its color, but discard
    // foreground depth so a neighbouring roof cannot obscure the active room.
    for(int diagonal=radius*2;diagonal>=-radius*2-int(indoors);--diagonal)
    {
        const bool roomPass=diagonal < -radius*2;
        if(roomPass) {
            // Complete the rainy street before the sheltered floor is drawn.
            // Exterior scenery remains visible around the cutaway.
            m_Renderer->DrawRain(weather,m_WorldSeconds);
            m_Renderer->BeginInteriorLayer();
            float sx,sy;
            WorldToScreen(float(m_Interior.x),float(m_Interior.y),&sx,&sy);
            const int address=HomeAddress(m_Interior);
            SetSiteLife(address);
            const unsigned entrancePick=m_PlayerFloor==0?m_Renderer->RegisterPick(Renderer::PickKind::Door,
                address,FindInteriorEntrance(false,address).model>=0):0;
            m_Renderer->DrawBuildingModel(m_Interior.model,sx,sy,m_Interior.facingX,m_Interior.facingY,
                {WorldContent::TilesToMetres(m_PlayerX-m_Interior.x),WorldContent::TilesToMetres(m_PlayerY-m_Interior.y),
                 1.55f+PlayerRenderElevation()},BuildingVisibility(m_Interior.model,m_Interior.index,m_Interior.facility),entrancePick);
            while(nextActor<actors.size() && !insideActor(actors[nextActor])) ++nextActor;
        } else drawOutdoorDiagonal(diagonal);
        const float farEdge=float(centerX+centerY+diagonal);
        while(nextActor<actors.size() && (roomPass ||
              ((!indoors || !insideActor(actors[nextActor])) && actors[nextActor].x+actors[nextActor].y>farEdge-1.f)))
        {
            const RenderActor& entry=actors[nextActor++];
            if(!roomPass && entry.x+entry.y>farEdge) continue;
            paintAt(entry.x,entry.y,[&](float sx,float sy) {
                if(entry.kind==vehicle) {
                    const auto& car=m_Cars[entry.index];
                    const unsigned pick=car.passenger==EmptyCar?m_Renderer->RegisterPick(Pick::Transit,entry.index,CanBoard(entry.index)):0;
                    const auto pose=TransitPose(car);
                    const int signal=fmodf(m_WorldSeconds,.66f)<.36f?TransitSignal(car):0;
                    m_Renderer->DrawTransit(sx,sy,pose.dx,pose.dy,car.passenger!=EmptyCar,signal,car.wheelAngle,pose.steering,pick);
                } else if(entry.kind==9) {
                    const auto& guard=m_Guards[entry.index];
                    const bool charging=guard.state==GuardState::Windup;
                    const bool alert=charging || guard.state==GuardState::Pursuit || guard.state==GuardState::Warning;
                    const float collapse=guard.disabled?1.f-guard.collapseRemaining/1.25f:0.f;
                    float turn=0.f;
                    if(!guard.disabled && guard.target!=NoTarget &&
                       (guard.target==PlayerTarget || (guard.target>=0 && guard.target<int(m_Residents.size())))) {
                        const bool fixed=guard.locked && guard.patrol && (charging || guard.flash>0);
                        const float tx=fixed?guard.markX:guard.target==PlayerTarget?m_PlayerX:m_Residents[guard.target].worldX;
                        const float ty=fixed?guard.markY:guard.target==PlayerTarget?m_PlayerY:m_Residents[guard.target].worldY;
                        const float base=guard.facingRight?.06f:-1.63f;
                        const float delta=std::atan2(tx-entry.x,entry.y-ty)-base;
                        const float aim=guard.state==GuardState::Warning?GuardMesh::ease((kGuardWarningSeconds-guard.timer)*2.f):
                            guard.state==GuardState::Recovering?GuardMesh::ease(guard.timer*2.f):1.f;
                        turn=std::remainder(delta,6.283185f)*aim;
                    }
                    if(guard.Surveyor() && guard.state==GuardState::Idle && !guard.disabled)
                        turn=.61f*std::sin(m_WorldSeconds*1.85f+guard.home[0]);
                    const auto pose=GuardMesh::animate({
                        float(m_WorldSeconds)+entry.index*1.71f,guard.treadPhase,
                        charging?1.f-guard.timer/DistrictGuard::ChargeSeconds:0.f,
                        guard.state==GuardState::Recovering?GuardMesh::unit((guard.timer-1.55f)/.45f):0.f,
                        guard.impactRemaining/.22f,collapse,guard.facingRight,alert,guard.salvaged,turn,guard.patrol,guard.Surveyor(),
                        guard.state==GuardState::Warning?GuardMesh::unit(1-guard.timer/kGuardWarningSeconds):0.f,
                        guard.flash/DistrictGuard::FlashSeconds
                    });
                    unsigned pick=0;
                    if(guard.disabled && guard.collapseRemaining<=0.f && !guard.salvaged)
                        pick=m_Renderer->RegisterPick(Pick::Wreck,entry.index,CanSalvage(entry.index));
                    m_Renderer->DrawGroundShadow(sx,sy,npcHeight*.89f,npcHeight*.44f,.81f);
                    const float z=elevation(entry);
                    m_Renderer->DrawGuard(sx,sy-WorldContent::ProjectedHeight(z),z,guard.patrol,pose,pick,guard.Surveyor());
                    DrawGuardAttack(guard,sx,sy);
                    if(guard.impactRemaining>0.f || guard.collapseRemaining>0.f) {
                        const float t=guard.disabled?collapse:1.f-guard.impactRemaining/.22f;
                        const float fade=1.f-t;
                        const float center=sy+WorldContent::ProjectedHeight(.88f-.57f*collapse);
                        const float px=1.f/m_Renderer->ViewZoom();
                        const float radius=guard.disabled?25.f:12.f;
                        for(int k=0;k<(guard.disabled?16:7);++k) {
                            const float a=k*2.4f+entry.index;
                            const float speed=radius*(.6f+.17f*(k%4));
                            const float dx=cosf(a)*speed,dy=sinf(a)*speed*.55f+radius*.68f;
                            const float flight=sqrtf(t);
                            const float u=fmaxf(0,flight-.14f);
                            m_Renderer->DrawLine(sx+dx*u,center+dy*u-radius*u*u,
                                sx+dx*flight,center+dy*flight-radius*t,2.f*px,1,.52f+.14f*(k%4),.18f,fade);
                        }
                        if(guard.disabled) {
                            m_Renderer->DrawCircle(sx,center,14.f*t+3,14,1,.51f,.14f,.85f*fade*fade);
                            for(int k=0;k<4;++k)
                                m_Renderer->DrawCircle(sx+(k-1.5f)*6*t,center+(13+k*6)*t,
                                    (5+k)*t,10,.21f,.25f,.28f,fade*.77f);
                        }
                    }
                    if(pick) m_Renderer->TagLoot(pick,ItemArt::Count,std::hypot(entry.x-m_PlayerX,entry.y-m_PlayerY),
                        sx,sy+WorldContent::ProjectedHeight(.65f));
                } else if(entry.kind==neighborhoodTap) {
                    const auto& outlet=m_NeighborhoodWater[entry.index];
                    auto visualStock=outlet.stock; // Rendering must never renew a shared stock.
                    const bool stocked=AvailableHarvest(visualStock,WaterOutletRule(outlet))>0;
                    m_Renderer->DrawSupply(SupplyMesh::Outlet+int(stocked),sx,sy,0,
                        m_Renderer->RegisterPick(Pick::Outlet,entry.index,ReachableOutlet(entry.index)>=0));
                } else if(entry.kind==6) {
                    const int state=int(m_PumpState)+(m_PumpFlowUntil>m_WorldSeconds?4:0);
                    m_Renderer->DrawSupply(SupplyMesh::Tap+state,sx,sy,0,
                        m_Renderer->RegisterPick(Pick::Water,0,CanClickWater()));
                } else if(entry.kind==terrainDecoration)
                    DrawTerrainDecoration(entry.x,entry.y,sx,sy);
                else if(entry.kind==2) {
                    const auto& npc=m_Residents[entry.index];
                    const unsigned pick=m_Renderer->RegisterPick(Pick::Resident,entry.index,CanClickResident(entry.index));
                    const float z=elevation(entry);
                    if(npc.usesBuildingSurface) sy+=WorldContent::ProjectedHeight(z);
                    const int motion=npc.running?PlayerMotion::Run:npc.walking?PlayerMotion::Walk:PlayerMotion::Idle;
                    const float idle=std::fmod(m_WorldSeconds*.43f+(entry.index%137)*.381966f,1.f);
                    const float phase=npc.walking?npc.gaitPhase:idle;
                    const float blend=npc.walking?(std::min)(1.f,npc.stepDistance/.12f):1.f;
                    bool skinned=false;
                    const bool fullRig=std::any_of(closeResidents.begin(),closeResidents.end(),
                        [&](const auto& who){return who.second==entry.index;});
                    const bool seated=npc.rest==ResidentRest::Sitting;
                    if((seated || npc.rest==ResidentRest::Sleeping) && npc.home>=0 && HomeAddress(npc.interior)==npc.home) {
                        const auto& paths=RoutesForHome(npc.home);
                        const auto& route=seated?paths.sofa:paths.bed;
                        const int variant=(entry.index/3+int(npc.isLegacy))&1;
                        if(!route.steps.empty()) skinned=DrawRestingPerson(route.furniture,4+2*(npc.role%3)+variant,0,pick);
                    }
                    if(!skinned && (fullRig || npcHeight*m_Renderer->ViewZoom()>=19.f)) {
                        BackpackMotion::Visual noPack;
                        noPack.worn=false;
                        const int variant=(entry.index/3+int(npc.isLegacy))&1;
                        const bool working=npc.jobProgress>0.f && !npc.walking &&
                            m_ConversingResident!=entry.index && npc.machineRecovery<=0.f && npc.threatWait<=0.f;
                        const int gesture=npc.jobTask==MakeShaft || npc.jobTask==MakeDrill?3:4;
                        const float action=(m_WorldSeconds-npc.activityStart)/1.65f;
                        const bool active=action>=0.f && action<1.f && npc.activity;
                        const int manner=active?npc.activity:
                            npc.woundAge>0.f?11:working?gesture:
                            npc.mournUntil>m_WorldSeconds?12:m_ConversingResident==entry.index?13:0;
                        m_Renderer->SetGesture(manner,active?action:manner>=11?std::fmod(m_WorldSeconds*.37f+entry.index*.17f,1.f):
                            std::fmod(2.f*npc.jobProgress/kBenchDuration,1.f));
                        m_Renderer->SetClothing(4+2*(npc.role%3)+variant,0,false,pick,!fullRig);
                        const auto& shot=npc.shot;
                        const float elapsed=m_WorldSeconds-shot.start;
                        const bool shooting=shot.guard>=0 && elapsed>=0.f && elapsed<.32f;
                        int facing=npc.facing;
                        if((shooting || npc.weapons.reloading) && npc.interior.model<0 && npc.machineRecovery<=0.f) {
                            m_Renderer->SetHandTool(ItemArt::Pistol);
                            m_Renderer->SetGesture(shooting?2:18,shooting?elapsed/.32f:npc.weapons.ReloadProgress());
                            if(shooting) facing=PlayerMotion::Direction(shot.dx-shot.dy,shot.dx+shot.dy);
                        }
                        skinned=m_Renderer->DrawPlayerModel(sx,sy,z,motion,facing,phase,npc.interior.model<0,
                            PlayerMotion::Idle,idle,blend,noPack);
                        m_Renderer->SetClothing(0,0,false);
                        m_Renderer->SetGesture(0,0.f);
                    }
                    if(!skinned && m_Renderer->HasPlayerAnimation()) {
                        m_Renderer->SetPlayerAnimation(motion,npc.facing,phase,blend);
                        m_Renderer->DrawPlayerShadow(sx,sy,npcHeight,npc.interior.model<0);
                        m_Renderer->SetBatchPick(pick);
                        m_Renderer->DrawPlayerSprite(sx,sy,npcHeight,z,
                            npc.role==1?.92f:.72f,npc.isLegacy?.68f:.90f,npc.role==2?.94f:.70f);
                        m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,playerPhase,entryBlend);
                    } else if(!skinned) {
                        m_Renderer->SetBatchPick(pick);
                        m_Renderer->BeginActorDepth(sy,z,npcHeight);
                        DrawCharacter(sx,sy,npc.isLegacy,npc.walking,false,npc.gaitPhase);
                        m_Renderer->EndActorDepth();
                    }
                    m_Renderer->SetBatchPick(0);
                    if(entry.index==m_LastPumpVisitor && m_PumpFlowUntil>m_WorldSeconds) {
                        const float y=sy+npcHeight+6;
                        m_Renderer->DrawDiamond(sx,y,8,11,.05f,.15f,.18f);
                        m_Renderer->DrawDiamond(sx,y,5,8,.54f,.91f,1.f);
                        m_Renderer->DrawCircle(sx,y-1,2.4f,8,.54f,.91f,1.f);
                    }
                }
                else if(entry.kind==4)
                    DrawCharacter(sx,sy,false,m_PlayerMoving,true);
                else if(entry.kind==droppedBackpack) {
                    const float ground=BackpackRenderElevation();
                    m_Renderer->DrawGroundBackpack(sx,sy+WorldContent::ProjectedHeight(ground),ground,
                        m_BackpackFacing,m_BackpackGround.interior.model<0,m_BackpackAction);
                }
                else DrawLevelObject(entry.kind,entry.index,elapsedSeconds);
            },entry.kind==4 || entry.kind==9 || (entry.kind==2 && !m_Residents[entry.index].usesBuildingSurface),entry.kind==4);
        }
    }
    m_Renderer->ClearActorSightlines();
    for(int i=0;i<int(furnishings.size());++i) {
        const auto& decor=furnishings[i];
        float x,y;
        WorldToScreen(decor.x,decor.y,&x,&y);
        if(std::abs(x)>m_WindowWidth*.5f+24.f ||
           std::abs(y+WorldContent::ProjectedHeight(decor.z))>m_WindowHeight*.5f+36.f) continue;
        const int kind=SupplyMesh::kind(decor.asset);
        const bool work=kind==SupplyMesh::ToolDesk || kind==SupplyMesh::ToolRack;
        const bool usable=work || SupplyMesh::isContainer(decor.asset) || kind==SupplyMesh::SideTable || kind==SupplyMesh::Cistern || kind==SupplyMesh::Kitchen || kind==SupplyMesh::WashBasin ||
            kind==SupplyMesh::ShoeRack || kind==SupplyMesh::Seats || SupplyMesh::isRest(kind) || kind==SupplyMesh::Wardrobe ||
            kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers || kind==SupplyMesh::Cartons ||
            kind==SupplyMesh::Books || kind==SupplyMesh::ReadingTable || kind==SupplyMesh::Terminal;
        const unsigned pick=usable?m_Renderer->RegisterPick(Pick::Furniture,i,
            CanReachFurniture(i,work?1.8f:1.5f)):0;
        const bool cold=decor.asset==SupplyMesh::Fridge && FridgePowered();
        m_Renderer->DrawSupply(cold?SupplyMesh::FridgeOn:decor.asset,x,y,decor.z,pick);
        if(i==m_ProductionDesk) {
            const int city=WorkshopCityAt(HomeAddress(m_Interior));
            if(city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered) {
                const float y0=y+WorldContent::ProjectedHeight(decor.z+1.08f);
                const float r=WorldContent::kPixelsPerMetre*.18f;
                for(int blade=0;blade<3;++blade) {
                    const float a=blade*2.0944f+m_WorldSeconds*4.f;
                    m_Renderer->DrawLine(x,y0,x+r*cosf(a),y0+r*sinf(a)*.64f,r*.24f,.64f,.71f,.66f);
                }
            }
            for(int item:{ItemArt::Shaft,ItemArt::Drill,ItemArt::MachinePart}) {
                if(!HasBenchOutput(item)) continue;
                const float offset=item==ItemArt::MachinePart?.51f:item==ItemArt::Drill?-.12f:.12f;
                float px,py;
                WorldToScreen(decor.x+WorldContent::MetresToTiles(offset),decor.y-WorldContent::MetresToTiles(.09f),&px,&py);
                const auto id=m_Renderer->RegisterPick(Pick::BenchOutput,item,CanCollectBenchOutput(item));
                m_Renderer->DrawSupply(item,px,py,decor.z+.90f,id);
                if(item!=ItemArt::Shaft) m_Renderer->TagLoot(id,item,std::hypot(decor.x-m_PlayerX,decor.y-m_PlayerY),
                    px,py+WorldContent::ProjectedHeight(decor.z+1.16f));
            }
        }
        if(decor.scatter>=0) {
            WorldToScreen(decor.scatterX,decor.scatterY,&x,&y);
            m_Renderer->DrawSupply(decor.scatter,x,y,decor.z);
        }
    }
    for(int index=0;index<int(m_Remains.size());++index) {
        const auto& body=m_Remains[index];
        auto drawAt=[&](const MovementLocation& loc,int asset,float shift) {
            if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) return;
            float x,y;
            WorldToScreen(loc.x,loc.y,&x,&y);
            if(std::abs(x)>m_WindowWidth*.5f+50.f ||
               std::abs(y+WorldContent::ProjectedHeight(loc.elevation))>m_WindowHeight*.5f+65.f) return;
            if(asset==SupplyMesh::Shroud && body.resident>=0) {
                const auto& n=m_Residents[body.resident];
                const float elapsed=m_WorldSeconds-n.diedAt;
                if(n.diedAt>=0.f && elapsed>=0.f && elapsed<3.f) {
                    BackpackMotion::Visual empty;
                    empty.worn=false;
                    const int variant=(body.resident/3+int(n.isLegacy))&1;
                    m_Renderer->SetClothing(4+2*(n.role%3)+variant,0,false);
                    m_Renderer->SetGesture(10,(std::min)(1.f,elapsed/1.08f));
                    const bool drawn=m_Renderer->DrawPlayerModel(x,y+WorldContent::ProjectedHeight(loc.elevation),
                        loc.elevation,PlayerMotion::Idle,n.facing,0.f,loc.interior.model<0,
                        PlayerMotion::Idle,0.f,1.f,empty);
                    m_Renderer->SetGesture(0,0.f);
                    m_Renderer->SetClothing(0,0,false);
                    if(drawn) return;
                }
            }
            const bool bag=asset==SupplyMesh::PropertyBag;
            const auto id=m_Renderer->RegisterPick(bag?Pick::EstateBag:Pick::Memorial,index,
                bag?FindNearbyRemains(index).bag:CanVisitMemorial(index));
            m_Renderer->DrawSupply(asset,x+shift,y,loc.elevation,id);
        };
        int marker=SupplyMesh::Shroud;
        if(body.resident>=0 && m_Residents[body.resident].interred) {
            const auto terrain=GetTerrain(int(std::lround(body.body.x)),int(std::lround(body.body.y)));
            marker=body.body.interior.model>=0 || terrain==Terrain::Road || terrain==Terrain::Bridge?
                SupplyMesh::Plaque:SupplyMesh::Memorial;
        }
        drawAt(body.body,marker,0.f);
        if(std::any_of(body.items.begin(),body.items.end(),[](int count){return count>0;}))
            drawAt(body.bag,SupplyMesh::PropertyBag,body.body.x==body.bag.x && body.body.y==body.bag.y?
                WorldContent::kPixelsPerMetre*.52f:0.f);
    }
    for(const auto& drop:m_Dropped) {
        const auto& loc=drop.location;
        if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) continue;
        float x,y;
        WorldToScreen(loc.x,loc.y,&x,&y);
        if(std::abs(x)>m_WindowWidth*.5f+24.f ||
           std::abs(y+WorldContent::ProjectedHeight(loc.elevation))>m_WindowHeight*.5f+36.f) continue;
        const auto id=m_Renderer->RegisterPick(Pick::Dropped,drop.id,CanCollectDrop(drop));
        m_Renderer->DrawGroundShadow(x,y+WorldContent::ProjectedHeight(loc.elevation),
            .43f*WorldContent::kPixelsPerMetre,.16f*WorldContent::kPixelsPerMetre,.64f);
        m_Renderer->DrawSupply(drop.item,x,y,loc.elevation,id);
        m_Renderer->TagLoot(id,drop.item,std::hypot(loc.x-m_PlayerX,loc.y-m_PlayerY),x,y+WorldContent::ProjectedHeight(loc.elevation+.2f));
    }
    if(!supplies.empty()) {
        for(int i=0;i<int(supplies.size());++i) {
            const auto& item=supplies[i];
            float x,y;
            WorldToScreen(item.x,item.y,&x,&y);
            if(item.fixture>=0) m_Renderer->DrawSupply(item.fixture,x,y,item.feet.z);
            if(taken&(1u<<i)) continue;
            const float base=item.feet.z+(item.fixture>=0?SupplyMesh::CounterHeight:0.f);
            const auto id=m_Renderer->RegisterPick(Pick::Supply,i,CanClickSupply(i));
            if(item.fixture<0) m_Renderer->DrawGroundShadow(x,y+WorldContent::ProjectedHeight(base),
                .38f*WorldContent::kPixelsPerMetre,.14f*WorldContent::kPixelsPerMetre,.56f);
            m_Renderer->DrawSupply(item.item,x,y,base,id);
            m_Renderer->TagLoot(id,item.item,std::hypot(item.x-m_PlayerX,item.y-m_PlayerY),x,y+WorldContent::ProjectedHeight(base+.2f));

        }
    }
    m_Renderer->EndRoom();
    if(!indoors) m_Renderer->DrawRain(weather,m_WorldSeconds);
    m_Renderer->ResetWorldLight();
    InteractionFocus focus;
    const bool doorPriority=AtInteriorDoor();
    if(doorPriority) m_Renderer->PreferDoorPrompt();
    const int closeItem=doorPriority?-1:m_Renderer->NearLootItem();
    m_RenderedPrompt=Riding()?GetInteractionPrompt(&focus):closeItem==ItemArt::Count?L"E  고철 · 기계부품 회수":
        closeItem>=0?std::wstring(L"E  ")+ItemArt::Name(closeItem)+(closeItem==ItemArt::Cache?L" 열기":L" 줍기"):GetInteractionPrompt(&focus);
    if(focus.width>0) {
        float x,y;
        ActorWorldToScreen(focus.x,focus.y,&x,&y,false);
        for(int side:{-1,1}) for(int edge:{-1,1}) {
            const float tip=x+side*focus.width;
            m_Renderer->DrawLine(tip,y,tip-side*5,y+edge*3,3,.05f,.14f,.14f);
            m_Renderer->DrawLine(tip,y,tip-side*5,y+edge*3,1.5f,.53f,1.f,.84f);
        }
    }
    // Small, non-pickable drops make public water legible even through a faded facade.
    if(!indoors) for(const auto& actor:actors) {
        if(actor.kind!=6 && actor.kind!=neighborhoodTap) continue;
        const float dx=actor.x-m_PlayerX,dy=actor.y-m_PlayerY;
        const float radius=WorldContent::MetresToTiles(24.f);
        if(dx*dx+dy*dy>radius*radius) continue;
        bool available=m_WaterServings>0;
        if(actor.kind==neighborhoodTap) {
            const auto& outlet=m_NeighborhoodWater[actor.index];
            auto stock=outlet.stock;
            available=AvailableHarvest(stock,WaterOutletRule(outlet))>0;
        }
        float x,y;WorldToScreen(actor.x,actor.y,&x,&y);
        const float px=1.f/m_Renderer->ViewZoom();
        y+=WorldContent::ProjectedHeight(1.52f)+10.f*px;
        for(int pass=0;pass<2;++pass) {
            const float r=pass?(available?.35f:.58f):.06f,g=pass?(available?.91f:.61f):.14f,b=pass?(available?1.f:.62f):.17f;
            const float size=px*(pass?1.f:1.4f);
            m_Renderer->DrawLine(x,y+5*size,x,y-2*size,2.8f*size,r,g,b);
            m_Renderer->DrawLine(x,y+2*size,x,y-3*size,5.4f*size,r,g,b);
            m_Renderer->DrawLine(x,y,x,y-2*size,7.f*size,r,g,b);
        }
    }
    // Screen-sized guides stay legible when a large factory fits in one view.
    const float pixel=1.f/m_Renderer->ViewZoom();
    if(indoors && !m_WorldEnded && m_Renderer->ViewZoom()<1.9f) {
        float x,y;
        ActorWorldToScreen(m_PlayerX,m_PlayerY,&x,&y,true);
        y+=WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres)+9.f*pixel;
        for(float side:{-1.f,1.f}) {
            m_Renderer->DrawLine(x+side*6*pixel,y+5*pixel,x,y,6*pixel,.04f,.09f,.11f);
            m_Renderer->DrawLine(x+side*6*pixel,y+5*pixel,x,y,3*pixel,1.f,.94f,.74f);
        }
    }
    if(indoors && m_PlayerFloor==0) {
        const auto local=ModularBuildings::MainEntry(m_Interior.model).position;
        const auto door=ModularBuildings::Rotate(local,m_Interior.facingX,m_Interior.facingY);
        WorldToScreen(m_Interior.x+WorldContent::MetresToTiles(door.x),
            m_Interior.y+WorldContent::MetresToTiles(door.y),&doorScreenX,&doorScreenY);
        doorScreenY+=WorldContent::ProjectedHeight(door.z+ModularBuildings::MainEntry(m_Interior.model).height);
        showDoor=true;
    }
    if(showDoor) {
        const float unit=indoors?1.85f*pixel:1.f;
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5*unit,doorScreenY+7*unit,doorScreenX,doorScreenY+2*unit,4*unit,.06f,.12f,.14f);
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5*unit,doorScreenY+7*unit,doorScreenX,doorScreenY+2*unit,2*unit,.56f,.92f,.85f);
    }
    if(m_FlashlightOn && !m_Sleeping && !BackpackBusy()) {
        // Probe at wrist height so shelves below the beam do not occlude it.
        // The indoor obstacle grid includes the current pose of the door.
        const auto hand=m_Renderer->BeamHand();
        const float fx=sinf(m_PlayerYaw),fy=-cosf(m_PlayerYaw);
        const auto* layout=indoors?BuildingInterior::Get(m_Interior.model):nullptr;
        const float door=layout?DoorPose(m_Interior.facility,m_Interior.index):0.f;
        auto* limits=m_Renderer->BeamLimits();
        for(int i=0;i<=16;++i) {
            const float slope=(i-8)/16.f;
            for(int k=1;k<=50;++k) {
                const float distance=k*.15f;
                const float x=m_PlayerX+WorldContent::MetresToTiles(hand.x+(fx-slope*fy)*distance);
                const float y=m_PlayerY+WorldContent::MetresToTiles(hand.y+(fy+slope*fx)*distance);
                if(layout?layout->BlocksConversation(InteriorLocalPosition(m_Interior,x,y,
                    m_PlayerElevation+hand.z-1.5f),door):!CanWalk(x,y)) {
                    limits[i]=distance;break;
                }
            }
        }
    }
    for(const auto& n:m_Residents) {
        const auto& t=n.shot;
        const float age=m_WorldSeconds-t.start;
        if(age<0.f || age>.16f || t.guard<0) continue;
        float x,y,X,Y;
        WorldToScreen(t.x,t.y,&x,&y);
        WorldToScreen(t.x+t.length*t.dx,t.y+t.length*t.dy,&X,&Y);
        const float h=WorldContent::ProjectedHeight(.9f);
        m_Renderer->DrawLine(x,y+h,X,Y+h,2.f/m_Renderer->ViewZoom(),1.f,.76f,.32f,1.f-age/.16f);
    }
    DrawAttackTrace();
    const auto actorsDone=profile?Clock::now():groundDone;
    m_Renderer->EndFrame();
    if(!indoors) PrefetchBuildingModels(centerX,centerY,radius);
    if(profile) {
        const auto done=Clock::now();
        using Milliseconds=std::chrono::duration<double,std::milli>;
        profile->setupMs=Milliseconds(setupDone-started).count();
        profile->backgroundPreparationMs=Milliseconds(groundStart-setupDone).count();
        profile->groundMs=Milliseconds(groundDone-groundStart).count()-profile->backgroundDrawMs;
        profile->actorsMs=Milliseconds(actorsDone-groundDone).count();
        profile->frameEndMs=Milliseconds(done-actorsDone).count();
    }
}
