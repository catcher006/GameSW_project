#version 330

in vec2 v_Uv;
layout(location = 0) out vec4 FragColor;
uniform sampler2D u_Scene;
uniform usampler2D u_Targets;
uniform ivec3 u_Pointer;
uniform sampler2D u_LootAtlas;
uniform ivec4 u_LootHint;
uniform vec4 u_Beam;
uniform float u_BeamLimits[17];

vec3 BrightPass(vec3 color)
{
	float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
	float contribution = max(luminance - 1.0, 0.0) / max(luminance, 0.0001);
	return color * contribution;
}

vec3 DecodeLinear(vec3 color)
{
	// World passes already apply their own highlight shoulder and gamma.
	// Decode only for the light addition; ordinary scene colours round-trip.
	return pow(max(color, vec3(0.0)), vec3(2.2));
}

vec3 SampleBright(vec2 uv)
{
    vec3 sampleColor = texture(u_Scene, uv).rgb;
    // Linear luminance cannot exceed the bloom threshold when every channel is at most one.
    if (all(lessThanEqual(sampleColor, vec3(1.0)))) return vec3(0.0);
    return BrightPass(DecodeLinear(sampleColor));
}

vec3 SampleBloom(vec2 uv, vec3 center)
{
	vec2 texel = 1.0 / vec2(textureSize(u_Scene, 0));
	// A normalized, compact kernel affects highlights without blurring the
	// scene or spreading isolated bright samples into distant ghost images.
	vec3 bloom = BrightPass(center) * 0.25;
	bloom += SampleBright(uv + vec2( texel.x, 0.0)) * 0.125;
	bloom += SampleBright(uv + vec2(-texel.x, 0.0)) * 0.125;
	bloom += SampleBright(uv + vec2(0.0,  texel.y)) * 0.125;
	bloom += SampleBright(uv + vec2(0.0, -texel.y)) * 0.125;
	bloom += SampleBright(uv + vec2( texel.x,  texel.y)) * 0.0625;
	bloom += SampleBright(uv + vec2(-texel.x,  texel.y)) * 0.0625;
	bloom += SampleBright(uv + vec2( texel.x, -texel.y)) * 0.0625;
	bloom += SampleBright(uv + vec2(-texel.x, -texel.y)) * 0.0625;
	return bloom;
}

