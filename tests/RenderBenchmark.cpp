#include <Windows.h>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <iostream>
#include <fstream>
#include <vector>
#include <set>
#include <cassert>
#include "../SimpleGame/Renderer.h"
#include "../SimpleGame/PrototypeWorld.h"
#include "../SimpleGame/FacilityVisual.h"
#include "../SimpleGame/Dependencies/freeglut.h"
struct RendererAssetTests {
    static void Check(Renderer& renderer) {
        assert(renderer.HasPlayerAnimation());
        for(int i=0;i<Renderer::kPlayerLayerCount;++i) {
            assert(renderer.m_PlayerMasks[i].size()==4096);
            int visible=0;for(auto alpha:renderer.m_PlayerMasks[i]) if(alpha>48) ++visible;
            assert(visible>20);
        }
        for(int state=1;state<=2;++state) for(int direction=0;direction<8;++direction)
            assert(renderer.m_PlayerMasks[(state*8+direction)*Renderer::kPlayerFramesPerDirection]==
                renderer.m_PlayerMasks[direction*Renderer::kPlayerFramesPerDirection]);
        for(int state=1;state<=2;++state) for(int direction:{0,2,4,6}) {
            const int base=(state*8+direction)*Renderer::kPlayerFramesPerDirection;
            const auto& first=renderer.m_PlayerMasks[base+1];
            const auto& opposite=renderer.m_PlayerMasks[base+9];
            int changed=0,body=0;
            for(size_t i=0;i<first.size();++i) {
                const bool a=first[i]>48,b=opposite[i]>48;
                changed+=a!=b;body+=a||b;
            }
            assert(body>100 && changed*10>body);
        }
        std::cout<<"PASS: 408 player layers (three states x eight directions x seventeen slots) loaded"<<std::endl;
        // Transparent canvas and nearby characters cannot trigger silhouette coverage.
        auto oldMask=renderer.m_AlphaMasks[24][0];
        renderer.m_AlphaMasks[24][0].assign(4096,0);
        assert(!renderer.SpriteCoversPlayer(24,0,0,0,200,200,false,0,30));
        renderer.m_AlphaMasks[24][0].assign(4096,255);
        assert(renderer.SpriteCoversPlayer(24,0,0,0,200,200,false,0,30));
        assert(!renderer.SpriteCoversPlayer(24,0,0,0,200,200,false,400,30));
        renderer.m_AlphaMasks[24][0]=oldMask;
        renderer.DrawAddressSprite(12345,true,0,0,82,56);
        renderer.DrawAddressSprite(12345,true,0,0,82,56);
        assert(renderer.m_AddressSlots.size()==1);
        assert(renderer.m_Instances.size()==4); // One quad per complete numbered sign.
        renderer.BeginFrame(0.f);
        std::set<int> isolated;
        for(int layer=2;layer<50;++layer) {
            if(layer==16 || layer==17) continue;
            const bool atlas=(layer>=5 && layer<=10) || layer==13 || layer==14 || layer==15 || layer>=18;
            for(int q=0;q<(atlas?4:1);++q) {
                const auto& r=renderer.m_SpriteBounds[layer][q];
                assert(r.valid && r.u0>=0 && r.v0>=0 && r.u1<=1 && r.v1<=1);
                assert(r.u0<r.u1 && r.v0<r.v1);
                if(atlas) {
                    assert(r.textureLayer>=Renderer::kSpriteLayerOffset && r.textureLayer<Renderer::kSpriteLayerOffset+Renderer::kSpriteCellCount);
                    assert(isolated.insert(r.textureLayer).second);
                } else assert(r.textureLayer==layer);
            }
        }
        assert(isolated.size()==Renderer::kSpriteCellCount);
        glBindTexture(GL_TEXTURE_2D_ARRAY,renderer.m_SpriteTextureArray);
        GLint layers=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY,0,GL_TEXTURE_DEPTH,&layers);
        assert(layers==Renderer::kSpriteCellCount);
        auto checkObject=[](const unsigned char* rgba,int side,int index) {
            std::vector<unsigned char> visited(size_t(side)*side,0);
            int components=0;
            for(int cell=0;cell<side*side;++cell) {
                if(visited[cell] || rgba[size_t(cell)*4+3]<32) continue;
                ++components; visited[cell]=1;
                std::vector<int> queue(1,cell);
                for(size_t head=0;head<queue.size();++head) {
                    const int x=queue[head]%side,y=queue[head]/side;
                    for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                        const int nx=x+dx,ny=y+dy;
                        if(nx<0 || nx>=side || ny<0 || ny>=side) continue;
                        const int next=ny*side+nx;
                        if(visited[next] || rgba[size_t(next)*4+3]<32) continue;
                        visited[next]=1;queue.push_back(next);
                    }
                }
            }
            if(components!=1) std::cerr<<"Sprite index "<<index<<" side "<<side<<" components "<<components<<std::endl;
            assert(components==1);
        };
        // Read one texture layer at a time: whole-array readback can exhaust the
        // 32-bit test process after the dedicated player array is allocated.
        GLuint readFbo=0;glGenFramebuffers(1,&readFbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);
        auto readObject=[&](GLuint texture,int layer,int side) {
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,texture,0,layer);
            assert(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            std::vector<unsigned char> pixels(size_t(side)*side*4);
            glReadPixels(0,0,side,side,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
            assert(glGetError()==GL_NO_ERROR);
            checkObject(pixels.data(),side,layer);
        };
        for(int layer=0;layer<Renderer::kSpriteCellCount;++layer) readObject(renderer.m_SpriteTextureArray,layer,512);
        for(int layer:{2,3,4,11,12}) readObject(renderer.m_PhotoTextureArray,layer,1024);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,0);glDeleteFramebuffers(1,&readFbo);
        for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
            std::set<std::pair<int,int>> variants;
            const int count=WorldContent::FacilityVariantCount(type);
            for(int i=0;i<count;++i) {
                const auto visual=WorldContent::FacilityVisualForType(type,unsigned(i));
                assert(visual.layer!=8);
                assert(renderer.m_SpriteBounds[visual.layer][visual.quadrant].valid);
                assert(variants.insert({visual.layer,visual.quadrant}).second);
                for (auto stage : {WorldContent::DevelopmentStage::Ruined,
                    WorldContent::DevelopmentStage::Stabilized,
                    WorldContent::DevelopmentStage::Restored,
                    WorldContent::DevelopmentStage::Advanced}) {
                    const auto staged=WorldContent::FacilityVisualForType(type,unsigned(i),stage);
                    assert(staged.layer==visual.layer && staged.quadrant==visual.quadrant);
                }
                const auto repeat=WorldContent::FacilityVisualForType(type,unsigned(i+count));
                assert(visual.layer==repeat.layer && visual.quadrant==repeat.quadrant);
            }
            assert(count>=1);
        }
        std::cout<<"PASS: 169 sprite objects without detached fragments; 144 building variant pools"<<std::endl;
    }
    static void CheckLoop(Renderer& renderer) {
        auto capture=[&](int state,int direction,float phase) {
            renderer.BeginFrame(1.f);
            renderer.SetPlayerAnimation(state,direction,phase);
            const int base=(state*8+direction)*Renderer::kPlayerFramesPerDirection;
            if(phase>.9f) {
                assert(renderer.m_PlayerFrame==base+(state==0?15:16));
                assert(renderer.m_PlayerNextFrame==base+(state==0?0:1));
                assert(renderer.m_PlayerBlend>.99f);
            } else if(phase==0.f) {
                assert(renderer.m_PlayerFrame==base+(state==0?0:1));
                assert(renderer.m_PlayerNextFrame==base+(state==0?1:2));
                assert(renderer.m_PlayerBlend==0.f);
            }
            renderer.DrawPlayerSprite(0.f,-45.f,120.f);
            renderer.EndFrame();glFinish();
            std::vector<unsigned char> result(size_t(160)*160*3);
            glReadBuffer(GL_BACK);
            glReadPixels(560,290,160,160,GL_BGR,GL_UNSIGNED_BYTE,result.data());
            assert(glGetError()==GL_NO_ERROR);
            return result;
        };
        for(int state=0;state<3;++state) for(int direction=0;direction<8;++direction) {
            auto last=capture(state,direction,.9999f);
            auto first=capture(state,direction,0.f);
            unsigned long long delta=0;
            for(size_t i=0;i<last.size();++i)
                delta+=unsigned(std::abs(int(last[i])-int(first[i])));
            const double mean=double(delta)/last.size();
            if(mean>1.5) std::cerr<<"Player loop seam "<<state<<","<<direction<<" mean "<<mean<<"\n";
            assert(mean<=1.5);
        }
        std::cout<<"PASS: 24 loop seams are continuous on GPU"<<std::endl;
    }
};
struct WorldExplorationTests {
    static void Position(PrototypeWorld& world,int city) {
        const auto& center=world.m_Cities[city];
        world.m_PlayerX=world.m_CameraX=float(center.x);
        world.m_PlayerY=world.m_CameraY=float(center.y);
        world.SyncSceneActors();
        world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
    }
    static void PositionSite(PrototypeWorld& world,int type) {
        for(const auto& site:world.m_Facilities) {
            if(site.type!=type) continue;
            world.m_PlayerX=world.m_CameraX=float(site.x);
            world.m_PlayerY=world.m_CameraY=float(site.y-WorldContent::FacilityParcelRadius(site.type)-1);
            if(type==20 && !world.m_Residents.empty()) {
                world.m_Residents[0].worldX=world.m_PlayerX+1.5f;
                world.m_Residents[0].worldY=world.m_PlayerY;
            }
            world.SyncSceneActors();
            world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
            std::cout<<"Registered buildings: "<<world.m_Buildings.size()<<"; facilities: "<<world.m_Facilities.size()<<std::endl;
            std::cout<<"Site preview at "<<site.x<<","<<site.y
                <<" type "<<type<<std::endl;
            return;
        }
    }
    static void PositionIndustrial(PrototypeWorld& world) {
        const auto& capital=world.m_Cities[0];
        const PrototypeWorld::BuildingParcel* selected=nullptr;
        int best=10000000;
        for(const auto& parcel:world.m_Buildings) {
            if(parcel.appearance<9) continue;
            const int distance=(parcel.x-capital.x)*(parcel.x-capital.x)+
                (parcel.y-capital.y)*(parcel.y-capital.y);
            if(distance<best) {best=distance;selected=&parcel;}
        }
        if(!selected) return;
        world.m_CameraX=float(selected->x);
        world.m_CameraY=float(selected->y);
        world.m_PlayerX=float(selected->x+
            selected->facingX*selected->roadDistance);
        world.m_PlayerY=float(selected->y+
            selected->facingY*selected->roadDistance);
        world.SyncSceneActors();
        world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
        std::cout<<"Industrial preview at "<<selected->x<<","<<selected->y
            <<" shape "<<selected->appearance<<std::endl;
    }
    static void PositionBridge(PrototypeWorld& world) {
        const auto& capital=world.m_Cities[0];
        int bestX=capital.x,bestY=capital.y,best=10000000;
        for(int y=-850;y<=850;++y) for(int x=-850;x<=850;++x) {
            if(world.GetTerrain(x,y)!=PrototypeWorld::Terrain::Bridge ||
               world.GetBaseTerrain(x,y)!=PrototypeWorld::Terrain::Water ||
               !world.m_ProtectedRoads[(y+world.kWorldExtent)*world.kWorldSide+x+world.kWorldExtent]) continue;
            int deep=0;
            for(int offset=-3;offset<=3;++offset)
                if(world.GetBaseTerrain(x,y+offset)==PrototypeWorld::Terrain::Water) ++deep;
            if(deep<6) continue;
            const int distance=(x-capital.x)*(x-capital.x)+(y-capital.y)*(y-capital.y);
            if(distance<best) {best=distance; bestX=x; bestY=y;}
        }
        int supports=0,frontTiles=0;
        for(int x=bestX-30;x<=bestX+30;++x)
            for(int y=bestY-30;y<=bestY+30;++y) {
                if(world.GetTerrain(x,y)!=PrototypeWorld::Terrain::Bridge ||
                   world.GetBaseTerrain(x,y)!=PrototypeWorld::Terrain::Water) continue;
                const bool front=world.GetTerrain(x-1,y)!=PrototypeWorld::Terrain::Bridge ||
                    world.GetTerrain(x,y-1)!=PrototypeWorld::Terrain::Bridge;
                if(!front ||
                   world.GetBaseTerrain(x-1,y)!=PrototypeWorld::Terrain::Water ||
                   world.GetBaseTerrain(x,y-1)!=PrototypeWorld::Terrain::Water) continue;
                ++frontTiles;
                const bool alongY=world.GetTerrain(x,y-2)==PrototypeWorld::Terrain::Bridge &&
                    world.GetTerrain(x,y+2)==PrototypeWorld::Terrain::Bridge;
                if((alongY?y:x)%5==0) ++supports;
            }
        std::cout<<"Bridge preview at "<<bestX<<","<<bestY
            <<" front "<<frontTiles<<" supports "<<supports<<std::endl;
        world.m_PlayerX=world.m_CameraX=float(bestX);
        world.m_PlayerY=world.m_CameraY=float(bestY);
        world.SyncSceneActors();
        world.m_SceneGraph.Cull(world.m_CameraX,world.m_CameraY,16,1);
    }
};
int main(int argc, char** argv) {
    _set_error_mode(_OUT_TO_STDERR);
    glutInit(&argc,argv);
    glutInitDisplayMode(GLUT_DOUBLE|GLUT_RGBA|GLUT_DEPTH);
    glutInitWindowSize(1280,720);
    glutCreateWindow("Render benchmark");
    glutHideWindow();
    glewExperimental=GL_TRUE;
    if(glewInit()!=GLEW_OK) return 1;
    std::cout<<"OpenGL GPU: "<<glGetString(GL_RENDERER)<<std::endl;
    Renderer renderer(1280,720);
    if(!renderer.IsInitialized()) return 2;
    if(!renderer.HasPhotoAssets()) {
        std::cerr<<"Photo assets failed to load"<<std::endl;
        return 5;
    }
    const bool previewOnly=argc>4 && (std::strcmp(argv[4],"preview")==0 || std::strcmp(argv[4],"verify")==0);
    if(!previewOnly || (argc>4 && std::strcmp(argv[4],"verify")==0)) {
        RendererAssetTests::Check(renderer);
        RendererAssetTests::CheckLoop(renderer);
    }
    PrototypeWorld world(&renderer,1280,720,20260915u);
    for(int district=0;district<(previewOnly?0:10);++district) {
    WorldExplorationTests::Position(world,district);
    for(int i=0;i<3;++i) { world.Render(1.f); glFinish(); }
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<20;++i) { world.Update(0.31f); world.Render(1.f); glFinish(); }
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20;
    std::cout<<"District "<<district<<" average render ms: "<<ms<<"\n";
    }
    auto capture=[&](const char* path) {
        std::vector<unsigned char> pixels(1280*720*3);
        glReadBuffer(GL_BACK);
        glReadPixels(0,0,1280,720,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
        BITMAPFILEHEADER file={};
        BITMAPINFOHEADER info={};
        file.bfType=0x4d42; file.bfOffBits=sizeof(file)+sizeof(info);
        file.bfSize=file.bfOffBits+static_cast<DWORD>(pixels.size());
        info.biSize=sizeof(info); info.biWidth=1280; info.biHeight=720;
        info.biPlanes=1; info.biBitCount=24; info.biCompression=BI_RGB;
        std::ofstream output(path,std::ios::binary);
        output.write(reinterpret_cast<const char*>(&file),sizeof(file));
        output.write(reinterpret_cast<const char*>(&info),sizeof(info));
        output.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
        return bool(output);
    };
    if(argc>2 && std::strcmp(argv[2],"player-closeups")==0) {
        renderer.BeginFrame(1.f);
        const int keys[]={0,1,3,5,7,9,11,13,15};
        for(int state=1;state<=2;++state) for(int sample=0;sample<9;++sample) {
            renderer.SetPlayerAnimation(state,0,keys[sample]);
            renderer.DrawPlayerSprite(-535.f+sample*133.f,state==1?175.f:-165.f,150.f);
        }
        renderer.EndFrame();glFinish();
        return capture(argv[1])?0:4;
    }
    if(argc>2 && std::strcmp(argv[2],"player-motion")==0) {
        for(int sample=0;sample<28;++sample) {
            renderer.BeginFrame(1.f);
            const float phase=float(sample)/28.f;
            for(int state=1;state<=2;++state) for(int direction:{0,2}) {
                renderer.SetPlayerAnimation(state,direction,phase);
                renderer.DrawPlayerSprite(-450.f+(state-1)*300.f+(direction==2?600.f:0.f),
                    -30.f,190.f);
            }
            renderer.EndFrame();glFinish();
            char number[8];std::snprintf(number,sizeof(number),"%02d",sample);
            const std::string path=std::string(argv[1])+"-"+number+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"player-loops")==0) {
        // First column is idle frame zero; subsequent samples cover both feet.
        for(int state=1;state<=2;++state) {
            renderer.BeginFrame(1.f);
            for(int direction=0;direction<8;++direction)
                for(int sample=0;sample<16;++sample) {
                    if(sample==0) renderer.SetPlayerAnimation(state,direction,0);
                    else renderer.SetPlayerAnimation(state,direction,float(sample-1)/15.f);
                    renderer.DrawPlayerSprite(-600.f+sample*80.f,290.f-direction*80.f,64.f);
                }
            renderer.EndFrame();glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(state)+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"players")==0) {
        for(int state=0;state<3;++state) {
            renderer.BeginFrame(1.f);
            for(int direction=0;direction<8;++direction) for(int frame=0;frame<17;++frame) {
                renderer.SetPlayerAnimation(state,direction,frame);
                renderer.DrawPlayerSprite(-580.f+frame*72.f,275.f-direction*86.f,70.f);
            }
            renderer.EndFrame();glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(state)+".bmp";
            if(!capture(path.c_str())) return 4;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"cities")==0) {
        for(int city=0;city<10;++city) {
            WorldExplorationTests::Position(world,city);
            world.Render(1.f);glFinish();
            const std::string path=std::string(argv[1])+"-"+std::to_string(city)+".bmp";
            if(!capture(path.c_str())) return 4;
            std::cout<<"City "<<city<<" road preview saved"<<std::endl;
        }
        return glGetError()==GL_NO_ERROR?0:3;
    }
    if(argc>2 && std::strcmp(argv[2],"bridge")==0) WorldExplorationTests::PositionBridge(world);
    else if(argc>2 && std::strcmp(argv[2],"industrial")==0)
        WorldExplorationTests::PositionIndustrial(world);
    else if(argc>2 && std::strcmp(argv[2],"site")==0)
        WorldExplorationTests::PositionSite(world,argc>3?std::atoi(argv[3]):0);
    else WorldExplorationTests::Position(world,argc>2 && std::strcmp(argv[2],"city")==0 && argc>3?std::atoi(argv[3]):0);
    if(argc>2 && std::strcmp(argv[2],"sprites")==0) {
        renderer.BeginFrame(1.f);
        int index=0;
        for(int layer=2;layer<50;++layer) {
            if(layer==16 || layer==17) continue;
            const bool atlas=(layer>=5 && layer<=10) || layer==13 || layer==14 || layer==15 || layer>=18;
            for(int q=0;q<(atlas?4:1);++q) {
                const float x=-600.f+float(index%16)*80.f;
                const float y=320.f-float(index/16)*86.f;
                renderer.DrawSprite(layer,q,x,y-70.f,64.f,74.f);
                ++index;
            }
        }
        renderer.EndFrame(); glFinish();
    } else { world.Render(1.f); glFinish(); }
    if(argc>1 && !capture(argv[1])) return 4;
    return glGetError()==GL_NO_ERROR?0:3;
}
