#include <Windows.h>
#include <chrono>
#include <iostream>
#include <fstream>
#include <vector>
#include "../SimpleGame/Renderer.h"
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/Dependencies/freeglut.h"
struct WorldExplorationTests {
    static void Position(PrototypeWorld& world,int district) {
        world.m_PlayerX=world.m_CameraX=float(world.m_StartX+(district%3-1)*64);
        world.m_PlayerY=world.m_CameraY=float(world.m_StartY+(district/3-1)*56);
        if(district>=9) {
            const auto& site=world.m_Facilities[72+(district-9)*(world.m_Facilities.size()-73)/8];
            world.m_PlayerX=world.m_CameraX=float(site.x);
            world.m_PlayerY=world.m_CameraY=float(site.y-3);
        }
    }
};
int main(int argc, char** argv) {
    glutInit(&argc,argv);
    glutInitDisplayMode(GLUT_DOUBLE|GLUT_RGBA|GLUT_DEPTH);
    glutInitWindowSize(1280,720);
    glutCreateWindow("Render benchmark");
    glutHideWindow();
    glewExperimental=GL_TRUE;
    if(glewInit()!=GLEW_OK) return 1;
    Renderer renderer(1280,720);
    if(!renderer.IsInitialized()) return 2;
    PrototypeWorld world(&renderer,1280,720,20260915u);
    for(int district=0;district<18;++district) {
    WorldExplorationTests::Position(world,district);
    for(int i=0;i<3;++i) { world.Render(1.f); glFinish(); }
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<20;++i) { world.Update(0.31f); world.Render(1.f); glFinish(); }
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20;
    std::cout<<"District "<<district<<" average render ms: "<<ms<<"\n";
    }
    WorldExplorationTests::Position(world,13); world.Render(1.f); glFinish();
    if(argc>1)
    {
        std::vector<unsigned char> pixels(1280*720*3);
        glReadBuffer(GL_BACK);
        glReadPixels(0,0,1280,720,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
        BITMAPFILEHEADER file={};
        BITMAPINFOHEADER info={};
        file.bfType=0x4d42; file.bfOffBits=sizeof(file)+sizeof(info);
        file.bfSize=file.bfOffBits+static_cast<DWORD>(pixels.size());
        info.biSize=sizeof(info); info.biWidth=1280; info.biHeight=720;
        info.biPlanes=1; info.biBitCount=24; info.biCompression=BI_RGB;
        std::ofstream output(argv[1],std::ios::binary);
        output.write(reinterpret_cast<const char*>(&file),sizeof(file));
        output.write(reinterpret_cast<const char*>(&info),sizeof(info));
        output.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
        if(!output) return 4;
    }
    return glGetError()==GL_NO_ERROR?0:3;
}
