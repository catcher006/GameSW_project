#version 330

in vec3 a_Position;
uniform vec4 u_Trans;

void main()
{
	vec2 position = a_Position.xy * u_Trans.zw + u_Trans.xy;
	gl_Position = vec4(position, 0.0, 1.0);
}
