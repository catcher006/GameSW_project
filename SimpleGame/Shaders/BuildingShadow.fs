#version 330
flat in int v_Part;
in float v_Alpha;
uniform samplerBuffer u_PartOpacity;
uniform bool u_SkipPartOpacity;
uniform vec2 u_Viewport;
uniform vec2 u_GroundDepth;
uniform float u_Opacity;
layout(location=0) out vec4 fragColor;
layout(location=1) out uint pickId;
void main() {
    pickId=0u;
    if(v_Alpha<.5 || (!u_SkipPartOpacity && texelFetch(u_PartOpacity,v_Part).r<=0.0))discard;
    // Equal depth at every overlapping caster triangle prevents accumulated
    // darkness and keeps ground shadows behind meshes and the player.
    gl_FragDepth=u_GroundDepth.x+u_GroundDepth.y*(gl_FragCoord.y-u_Viewport.y*.5);
    fragColor=vec4(.025,.03,.035,u_Opacity);
}
