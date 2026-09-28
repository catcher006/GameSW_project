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

out vec4 v_Color;
out vec2 v_Position;
flat out vec2 v_MaterialOrigin;
out vec2 v_Uv;
flat out int v_TextureLayer;
flat out int v_TerrainMask;
flat out float v_TerrainSeed;

void main()
{
	vec2 position = a_TriangleA +
		(a_TriangleB - a_TriangleA) * a_LocalPosition.x +
		(a_TriangleC - a_TriangleA) * a_LocalPosition.y;
	gl_Position = vec4(position, 0.0, 1.0);
	v_Color = a_InstanceColor;
    v_Position=position;
    v_MaterialOrigin=floor(a_UvA*2.0)*0.5;
    v_Uv=a_UvA+(a_UvB-a_UvA)*a_LocalPosition.x+
        (a_UvC-a_UvA)*a_LocalPosition.y;
    v_TextureLayer=int(a_TextureLayer);
    float edgeCode=fract(a_TextureLayer)*32.0;
    v_TerrainMask=int(edgeCode+0.001);
    v_TerrainSeed=fract(edgeCode);
}
