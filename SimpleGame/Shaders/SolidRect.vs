#version 330

in vec2 a_LocalPosition;
in vec2 a_TriangleA;
in vec2 a_TriangleB;
in vec2 a_TriangleC;
in vec4 a_InstanceColor;
in vec2 a_UvA;
in vec2 a_UvB;
in vec2 a_UvC;
in float a_TextureLayer;
uniform int u_ReflectionLayerOffset;
uniform bool u_ActorDepth;
uniform vec3 u_ActorProjection; // root depth, projected foot Y, depth per NDC Y

out vec4 v_Color;
out vec2 v_Position;
flat out vec2 v_MaterialOrigin;
out vec2 v_Uv;
out vec2 v_ReflectionSpan;
flat out int v_TextureLayer;
flat out int v_TerrainMask;
flat out float v_TerrainSeed;

void main()
{
	vec2 position = a_TriangleA +
		(a_TriangleB - a_TriangleA) * a_LocalPosition.x +
		(a_TriangleC - a_TriangleA) * a_LocalPosition.y;
    float depth=u_ActorDepth ? (u_ActorProjection.x-(position.y-u_ActorProjection.y)*u_ActorProjection.z)/250.0 : 0.0;
	gl_Position = vec4(position, depth, 1.0);
	v_Color = a_InstanceColor;
    v_Position=position;
    v_MaterialOrigin=floor(a_UvA*2.0)*0.5;
    v_Uv=a_UvA+(a_UvB-a_UvA)*a_LocalPosition.x+
        (a_UvC-a_UvA)*a_LocalPosition.y;
    v_TextureLayer=int(a_TextureLayer);
    v_ReflectionSpan=v_TextureLayer>=u_ReflectionLayerOffset ?
        vec2(a_TriangleA.y-position.y,a_TriangleA.y-min(a_TriangleB.y,a_TriangleC.y)) : vec2(0.0);
    float edgeCode=fract(a_TextureLayer)*32.0;
    v_TerrainMask=int(edgeCode+0.001);
    v_TerrainSeed=fract(edgeCode);
}
