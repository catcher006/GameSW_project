#include <Windows.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#include "../../SimpleGame/Dependencies/glew.h"
#include "../../SimpleGame/GlfwWindow.h"
#include "../../SimpleGame/CameraProjection.h"
#include "../../SimpleGame/DayLighting.h"
#include "../../SimpleGame/BackgroundGeometry.h"
#include "../../SimpleGame/BackgroundAppearance.h"
#include "../../SimpleGame/BackgroundRenderer.h"
#include "../../SimpleGame/BackgroundRenderMesh.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <numeric>
#include <limits>

using CameraProjection::Point;
namespace {
using Vertex=Background::RenderVertex;
Background::RenderMesh previewMesh;
std::vector<Vertex>& scene=previewMesh.vertices;
Background::Mesh& groundMesh=previewMesh.ground;
Background::BackgroundRenderer renderer;
CameraProjection::Camera camera;
Background::Space backgroundSpace=Background::CameraStudySpace();
Background::Appearance backgroundLook=Background::DefaultAppearance();
bool backgroundOnly=false,alternateLook=false,picked=false,painterMode=false;
bool futureDesign=false;
Point pickedPoint;
double lastPreparationMs=0;
unsigned painterCacheBuilds=0;
bool lampsEnabled=true;
bool surfaceResponse=true;
bool materialMaps=true;
DayLighting::Clock day;
int width=1280,height=720;
bool shadows=true,showUI=true;
bool redraw=true;
GLuint labelFont=0;
int labelWidth=8;
ULONG_PTR gdiToken=0;
void Require(bool okay,const char* reason) { if(!okay) throw std::runtime_error(reason); }
void CheckGL(const char* stage) {
    const GLenum error=glGetError();
    if(error!=GL_NO_ERROR) throw std::runtime_error(std::string(stage)+": OpenGL error "+std::to_string(error));
}
void Quad(Point a,Point b,Point c,Point d,Point normal,Point color,int material=-1,float repeat=4) {
    Vertex v[4];Point corners[]={a,b,c,d};
    for(int i=0;i<4;i++) v[i]={corners[i],normal,color.x,color.y,color.z,1,
        normal.z>.9f?corners[i].x/repeat:0,normal.z>.9f?corners[i].y/repeat:0,float(material)};
    for(int i:{0,1,2,0,2,3}) scene.push_back(v[i]);
}
void Flat(float x0,float y0,float x1,float y1,float z,Point color,int material=-1,float repeat=4) {
    Quad({x0,y0,z},{x1,y0,z},{x1,y1,z},{x0,y1,z},{0,0,1},color,material,repeat);
}
void Box(float x,float y,float z,float w,float d,float h,Point color,int material=-1) {
    float X=x+w,Y=y+d,Z=z+h;
    Quad({x,y,z},{X,y,z},{X,y,Z},{x,y,Z},{0,-1,0},color,material);
    Quad({X,y,z},{X,Y,z},{X,Y,Z},{X,y,Z},{1,0,0},color,material);
    Quad({X,Y,z},{x,Y,z},{x,Y,Z},{X,Y,Z},{0,1,0},color,material);
    Quad({x,Y,z},{x,y,z},{x,y,Z},{x,Y,Z},{-1,0,0},color,material);
    Flat(x,y,X,Y,Z,color,material);
}
void BuildScene() {
    if(backgroundOnly) {
        renderer.SetScene(backgroundSpace,backgroundLook);previewMesh=renderer.SceneMesh();return;
    }
    previewMesh=Background::BuildRenderMesh(backgroundSpace,backgroundLook);
    // Preserve the earlier camera study, with building work excluded in background mode.
    if(!backgroundOnly) {
    Box(-19,-18,.035f,8,8,6,{.64f,.58f,.47f});
    Box(9,9,.035f,12,8,9,{.57f,.63f,.66f});
    Flat(-19.2f,-18.2f,-10.8f,-9.8f,6.05f,{.19f,.21f,.23f});
    Flat(8.8f,8.8f,21.2f,17.2f,9.05f,{.23f,.25f,.27f});
    // Doors and windows are sized in metres; they are not stretched with buildings.
    for(int building=0;building<2;building++) {
        float x=building?9.f:-19.f,y=building?8.98f:-18.02f;
        for(int floor=0;floor<(building?3:2);floor++) for(int col=0;col<(building?4:3);col++)
            Box(x+.8f+col*2.6f,y,1.05f+floor*3,.0f+1.4f,.015f,1.25f,{.065f,.16f,.20f});
        Box(x+3.1f,y-.008f,.035f,1.1f,.02f,2.2f,{.24f,.18f,.12f});
    }
    }

    previewMesh.layers.resize(scene.size()/3,3);
}
void UploadScene() {if(!backgroundOnly) renderer.SetMesh(previewMesh);}
void Resize(int w,int h) {
    if(w<=0 || h<=0) return;width=w;height=h;
    renderer.Resize(w,h);redraw=true;
}
void Label(float x,float y,const std::string& text) {
    const int available=(std::max)(0,int((width-x-14)/labelWidth));
    const auto clipped=text.substr(0,size_t(available));
    glRasterPos2f(x,y);glListBase(labelFont);
    glCallLists(static_cast<GLsizei>(clipped.size()),GL_UNSIGNED_BYTE,clipped.data());
}
void UI() {
    glUseProgram(0);glBindVertexArray(0);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_TEXTURE_2D);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,0,height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
    glColor3f(.035f,.055f,.07f);glBegin(GL_QUADS);
    const float right=float((std::min)(420,width-12));
    glVertex2f(12,height-12.f);glVertex2f(right,height-12.f);glVertex2f(right,height-(backgroundOnly?264.f:184.f));glVertex2f(12,height-(backgroundOnly?264.f:184.f));glEnd();
    glColor3f(.9f,.94f,.96f);
    Label(26,height-34.f,futureDesign?"FUTURE STREET | Reference design / 35 deg":backgroundOnly?"BACKGROUND | Fixed direction / 35 degrees":"CAMERA STUDY | Fixed direction / 35 degrees");
    Label(26,height-54.f,"Wheel: zoom | WASD: pan | R: reset");
    Label(26,height-74.f,"H: shadows | Tab: labels | Esc: close");
    char info[128];sprintf_s(info,"%d x %d  |  Zoom %.2fx  |  Base 14 px/m",width,height,camera.zoom);Label(26,height-94.f,info);
    Label(26,height-114.f,"Space: pause time | , / .: change hour");
    Label(26,height-134.f,"1: morning  2: noon  3: sunset  4: night");
    int minute=int(day.hour*60.f)%1440;
    sprintf_s(info,"Time %02d:%02d | %s | 24 hours / 120 sec",minute/60,minute%60,day.paused?"PAUSED":"RUNNING");
    Label(26,height-154.f,info);
    Label(26,height-174.f,futureDesign?"F: design | Advanced reference street":backgroundOnly?(alternateLook?"V: restoration | RESTORED road / sidewalk":"V: restoration | RUINED road / sidewalk"):
        alternateLook?"V: materials | Concrete / brick / forest":"V: materials | Asphalt / stone / grass");
    if(backgroundOnly) {
        Label(26,height-194.f,"Click ground: height and walking boundary");
        Label(26,height-214.f,painterMode?"P: renderer | 2D screen composition":"P: renderer | 3D depth buffer");
        Label(26,height-234.f,surfaceResponse?"M: surface | Roughness + micro normals":"M: surface | Previous diffuse lighting");
        Label(26,height-254.f,materialMaps?"N: maps | Independent normal / roughness":"N: maps | Flat normal / constant roughness");
    }
    for(int b=0;b<(backgroundOnly?0:2);b++) {
        Point p=camera.Project(b?Point{15,13,9.5f}:Point{-15,-14,6.5f});
        Label(width*.5f+p.x-48,height*.5f+p.y+10,b?"12 x 8 x 9 m":"8 x 8 x 6 m");
    }
    Label(18,18,futureDesign?"72 x 56 m | Real slabs / recessed drains / planted beds":backgroundOnly?"72 x 56 m | City boundary 48 m | River / bank / greenway":"50 x 50 m study area | Temporary building shapes");
    if(backgroundOnly && !futureDesign) for(int city=0;city<2;city++) {
        const auto p=camera.Project({city?30.f:-30.f,-18,0});
        Label(width*.5f+p.x-24,height*.5f+p.y+12,city?"CITY B":"CITY A");
    }
    if(backgroundOnly && picked) {
        const auto p=camera.Project(pickedPoint);
        const bool walkable=Background::WalkableAt(backgroundSpace,pickedPoint.x,pickedPoint.y);
        glColor3f(walkable?.2f:1.f,walkable?1.f:.25f,.3f);
        const float x=width*.5f+p.x,y=height*.5f+p.y;
        glBegin(GL_LINES);glVertex2f(x-7,y);glVertex2f(x+7,y);glVertex2f(x,y-7);glVertex2f(x,y+7);glEnd();
        sprintf_s(info,"Ground %.2f m | %s",pickedPoint.z,walkable?"WALKABLE":"BLOCKED / WATER");Label(18,38,info);
    }
}
bool PickGround(float screenX,float screenY,Point* result) {
    bool found=false;float nearest=1e9f;
    for(const auto& t:groundMesh) {
        if(t.normal.z<.3f) continue;
        Point screen[3];for(int i=0;i<3;i++) screen[i]=camera.Project({t.points[i].x,t.points[i].y,t.points[i].z});
        const float denominator=(screen[1].y-screen[2].y)*(screen[0].x-screen[2].x)+(screen[2].x-screen[1].x)*(screen[0].y-screen[2].y);
        if(std::abs(denominator)<1e-6f) continue;
        const float a=((screen[1].y-screen[2].y)*(screenX-screen[2].x)+(screen[2].x-screen[1].x)*(screenY-screen[2].y))/denominator;
        const float b=((screen[2].y-screen[0].y)*(screenX-screen[2].x)+(screen[0].x-screen[2].x)*(screenY-screen[2].y))/denominator,c=1-a-b;
        if(a<-.00001f || b<-.00001f || c<-.00001f) continue;
        const float depth=a*screen[0].z+b*screen[1].z+c*screen[2].z;
        if(depth<nearest) {nearest=depth;found=true;*result={a*t.points[0].x+b*t.points[1].x+c*t.points[2].x,
            a*t.points[0].y+b*t.points[1].y+c*t.points[2].y,a*t.points[0].z+b*t.points[1].z+c*t.points[2].z};}
    }return found;
}
void Click(GLFWwindow* window,int button,int action,int) {
    if(!backgroundOnly || button!=GLFW_MOUSE_BUTTON_LEFT || action!=GLFW_PRESS) return;
    double x,y;
    int windowWidth,windowHeight;
    glfwGetCursorPos(window,&x,&y);
    glfwGetWindowSize(window,&windowWidth,&windowHeight);
    if(windowWidth<=0 || windowHeight<=0) return;
    x*=double(width)/windowWidth;
    y*=double(height)/windowHeight;
    if(showUI && x<420 && y<264) return;
    picked=PickGround(float(x)-width*.5f,height*.5f-float(y),&pickedPoint);redraw=true;
}
void Render(bool reverse=false) {
    Background::FrameOptions options;
    options.mode=painterMode?Background::RenderMode::Composition2D:Background::RenderMode::Depth3D;
    options.shadows=shadows;options.lamps=lampsEnabled;options.reverseSubmission=reverse;
    options.surfaceResponse=surfaceResponse;
    options.materialMaps=materialMaps;
    options.toneMap=futureDesign;
    options.antialias=futureDesign;
    renderer.Render(camera,DayLighting::At(day.hour),options);
    glBindFramebuffer(GL_FRAMEBUFFER,renderer.Framebuffer());glViewport(0,0,width,height);
    if(showUI) UI();glFinish();CheckGL("Preview overlay");
    const auto stats=renderer.Stats();lastPreparationMs=stats.painterPreparationMs;painterCacheBuilds=stats.painterCacheBuilds;
}
std::vector<unsigned char> Pixels() {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,renderer.Framebuffer());glReadBuffer(GL_COLOR_ATTACHMENT0);
    std::vector<unsigned char> pixels(size_t(width)*height*4);
    glReadPixels(0,0,width,height,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());return pixels;
}
void SavePixels(const wchar_t* path,std::vector<unsigned char> pixels) {
    Gdiplus::Bitmap image(width,height,width*4,PixelFormat32bppARGB,pixels.data());
    image.RotateFlip(Gdiplus::RotateNoneFlipY);
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    Require(image.Save(path,&png,nullptr)==Gdiplus::Ok,"PNG save failed");
}
void Save(const wchar_t* path) {SavePixels(path,Pixels());}
void Display(GLFWwindow* window) {Render();renderer.CompositeTo(0,width,height);glfwSwapBuffers(window);}
void Wheel(GLFWwindow*,double,double direction) {
    if(direction==0) return;
    camera.zoom=(std::max)(.75f,(std::min)(1.5f,camera.zoom*(direction>0?1.1f:1/1.1f)));redraw=true;
}
void Key(GLFWwindow* window,int key,int,int action,int) {
    if(action!=GLFW_PRESS) return;
    if(key==GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window,GLFW_TRUE);else if(key==GLFW_KEY_R) {camera=CameraProjection::Camera{};if(backgroundOnly) camera.zoom=futureDesign?1.1f:.85f;picked=false;}
    else if(key==GLFW_KEY_H) shadows=!shadows;else if(key==GLFW_KEY_TAB) showUI=!showUI;
    else if(key==GLFW_KEY_SPACE) day.paused=!day.paused;
    else if(key==GLFW_KEY_COMMA || key==GLFW_KEY_PERIOD) {day.hour=DayLighting::Wrap(day.hour+(key==GLFW_KEY_PERIOD?1.f:-1.f));day.paused=true;}
    else if(key>=GLFW_KEY_1 && key<=GLFW_KEY_4) {const float hours[]={8,12,17.5f,22};day.hour=hours[key-GLFW_KEY_1];day.paused=true;}
    else if(backgroundOnly && (key==GLFW_KEY_P)) painterMode=!painterMode;
    else if(backgroundOnly && (key==GLFW_KEY_M)) surfaceResponse=!surfaceResponse;
    else if(backgroundOnly && (key==GLFW_KEY_N)) materialMaps=!materialMaps;
    else if(backgroundOnly && (key==GLFW_KEY_F)) {
        futureDesign=!futureDesign;alternateLook=false;picked=false;
        backgroundSpace=futureDesign?Background::FutureStreetSpace():Background::ValidationSpace();
        backgroundLook=futureDesign?Background::FutureStreetAppearance():Background::ValidationAppearance();BuildScene();
    }
    else if(!futureDesign && (key==GLFW_KEY_V)) {
        alternateLook=!alternateLook;backgroundLook=backgroundOnly?Background::ValidationAppearance(alternateLook):
            alternateLook?Background::AlternateAppearance():Background::DefaultAppearance();
        BuildScene();UploadScene();
    }
    redraw=true;
}
bool Tick(GLFWwindow* window,float elapsed) {
    day.Advance(elapsed);
    bool moved=false;const auto f=CameraProjection::Fixed35();
    for(int key:{GLFW_KEY_W,GLFW_KEY_A,GLFW_KEY_S,GLFW_KEY_D}) if(glfwGetKey(window,key)==GLFW_PRESS) {
        Point step=(key==GLFW_KEY_A || key==GLFW_KEY_D)?f.right:Point{.70710678f,.70710678f,0};
        const float sign=(key==GLFW_KEY_A || key==GLFW_KEY_S)?-1.f:1.f;
        camera.center=CameraProjection::Add(camera.center,CameraProjection::Scale(step,sign*11.25f*elapsed/camera.zoom));moved=true;
    }
    redraw=redraw || moved || !day.paused;
    return moved || !day.paused;
}
void Verify() {
    const auto frame=CameraProjection::Fixed35();
    Require(std::abs(frame.eye.z-std::sin(35.f*3.14159265359f/180))<.00001f,"Wrong camera angle");
    for(float zoom:{.75f,1.f,1.5f}) {
        camera.zoom=zoom;camera.center={3,-7,2};
        for(Point p:std::vector<Point>{{-20,15,0},{4,-3,0},{0,0,0}}) {
            Point screen=camera.Project(p),back=camera.GroundAt(screen.x,screen.y);
            Require(std::abs(back.x-p.x)<.0001f && std::abs(back.y-p.y)<.0001f,"Ground picking mismatch");
        }
    }
    camera=CameraProjection::Camera{};showUI=false;
    Render();const auto regular=Pixels();Render(true);const auto reversed=Pixels();
    int orderChanged=0;for(size_t i=0;i<regular.size();i++) if(std::abs(int(regular[i])-int(reversed[i]))>2) orderChanged++;
    Require(orderChanged<30,("Depth visibility depends on drawing order: "+std::to_string(orderChanged)).c_str());
    shadows=false;Render();const auto unshadowed=Pixels();int shadowChanged=0;
    for(size_t i=0;i<regular.size();i+=4) if(int(unshadowed[i])+int(unshadowed[i+1])+int(unshadowed[i+2])>
        int(regular[i])+int(regular[i+1])+int(regular[i+2])+20) shadowChanged++;
    Require(shadowChanged>1000,"Height-based shadows missing");
    shadows=true;
    const Point before=camera.Project({8,8,6});
    std::vector<unsigned char> baseline;
    for(const auto& size:std::vector<std::pair<int,int>>{{1280,720},{1920,1080},{960,540},{1024,900}}) {
        Resize(size.first,size.second);showUI=false;Render();
        const auto pixels=Pixels();
        if(baseline.empty()) baseline=pixels;
        else {
            int changed=0;
            for(int y=-90;y<90;y++) for(int x=-90;x<90;x++) for(int c=0;c<3;c++) {
                const size_t a=((y+360)*1280+x+640)*4+c,b=((y+height/2)*width+x+width/2)*4+c;
                if(std::abs(int(baseline[a])-int(pixels[b]))>2) changed++;
            }
            Require(changed<100,"Window resize changed world scale or material anchoring");
        }
        const Point after=camera.Project({8,8,6});Require(std::abs(before.x-after.x)<.0001f && std::abs(before.y-after.y)<.0001f,"Resize changed world size");
        showUI=true;Render();wchar_t path[160];swprintf_s(path,L"../Release/camera-preview-%dx%d.png",width,height);Save(path);
    }
    Resize(1280,720);showUI=false;camera.center={5,5,0};Render();const auto shifted=Pixels();
    int anchoredChanged=0;const int shift=int(std::lround(camera.Project({0,0,0}).y));
    // Compare texture pixels away from silhouettes and shadow boundaries.
    for(int y=310;y<330;y++) for(int x=610;x<630;x++) for(int c=0;c<3;c++) {
        size_t a=(y*1280+x)*4+c,b=((y+shift)*1280+x)*4+c;
        if(std::abs(int(baseline[a])-int(shifted[b]))>12) anchoredChanged++;
    }
    Require(anchoredChanged<250,"Texture moved independently of world");
    std::cout<<"PASS: fixed 35-degree camera, ground picking, depth order, height-based shadows ("<<shadowChanged
        <<" pixels), 4 window sizes with constant scale and anchored materials\n";
}
void VerifyLighting() {
    DayLighting::Clock clock;clock.hour=23.9f;clock.Advance(1.f);
    Require(std::abs(clock.hour-.1f)<.0001f,"Midnight clock wrap failed");
    clock.paused=true;clock.Advance(10);Require(std::abs(clock.hour-.1f)<.0001f,"Paused clock advanced");
    const auto morning=DayLighting::At(8),noon=DayLighting::At(12),evening=DayLighting::At(16),night=DayLighting::At(22);
    Require(morning.direction.x>0 && evening.direction.x<0,"Sun did not cross the sky");
    Require(noon.direction.z>morning.direction.z && morning.direction.z>0,"Sun height did not change");
    Require(night.strength==0 && night.lamps>.99f && noon.lamps==0,"Night lighting switch failed");
    for(float hour:{0.f,6.f,12.f,18.f,24.f}) {
        const auto before=DayLighting::At(hour-.001f),after=DayLighting::At(hour+.001f);
        // A 0.002-hour interval can legitimately change a twilight fade by 0.003.
        Require(std::abs(before.strength-after.strength)<.005f && std::abs(before.lamps-after.lamps)<.005f,"Lighting discontinuity at horizon or midnight");
    }
    camera=CameraProjection::Camera{};Resize(1280,720);showUI=false;day.paused=true;
    auto shadowMask=[&](float hour) {
        day.hour=hour;shadows=true;Render();const auto shaded=Pixels();
        shadows=false;Render();const auto clear=Pixels();
        std::vector<unsigned char> mask(size_t(width)*height);
        for(size_t i=0;i<mask.size();i++) {
            const size_t p=i*4;
            mask[i]=(int(clear[p])+int(clear[p+1])+int(clear[p+2])>
                int(shaded[p])+int(shaded[p+1])+int(shaded[p+2])+25)?1:0;
        }
        return mask;
    };
    const auto morningMask=shadowMask(8),eveningMask=shadowMask(16);int moved=0;
    for(size_t i=0;i<morningMask.size();i++) moved+=morningMask[i]!=eveningMask[i];
    Require(moved>2000,"Morning and evening shadow footprints did not move");
    shadows=true;day.hour=22;lampsEnabled=false;Render();const auto dark=Pixels();
    lampsEnabled=true;Render();const auto lit=Pixels();int lampPixels=0;
    for(size_t i=0;i<lit.size();i+=4) if(int(lit[i])+int(lit[i+1])+int(lit[i+2])>
        int(dark[i])+int(dark[i+1])+int(dark[i+2])+35) lampPixels++;
    Require(lampPixels>1000,"Street lamps did not illuminate the scene at night");
    shadows=false;Render();const auto unshadowed=Pixels();int lampShadowPixels=0;
    for(size_t i=0;i<lit.size();i+=4) if(int(unshadowed[i])+int(unshadowed[i+1])+int(unshadowed[i+2])>
        int(lit[i])+int(lit[i+1])+int(lit[i+2])+20) lampShadowPixels++;
    Require(lampShadowPixels>100,"Night lighting has no occlusion shadows");
    shadows=true;Render();const auto still=Pixels();Render();Require(still==Pixels(),"Paused time did not produce a stable frame");
    auto luminance=[](const std::vector<unsigned char>& pixels) {
        long long sum=0;
        for(int y=270;y<450;y++) for(int x=460;x<820;x++) {
            const size_t p=(y*1280+x)*4;sum+=pixels[p]+pixels[p+1]+pixels[p+2];
        }
        return sum;
    };
    day.hour=12;Render();Require(luminance(Pixels())>luminance(lit)*1.4,"Day and night brightness too similar");
    showUI=true;
    const float hours[]={8,12,17.5f,22};const wchar_t* paths[]={L"../Release/lighting-morning.png",L"../Release/lighting-noon.png",L"../Release/lighting-sunset.png",L"../Release/lighting-night.png"};
    for(int i=0;i<4;i++) {day.hour=hours[i];Render();Save(paths[i]);}
    std::cout<<"PASS: clock pause/wrap, continuous dawn/dusk, moving solar shadows ("<<moved
        <<" pixels), night lamps ("<<lampPixels<<" pixels), lamp occlusion ("<<lampShadowPixels<<" pixels), stable paused frames\n";
}
void VerifyBackground() {
    backgroundOnly=true;camera=CameraProjection::Camera{};Resize(1280,720);
    camera.zoom=.85f;backgroundSpace=Background::ValidationSpace();
    day.hour=12;day.paused=true;showUI=false;shadows=true;
    auto rebuild=[&]() {
        BuildScene();UploadScene();
    };
    auto depths=[&]() {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,renderer.Framebuffer());std::vector<float> data(size_t(width)*height);
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,data.data());return data;
    };
    backgroundLook=Background::ValidationAppearance();alternateLook=false;rebuild();renderer.InvalidateShadows();Render();
    const auto geometryBefore=scene;const auto depthBefore=depths();const auto colorBefore=Pixels();
    showUI=true;Render();Save(L"../Release/background-default.png");
    showUI=false;backgroundLook=Background::ValidationAppearance(true);alternateLook=true;rebuild();Render();
    const auto depthAfter=depths();const auto colorAfter=Pixels();
    Require(scene.size()==geometryBefore.size(),"Appearance changed mesh size");
    for(size_t i=0;i<scene.size();i++) Require(scene[i].position.x==geometryBefore[i].position.x &&
        scene[i].position.y==geometryBefore[i].position.y && scene[i].position.z==geometryBefore[i].position.z &&
        scene[i].normal.x==geometryBefore[i].normal.x && scene[i].normal.y==geometryBefore[i].normal.y &&
        scene[i].normal.z==geometryBefore[i].normal.z,"Appearance altered physical geometry");
    Require(depthBefore==depthAfter,"Material swap changed actual GPU depth");
    int changed=0;for(size_t i=0;i<colorBefore.size();i+=4) if(std::abs(int(colorBefore[i])-int(colorAfter[i]))+
        std::abs(int(colorBefore[i+1])-int(colorAfter[i+1]))+std::abs(int(colorBefore[i+2])-int(colorAfter[i+2]))>20) changed++;
    Require(changed>10000,"Material swap did not change the rendered appearance");
    showUI=true;Render();Save(L"../Release/background-alternate.png");
    for(Point p:std::vector<Point>{{0,-8,.04f},{0,17,-.35f},{0,24,-1.1f}}) {
        const auto screen=camera.Project(p);Point back;
        Require(PickGround(screen.x,screen.y,&back),"Ground picking missed connected terrain");
        Require(std::abs(back.x-p.x)<.01f && std::abs(back.y-p.y)<.01f && std::abs(back.z-p.z)<.02f,"Ground picking disagrees with terrain height");
    }
    picked=true;pickedPoint={0,17,-.35f};alternateLook=false;backgroundLook=Background::ValidationAppearance();rebuild();Render();
    Save(L"../Release/background-validation.png");picked=false;
    showUI=false;Render();const auto reference=Pixels();
    for(const auto& size:std::vector<std::pair<int,int>>{{1920,1080},{960,540}}) {
        Resize(size.first,size.second);Render();const auto resized=Pixels();int differing=0;
        for(int y=-90;y<90;y++) for(int x=-90;x<90;x++) for(int c=0;c<3;c++)
            differing+=std::abs(int(reference[((y+360)*1280+x+640)*4+c])-
                int(resized[((y+height/2)*width+x+width/2)*4+c]))>2;
        Require(differing<100,"Connected background changed size when resizing window");
    }
    Resize(1280,720);day.hour=22;Render();const auto night=Pixels();
    lampsEnabled=false;Render();const auto unlit=Pixels();int illuminated=0;
    for(size_t i=0;i<night.size();i+=4) illuminated+=int(night[i])+int(night[i+1])+int(night[i+2])>
        int(unlit[i])+int(unlit[i+1])+int(unlit[i+2])+35;
    Require(illuminated>1000,"Connected background lost night illumination");
    lampsEnabled=true;showUI=true;Render();Save(L"../Release/background-validation-night.png");
    day.hour=12;Render();
    std::cout<<"PASS: background-only preview, material swap ("<<changed<<" pixels), identical mesh and GPU depth\n";
    std::cout<<"PASS: connected 72x56m city boundary, bank/water picking, constant-size window resize, night illumination\n";
}
void CompareRenderers() {
    backgroundOnly=true;backgroundSpace=Background::ValidationSpace();backgroundLook=Background::ValidationAppearance();
    alternateLook=false;camera=CameraProjection::Camera{};camera.zoom=.85f;Resize(1280,720);
    day.paused=true;shadows=true;lampsEnabled=true;picked=false;showUI=false;
    BuildScene();UploadScene();
    renderer.InvalidateShadows();
    int difference[2]={};
    for(int time=0;time<2;time++) {
        day.hour=time==0?12.f:22.f;painterMode=false;Render();const auto reference=Pixels();
        Render(true);const auto reversed=Pixels();int unstable=0;
        for(size_t i=0;i<reference.size();i++) unstable+=std::abs(int(reference[i])-int(reversed[i]))>2;
        Require(unstable<30,"3D connected scene depends on submission order");
        showUI=true;Render();Save(time==0?L"../Release/render-compare-3d.png":L"../Release/render-compare-3d-night.png");
        showUI=false;painterMode=true;Render();const auto composed=Pixels();
        auto heatmap=reference;
        for(size_t i=0;i<reference.size();i+=4) {
            const int delta=std::abs(int(reference[i])-int(composed[i]))+
                std::abs(int(reference[i+1])-int(composed[i+1]))+std::abs(int(reference[i+2])-int(composed[i+2]));
            if(delta>25) {difference[time]++;heatmap[i]=140;heatmap[i+1]=20;heatmap[i+2]=255;}
            else for(int c=0;c<3;c++) heatmap[i+c]=reference[i+c]/3;
        }
        SavePixels(time==0?L"../Release/render-compare-difference.png":L"../Release/render-compare-difference-night.png",std::move(heatmap));
        showUI=true;Render();Save(time==0?L"../Release/render-compare-2d.png":L"../Release/render-compare-2d-night.png");showUI=false;
    }
    day.hour=12;
    const unsigned buildsBefore=painterCacheBuilds;
    for(int view=0;view<2;view++) {
        camera.center=view==0?Point{5,-3,1}:Point{-4,5,0};camera.zoom=view==0?.75f:1.5f;
        Resize(view==0?1280:1024,view==0?720:900);
        painterMode=false;Render();const auto reference=Pixels();painterMode=true;Render();const auto composed=Pixels();
        for(Point world:std::vector<Point>{{0,-8,.04f},{-3,-7,.04f},{4,-9,.04f}}) {
            const auto projectedPoint=camera.Project(world);
            const int x=int(width*.5f+projectedPoint.x),y=int(height*.5f+projectedPoint.y);
            for(int channel=0;channel<3;channel++) {
                const size_t index=(y*width+x)*4+channel;
                Require(std::abs(int(reference[index])-int(composed[index]))<=3,"Cached screen projection diverged after pan/zoom/resize");
            }
        }
    }
    Require(painterCacheBuilds==buildsBefore,"Camera motion rebuilt static painter geometry");
    camera=CameraProjection::Camera{};camera.zoom=.85f;Resize(1280,720);
    std::vector<double> frameMs[2];
    for(int pass=0;pass<2;pass++) {painterMode=pass==1;for(int warm=0;warm<5;warm++) Render();}
    for(int round=0;round<3;round++) for(int turn=0;turn<2;turn++) {
        const int mode=(turn+round)%2;painterMode=mode==1;
        for(int frame=0;frame<20;frame++) {
            const auto start=std::chrono::steady_clock::now();Render();
            frameMs[mode].push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        }
    }
    auto percentile=[](std::vector<double> samples,float p) {std::sort(samples.begin(),samples.end());return samples[size_t((samples.size()-1)*p)];};
    const double depthMedian=percentile(frameMs[0],.5f),depthP95=percentile(frameMs[0],.95f),
        painterMedian=percentile(frameMs[1],.5f),painterP95=percentile(frameMs[1],.95f),preparation=lastPreparationMs;
    std::ofstream output("../Release/render-comparison.json");output.imbue(std::locale::classic());
    output<<"{\n  \"gpu\": \""<<glGetString(GL_RENDERER)<<"\",\n  \"resolution\": [1280,720],\n  \"zoom\": 0.85,\n  \"angleDegrees\": 35,\n  \"samplesPerMode\": 60,\n  \"triangles\": "<<scene.size()/3
        <<",\n  \"sameGeometryMaterialsLighting\": true,\n  \"shared3DShadowPasses\": true,\n  \"fixedCameraCachingVerified\": true,\n  \"measuresExistingFullGame\": false,\n  \"differenceThresholdRgbSum\": 25,\n  \"differentPixelsNoon\": "<<difference[0]<<",\n  \"differentPixelsNight\": "<<difference[1]
        <<",\n  \"depth3D\": {\"medianMs\": "<<depthMedian<<", \"p95Ms\": "<<depthP95<<"},\n  \"composition2D\": {\"medianMs\": "<<painterMedian<<", \"p95Ms\": "<<painterP95
        <<", \"projectionSortUploadOnceMs\": "<<preparation<<", \"cachedProjectionIndexBytes\": "<<scene.size()*(2*sizeof(float)+sizeof(GLuint))<<", \"streamBytesPerStaticFrame\": 0},\n  \"method\": \"warm GPU; cached static 2D projection and order; paused noon; UI and presentation excluded; complete frame with glFinish; 3 alternating rounds\"\n}\n";
    Require(bool(output),"Renderer comparison report could not be saved");
    std::cout<<"COMPARE: triangles="<<scene.size()/3<<" depth3D median/p95="<<depthMedian<<"/"<<depthP95
        <<" ms composition2D median/p95="<<painterMedian<<"/"<<painterP95<<" ms prepare="<<preparation
        <<" ms different pixels noon/night="<<difference[0]<<"/"<<difference[1]<<"\n";
    painterMode=false;showUI=true;
}
void VerifyRendererModule() {
    GLuint target=0,targetTexture=0,foreignVao=0,foreignBuffer=0,foreignSampler=0,unpackBuffer=0;
    glGenFramebuffers(1,&target);glBindFramebuffer(GL_FRAMEBUFFER,target);
    glGenTextures(1,&targetTexture);glBindTexture(GL_TEXTURE_2D,targetTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,targetTexture,0);
    Require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Module test target incomplete");
    glGenVertexArrays(1,&foreignVao);glBindVertexArray(foreignVao);
    glGenBuffers(1,&foreignBuffer);glBindBuffer(GL_ARRAY_BUFFER,foreignBuffer);
    glGenBuffers(1,&unpackBuffer);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,unpackBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER,4096,nullptr,GL_STATIC_DRAW);
    glGenSamplers(1,&foreignSampler);glBindSampler(0,foreignSampler);glBindSampler(3,foreignSampler);glBindSampler(4,foreignSampler);
    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,targetTexture);glUseProgram(0);
    glViewport(3,7,61,45);glEnable(GL_SCISSOR_TEST);glScissor(2,3,8,9);
    glEnable(GL_BLEND);glEnable(GL_CULL_FACE);glDepthFunc(GL_GEQUAL);glFrontFace(GL_CW);
    glEnable(GL_STENCIL_TEST);glStencilFunc(GL_NEVER,1,255);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
    glDepthMask(GL_FALSE);glColorMask(GL_TRUE,GL_FALSE,GL_TRUE,GL_FALSE);glDepthRange(.2,.8);
    glPixelStorei(GL_UNPACK_ALIGNMENT,8);glPixelStorei(GL_UNPACK_ROW_LENGTH,13);glPixelStorei(GL_UNPACK_SKIP_ROWS,2);
    auto preserved=[&]() {
        GLint value=0,viewport[4];GLboolean mask[4],depthMask;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&value);Require(GLuint(value)==target,"Renderer changed caller draw framebuffer");
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&value);Require(GLuint(value)==target,"Renderer changed caller read framebuffer");
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&value);Require(GLuint(value)==foreignVao,"Renderer changed caller vertex array");
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&value);Require(GLuint(value)==foreignBuffer,"Renderer changed caller vertex buffer");
        glGetIntegerv(GL_ACTIVE_TEXTURE,&value);Require(value==GL_TEXTURE1,"Renderer changed active texture");
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&value);Require(GLuint(value)==targetTexture,"Renderer changed caller texture");
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&value);Require(GLuint(value)==unpackBuffer,"Renderer changed image upload buffer");
        glGetIntegerv(GL_UNPACK_ROW_LENGTH,&value);Require(value==13,"Renderer changed image row layout");
        glGetIntegeri_v(GL_SAMPLER_BINDING,0,&value);Require(GLuint(value)==foreignSampler,"Renderer changed caller sampler");
        glGetIntegeri_v(GL_SAMPLER_BINDING,3,&value);Require(GLuint(value)==foreignSampler,"Renderer changed normal-map sampler state");
        glGetIntegeri_v(GL_SAMPLER_BINDING,4,&value);Require(GLuint(value)==foreignSampler,"Renderer changed roughness-map sampler state");
        glGetIntegerv(GL_VIEWPORT,viewport);Require(viewport[0]==3 && viewport[1]==7 && viewport[2]==61 && viewport[3]==45,"Renderer changed caller viewport");
        glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
        Require(!depthMask && mask[0] && !mask[1] && mask[2] && !mask[3],"Renderer changed caller write masks");
        Require(glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND) && glIsEnabled(GL_CULL_FACE),"Renderer changed caller enables");
        GLint polygon[2];glGetIntegerv(GL_POLYGON_MODE,polygon);Require(glIsEnabled(GL_STENCIL_TEST) && polygon[0]==GL_LINE && polygon[1]==GL_LINE,"Renderer changed stencil or polygon mode");
        GLdouble range[2];glGetDoublev(GL_DEPTH_RANGE,range);Require(std::abs(range[0]-.2)<.0001 && std::abs(range[1]-.8)<.0001,"Renderer changed caller depth range");
        CheckGL("Module caller-state preservation");
    };
    Background::BackgroundRenderer module;module.Initialize(64,64);preserved();
    auto space=Background::ValidationSpace();module.SetScene(space,Background::ValidationAppearance());preserved();
    CameraProjection::Camera view;Background::FrameOptions options;options.mode=Background::RenderMode::Composition2D;
    const auto lighting=DayLighting::At(12);module.Render(view,lighting,options);preserved();
    const auto first=module.Stats();
    Require(first.lampShadowPasses==0 && first.painterCacheBuilds==1,
        "Daylight generated unused lamp shadows or skipped the painter cache");
    auto depths=[&]() {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,module.Framebuffer());std::vector<float> values(64*64);
        glReadPixels(0,0,64,64,GL_DEPTH_COMPONENT,GL_FLOAT,values.data());glBindFramebuffer(GL_READ_FRAMEBUFFER,target);return values;
    };
    options.mode=Background::RenderMode::Depth3D;module.Render(view,lighting,options);const auto originalDepth=depths();
    Require(std::count_if(originalDepth.begin(),originalDepth.end(),[](float value){return value<.99f;})>1000,
        "Caller clipping or wireframe state prevented solid background rendering");
    options.shadows=false;
    glClearDepth(.25);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(5000.f,5000.f);
    module.Render(view,lighting,options);preserved();
    Require(depths()==originalDepth,"Skipped sun pass inherited caller depth clear or polygon offset");
    GLdouble callerClear=0;GLfloat callerOffsetFactor=0,callerOffsetUnits=0;
    glGetDoublev(GL_DEPTH_CLEAR_VALUE,&callerClear);
    glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&callerOffsetFactor);
    glGetFloatv(GL_POLYGON_OFFSET_UNITS,&callerOffsetUnits);
    Require(std::abs(callerClear-.25)<.0001 && glIsEnabled(GL_POLYGON_OFFSET_FILL) &&
        callerOffsetFactor==5000.f && callerOffsetUnits==5000.f,
        "Skipped sun pass changed caller depth clear or polygon offset");
    auto night=DayLighting::At(22);
    module.Render(view,night,options);preserved();
    Require(module.Stats().lampShadowPasses==0,"Night with shadows disabled generated lamp shadow passes");
    options.shadows=true;
    module.Render(view,night,options);preserved();
    Require(depths()==originalDepth,"Night scene inherited caller depth clear or polygon offset");
    const unsigned nightPasses=module.Stats().lampShadowPasses;
    Require(nightPasses==2,"First shadowed night frame did not generate both lamp shadows");
    glClearDepth(1);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0,0);
    module.SetAppearance(Background::ValidationAppearance(true));preserved();module.Render(view,night,options);preserved();
    Require(depths()==originalDepth,"Appearance update changed module depth");
    const auto changed=module.Stats();Require(changed.geometryRevision==first.geometryRevision && changed.lampShadowPasses==nightPasses &&
        changed.painterCacheBuilds==first.painterCacheBuilds && changed.appearanceRevision>first.appearanceRevision,"Material update invalidated geometry caches");
    space.props[3].position.x+=2;module.SetScene(space,Background::ValidationAppearance(true));module.Render(view,lighting,options);
    Require(module.Stats().lampShadowPasses==nightPasses,"New daylight scene generated unused lamp shadows");
    module.Render(view,night,options);preserved();
    Require(module.Stats().geometryRevision>changed.geometryRevision && module.Stats().lampShadowPasses==changed.lampShadowPasses+2,"Space update did not regenerate shadows");
    module.CompositeTo(target,64,64);preserved();
    module.Resize(80,48);preserved();module.Render(view,night,options);preserved();
    Require(module.Stats().lampShadowPasses==changed.lampShadowPasses+2,"Resize invalidated static shadows");
    const unsigned color=module.ColorTexture(),framebuffer=module.Framebuffer();
    module.Shutdown();Require(!module.IsInitialized() && !glIsTexture(color) && !glIsFramebuffer(framebuffer),"GPU resources survived module shutdown");preserved();
    module.Shutdown();preserved();
    Background::RendererConfig missing;missing.shaderDirectory="./Shaders/__missing_module_test__";
    bool rejected=false;try {module.Initialize(64,64,missing);} catch(const std::exception&) {rejected=true;}
    Require(rejected && !module.IsInitialized(),"Failed initialization left the module initialized");preserved();
    module.Initialize(64,64);space.props.clear();module.SetScene(space,Background::ValidationAppearance());
    auto verticalSun=lighting;verticalSun.direction={0,0,1};module.Render(view,verticalSun);preserved();
    Require(module.Stats().lampShadowPasses==0,"Scene without lamps generated lamp shadow passes");
    module.Shutdown();preserved();
    glBindFramebuffer(GL_FRAMEBUFFER,0);glBindVertexArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glBindSampler(0,0);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
    glDepthMask(GL_TRUE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthRange(0,1);glDepthFunc(GL_LESS);glFrontFace(GL_CCW);
    glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,0);glActiveTexture(GL_TEXTURE0);
    glDisable(GL_STENCIL_TEST);glStencilFunc(GL_ALWAYS,0,255);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    glDeleteFramebuffers(1,&target);glDeleteTextures(1,&targetTexture);glDeleteVertexArrays(1,&foreignVao);
    GLuint buffers[]={foreignBuffer,unpackBuffer};glDeleteBuffers(2,buffers);glDeleteSamplers(1,&foreignSampler);
    CheckGL("Module test cleanup");
    std::cout<<"PASS: renderer API, caller GL state, material/space/resize cache ownership, compositing, GPU cleanup, initialization recovery, zero lamps and vertical sun\n";
}
void VerifySurfaceResponse() {
    Resize(1280,720);camera=CameraProjection::Camera{};camera.zoom=.85f;showUI=false;
    Background::Space test;test.bounds={-20,-20,20,20};
    test.surfaces.push_back({1,test.bounds,0,Background::Role::Road,Background::Use::Walkable});
    auto look=Background::DefaultAppearance();
    auto& road=look.looks[size_t(Background::Role::Road)];road.cell=-1;road.color={.15f,.15f,.15f};
    road.normalStrength=0;road.roughness=.25f;
    const auto eye=CameraProjection::Fixed35().eye;
    auto light=DayLighting::At(12);light.direction={-eye.x,-eye.y,eye.z};
    light.ambient={.03f,.03f,.03f};light.strength=.6f;light.lamps=0;
    Background::FrameOptions opts;opts.shadows=false;opts.lamps=false;
    auto draw=[&]() {renderer.Render(camera,light,opts);glFinish();return Pixels();};
    auto depths=[&]() {std::vector<float> d(size_t(width)*height);glBindFramebuffer(GL_READ_FRAMEBUFFER,renderer.Framebuffer());
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,d.data());return d;};
    auto difference=[](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b) {
        int count=0;for(size_t i=0;i<a.size();i+=4) count+=std::abs(int(a[i])-int(b[i]))+
            std::abs(int(a[i+1])-int(b[i+1]))+std::abs(int(a[i+2])-int(b[i+2]))>8;return count;};
    renderer.SetScene(test,look);const auto smooth=draw();const auto depth=depths();const auto revision=renderer.Stats().geometryRevision;
    road.roughness=.94f;renderer.SetAppearance(look);const auto rough=draw();
    Require(difference(smooth,rough)>10000,"Roughness did not change the direct light lobe");
    Require(depth==depths() && revision==renderer.Stats().geometryRevision,"Roughness changed physical geometry");
    road.normalStrength=.4f;road.detailMeters=1;renderer.SetAppearance(look);const auto bumped=draw();
    Require(difference(rough,bumped)>1000,"Surface normals did not affect lighting");
    Require(depth==depths(),"Micro normals changed geometry or depth");
    opts.microNormals=false;Require(rough==draw(),"Disabling micro normals did not recover the flat normal result");opts.microNormals=true;
    light.direction={-.7f,.3f,.6f};Require(difference(bumped,draw())>1000,"Surface response did not follow light direction");
    road.roughness=std::numeric_limits<float>::quiet_NaN();bool rejected=false;
    try {renderer.SetAppearance(look);} catch(const std::exception&) {rejected=true;}
    Require(rejected,"Invalid material response was accepted");
    backgroundLook=Background::ValidationAppearance();BuildScene();surfaceResponse=false;day.hour=12;Render();Save(L"../Release/background-surface-before.png");
    surfaceResponse=true;Render();Save(L"../Release/background-surface-after.png");
    day.hour=8;Render();Save(L"../Release/background-surface-morning.png");
    day.hour=22;Render();Save(L"../Release/background-surface-night.png");showUI=true;day.hour=12;
    std::cout<<"PASS: independent roughness and micro normal response, light direction, identical GPU depth, invalid material rejection\n";
}
void VerifyMaterialImages() {
    Resize(1280,720);showUI=false;camera=CameraProjection::Camera{};camera.zoom=1.2f;
    Background::Space flat;flat.bounds={-20,-20,20,20};
    flat.surfaces.push_back({1,flat.bounds,0,Background::Role::Road,Background::Use::Walkable});
    auto appearance=Background::DefaultAppearance();auto& look=appearance.looks[size_t(Background::Role::Road)];
    look={16,{1,1,1},4,.08f,.7f,.25f};
    const auto eye=CameraProjection::Fixed35().eye;auto light=DayLighting::At(12);
    light.direction={-eye.x,-eye.y,eye.z};light.ambient={.04f,.04f,.04f};light.strength=.6f;
    Background::FrameOptions options;options.shadows=false;options.lamps=false;
    auto draw=[&]() {renderer.Render(camera,light,options);glFinish();return Pixels();};
    auto difference=[](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b) {
        int changed=0;for(size_t i=0;i<a.size();i+=4) changed+=std::abs(int(a[i])-int(b[i]))+
            std::abs(int(a[i+1])-int(b[i+1]))+std::abs(int(a[i+2])-int(b[i+2]))>3;return changed;};
    renderer.SetScene(flat,appearance);const auto mapped=draw();
    options.microNormals=false;const auto flatNormal=draw();Require(difference(mapped,flatNormal)>500,"Authored normal map did not affect light");
    options.materialMaps=false;Require(difference(flatNormal,draw())>1000,"Authored roughness map did not affect light");
    options.materialMaps=true;options.microNormals=true;look.cell=17;renderer.SetAppearance(appearance);
    Require(difference(mapped,draw())>10000,"Restored single-material image did not replace ruined image");
    // Force the coarsest mip, then compare the rendered center with the CPU cell mean.
    // A quadrant atlas mip would mix unrelated materials and fail this comparison.
    light.ambient={1,1,1};light.strength=0;options.surfaceResponse=false;
    const auto paths=Background::PreviewAtlasPaths();
    for(int cell:{0,1,10}) {
        look.cell=cell;look.repeatMeters=.00001f;renderer.SetAppearance(appearance);const auto image=draw();
        Gdiplus::Bitmap source(paths[cell/4]);const int size=int(source.GetWidth())/2;
        double sum[3]={};int samples=0;
        for(int y=0;y<size;y+=4) for(int x=0;x<size;x+=4) {
            Gdiplus::Color color;source.GetPixel((cell%2)*size+x,((cell%4)/2)*size+y,&color);
            const int channels[]={color.GetBlue(),color.GetGreen(),color.GetRed()};
            for(int c=0;c<3;c++) {const double encoded=channels[c]/255.;sum[c]+=encoded<=.04045?encoded/12.92:std::pow((encoded+.055)/1.055,2.4);}
            samples++;
        }
        for(int c=0;c<3;c++) {
            const double expected=std::pow(sum[c]/samples,1/2.2)*255;
            Require(std::abs(expected-image[(size_t(height/2)*width+width/2)*4+c])<9,"Distant mip mixed another material");
        }
    }
    camera=CameraProjection::Camera{};camera.zoom=.85f;materialMaps=true;surfaceResponse=true;day.hour=12;
    alternateLook=false;backgroundLook=Background::ValidationAppearance();BuildScene();Render();Save(L"../Release/background-pilot-ruined.png");
    alternateLook=true;backgroundLook=Background::ValidationAppearance(true);BuildScene();Render();Save(L"../Release/background-pilot-restored.png");
    day.hour=22;Render();Save(L"../Release/background-pilot-night.png");
    alternateLook=false;backgroundLook=Background::ValidationAppearance();BuildScene();day.hour=12;showUI=true;
    std::cout<<"PASS: authored normal/roughness response, restored images, isolated legacy material mips (no neighboring-cell bleed)\n";
}
void VerifyFutureStreet() {
    backgroundOnly=true;futureDesign=true;showUI=false;painterMode=false;shadows=true;
    camera=CameraProjection::Camera{};camera.zoom=1.1f;day.hour=10;
    backgroundSpace=Background::FutureStreetSpace();backgroundLook=Background::FutureStreetAppearance();BuildScene();Render();
    const auto base=Pixels();Save(L"../Release/future-street-reference.png");
    Render(true);const auto reversed=Pixels();int unstable=0;
    for(size_t i=0;i<base.size();i++) unstable+=std::abs(int(base[i])-int(reversed[i]))>2;
    Require(unstable<60,"Future street has overlapping coplanar geometry");
    day.hour=22;Render();Save(L"../Release/future-street-night.png");
    camera.zoom=1.5f;camera.center={-16,-10,0};day.hour=10;Render();Save(L"../Release/future-street-detail.png");
    Require(Background::WalkableAt(backgroundSpace,0,-4),"Reference junction is blocked");
    Require(!Background::WalkableAt(backgroundSpace,-25,-21),"Raised planter ignored solid ground");
    camera.center={0,0,0};camera.zoom=1.1f;showUI=true;Render();Save(L"../Release/future-street-ui.png");
    std::cout<<"PASS: reference street slabs, recessed drains, planted-bed collision, stable depth order and night scene ("<<scene.size()/3<<" triangles)\n";
}
void InitializeLabelFont() {
    HDC dc=wglGetCurrentDC();
    HFONT font=CreateFontW(-13,8,0,0,FW_NORMAL,FALSE,FALSE,FALSE,ANSI_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,FIXED_PITCH|FF_MODERN,L"Courier New");
    Require(font!=nullptr,"Preview font creation failed");
    HGDIOBJ previous=SelectObject(dc,font);
    TEXTMETRICW metrics{};
    if(GetTextMetricsW(dc,&metrics)) labelWidth=metrics.tmAveCharWidth;
    labelFont=glGenLists(128);
    const bool ready=labelFont && wglUseFontBitmapsW(dc,32,95,labelFont+32);
    SelectObject(dc,previous);
    DeleteObject(font);
    Require(ready,"Preview font initialization failed");
}
void Initialize() {
    Gdiplus::GdiplusStartupInput input;
    Require(Gdiplus::GdiplusStartup(&gdiToken,&input,nullptr)==Gdiplus::Ok,"Screenshot encoder initialization failed");
    InitializeLabelFont();
    renderer.Initialize(width,height);BuildScene();UploadScene();
}
void Cleanup() {
    if(labelFont) glDeleteLists(labelFont,128);
    renderer.Shutdown();if(gdiToken) {Gdiplus::GdiplusShutdown(gdiToken);gdiToken=0;}
}

}
int main(int argc,char** argv) {
    try {
        const bool verify=argc>1 && std::strcmp(argv[1],"--verify")==0;
        futureDesign=argc>1 && std::strcmp(argv[1],"--future")==0;
        backgroundOnly=futureDesign || (argc>1 && std::strcmp(argv[1],"--background")==0);
        if(backgroundOnly) {backgroundSpace=futureDesign?Background::FutureStreetSpace():Background::ValidationSpace();
            backgroundLook=futureDesign?Background::FutureStreetAppearance():Background::ValidationAppearance();camera.zoom=futureDesign?1.1f:.85f;}
        if(futureDesign) {day.hour=10;day.paused=true;}
        GlfwWindow context(width,height,"Camera preview - fixed 35 degrees",!verify);
        GLFWwindow* window=context.Get();
        Require(window!=nullptr,"Window creation failed");
        struct PreviewCleanup { ~PreviewCleanup() { Cleanup(); } } cleanup;
        glfwGetFramebufferSize(window,&width,&height);
        glewExperimental=GL_TRUE;Require(glewInit()==GLEW_OK,"OpenGL initialization failed");
        while(glGetError()!=GL_NO_ERROR) {}
        std::cout<<"GPU: "<<glGetString(GL_RENDERER)<<"\n";Initialize();
        if(verify) {Verify();VerifyLighting();VerifyBackground();CompareRenderers();VerifyRendererModule();VerifySurfaceResponse();VerifyMaterialImages();VerifyFutureStreet();}
        else {
            glfwSetFramebufferSizeCallback(window,[](GLFWwindow*,int w,int h) {Resize(w,h);});
            glfwSetWindowRefreshCallback(window,[](GLFWwindow*) {redraw=true;});
            glfwSetKeyCallback(window,Key);
            glfwSetScrollCallback(window,Wheel);
            glfwSetMouseButtonCallback(window,Click);
            double previous=glfwGetTime();
            while(!glfwWindowShouldClose(window)) {
                if(glfwGetWindowAttrib(window,GLFW_ICONIFIED)) {
                    glfwWaitEvents();
                    previous=glfwGetTime();
                    continue;
                }
                const double now=glfwGetTime();
                const bool animate=Tick(window,float((std::min)(.1,now-previous)));
                previous=now;
                if(redraw) {redraw=false;Display(window);}
                if(animate) glfwWaitEventsTimeout(.016);
                else glfwWaitEvents();
            }
        }
        return 0;
    } catch(const std::exception& error) {std::cerr<<"Camera preview: "<<error.what()<<"\n";return 1;}
}
