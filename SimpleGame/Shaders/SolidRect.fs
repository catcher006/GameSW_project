#version 330
in vec4 v_Color;
in vec2 v_Position;
flat in vec2 v_MaterialOrigin;
uniform vec2 u_TerrainCamera;
uniform bool u_ActorDepth;
uniform float u_TerrainHalfHeight;
uniform vec2 u_TerrainProjection; // half tile width, vertical ground anchor
uniform sampler2D u_WorldBackground;
uniform sampler2D u_GroundReflection;
uniform sampler2DArray u_IsolatedGround;
uniform sampler2D u_LandCover;
uniform vec4 u_LandCoverMapping;
uniform sampler2D u_LandLight;
uniform bool u_HasLandLight;
uniform vec4 u_LandLightMapping;
uniform bool u_UseIsolatedGround;
uniform vec3 u_WorldSun;
uniform float u_WorldSunStrength;
uniform vec3 u_WaterAmbient;
uniform vec3 u_WaterSunColor;
uniform float u_Rain;
uniform vec3 u_Seasons; // summer foliage, autumn litter, winter frost
uniform vec2 u_Viewport;
in vec2 v_Uv;
in vec2 v_ReflectionSpan;
flat in int v_TextureLayer;
flat in int v_TerrainMask;
flat in float v_TerrainSeed;
layout(location=0) out vec4 FragColor;
layout(location=1) out uint pickId;
uniform uint u_Pick;
uniform sampler2DArray u_PhotoAssets;
uniform int u_PhotoSlots[53];
uniform sampler2DArray u_SpriteAssets;
uniform sampler2DArray u_AddressAssets;
uniform sampler2DArray u_PlayerAssets;
uniform sampler2DArray u_FutureProps;
uniform int u_PlayerNextFrame;
uniform float u_PlayerFrameBlend;
uniform int u_SpriteLayerOffset;
uniform int u_ReflectionLayerOffset;
uniform float u_SurfaceTime;
uniform vec2 u_Coast;
uniform vec3 u_Geography; // horizontal macro scale, coast north gate, bay half-width
uniform vec2 u_RiverBounds;
vec2 surfaceWorld() {
    vec2 screen=v_Position*u_Viewport*0.5;
    float sum=(screen.y+u_TerrainProjection.y)/u_TerrainHalfHeight,delta=screen.x/u_TerrainProjection.x;
    return u_TerrainCamera+vec2(sum+delta,sum-delta)*0.5;
}
vec2 materialHash(vec2 p) {
    return fract(sin(vec2(dot(p,vec2(127.1,311.7)),dot(p,vec2(269.5,183.3))))*43758.5453);
}
vec4 groundSample(vec2 uv,int layer,vec2 dx,vec2 dy,vec2 origin) {
    if(!u_UseIsolatedGround) return textureGrad(u_PhotoAssets,vec3(uv,float(u_PhotoSlots[layer])),dx,dy);
    int group=layer==0?0:layer==50?1:layer==1?2:layer==51?3:-1;
    // The half-tile origin selects the cell for every tap, including its inset gutter.
    int quadrant=int(origin.x*2)+2*int(origin.y*2);
    int isolated=layer==17?22+quadrant:group*4+quadrant;
    vec4 sampleColor=textureGrad(u_IsolatedGround,vec3(fract(uv*2),float(isolated)),dx*2,dy*2);
    // The legacy scenery pass uses display-encoded colors; the PBR overlay lights in linear space separately.
    sampleColor.rgb=pow(max(sampleColor.rgb,vec3(0)),vec3(1.0/2.2));return sampleColor;
}
float surfaceNoise(vec2 p) {
    vec2 f=fract(p),i=floor(p);f=f*f*(3.0-2.0*f);
    return mix(mix(materialHash(i).x,materialHash(i+vec2(1,0)).x,f.x),
        mix(materialHash(i+vec2(0,1)).x,materialHash(i+vec2(1)).x,f.x),f.y);
}
vec4 scannedMaterialGrad(vec2 p,vec2 origin,int layer,vec2 dpdx,vec2 dpdy) {
    // Four independently offset samples interpolate continuously in world space.
    // Derivatives are taken before wrapping so seams never select the wrong mip.
    vec2 i=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);
    vec2 dx=dpdx*0.484,dy=dpdy*0.484;
    vec4 a=groundSample(origin+0.008+fract(p+materialHash(i))*0.484,layer,dx,dy,origin);
    vec4 b=groundSample(origin+0.008+fract(p+materialHash(i+vec2(1,0)))*0.484,layer,dx,dy,origin);
    vec4 c=groundSample(origin+0.008+fract(p+materialHash(i+vec2(0,1)))*0.484,layer,dx,dy,origin);
    vec4 d=groundSample(origin+0.008+fract(p+materialHash(i+vec2(1)))*0.484,layer,dx,dy,origin);
    return mix(mix(a,b,f.x),mix(c,d,f.x),f.y);
}
vec4 scannedMaterial(vec2 p,vec2 origin,int layer) {
    return scannedMaterialGrad(p,origin,layer,dFdx(p),dFdy(p));
}
float softMinimum(float a,float b,float width) {
    float overlap=max(width-abs(a-b),0.0)/width;
    return min(a,b)-overlap*overlap*width*.25;
}
struct SeaRegion {
    float distance;
    vec2 inward;
};
SeaRegion seaRegion(vec2 world) {
    float westPhase=world.y*.014/u_Geography.x+.6,southPhase=world.x*.012/u_Geography.x+.6;
    vec2 westInward=vec2(-1.0,.182/u_Geography.x*cos(westPhase));
    vec2 southInward=vec2(-.192/u_Geography.x*cos(southPhase),1.0);
    float west=(u_Coast.x+13.0*sin(westPhase)-world.x)/length(westInward);
    float south=(world.y-u_Coast.y-16.0*sin(southPhase))/length(southInward);
    float westGate=world.y-u_Geography.y,southGate=abs(world.x)-u_Geography.z;
    vec2 westNormal=mix(vec2(0,1),normalize(westInward),smoothstep(-.85,.85,westGate-west));
    vec2 southNormal=mix(vec2(world.x<0.0?-1.0:1.0,0),normalize(southInward),smoothstep(-.85,.85,southGate-south));
    west=softMinimum(west,westGate,.85);
    south=softMinimum(south,southGate,.85);
    return SeaRegion(-softMinimum(-west,-south,.85)*4.0,
        mix(westNormal,southNormal,smoothstep(-.85,.85,south-west)));
}
vec4 coastalGround(vec2 world) {
    vec2 metres=world*4.0,dx=dFdx(metres),dy=dFdy(metres);
    float inland=-seaRegion(world).distance;
    if(inland< -1.0 || inland>72.0) return vec4(0);

    // Long patches of gravel and vegetation break up the dry beach. Their
    // boundary is computed in metres so it can cross any terrain tile edge.
    float broad=surfaceNoise(metres/37.0+vec2(13.2,7.4));
    float detail=surfaceNoise(metres/8.0+vec2(28.7,16.1));
    float variation=(broad-.5)*15.0+(detail-.5)*6.0;
    float cover=smoothstep(-1.0,0.0,inland)*(1.0-smoothstep(41.0,63.0,inland-variation*.8));
    if(cover<=.0001) return vec4(0);

    float plants=smoothstep(11.0,29.0,inland+variation);
    float stones=smoothstep(.32,.70,broad*.6+detail*.4)*.68;
    vec3 beach=vec3(0),meadow=vec3(0);
    if(plants<1.0) {
        beach=scannedMaterialGrad(metres/9.0,vec2(.5,.5),0,dx/9.0,dy/9.0).rgb;
        if(stones>.0001) {
            vec3 gravel=scannedMaterialGrad(metres/5.0,vec2(0,.5),51,dx/5.0,dy/5.0).rgb;
            beach=mix(beach,gravel,stones);
        }
    }
    if(plants>0.0) {
        meadow=scannedMaterialGrad(metres/10.0,vec2(0,.5),1,dx/10.0,dy/10.0).rgb;
        meadow*=mix(vec3(.93,.96,.87),vec3(1.07,1.04,.98),detail);
    }
    return vec4(mix(beach,meadow,plants)*(.88+broad*.13),cover);
}
struct RiverRegion {
    float distance;
    float offset;
    float slope;
    vec2 inward;
};
RiverRegion riverRegion(vec2 world) {
    // The simulation uses four metres per tile. The distance is positive on
    // the water side and measured along the nearest shore normal.
    float sampleX=world.x/u_Geography.x;
    float bend=sampleX*.010+.8,meander=sampleX*.033+1.36;
    float center=u_Geography.x*(-95.0+.13*sampleX+27.0*sin(bend)+8.0*sin(meander));
    float slope=.13+.27*cos(bend)+.264*cos(meander);
    float widthPhase=sampleX*.018+1.2,halfWidth=5.0+1.4*sin(widthPhase);
    float offset=world.y-center,bankSide=offset<0.0?-1.0:1.0;
    vec2 inward=vec2(.0252/u_Geography.x*cos(widthPhase)+bankSide*slope,-bankSide);
    float distance=min((halfWidth-abs(offset))/length(inward),
        min(world.x-u_RiverBounds.x,u_RiverBounds.y-world.x))*4.0;
    return RiverRegion(distance,offset*4.0,slope,normalize(inward));
}

