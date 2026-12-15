#version 330
layout(location=0) in vec3 a_Position;
layout(location=1) in vec3 a_Normal;
layout(location=2) in vec4 a_Color;
layout(location=3) in uint a_Attributes;
layout(location=4) in vec2 a_Uv;
layout(location=5) in float a_Ao;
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
flat out int v_PartMaterial;
flat out uint v_Target;
uniform int u_Pick;
uniform bool u_Guard;
uniform vec3 u_HandPose;
uniform vec4 u_WheelRoll;
uniform mat4 u_Joints[10];
vec3 rotateModel(vec3 p) {
    return vec3(-u_Facing.y*p.x-u_Facing.x*p.y,u_Facing.x*p.x-u_Facing.y*p.y,p.z);
}
void main() {
    int v_Part=int(a_Attributes&65535u);
    v_PartMaterial=int(a_Attributes&0xffffffu);
    // Negative tags are for the moving leaves of the main door, never the facade.
    v_Target=u_Pick<0 ? ((a_Attributes&(1u<<24))!=0u?uint(-u_Pick):0u) : uint(u_Pick);
    vec3 posed=a_Position;
    vec3 posedNormal=a_Normal;
    if(u_UseDoorMotion && (a_Attributes&(1u<<24))!=0u) {
        vec4 motion=texelFetch(u_DoorMotion,v_Part*2);
        mat2 yaw=mat2(motion.x,motion.y,-motion.y,motion.x);
        posed.xy=yaw*posed.xy+motion.zw;
        posed.z+=texelFetch(u_DoorMotion,v_Part*2+1).x;
        posedNormal.xy=yaw*posedNormal.xy;
    }
    vec3 paint=vec3(1.0);
    if(u_Guard) {
        mat4 joint=u_Joints[v_Part];
        posed=(joint*vec4(posed,1.0)).xyz;
        posedNormal=mat3(joint)*posedNormal;
        paint=vec3(joint[0].w,joint[1].w,joint[2].w);
    }
    if(u_HandPose.x>0.) {
        mat2 tilt=mat2(u_HandPose.y,u_HandPose.z,-u_HandPose.z,u_HandPose.y);
        posed=.8*(posed-vec3(0.,0.,.105));
        posed.yz=tilt*posed.yz;
        posedNormal.yz=tilt*posedNormal.yz;
    }
    if(a_Uv.y>0.0 && dot(u_WheelRoll.xy,u_WheelRoll.xy)>.5) {
        mat2 roll=mat2(u_WheelRoll.xy,vec2(-u_WheelRoll.y,u_WheelRoll.x));
        posed.yz=a_Uv+roll*(posed.yz-a_Uv);
        posedNormal.yz=roll*posedNormal.yz;
        if(a_Uv.x<0.0) {
            vec2 hub=vec2(sign(a_Position.x)*.85,a_Uv.x);
            mat2 steer=mat2(u_WheelRoll.zw,vec2(-u_WheelRoll.w,u_WheelRoll.z));
            posed.xy=hub+steer*(posed.xy-hub);
            posedNormal.xy=steer*posedNormal.xy;
        }
    }
    vec3 p=rotateModel(posed);
    vec3 right=vec3(.70710678118,-.70710678118,0);
    vec3 up=vec3(.40557978767,.40557978767,.81915204429);
    vec3 eye=vec3(-.57922796534,-.57922796534,.57357643635);
    vec2 screen=u_Origin+vec2(dot(p,right),dot(p,up))*u_PixelsPerMetre;
    gl_Position=vec4(screen*2.0/u_Viewport,(u_RootDepth-dot(p,eye))/250.0,1.0);
    v_Normal=rotateModel(posedNormal);
    v_Color=vec4(a_Color.rgb*paint,a_Color.a);
    v_Position=p;v_LocalPosition=a_Position;v_LocalNormal=a_Normal;v_PosedLocalPosition=posed;
    v_Uv=a_Uv;v_Ao=a_Ao;
}
