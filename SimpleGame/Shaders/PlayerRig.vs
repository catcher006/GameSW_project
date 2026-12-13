#version 330
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in uvec4 joints;
layout(location=4) in vec4 weights;
layout(std140) uniform Pose { mat4 bones[128]; };
uniform vec2 viewport,origin,yaw;
uniform float pixelsPerMetre,rootDepth;
uniform vec3 sun;
uniform mat4 packMatrix;
uniform samplerBuffer strapPoses;
uniform ivec3 strapFrame;
uniform float strapMix;
uniform vec3 strapTranslation;
uniform int poseMode;
uniform bool shadowPass;
out vec3 worldNormal;
out vec2 texCoord;
uniform ivec4 clothes;
out vec4 bindPoint;
void main() {
    mat2 facing=mat2(yaw.x,yaw.y,-yaw.y,yaw.x);
    vec3 p;
    if(poseMode==2) {
        int first=strapFrame.x+2*(gl_VertexID-strapFrame.z);
        int next=first+strapFrame.y;
        p=mix(texelFetch(strapPoses,first).xyz,texelFetch(strapPoses,next).xyz,strapMix)+strapTranslation;
        worldNormal=mix(texelFetch(strapPoses,first+1).xyz,texelFetch(strapPoses,next+1).xyz,strapMix);
    } else {
        mat4 skin=poseMode==1?packMatrix:bones[joints.x]*weights.x+bones[joints.y]*weights.y
                 +bones[joints.z]*weights.z+bones[joints.w]*weights.w;
        vec3 fitted=position;
        // Headwear uses bind-space coordinates so the brim follows the
        // animated head, including turns, rest and conversation.
        if(poseMode==0 && gl_VertexID<clothes.z && (clothes.x==5 || clothes.x==8) && position.z>1.67) {
            float band=smoothstep(1.691,1.722,position.z);
            fitted.xy*=1.+.13*band;
            fitted.z+=band*(clothes.x==5?.033:.021);
            if(clothes.x==8) {
                float bill=band*(1.-smoothstep(1.727,1.758,position.z))*smoothstep(.018,.075,-position.y);
                fitted.y-=.060*bill;
                fitted.z-=.009*bill;
            }
        }
        if((poseMode==3 && uv.x> -1.) || poseMode==4) {
            float h=position.z,x=abs(position.x);
            bool sleeve=x>.225 && h>1.30;
            float thickness;
            if(poseMode==4) {
                thickness=.013+.011*smoothstep(.19,.235,h);
            } else {
                bool jacket=(clothes.x&15)==1;
                thickness=jacket?.021:.012;
                if(!sleeve && h>1.42) thickness+=.011;
                if(!sleeve && abs(h-1.19)<.062 && abs(x-.106)<.072 && position.y<0.) thickness+=.014;
                if(!sleeve && h<1.00) thickness+=jacket?.013:.003;
                if(sleeve && x>.61) thickness+=.006;
            }
            fitted+=normal*thickness;
        }
        p=(skin*vec4(fitted,1.0)).xyz;
        worldNormal=mat3(skin)*normal;
    }
    p.xy=facing*p.xy;
    worldNormal.xy=facing*worldNormal.xy;
    bindPoint=vec4(position,(gl_VertexID<clothes.z || poseMode==3 || poseMode==4)?1.0:0.0);
    texCoord=uv;
    if(shadowPass) {
        p.xy-=sun.xy*p.z/max(sun.z,0.25);
        p.z=0.002;
    }
    vec2 screen=origin+vec2(dot(p,vec3(.70710678,-.70710678,0)),
        dot(p,vec3(.40557979,.40557979,.81915204)))*pixelsPerMetre;
    float depth=rootDepth-dot(p,vec3(-.57922797,-.57922797,.57357644));
    gl_Position=vec4(screen*2.0/viewport,depth/250.0,1);
}
