#version 330
uniform sampler2D albedo;
uniform vec3 sun,tint;
uniform bool shadowPass;
uniform float sunStrength;
in vec2 texCoord;
in vec3 worldNormal;
out vec4 color;
void main() {
    if(shadowPass) {
        color=vec4(.025,.03,.035,.36*sunStrength);
    } else {
        float diffuse=max(dot(normalize(worldNormal),normalize(sun)),0.0);
        color=vec4(texture(albedo,texCoord).rgb*tint*(.77+.30*diffuse),1);
    }
}
