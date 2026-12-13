#pragma once
#include "GameSound.h"
#include <Windows.h>
#include <mmsystem.h>
#include <atomic>
#include <thread>
#include <system_error>
#include <iostream>
#pragma comment(lib,"winmm.lib")

namespace GameSound {
// Only the worker touches the device and PCM buffers. No audio work runs in
// a window callback. A missing device leaves the game fully playable.
class Output {
    static constexpr int Frames=720;
    std::atomic<Mask> pending{0};
    std::atomic<int> night{0},volume{70},rain{0};
    std::atomic<bool> inside{false},workshop{false},title{true},focused{false},stopping{false};
    HANDLE wake=nullptr;
    std::thread worker;
    void play() {
        WAVEFORMATEX fmt={WAVE_FORMAT_PCM,2,Rate,Rate*4,4,16,0};
        HWAVEOUT device=nullptr;
        if(waveOutOpen(&device,WAVE_MAPPER,&fmt,reinterpret_cast<DWORD_PTR>(wake),0,CALLBACK_EVENT)!=MMSYSERR_NOERROR) {
            std::cerr<<"Audio device unavailable. Continuing silently.\n";
            return;
        }
        struct Buffer { WAVEHDR header{}; std::int16_t pcm[2*Frames]; };
        std::array<Buffer,4> buffers{};
        Mixer mixer;
        bool ok=true;
        for(auto& b:buffers) {
            b.header.lpData=reinterpret_cast<LPSTR>(b.pcm);
            b.header.dwBufferLength=sizeof(b.pcm);
            if(waveOutPrepareHeader(device,&b.header,sizeof(WAVEHDR))!=MMSYSERR_NOERROR) {ok=false;break;}
        }
        int next=0;
        while(ok && !stopping.load()) {
            auto& b=buffers[next];
            if(b.header.dwFlags&WHDR_INQUEUE) {
                WaitForSingleObject(wake,100);
                continue;
            }
            const float level=focused.load()?volume.load()*.01f:0.f;
            const Mask events=pending.exchange(0);
            mixer.render(b.pcm,Frames,{night.load()*.001f,inside.load(),title.load(),
                rain.load()*.001f,workshop.load()},level?events:0,level);
            ok=waveOutWrite(device,&b.header,sizeof(WAVEHDR))==MMSYSERR_NOERROR;
            next=(next+1)%int(buffers.size());
        }
        waveOutReset(device);
        for(auto& b:buffers) if(b.header.dwFlags&WHDR_PREPARED)
            waveOutUnprepareHeader(device,&b.header,sizeof(WAVEHDR));
        waveOutClose(device);
    }
public:
    void start() {
        if(worker.joinable()) return;
        wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(wake) {
            try {worker=std::thread(&Output::play,this);}
            catch(const std::system_error&) {CloseHandle(wake);wake=nullptr;}
        }
    }
    void focus(bool active) { focused=active; }
    int Level() const {return volume.load();}
    void SetLevel(int n) {volume=n==0 || n==35?n:70;}
    void cycle() { volume=volume==70?35:volume==35?0:70; }
    const wchar_t* label() const { if(!worker.joinable()) return L"소리 꺼짐"; return volume==70?L"F3  소리 70%":volume==35?L"F3  소리 35%":L"F3  음소거"; }
    void push(Mask events) { if(events && focused && volume.load()) pending.fetch_or(events); }
    void update(Scene scene,Mask events) {
        title=scene.title;inside=scene.inside;night=int(scene.night*1000);
        rain=int(scene.rain*1000);workshop=scene.workshop;
        push(events);
    }
    ~Output() {
        stopping=true;
        if(wake) SetEvent(wake);
        if(worker.joinable()) worker.join();
        if(wake) CloseHandle(wake);
    }
};
}
