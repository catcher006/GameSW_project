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
uniform bool shadowPass;
out vec3 worldNormal;
out vec2 texCoord;
void main() {
    mat4 skin=bones[joints.x]*weights.x+bones[joints.y]*weights.y
             +bones[joints.z]*weights.z+bones[joints.w]*weights.w;
    mat2 facing=mat2(yaw.x,yaw.y,-yaw.y,yaw.x);
    vec3 p=(skin*vec4(position,1.0)).xyz;
    p.xy=facing*p.xy;
    worldNormal=mat3(skin)*normal;
    worldNormal.xy=facing*worldNormal.xy;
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
