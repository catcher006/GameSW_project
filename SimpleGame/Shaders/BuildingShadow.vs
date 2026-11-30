#version 330
layout(location=0) in vec3 a_Position;
layout(location=2) in vec4 a_Color;
layout(location=3) in float a_Part;
layout(location=8) in vec4 a_Mapping;
uniform vec2 u_Viewport;
uniform vec2 u_Origin;
uniform vec2 u_Facing;
uniform float u_PixelsPerMetre;
uniform vec3 u_Sun;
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
    vec3 p=vec3(-u_Facing.y*posed.x-u_Facing.x*posed.y,
        u_Facing.x*posed.x-u_Facing.y*posed.y,posed.z);
    p.xy-=u_Sun.xy*(p.z/u_Sun.z);p.z=0.0;
    vec2 screen=u_Origin+vec2(dot(p,vec3(.70710678118,-.70710678118,0)),
        dot(p,vec3(.40557978767,.40557978767,.81915204429)))*u_PixelsPerMetre;
    gl_Position=vec4(screen*2.0/u_Viewport,0,1);
    // Closed opaque walls cast; transmissive glazing is not an opaque caster.
    v_Alpha=a_Mapping.z>.5?0.0:a_Color.a;
}
