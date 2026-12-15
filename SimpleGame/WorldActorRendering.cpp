#include "stdafx.h"
#include "WorldRenderingInternal.h"

namespace
{
void DrawPhotoProp(Renderer* renderer,float sx,float sy,int quadrant,
    float width,float height,float alpha=1.f,int layer=5,
    bool mirror=false,float tint=0.88f)
{
    renderer->DrawGroundShadow(sx+4.f*WorldContent::kGameplayZoom,sy-5.f*WorldContent::kGameplayZoom,
        width*0.72f,13.f*WorldContent::kGameplayZoom,0.48f*alpha);
    renderer->DrawSprite(layer,quadrant,sx,sy-6.f*WorldContent::kGameplayZoom,width,height,
        tint,alpha,mirror);
}
}

void PrototypeWorld::DrawTerrainDecoration(float worldX,float worldY,float sx,float sy)
{
    const int x=int(floorf(worldX+.5f)),y=int(floorf(worldY+.5f));
    const Terrain terrain=GetTerrain(x,y);
    const float n=Noise(x,y,310);
    if(m_Renderer->HasPhotoAssets())
    {
        const float size=Noise(x,y,861);
        const float variety=Noise(x,y,812);
        const float tint=.79f+.19f*Noise(x,y,865);
        const bool mirror=Noise(x,y,863)>.5f;
        auto prop=[&](int layer,int quadrant,float width,float height,float opacity) {
            width*=WorldContent::kGameplayZoom;height*=WorldContent::kGameplayZoom;
            m_Renderer->DrawGroundShadow(sx,sy-2.f*WorldContent::kGameplayZoom,width*.64f,height*.105f,opacity);
            m_Renderer->DrawSprite(layer,quadrant,sx,sy-2.f*WorldContent::kGameplayZoom,width,height,tint,1.f,mirror);
        };
        if(terrain==Terrain::Forest)
        {
            const float scale=.67f+size*.51f;
            if(variety<.055f) prop(23,3,74.f*scale,102.f*scale,.38f);
            else if(variety<.40f) prop(36,0,80.f*scale,143.f*scale,.49f);
            else if(variety<.73f) prop(36,1,115.f*scale,128.f*scale,.48f);
            else if(variety<.82f) prop(36,2,96.f*scale,130.f*scale,.45f);
            else prop(36,3,74.f*scale,141.f*scale,.43f);
        }
        else if(terrain==Terrain::Mountain)
        {
            const bool coastal=WorldContent::WithinCoast(worldX,worldY,26.f,m_Layout);
            const float scale=size>.84f && !coastal?.82f+size*.36f:.32f+size*.51f;
            prop(23,0,79.f*scale,58.f*scale,.36f);
        }
        else
        {
            const float riverClearance=RiverBankClearance(worldX,worldY);
            const bool reeds=riverClearance>1.1f && riverClearance<5.f;
            const float scale=.44f+size*.47f;
            prop(23,reeds?2:1,45.f*scale,(reeds?44.f:33.f)*scale,.29f);
        }
        return;
    }
    if(terrain==Terrain::Forest && n>0.74f)
    {
        LandscapePatch(m_Renderer,sx+8,sy-7,23,8,n,0.025f,0.06f,0.05f,0.48f);
        m_Renderer->DrawLine(sx,sy,sx,sy+29,3.5f,0.30f,0.25f,0.18f);
        const float crown[]={sx-18,sy+23,sx,sy+65,sx+20,sy+19};
        m_Renderer->DrawPolygon(crown,3,0.12f+n*0.05f,0.31f,0.22f);
        m_Renderer->DrawLine(sx-9,sy+32,sx+3,sy+59,1,0.35f,0.47f,0.32f,0.54f);
    }
    else if(terrain==Terrain::Mountain && n>0.60f)
    {
        LandscapePatch(m_Renderer,sx+9,sy-7,30,8,n,0.07f,0.10f,0.11f,0.48f);
        const float ridge[]={sx-25,sy-2,sx-7,sy+14,sx+4,sy+33,sx+26,sy-3};
        m_Renderer->DrawPolygon(ridge,4,0.34f,0.38f,0.38f);
        m_Renderer->DrawLine(sx+4,sy+31,sx+9,sy+8,1.6f,0.55f,0.55f,0.49f,0.7f);
    }
}

