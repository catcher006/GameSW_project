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

void main()
{
	vec3 sceneColor = texture(u_Scene, v_Uv).rgb;
	vec3 bloom = SampleBloom(v_Uv);
	vec3 color = ToneMapAces(sceneColor + bloom * 1.35);
	color = pow(color, vec3(0.92));

	float radialDistance = length(v_Uv - vec2(0.5)) * 1.41421356;
	float vignette = 1.0 - smoothstep(0.38, 1.0, radialDistance) * 0.52;
	float coldMist = smoothstep(0.12, 0.90, v_Uv.y) * 0.10;
	color = mix(color, vec3(0.08, 0.15, 0.16), coldMist);
	FragColor = vec4(color * vignette, 1.0);
}
