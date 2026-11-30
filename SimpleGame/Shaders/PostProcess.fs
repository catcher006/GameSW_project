#version 330

in vec2 v_Uv;
layout(location = 0) out vec4 FragColor;
uniform sampler2D u_Scene;

vec3 BrightPass(vec3 color)
{
	float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
	float contribution = max(luminance - 1.0, 0.0) / max(luminance, 0.0001);
	return color * contribution;
}

vec3 ReadLinear(vec2 uv)
{
	// World passes already apply their own highlight shoulder and gamma.
	// Decode only for the light addition; ordinary scene colours round-trip.
	return pow(max(texture(u_Scene, uv).rgb, vec3(0.0)), vec3(2.2));
}

vec3 SampleBloom(vec2 uv, vec3 center)
{
	vec2 texel = 1.0 / vec2(textureSize(u_Scene, 0));
	// A normalized, compact kernel affects highlights without blurring the
	// scene or spreading isolated bright samples into distant ghost images.
	vec3 bloom = BrightPass(center) * 0.25;
	bloom += BrightPass(ReadLinear(uv + vec2( texel.x, 0.0))) * 0.125;
	bloom += BrightPass(ReadLinear(uv + vec2(-texel.x, 0.0))) * 0.125;
	bloom += BrightPass(ReadLinear(uv + vec2(0.0,  texel.y))) * 0.125;
	bloom += BrightPass(ReadLinear(uv + vec2(0.0, -texel.y))) * 0.125;
	bloom += BrightPass(ReadLinear(uv + vec2( texel.x,  texel.y))) * 0.0625;
	bloom += BrightPass(ReadLinear(uv + vec2(-texel.x,  texel.y))) * 0.0625;
	bloom += BrightPass(ReadLinear(uv + vec2( texel.x, -texel.y))) * 0.0625;
	bloom += BrightPass(ReadLinear(uv + vec2(-texel.x, -texel.y))) * 0.0625;
	return bloom;
}

void main()
{
	vec3 scene = ReadLinear(v_Uv);
	vec3 bloom = min(SampleBloom(v_Uv, scene), vec3(0.5)) * 0.05;
	vec3 displayColor = pow(scene + bloom, vec3(1.0 / 2.2));
	FragColor = vec4(clamp(displayColor, 0.0, 1.0), 1.0);
}
