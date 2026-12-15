#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace GameSound {
constexpr int Rate=48000;
enum class Cue { Select, Confirm, Bag, Pickup, Use, Drink, Door, Talk, Inspect,
    Paved, Soil, Indoor, Gather, Craft, Repair, Pump, Restored, Impact, Hurt, Pulse, Charge, Ready, Scan, Wave, Ray, Fall,
    Crunch, Meal, Soup, Wrap, Refill, Splash, Alert, Sweep, Locate, Prime, Focus, Descend,
    Breakup, Deflect, Scorch, Shock, Empty, Ricochet, Board, Depart, Arrive, ExitCar, Route, Indicator, Pedestrian,
    WetStep, UpperFloor, Latch, Slide, Shutter, Seal, Drawer, Metal, Cloth, Glass, Switch, Exchange, Bedding,
    Run, Gravel, Grate, Snow, Fabric, Pack, Hunger, Groan, Sit, Wake, Plastic, Drop, Zip, Search, Battery,
    Cook, Cut, Sew, Salvage, StepA, StepB, StepC, Cough, Sneeze, Yawn, Chew, Snore, Work, Warm, Curt, Refuse,
    Alarmed, Cry, Wounded, LastBreath, Blackout, BootUp, Thunder, Probe, Fault, Spark, Distant, SlideClose,
    DrawerClose, FridgeClose, SeatRise, Leaves, Startle, Count };
static_assert(int(Cue::Count)<=128,"event mask capacity");
struct Placement { float gain=1,pan=0; };
struct Mask {
    std::uint64_t low,high;
    constexpr Mask(std::uint64_t l=0,std::uint64_t h=0):low(l),high(h) {}
    explicit constexpr operator bool() const {return low || high;}
    constexpr bool operator&(Mask b) const {return (low&b.low)||(high&b.high);}
    constexpr bool operator==(Mask b) const {return low==b.low && high==b.high;}
    constexpr Mask operator|(Mask b) const {return {low|b.low,high|b.high};}
    Mask& operator|=(Mask b) {return *this=*this|b;}
};
constexpr Mask bit(Cue cue) {
    return int(cue)<64?Mask(std::uint64_t(1)<<int(cue)):Mask(0,std::uint64_t(1)<<(int(cue)-64));
}

struct Drive {
    float speed=0,level=0,pan=0,approach=0;
};
struct Scene {
    float night=0;
    bool inside=false;
    bool title=false;
    float rain=0;
    bool workshop=false;
    // Own cabin plus the strongest passing source on each side.
    std::array<Drive,3> traffic{};
    float river=0,exertion=0,distress=0;
    bool cooling=false;
    int season=0;
    float wind=0,crowd=0,lamps=0,vent=0,grid=0,pipes=0,danger=0;
    std::array<Drive,3> robots{};
    std::array<Placement,int(Cue::Count)> placement{};

};

// One producer (the world) and a frame-local drain. Repeated events in the
// same tick coalesce. This transient state is never written into a save.
struct Events {
    Mask pending=0;
    std::array<Placement,int(Cue::Count)> placement{};
    void spatial(Cue cue,float gain,float pan) {
        auto& p=placement[int(cue)];
        if(gain<=0 || ((pending&bit(cue)) && p.gain>=gain)) return;
        p={gain,pan};pending|=bit(cue);
    }
    void emit(Cue cue) { placement[int(cue)]={};pending|=bit(cue); }
    Mask drain() { const Mask result=pending;pending=0;return result; }
};

