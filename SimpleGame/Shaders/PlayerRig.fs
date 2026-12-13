#version 330
uniform sampler2D albedo;
uniform vec3 sun,tint;
uniform bool shadowPass;
uniform float sunStrength;
in vec2 texCoord;
in vec3 worldNormal;
layout(location=0) out vec4 color;
layout(location=1) out uint pickId;
uniform int poseMode;
uniform ivec4 clothes;
in vec4 bindPoint;
vec3 fabric(vec3 base) {
    if(bindPoint.w<.5 || poseMode==1 || poseMode==2) return base;
    float h=bindPoint.z,x=abs(bindPoint.x);
    bool arm=x>.225 && h>1.30;
    // Paired colourways per occupation. The resident ID fixes the variant
    // across movement, saves and changes to the player's own outfit.
    bool resident=clothes.x>=4 && clothes.x<10;
    if(h>1.56 && x<.11 && !(poseMode==3 && texCoord.x< -1.)) {
        // Hair follows the skinned head through the bind-space coordinates.
        // The hairline falls behind the ears and clears the brow and face.
        float hairline=1.739-.125*smoothstep(-.045,.11,bindPoint.y)
            -.025*smoothstep(.036,.087,x)+.005*sin(91.*bindPoint.x+float(clothes.x));
        if(clothes.x==5 || clothes.x==8) hairline+=.024;
        vec3 hair=clothes.x==5?vec3(.48,.45,.39):clothes.x==7?vec3(.30,.145,.085):
            clothes.x==4?vec3(.19,.125,.084):vec3(.103,.087,.073);
        if(clothes.x==4 || clothes.x==7) hairline-=.025*smoothstep(.026,.082,x);
        base=mix(base,hair*(.84+.27*base),smoothstep(hairline-.006,hairline+.006,h));
        if(bindPoint.y<-.042 && h>1.565 && h<1.712) {
            float eye=length(vec2((x-.031)/.015,(h-1.671)/.006));
            float brow=abs(h-(1.689-.11*(x-.028)));
            if(x>.014 && x<.054) base=mix(base,hair,.78*(1.-smoothstep(.002,.006,brow)));
            base=mix(base,vec3(.11,.075,.048),.9*(1.-smoothstep(.62,1.1,eye)));
            if(clothes.x==4 || clothes.x==9)
                base=mix(base,hair,.52*(1.-smoothstep(1.58,1.63,h-.43*x)));
            if(abs(h-1.615)<.004 && x<.02) base*=vec3(.81,.63,.62);
        }
        if((clothes.x==5 || clothes.x==8) && h>1.707) {
            vec3 cap=clothes.x==5?vec3(.51,.29,.075):vec3(.065,.15,.215);
            if(h<1.733) cap*=.5;
            if(x<.017 && bindPoint.y<-.061 && abs(h-1.746)<.013) cap=vec3(.91,.78,.43);
            base=cap;
        }
    }
    int garment=clothes.x&15;
    bool coat=garment==1, work=garment==2 || resident;
    // A short sleeved base layer remains when the outer garment is removed.
    if(!resident && !work && !coat && (arm?x<.352:h>.95 && h<1.51))
        base=vec3(.37,.44,.49)*(.73+.39*base)*(arm?1.:(h<.99?.78:1.));
    if(!resident && !work && h<.95 && h>.087)
        base=vec3(.20,.23,.25)*(.73+.48*base);
    const vec3 palette[6]=vec3[6](vec3(.32,.40,.20),vec3(.47,.36,.19),
        vec3(.58,.325,.20),vec3(.44,.24,.33),vec3(.18,.315,.46),vec3(.15,.38,.36));
    if(poseMode==3 && texCoord.x< -1.) {
        vec3 wool=resident?palette[clothes.x-4]:(coat?vec3(.66,.255,.115):vec3(.09,.315,.345));
        if(texCoord.x< -4.5) return vec3(.78,.64,.34);
        if(texCoord.x< -3.5) return wool*.42;
        if(texCoord.x< -2.5) return wool*.74;
        if(x<.009 && bindPoint.y<0.) return wool*.35;
        if(!coat && abs(h-1.33)<.022) return vec3(.87,.86,.53);
        return wool*(.97+.03*sin(170.*h+20.*x));
    }
    if((coat || work) && (arm?x<.675:h>(coat?.896:.954) && h<1.54)) {
        vec3 cloth=coat?vec3(.66,.255,.115):vec3(.09,.315,.345);
        if(resident) cloth=palette[clothes.x-4];
        if(arm?x>.622:h<1.01 || x<.013) cloth*=.45;
        if(resident && clothes.x<8 && !arm && h>1.412) cloth*=.68;
        if((garment==2 || (resident && clothes.x>=8)) && (arm?abs(x-.51)<.027:abs(h-1.33)<.022))
            cloth=vec3(.87,.86,.53);
        if(!arm && abs(x-.104)<.057 && abs(h-1.22)<.052 && bindPoint.y<0.)
            cloth*=h>1.25?.57:.85;
        if(!arm && bindPoint.y<0.) {
            if(x<.006) cloth=vec3(.56,.52,.38);
            if(abs(x-.106)<.06 && abs(h-1.244)<.007) cloth*=.42;
            if(abs(x-.106)<.009 && abs(h-1.227)<.009) cloth=vec3(.83,.7,.45);
            if(abs(h-1.443)<.012 && x<.105) cloth*=.58;
        }
        if(!arm && coat && h<.95) cloth*=.56;
        if(arm && x>.612 && x<.622) cloth=vec3(.72,.57,.36);
        if(!arm && bindPoint.y<0. && h>1.34 && x<.164) {
            float seam=abs((h-1.39)-.87*x);
            if(seam<.014) cloth*=.56;
            if(seam<.002) cloth*=1.8;
        }
        if(arm && x>.36 && x<.45 && bindPoint.z>1.41 && bindPoint.y<.014 && bindPoint.x<0.) {
            cloth*=.44;
            if(abs(x-.403)<.023 && abs(h-1.457)<.008) cloth=vec3(.91,.86,.68);
        }
        if(resident && (clothes.x==4 || clothes.x==7) && !arm && h>1.02 && h<1.49 && abs(bindPoint.x-.46*(h-1.24))<.022)
            cloth=vec3(.17,.12,.084);
        base=cloth*(.78+.36*base);
    }
    if(work && h<.955 && h>.042) {
        vec3 pants=resident && clothes.x<8?vec3(.235,.22,.189):vec3(.11,.185,.225);
        if(abs(h-.915)<.028) pants*=.52;
        if(h>.58 && h<.77 && x>.151) pants*=h>.744?.43:.81;
        if(abs(h-.42)<.068 && bindPoint.y<-.026) pants*=.67;
        base=pants*(.85+.45*base);
    }
    if(h<.256 && (resident || clothes.x==3 || (clothes.x&16)!=0))
        base=vec3(.35,.215,.125)*(h<.041?.4:(h>.207?.6:1.));
    if(!resident && h<1.48 && (garment!=0 || h<.92)) {
        if((clothes.x&32)!=0) base*=vec3(.67,.73,.79);
        if((clothes.x&64)!=0) {
            float soil=smoothstep(.3,.95,sin(h*36.+sin(x*63.))*.45+.5);
            base=mix(base,vec3(.27,.19,.12),soil*(h<.4?.42:.20));
        }
    }
    if((clothes.y==1 && arm && bindPoint.x>.48 && x<.62) ||
       (clothes.y==2 && bindPoint.x>0. && h>.292 && h<.455) ||
       (clothes.y==3 && h>1.11 && h<1.235))
        base=vec3(.94,.90,.78)*(.85+.13*sin((arm?x:h)*190.));
    return base;
}
void main() {
    // Only rigid/strap geometry can be the dropped bag. The action during
    // put-down and pickup is locked separately by the world.
    pickId=shadowPass ? 0u : ((poseMode==1 || poseMode==2) ? 32767u : uint(clothes.w));
    if(shadowPass) {
        color=vec4(.025,.03,.035,.36*sunStrength);
    } else {
        float diffuse=max(dot(normalize(worldNormal),normalize(sun)),0.0);
        color=vec4(fabric(texture(albedo,texCoord).rgb)*tint*(.77+.30*diffuse),1);
    }
}
