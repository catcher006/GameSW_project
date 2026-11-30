#version 330
flat in int v_Part;
in float v_Alpha;
uniform samplerBuffer u_PartOpacity;
uniform bool u_SkipPartOpacity;
void main() {
    // Glazing and hidden/faded parts must not leave an opaque roof or wall shadow.
    if(v_Alpha<.5 || (!u_SkipPartOpacity && texelFetch(u_PartOpacity,v_Part).r<.5))discard;
}
