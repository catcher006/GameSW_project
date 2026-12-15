#pragma once
#include "GameSound.h"
#include <Windows.h>
#include <mmsystem.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <system_error>
#include <iostream>
#pragma comment(lib,"winmm.lib")

namespace GameSound {
// Only the worker touches the device and PCM buffers. No audio work runs in
// a window callback. A missing device leaves the game fully playable.
class Output {
    static constexpr int Frames=720;
    // Only exchange the frame snapshot under lock. Device waits and synthesis stay outside.
    std::mutex snapshot;
    Scene current{};
    Mask pending{};
    std::atomic<int> volume{70};
    std::atomic<bool> focused{false},stopping{false};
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
            Scene scene;
            Mask events;
            {
                std::lock_guard<std::mutex> guard(snapshot);
                scene=current;events=pending;pending=0;
            }
            mixer.render(b.pcm,Frames,scene,level?events:0,level);
            ok=waveOutWrite(device,&b.header,sizeof(WAVEHDR))==MMSYSERR_NOERROR;
            next=(next+1)%int(buffers.size());
        }
        waveOutReset(device);
        for(auto& b:buffers) if(b.header.dwFlags&WHDR_PREPARED)
            waveOutUnprepareHeader(device,&b.header,sizeof(WAVEHDR));
        waveOutClose(device);
    }
public:
    Output() {current.title=true;}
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
    void push(Mask events) {
        if(!events || !focused || !volume.load()) return;
        std::lock_guard<std::mutex> guard(snapshot);
        pending|=events;
    }
    void update(Scene scene,Mask events) {
        std::lock_guard<std::mutex> guard(snapshot);
        if(pending) for(int i=0;i<int(Cue::Count);++i)
            if((pending&bit(Cue(i))) && !(events&bit(Cue(i)))) scene.placement[i]=current.placement[i];
        current=scene;
        if(focused && volume.load()) pending|=events;
    }
    ~Output() {
        stopping=true;
        if(wake) SetEvent(wake);
        if(worker.joinable()) worker.join();
        if(wake) CloseHandle(wake);
    }
};
}
