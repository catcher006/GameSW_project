#version 330
in vec3 v_Normal;
in vec4 v_Color;
in vec3 v_Position;
in vec3 v_LocalPosition;
in vec3 v_LocalNormal;
in vec3 v_PosedLocalPosition;
in vec2 v_Uv;
in float v_Ao;
flat in int v_PartMaterial;
layout(std140) uniform BuildingMaterials {
    vec4 u_Material[256*3];
};
#ifndef OPAQUE_LIVING_BUILDING
uniform samplerBuffer u_PartOpacity;
uniform bool u_SkipPartOpacity;
#endif
uniform sampler2DArray u_BaseColor;
uniform sampler2DArray u_Surface;
uniform sampler2D u_ModelBaseColor;
uniform sampler2D u_GroundColor;
uniform bool u_HasGroundColor;
uniform vec2 u_Origin;
uniform vec2 u_Viewport;
uniform float u_PixelsPerMetre;
uniform vec4 u_TextureMean[9];
uniform vec2 u_Facing;
uniform vec3 u_Sun;
uniform vec3 u_Tint;
uniform vec3 u_Room;
uniform sampler2D u_RoomMap;

float wearHash(vec2 p) {
    vec3 q=fract(vec3(p.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float wearNoise(vec2 p) {
    vec2 cell=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    return mix(mix(wearHash(cell),wearHash(cell+vec2(1,0)),f.x),
               mix(wearHash(cell+vec2(0,1)),wearHash(cell+vec2(1,1)),f.x),f.y);
}
uniform float u_SunStrength;
uniform vec3 u_SunColor;
uniform vec3 u_Ambient;
uniform vec3 u_SiteLife;
uniform bool u_SurfaceEffects;
uniform float u_Time;
uniform sampler2DShadow u_SunShadow;
uniform bool u_HasSunShadow;
uniform mat4 u_LightFromLocal;
uniform vec2 u_ShadowTexel;
uniform float u_ShadowBias;
layout(location=0) out vec4 fragColor;
flat in uint v_Target;
layout(location=1) out uint pickId;
const float PI=3.14159265359;
vec3 rotateModel(vec3 p) {
    return vec3(-u_Facing.y*p.x-u_Facing.x*p.y,u_Facing.x*p.x-u_Facing.y*p.y,p.z);
}
vec3 decodeNormal(vec2 encoded,float strength) {
    vec2 xy=encoded*2.0-1.0;
    return normalize(vec3(xy*strength,sqrt(max(.001,1.0-dot(xy,xy)))));
}
mat3 uvFrame(vec3 normal) {
    vec3 dp1=dFdx(v_Position),dp2=dFdy(v_Position);
    vec2 duv1=dFdx(v_Uv),duv2=dFdy(v_Uv);
    vec3 dp2perp=cross(dp2,normal),dp1perp=cross(normal,dp1);
    vec3 tangent=dp2perp*duv1.x+dp1perp*duv2.x;
    vec3 bitangent=dp2perp*duv1.y+dp1perp*duv2.y;
    float scale=inversesqrt(max(max(dot(tangent,tangent),dot(bitangent,bitangent)),1e-12));
    return mat3(tangent*scale,bitangent*scale,normal);
}
void sampleMaterial(int layer,vec4 properties,bool uvMapped,inout vec3 normal,out vec3 color,out vec2 roughAo) {
    if(uvMapped) {
        // UV0 is already scaled by the author to match the GLB material.
        color=texture(u_BaseColor,vec3(v_Uv,layer)).rgb;
        vec4 surface=texture(u_Surface,vec3(v_Uv,layer));
        roughAo=surface.ba;
        normal=normalize(uvFrame(normal)*decodeNormal(surface.rg,properties.z));
    } else {
        vec3 n=normalize(gl_FrontFacing?v_LocalNormal:-v_LocalNormal);
        vec3 weights=pow(abs(n),vec3(4));weights/=max(dot(weights,vec3(1)),.0001);
        vec3 p=v_LocalPosition*properties.w;
        vec3 signs=sign(n);
        vec3 cx=vec3(p.y*signs.x,p.z,layer),cy=vec3(-p.x*signs.y,p.z,layer),cz=vec3(p.x*signs.z,p.y,layer);
        color=texture(u_BaseColor,cx).rgb*weights.x+texture(u_BaseColor,cy).rgb*weights.y+texture(u_BaseColor,cz).rgb*weights.z;
        vec4 sx=texture(u_Surface,cx),sy=texture(u_Surface,cy),sz=texture(u_Surface,cz);
        roughAo=(sx*weights.x+sy*weights.y+sz*weights.z).ba;
        vec3 nx=decodeNormal(sx.rg,properties.z),ny=decodeNormal(sy.rg,properties.z),nz=decodeNormal(sz.rg,properties.z);
        vec3 mapped=vec3(nx.z*signs.x,nx.x*signs.x,nx.y)*weights.x+
            vec3(-ny.x*signs.y,ny.z*signs.y,ny.y)*weights.y+vec3(nz.x*signs.z,nz.y,nz.z*signs.z)*weights.z;
        normal=normalize(rotateModel(mapped));
    }
}
vec3 fresnel(float cosine,vec3 f0) {return f0+(1.0-f0)*pow(clamp(1.0-cosine,0.0,1.0),5.0);}
float waveFilter(float phase) {
    // Filter the analytic normal, not the source geometry. Small waves fade
    // before their projected wavelength becomes a subpixel shimmer.
    vec2 footprint=vec2(dFdx(phase),dFdy(phase));
    return exp(-.5*dot(footprint,footprint));
}
vec3 waterNormal(vec3 normal) {
    if(normal.z<.6 || abs(v_LocalNormal.z)<.7)return normal;
    const vec2 k0=vec2(4.1,1.8),k1=vec2(-2.6,6.8);
    const vec2 k2=vec2(11.9,-7.7),k3=vec2(19.7,13.1);
    float p0=dot(v_LocalPosition.xy,k0)+u_Time*1.25;
    float p1=dot(v_LocalPosition.xy,k1)-u_Time*1.72;
    float p2=dot(v_LocalPosition.xy,k2)+u_Time*2.7;
    float p3=dot(v_LocalPosition.xy,k3)+u_Time*3.6;
    vec2 slope=k0*(.004*cos(p0)*waveFilter(p0))+k1*(.0028*cos(p1)*waveFilter(p1))+
        k2*(.00085*cos(p2)*waveFilter(p2))+k3*(.00035*cos(p3)*waveFilter(p3));
    return normalize(rotateModel(vec3(-slope,1.0)));
}
float sunVisibility(vec3 normal,vec3 light) {
    if(!u_HasSunShadow)return 1.0;
    vec4 clip=u_LightFromLocal*vec4(v_PosedLocalPosition,1.0);
    if(clip.w<=0.0)return 1.0;
    vec3 coordinate=clip.xyz/clip.w*.5+.5;
    if(coordinate.z<=0.0 || coordinate.z>=1.0 ||
       any(lessThanEqual(coordinate.xy,vec2(0))) || any(greaterThanEqual(coordinate.xy,vec2(1))))return 1.0;
    float bias=u_ShadowBias*(1.0+2.0*(1.0-clamp(dot(normal,light),0.0,1.0)));
    float visible=0.0;
    // A tent-filtered 3x3 kernel uses the same local depth map for all parts.
    // Outside-map taps remain lit; an adjacent parcel never enters this map.
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x) {
        float weight=float((x==0?2:1)*(y==0?2:1));
        vec2 uv=coordinate.xy+vec2(x,y)*u_ShadowTexel;
        float tap=1.0;
        if(all(greaterThan(uv,vec2(0))) && all(lessThan(uv,vec2(1))))
            tap=texture(u_SunShadow,vec3(uv,coordinate.z-bias));
        visible+=tap*weight;
    }
    return visible/16.0;
}
vec3 skyRadiance(vec3 direction,float roughness) {
    float sky=smoothstep(-.18,.55,direction.z);
    vec3 horizon=vec3(.56,.62,.68),zenith=vec3(.27,.41,.63),ground=vec3(.20,.18,.15);
    vec3 hemisphere=mix(horizon,zenith,clamp(direction.z,0.0,1.0));
    if(u_SurfaceEffects) {
        // A restrained broad sky variation gives smooth panes a reflected
        // environment. No sun disk is added: GGX below already carries it.
        float cloudField=sin(direction.x*4.3+direction.y*1.1)*.55+
            sin(direction.y*6.1-direction.x*2.0+1.7)*.30;
        float clouds=smoothstep(.30,.70,cloudField)*smoothstep(.02,.28,direction.z);
        hemisphere=mix(hemisphere,vec3(.66,.69,.72),clouds*.32*(1.0-smoothstep(.12,.75,roughness)));
    }
    vec3 environment=mix(ground,hemisphere,sky);
    // A broad analytic sky reflection remains stable when no HDR probe exists.
    // Rough surfaces integrate toward the average hemisphere radiance.
    environment=mix(environment,vec3(.39,.43,.48),roughness*roughness);
    return environment*clamp(u_Ambient/vec3(.30,.34,.39),vec3(.05),vec3(2));
}
void main() {
    pickId=v_Target;
    int m=(v_PartMaterial>>16)*3;
    vec4 properties=u_Material[m],detail=u_Material[m+1],mapping=u_Material[m+2];
#ifndef OPAQUE_LIVING_BUILDING
    float opacity=v_Color.a;
    if(!u_SkipPartOpacity) opacity*=texelFetch(u_PartOpacity,v_PartMaterial&65535).r;
    // Coverage retains shared mesh/player depth for individually hidden parts.
    if(opacity<=31.0/32.0) {
        const int pattern[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
        ivec2 cell=ivec2(gl_FragCoord.xy)%4;
        float threshold=(float(pattern[cell.y*4+cell.x])+.5)/16.0;
        // Very clear authored glazing uses a fixed dispersed sample pattern;
        // the repeated 4x4 cutaway grid would otherwise resemble wire mesh.
        if(mapping.z>.5 && v_Color.a<.5)
            threshold=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
        if(opacity<=threshold) discard;
    }
#endif
    vec3 normal=normalize(gl_FrontFacing?v_Normal:-v_Normal);
    vec3 geometricNormal=normal;
    // The renderer derives w only from the exact authored water material name.
    // Source flags, vertex colors, alpha and part identities remain unchanged.
    bool water=mapping.w>.5 && u_SurfaceEffects;
    bool glass=mapping.z>.5 && !water;
    if(water)normal=waterNormal(normal);
    else if(glass && u_SurfaceEffects) {
        // Millimetre-scale plate-glass bowing changes reflections smoothly;
        // it does not paint artificial opaque patterns over the window.
        vec3 warp=vec3(sin(v_LocalPosition.x*1.7+v_LocalPosition.z*.31),
            sin(v_LocalPosition.y*1.9-v_LocalPosition.z*.27),sin(v_LocalPosition.z*1.6+v_LocalPosition.x*.23));
        warp=rotateModel(warp);
        normal=normalize(normal+(warp-normal*dot(warp,normal))*.006);
    }
    vec3 albedo=v_Color.rgb;
    float roughness=properties.x,metallic=properties.y;
    float ao=clamp(v_Ao,0.0,1.0);
    int layer=int(mapping.x+.5);
    if(layer==9) {
        // Model-specific UV texture contains the authored color, unlike the
        // shared material families that modulate a mean vertex color.
        albedo*=texture(u_ModelBaseColor,v_Uv).rgb;
    } else if(layer>0) {
        vec3 textureColor;vec2 surface;sampleMaterial(layer,properties,mapping.y>.5,normal,textureColor,surface);
        // Vertex color is the target mean linear albedo, preserving the PDF
        // palette while importing photographed variation at physical scale.
        albedo*=mix(vec3(1),textureColor/max(u_TextureMean[layer].rgb,vec3(.015)),detail.x);
        roughness+=(surface.x-u_TextureMean[layer].a)*detail.x;
        ao*=mix(1.0,surface.y,detail.z);
    }
    albedo=clamp(albedo,vec3(.001),vec3(.98));
    float baseDirt=exp(-max(v_LocalPosition.z,0.0)*1.5)*(1.0-normal.z*.5)*detail.y;
    albedo*=1.0-baseDirt*.18;
    roughness=clamp(roughness+baseDirt*.08,.045,1.0);
    // Suppress shimmering highlights on subpixel bevels and normal detail.
    vec3 dx=dFdx(normal),dy=dFdy(normal);
    roughness=clamp(sqrt(roughness*roughness+min(.2,.25*(dot(dx,dx)+dot(dy,dy)))),.045,1.0);
    vec3 view=vec3(-.57922796534,-.57922796534,.57357643635);
    vec3 light=normalize(u_Sun),halfway=normalize(view+light);
    float nv=max(dot(normal,view),.001),nl=max(dot(normal,light),0.0),nh=max(dot(normal,halfway),0.0),vh=max(dot(view,halfway),0.0);
    if(water) {
        // The closed authored basin remains opaque. This is body-color
        // absorption, not a fabricated depth buffer or transparent sorting.
        albedo*=exp(-vec3(.32,.075,.035)/max(nv,.25));
        metallic=0.0;
    }
    vec3 f0=mix(vec3(.08*detail.w),albedo,metallic);
    if(water)f0=vec3(.02037); // IOR 1.333, separate from plate glass and metal.
    vec3 f=fresnel(vh,f0);
    float alpha=roughness*roughness,alpha2=alpha*alpha;
    float denominator=nh*nh*(alpha2-1.0)+1.0;
    float distribution=alpha2/max(PI*denominator*denominator,.00001);
    float k=(roughness+1.0)*(roughness+1.0)/8.0;
    float geometry=nv/(nv*(1.0-k)+k)*nl/(nl*(1.0-k)+k);
    vec3 specular=f*distribution*geometry/max(4.0*nv*nl,.001);
    vec3 diffuse=(1.0-f)*(1.0-metallic)*albedo/PI;
    if(glass)diffuse*=.035;
    if(water)diffuse*=.55;
    vec3 direct=(diffuse+specular)*nl*u_SunColor*max(u_SunStrength,0.0)*2.5;
    if(nl>0.0)direct*=sunVisibility(geometricNormal,light);
    vec3 reflected=reflect(-view,normal),environment=skyRadiance(reflected,roughness);
    if(glass && u_HasGroundColor && reflected.z<-.05) {
        // A vertical pane viewed by this orthographic camera reflects nearby
        // ground. Reproject that real ground hit into the existing background
        // image rather than giving every parallel pane one uniform sky color.
        vec3 hit=v_Position+reflected*max(0.0,-v_Position.z/reflected.z);
        vec2 projected=u_Origin+vec2(dot(hit,vec3(.70710678118,-.70710678118,0)),
            dot(hit,vec3(.40557978767,.40557978767,.81915204429)))*u_PixelsPerMetre;
        vec2 uv=projected/u_Viewport+.5;
        if(all(greaterThan(uv,vec2(.002))) && all(lessThan(uv,vec2(.998)))) {
            vec4 ground=texture(u_GroundColor,uv);
            if(ground.a>.05) {
                vec3 color=pow(max(ground.rgb/ground.a,vec3(0)),vec3(2.2));
                environment=mix(environment,color,clamp(ground.a*(1.0-roughness*roughness),0.0,1.0));
            }
        }
    }
    vec3 envF=f0+(max(vec3(1.0-roughness),f0)-f0)*pow(1.0-nv,5.0);
    // Diffuse sky/ground illumination is independent of the direct sun and
    // does not acquire a hard shadow. Metals retain their environment lobe.
    vec3 diffuseEnvironment=mix(vec3(.13,.12,.105),vec3(.34,.40,.48),normal.z*.5+.5);
    vec3 ambientDiffuse=albedo*(1.0-metallic)*diffuseEnvironment;
    ambientDiffuse*=clamp(u_Ambient/vec3(.30,.34,.39),vec3(.05),vec3(2));
    if(glass)ambientDiffuse*=.05;
    if(water)ambientDiffuse*=.55;
    vec3 ambient=ambientDiffuse*ao+environment*envF*mix(1.0,ao,.55);
    // Clear panes already encode their small reflected fraction as coverage.
    // Attenuating those covered samples by Fresnel a second time would create
    // conspicuous dark holes rather than sparse environment reflections.
    if(glass && v_Color.a<.5)ambient=environment*mix(1.0,ao,.15);
    vec3 linearColor=max((direct+ambient)*u_Tint,vec3(0));
    if(u_Room.x>0. && !glass && !water) {
        vec2 p=v_Position.xy;
        vec4 ground=texture(u_RoomMap,p*u_Room.x+.5);
        float horizontal=smoothstep(.7,.95,geometricNormal.z);
        float patches=wearNoise(p*.44+u_Room.z)*.62+wearNoise(p*1.9)*.28+wearNoise(p*7.)*.1;
        float grime=smoothstep(.48,.74,patches);
        float light=sin(dot(p,vec2(.81,.39))+u_Room.z+v_LocalPosition.z*.4);
        float sun=smoothstep(.45,.98,light)*clamp(u_SunStrength,0.,1.);
        vec3 shade=mix(vec3(.38,.44,.52),vec3(1.05,.94,.74),sun);
        if(ground.b>.08 && horizontal>.9 && abs(v_LocalPosition.z-ground.a*25.5)<.105) {
            vec3 dye=ground.b<.35?vec3(.46,.16,.095):ground.b<.59?vec3(.085,.29,.30):
                     ground.b<.83?vec3(.23,.29,.15):vec3(.77,.59,.34);
            linearColor=linearColor*.28+dye*(.15+.34*sun+.14*patches);
        }
        linearColor*=shade*mix(vec3(1),vec3(.50,.41,.31),grime*.84);
        // Bounce across the unlit portions of the room. Keep wood grain and
        // the treads distinct without brightening the exterior.
        float evening=1.-smoothstep(.06,.55,u_SunStrength);
        linearColor+=evening*albedo*vec3(.075,.086,.108)*(.5+.5*horizontal);
        linearColor+=vec3(.122,.057,.023)*ground.y*(.24+.76*horizontal)
            *(1.+evening*(.65+.35*u_SiteLife.z));
        linearColor*=1.-.77*ground.x*horizontal;
    } else if(u_Room.y>0.) {
        vec2 p=v_LocalPosition.xy+v_LocalPosition.z*vec2(.49,1.31);
        float wear=wearNoise(p*3.+u_Room.z)*.68+wearNoise(p*11.+u_Room.z)*.32;
        linearColor*=mix(vec3(.46,.52,.55),vec3(.86,.80,.69),wear);
        linearColor*=mix(vec3(1),vec3(.64,.47,.30),smoothstep(.57,.83,wear));
        if((u_Room.y==2. && v_LocalPosition.z>.965) || (u_Room.y==3. && v_LocalPosition.z>1.20))
            linearColor+=vec3(1.35,.71,.20);
        if(u_Room.y==4. && v_LocalPosition.z>1.16 && v_LocalPosition.z<1.52 &&
           v_LocalPosition.x<-.04 && v_LocalPosition.y<.055)
            linearColor+=vec3(.03,.11,.12);
    }
    if(u_Room.y>=6.) {
        float evening=1.-smoothstep(.06,.55,u_SunStrength);
        bool mint=v_Color.g>.94 && v_Color.b>.75 && v_Color.r<.42;
        bool amber=v_Color.r>.94 && v_Color.g>.6 && v_Color.b<.28;
        if(mint || amber) {
            vec3 indicator=mint?vec3(.06,.90,.76):vec3(.94,.35,.045);
            if(u_Room.y==6. && v_LocalPosition.z>3.65) indicator=vec3(2.8,2.65,2.18);
            linearColor+=indicator*(.25+.75*evening);
        } else {
            linearColor+=albedo*mix(.055,.022,evening)*(.42+.58*max(geometricNormal.z,0.));
        }
    }
    if(u_Room.x<0.) {
        float fill=1.-smoothstep(.06,.55,u_SunStrength);
        float up=.52+.48*max(geometricNormal.z,0.);
        linearColor+=albedo*fill*up*vec3(.18,.152,.134);
    }
    if(glass) {
        float night=1.-smoothstep(.04,.52,u_SunStrength);
        float shade=.78+.22*sin(dot(floor(v_LocalPosition.xy*.57),vec2(2.2,4.1)));
        linearColor+=night*u_SiteLife.y*shade*mix(vec3(.74,.37,.14),vec3(.38,.54,.60),u_SiteLife.z*.64);
        linearColor+=u_SiteLife.z*(.82+.08*sin(u_Time*4.))*vec3(.12,.28,.33);
    } else if(!water && u_SiteLife.x>0.) {
        float stripe=dot(v_LocalPosition.xy,vec2(3.5,3.1));
        float streak=.58+.21*sin(stripe)+.17*sin(3.1*stripe+u_SiteLife.x*8.);
        float damp=clamp(1.-v_LocalPosition.z*.68,0.,1.);
        linearColor*=1.-u_SiteLife.x*streak*(.09+.34*damp)*vec3(.73,.91,1.);
        // Stable address-specific mineral finishes on vertical facade panels.
        float wall=1.-smoothstep(.08,.35,abs(geometricNormal.z));
        vec3 mineral=mix(vec3(.72,.94,1.06),vec3(1.19,.90,.68),fract(13.*u_SiteLife.x));
        linearColor*=mix(vec3(1.),mineral,.78*wall);
    }
    // Indicator lenses carry a high red channel, independent of ambient light.
    if(u_Room.y==5. && v_Color.r>2.) linearColor=vec3(3.4,.40,.006);
    // Shoulder compression preserves bright metallic highlights without
    // changing the display-encoded framebuffer used by the world renderer.
    linearColor=linearColor/(vec3(1)+linearColor*.3);
    fragColor=vec4(pow(linearColor,vec3(1.0/2.2)),1.0);
}
