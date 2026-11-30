#version 330
in vec3 v_Normal;
in vec4 v_Color;
in vec3 v_Material;
in vec4 v_Shadow;
in vec3 v_World;
in vec4 v_LampShadow[2];
uniform sampler2DArray u_Materials;
uniform sampler2D u_Shadow;
uniform bool u_Shadows;
uniform vec3 u_Sun;
uniform vec3 u_SunColor;
uniform vec3 u_Ambient;
uniform float u_SunStrength;
uniform float u_Lamps;
uniform vec3 u_LampPositions[2];
uniform sampler2DArray u_LampShadow;
out vec4 FragColor;
void main() {
    vec3 normal=normalize(v_Normal),sun=normalize(u_Sun);
    vec3 color=v_Color.rgb;
    if(v_Material.z>=0) {
        int cell=int(v_Material.z+.01);
        vec2 origin=vec2(cell%2,(cell%4)/2)*.5;
        vec2 repeated=1-abs(fract(v_Material.xy*.5)*2-1);
        color*=textureGrad(u_Materials,vec3(origin+.008+repeated*.484,float(cell/4)),
            dFdx(v_Material.xy)*.484,dFdy(v_Material.xy)*.484).rgb;
    }
    vec3 shadowCoord=v_Shadow.xyz*.5+.5;
    float visibility=1;
    if(u_Shadows && u_SunStrength>0 && all(greaterThan(shadowCoord,vec3(0))) && all(lessThan(shadowCoord,vec3(1)))) {
        float bias=max(.00045,.0013*(1-max(dot(normal,sun),0)));
        vec2 texel=1.0/vec2(textureSize(u_Shadow,0));
        visibility=0;
        for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++)
            visibility+=shadowCoord.z-bias<=texture(u_Shadow,shadowCoord.xy+vec2(x,y)*texel).r?1:0;
        visibility/=9;
    }
    // Linear lighting. PBR and indirect light are later steps.
    vec3 lighting=u_Ambient+u_SunColor*u_SunStrength*max(dot(normal,sun),0)*visibility;
    for(int i=0;i<2;i++) {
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
        lighting+=vec3(1,.67,.32)*u_Lamps*5.0*cone*lampVisibility*
            max(dot(normal,direction),0)/(1+.12*distance+.045*distance*distance);
    }
    color*=lighting;
    if(v_Material.z< -2.5) color+=vec3(1,.67,.32)*u_Lamps*1.2;
    FragColor=vec4(pow(max(color,vec3(0)),vec3(1.0/2.2)),v_Color.a);
}
