#pragma once
#include "CameraProjection.h"
#include <algorithm>
#include <cmath>

// Calendar, sky and weather all derive from the same saved world clock.
namespace DayLighting {
using CameraProjection::Point;
inline float Clamp(float value) { return (std::max)(0.f,(std::min)(1.f,value)); }
inline float Smooth(float lo,float hi,float value) {
    const float t=Clamp((value-lo)/(hi-lo));return t*t*(3-2*t);
}
inline Point Mix(Point a,Point b,float t) {
    return CameraProjection::Add(CameraProjection::Scale(a,1-t),CameraProjection::Scale(b,t));
}
inline float Wrap(float hour) { float h=std::fmod(hour,24.f);return h<0?h+24:h; }
// The game starts at 14:00. Rendering and resident schedules share this clock.
constexpr float WorldStartHour=14.f, SecondsPerHour=50.f;
constexpr float SecondsPerDay=24.f*SecondsPerHour;
inline float WorldHour(float seconds) { return Wrap(WorldStartHour+seconds/SecondsPerHour); }
inline float WorldDay(float seconds) { return std::floor((WorldStartHour*SecondsPerHour+seconds)/SecondsPerDay); }
constexpr int DaysPerYear=365;
struct Calendar {
    int year,day,season,seasonDay;
    float sunrise,sunset,summer,autumn,winter,spring=0.f;
    const wchar_t* Name() const {
        static const wchar_t* names[]={L"봄",L"여름",L"가을",L"겨울"};
        return names[season];
    }
};
inline Calendar CalendarAt(float seconds) {
    const int days=int(WorldDay(seconds)),day=days%DaysPerYear;
    const int season=day<92?0:day<184?1:day<275?2:3;
    const int begin[]={0,92,184,275};
    const float phase=(day+WorldHour(seconds)/24.f-45.5f)*(6.283185307f/DaysPerYear);
    const float summer=std::sin(phase),half=8.f+.75f*summer;
    return {days/DaysPerYear+1,day+1,season,day-begin[season]+1,12.5f-half,12.5f+half,
        Smooth(.52f,.99f,summer),Smooth(.52f,.99f,-std::cos(phase)),Smooth(.52f,.99f,-summer),Smooth(.52f,.99f,std::cos(phase))};
}
struct Clock {
    float hour=14.f,hoursPerSecond=.2f;
    bool paused=false;
    void Advance(float seconds) { if(!paused && seconds>0) hour=Wrap(hour+seconds*hoursPerSecond); }
};
struct State {
    Point direction,sunColor,ambient,background;
    float strength,lamps;
    float wetness=0.f,rain=0.f;
    Point seasons{};
};
inline State At(float hour,float sunrise=4.5f,float sunset=20.5f) {
    const float span=sunset-sunrise,elapsed=Wrap(hour-sunrise);
    const float angle=3.14159265359f*(elapsed<span?elapsed/span:1.f+(elapsed-span)/(24.f-span));
    const Point sun={std::cos(angle),.5f*std::sin(angle),.8660254f*std::sin(angle)};
    const float daylight=Smooth(-.10f,.22f,sun.z),high=Smooth(0,.6f,sun.z);
    const float strength=Smooth(0,.18f,sun.z)*(.55f+.45f*high);
    return {sun,Mix({1.f,.39f,.16f},{1.f,.96f,.87f},high),
        Mix({.013f,.020f,.038f},{.30f,.34f,.39f},daylight),
        Mix({.009f,.015f,.027f},{.16f,.23f,.29f},daylight),strength,1-Smooth(-.06f,.18f,sun.z)};
}
// Samples depend only on world seed and saved world time. No mutable random
// stream, catch-up loop or audio clock affects when a shower passes.
struct Weather {
    float cloud=0.f, rain=0.f, wetness=0.f, drift=0.f;
    float snow=0.f;
    Calendar calendar={1,1,0,1,4.5f,20.5f,0,0,0};
};
inline Weather WeatherAt(unsigned seed,float seconds) {
    const float period=6.f*SecondsPerHour;
    const float t=std::fmod(seconds,period);
    const unsigned slot=unsigned(std::fmod(std::floor(seconds/period),16777216.f));
    unsigned hash=seed+0x9e3779b9u*(slot+1u);
    hash^=hash>>16;hash*=0x7feb352du;hash^=hash>>15;hash*=0x846ca68bu;hash^=hash>>16;
    const float start=(1.6f+float(hash%51u)*.02f)*SecondsPerHour;
    const float stop=start+(1.f+float((hash>>8)%61u)*.02f)*SecondsPerHour;
    const float intensity=(slot && hash%5u<2u)?0.f:.65f+.35f*float((hash>>16)&255u)/255.f;
    const float cloud=Smooth(start-45.f,start+5.f,t)*(1.f-Smooth(stop-3.f,stop+47.f,t));
    const float rain=intensity*Smooth(start,start+13.f,t)*(1.f-Smooth(stop-15.f,stop,t));
    const float wet=intensity*Smooth(start,start+24.f,t)*(1.f-Smooth(stop,stop+58.f,t));
    const float drift=((hash>>28)&1u?1.f:-1.f)*(.24f+.065f*std::sin(t*.23f));
    const auto calendar=CalendarAt(seconds);
    const float frozen=Smooth(.42f,.84f,calendar.winter);
    const float shower=Clamp(rain*(1.f+.12f*calendar.summer));
    return {cloud*(intensity>0.f?1.f:.52f),shower*(1.f-frozen),wet*(1.f-.65f*frozen),
            drift,shower*frozen,calendar};
}
inline State WithWeather(float hour,Weather weather) {
    const auto& c=weather.calendar;
    State light=At(hour,c.sunrise,c.sunset);
    // A continuous tint avoids popping at midnight and at season boundaries.
    light.sunColor=Mix(light.sunColor,{1.f,.72f,.48f},.57f*c.autumn);
    light.sunColor=Mix(light.sunColor,{.81f,.90f,1.f},.75f*c.winter);
    light.ambient.x*=1.f+.16f*c.autumn+.08f*c.winter;
    light.ambient.y*=1.f+.08f*c.summer+.12f*c.winter;
    light.ambient.z*=1.f-.12f*c.autumn+.27f*c.winter;
    if(weather.cloud>0.f) {
        const float cloud=weather.cloud;
        light.strength*=1.f-.44f*cloud;
        light.sunColor=Mix(light.sunColor,{.68f,.80f,.94f},cloud*.76f);
        light.ambient=Mix(light.ambient,{light.ambient.x*.88f,light.ambient.y*.95f,light.ambient.z*1.06f},cloud);
        light.background=CameraProjection::Scale(light.background,1.f-.22f*cloud);
    }
    light.wetness=weather.wetness;
    light.rain=weather.rain;
    light.seasons={c.summer,c.autumn,c.winter};
    return light;
}
inline std::array<float,16> LampMatrix(Point position) {
    // Downward-facing perspective spotlight, 120-degree cone, 0.2..22 metres.
    const float f=.577350269f,nearPlane=.2f,farPlane=22.f;
    const float a=-(farPlane+nearPlane)/(farPlane-nearPlane),b=-2*farPlane*nearPlane/(farPlane-nearPlane);
    return {{f,0,0,0,0,f,0,0,0,0,a,-1,-position.x*f,-position.y*f,b-a*position.z,position.z}};
}
}