void PrototypeWorld::DrawUrbanDebris(int x, int y, float sx, float sy, bool upright)
{
	const float n=Noise(x,y,333);
    if(m_Renderer->HasPhotoAssets())
    {
        int zone=255;
        if(x>=-kWorldExtent && x<=kWorldExtent &&
           y>=-kWorldExtent && y<=kWorldExtent &&
           !m_UrbanZones.empty())
            zone=m_UrbanZones[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
        const float threshold=zone==2?0.83f:
            zone==1?0.87f:zone==3?0.86f:0.90f;
        if(n<threshold) return;
        const float choice=Noise(x,y,335);
        int layer=5,prop=0;
        float width=102.f,height=77.f;
        if(zone==2 && choice>0.40f)
        {
            layer=13;prop=choice>0.77f?2:3;
            width=choice>0.77f?96.f:89.f;height=88.f;
        }
        else if(zone==1 && choice>0.69f)
        {
            layer=13;prop=choice>0.86f?1:2;
            width=choice>0.86f?112.f:96.f;height=86.f;
        }
        else if(zone==3 && choice>0.62f)
        {
            layer=13;prop=2;width=96.f;height=84.f;
        }
        else if(upright && n>0.985f)
            {prop=3;width=87.f;height=145.f;}
        else if(n>0.985f && choice>0.74f)
            {layer=13;prop=1;width=112.f;height=86.f;}
        else if(n>0.985f && choice>0.44f)
            {layer=13;prop=2;width=96.f;height=84.f;}
        else if(n>0.985f)
            {layer=13;prop=3;width=89.f;height=90.f;}
        const float size=0.79f+Noise(x,y,334)*0.30f;
        const bool mirror=Noise(x,y,337)>0.52f;
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,338)-0.5f)*9.f,
            sy,prop,width*size*0.42f*WorldContent::kGameplayZoom,
            height*size*0.42f*WorldContent::kGameplayZoom,1.f,layer,mirror,
            0.84f+0.10f*Noise(x,y,339));
        return;
    }
	sx+=(n-0.5f)*15;
	sy+=(Noise(x,y,334)-0.5f)*6;
	// Leave scattered dust and small fragments between the larger debris piles.
	if(!upright && n<0.42f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+1,10+n*12,4+n*5,n,0.25f,0.29f,0.30f,0.7f);
		m_Renderer->DrawLine(sx+3,sy+4,sx+13,sy+7,1.5f,0.36f,0.28f,0.23f);
		return;
	}
	// Broken layered alloys, concrete slabs, exposed rebar and severed conduits.
	const float slab[]={sx-24,sy+2,sx-9,sy+13,sx+15,sy+7,sx+22,sy-3,sx-6,sy-9};
	m_Renderer->DrawPolygon(slab,5,0.22f+n*0.08f,0.27f+n*0.06f,0.29f+n*0.06f);
	m_Renderer->DrawLine(sx-19,sy+2,sx-4,sy+8,2,0.43f,0.45f,0.43f);
	m_Renderer->DrawLine(sx-4,sy+8,sx+8,sy+3,1.5f,0.07f,0.11f,0.13f);
	if(upright)
	{
		const float h=35+n*45;
		const float shell[]={sx-13,sy+3,sx+8,sy-3,sx+5,sy+h-13,sx-7,sy+h};
		m_Renderer->DrawPolygon(shell,4,0.18f,0.24f,0.28f);
		m_Renderer->DrawLine(sx-8,sy+9,sx-5,sy+h-4,3,0.39f,0.44f,0.44f);
		m_Renderer->DrawLine(sx-2,sy+h-7,sx+4,sy+h+12,2,0.44f,0.29f,0.20f);
		m_Renderer->DrawLine(sx+2,sy+16,sx+3,sy+30,2,0.12f,0.39f,0.46f);
	}
	else if(n>0.55f)
	{
		m_Renderer->DrawLine(sx-14,sy+10,sx+8,sy+20,4,0.26f,0.30f,0.31f);
		m_Renderer->DrawLine(sx+8,sy+20,sx+20,sy+14,3,0.34f,0.24f,0.18f);
	}
	// Only occasional moss survives in cracks; vegetation is no longer the setting.
	if(n>0.94f)
		LandscapePatch(m_Renderer,sx-13,sy+4,9,4,n,0.19f,0.27f,0.16f,0.7f);
}
void PrototypeWorld::DrawBuildingFootpath(int x,int y,
    int facingX,int facingY,int distance)
{
    // Ground projection happens before the depth-sorted actors and facades.
    const float pathEnd=float(distance)-0.35f;
    const float pathStart=0.85f;
    const float sideX=-float(facingY)*0.30f;
    const float sideY=float(facingX)*0.30f;
    float walk[8];
    const float fromX=float(x)+facingX*pathStart;
    const float fromY=float(y)+facingY*pathStart;
    const float toX=float(x)+facingX*pathEnd;
    const float toY=float(y)+facingY*pathEnd;
    WorldToScreen(fromX+sideX,fromY+sideY,&walk[0],&walk[1]);
    WorldToScreen(toX+sideX,toY+sideY,&walk[2],&walk[3]);
    WorldToScreen(toX-sideX,toY-sideY,&walk[4],&walk[5]);
    WorldToScreen(fromX-sideX,fromY-sideY,&walk[6],&walk[7]);
    const float pathUv[]={0.008f,0.008f,0.492f,0.008f,
        0.492f,0.492f,0.008f,0.492f};
    const float tint=.88f+(Noise(x/7,y/7,307)*.035f+Noise(x,y,308)*.018f)*1.5f;
    m_Renderer->DrawTexturedQuad(walk,pathUv,0,tint,tint,tint,1.f);
}

