#include "../SimpleGame/GameSound.h"
#include <vector>
#include <fstream>
#include <iostream>
using namespace GameSound;
using PCM=std::vector<std::int16_t>;

PCM sample(Scene scene,Mask events,float volume=.7f) {
    PCM pcm(Rate*2);
    Mixer m;
    m.render(pcm.data(),Rate,scene,events,volume);
    return pcm;
}

int main(int argc,char** argv) {
    const auto day=sample({},0);
    if(day==sample({1,false,false},0) || day==sample({0,true,false},0)
        || day==sample({0,false,true},0) || sample({},0,0)!=PCM(day.size())) return 1;
    Events events;
    std::vector<PCM> sounds;
    for(int i=0;i<int(Cue::Count);++i) {
        events.emit(Cue(i));
        auto pcm=sample({},events.drain());
        if(events.drain() || pcm==day || std::find(sounds.begin(),sounds.end(),pcm)!=sounds.end()) {
            std::cerr<<"Invalid cue "<<i<<"\n";return 2;
        }
        sounds.push_back(pcm);
    }
    Mixer mixer;
    PCM block(day.size());
    mixer.render(block.data(),720,{},0,.7f);
    mixer.render(block.data()+1440,Rate-720,{},0,.7f);
    if(block!=day) return 3;
    mixer.render(block.data(),Rate,{},0,0);
    if(std::any_of(block.end()-Rate,block.end(),[](int v){return v!=0;})) return 4;

    const Scene storm{0,false,false,1.f,false},roof{0,true,false,1.f,false},shop{0,true,false,1.f,true};
    auto outside=sample(storm,0),inside=sample(roof,0);
    if(outside==day || inside==outside || inside==sample(shop,0) || sample(shop,0,0)!=PCM(day.size())) return 7;
    auto energy=[](const PCM& a,const PCM& b) {
        double sum=0;
        for(size_t i=a.size()/2;i<a.size();++i) {
            const double d=double(a[i])-b[i];
            sum+=d*d;
        }
        return sum;
    };
    if(energy(inside,sample({0,true,false},0))>=energy(outside,day)) return 8;
    Mixer wetMixer;
    wetMixer.render(block.data(),720,storm,0,.7f);
    wetMixer.render(block.data()+1440,Rate-720,storm,0,.7f);
    if(block!=outside) return 9;
    wetMixer.render(block.data(),Rate,shop,bit(Cue::Door),0);
    if(block!=PCM(day.size())) return 10;

    // Optional offline preview. Never open an audio device.
    Mixer preview;
    const Cue sequence[]={Cue::Confirm,Cue::Soil,Cue::Paved,Cue::Gather,Cue::Bag,
        Cue::Craft,Cue::Door,Cue::Indoor,Cue::Repair,Cue::Pump,Cue::Restored};
    constexpr int seconds=16;
    PCM out(seconds*Rate*2);
    for(int s=0;s<seconds;++s)
        preview.render(out.data()+2*Rate*s,Rate,{s>=9?1.f:0.f,s==6 || s==7,s==0},
            s<11?bit(sequence[s]):0,s==15?0.f:.7f);
    int peak=0;
    for(int v:out) peak=(std::max)(peak,std::abs(v));
    if(peak<100 || peak>=32767) return 5;
    if(argc>1) {
        std::ofstream f(argv[1],std::ios::binary);
        auto field=[&](unsigned v,int n){while(n--){f.put(char(v&255));v>>=8;}};
        const unsigned size=unsigned(out.size()*2);
        f.write("RIFF",4);field(36+size,4);f.write("WAVEfmt ",8);
        field(16,4);field(1,2);field(2,2);field(Rate,4);field(Rate*4,4);
        field(4,2);field(16,2);f.write("data",4);field(size,4);
        f.write(reinterpret_cast<const char*>(out.data()),size);
        f.close();if(!f) return 6;
    }
    std::cout<<"PASS "<<sounds.size()<<" cues, scene changes, continuity, mute, peak "<<peak<<"\n";
}
