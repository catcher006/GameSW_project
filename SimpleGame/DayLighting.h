#pragma once
#include "CameraProjection.h"
#include <algorithm>
#include <cmath>

// A preview day: 06:00 sunrise, 18:00 sunset. Geography and seasons are deferred.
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
struct Clock {
    float hour=14.f,hoursPerSecond=.2f;
    bool paused=false;
    void Advance(float seconds) { if(!paused && seconds>0) hour=Wrap(hour+seconds*hoursPerSecond); }
};
struct State {
    Point direction,sunColor,ambient,background;
    float strength,lamps;
};
inline State At(float hour) {
    const float angle=(Wrap(hour)-6.f)*3.14159265359f/12.f;
    const Point sun={std::cos(angle),.5f*std::sin(angle),.8660254f*std::sin(angle)};
    const float daylight=Smooth(-.10f,.22f,sun.z),high=Smooth(0,.6f,sun.z);
    const float strength=Smooth(0,.18f,sun.z)*(.55f+.45f*high);
    return {sun,Mix({1.f,.39f,.16f},{1.f,.96f,.87f},high),
        Mix({.013f,.020f,.038f},{.30f,.34f,.39f},daylight),
        Mix({.009f,.015f,.027f},{.16f,.23f,.29f},daylight),strength,1-Smooth(-.06f,.18f,sun.z)};
}
inline std::array<float,16> LampMatrix(Point position) {
    // Downward-facing perspective spotlight, 120-degree cone, 0.2..22 metres.
    const float f=.577350269f,nearPlane=.2f,farPlane=22.f;
    const float a=-(farPlane+nearPlane)/(farPlane-nearPlane),b=-2*farPlane*nearPlane/(farPlane-nearPlane);
    return {{f,0,0,0,0,f,0,0,0,0,a,-1,-position.x*f,-position.y*f,b-a*position.z,position.z}};
}
}
