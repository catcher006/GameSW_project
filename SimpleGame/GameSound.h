#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace GameSound {
constexpr int Rate=48000;
enum class Cue { Select, Confirm, Bag, Pickup, Use, Drink, Door, Talk, Inspect,
    Paved, Soil, Indoor, Gather, Craft, Repair, Pump, Restored, Impact, Hurt, Pulse, Charge, Ready, Scan, Wave, Ray, Fall, Count };
using Mask=std::uint32_t;
static_assert(int(Cue::Count)<32,"event mask capacity");
constexpr Mask bit(Cue cue) { return Mask(1)<<int(cue); }

struct Scene {
    float night=0;
    bool inside=false;
    bool title=false;
    float rain=0;
    bool workshop=false;
};

// One producer (the world) and a frame-local drain. Repeated events in the
// same tick coalesce. This transient state is never written into a save.
struct Events {
    Mask pending=0;
    void emit(Cue cue) { pending|=bit(cue); }
    Mask drain() { const Mask result=pending;pending=0;return result; }
};

class Mixer {
    struct Voice { int age=-1;float pitch=1; };
    std::array<Voice,int(Cue::Count)> voices{};
    std::uint32_t random=0x8172ea59;
    std::uint64_t cursor=0;
    float breeze[2]={},rustle[2]={},gain=0,night=0,indoors=0,title=0;
    float rain=0.f,machinery=0.f;
    float patter[2]={},roof[2]={};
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
    static float effect(Cue cue,float t,float n) {
        switch(cue) {
        case Cue::Select: return .09f*bell(740,t,43);
        case Cue::Confirm:return .10f*(bell(440,t,12)+bell(659,t-.055f,11));
        case Cue::Bag:return .13f*tap(t,140,1.4f*n,25)+.08f*tap(t-.06f,320,n,50);
        case Cue::Pickup:return .14f*bell(659,t,15)+.11f*bell(988,t-.063f,12);
        case Cue::Use:return .10f*bell(523,t,14)+.12f*bell(784,t-.09f,10);
        case Cue::Drink:return .12f*bell(370+410*t,t,20)+.10f*bell(480+260*t,t-.14f,20);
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
            voices[i]={0,(i>=int(Cue::Paved) && i<=int(Cue::Gather))?1.f+.07f*noise():1.f};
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
            for(int i=0;i<int(Cue::Count);++i) {
                auto& v=voices[i];
                if(v.age<0) continue;
                const float age=v.age++*v.pitch/Rate;
                center+=effect(Cue(i),age,noise());
                if(age>(Cue(i)==Cue::Restored?4.f:1.6f)) v.age=-1;
            }
            const float air=(1-.78f*indoors)*(1-.68f*title);
            const float gust=.19f+.075f*tone(.09375f,t);
            const float chirp=std::fmod(t,8.f);
            const float bird=chirp<.65f?.016f*(bell(1390+580*chirp,chirp,12)+bell(1860-320*chirp,chirp-.24f,13)):0;
            const float cricket=.007f*tone(3680,t)*std::pow((std::max)(0.f,tone(5,t)),4.f)*(.5f+.5f*tone(.5f,t));
            // A running workshop adds a quiet motor and an uneven belt pulse.
            const float motor=machinery>.0001f?machinery*(.014f*tone(88,t)+
                .006f*tone(176,t)+.008f*tone(44,t)*tone(1.5f,t)):0.f;
            for(int ch=0;ch<2;++ch) {
                const float n=noise();
                breeze[ch]+=.016f*(n-breeze[ch]);
                rustle[ch]+=.095f*(n-rustle[ch]);
                const float wind=gust*breeze[ch]+.023f*(rustle[ch]-breeze[ch]);
                const float room=.011f*indoors*tone(60,t);
                const float fauna=(1-night)*(ch?.45f:1.f)*bird+night*(ch?1.f:.6f)*cricket;
                // Sparse droplets excite a separate roof filter per channel.
                // Inside, the sharp spray falls away but the roof is audible.
                patter[ch]*=.996f;
                if(n>.9988f) patter[ch]+=(n-.9988f)*600.f;
                const float spray=.029f*(n-rustle[ch])+.12f*rustle[ch]+.086f*patter[ch]*n;
                roof[ch]+=.068f*(spray-roof[ch]);
                const float shower=rain*((1.f-indoors)*spray+indoors*.87f*roof[ch]);
                const float ambient=air*(wind*(1.f+.31f*rain)+(1.f-.82f*rain)*fauna)+room+motor+shower;
                const float x=gain*(center+ambient);
                stereo[f*2+ch]=std::int16_t(30000*x/(1+std::abs(x)));
            }
        }
    }
};
}
