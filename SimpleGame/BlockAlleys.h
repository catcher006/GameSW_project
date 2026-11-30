#pragma once

#include <cstddef>
#include <cstdlib>
#include <limits>
#include <vector>

namespace Background {
namespace BlockAlleys {
enum Cell : unsigned char { ReadyPath=1, WalkableLot=2, OpenGround=4 };
}

// Return the reciprocal +X, +Y, -X, -Y links of through routes.
inline std::vector<unsigned char> ConnectBlockAlleys(int side,const std::vector<unsigned char>& cells) {
    using namespace BlockAlleys;
    if(side<3 || std::size_t(side)*side!=cells.size() || cells.size()>std::size_t((std::numeric_limits<int>::max)())) return {};
    const int cellCount=int(cells.size());
    constexpr unsigned char unreachable=255;
    constexpr unsigned char maximumApproach=6;
    std::vector<unsigned char> links(cells.size());
    std::vector<unsigned char> steps(cells.size(),unreachable),returnEdge(cells.size(),0);
    std::vector<int> anchor(cells.size(),-1),courtDistance(cells.size(),-1);
    std::vector<int> queue;
    const int offsets[]={1,side,-1,-side};
    const auto neighbors=[side,cellCount](int cell,const auto& visit) {
        const int column=cell%side;
        if(column+1<side) visit(cell+1,0);
        if(cell<cellCount-side) visit(cell+side,1);
        if(column>0) visit(cell-1,2);
        if(cell>=side) visit(cell-side,3);
    };
    const auto link=[&](int cell,int edge) {
        links[cell]|=1u<<edge;
        links[cell+offsets[edge]]|=1u<<((edge+2)&3);
    };
    for(int cell=0;cell<cellCount;++cell) {
        if((cells[cell]&(ReadyPath|WalkableLot|OpenGround))!=(ReadyPath|WalkableLot)) continue;
        steps[cell]=0;
        anchor[cell]=cell;
        queue.push_back(cell);
    }
    if(queue.empty()) return links;

    // Find the nearest existing path at each border of the open ground.
    for(std::size_t head=0;head<queue.size();++head) {
        const int cell=queue[head];
        if(steps[cell]==maximumApproach) continue;
        neighbors(cell,[&](int next,int edge) {
            if(!(cells[next]&WalkableLot) || steps[next]!=unreachable) return;
            steps[next]=static_cast<unsigned char>(steps[cell]+1);
            anchor[next]=anchor[cell];
            returnEdge[next]=static_cast<unsigned char>((edge+2)&3);
            if(!(cells[next]&OpenGround)) queue.push_back(next);
        });
    }

    const auto approach=[&](int entry) {
        while(steps[entry]>0) {
            const int edge=returnEdge[entry];
            link(entry,edge);
            entry+=offsets[edge];
        }
    };
    const auto isOpen=[&](int cell) {
        return (cells[cell]&(OpenGround|WalkableLot))==(OpenGround|WalkableLot);
    };
    std::vector<unsigned char> visited(cells.size(),0);
    std::vector<int> interior;
    for(int cell=0;cell<cellCount;++cell) {
        if(visited[cell] || !isOpen(cell)) continue;
        queue.clear();
        queue.push_back(cell);
        visited[cell]=1;
        int closest=-1;
        for(std::size_t head=0;head<queue.size();++head) {
            const int candidate=queue[head];
            if(steps[candidate]!=unreachable && (closest<0 || steps[candidate]<steps[closest])) closest=candidate;
            neighbors(candidate,[&](int next,int) {
                if(visited[next] || !isOpen(next)) return;
                visited[next]=1;
                queue.push_back(next);
            });
        }
        if(closest<0 || queue.size()<5) continue;

        // A new alley must reach a second existing entrance walk.
        interior.clear();
        interior.push_back(closest);
        courtDistance[closest]=0;
        int second=-1,score=(std::numeric_limits<int>::min)();
        for(std::size_t head=0;head<interior.size();++head) {
            const int candidate=interior[head],distance=courtDistance[candidate];
            if(distance>=3 && distance<=12 && steps[candidate]!=unreachable) {
                const int separation=std::abs(anchor[candidate]%side-anchor[closest]%side)+
                    std::abs(anchor[candidate]/side-anchor[closest]/side);
                const int candidateScore=2*separation-2*steps[candidate]-distance;
                if(separation>=3 && candidateScore>score) {
                    second=candidate;
                    score=candidateScore;
                }
            }
            if(distance>=12) continue;
            neighbors(candidate,[&](int next,int) {
                if(!isOpen(next) || courtDistance[next]>=0) return;
                courtDistance[next]=distance+1;
                interior.push_back(next);
            });
        }
        if(second>=0) {
            approach(closest);
            approach(second);
            int previousEdge=(returnEdge[second]+2)&3;
            for(int at=second;at!=closest;at+=offsets[previousEdge]) {
                int selected=-1;
                neighbors(at,[&](int next,int edge) {
                    if(courtDistance[next]==courtDistance[at]-1 && (selected<0 || edge==previousEdge))
                        selected=edge;
                });
                link(at,selected);
                previousEdge=selected;
            }
        }
        for(int node:interior) courtDistance[node]=-1;
    }
    return links;
}
}