struct WaterRegion {
    float distance;
    float ocean;
    float riverOffset;
    float riverSlope;
    vec2 inward;
};
WaterRegion waterRegion(vec2 world,int layer) {
    RiverRegion river=riverRegion(world);
    if(layer==2048) return WaterRegion(river.distance,0.0,river.offset,river.slope,river.inward);
    SeaRegion sea=seaRegion(world);
    if(layer==2049) return WaterRegion(sea.distance,1.0,river.offset,river.slope,normalize(sea.inward));
    // Join the river mouth to the sea as one surface. Change the water colour
    // and wave scale across the estuary without drawing a separate shore there.
    float ocean=max(smoothstep(-3.5,3.5,sea.distance-river.distance),smoothstep(2.0,20.0,sea.distance));
    vec2 inward=mix(river.inward,sea.inward,smoothstep(-2.0,2.0,sea.distance-river.distance));
    return WaterRegion(-softMinimum(-river.distance,-sea.distance,.65),ocean,river.offset,river.slope,normalize(inward+vec2(.0001)));
}
vec3 waterWave(vec2 p,vec2 dpdx,vec2 dpdy,vec2 direction,float wavelength,float height,float speed,float phaseOffset) {
    vec2 frequency=direction*(6.2831853/wavelength);
    float footprint=max(abs(dot(frequency,dpdx)),abs(dot(frequency,dpdy)));
    float strength=1.0-smoothstep(.9,2.85,footprint);
    float phase=dot(p,frequency)-u_SurfaceTime*speed+phaseOffset;
    return vec3(height*frequency*cos(phase),sin(phase))*strength;
}
vec3 surfaceNoiseGradient(vec2 p) {
    // Smooth values and analytic slopes on the same world-space field.
    uvec2 cell=uvec2(ivec2(floor(p)));
    uvec4 hash=((uvec4(cell.x)+uvec4(0u,1u,0u,1u))*0x8da6b343u)^
        ((uvec4(cell.y)+uvec4(0u,0u,1u,1u))*0xd8163841u);
    hash=(hash^(hash>>16u))*0x7feb352du;
    hash=(hash^(hash>>15u))*0x846ca68bu;
    hash^=hash>>16u;
    vec4 corner=vec4(hash>>8u)*(1.0/16777216.0)-.5;
    vec2 f=fract(p),w=f*f*(3.0-2.0*f),d=6.0*f*(1.0-f);
    float low=mix(corner.x,corner.y,w.x),high=mix(corner.z,corner.w,w.x);
    return vec3(mix(low,high,w.y),mix(corner.y-corner.x,corner.w-corner.z,w.y)*d.x,(high-low)*d.y);
}
vec2 riverDeposits(vec2 metres,float riverOffset) {
    // Sandbars along the current and smaller gravel pockets continue below water.
    float bars=surfaceNoiseGradient(vec2(metres.x*.039,riverOffset*.13)+vec2(31.4,-16.7)).x;
    float pockets=surfaceNoiseGradient(metres*.172+vec2(-23.1,62.3)).x;
    return vec2(bars,pockets);
}
float riverGravel(vec2 deposits) {
    return smoothstep(-.22,.24,deposits.x*.76+deposits.y*.46);
}
vec3 riverSediment(vec2 metres,vec2 dx,vec2 dy,float gravel,float moisture) {
    vec3 sediment=vec3(0);
    if(gravel<1.0) {
        vec3 silt=scannedMaterialGrad(metres/7.1+vec2(-18.7,41.1),vec2(0,0),51,dx/7.1,dy/7.1).rgb;
        sediment+=silt*vec3(.91,1.01,.96)*(1.0-gravel);
    }
    if(gravel>0.0) {
        vec3 pebbles=scannedMaterialGrad(metres/5.5,vec2(0,.5),51,dx/5.5,dy/5.5).rgb;
        sediment+=pebbles*vec3(.92,.94,.91)*gravel;
    }
    return sediment*mix(vec3(1),vec3(.66,.72,.73),moisture);
}
vec3 riverBankPath(vec2 world,vec2 metres,vec2 dx,vec2 dy,RiverRegion region,vec2 deposits,
    vec3 bank,float shade,float coast) {
    // The centre follows the bank clearance used for the city-side approaches.
    float clearance=-region.distance/abs(region.inward.y);
    float centre=13.2+deposits.x*2.4+deposits.y*1.4;
    float edge=abs(clearance-centre);
    float path=(1.0-smoothstep(1.02,1.62,edge))*coast;
    if(path<=0.0) return bank;

    // Sample farther up the same bank, past the unpaved shelf, to pick up urban land.
    vec2 step=u_LandCoverMapping.zw;
    vec2 uv=(world-region.inward*4.5-u_LandCoverMapping.xy+.5)*step;
    vec2 tangent=vec2(-region.inward.y,region.inward.x)*step*2.8;
    float urban=textureLod(u_LandCover,uv,0.0).a*.44+
        (textureLod(u_LandCover,uv+tangent,0.0).a+textureLod(u_LandCover,uv-tangent,0.0).a)*.28;
    path*=smoothstep(.13,.54,urban);
    if(path<=0.0) return bank;
    vec3 compacted=riverSediment(metres,dx,dy,.76,.03);
    compacted=mix(compacted,vec3(.62,.59,.53),.28);
    return mix(bank,compacted*shade,path*.91);
}
vec3 riverBank(vec2 world,vec2 metres,vec2 dx,vec2 dy,vec3 dryLand,float shade) {
    RiverRegion region=riverRegion(world);
    float inland=-region.distance;
    if(inland < -1.0 || inland > 28.0 || world.x < u_RiverBounds.x || world.x > u_RiverBounds.y) return dryLand;
    float coast=1.0-smoothstep(-24.0,-4.0,seaRegion(world).distance);
    if(coast<=0.0) return dryLand;

    vec2 deposits=riverDeposits(metres,region.offset);
    float shelf=5.5+12.0*deposits.x+4.0*deposits.y;
    float coverage=(1.0-smoothstep(shelf,shelf+12.0,inland))*coast;
    vec3 bank=dryLand;
    if(coverage>.0001) {
        float moisture=(1.0-smoothstep(.30,4.8,inland-deposits.x*2.3))*(.87+.22*deposits.y);
        vec3 sediment=riverSediment(metres,dx,dy,riverGravel(deposits),moisture);

        // Reed stands grow in broken clusters behind the wet silt, leaving open bars.
        float standNoise=surfaceNoiseGradient(metres*.25+vec2(34.8,-90.7)).x;
        float stand=smoothstep(-.01,.27,-deposits.x*.44+deposits.y*.49+standNoise*.76);
        stand*=smoothstep(.55,2.7,inland)*(1.0-smoothstep(5.2,12.0,inland-5.5*deposits.x));
        if(stand>.008) {
            vec2 blades=mat2(.84,.54,-.54,.84)*metres*vec2(1.25,.61);
            float tuft=surfaceNoiseGradient(blades+vec2(-54.3,29.2)).x;
            vec3 meadow=scannedMaterialGrad(metres/4.8,vec2(0,.5),1,dx/4.8,dy/4.8).rgb;
            vec3 stalks=meadow*mix(vec3(.60,.68,.47),vec3(1.00,.98,.68),smoothstep(-.26,.22,tuft));
            sediment=mix(sediment,stalks,stand*.92);
        }
        float relief=dot(-region.inward,u_WorldSun.xy)*(1.0-smoothstep(.7,7.0,inland));
        bank=mix(dryLand,sediment*(shade+relief*u_WorldSunStrength*.14),coverage);
    }
    return riverBankPath(world,metres,dx,dy,region,deposits,bank,shade,coast);
}
vec4 landSurface(vec2 world) {
    const mat2 slopes=mat2(.92,.392,-.392,.92);
    const mat2 folds=mat2(.81,-.586,.586,.81);
    const vec2 hillScale=vec2(.014,.021),slopeScale=vec2(.037,.072);
    vec2 metres=world*4.0;
    vec3 hills=surfaceNoiseGradient((slopes*metres)*hillScale+vec2(58.7,-91.1));
    vec3 banks=surfaceNoiseGradient((folds*metres)*slopeScale+vec2(-24.3,19.6));
    float hollows=surfaceNoiseGradient((slopes*metres)*vec2(.052,.033)+vec2(76.6,36.2)).x;
    float grain=surfaceNoiseGradient((folds*metres)*.29+vec2(7.4,-22.6)).x;

    // The mask encodes land use, while the exact visible edge follows
    // continuous lobes of vegetation and exposed ground across its texels.
    vec2 offset=vec2(hills.x+banks.x*.32,hollows+banks.x*.22)*3.7;
    vec2 tileSize=u_LandCoverMapping.zw;
    vec2 uv=(world+offset-u_LandCoverMapping.xy+.5)*tileSize;
    vec2 along=vec2(.94,.52)*tileSize,across=vec2(-.52,.94)*tileSize;
    vec4 cover=texture(u_LandCover,uv)*.52+
        (texture(u_LandCover,uv-along)+texture(u_LandCover,uv+along)+
         texture(u_LandCover,uv-across)+texture(u_LandCover,uv+across))*.12;
    // Forest litter, rock and loose soil intermingle with live ground cover.
    // Keep small weathered grass/soil pockets within the broad land-use bands.
    float strata=banks.x*.58+hills.x*.24+grain*.18;
    float earth=smoothstep(-.21,.35,hollows*.58+banks.x*.62+grain*.23);
    vec4 weights=vec4(
        smoothstep(.03,.93,cover.r)*mix(.74,.96,smoothstep(-.22,.29,hollows+grain*.24)),
        smoothstep(.05,.86,cover.g)*mix(.49,.98,smoothstep(-.25,.3,strata)),
        cover.b*mix(.33,.87,earth),
        smoothstep(.02,.98,cover.a));
    weights.b+=.17*smoothstep(.20,.41,strata)*max(0.0,1.0-dot(cover,vec4(1)));
    float meadow=max(0.0,1.0-dot(weights,vec4(1)));

    vec2 dmx=dFdx(metres),dmy=dFdy(metres);
    vec2 p=slopes*metres,dx=slopes*dmx,dy=slopes*dmy;
    const float visibleWeight=.009;
    vec3 base=vec3(0);
    float weightSum=0.0;
    if(meadow>visibleWeight) {
        vec3 grass=scannedMaterialGrad(p/8.4,vec2(0,.5),1,dx/8.4,dy/8.4).rgb;
        vec3 grassTint=mix(vec3(1.02,.97,.86),vec3(.92,1.04,.96),
            smoothstep(-.25,.29,hollows*.6+hills.x*.53));
        base+=grass*grassTint*meadow;
        weightSum+=meadow;
    }
    if(weights.r>visibleWeight) {
        vec3 litter=scannedMaterialGrad(p/7.1+vec2(14.2,73.1),vec2(.5,0),1,dx/7.1,dy/7.1).rgb;
        base+=litter*mix(vec3(.81,.87,.80),vec3(1.05,1.02,.95),earth)*weights.r;
        weightSum+=weights.r;
    }
    if(weights.g>visibleWeight) {
        vec2 rockP=folds*metres/9.2;
        vec3 stone=scannedMaterialGrad(rockP,vec2(.5,.5),1,folds*dmx/9.2,folds*dmy/9.2).rgb;
        base+=stone*mix(vec3(.86,.87,.84),vec3(1.08,1.06,1.00),earth)*weights.g;
        weightSum+=weights.g;
    }
    if(weights.b>visibleWeight) {
        vec3 soil=scannedMaterialGrad(p/8.8+vec2(-18.7,41.1),vec2(0,0),51,dx/8.8,dy/8.8).rgb;
        base+=soil*mix(vec3(.70,.72,.72),vec3(.92,.86,.74),earth)*weights.b;
        weightSum+=weights.b;
    }
    if(weights.a>visibleWeight) {
        vec3 worn=scannedMaterialGrad(p/10.4,vec2(0,0),1,dx/10.4,dy/10.4).rgb;
        base+=worn*mix(vec3(.89,.91,.88),vec3(1.03,1.02,.96),earth)*weights.a;
        weightSum+=weights.a;
    }

    // Soft relief responds to the same sun direction as placed objects.
    // It is deliberately muted under urban ground and does not move the surface.
    vec2 grade=transpose(slopes)*(hills.yz*hillScale)*5.1+
        transpose(folds)*(banks.yz*slopeScale)*mix(1.1,3.8,weights.g);
    vec3 normal=normalize(vec3(-grade,1));
    float relief=max(0.0,dot(normal,u_WorldSun))-max(0.0,u_WorldSun.z);
    float natural=1.0-weights.a;
    float shade=.94+(.15*hills.x+.075*banks.x+.045*grain)*natural+
        relief*u_WorldSunStrength*(.16+.30*natural);
    vec3 color=riverBank(world,metres,dmx,dmy,base*(shade/max(weightSum,.01)),shade);
    // Reuse the relief and coverage samples. Keep paved routes readable under frost.
    color*=vec3(1.)+natural*(u_Seasons.x*vec3(-.18,.10,-.10)+u_Seasons.y*vec3(.22,-.08,-.29));
    float frost=u_Seasons.z*smoothstep(-.32,.22,strata+.16*earth)*(.17+.53*natural);
    color=mix(color,color*.52+vec3(.37,.42,.46),frost);
    if(u_HasLandLight) {
        vec2 lightUv=(metres-u_LandLightMapping.xy)*u_LandLightMapping.zw;
        vec2 margin=min(lightUv,1.0-lightUv);
        float coverage=smoothstep(0.0,.045,min(margin.x,margin.y));
        vec4 field=texture(u_LandLight,lightUv)*coverage;
        // The same facade shadow extends past the paved shoulder into soil.
        color*=1.0-field.r*.29;
        color+=field.gba*(.026+.044*u_WorldSunStrength);
    }
    return vec4(color,1);
}
vec3 windRipples(vec2 p,vec2 dpdx,vec2 dpdy,mat2 axes,vec2 frequency,float height) {
    vec2 du=frequency*(axes*dpdx),dv=frequency*(axes*dpdy);
    float footprint=max(length(du),length(dv));
    float attenuation=1.0-smoothstep(.30,.95,footprint);
    vec3 local=surfaceNoiseGradient(frequency*(axes*p));
    return vec3(height*transpose(axes)*(local.yz*frequency),local.x)*attenuation;
}
// Transient capillary rings perturb reflection normals, never shore geometry.
// Keep every ring inside its jittered cell and fade below the pixel footprint.
vec2 dropSlope(vec2 metres,float footprint) {
    vec2 q=metres*.74;
    vec3 seed=fract(floor(q).xyx*vec3(.1031,.11369,.13787));
    seed+=dot(seed,seed.yzx+19.19);
    seed=fract((seed.xxy+seed.yzz)*seed.zyx);
    vec2 radial=fract(q)-.5-(seed.xy-.5)*.26;
    float d=length(radial);
    float age=fract(u_SurfaceTime*(1.1+.65*seed.x)+seed.z);
    float wave=d-(.018+.27*age);
    float width=.016+.36*footprint;
    float pulse=wave/width;
    float height=.24*pulse*exp(-pulse*pulse)*smoothstep(0.,.09,age)*(1.-smoothstep(.38,.93,age));
    return radial/max(.01,d)*height*(1.-smoothstep(.30,.36,d));
}
vec4 waterSurface(vec2 world,int layer) {
    WaterRegion region=waterRegion(world,layer);
    float sea=region.ocean;
    vec2 metres=world*4.0,dx=dFdx(metres),dy=dFdy(metres);
    float edgeAA=max(.045,.53*(abs(dot(dx,region.inward))+abs(dot(dy,region.inward))));
    float maxFringe=mix(8.2,12.1,sea);
    if(region.distance < -maxFringe) return vec4(0);

    float bank=surfaceNoiseGradient(metres*vec2(.061,.051)+vec2(88.4,-26.5)).x;
    float wash=surfaceNoiseGradient(metres*.192+vec2(17.0,56.5)).x;
    float fringe=maxFringe-1.0+bank*1.9;
    if(region.distance < -fringe) return vec4(0);
    vec2 deposits=vec2(0);
    if(sea<1.0) deposits=riverDeposits(metres,region.riverOffset);
    float gravel=riverGravel(deposits);
    float swashPhase=region.distance*1.03+u_SurfaceTime*1.13+bank*4.2+wash*1.8;
    float surge=sin(swashPhase);
    float edge=region.distance+sea*(.31*surge+.16*wash)*(1.0-smoothstep(.22,1.8,abs(region.distance)));
    float cover=smoothstep(-edgeAA,edgeAA,edge);
    float depth=max(region.distance,0.0);
    float bedSlope=1.0+bank*.72+wash*.27;
    float riverBedSlope=bedSlope*(1.0-.41*(gravel-.45)-.32*deposits.x);
    float column=mix(4.1*(1.0-exp(-depth*.155*riverBedSlope)),min(24.0,depth*.43*bedSlope),sea);
    vec3 ambient=u_WaterAmbient;
    vec3 direct=u_WaterSunColor*u_WorldSunStrength;
    vec3 bottom=vec3(0);
    float bedVisibility=1.0-smoothstep(5.2,9.1,column);
    if(bedVisibility>0.0) {
        // Retain the same silt and gravel as the bank; only the refraction offset travels.
        float refraction=cover*min(column,.85);
        vec2 bedP=metres+refraction*vec2(sin(dot(metres,vec2(.91,.73))-u_SurfaceTime*1.34),
            sin(dot(metres,vec2(-.76,1.19))+u_SurfaceTime*1.06))*.16;
        float sandMix=smoothstep(.29,.74,sea);
        vec3 sediment=vec3(0),sand=vec3(0);
        if(sandMix<1.0) sediment=riverSediment(bedP,dx,dy,gravel,.78);
        if(sandMix>0.0) sand=scannedMaterialGrad(bedP/9.0,vec2(.5,.5),0,dx/9.0,dy/9.0).rgb;
        vec3 bedColour=mix(sediment,sand,sandMix);
        bottom=pow(max(bedColour,vec3(0)),vec3(2.2))*bedVisibility;
    }
    vec3 wet=bottom*(ambient*1.8+direct*.38)*mix(vec3(.47,.53,.55),vec3(.67,.58,.48),sea);
    // The land material supplies the river's exposed wet bank. Only the sea swash extends over it.
    float damp=sea*smoothstep(-fringe,-.34,region.distance)*(.88+wash*.09);
    if(cover<=.0001) return vec4(pow(max(wet,vec3(0)),vec3(1.0/2.2)),damp);

    // The river coordinates stretch the wind ripples along the current. Slow
    // wave packets have independent envelopes so swells never form a grid.
    vec2 p=vec2(metres.x,mix(region.riverOffset,metres.y,sea));
    dx.y-=(1.0-sea)*region.riverSlope*dx.x;
    dy.y-=(1.0-sea)*region.riverSlope*dy.x;
    vec2 drift=vec2(mix(1.27,.39,sea),mix(.07,.21,sea))*u_SurfaceTime;
    float packetA=surfaceNoiseGradient((p-drift*.55)*.048+vec2(-22,74.3)).x;
    float packetB=surfaceNoiseGradient((p-drift*.64)*.073+vec2(59.3,-18)).x;
    vec2 distorted=p+vec2(packetA,packetB)*mix(3.4,9.2,sea);
    vec3 waves=waterWave(distorted,dx,dy,vec2(.93,.368),mix(7.2,18.9,sea),
        mix(.056,.24,sea)*(.62+.68*smoothstep(-.42,.43,packetB)),mix(1.13,.83,sea),packetA*3.2);
    waves+=waterWave(distorted,dx,dy,vec2(.348,-.937),mix(4.4,10.7,sea),
        mix(.028,.127,sea)*(.32+.64*smoothstep(-.38,.44,packetA)),1.64,1.4+packetB*2.5);
    waves+=windRipples(distorted-drift,dx,dy,mat2(.92,.392,-.392,.92),
        mix(vec2(.24,.79),vec2(.49,.68),sea),mix(.123,.138,sea));
    waves+=windRipples(distorted-drift*1.62+vec2(27,-83),dx,dy,mat2(.81,-.586,.586,.81),
        mix(vec2(.52,1.37),vec2(.96,1.15),sea),mix(.062,.078,sea));
    float breakers=sea*(1.0-smoothstep(.8,5.1,depth));
    waves.xy+=region.inward*.061*breakers*cos(swashPhase)*smoothstep(-.42,.27,wash);
    waves.x-=(1.0-sea)*region.riverSlope*waves.y;
    if(u_Rain>.001) {
        float footprint=max(length(dx),length(dy));
        float rain=u_Rain*(1.-smoothstep(.074,.18,footprint));
        waves.xy+=rain*dropSlope(metres,footprint);
    }
    vec3 normal=normalize(vec3(-waves.xy,1));
    const vec3 view=vec3(-.579228,-.579228,.573576);
    float fresnel=.0204+.9796*pow(1.0-max(dot(normal,view),0.0),5.0);
    vec3 reflected=reflect(-view,normal);
    vec3 sky=ambient*mix(vec3(1.54,1.81,2.15),vec3(.63,1.08,1.62),smoothstep(.02,.94,reflected.z));
    float skyRipple=clamp(1.0+.33*dot(waves.xy,vec2(.8,-.6)),.86,1.14);

    // Real ripple photography supplies fine surface detail without imposing
    // the underlying tile boundaries on any of the wave or shore calculations.
    float photoScale=mix(9.5,13.4,sea);
    vec2 flow=distorted-drift+waves.xy*.83;
    vec3 ripplePhoto=scannedMaterialGrad(flow/photoScale,vec2(.5,0),0,dx/photoScale,dy/photoScale).rgb;
    float grain=dot(ripplePhoto,vec3(.2126,.7152,.0722));
    float textureContrast=clamp(.65+grain*1.47+.026*waves.z,.64,1.39);
    vec3 waterLight=ambient*1.74+direct*.51;
    vec3 absorption=mix(vec3(.94,.58,.42),vec3(1.22,.54,.32),sea);
    vec3 transmittance=exp(-absorption*column/max(.51,normal.z));
    vec3 riverScatter=mix(vec3(.015,.045,.048),vec3(.025,.069,.058),smoothstep(-.34,.34,bank+packetB*.49));
    vec3 seaScatter=mix(vec3(.006,.024,.049),vec3(.010,.037,.062),smoothstep(-.40,.40,packetA+bank*.44));
    vec3 scattering=mix(riverScatter,seaScatter,sea);
    vec3 underwater=(bottom*transmittance+scattering*(1.0-transmittance))*waterLight;
    float sunlight=pow(max(dot(reflected,normalize(u_WorldSun)),0.0),mix(72.0,38.0,sea));
    vec3 colour=underwater*textureContrast*(1.0-fresnel)+sky*fresnel*skyRipple+direct*sunlight*.39;
    // Foam is sparse away from the swash. Nonperiodic local phase and the
    // smaller eddies leave ragged clusters instead of evenly spaced dashes.
    float lace=surfaceNoiseGradient((metres-region.inward*u_SurfaceTime*.48)*.74+vec2(-86,14)).x;
    float patch=smoothstep(-.13,.37,.59*lace+.64*wash+.27*bank);
    float front=smoothstep(.45,.91,surge+.74*lace);
    float foam=breakers*front*patch*mix(.13,.47,1.0-smoothstep(.16,1.1,depth));
    foam+=(1.0-sea)*.062*(1.0-smoothstep(.22,1.45,depth))*patch*smoothstep(.25,.43,grain)*smoothstep(.0,.28,deposits.y);
    colour=mix(colour,vec3(.37,.44,.43)*waterLight,foam);
    float alpha=cover+damp*(1.0-cover);
    vec3 waterDisplay=pow(max(colour,vec3(0)),vec3(1.0/2.2));
    vec3 dampDisplay=pow(max(wet,vec3(0)),vec3(1.0/2.2));
    return vec4((waterDisplay*cover+dampDisplay*damp*(1.0-cover))/max(alpha,.0001),alpha);
}
vec4 buildingReflection() {
    vec2 dx=dFdx(v_Uv),dy=dFdy(v_Uv);
    vec4 ground=texture(u_GroundReflection,v_Position*.5+.5);
    if(ground.a<.01 || ground.r<.004) return vec4(0.0);
    vec2 span=v_ReflectionSpan*(u_Viewport.y*.5);
    float roughness=clamp(ground.g/ground.a,0.0,1.0);
    float ripple=clamp(ground.b/ground.a-.5,-.5,.5);
    float distanceFade=(1.0-smoothstep(7.0,76.0,span.x))*(1.0-smoothstep(.72,1.0,span.x/max(span.y,.01)));
    // A coarser sprite mip approximates the widening reflection lobe of a rough
    // surface. Only the offset uses the micro normal, keeping mip choice stable.
    vec2 warped=v_Uv+dx*ripple*mix(6.0,2.0,roughness);
    float filterWidth=exp2(.7+2.1*roughness+.4*smoothstep(0.0,70.0,span.x));
    int layer=v_TextureLayer-u_ReflectionLayerOffset;
    vec4 sampleColor=layer>=u_SpriteLayerOffset ?
        textureGrad(u_SpriteAssets,vec3(warped,float(layer-u_SpriteLayerOffset)),dx*filterWidth,dy*filterWidth) :
        textureGrad(u_PhotoAssets,vec3(warped,float(u_PhotoSlots[clamp(layer,0,52)])),dx*filterWidth,dy*filterWidth);
    vec3 tint=mix(vec3(.76,.85,.99),vec3(.91,.94,1.0),u_WorldSunStrength);
    vec3 color=sampleColor.rgb*v_Color.rgb*tint;
    return vec4(color,sampleColor.a*v_Color.a*distanceFade*ground.r);
}
void main()
{
    if(v_TextureLayer==-2) {
        float d=dot(v_Uv,v_Uv);
        if(d>=1.0) discard;
        float falloff=(1.0-d)*(1.0-d)/(1.0+5.0*d);
        FragColor=vec4(v_Color.rgb,v_Color.a*falloff);
    } else if(v_TextureLayer<0) FragColor=v_Color;
    else {
        // Scanned materials are continuous in world space, independent of tiles
        // and camera motion. Local UV is only used for boundary coverage.
        if(v_TextureLayer==0 || v_TextureLayer==1 || v_TextureLayer==17 || v_TextureLayer==50 || v_TextureLayer==51) {
            vec2 world=surfaceWorld();
            float scale=v_TextureLayer==1?2.8:v_TextureLayer==50?.5:v_TextureLayer==51?.4:2.0;
            bool structured=v_TextureLayer==50 && !(v_MaterialOrigin.x<.4 && v_MaterialOrigin.y>.4);
            if(v_TextureLayer==50 && v_MaterialOrigin.x>.4 && v_MaterialOrigin.y>.4) scale=.25;
            vec2 materialCoord=world/scale;
            vec4 material;
            if(structured) {
                // Preserve continuous mortar joints and timber grain; blending
                // randomly shifted photos would turn their joints into ghosts.
                vec2 mirrored=1.0-abs(fract(materialCoord*.5)*2.0-1.0);
                material=groundSample(v_MaterialOrigin+.008+mirrored*.484,v_TextureLayer,
                    dFdx(materialCoord)*.484,dFdy(materialCoord)*.484,v_MaterialOrigin);
            } else material=scannedMaterial(materialCoord,v_MaterialOrigin,v_TextureLayer);
            float broad=surfaceNoise(world/19.0)*0.08+surfaceNoise(world/6.0)*0.035;
            material.rgb*=0.96+broad;
            FragColor=material*v_Color;
        } else if(v_TextureLayer==4096) {
            vec4 background=texture(u_WorldBackground,v_Uv);
            // MSAA resolve of a transparent target is premultiplied coverage.
            FragColor=vec4(background.a>0.0001?background.rgb/background.a:vec3(0),background.a);
        } else if(v_TextureLayer>=u_ReflectionLayerOffset) {
            FragColor=buildingReflection();
        } else if(v_TextureLayer>=8192) {
            FragColor=texture(u_FutureProps,vec3(v_Uv,float(v_TextureLayer-8192)))*v_Color;
        } else if(v_TextureLayer>=3072) {
            float current=texture(u_PlayerAssets,vec3(v_Uv,float(v_TextureLayer-3072))).a;
            float next=texture(u_PlayerAssets,vec3(v_Uv,float(u_PlayerNextFrame))).a;
            FragColor=vec4(v_Color.rgb,mix(current,next,u_PlayerFrameBlend)*v_Color.a);
        } else if(v_TextureLayer==2050) {
            // Lane separators must not acquire holes from surface noise.
            FragColor=v_Color;
        } else if(v_TextureLayer==2048 || v_TextureLayer==2049 || v_TextureLayer==2051) {
            FragColor=waterSurface(surfaceWorld(),v_TextureLayer);
        } else if(v_TextureLayer==2052) {
            FragColor=coastalGround(surfaceWorld())*v_Color;
        } else if(v_TextureLayer==2053) {
            FragColor=landSurface(surfaceWorld())*v_Color;
        } else if(v_TextureLayer>=1024) {
            vec4 current=texture(u_PlayerAssets,vec3(v_Uv,float(v_TextureLayer-1024)));
            vec4 next=texture(u_PlayerAssets,vec3(v_Uv,float(u_PlayerNextFrame)));
            float a=mix(current.a,next.a,u_PlayerFrameBlend);
            vec3 premultiplied=mix(current.rgb*current.a,next.rgb*next.a,u_PlayerFrameBlend);
            vec3 fabric=a>0.0001?premultiplied/a:vec3(0.0);
            vec3 fill=mix(fabric,sqrt(max(fabric,vec3(0.0))),.32);
            FragColor=vec4(fill*max(v_Color.rgb,vec3(.45)),a*v_Color.a);
        } else {
            FragColor=(v_TextureLayer>=512?texture(u_AddressAssets,vec3(v_Uv,float(v_TextureLayer-512))):v_TextureLayer>=u_SpriteLayerOffset?texture(u_SpriteAssets,vec3(v_Uv,float(v_TextureLayer-u_SpriteLayerOffset))):texture(u_PhotoAssets,vec3(v_Uv,float(u_PhotoSlots[clamp(v_TextureLayer,0,52)]))))*v_Color;
            if(v_TextureLayer>=u_SpriteLayerOffset && v_TextureLayer<512) {
                vec3 c=FragColor.rgb;
                float leaf=smoothstep(.014,.109,c.g-max(c.r,c.b));
                c+=leaf*(u_Seasons.x*vec3(-.035,.023,-.024)+u_Seasons.y*vec3(.25,-.043,-.068));
                FragColor.rgb=mix(c,vec3(.66,.70,.72),u_Seasons.z*leaf*.55);
            }
        }
        if(v_TerrainMask!=0) {
            vec2 uv=fract(v_Uv*2.0);
            float distanceToEdge=1.0;
            if((v_TerrainMask&1)!=0) distanceToEdge=min(distanceToEdge,uv.y);
            if((v_TerrainMask&2)!=0) distanceToEdge=min(distanceToEdge,1.0-uv.x);
            if((v_TerrainMask&4)!=0) distanceToEdge=min(distanceToEdge,1.0-uv.y);
            if((v_TerrainMask&8)!=0) distanceToEdge=min(distanceToEdge,uv.x);
            float wobble=sin(uv.x*39.0+uv.y*23.0+
                v_TerrainSeed*26.0)*0.043;
            FragColor.a*=smoothstep(0.015,0.27,distanceToEdge+wobble);
        }
    }
    if(u_ActorDepth) {
        // Alpha coverage writes depth only where the player actually exists.
        // Shared coverage makes player/mesh visibility independent of draw order.
        const int pattern[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
        ivec2 cell=ivec2(gl_FragCoord.xy)%4;
        if(FragColor.a<=(float(pattern[cell.y*4+cell.x])+.5)/16.0)discard;
        FragColor.a=1.0;
    }
    if(FragColor.a<=0.0) discard;
    pickId=u_Pick;
}
