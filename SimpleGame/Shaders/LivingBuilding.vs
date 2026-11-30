#version 330
layout(location=0) in vec3 a_Position;
layout(location=1) in vec3 a_Normal;
layout(location=2) in vec4 a_Color;
layout(location=3) in float a_Part;
layout(location=4) in vec2 a_Uv;
layout(location=5) in float a_Ao;
layout(location=6) in vec4 a_Properties;
layout(location=7) in vec4 a_Detail;
layout(location=8) in vec4 a_Mapping;
uniform vec2 u_Viewport;
uniform vec2 u_Origin;
uniform vec2 u_Facing;
uniform float u_PixelsPerMetre;
uniform float u_RootDepth;
uniform samplerBuffer u_DoorMotion;
uniform bool u_UseDoorMotion;
out vec3 v_Normal;
out vec4 v_Color;
out vec3 v_Position;
out vec3 v_LocalPosition;
out vec3 v_LocalNormal;
out vec3 v_PosedLocalPosition;
out vec2 v_Uv;
out float v_Ao;
flat out vec4 v_Properties;
flat out vec4 v_Detail;
flat out vec4 v_Mapping;
flat out int v_Part;
vec3 rotateModel(vec3 p) {
    return vec3(-u_Facing.y*p.x-u_Facing.x*p.y,u_Facing.x*p.x-u_Facing.y*p.y,p.z);
}
void main() {
    v_Part=a_Part<0.0?-int(a_Part)-1:int(a_Part);
    vec3 posed=a_Position;
    vec3 posedNormal=a_Normal;
    if(u_UseDoorMotion && a_Part<0.0) {
        vec4 motion=texelFetch(u_DoorMotion,v_Part*2);
        mat2 yaw=mat2(motion.x,motion.y,-motion.y,motion.x);
        posed.xy=yaw*posed.xy+motion.zw;
        posed.z+=texelFetch(u_DoorMotion,v_Part*2+1).x;
        posedNormal.xy=yaw*posedNormal.xy;
    }
    vec3 p=rotateModel(posed);
    vec3 right=vec3(.70710678118,-.70710678118,0);
    vec3 up=vec3(.40557978767,.40557978767,.81915204429);
    vec3 eye=vec3(-.57922796534,-.57922796534,.57357643635);
    vec2 screen=u_Origin+vec2(dot(p,right),dot(p,up))*u_PixelsPerMetre;
    gl_Position=vec4(screen*2.0/u_Viewport,(u_RootDepth-dot(p,eye))/250.0,1.0);
    v_Normal=rotateModel(posedNormal);
    v_Color=a_Color;
    v_Position=p;v_LocalPosition=a_Position;v_LocalNormal=a_Normal;v_PosedLocalPosition=posed;
    v_Uv=a_Uv;v_Ao=a_Ao;
    v_Properties=a_Properties;v_Detail=a_Detail;v_Mapping=a_Mapping;
}
