#version 330
in vec3 v_Normal;
in vec4 v_Color;
in vec3 v_Material;
in vec4 v_Shadow;
in vec3 v_World;
in vec4 v_Surface;
in vec4 v_EmissionOcclusion;
in float v_DrainageProximity;
flat in int v_PavingFinish;
uniform vec3 u_View;
uniform bool u_SurfaceResponse;
uniform bool u_MicroNormals;
uniform bool u_MaterialMaps;
uniform bool u_ToneMap;
uniform sampler2DArray u_NormalMaps;
uniform sampler2DArray u_RoughnessMaps;
in vec4 v_LampShadow[2];
uniform sampler2DArray u_Materials;
uniform sampler2D u_Shadow;
uniform bool u_Shadows;
uniform vec3 u_Sun;
uniform vec3 u_SunColor;
uniform vec3 u_Ambient;
uniform float u_SunStrength;
uniform float u_Wetness;
uniform vec3 u_Seasons;
uniform float u_Lamps;
uniform int u_LampCount;
uniform vec3 u_LampPositions[2];
uniform sampler2DArray u_LampShadow;
uniform bool u_GroundLighting;
uniform bool u_HasGroundLight;
uniform sampler2D u_GroundLight;
uniform vec4 u_GroundLightBounds;
uniform bool u_HasGroundPathLamps;
uniform sampler2D u_GroundPathLamps;
uniform vec4 u_GroundPathLampBounds;
layout(location=0) out vec4 FragColor;
layout(location=1) out vec4 GroundOptics;
// The four junction-pilot maps append to the original mapped layers; legacy
// reference colors 20/21 deliberately keep their previous surface behavior.
float mappedLayer(float material) {
    if(material>=16 && material<20) return material-16;
    if(material>=26 && material<30) return material-22;
    return -1;
}
float localOcclusion() {return clamp(v_EmissionOcclusion.w,0,1);}
bool junctionMaterial(float layer) {return layer>=26 && layer<30;}
vec3 groundVariation(vec2 p) {
    // Hash the four corners together. The cubic blend gives both a signed
    // value and an analytic gradient, without extra taps for the normal.
    uvec2 i=uvec2(ivec2(floor(p)));
    uvec4 h=((uvec4(i.x)+uvec4(0u,1u,0u,1u))*0x8da6b343u)^
        ((uvec4(i.y)+uvec4(0u,0u,1u,1u))*0xd8163841u);
    h=(h^(h>>16u))*0x7feb352du;
    h=(h^(h>>15u))*0x846ca68bu;
    h^=h>>16u;
    vec4 corner=vec4(h>>8u)*(1.0/16777216.0)-.5;
    vec2 f=fract(p),w=f*f*(3-2*f),d=6*f*(1-f);
    float bottom=mix(corner.x,corner.y,w.x),top=mix(corner.z,corner.w,w.x);
    return vec3(mix(bottom,top,w.y),mix(corner.y-corner.x,corner.w-corner.z,w.y)*d.x,(top-bottom)*d.y);
}
struct GroundFinish {
    vec2 drift;
    vec2 slope;
    float weather;
    float sediment;
    float wear;
    float polish;
    float grain;
};
GroundFinish sampleGroundFinish(int layer,vec2 uv,vec2 du,vec2 dv) {
    // The builder derives these UVs from world metres. Different axes and scales
    // keep finish changes independent of a road tile or a stone plate boundary.
    float metresPerRepeat=layer==26?4.0:2.0;
    vec2 metres=uv*metresPerRepeat;
    vec2 broad=mat2(.80,.60,-.60,.80)*metres;
    mat2 grains=mat2(.60,-.80,.80,.60);
    vec2 spacing=vec2(2.35,1.86);
    vec3 weather=groundVariation(broad*vec2(.034,.048)+vec2(4.7,16.2));
    // Surface deposits collect over several slabs and within local hollows.
    // A rotated, warped larger field avoids tracing the underlying city grid.
    vec2 worn=broad+vec2(weather.x,weather.y+weather.z)*3.4;
    float sediment=groundVariation(worn*vec2(.071,.116)+vec2(23.4,-17.1)).x;
    float wear=groundVariation(worn*vec2(.16,.103)+vec2(-7.3,22.4)).x;
    float polish=groundVariation(worn*vec2(.37,.24)+vec2(32.2,9.1)).x;
    vec3 grain=groundVariation((grains*metres)*spacing+vec2(92.3,-24.8));
    vec2 footprint=(abs(grains*du)+abs(grains*dv))*spacing*metresPerRepeat;
    float detail=1-smoothstep(.25,.86,max(footprint.x,footprint.y));
    vec2 slope=transpose(grains)*(grain.yz*spacing)*(layer==26?.019:.018)*detail;
    return GroundFinish(vec2(wear,polish)*.21,slope,weather.x,sediment,wear,polish,grain.x*detail);
}
float applyGroundFinish(int layer,GroundFinish f,inout vec3 color,inout float roughness) {
    // Rainwash catches finer sediment in shaded strips beside drains. Broad
    // dust deposits also build up away from the better-maintained access paths.
    float gutter=smoothstep(.52,.96,v_DrainageProximity);
    float wash=.58*f.sediment+.49*f.polish+.20*f.wear;
    float moisture=smoothstep(-.06,.32,wash+.13*gutter)*mix(.22,1.0,gutter);
    if(layer==26) {
        // Keep the traffic surface quiet enough that lane paint remains clear.
        float resurfacing=smoothstep(-.23,.23,.78*f.weather+.28*f.wear);
        float tone=.18*f.wear+.08*f.polish+.25*f.grain;
        color*=mix(vec3(.82,.85,.84),vec3(1.11,1.07,1.00),resurfacing)*(1+tone);
        color*=mix(vec3(1),vec3(.60,.66,.73),moisture*.85);
        roughness=clamp(roughness+.12*f.wear-.22*f.polish+.10*f.grain,.40,.85);
        roughness=mix(roughness,.26,moisture*.74);
    } else {
        float finish=dot(v_Color.rgb,vec3(.2126,.7152,.0722));
        float exposed=1-smoothstep(.59,.79,finish);
        float deposits=smoothstep(-.14,.29,.74*f.weather+.71*f.sediment+.26*f.wear);
        float earth=smoothstep(-.10,.32,.78*f.sediment+.33*f.wear+.24*f.weather);
        float grit=smoothstep(.13,.39,f.grain+.23*f.wear)*mix(.14,.46,exposed);
        vec3 stone=mix(vec3(.93,.97,1.00),vec3(1.09,1.02,.93),deposits);
        vec3 dust=mix(vec3(.73,.73,.68),vec3(.82,.74,.60),earth);
        float coverage=exposed*(.12+.31*earth)+.09*earth;
        color*=mix(vec3(1),stone,mix(.30,1.0,exposed));
        color*=mix(vec3(1),dust,coverage);
        color*=mix(vec3(1),vec3(.56,.63,.68),moisture*.66)*(1-.29*grit);
        roughness=clamp(roughness+.22*coverage+.08*f.grain-.12*f.polish,.46,.92);
        roughness=mix(roughness,.36,moisture*.58);
    }
    return moisture;
}
// These values select the courtyard stone finishes in BackgroundAppearance.h.
const int flamedStone=1,basaltStone=2,graphiteStone=3;
struct PavingWeather {
    vec2 drift;
    vec2 slope;
    float mineral;
    float grain;
    float grit;
    float damp;
};
PavingWeather samplePavingWeather(vec2 uv,vec2 du,vec2 dv) {
    // The stone looks all repeat over 2 m. Sample in world metres so the
    // aggregate and runoff continue across mesh seams and camera rebases.
    const mat2 rotation=mat2(.94,.342,-.342,.94);
    vec2 metres=rotation*(uv*2.0);
    vec3 mineral=groundVariation(metres*vec2(.38,.29)+vec2(8.4,-5.2));
    vec2 bend=metres+mineral.yz*.49;
    vec2 aggregateScale=vec2(1.92,2.76),gritScale=vec2(5.30,7.40);
    vec3 aggregate=groundVariation(bend*aggregateScale+vec2(-24.0,19.3));
    vec3 grit=groundVariation(bend*gritScale+vec2(21.0,6.5));
    vec2 footprint=(abs(rotation*du)+abs(rotation*dv))*2.0;
    float keepAggregate=1-smoothstep(.29,.85,max(footprint.x*aggregateScale.x,footprint.y*aggregateScale.y));
    float keepGrit=1-smoothstep(.28,.88,max(footprint.x*gritScale.x,footprint.y*gritScale.y));
    float relief=v_PavingFinish==flamedStone?.029:v_PavingFinish==basaltStone?.014:.022;
    vec2 slope=transpose(rotation)*(aggregate.yz*aggregateScale*keepAggregate+
        grit.yz*gritScale*keepGrit*.18)*relief;
    float runoff=groundVariation(bend*vec2(.57,.15)+vec2(9.0,58.7)).x;
    float edge=smoothstep(.30,.88,v_DrainageProximity);
    float damp=smoothstep(.12,.44,.71*runoff+.37*mineral.x+.23*edge)*mix(.19,.91,edge);
    return PavingWeather(mineral.yz*.24,slope,mineral.x,aggregate.x*keepAggregate,grit.x*keepGrit,damp);
}
float applyPavingWeather(PavingWeather w,inout vec3 color,inout float roughness) {
    float pockets=smoothstep(.03,.35,-w.grain);
    float paleFlecks=smoothstep(.06,.33,w.grit+.33*w.grain);
    float streaks=smoothstep(-.23,.26,w.mineral+.29*w.grain);
    float damp=w.damp;
    if(v_PavingFinish==flamedStone) {
        // The fractured face keeps its mineral grains matte. Dirt settles in
        // the sharper pits first, while the high grains keep a dry pale finish.
        color*=mix(vec3(.89,.91,.92),vec3(1.10,1.08,1.03),streaks)*(1-.22*pockets+.16*paleFlecks);
        roughness+=.10*pockets+.05*w.grain;
        damp*=.65;
    } else if(v_PavingFinish==basaltStone) {
        float vesicles=smoothstep(.08,.34,-w.grit-.51*w.grain);
        color*=mix(vec3(.80,.85,.90),vec3(1.09,1.07,1.05),streaks)*(1-.25*vesicles+.11*w.grain);
        roughness+=.095*vesicles-.07*streaks;
    } else if(v_PavingFinish==graphiteStone) {
        color*=mix(vec3(.79,.83,.84),vec3(1.12,1.08,1.02),streaks)*(1-.28*pockets+.13*paleFlecks);
        roughness+=.12*pockets-.09*streaks;
    } else {
        // The broad granite paving stays quieter than the continuous route
        // and has irregular feldspar grains across the larger slabs.
        color*=mix(vec3(.83,.86,.88),vec3(1.08,1.05,1.01),streaks)*(1-.16*pockets+.15*paleFlecks+.14*w.grain);
        roughness+=.06*pockets+.07*w.grain;
        damp*=.60;
    }
    color*=mix(vec3(1),vec3(.57,.65,.69),damp*.71);
    roughness=mix(clamp(roughness,.58,.95),v_PavingFinish==graphiteStone?.39:.48,damp*.74);
    return damp;
}
// GGX direct light. Local baked vertex occlusion darkens ambient fully and the
// diffuse term mildly as a contact approximation; it never tints emission.
vec3 response(vec3 base,vec3 n,vec3 l,float roughness) {
    float nl=max(dot(n,l),0);
    float diffuseOcclusion=mix(junctionMaterial(v_Material.z)?.66:.75,1.0,localOcclusion());
    if(!u_SurfaceResponse) return base*nl*diffuseOcclusion;
    vec3 view=normalize(u_View),halfVector=view+l;
    if(dot(halfVector,halfVector)<.00001) return base*nl*diffuseOcclusion;
    vec3 h=normalize(halfVector);
    float nv=max(dot(n,view),.001),nh=max(dot(n,h),0),vh=max(dot(view,h),0);
    float rough=clamp(roughness,.08,1),a=rough*rough,a2=a*a;
    float denom=nh*nh*(a2-1)+1;
    float distribution=a2/(3.14159265*denom*denom);
    float k=(rough+1)*(rough+1)/8;
    float geometry=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    vec3 f0=mix(vec3(.04),base,v_Surface.w);
    vec3 fresnel=f0+(1-f0)*pow(1-vh,5);
    // Preserve the legacy diffuse brightness convention: irradiance is scaled by pi.
    return ((1-fresnel)*(1-v_Surface.w)*base*diffuseOcclusion+3.14159265*distribution*geometry*fresnel/max(4*nv*nl,.001))*nl;
}
vec3 surfaceNormal(vec3 n,vec2 uv,vec2 du,vec2 dv,vec2 groundSlope) {
    if(!u_SurfaceResponse || !u_MicroNormals || v_Surface.y<=0) return n;
    float mapLayer=mappedLayer(v_Material.z);
    if(mapLayer>=0) {
        if(!u_MaterialMaps) return n;
        vec3 mapped=textureGrad(u_NormalMaps,vec3(uv,mapLayer),du,dv).rgb*2-1;
        mapped=normalize(vec3((mapped.xy-groundSlope*smoothstep(.25,.75,n.z))*v_Surface.y,max(mapped.z,.05)));
        vec3 dx=dFdx(v_World),dy=dFdy(v_World);
        float determinant=du.x*dv.y-du.y*dv.x;
        if(abs(determinant)<.0000001) return n;
        vec3 t=normalize((dx*dv.y-dy*du.y)/determinant);
        t=normalize(t-n*dot(t,n));
        vec3 b=normalize(cross(n,t));
        if(dot(b,(dy*du.x-dx*dv.x)/determinant)<0) b=-b;
        return normalize(t*mapped.x+b*mapped.y+n*mapped.z);
    }
    // World-metre analytic test detail, independent of RGB pixels and camera movement.
    vec2 phase=v_World.xy*(6.2831853/v_Surface.z);
    vec2 attenuation=1-smoothstep(vec2(.6),vec2(3.14),fwidth(phase));
    vec2 gradient=vec2(cos(phase.x)*sin(phase.y),sin(phase.x)*cos(phase.y))*attenuation;
    vec3 axis=abs(n.x)>.9?vec3(0,1,0):vec3(1,0,0);
    vec3 tangent=normalize(axis-n*dot(axis,n)),bitangent=normalize(cross(n,tangent));
    return normalize(n-v_Surface.y*(tangent*gradient.x+bitangent*gradient.y));
}
vec3 streetSkyResponse(vec3 base,vec3 normal,float roughness,float moisture) {
    if(!u_SurfaceResponse || !junctionMaterial(v_Material.z)) return vec3(0);
    vec3 view=normalize(u_View),reflected=reflect(-view,normal);
    float rough=clamp(roughness,.08,1);
    // Metallic trim reads the bright horizon against shaded gutter faces. Rough
    // aggregate averages the sky and horizon while retaining a dry satin finish.
    float skyWeight=smoothstep(-.12-.46*rough,.24+.47*rough,reflected.z);
    float horizon=1-smoothstep(0,.58+.38*rough,abs(reflected.z-.16));
    vec3 ground=u_Ambient*vec3(.20,.18,.17);
    vec3 sky=u_Ambient*mix(vec3(.72,.83,1.05),vec3(1.41,1.30,1.14),horizon);
    // Integrate a wide sky lobe. Wet aggregate and semi-polished stone catch
    // broad daylight before any detailed reflection is projected on the floor.
    float brightSky=pow(max(dot(reflected,normalize(u_Sun)),0),mix(7.0,1.5,rough));
    sky+=u_SunColor*u_SunStrength*brightSky*.24;
    vec3 environment=mix(ground,sky,skyWeight);
    vec3 f0=mix(vec3(.04),base,v_Surface.w);
    float nv=clamp(dot(normal,view),0,1);
    vec3 fresnel=f0+(max(vec3(1-rough),f0)-f0)*pow(1-nv,5);
    float gloss=mix(.88,.37,rough)*mix(1,1.28,v_Surface.w);
    return environment*fresnel*gloss*(1+1.15*moisture)*localOcclusion();
}
vec4 surroundings() {
    if(!u_HasGroundLight || !junctionMaterial(v_Material.z)) return vec4(0);
    vec2 uv=(v_World.xy-u_GroundLightBounds.xy)/u_GroundLightBounds.zw;
    return texture(u_GroundLight,uv);
}
vec3 pathLampResponse(vec3 base,vec3 normal,float roughness) {
    if(!u_HasGroundPathLamps || !junctionMaterial(v_Material.z)) return vec3(0);
    vec2 uv=(v_World.xy-u_GroundPathLampBounds.xy)/u_GroundPathLampBounds.zw;
    if(any(lessThan(uv,vec2(0))) || any(greaterThan(uv,vec2(1)))) return vec3(0);
    float profile=texture(u_GroundPathLamps,uv).r;
    // The stair light reaches the adjacent stone, but only a little of its
    // light crosses the road edge. A rough surface retains the diffuse wash.
    float surface=v_Material.z==26?.15:v_Material.z==27?1.0:.65;
    float intensity=profile*surface*(.17+.90*u_Lamps)*mix(.68,1.0,max(normal.z,0));
    const vec3 warm=vec3(1.0,.66,.37);
    vec3 diffuse=base*warm;
    float sheen=.15*profile*(1-roughness)*(1-roughness);
    return intensity*(diffuse+warm*sheen)*mix(.72,1.0,localOcclusion());
}
vec4 opticalSurface(vec3 normal,vec3 geometric,float roughness,float moisture) {
    if(!u_GroundLighting || !junctionMaterial(v_Material.z) || geometric.z<.80) return vec4(0);
    float fresnel=pow(1-clamp(dot(normal,normalize(u_View)),0,1),5);
    float materialStrength=v_Material.z==26 ? .095+.45*moisture :
        v_PavingFinish>0 ? .11+.31*moisture :
        v_Material.z==27 ? .20+.40*moisture : mix(.046,.18,v_Surface.w);
    float reflectivity=materialStrength*(1-.56*roughness)*(1+2*fresnel)*localOcclusion();
    float deflection=clamp(.5+.78*dot(normal,vec3(.7071068,-.7071068,0)),0,1);
    return vec4(reflectivity,roughness,deflection,1);
}
void main() {
    vec3 geometricNormal=normalize(v_Normal),sun=normalize(u_Sun);
    vec3 color=v_Color.rgb;
    float roughness=v_Surface.x,moisture=0;
    vec2 uv=v_Material.xy,du=dFdx(uv),dv=dFdy(uv),groundSlope=vec2(0);
    if(v_Material.z>=0) {
        int cell=int(v_Material.z+.01);
        bool continuousGround=cell==26 || cell==27;
        bool courtyardStone=cell==27 && v_PavingFinish>0;
        GroundFinish finish;
        PavingWeather paving;
        if(courtyardStone) {
            paving=samplePavingWeather(uv,du,dv);
            uv+=paving.drift;
            groundSlope=paving.slope;
        } else if(continuousGround) {
            finish=sampleGroundFinish(cell,uv,du,dv);
            // Drift is a small, gradual offset; the original derivatives still
            // describe the face tangent and the dominant texture footprint.
            uv+=finish.drift;
            groundSlope=finish.slope;
        }
        if(cell<16) uv=.016+(1-abs(fract(uv*.5)*2-1))*.968;
        // One whole material per layer. No quadrant UVs or neighboring-cell mipmaps.
        color*=textureGrad(u_Materials,vec3(uv,float(cell)),du,dv).rgb;
        float mapLayer=mappedLayer(float(cell));
        if(mapLayer>=0 && u_MaterialMaps) {
            float mappedRoughness=textureGrad(u_RoughnessMaps,vec3(uv,mapLayer),du,dv).r;
            roughness=mapLayer>=4 ? mix(mappedRoughness,roughness,.66) : mappedRoughness;
        }
        if(courtyardStone) moisture=applyPavingWeather(paving,color,roughness);
        else if(continuousGround) moisture=applyGroundFinish(cell,finish,color,roughness);
    }
    float green=smoothstep(.008,.09,color.g-max(color.r,color.b));
    color*=vec3(1.)+green*(u_Seasons.x*vec3(-.18,.15,-.08)+u_Seasons.y*vec3(.62,-.15,-.36));
    float frost=u_Seasons.z*smoothstep(.79,.99,geometricNormal.z)*(.12+.32*moisture);
    color=mix(color,color*.48+vec3(.52,.58,.65),frost);
    // Rain settles on upward-facing ground. Preserve the baked variation in
    // paving and let the existing sky, path lamps and reflected light respond.
    if(u_Wetness>0. && geometricNormal.z>.62) {
        float wet=u_Wetness*smoothstep(.62,.96,geometricNormal.z);
        moisture=mix(moisture,1.,wet*.7);
        roughness=mix(roughness,.29,wet*.64);
        color*=mix(vec3(1.),vec3(.79,.83,.88),wet);
    }
    vec3 normal=surfaceNormal(geometricNormal,uv,du,dv,groundSlope);
    vec3 shadowCoord=v_Shadow.xyz*.5+.5;
    float visibility=1;
    if(u_Shadows && u_SunStrength>0 && all(greaterThan(shadowCoord,vec3(0))) && all(lessThan(shadowCoord,vec3(1)))) {
        float bias=max(.00045,.0013*(1-max(dot(geometricNormal,sun),0)));
        vec2 texel=1.0/vec2(textureSize(u_Shadow,0));
        visibility=0;
        for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++)
            visibility+=shadowCoord.z-bias<=texture(u_Shadow,shadowCoord.xy+vec2(x,y)*texel).r?1:0;
        visibility/=9;
    }
    float ambientDiffuse=junctionMaterial(v_Material.z)&&u_SurfaceResponse?1-.62*v_Surface.w:1;
    vec4 localLight=surroundings();
    float contact=localLight.r;
    if(junctionMaterial(v_Material.z)) {
        float drainShade=smoothstep(.78,1.0,v_DrainageProximity)*(.09+.09*moisture);
        contact+=drainShade*(1-contact);
    }
    float skyVisibility=1-.82*contact;
    vec3 facadeBounce=localLight.gba*(u_Ambient*.44+u_SunColor*u_SunStrength*.36);
    float curbReturn=smoothstep(.72,1.0,v_DrainageProximity);
    vec3 pavedBounce=vec3(.047,.037,.026)*u_SunStrength*curbReturn*skyVisibility;
    vec3 lit=color*(u_Ambient*skyVisibility+facadeBounce+pavedBounce)*localOcclusion()*ambientDiffuse+
        streetSkyResponse(color,normal,roughness,moisture)*(1-.48*contact)+
        response(color,normal,sun,roughness)*u_SunColor*u_SunStrength*visibility*(1-.33*contact)+
        pathLampResponse(color,normal,roughness);
    for(int i=0;i<u_LampCount;i++) {
        vec3 toLamp=u_LampPositions[i]-v_World;
        float distance=length(toLamp);
        vec3 direction=toLamp/max(distance,.01);
        float cone=smoothstep(.5,.72,direction.z);
        float lampVisibility=1;
        vec3 coord=v_LampShadow[i].xyz/v_LampShadow[i].w*.5+.5;
        if(u_Shadows && v_LampShadow[i].w>0 && all(greaterThan(coord,vec3(0))) && all(lessThan(coord,vec3(1)))) {
            vec2 texel=1.0/vec2(textureSize(u_LampShadow,0).xy);lampVisibility=0;
            for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++)
                lampVisibility+=coord.z-.002<=texture(u_LampShadow,vec3(coord.xy+vec2(x,y)*texel,float(i))).r?1:0;
            lampVisibility/=9;
        }
        lit+=response(color,normal,direction,roughness)*vec3(1,.67,.32)*u_Lamps*5.0*cone*lampVisibility/
            (1+.12*distance+.045*distance*distance);
    }
    color=lit+max(v_EmissionOcclusion.rgb,vec3(0));
    if(v_Material.z< -2.5) color+=vec3(1,.67,.32)*u_Lamps*1.2;
    if(u_ToneMap) color=1-exp(-max(color,vec3(0))*.85);
    // The world overlay resolves onto a transparent target. Keep partial
    // shoulder coverage premultiplied through resolve as well as sampling.
    float coverage=clamp(v_Color.a,0,1);
    FragColor=vec4(pow(max(color,vec3(0)),vec3(1.0/2.2))*coverage,coverage);
    GroundOptics=opticalSurface(normal,geometricNormal,roughness,moisture)*coverage;
}