void PrototypeWorld::SetSiteLife(int address)
{
    if(address<0 || address>=int(m_Facilities.size()+m_Buildings.size())) {
        m_Renderer->SetSiteLife(0,0,0);return;
    }
    const int city=WorkshopCityAt(address);
    const bool running=city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered;
    const bool restored=running || (address==m_CisternSite && m_PumpState==PumpState::Operational);
    const int count=int(m_Facilities.size());
    const int stage=int(address<count?m_Facilities[address].developmentStage:m_Buildings[address-count].developmentStage);
    const float wear=.52f+.48f*float(((m_WorldSeed+unsigned(address))*2654435761u)>>24)/255.f;
    m_Renderer->SetSiteLife(restored?.08f:wear/(1+stage),
        std::binary_search(m_Occupied.begin(),m_Occupied.end(),address)?1.f:0.f,running?1.f:0.f);
}

void PrototypeWorld::DrawBuilding(int x,int y,float sx,float sy)
{
    const int index=BuildingAt(x,y);
    if(index<0)return;
    const auto& parcel=m_Buildings[index];
    const int model=parcel.model;
    const int address=int(m_Facilities.size())+index;
    SetSiteLife(address);
    m_Renderer->DrawBuildingModel(model,sx,sy,parcel.facingX,parcel.facingY,
        {WorldContent::TilesToMetres(m_PlayerX-x),WorldContent::TilesToMetres(m_PlayerY-y),
         1.55f+PlayerRenderElevation()},BuildingVisibility(model,index,false),
        m_Renderer->RegisterPick(Renderer::PickKind::Door,address,FindInteriorEntrance(false,address).model>=0));
}

