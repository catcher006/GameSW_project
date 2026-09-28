#version 330

in vec2 v_Uv;
layout(location = 0) out vec4 FragColor;
uniform sampler2D u_Scene;

vec3 BrightPass(vec3 color)
{
	float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
	float contribution = max(luminance - 0.95, 0.0) / max(luminance, 0.0001);
	return color * contribution;
}

vec3 SampleBloom(vec2 uv)
{
	vec2 texel = 1.0 / vec2(textureSize(u_Scene, 0));
	vec2 nearOffset = texel * 5.0;
	vec2 farOffset = texel * 14.0;
	vec3 bloom = BrightPass(texture(u_Scene, uv).rgb) * 0.20;
	bloom += BrightPass(texture(u_Scene, uv + vec2( nearOffset.x, 0.0)).rgb) * 0.12;
	bloom += BrightPass(texture(u_Scene, uv + vec2(-nearOffset.x, 0.0)).rgb) * 0.12;
	bloom += BrightPass(texture(u_Scene, uv + vec2(0.0,  nearOffset.y)).rgb) * 0.12;
	bloom += BrightPass(texture(u_Scene, uv + vec2(0.0, -nearOffset.y)).rgb) * 0.12;
	bloom += BrightPass(texture(u_Scene, uv + vec2( farOffset.x,  farOffset.y)).rgb) * 0.08;
	bloom += BrightPass(texture(u_Scene, uv + vec2(-farOffset.x,  farOffset.y)).rgb) * 0.08;
	bloom += BrightPass(texture(u_Scene, uv + vec2( farOffset.x, -farOffset.y)).rgb) * 0.08;
	bloom += BrightPass(texture(u_Scene, uv + vec2(-farOffset.x, -farOffset.y)).rgb) * 0.08;
	return bloom;
}

vec3 ToneMapAces(vec3 color)
{
	const float a = 2.51;
	const float b = 0.03;
	const float c = 2.43;
	const float d = 0.59;
	const float e = 0.14;
	return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}

float FilmGrain(vec2 pixel)
{
    return fract(sin(dot(pixel,vec2(12.9898,78.233)))*43758.5453)-0.5;
}

void main()
{
    vec2 texel=1.0/vec2(textureSize(u_Scene,0));
    vec3 sceneColor=texture(u_Scene,v_Uv).rgb;
    vec3 neighborhood=(
        texture(u_Scene,v_Uv+vec2(texel.x,0.0)).rgb+
        texture(u_Scene,v_Uv-vec2(texel.x,0.0)).rgb+
        texture(u_Scene,v_Uv+vec2(0.0,texel.y)).rgb+
        texture(u_Scene,v_Uv-vec2(0.0,texel.y)).rgb)*0.25;
    vec3 detail=max(sceneColor+(sceneColor-neighborhood)*0.18,vec3(0.0));
    vec3 color=ToneMapAces(detail+SampleBloom(v_Uv)*0.82);
    color=pow(color,vec3(0.94));
    float luminance=dot(color,vec3(0.2126,0.7152,0.0722));
    color=mix(color,color*vec3(0.92,1.01,1.06),0.32);
    color=mix(color,color*vec3(1.08,1.025,0.97),smoothstep(0.52,0.9,luminance)*0.18);
    float radial=length((v_Uv-vec2(0.5))*vec2(1.0,0.86));
    color*=1.0-0.20*smoothstep(0.30,0.70,radial);
    color+=FilmGrain(gl_FragCoord.xy)*0.012;
    FragColor=vec4(clamp(color,0.0,1.0),1.0);
}