void main()
{
	vec3 scene = DecodeLinear(texture(u_Scene, v_Uv).rgb);
	vec3 bloom = min(SampleBloom(v_Uv, scene), vec3(0.5)) * 0.05;
	vec3 displayColor = pow(scene + bloom, vec3(1.0 / 2.2));
	if(u_Pointer.x>=0) {
        uint id=texelFetch(u_Targets,u_Pointer.xy,0).r;
        bool inReach=(id&32768u)!=0u || (id==32767u && u_Pointer.z!=0);
        ivec2 here=ivec2(gl_FragCoord.xy);
        if(inReach && texelFetch(u_Targets,here,0).r==id) {
            // Highlight only the visible inner silhouette. Never enlarge the hit area.
            ivec2 hi=textureSize(u_Targets,0)-ivec2(1);
            bool edge=texelFetch(u_Targets,max(here-ivec2(2,0),ivec2(0)),0).r!=id ||
                texelFetch(u_Targets,min(here+ivec2(2,0),hi),0).r!=id ||
                texelFetch(u_Targets,max(here-ivec2(0,2),ivec2(0)),0).r!=id ||
                texelFetch(u_Targets,min(here+ivec2(0,2),hi),0).r!=id;
            displayColor=mix(displayColor,vec3(.56,1.,.84),edge?.68:.14);
        }
    }
    float scale2=dot(u_Beam.zw,u_Beam.zw);
    if(scale2>0.) {
        vec2 offset=(gl_FragCoord.xy-u_Beam.xy)*vec2(1.,1.74345);
        float along=dot(offset,u_Beam.zw)/scale2;
        float side=dot(offset,vec2(-u_Beam.w,u_Beam.z))/scale2;
        float across=abs(side);
        float spot=1.-smoothstep(.13,.46,across/(.48+max(along,0.)));
        float intensity=spot*smoothstep(-.2,.48,along)*(1.-smoothstep(1.4,7.5,along));
        if(intensity>0.) {
            float sampleIndex=clamp(8.+16.*side/max(.25,along),0.,15.999);
            int i=int(sampleIndex);
            float stop=mix(u_BeamLimits[i],u_BeamLimits[i+1],fract(sampleIndex));
            intensity*=1.-smoothstep(max(0.,stop-.17),stop+.14,along);
        }
        displayColor+=intensity*vec3(.42,.39,.29)*(1.-displayColor);
    }
    if(u_LootHint.x!=0 || u_LootHint.w!=0) {
        int row=u_LootHint.x;
        bool farAway=false;
        vec2 anchor=vec2(u_LootHint.yz);
        if(u_LootHint.w!=0) {
            uint raw=texelFetch(u_Targets,u_Pointer.xy,0).r;
            int id=int(raw&32767u);
            if(id>0 && id<u_LootHint.w) {
                int label=int(texelFetch(u_LootAtlas,ivec2(id%256,id/256),0).r*255.+.5);
                if(label>0) {
                    row=label;
                    farAway=(raw&32768u)==0u;
                    anchor=vec2(u_Pointer.xy);
                }
            }
        }
        if(row>0) {
            vec2 size=vec2(textureSize(u_Scene,0));
            float scale=clamp(size.y/850.,1.,2.);
            vec2 halfBox=vec2(103.,farAway?36.:22.);
            float lift=(halfBox.y+38.)*scale;
            bool below=anchor.y+lift+halfBox.y*scale>size.y-6.;
            vec2 center=anchor+vec2(0.,below?-lift:lift);
            vec2 margin=halfBox*scale+6.;
            vec2 p=(gl_FragCoord.xy-clamp(center,margin,max(margin,size-margin)))/scale;
            vec2 q=abs(p)-halfBox+7.;
            float tail=(below?p.y:-p.y)-halfBox.y;
            if(tail>0. && tail<6. && abs((gl_FragCoord.x-anchor.x)/scale)<6.-tail && abs(p.x)<halfBox.x-6.)
                displayColor=mix(displayColor,farAway?vec3(1.,.76,.43):vec3(.49,.95,.81),.86);
            float edge=length(max(q,0.))+min(max(q.x,q.y),0.)-7.;
            if(edge<1.) {
                vec3 ink=farAway?vec3(1.,.76,.43):vec3(.49,.95,.81);
                vec3 bg=vec3(.042,.099,.12);
                vec3 color=mix(bg,ink*.68,smoothstep(-1.8,-.7,edge));
                ivec2 uv=ivec2(floor(vec2(p.x+96.,-p.y+(farAway?29.:16.))));
                if(uv.x>=0 && uv.x<191 && uv.y>=0 && uv.y<32) {
                    float glyph=texelFetch(u_LootAtlas,ivec2(uv.x,128+(row-1)*32+uv.y),0).r;
                    if(uv.x<32 && abs(uv.y-16)<14) color=mix(ink,bg,glyph);
                    else if(uv.x>=150) color=mix(color,ink,glyph*(farAway?.46:1.));
                    else color=mix(color,vec3(.96,1.,.98),glyph);
                } else if(farAway && uv.x>=41 && uv.x<191 && uv.y>=32 && uv.y<60) {
                    float a=texelFetch(u_LootAtlas,ivec2(uv.x,textureSize(u_LootAtlas,0).y-32+uv.y-28),0).r;
                    color=mix(color,ink,a);
                }
                displayColor=mix(displayColor,color,.96*(1.-smoothstep(-.5,.5,edge)));
            }
        }
    }
    FragColor = vec4(clamp(displayColor, 0.0, 1.0), 1.0);
}