void PrototypeWorld::DrawStreetProp(int x, int y, float sx, float sy, float elapsedSeconds)
{
	const float n=Noise(x,y,101);
    if(m_Renderer->HasPhotoAssets())
    {
        if(abs(x)>kWorldExtent || abs(y)>kWorldExtent ||
           !HasPlacedStreetProp((y+kWorldExtent)*kWorldSide+x+kWorldExtent)) return;
        StreetPropSpec prop;
        if(!StreetPropAt(x,y,&prop)) return;
        if(m_Renderer->HasFutureProps() && prop.futureKind>=0) {
            const int state=m_BackgroundReferenceLook && IsBackgroundPilot(x,y)?2:FuturePropStateAt(x,y);
            float px,py;ActorWorldToScreen(m_PlayerX,m_PlayerY,&px,&py,true);
            const float ground=sy-6.f;
            const float alpha=m_PlayerX+m_PlayerY>x+y+.05f &&
                m_Renderer->SpriteCoversPlayer(8192+prop.futureKind*3+state,0,sx,ground,
                    prop.width*prop.size,prop.height*prop.size,prop.mirror,px,py)? .5f:1.f;
            m_Renderer->DrawGroundShadow(sx,ground,prop.width*prop.size*.65f,10.f,.65f);
            m_Renderer->DrawFutureProp(prop.futureKind,state,sx,ground,prop.width*prop.size,prop.height*prop.size,prop.mirror,alpha);
            return;
        }
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,104)-0.5f)*8.f,
            sy,prop.quadrant,prop.width*prop.size,
            prop.height*prop.size,1.f,prop.layer,prop.mirror,
            0.82f+0.12f*Noise(x,y,106));
        return;
    }
	const bool settlement=x>m_StartX-9 && x<m_StartX+8 && y>m_StartY-8 && y<m_StartY+9;
	if(settlement && n>0.52f && ((x>=m_StartX-5 && x<=m_StartX-1 && y>=m_StartY+3 && y<=m_StartY+6) ||
            (x>=m_StartX+1 && x<=m_StartX+5 && y>=m_StartY-6 && y<=m_StartY-3)))
	{
		// Small garden plots next to salvaged water jars and a handmade trellis.
		LandscapePatch(m_Renderer,sx,sy,26,12,n,0.25f,0.20f,0.13f);
		for(int row=0;row<3;++row)
		{
			m_Renderer->DrawLine(sx-19+row*10,sy+5-row*4,sx-6+row*10,sy+11-row*4,2,0.38f,0.30f,0.18f);
			LandscapePatch(m_Renderer,sx-12+row*11,sy+9-row*4,6,4,n+row,0.33f,0.43f,0.20f);
		}
		m_Renderer->DrawLine(sx-22,sy,sx-22,sy+21,2,0.47f,0.35f,0.20f);
		m_Renderer->DrawLine(sx-22,sy+20,sx+12,sy+8,1,0.48f,0.42f,0.25f);
		return;
	}
	if(n<0.64f)
	{
		if(n>0.20f) DrawUrbanDebris(x,y,sx,sy,n>0.40f && Noise(x,y,339)>0.48f);
			else
				LandscapePatch(m_Renderer,sx+3,sy+2,17,7,n,0.27f,0.28f,0.28f,0.65f);
		return;
	}
	if(n<0.80f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+2,17,7,n,0.29f,0.32f,0.33f);
		LandscapePatch(m_Renderer,sx+7,sy+4,11,6,n,0.35f,0.34f,0.30f);
		return;
	}
	if(n>0.91f)
	{
		// A derelict transit capsule: rounded hull, dark glass and weeds.
		LandscapePatch(m_Renderer,sx,sy+9,27,13,n,0.29f,0.35f,0.33f);
		LandscapePatch(m_Renderer,sx-3,sy+15,20,7,n,0.07f,0.17f,0.20f);
		m_Renderer->DrawLine(sx-23,sy+3,sx+18,sy-3,3,0.41f,0.30f,0.18f);
		m_Renderer->DrawLine(sx-10,sy+12,sx-5,sy+19,1,0.43f,0.48f,0.43f);
		LandscapePatch(m_Renderer,sx+17,sy+5,10,7,n,0.35f,0.25f,0.19f);
	}
	else
	{
		// Abandoned utility machinery with only an occasional surviving indicator.
		LandscapePatch(m_Renderer,sx,sy+8,17,12,n,0.24f,0.30f,0.28f);
		m_Renderer->DrawLine(sx-14,sy+9,sx-20,sy+24,4,0.32f,0.35f,0.29f);
		m_Renderer->DrawLine(sx-20,sy+24,sx-8,sy+29,3,0.33f,0.36f,0.30f);
		m_Renderer->DrawCircle(sx+6,sy+13,3,8,0.24f,0.56f,0.54f,0.45f+0.15f*sinf(elapsedSeconds));
		LandscapePatch(m_Renderer,sx-9,sy,14,6,n,0.20f,0.25f,0.25f);
	}
}
bool PrototypeWorld::DrawRestingPerson(const RoomDecor& furniture,int clothing,int injury,unsigned pick)
{
    const int kind=SupplyMesh::kind(furniture.asset);
    const bool sofa=kind==SupplyMesh::Sofa;
    const float z=furniture.z+(kind==SupplyMesh::Bed?.90f:sofa?0.f:.77f);
    float x,y;WorldToScreen(furniture.x,furniture.y,&x,&y);
    BackpackMotion::Visual rest;
    rest.worn=false;
    m_Renderer->SetClothing(clothing,injury,false,pick);
    m_Renderer->SetGesture(sofa?9:8,std::fmod(m_WorldSeconds*.022f,1.f));
    const bool drawn=m_Renderer->DrawPlayerModel(x,y+WorldContent::ProjectedHeight(z),
        z,PlayerMotion::Idle,7,0,false,0,0.f,1.f,rest);
    m_Renderer->SetGesture(0,0.f);
    m_Renderer->SetClothing(0,0,false);
    return drawn;
}

