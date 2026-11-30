#pragma once
#include <cmath>
#include <array>

// World positions are metres. This camera is independent of asset dimensions.
namespace CameraProjection {
struct Point { float x,y,z; };
inline Point Add(Point a,Point b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Point Scale(Point a,float s) { return {a.x*s,a.y*s,a.z*s}; }
inline float Dot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Point Unit(Point a) { return Scale(a,1.f/std::sqrt(Dot(a,a))); }
struct Frame { Point right,up,eye; };
inline Frame Fixed35() {
    const float radians=35.f*3.14159265359f/180.f;
    const float s=std::sin(radians),c=std::cos(radians),q=.70710678118f;
    return {{q,-q,0},{s*q,s*q,c},{-c*q,-c*q,s}};
}
inline Frame LightFrame(Point direction) {
    const Point eye=Unit(direction);
    const Point right=eye.x*eye.x+eye.y*eye.y<1e-8f?Point{1,0,0}:Unit({-eye.y,eye.x,0});
    const Point up={eye.y*right.z-eye.z*right.y,
        eye.z*right.x-eye.x*right.z,eye.x*right.y-eye.y*right.x};
    return {right,up,eye};
}
inline Frame Sun() { return LightFrame({-.6f,.8f,1.f}); }
inline std::array<float,16> ClipMatrix(Frame f,Point center,float halfWidth,float halfHeight,float depth) {
    // Column-major OpenGL matrix, with points nearer the eye at smaller depth.
    return {{f.right.x/halfWidth,f.up.x/halfHeight,-f.eye.x/depth,0,
        f.right.y/halfWidth,f.up.y/halfHeight,-f.eye.y/depth,0,
        f.right.z/halfWidth,f.up.z/halfHeight,-f.eye.z/depth,0,
        -Dot(f.right,center)/halfWidth,-Dot(f.up,center)/halfHeight,Dot(f.eye,center)/depth,1}};
}
struct Camera {
    Point center={0,0,0};
    float pixelsPerMetre=14.f,zoom=1.f;
    Point Project(Point world) const {
        const auto f=Fixed35();const auto p=Add(world,Scale(center,-1));
        return {Dot(f.right,p)*pixelsPerMetre*zoom,
            Dot(f.up,p)*pixelsPerMetre*zoom,-Dot(f.eye,p)};
    }
    Point GroundAt(float screenX,float screenY) const {
        const auto f=Fixed35();const float scale=pixelsPerMetre*zoom;
        const float delta=screenX/(f.right.x*scale);
        const float sum=(screenY/scale+Dot(f.up,center))/f.up.x;
        // Account for horizontal camera offset independently of the target's height.
        const float offset=center.x-center.y;
        return {(sum+delta+offset)*.5f,(sum-delta-offset)*.5f,0};
    }
    std::array<float,16> Matrix(int width,int height) const {
        return ClipMatrix(Fixed35(),center,width/(2*pixelsPerMetre*zoom),
            height/(2*pixelsPerMetre*zoom),100.f);
    }
};
}
