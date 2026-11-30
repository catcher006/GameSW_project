#version 330
layout(location=0) in vec3 a_Position;
layout(location=2) in vec4 a_Color;
layout(location=3) in float a_Part;
layout(location=8) in vec4 a_Mapping;
uniform mat4 u_LightFromLocal;
uniform samplerBuffer u_DoorMotion;
uniform bool u_UseDoorMotion;
flat out int v_Part;
out float v_Alpha;
void main() {
    v_Part=a_Part<0.0?-int(a_Part)-1:int(a_Part);
    vec3 posed=a_Position;
    if(u_UseDoorMotion && a_Part<0.0) {
        vec4 motion=texelFetch(u_DoorMotion,v_Part*2);
        posed.xy=mat2(motion.x,motion.y,-motion.y,motion.x)*posed.xy+motion.zw;
        posed.z+=texelFetch(u_DoorMotion,v_Part*2+1).x;
    }
    gl_Position=u_LightFromLocal*vec4(posed,1);
    v_Alpha=(int(a_Mapping.z+.5)&1)!=0?0.0:a_Color.a;
}
