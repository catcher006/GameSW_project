#version 330
in vec4 v_Color;
in vec2 v_Position;
flat in vec2 v_MaterialOrigin;
uniform vec2 u_TerrainCamera;
uniform vec2 u_Viewport;
in vec2 v_Uv;
flat in int v_TextureLayer;
flat in int v_TerrainMask;
flat in float v_TerrainSeed;
layout(location=0) out vec4 FragColor;
uniform sampler2DArray u_PhotoAssets;
uniform sampler2DArray u_SpriteAssets;
uniform sampler2DArray u_AddressAssets;
uniform sampler2DArray u_PlayerAssets;
uniform int u_PlayerNextFrame;
uniform float u_PlayerFrameBlend;
uniform int u_SpriteLayerOffset;
void main()
{
    if(v_TextureLayer<0) FragColor=v_Color;
    else {
        // Terrain materials span eight world tiles, independent of tile boundaries
        // and camera motion. Keep local UV for the shoreline coverage mask.
        if(v_TextureLayer==0 || v_TextureLayer==1 || v_TextureLayer==17) {
            vec2 screen=v_Position*u_Viewport*0.5;
            float sum=(screen.y+28.0)/16.0;
            float delta=screen.x/32.0;
            vec2 world=u_TerrainCamera+vec2(sum+delta,sum-delta)*0.5;
            vec2 material=world/8.0;
            vec2 texUv=v_MaterialOrigin+vec2(0.008)+fract(material)*0.484;
            FragColor=textureGrad(u_PhotoAssets,vec3(texUv,float(v_TextureLayer)),
                dFdx(material)*0.484,dFdy(material)*0.484)*v_Color;
        } else if(v_TextureLayer>=1024) {
            vec4 current=texture(u_PlayerAssets,vec3(v_Uv,float(v_TextureLayer-1024)));
            vec4 next=texture(u_PlayerAssets,vec3(v_Uv,float(u_PlayerNextFrame)));
            float a=mix(current.a,next.a,u_PlayerFrameBlend);
            vec3 premultiplied=mix(current.rgb*current.a,next.rgb*next.a,u_PlayerFrameBlend);
            FragColor=vec4(a>0.0001?premultiplied/a:vec3(0.0),a)*v_Color;
        } else
            FragColor=(v_TextureLayer>=512?texture(u_AddressAssets,vec3(v_Uv,float(v_TextureLayer-512))):v_TextureLayer>=u_SpriteLayerOffset?texture(u_SpriteAssets,vec3(v_Uv,float(v_TextureLayer-u_SpriteLayerOffset))):texture(u_PhotoAssets,vec3(v_Uv,float(v_TextureLayer))))*v_Color;
        if(v_TerrainMask!=0) {
            vec2 uv=fract(v_Uv*2.0);
            float distanceToEdge=1.0;
            if((v_TerrainMask&1)!=0) distanceToEdge=min(distanceToEdge,uv.y);
            if((v_TerrainMask&2)!=0) distanceToEdge=min(distanceToEdge,1.0-uv.x);
            if((v_TerrainMask&4)!=0) distanceToEdge=min(distanceToEdge,1.0-uv.y);
            if((v_TerrainMask&8)!=0) distanceToEdge=min(distanceToEdge,uv.x);
            float wobble=sin(uv.x*39.0+uv.y*23.0+
                v_TerrainSeed*26.0)*0.043;
            FragColor.a*=smoothstep(0.015,0.27,distanceToEdge+wobble);
        }
    }
}
