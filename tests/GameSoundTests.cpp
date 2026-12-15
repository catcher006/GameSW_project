#include "../SimpleGame/GameSound.h"
#include <vector>
#include <fstream>
#include <string>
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
    // Repeated actions must vary while remaining independent of audio block boundaries.
    Scene cabin{},left{},right{};
    cabin.traffic[0]={.85f,1.f,0,0};
    left.traffic[1]={.7f,.85f,-.8f,.7f};
    right.traffic[2]={.7f,.85f,.8f,-.7f};
    auto drive=sample(cabin,0),nearLeft=sample(left,0),nearRight=sample(right,0);
    auto sideEnergy=[&](const PCM& data,int side) {
        double energy=0;
        for(size_t i=side;i<data.size();i+=2) energy+=double(data[i])*data[i];
        return energy;
    };
    if(sideEnergy(nearLeft,0)<=sideEnergy(nearLeft,1) || sideEnergy(nearRight,1)<=sideEnergy(nearRight,0)) return 13;
    cabin.rain=1.f;
    if(drive==day || sample(cabin,0)==drive || sample(cabin,0,0)!=PCM(day.size())) return 14;
    const Mask both=bit(Cue::Select)|bit(Cue::Run)|bit(Cue::Startle);
    if(!(both&bit(Cue::Run)) || !(both&bit(Cue::Select)) || !(both&bit(Cue::Startle))) return 15;
    Scene spatial{};
    spatial.placement[int(Cue::StepB)]={1.f,-.85f};
    auto foot=sample(spatial,bit(Cue::StepB));
    if(sideEnergy(foot,0)<=sideEnergy(foot,1)) return 16;
    Scene city{};
    city.grid=city.crowd=city.vent=city.lamps=city.pipes=city.danger=1;
    city.exertion=city.distress=city.river=1;city.cooling=true;
    city.robots[1]={1,1,.8f,0};
    if(sample(city,0)==day || sample(city,both,0)!=PCM(day.size())) return 17;
    for(int i=1;i<=3;++i) {
        Scene season{};season.season=i;season.wind=.6f;
        if(sample(season,0)==day) return 18;
    }
    Mixer a,b;
    PCM stereoA(2*Rate),stereoB(2*Rate);
    a.render(stereoA.data(),Rate,city,both,.7f);
    b.render(stereoB.data(),721,city,both,.7f);
    b.render(stereoB.data()+1442,Rate-721,city,0,.7f);
    if(stereoA!=stereoB) return 19;
    Mixer repeated,split;
    PCM full(2*Rate),pieces(full.size());
    const Mask stacked=bit(Cue::Pulse)|bit(Cue::Breakup)|bit(Cue::Impact);
    for(int offset=0;offset<Rate;offset+=Rate/4) {
        repeated.render(full.data()+2*offset,Rate/4,{},stacked,.7f);
        split.render(pieces.data()+2*offset,720,{},stacked,.7f);
        split.render(pieces.data()+2*offset+1440,Rate/4-720,{},0,.7f);
    }
    if(full!=pieces || std::equal(full.begin(),full.begin()+Rate/2,full.begin()+Rate/2)) return 12;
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
    if(argc>2 && std::string(argv[2])=="traffic") {
        Mixer drivePreview;
        for(int frame=0;frame<seconds*100;++frame) {
            Scene scene{};
            Mask events=0;
            if(frame<400) {
                const float x=(frame-200)*.024f;
                const float d=sqrtf(1+x*x);
                scene.traffic[x<0?1:2]={.81f,.87f/(d*d),.84f*x/d,-.81f*x/d};
            } else if(frame<1500) {
                if(frame==400) events=bit(Cue::Board);
                if(frame==480) events=bit(Cue::Route);
                if(frame==550) events=bit(Cue::Depart);
                if(frame>=550) {
                    const float speed=frame<850?(frame-550)/300.f:frame<1200?1.f:(1500-frame)/300.f;
                    scene.traffic[0]={speed,1,0,0};
                }
                if(frame==780 || frame==846 || frame==912) events=bit(Cue::Indicator);
                if(frame>970) scene.rain=.88f;
                if(frame==1200) events=bit(Cue::Pedestrian);
            } else if(frame==1500) events=bit(Cue::Arrive)|bit(Cue::ExitCar);
            drivePreview.render(out.data()+frame*2*(Rate/100),Rate/100,scene,events,.9f);
        }
    }
    if(argc>2 && std::string(argv[2])=="six") {
        using C=Cue;
        constexpr int length=48;
        out.resize(length*Rate*2);
        const C cues[length]={
            C::Paved,C::Soil,C::Gravel,C::Grate,C::UpperFloor,C::WetStep,C::Groan,C::Wake,
            C::Zip,C::Drawer,C::Glass,C::Metal,C::Cloth,C::Plastic,C::Battery,C::Cook,
            C::StepA,C::StepB,C::Warm,C::Exchange,C::Chew,C::Yawn,C::Cough,C::Refuse,
            C::BootUp,C::Slide,C::Seal,C::Pump,C::Work,C::Shutter,C::Blackout,C::Door,
            C::Soil,C::Gather,C::Leaves,C::Snow,C::WetStep,C::Thunder,C::Indoor,C::FridgeClose,
            C::Probe,C::Locate,C::Fault,C::Distant,C::Ray,C::Breakup,C::Spark,C::Salvage};
        Mixer demo;
        for(int f=0;f<length*100;++f) {
            const int s=f/100;
            Scene scene{};
            Mask notes=f%100==0?bit(cues[s]):Mask{};
            if(s<6 && f%100==50) notes=bit(cues[s]);
            if(s>=3 && s<6 && f%25==0) notes|=bit(C::Run)|bit(C::Pack);
            if(s<7) scene.exertion=s/7.f;
            if(s==6) scene.distress=1;
            if(s>=16 && s<24) {
                scene.crowd=.7f;
                scene.placement[int(cues[s])]={1,s%2?.59f:-.59f};
            }
            if(s>=24 && s<30) {
                scene.grid=.65f;scene.vent=1;scene.inside=true;
                scene.cooling=s>=26;scene.pipes=s==27;scene.workshop=s>=28;
            }
            if(s>=32 && s<40) {
                scene.season=s<36?s-32:1;scene.rain=s>=36?.95f:0.f;
                scene.wind=.8f;scene.inside=s>=38;
            }
            if(s>=40 && s<46) {
                scene.danger=.9f;scene.robots[(s-40)/2]={.7f,.9f,(s-43)*.21f,0};
            }
            const float gain=f>4750?(4800-f)/50.f:1.f;
            demo.render(out.data()+f*2*(Rate/100),Rate/100,scene,notes,.87f*gain);
        }
    }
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
