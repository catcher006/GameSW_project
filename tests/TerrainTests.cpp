#include <algorithm>
#include <crtdbg.h>
#include <array>
#include <string>
#include <cassert>
#include <cmath>
#include <queue>
#include <set>
#include <utility>
#include <iostream>

#include "../SimpleGame/PrototypeWorld.h"


struct WorldTerrainTests {
static int Run(uint32_t seed)
{
    PrototypeWorld world(nullptr,1280,720,seed);
    assert(world.m_PlayerX==world.m_StartX && world.m_CameraX==world.m_StartX);
    assert(world.m_PlayerY==world.m_StartY && world.m_CameraY==world.m_StartY);
    assert(!world.IsBossInRange(3.2f));
    const auto home=std::find_if(world.m_Facilities.begin(),world.m_Facilities.end(),[](const PrototypeWorld::Facility& s){return s.district==4 && s.type==20;});
    assert(home!=world.m_Facilities.end());
    assert(std::abs(home->x-world.m_StartX)<=20 && std::abs(home->y-world.m_StartY)<=16);
    std::cout << "START seed " << seed << ": " << world.m_StartX << "," << world.m_StartY << "\n";
    using Terrain = PrototypeWorld::Terrain;
    std::set<std::pair<int,int>> reached;
    std::queue<std::pair<int,int>> pending;
    reached.insert({world.m_StartX,world.m_StartY});
    pending.push({world.m_StartX,world.m_StartY});
    const int dx[] = {1,-1,0,0}, dy[] = {0,0,1,-1};
    while (!pending.empty())
    {
        const auto p = pending.front(); pending.pop();
        for (int i=0; i<4; ++i)
        {
            const int x=p.first+dx[i], y=p.second+dy[i];
            if (std::abs(x)>world.kWorldExtent-2 || std::abs(y)>world.kWorldExtent-2 || !world.CanWalk(float(x),float(y))) continue;
            if (reached.insert({x,y}).second) pending.push({x,y});
        }
    }
    auto reachable = [&](float x, float y) {
        assert(world.CanWalk(x,y));
        assert(reached.count({int(std::floor(x+0.5f)),int(std::floor(y+0.5f))}) == 1);
    };
    reachable(float(world.m_StartX),float(world.m_StartY)); reachable(float(world.m_StartX-2),float(world.m_StartY)); reachable(float(world.m_StartX+16),float(world.m_StartY));
    for (const auto& npc : world.m_Residents) reachable(npc.worldX,npc.worldY);
    for (const auto& item : world.m_Loot) reachable(item.worldX,item.worldY);
    for (const auto& site : world.m_Facilities)
    {
        reachable(float(site.x),float(site.y-3));
        assert(!world.CanWalk(float(site.x),float(site.y)));
    }
    for(int region=0;region<81;++region) {
        const int cx=(region%9-4)*224, cy=(region/9-4)*224;
        if(cx==world.m_StartX && cy==world.m_StartY) continue;
        for(int row=-9;row<=9;++row)
            for(int x=cx-96;x<=cx+96;++x) assert(world.CanWalk(float(x),float(cy+row*10-4)));
    }
    int blocked=0;
    for (int x=-30; x<=30; ++x)
        for (int y=-30; y<=30; ++y)
        {
            const bool road=world.GetTerrain(x,y)==Terrain::Road;
            assert(world.CanWalk(float(x),float(y))==road);
            if (!road) ++blocked;
        }
    assert(blocked>0);
    // Find an actual curb in the current authored map instead of hard-coding old roads.
    for(int direction : {-1,1})
    {
        int bx=0,by=0; bool found=false;
        for(int x=-25;x<25 && !found;++x)
            for(int y=-25;y<25 && !found;++y)
                if(world.CanWalk(float(x),float(y)) && !world.CanWalk(float(x),float(y+direction)))
                { bx=x; by=y; found=true; }
        assert(found);
        world.m_PlayerX=float(bx); world.m_PlayerY=float(by);
        world.SetMoveKey(0,direction>0); world.SetMoveKey(2,direction>0);
        world.SetMoveKey(1,direction<0); world.SetMoveKey(3,direction<0);
        for(int i=0;i<100;++i) world.Update(0.016f);
        world.Update(2.f);
        assert(world.CanWalk(world.m_PlayerX,world.m_PlayerY));
        assert(std::abs(world.m_PlayerY-by)<=0.3201f);
        const float distance=world.m_ExerciseDistance;
        world.Update(0.1f);
        assert(std::abs(world.m_ExerciseDistance-distance)<0.0001f);
        assert(!world.m_PlayerMoving);
    }    std::cout << "PASS: terrain collision, curb limits, slow frames, blocked movement, and all encounter routes\n";
    return 0;
}
};
int main() { _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR); for(uint32_t seed : {1u,42u,20260915u,4294967295u}) WorldTerrainTests::Run(seed); return 0; }