class Mixer {
    struct Voice {
        int age=-1;
        float pitch=1;
        Cue cue=Cue::Select;
        float level=1,pan=0,filter=1,low=0,end=1.6f;
    };
    static float cutoff(Cue c) {
        switch(c) {
        case Cue::Distant:case Cue::Thunder:case Cue::Hunger:return .062f;
        case Cue::Bedding:case Cue::Fabric:case Cue::Sit:case Cue::Pack:case Cue::Cloth:
        case Cue::Snore:case Cue::Sew:case Cue::Yawn:case Cue::Groan:case Cue::LastBreath:return .19f;
        case Cue::Run:case Cue::Soil:case Cue::Indoor:case Cue::Paved:case Cue::StepA:
        case Cue::StepB:case Cue::StepC:case Cue::WetStep:case Cue::Snow:return .34f;
        default:return .83f;
        }
    }
    static float tail(Cue c) {
        switch(c) {
        case Cue::Restored:return 4.f;
        case Cue::Run:case Cue::Paved:case Cue::Indoor:case Cue::Soil:case Cue::Pack:
        case Cue::StepA:case Cue::StepB:case Cue::StepC:case Cue::Switch:return .49f;
        case Cue::Grate:case Cue::Gravel:case Cue::Fabric:case Cue::WetStep:
        case Cue::Snow:case Cue::Leaves:case Cue::UpperFloor:return .82f;
        default:return 1.6f;
        }
    }
    // Keep overlapping tails, with a fixed cost even during a crowd encounter.
    std::array<Voice,24> voices{};
    std::array<unsigned,int(Cue::Count)> variations{};
    std::array<float,4096> reflections{};
    std::uint32_t random=0x8172ea59;
    std::uint64_t cursor=0;
    float breeze[2]={},rustle[2]={},gain=0,night=0,indoors=0,title=0;
    float rain=0.f,machinery=0.f;
    float patter[2]={},roof[2]={};
    struct Motor {
        float speed=0,load=0,level=0,pan=0,phase=0,low=0,high=0,shift=0;
    };
    std::array<Motor,3> motors{};
    float cabin=0,river=0,breath=0,pulse=0,cooler=0,heartPhase=0,lungPhase=0;
    float water[2]={},airway=0;
    float grid=0,lamps=0,vent=0,crowd=0,pipes=0,tension=0,windLevel=0;
    std::array<Motor,3> drives{};
    float glassRing[2]={};
    void city(const Scene& scene,float t,float* out) {
        auto ease=[](float& v,float target) {v+=.00011f*(target-v);};
        ease(grid,scene.grid);ease(vent,scene.vent);ease(crowd,scene.crowd);
        ease(lamps,scene.lamps);ease(pipes,scene.pipes);ease(tension,scene.danger);ease(windLevel,scene.wind);
        float mix=0;
        if(grid>.001f) mix+=grid*(.037f*tone(49,t)+.014f*tone(99,t));
        if(vent>.001f) mix+=vent*(.009f*tone(119,t)+.016f*noise());
        if(lamps>.001f) mix+=lamps*(.007f*tone(121,t)+.002f*tone(242,t));
        if(pipes>.001f) mix+=pipes*(.023f*tone(77,t)*tone(.75f,t)+.043f*noise());
        if(crowd>.001f) for(int i=0;i<4;++i) {
            const float u=std::fmod(t+i*.43f,2.f);
            mix+=crowd*.28f*(call(u,noise(),123.f+i*24.f,19,.47f)+call(u-.49f,noise(),141.f+i*23.f,-16,.32f));
        }
        if(tension>.001f) mix+=tension*(.027f*tone(55,t)+.018f*tone(56,t)+.022f*tone(82.5f,t)*tone(1.5f,t));
        out[0]+=mix;out[1]+=mix;
        for(int i=0;i<3;++i) {
            auto& v=drives[i];const auto& src=scene.robots[i];
            if(!src.level && v.level<.0001f) continue;
            ease(v.level,src.level);ease(v.speed,src.speed);ease(v.pan,src.pan);
            v.phase+=(71+53*i+v.speed*(48+32*i))/Rate;
            if(v.phase>=1) v.phase-=1;
            const float servo=v.level*(.044f*tone(1,v.phase)+.013f*tone(3,v.phase)+
                (i==1?.034f*noise()*v.speed*(.5f+.5f*tone(9,t)):.014f*tone(2,v.phase)*tone(3.f+i,t)));
            out[0]+=servo*(1-v.pan);out[1]+=servo*(1+v.pan);
        }
    }
    // Continuous layers follow the player without retriggering one-shot voices.
    void surroundings(const Scene& scene,float t,float* stereo) {
        river+=.00008f*(scene.river-river);
        cooler+=.00012f*(float(scene.cooling)-cooler);
        breath+=.00005f*(scene.exertion-breath);
        pulse+=.00009f*(scene.distress-pulse);
        if(river>.0001f) for(int ch=0;ch<2;++ch) {
            water[ch]+=.042f*(noise()-water[ch]);
            stereo[ch]+=river*(.135f+.032f*tone(.375f,t+ch))*water[ch]*(1-.8f*cabin);
        }
        float body=0;
        if(cooler>.0001f) body+=cooler*(.013f*tone(56,t)+.005f*tone(112,t)*tone(.625f,t));
        if(pulse>.0001f) {
            heartPhase+=(1.18f+.83f*pulse)/Rate;
            if(heartPhase>=1) heartPhase-=1;
            body+=pulse*(.146f*tap(heartPhase,39,0,27)+.084f*tap(heartPhase-.23f,51,0,34));
        }
        if(breath>.0001f) {
            lungPhase+=(.32f+.48f*breath)/Rate;
            if(lungPhase>=1) lungPhase-=1;
            const float cycle=tone(1,lungPhase);
            airway+=(cycle>0?.21f:.075f)*(noise()-airway);
            body+=breath*cycle*cycle*(cycle>0?.13f:.21f)*airway;
        }
        stereo[0]+=body;stereo[1]+=body;
    }
    void traffic(const Scene& scene,float* out) {
        cabin+=.00028f*(scene.traffic[0].level-cabin);
        for(int i=0;i<3;++i) {
            auto& v=motors[i];
            const auto& target=scene.traffic[i];
            if(!target.level && v.level<.0001f) {v={};continue;}
            v.level+=.0006f*(target.level-v.level);
            v.speed+=.00035f*(target.speed-v.speed);
            v.load+=.00013f*(v.speed-v.load);
            v.pan+=.001f*(target.pan-v.pan);
            v.shift+=.0005f*(target.approach-v.shift);
            const float drive=(std::max)(-1.f,(std::min)(1.f,8.f*(v.speed-v.load)));
            const float rpm=(48.f+132.f*v.speed)*(1.f+.064f*v.shift);
            v.phase+=rpm/Rate;
            if(v.phase>=1) v.phase-=1;
            const float n=noise();
            v.low+=.032f*(n-v.low);
            v.high+=.37f*(n-v.high);
            const float traction=(.035f+.038f*v.speed)*tone(1,v.phase)
                +(.021f+.04f*fmaxf(0,drive))*tone(3,v.phase)
                +(.01f+.032f*fmaxf(0,-drive))*tone(5,v.phase);
            const float road=v.speed*(.24f*v.low+(.036f+.11f*rain)*(v.high-v.low)
                +rain*.043f*(n-v.high));
            const float value=v.level*(traction+road)*(i?1.f-.76f*cabin:1.f)*(1.f-.8f*indoors);
            out[0]+=value*(1-v.pan);out[1]+=value*(1+v.pan);
        }
    }
    float noise() {
        random^=random<<13;random^=random>>17;random^=random<<5;
        return float(random>>8)/8388608.f-1.f;
    }
    static float tone(float hz,float t) { return std::sin(6.283185307f*hz*t); }
    static float bell(float hz,float t,float decay) {
        if(t<0 || t*decay>10) return 0;
        return (tone(hz,t)+.21f*tone(hz*2.006f,t)+.065f*tone(hz*3.97f,t))*
            (std::min)(1.f,t*185.f)*std::exp(-decay*t);
    }
    static float tap(float t,float hz,float grit,float speed) {
        if(t<0 || t*speed>9) return 0;
        return (tone(hz,t)+grit)*(std::min)(1.f,t*1100)*std::exp(-speed*t);
    }
    // Formant-like nonverbal calls. Breath noise carries the attack; pitch falls with the envelope.
    static float call(float t,float n,float hz,float bend,float length) {
        if(t<0 || t>=length) return 0;
        const float u=t/length,env=tone(.5f,u);
        const float phase=(hz+bend*u)*t+.017f*tone(7,t);
        return .061f*env*(tone(1,phase)+.64f*tone(3,phase)+.34f*tone(5,phase)+n*(.27f+.65f*u));
    }
    static float effect(Cue cue,float t,float n) {
        switch(cue) {
        case Cue::Run:return .129f*tap(t,68,n*.39f,23)+.054f*tap(t-.032f,107,n,46);
        case Cue::Gravel:return .102f*tap(t,121,n,39)+.078f*tap(t-.038f,0,n,28)+.041f*tap(t-.083f,498,n,55);
        case Cue::Grate:return .11f*tap(t,118,n,32)+.066f*bell(473,t,14)+.032f*bell(791,t-.028f,17);
        case Cue::Snow:return .065f*tap(t,65,n,24)+.109f*tap(t-.024f,0,n,13)+.028f*tap(t-.052f,785-440*t,n,18);
        case Cue::Fabric:return .039f*tap(t,0,n,12)+.021f*tap(t-.08f,0,n,18);
        case Cue::Pack:return .037f*tap(t,104,n,29)+.023f*bell(620,t-.041f,54);
        case Cue::Hunger:return .057f*tap(t,63+14*tone(4,t),.18f*n,4)+.049f*tap(t-.28f,79-19*t,.13f*n,5);
        case Cue::Groan:return call(t,n,137,-26,.54f);
        case Cue::Sit:return .077f*tap(t,74,.53f*n,14)+.047f*tap(t-.075f,143-87*t,n,11);
        case Cue::Wake:return .068f*tap(t,0,n,5)+call(t-.12f,n,120,19,.38f);
        case Cue::SeatRise:return .063f*tap(t,103+94*t,n,9)+.04f*tap(t-.13f,0,n,16);
        case Cue::Plastic:return .078f*tap(t,464,n,54)+.06f*tap(t-.04f,289,n,33)+.041f*tap(t-.083f,720,n,68);
        case Cue::Drop:return .125f*tap(t,83,n,22)+.07f*tap(t-.123f,126,n,42)+.037f*tap(t-.199f,134,n,58);
        case Cue::Zip:return t<.32f?.081f*n*tone(1.5625f,t)*(.65f+.35f*tone(63+85*t,t)):.052f*tap(t-.32f,459,n,45);
        case Cue::Search:return .065f*tap(t,184,n,22)+.043f*tap(t-.25f,222,n,26)+.041f*tap(t-.4f,0,n,12);
        case Cue::Battery:return .088f*tap(t,324,n,35)+.077f*tap(t-.2f,552,n,45)+.067f*bell(970,t-.27f,16);
        case Cue::Cook:return .112f*tap(t,0,n,2.8f)+.042f*bell(704,t-.07f,18)+.038f*tap(t-.345f,1170,n,58);
        case Cue::Cut:return .103f*tap(t,172,n,42)+.082f*tap(t-.21f,148,n,38)+.057f*tap(t-.32f,0,n,11);
        case Cue::Sew:return .075f*tap(t,0,n,12)+.047f*tap(t-.1f,622,n,58)+.061f*tap(t-.23f,0,n,12)+.039f*tap(t-.32f,518,n,44);
        case Cue::Salvage:return .08f*tap(t,301+717*t,n,4)+.09f*tap(t-.32f,172,n,32)+.053f*bell(927,t-.45f,12);
        case Cue::StepA:return .092f*tap(t,92,n,27)+.044f*tap(t-.056f,0,n,27);
        case Cue::StepB:return .078f*tap(t,162,n,39)+.052f*tap(t-.079f,214,n,36);
        case Cue::StepC:return .104f*tap(t,73,.6f*n,18)+.037f*bell(415,t-.06f,37);
        case Cue::Cough:return call(t,n,155,-41,.16f)+call(t-.23f,n,142,-27,.19f)+.08f*tap(t,0,n,8);
        case Cue::Sneeze:return call(t,n,217,35,.19f)+.162f*tap(t-.216f,0,n,12);
        case Cue::Yawn:return call(t,n,132,36,.63f)+call(t-.56f,n,186,-36,.4f);
        case Cue::Chew:return .041f*tap(t,221,n,44)+.058f*tap(t-.19f,0,n,19)+.044f*tap(t-.37f,159,n,38);
        case Cue::Snore:return .43f*call(t,n,78,7,.7f)+.05f*tap(t-.81f,0,n,4);
        case Cue::Work:return .082f*tap(t,228,n,32)+.073f*tap(t-.31f,305,n,37)+.036f*bell(1189,t-.32f,17);
        case Cue::Warm:return call(t,n,189,24,.19f)+call(t-.18f,n,216,-27,.25f);
        case Cue::Curt:return call(t,n,126,-22,.2f);
        case Cue::Refuse:return call(t,n,151,-15,.13f)+call(t-.18f,n,123,-15,.23f);
        case Cue::Alarmed:return call(t,n,217,76,.24f);
        case Cue::Cry:return 1.38f*call(t,n,395,-89,.62f);
        case Cue::Wounded:return call(t,n,236,-62,.36f);
        case Cue::LastBreath:return call(t,n,128,-35,.73f)+.05f*tap(t-.52f,0,n,3);
        case Cue::Blackout:return .086f*tap(t,288-176*t,n*.2f,6)+.073f*tap(t-.14f,71,n,20);
        case Cue::BootUp:return .059f*bell(392,t,10)+.058f*bell(587,t-.18f,11)+.047f*bell(784,t-.49f,9);
        case Cue::Thunder:return .129f*tap(t,47-8*t,.45f*n,4)+.092f*tap(t-.215f,37,.17f*n,2.7f)+.054f*tap(t-.51f,54,.25f*n,4);
        case Cue::Probe:return .043f*bell(1716-563*t,t,19)+.028f*bell(1473,t-.135f,24);
        case Cue::Fault:return .064f*tap(t,131+72*t,n,24)+.057f*tap(t-.147f,81,n,42);
        case Cue::Spark:return .089f*tap(t,1876,n,66)+.078f*tap(t-.066f,0,n,36);
        case Cue::Distant:return .094f*tap(t,67,.23f*n,9)+.046f*tap(t-.16f,98,.27f*n,7);
        case Cue::SlideClose:return .059f*tap(t,338-292*t,n,5)+.109f*tap(t-.305f,77,n,24);
        case Cue::DrawerClose:return .045f*tap(t,0,n,8)+.109f*tap(t-.152f,135,n,28);
        case Cue::FridgeClose:return .083f*tap(t,0,n,8)+.137f*tap(t-.19f,74,.56f*n,17);
        case Cue::Leaves:return .075f*tap(t,0,n,22)+.064f*tap(t-.047f,0,n,13)+.035f*tap(t-.136f,0,n,25);
        case Cue::Startle:return .094f*tap(t,0,n,9)+call(t,n,162,72,.157f);
        case Cue::WetStep:return .10f*tap(t,76,n,32)+.086f*tap(t-.027f,0,n,14)+.031f*tap(t-.096f,875+820*t,n,52);
        case Cue::UpperFloor:return .12f*tap(t,104,.52f*n,26)+.066f*tap(t-.056f,183,n,32)+.027f*bell(347,t-.079f,21);
        case Cue::Latch:return .133f*tap(t,83,.65f*n,19)+.088f*tap(t-.045f,409,n,54)+.044f*bell(712,t-.077f,43);
        case Cue::Slide:return .061f*tap(t,225+355*t,n,6)+.053f*tap(t-.06f,0,n,7)+.095f*tap(t-.32f,102,n,26);
        case Cue::Shutter:return .088f*tap(t,88+50*t,n,5)+.063f*tap(t-.091f,274,n,27)+.069f*tap(t-.184f,248,n,26)+.109f*tap(t-.314f,63,n,17);
        case Cue::Seal:return .105f*tap(t,104-86*t,n,21)+.077f*tap(t-.039f,0,n,8)+.049f*tap(t-.176f,153,n,23);
        case Cue::Drawer:return .084f*tap(t,156,n,37)+.05f*tap(t-.039f,0,n,8)+.10f*tap(t-.225f,117,.8f*n,29);
        case Cue::Metal:return .083f*tap(t,289,n,37)+.081f*bell(1162,t,14)+.051f*bell(1819,t-.054f,18);
        case Cue::Cloth:return .115f*tap(t,0,n,13)+.074f*tap(t-.084f,0,n,11)+.041f*tap(t-.204f,0,n,20);
        case Cue::Glass:return .091f*bell(1478,t,10)+.048f*bell(2413,t,16)+.062f*bell(1721,t-.078f,11);
        case Cue::Switch:return .084f*tap(t,648,n,84)+.089f*tap(t-.026f,286,n,72);
        case Cue::Exchange:return .051f*tap(t,0,n,12)+.079f*bell(554,t-.056f,13)+.075f*bell(831,t-.177f,11);
        case Cue::Bedding:return .086f*tap(t,0,n,6)+.059f*tap(t-.12f,86-40*t,.5f*n,8)+.052f*tap(t-.34f,0,n,9);
        case Cue::Board:return .084f*tap(t,139,n,22)+.065f*tap(t-.05f,193+305*t,n,5)+.08f*tap(t-.44f,87,n,24);
        case Cue::Depart:return .088f*tap(t,376-252*t,.63f*n,6)+.126f*tap(t-.32f,82,n,21)+.045f*bell(754,t-.38f,16);
        case Cue::ExitCar:return .10f*tap(t,112,n,20)+.065f*tap(t-.09f,159+285*t,n,5)+.088f*tap(t-.55f,89,n,21);
        case Cue::Route:return .078f*bell(617,t,17)+.067f*bell(926,t-.09f,14);
        case Cue::Arrive:return .10f*bell(784,t,8)+.09f*bell(988,t-.13f,9)+.082f*bell(1175,t-.27f,7);
        case Cue::Indicator:return .071f*tap(t,752,.43f*n,96)+.048f*tap(t-.34f,490,.42f*n,92);
        case Cue::Pedestrian:return .09f*(bell(920,t,25)+bell(920,t-.13f,25)+bell(740,t-.26f,22));
        case Cue::Select: return .09f*bell(740,t,43);
        case Cue::Confirm:return .10f*(bell(440,t,12)+bell(659,t-.055f,11));
        case Cue::Bag:return .13f*tap(t,140,1.4f*n,25)+.08f*tap(t-.06f,320,n,50);
        case Cue::Pickup:return .14f*bell(659,t,15)+.11f*bell(988,t-.063f,12);
        case Cue::Use:return .10f*bell(523,t,14)+.12f*bell(784,t-.09f,10);
        case Cue::Drink:return .08f*tap(t,360,n,42)+.14f*tap(t-.33f,178+95*t,.19f*n,19)+.105f*tap(t-.62f,221-60*t,.24f*n,15);
        case Cue::Crunch:return .07f*tap(t,194,n,58)+.16f*tap(t-.34f,165,1.6f*n,44)+.09f*tap(t-.39f,312,n,50)+.06f*tap(t-.59f,119,n,35);
        case Cue::Meal:return .075f*tap(t,120,1.7f*n,15)+.096f*tap(t-.35f,108,.83f*n,25)+.07f*tap(t-.62f,97,.52f*n,21);
        case Cue::Soup:return .046f*bell(1080,t,14)+.087f*tap(t-.27f,312-115*t,n,9)+.1f*tap(t-.61f,137,.24f*n,19);
        case Cue::Wrap:return .084f*tap(t,180,1.6f*n,23)+.058f*tap(t-.19f,242,2*n,11)+.07f*tap(t-.48f,116,n,36);
        case Cue::Refill:return .072f*tap(t,262,n,26)+.065f*tap(t-.08f,380+180*t,1.5f*n,4)+.062f*bell(655,t-.56f,15);
        case Cue::Splash:return .061f*tap(t,207,1.75f*n,9)+.052f*tap(t-.12f,366,.6f*n,16);
        case Cue::Alert:return .085f*(bell(352,t,12)+bell(704,t-.21f,14))+.06f*tap(t,72,n,16);
        case Cue::Sweep:return .09f*tap(t,425+780*t,.24f*n,5)+.071f*bell(1090,t-.28f,19);
        case Cue::Locate:return .068f*(bell(1180,t,16)+bell(790,t-.11f,16)+bell(1180,t-.3f,16));
        case Cue::Prime:return .078f*tap(t,66+145*t,.36f*n,2.8f)+.06f*bell(382,t-.25f,9);
        case Cue::Focus:return .065f*tap(t,310+450*t,.13f*n,2.5f)+.04f*bell(925,t-.34f,12);
        case Cue::Descend:return .065f*tap(t,980-342*t,.26f*n,2.8f)+.07f*tap(t-.35f,158,n,6);
        case Cue::Breakup:return .21f*tap(t,64,1.3f*n,7)+.095f*bell(429,t-.18f,9)+.115f*tap(t-.48f,85,n,12)+.052f*bell(733,t-.77f,10);
        case Cue::Deflect:return .13f*bell(867,t,12)+.14f*tap(t,220,n,17)+.05f*bell(1250,t-.09f,23);
        case Cue::Shock:return .16f*tap(t,84,n,10)+.074f*tap(t-.09f,625,1.6f*n,27);
        case Cue::Scorch:return .14f*tap(t,149,1.3f*n,9)+.063f*tap(t-.12f,405-120*t,n,13);
        case Cue::Empty:return .09f*tap(t,620,.6f*n,59)+.047f*tap(t-.052f,427,n,64);
        case Cue::Ricochet:return .095f*bell(1402,t,18)+.09f*tap(t,287,n,32);
        case Cue::Door:return .16f*tap(t,96,n,17)+.09f*tap(t-.14f,161,n,32);
        case Cue::Talk:return .085f*bell(392,t,14)+.08f*bell(494,t-.08f,14);
        case Cue::Inspect:return .09f*bell(880,t,18)+.07f*bell(1175,t-.07f,14);
        case Cue::Paved:return .118f*tap(t,106,.5f*n,37)+.052f*tap(t-.032f,325,n,60);
        case Cue::Soil:return .073f*tap(t,72,1.35f*n,24)+.038f*tap(t-.05f,152,n,31);
        case Cue::Indoor:return .10f*tap(t,154,.23f*n,24)+.04f*tap(t-.048f,212,n,27);
        case Cue::Gather:return .14f*tap(t,165,n,25)+.09f*tap(t-.14f,231,n,28);
        case Cue::Craft:return .12f*tap(t,224,n,24)+.07f*bell(1160,t,7);
        case Cue::Repair:return .13f*(tap(t,140,n,25)+tap(t-.16f,190,n,25))+.08f*bell(782,t-.17f,9);
        case Cue::Pump:return .12f*tap(t,92,n,14)+.09f*bell(320+240*t,t-.16f,12)+.08f*tap(t-.34f,115,n,15);
        case Cue::Restored:return .10f*(bell(392,t,3)+bell(494,t-.16f,3)+bell(587,t-.32f,3)+bell(880,t-.55f,3));
        case Cue::Scan:return .065f*(bell(680,t,22)+bell(940,t-.14f,21));
        case Cue::Wave:return .17f*tap(t,118,.46f*n,10)+.08f*bell(292,t,10);
        case Cue::Ray:return .13f*tap(t,1020.f-1700.f*t,.48f*n,16)+.05f*bell(1720,t,26);
        case Cue::Fall:return .18f*tap(t,84,1.2f*n,12)+.09f*bell(544,t-.05f,11);
        case Cue::Charge:return .09f*tap(t,425,.7f*n,39)+.056f*bell(675,t-.07f,24);
        case Cue::Ready:return .11f*tap(t,230,n,35)+.055f*bell(890,t,22)+.044f*bell(1335,t-.05f,24);
        case Cue::Pulse:
            return .22f*tap(t,168,1.4f*n,32)+.15f*tap(t,79,.32f*n,14)
                +.075f*bell(1230,t,40)+.05f*tap(t-.064f,355,n,32);
        case Cue::Impact:return .20f*tap(t,128,1.2f*n,29)+.08f*bell(613,t,15);
        case Cue::Hurt:return .22f*tap(t,74,.45f*n,12)+.10f*tap(t-.16f,62,n,16);
        default:return 0;
        }
    }
    // Eight bars in a repeating 32-second phrase. The last notes decay
    // across bar boundaries, with a quieter, sparser arrangement in play.
    float score(float t) const {
        static constexpr float bass[]={110,87.307f,130.813f,98,110,87.307f,73.416f,82.407f};
        static constexpr float melody[]={329.63f,440,523.25f,493.88f,392,329.63f,293.66f,261.63f,
            329.63f,659.25f,587.33f,523.25f,440,392,329.63f,246.94f};
        const int bar=int(t/4);
        const float u=t-bar*4;
        const float swell=tone(.125f,u);
        const float pad=(tone(bass[bar],u)+.46f*tone(bass[bar]*1.5f,u)+.21f*tone(bass[bar]*2.003f,u))*swell*swell;
        const float keys=bell(melody[bar*2],u,2.6f)+(.38f+.62f*title)*bell(melody[bar*2+1],u-1.75f,3.6f);
        return (.036f+.026f*title)*pad+(.043f+.044f*title)*keys;
    }
public:
    void render(std::int16_t* stereo,int frames,Scene scene,Mask cues,float volume) {
        for(int i=0;i<int(Cue::Count);++i) if(cues&bit(Cue(i))) {
            auto* slot=&voices.front();
            for(auto& v:voices) {
                if(v.age<0) {slot=&v;break;}
                if(v.age>slot->age) slot=&v;
            }
            const bool fixed=i<=int(Cue::Confirm) || Cue(i)==Cue::Restored || (i>=int(Cue::Route) && i<=int(Cue::Pedestrian));
            static constexpr float takes[]={1.f,.929f,1.051f,.975f,1.084f};
            const unsigned take=variations[i]++%5;
            *slot={0,fixed?1.f:takes[take]+.012f*noise(),Cue(i),(fixed?1.f:.96f+.06f*noise())*scene.placement[i].gain,scene.placement[i].pan};
            // Distant sources lose high frequencies. Vary the texture between takes.
            slot->filter=cutoff(slot->cue)*(.45f+.55f*scene.placement[i].gain)*(fixed?1.f:.89f+.046f*take);
            slot->end=tail(slot->cue);
        }
        for(int f=0;f<frames;++f,++cursor) {
            // Muting is immediate, resuming fades back in. Keep the score and
            // room filters running so focus changes never restart the scene.
            if(volume<=0.f) gain=0.f;
            else gain+=.002f*(volume-gain);
            night+=.00008f*(scene.night-night);
            indoors+=.00016f*(float(scene.inside)-indoors);
            title+=.00016f*(float(scene.title)-title);
            rain+=.000075f*((scene.title?0.f:scene.rain)-rain);
            machinery+=.00009f*(float(scene.workshop && scene.inside && !scene.title)-machinery);
            const float t=float(cursor%(32*Rate))/Rate;
            float center=score(t);
            float direct=0,side=0;
            for(auto& v:voices) {
                if(v.age<0) continue;
                const float age=v.age++*v.pitch/Rate;
                v.low+=v.filter*(effect(v.cue,age,noise())-v.low);
                const float mono=v.level*v.low*(std::min)(1.f,(std::max)(0.f,(v.end-age)*60.f));
                direct+=mono;side+=mono*v.pan;
                if(age>v.end) v.age=-1;
            }
            reflections[cursor%4096]=direct;
            center+=direct;
            float cars[2]={-side,side};
            traffic(scene,cars);
            surroundings(scene,t,cars);
            city(scene,t,cars);
            const float air=(1-.78f*indoors)*(1-.68f*title);
            const float gust=.19f+.075f*tone(.09375f,t);
            const float chirp=std::fmod(t,8.f);
            const float bird=chirp<.65f?.016f*(bell(1390+580*chirp,chirp,12)+bell(1860-320*chirp,chirp-.24f,13)):0;
            const float cricket=.007f*tone(3680,t)*std::pow((std::max)(0.f,tone(5,t)),4.f)*(.5f+.5f*tone(.5f,t));
            // A running workshop adds a quiet motor and an uneven belt pulse.
            const float belt=machinery>.0001f?std::fmod(t,.5f):0.f;
            const float motor=machinery>.0001f?machinery*(.014f*tone(88,t)+
                .028f*tap(belt,173,.4f*noise(),24)+.017f*tap(belt-.18f,266,noise(),29)+
                .006f*tone(176,t)+.008f*tone(44,t)*tone(1.5f,t)):0.f;
            for(int ch=0;ch<2;++ch) {
                const float n=noise();
                breeze[ch]+=.016f*(n-breeze[ch]);
                rustle[ch]+=.095f*(n-rustle[ch]);
                const float wind=(gust*breeze[ch]+.023f*(rustle[ch]-breeze[ch]))*(1+windLevel)
                    +windLevel*(scene.season==3?.021f*tone(368,t)*tone(.375f,t):.075f*rustle[ch]);
                const float room=.011f*indoors*vent*tone(60,t);
                const float fauna=scene.season==3?0.f:scene.season==2?.055f*gust*(n-rustle[ch]):
                    (1-night)*(ch?.45f:1.f)*bird+night*(ch?1.f:.6f)*cricket+
                    (scene.season==1?.012f*(1-night)*tone(4250,t)*tone(46,t)*(.5f+.5f*tone(.5f,t)):0.f);
                glassRing[ch]*=.992f;
                if(n>.99954f) glassRing[ch]=.043f;
                const float pane=rain*indoors*glassRing[ch]*tone(ch?1282.f:1552.f,t);
                // Sparse droplets excite a separate roof filter per channel.
                // Inside, the sharp spray falls away but the roof is audible.
                patter[ch]*=.996f;
                if(n>.9988f) patter[ch]+=(n-.9988f)*600.f;
                const float spray=.029f*(n-rustle[ch])+.12f*rustle[ch]+.086f*patter[ch]*n;
                roof[ch]+=.068f*(spray-roof[ch]);
                const float shower=rain*((1.f-indoors)*spray+indoors*.87f*roof[ch]);
                const float ambient=pane+.024f*rain*rain*n*(1-.84f*indoors)+air*(wind*(1.f+.31f*rain)+(1.f-.82f*rain)*fauna)+room+motor+shower;
                const float early=reflections[(cursor-(ch?1237:893))%4096];
                const float late=reflections[(cursor-(ch?2879:3557))%4096];
                const float x=gain*(center+ambient*(1-.70f*cabin)+cars[ch]+(.048f+.18f*indoors)*early+(.034f+.102f*indoors)*late);
                stereo[f*2+ch]=std::int16_t(30000*x/(1+std::abs(x)));
            }
        }
    }
};
}