void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player,float gaitPhase)
{
    const float height=WorldContent::kPlayerScreenHeight;
    if(player && m_Sleeping) {
        const auto& items=RoomDecorations();
        int index=m_RestIndex;
        if(index<0 || index>=int(items.size()) || !SupplyMesh::isRest(items[index].asset)) {
            index=NearbyRestFurniture();
            m_RestIndex=index;
        }
        if(index>=0) {
            const auto& bed=items[index];
            const int clothes=m_Outfit==ItemArt::Jacket?1:m_Outfit==ItemArt::Workwear?2:0;
            const bool drawn=DrawRestingPerson(bed,clothes+ClothingFlags(),m_Wrapped?m_InjurySite:0,0);
            if(drawn) return;
        }
    }
    if(player) {
        // A ground ring identifies the controlled character against both bright paving and dark roads.
        m_Renderer->BeginActorDepth(screenY,PlayerRenderElevation(),height);
        for(int i=0;i<20;++i) {
            const float a=i*6.2831853f/20.f,b=(i+1)*6.2831853f/20.f;
            const float x0=screenX+cosf(a)*height*.26f,y0=screenY+sinf(a)*height*.088f;
            const float x1=screenX+cosf(b)*height*.26f,y1=screenY+sinf(b)*height*.088f;
            m_Renderer->DrawLine(x0,y0,x1,y1,2.f,.04f,.13f,.14f);
            m_Renderer->DrawLine(x0,y0,x1,y1,1.f,.36f,1.f,.87f);
        }
        m_Renderer->EndActorDepth();
    }
    if(player) {
        const bool hasAction=m_BackpackState==BackpackState::PuttingDown || m_BackpackState==BackpackState::PickingUp;
        const float elevation=PlayerRenderElevation();
        BackpackMotion::Visual backpack;
        backpack.worn=BackpackEquipped();
        backpack.facingOffset=PlayerMotion::ShortestTurn(PlayerMotion::FacingAngle(m_PlayerFacing),m_PlayerYaw);
        if(hasAction && m_BackpackSettle>0.f) {
            backpack.worn=m_BackpackState==BackpackState::PuttingDown;
        } else if(hasAction) {
            backpack.action=m_BackpackAction;
            backpack.landingLift=BackpackRenderElevation()-elevation;
        }
        const auto pose=PlayerMotion::PoseAtSpeed(m_PlayerPoseSpeed);
        const float fromPhase=pose.from==PlayerMotion::Idle?m_PlayerIdlePhase:m_PlayerGaitPhase;
        const float left=m_GestureEnd-m_WorldSeconds;
        const bool hurt=left<=0.f && !hasAction && m_WoundRestRemaining>0.f && !m_Wrapped &&
            m_HandTool<0 && !m_FlashlightOn;
        const bool reload=m_Weapons.reloading && m_Weapons.hasGun && !hasAction &&
            !m_Sleeping && !IsIncapacitated() && !Riding() && m_Interior.model<0;
        const float progress=m_Weapons.ReloadProgress();
        const bool cycling=reload && (progress>.08f || m_WorldSeconds-m_Attack.start>.14f);
        const bool firing=left>0.f && m_Gesture==2;
        const bool reacting=left>0.f && m_Gesture>=PlayerMotion::ElectricHit && m_Gesture<=PlayerMotion::Brace;
        const int gesture=reacting?m_Gesture:cycling?18:m_Aiming || firing?2:hurt?(m_InjurySite==2?16:m_InjurySite==3?17:11):left>0.f?m_Gesture:0;
        const float actionPhase=1.f-left/m_GestureDuration;
        const float phase=reacting?actionPhase:cycling?progress:m_Aiming?0.f:firing || !hurt?actionPhase:m_PlayerGaitPhase;
        m_Renderer->SetGesture(gesture,phase,m_ActionTake);
        const int clothes=m_Outfit==ItemArt::Jacket?1:m_Outfit==ItemArt::Workwear?2:0;
        m_Renderer->SetClothing(clothes+ClothingFlags(),m_Wrapped?m_InjurySite:0,m_FlashlightOn && !m_Sleeping && !hasAction);
        if(!m_Sleeping && !hasAction && !IsIncapacitated()) {
            const int held=reacting?-1:cycling || m_Aiming?ItemArt::Pistol:left<=0.f?m_HandTool:
                m_Gesture==2?ItemArt::Pistol:
                m_Gesture==3?ItemArt::Pick:m_Gesture==6?ItemArt::Drill:-1;
            m_Renderer->SetHandTool(held);
        }
        if(m_Renderer->DrawPlayerModel(screenX,screenY,elevation,pose.to,
            m_PlayerFacing,m_PlayerGaitPhase,m_Interior.model<0,
            pose.from,fromPhase,pose.weight,backpack)) return;
    }
    const float bob=moving?sinf((player?m_PlayerGaitPhase:gaitPhase)*6.283185f)*WorldContent::ProjectedHeight(.035f):0.f;
    if(m_Renderer->HasPhotoAssets())
    {
        if(player && m_Renderer->HasPlayerAnimation())
            m_Renderer->DrawPlayerShadow(screenX,screenY,height,m_Interior.model<0);
        else m_Renderer->DrawGroundShadow(screenX,screenY,6.8f,3.9f,0.65f);
        if(player && m_Renderer->HasPlayerAnimation()) {
            m_Renderer->DrawPlayerSprite(screenX,screenY,height,PlayerRenderElevation());
            return;
        }
        m_Renderer->DrawSprite(7,player?0:1,
            screenX,screenY+bob,
            height*1.5f,height,
            legacy?0.93f:1.f);
        return;
    }
    m_Renderer->SetObjectScale(screenX,screenY,height/69.f);
    screenY+=29.f;
    const float coatR=legacy?0.50f:0.19f;
    const float coatG=legacy?0.28f:0.43f;
    const float coatB=legacy?0.49f:0.45f;
    LandscapePatch(m_Renderer,screenX+3,screenY-29,17,6,1.f,
        0.025f,0.045f,0.05f,0.56f);
    // Boots and legs sit behind the coat.
    m_Renderer->DrawLine(screenX-6,screenY-13+bob,screenX-8,screenY-29+bob,
        5,0.09f,0.12f,0.14f);
    m_Renderer->DrawLine(screenX+6,screenY-13+bob,screenX+9,screenY-29+bob,
        5,0.08f,0.11f,0.12f);
    m_Renderer->DrawLine(screenX-9,screenY-29+bob,screenX-14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawLine(screenX+9,screenY-29+bob,screenX+14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawRect(screenX+12,screenY+1+bob,13,26,
        0.16f,0.23f,0.24f);
    const float coat[]={screenX-12,screenY+17+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX-13,screenY-16+bob};
    m_Renderer->DrawPolygon(coat,4,coatR,coatG,coatB);
    const float side[]={screenX+4,screenY+15+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX+4,screenY-15+bob};
    m_Renderer->DrawPolygon(side,4,coatR*0.58f,coatG*0.65f,coatB*0.70f);
    m_Renderer->DrawLine(screenX-12,screenY+8+bob,screenX-17,screenY-7+bob,
        6,coatR*0.7f,coatG*0.7f,coatB*0.7f);
    m_Renderer->DrawLine(screenX+10,screenY+7+bob,screenX+16,screenY-8+bob,
        6,coatR*0.55f,coatG*0.58f,coatB*0.60f);
    m_Renderer->DrawLine(screenX-5,screenY+16+bob,screenX+4,screenY-13+bob,
        2,0.60f,0.54f,0.37f);
    m_Renderer->DrawCircle(screenX,screenY+27+bob,10.f,16,
        0.67f,0.57f,0.46f);
    const float hood[]={screenX-11,screenY+26+bob,screenX-7,screenY+40+bob,
        screenX+7,screenY+40+bob,screenX+11,screenY+25+bob};
    m_Renderer->DrawPolygon(hood,4,coatR*0.65f,coatG*0.65f,coatB*0.67f);
    m_Renderer->DrawLine(screenX-5,screenY+26+bob,screenX+4,screenY+24+bob,
        1.2f,0.20f,0.18f,0.17f);
    m_Renderer->DrawRect(screenX+13,screenY-1+bob,4,6,
        legacy?0.87f:0.20f,legacy?0.40f:0.70f,0.70f);
    m_Renderer->DrawCircle(screenX,screenY+40+bob,15,18,
        legacy?0.60f:0.18f,legacy?0.25f:0.52f,0.61f,0.09f);
}
