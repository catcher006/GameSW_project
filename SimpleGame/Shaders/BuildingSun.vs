#version 330
layout(location=0) in vec3 a_Position;
layout(location=2) in vec4 a_Color;
layout(location=3) in uint a_Attributes;
uniform mat4 u_LightFromLocal;
uniform samplerBuffer u_DoorMotion;
uniform bool u_UseDoorMotion;
flat out int v_Part;
out float v_Alpha;
void main() {
    v_Part=int(a_Attributes&65535u);
    vec3 posed=a_Position;
    if(u_UseDoorMotion && (a_Attributes&(1u<<24))!=0u) {
        vec4 motion=texelFetch(u_DoorMotion,v_Part*2);
        posed.xy=mat2(motion.x,motion.y,-motion.y,motion.x)*posed.xy+motion.zw;
        posed.z+=texelFetch(u_DoorMotion,v_Part*2+1).x;
    }
    gl_Position=u_LightFromLocal*vec4(posed,1);
    v_Alpha=(a_Attributes&(1u<<25))!=0u?0.0:a_Color.a;
}
