#version 330
layout(location=0) in vec3 a_Position;
layout(location=1) in vec3 a_Normal;
layout(location=2) in vec4 a_Color;
layout(location=3) in vec3 a_Material;
layout(location=4) in vec2 a_ScreenPosition;
layout(location=5) in vec4 a_Surface;
layout(location=6) in vec4 a_EmissionOcclusion;
layout(location=7) in vec2 a_PavingSurface;
uniform bool u_ScreenPass;
uniform vec2 u_ScreenScale;
uniform vec2 u_ScreenOffset;
uniform mat4 u_ClipFromWorld;
uniform mat4 u_LightFromWorld;
uniform mat4 u_LampFromWorld[2];
uniform int u_LampCount;
out vec3 v_Normal;
out vec4 v_Color;
out vec3 v_Material;
out vec4 v_Shadow;
out vec3 v_World;
out vec4 v_Surface;
out vec4 v_EmissionOcclusion;
out float v_DrainageProximity;
flat out int v_PavingFinish;
out vec4 v_LampShadow[2];
void main() {
    gl_Position=u_ScreenPass?vec4(a_ScreenPosition*u_ScreenScale+u_ScreenOffset,0,1):u_ClipFromWorld*vec4(a_Position,1);
    v_Normal=a_Normal;v_Color=a_Color;v_Material=a_Material;
    v_Shadow=u_LightFromWorld*vec4(a_Position,1);
    v_World=a_Position;
    v_Surface=a_Surface;
    v_EmissionOcclusion=a_EmissionOcclusion;
    v_DrainageProximity=a_PavingSurface.x;
    v_PavingFinish=int(a_PavingSurface.y);
    for(int i=0;i<u_LampCount;i++) v_LampShadow[i]=u_LampFromWorld[i]*vec4(a_Position,1);
}
