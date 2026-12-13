#pragma once
// Internal Win32 overlay for SimpleGame.cpp. All saves use the existing atomic world writer.
namespace Session {
enum class View { Playing, Menu, Slots, Options, Journal, Confirm };
enum class Op { None, Save, Load, Restart, Exit };
static View view=View::Playing;
static Op pending=Op::None;
static int slot=0,active=0,selection=0,offset=0;
static bool exitGame=false;
static float nextAuto=0.f;
static std::wstring feedback;
static constexpr int minutes=5;
static const int commands[]={GLFW_KEY_Q,GLFW_KEY_E,GLFW_KEY_F,GLFW_KEY_B,GLFW_KEY_M,GLFW_KEY_F4};
static const int extras[]={GLFW_KEY_F6,GLFW_KEY_F7,GLFW_KEY_F8,GLFW_KEY_F10,GLFW_KEY_F11,GLFW_KEY_F12};
static int bindings[]={0,1,2,3,4,5};
static int scale=100;
static bool simple=true;
static bool paused(){return view!=View::Playing;}
static std::wstring Path(int i,bool create=false) {
    const auto root=PersonalSavePath(create);
    if(root.empty() || i<0 || i>6) return {};
    static const wchar_t* suffix[]={L"",L".2",L".3",L".auto1",L".auto2",L".auto3",L".rest"};
    return root+suffix[i];
}
static unsigned long long Stamp(int i,FILETIME* time=nullptr) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const auto p=Path(i);
    if(p.empty() || !GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&a) ||
       (a.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return 0;
    if(time) *time=a.ftLastWriteTime;
    return (static_cast<unsigned long long>(a.ftLastWriteTime.dwHighDateTime)<<32)|a.ftLastWriteTime.dwLowDateTime;
}
static int Newest(int from,int to) {
    int best=from;
    for(int i=from+1;i<=to;++i) if(Stamp(i)>Stamp(best)) best=i;
    return best;
}
static int OldestAuto() {
    int oldest=3;
    for(int i=4;i<=5;++i) if(Stamp(i)<Stamp(oldest)) oldest=i;
    return oldest;
}
static std::wstring Row(int i) {
    static const wchar_t* names[]={L"직접 저장  1",L"직접 저장  2",L"직접 저장  3",L"자동 저장  1",L"자동 저장  2",L"자동 저장  3",L"수면 저장"};
    FILETIME ft{},local{};SYSTEMTIME st{};
    std::wstring text=names[i];
    if(!Stamp(i,&ft)) return text+L"      빈 칸";
    if(!FileTimeToLocalFileTime(&ft,&local)||!FileTimeToSystemTime(&local,&st)) return text;
    wchar_t date[48]{};
    swprintf_s(date,L"      %04u.%02u.%02u   %02u:%02u",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute);
    return text+date;
}
static void Settings(bool write) {
    const auto root=PersonalSavePath(write);
    if(root.empty())return;
    const auto ini=root+L".ini";
    auto value=[&](const std::wstring& name,int current){
        if(!write) return int(GetPrivateProfileIntW(L"play",name.c_str(),current,ini.c_str()));
        if(!WritePrivateProfileStringW(L"play",name.c_str(),std::to_wstring(current).c_str(),ini.c_str()))
            feedback=L"설정을 저장하지 못했습니다.";
        return current;
    };
    int level=value(L"volume",g_Audio.Level());
    g_Audio.SetLevel(level);
    simple=value(L"simple",int(simple))!=0;
    scale=value(L"scale",scale);
    if(scale!=85 && scale!=100 && scale!=115 && scale!=130) scale=100;
    GameLayout::PreferredScale()=scale*.01f;
    int mask=0;
    for(int i=0;i<6;++i) {
        bindings[i]=value(L"action"+std::to_wstring(i),bindings[i]);
        if(bindings[i]>=0 && bindings[i]<6) mask|=1<<bindings[i];
    }
    if(mask!=63) for(int i=0;i<6;++i) bindings[i]=i;
}
static void Schedule() {nextAuto=g_World->WorldSeconds()+minutes*60.f;}
static void AutoSave(bool wake) {
    if(wake) g_World->SaveGame(Path(6,true),true);
    if(nextAuto==0.f) Schedule();
    if(g_World->WorldSeconds()<nextAuto || g_World->IsIncapacitated() || g_World->BackpackBusy() || g_World->IsSleeping()) return;
    if(g_World->SaveGame(Path(OldestAuto(),true),true)) Schedule();
    else nextAuto=g_World->WorldSeconds()+60.f;
}
}
