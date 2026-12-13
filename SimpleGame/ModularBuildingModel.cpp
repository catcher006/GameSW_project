#include "stdafx.h"
#include "ModularBuildingModel.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <limits>

#ifdef _WIN32
#pragma push_macro("NOMINMAX")
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#pragma pop_macro("NOMINMAX")
#endif

namespace ModularBuildings {
bool Load(std::istream& input,Model& target,std::string* error) {
    try {
        struct Header {char magic[4];std::uint32_t version,parts,vertices;} header={};
        input.read(reinterpret_cast<char*>(&header),sizeof(header));
        if(!input || std::memcmp(header.magic,"LFBM",4) || (header.version!=1 && header.version!=2) || !header.parts ||
            header.parts>20000 || !header.vertices || header.vertices>3000000 || header.vertices%3)
            throw std::runtime_error("Invalid LFBM header");
        Model model;model.version=header.version;
        if(header.version==2) {
            std::uint32_t count=0;input.read(reinterpret_cast<char*>(&count),sizeof(count));
            if(!input || !count || count>256)throw std::runtime_error("Invalid LFBM material count");
            struct DiskMaterial {char name[64];float values[8];std::uint32_t layer,mapping,flags,reserved;};
            static_assert(sizeof(DiskMaterial)==112,"LFBM v2 material layout");
            for(unsigned i=0;i<count;++i) {
                DiskMaterial d={};input.read(reinterpret_cast<char*>(&d),sizeof(d));
                if(!input || !std::memchr(d.name,0,64) || !d.name[0] || d.layer>9 || d.mapping>1 ||
                    (d.layer==9 && d.mapping!=1) || (d.flags&~1u) || d.reserved)
                    throw std::runtime_error("Invalid LFBM material identity");
                for(int v=0;v<8;++v) {
                    const float low=v==3?.01f:0.f,high=v==2?4.f:v==3?100.f:1.f;
                    if(!std::isfinite(d.values[v]) || d.values[v]<low || d.values[v]>high)
                        throw std::runtime_error("Invalid LFBM material properties");
                }
                Material m;m.name=d.name;m.roughness=d.values[0];m.metallic=d.values[1];m.normalStrength=d.values[2];m.textureScale=d.values[3];
                m.detailStrength=d.values[4];m.weathering=d.values[5];m.aoStrength=d.values[6];m.specularLevel=d.values[7];
                m.textureLayer=d.layer;m.mappingMode=d.mapping;m.flags=d.flags;model.materials.push_back(m);
            }
        } else model.materials.push_back(Material{});
        struct DiskPart {char name[64];std::int32_t floor;std::uint32_t role,side,first,count;};
        static_assert(sizeof(DiskPart)==84 && sizeof(Vertex)==52,"LFBM part/vertex layout");
        model.parts.reserve(header.parts);std::set<std::string> names;unsigned next=0;
        for(unsigned i=0;i<header.parts;i++) {
            DiskPart p={};std::uint32_t material=0;input.read(reinterpret_cast<char*>(&p),sizeof(p));
            if(header.version==2)input.read(reinterpret_cast<char*>(&material),sizeof(material));
            if(!input || !std::memchr(p.name,0,64) || !p.name[0] || (p.role&0xff)>Detail || (p.role&~0x1fffu) ||
                ((p.role&CollisionOnly) && (p.role&(VisualOnly|InteriorOnly|ExteriorOnly))) ||
                ((p.role&InteriorOnly) && (p.role&ExteriorOnly)) || p.side>4 ||
                p.floor< -1 || p.floor>200 || p.first!=next || p.count%3 || !p.count || material>=model.materials.size() ||
                p.first>header.vertices || p.count>header.vertices-p.first || !names.insert(p.name).second)
                throw std::runtime_error("Invalid LFBM part range or identity");
            model.parts.push_back({p.name,p.floor,p.role&0xff,p.side,p.first,p.count,{},(p.role&RoofAttached)!=0,material,
                (p.role&CollisionOnly)!=0,(p.role&VisualOnly)!=0,(p.role&InteriorOnly)!=0,(p.role&ExteriorOnly)!=0});next+=p.count;
        }
        if(next!=header.vertices) throw std::runtime_error("Unowned LFBM vertices");
        model.vertices.resize(header.vertices);
        if(header.version==2)input.read(reinterpret_cast<char*>(model.vertices.data()),sizeof(Vertex)*header.vertices);
        else {
            struct OldVertex {float x,y,z,nx,ny,nz,r,g,b,a;};
            std::vector<OldVertex> old(header.vertices);
            input.read(reinterpret_cast<char*>(old.data()),sizeof(OldVertex)*header.vertices);
            for(unsigned i=0;i<header.vertices;++i) {const auto& v=old[i];model.vertices[i]={v.x,v.y,v.z,v.nx,v.ny,v.nz,v.r,v.g,v.b,v.a,0,0,1};}
        }
        if(!input || input.peek()!=std::char_traits<char>::eof()) throw std::runtime_error("LFBM length mismatch");
        // Compact the expanded triangle list in place. Compare all 52 bytes, so
        // split normals, UV seams, signed zeros and material/part boundaries survive.
        auto indices=std::make_shared<PartIndices>();
        std::vector<unsigned> localIndices;
        std::vector<unsigned> slots;
        unsigned unique=0;
        for(auto& part:model.parts) {
            part.firstVertex=unique;
            localIndices.resize(part.count);
            size_t capacity=1;
            while(capacity<part.count*2u) capacity*=2;
            slots.assign(capacity,UINT32_MAX);
            for(unsigned i=part.first;i<part.first+part.count;++i) {
                const auto& v=model.vertices[i];
                std::uint32_t words[13];
                std::memcpy(words,&v,sizeof(v));
                std::uint32_t hash=2166136261u;
                for(auto word:words) hash=(hash^word)*16777619u;
                size_t slot=(hash^(hash>>16))&(capacity-1);
                while(slots[slot]!=UINT32_MAX && std::memcmp(&model.vertices[slots[slot]],&v,sizeof(v)))
                    slot=(slot+1)&(capacity-1);
                if(slots[slot]!=UINT32_MAX) {
                    localIndices[i-part.first]=slots[slot]-part.firstVertex;
                    continue;
                }
                for(auto word:words) if((word&0x7f800000u)==0x7f800000u)
                    throw std::runtime_error("Non-finite LFBM vertex");
                if(std::abs(v.x)>1000 || std::abs(v.y)>1000 || v.z<-.05f || v.z>1000 ||
                    v.r<0 || v.r>1 || v.g<0 || v.g>1 || v.b<0 || v.b>1 || v.a<0 || v.a>1 ||
                    std::abs(v.u)>1e6f || std::abs(v.v)>1e6f || v.ao<0 || v.ao>1 ||
                    v.nx*v.nx+v.ny*v.ny+v.nz*v.nz<.8f || v.nx*v.nx+v.ny*v.ny+v.nz*v.nz>1.2f)
                    throw std::runtime_error("Invalid LFBM coordinates, normal, color or AO");
                part.bounds.Add({v.x,v.y,v.z});model.bounds.Add({v.x,v.y,v.z});
                if(i!=unique) model.vertices[unique]=v;
                slots[slot]=unique++;
                localIndices[i-part.first]=slots[slot]-part.firstVertex;
            }
            if(unique-part.firstVertex<part.count) {
                if(part.count<=UINT16_MAX) {
                    part.firstIndex=unsigned(indices->shortIndices.size());
                    indices->shortIndices.insert(indices->shortIndices.end(),localIndices.begin(),localIndices.end());
                } else {
                    part.firstIndex=unsigned(indices->wideIndices.size());
                    indices->wideIndices.insert(indices->wideIndices.end(),localIndices.begin(),localIndices.end());
                }
            }
        }
        indices->shortIndices.shrink_to_fit();
        indices->wideIndices.shrink_to_fit();
        model.indices=std::move(indices);
        model.vertices.resize(unique);
        // Avoid a second near-full allocation for meshes with few shared vertices.
        if(unique<header.vertices-header.vertices/16) model.vertices.shrink_to_fit();
        target=std::move(model);return true;
    } catch(const std::exception& ex) {if(error)*error=ex.what();return false;}
}
#ifdef _WIN32
std::wstring NativeModelPath(const std::string& path) {
    const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.data(),int(path.size()),nullptr,0);
    std::wstring native(length,L'\0');
    if(length) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.data(),int(path.size()),&native[0],length);
    return native;
}
#else
const std::string& NativeModelPath(const std::string& path) {return path;}
#endif
const std::array<std::string,5>& ModelRoots() {
    static const auto roots=[] {
        std::string directory;
#ifdef _WIN32
        std::wstring path(32768,L'\0');
        const auto length=GetModuleFileNameW(nullptr,&path[0],static_cast<DWORD>(path.size()));
        if(length && length<path.size()) {
            path.resize(length);
            path.resize(path.find_last_of(L"/\\")+1);
            const int bytes=WideCharToMultiByte(CP_UTF8,0,path.data(),int(path.size()),nullptr,0,nullptr,nullptr);
            directory.resize(bytes);
            if(bytes) WideCharToMultiByte(CP_UTF8,0,path.data(),int(path.size()),&directory[0],bytes,nullptr,nullptr);
        }
#endif
        return std::array<std::string,5>{{directory,"","SimpleGame/","../SimpleGame/","../../SimpleGame/"}};
    }();
    return roots;
}
// Join the open treads on the detached home's cutaway. Derive the pitch
// from the imported flight so the same geometry can be used at both levels.
static void AddStairTrim(Model& model) {
    std::vector<const Part*> treads;
    for(const auto& part:model.parts)
        if(part.name.find("detached_residence_f01_stair_tread_")==0) treads.push_back(&part);
    if(treads.size()<2) return;
    std::sort(treads.begin(),treads.end(),[](const Part* a,const Part* b) {
        return a->bounds.minimum.z<b->bounds.minimum.z;
    });
    const auto& first=treads.front()->bounds;
    const auto& last=treads.back()->bounds;
    const float run=last.minimum.y-first.minimum.y;
    if(run<.5f) return;
    const float slope=(last.minimum.z-first.minimum.z)/run;
    const float normal=1.f/std::sqrt(1.f+slope*slope);
    Part trim{};
    trim.name="stair_trim";trim.role=Detail;trim.material=treads.front()->material;
    trim.interiorOnly=trim.visualOnly=true;
    trim.first=unsigned(model.CornerCount());
    trim.firstVertex=unsigned(model.vertices.size());
    auto beam=[&](float x,float width,float y,float end,float z,float height,float pitch,Point color) {
        Point p[8];
        for(int i=0;i<8;++i) {
            const float dy=(i&2)?end-y:0.f;
            p[i]={x+((i&1)?.5f:-.5f)*width,y+dy,z+dy*pitch+((i&4)?height:0.f)};
        }
        auto face=[&](int a,int b,int c,int d,Point n) {
            for(int i:{a,b,c,a,c,d}) {
                const auto q=p[i];trim.bounds.Add(q);
                model.vertices.push_back({q.x,q.y,q.z,n.x,n.y,n.z,color.x,color.y,color.z,1.f});
            }
        };
        face(0,1,5,4,{0,-1,0});face(3,2,6,7,{0,1,0});
        face(1,3,7,5,{1,0,0});face(2,0,4,6,{-1,0,0});
        const float nz=pitch==0.f?1.f:normal;
        face(4,5,7,6,{0,-pitch*nz,nz});face(2,3,1,0,{0,pitch*nz,-nz});
    };
    const Point iron{.22f,.24f,.24f},oak{.72f,.46f,.25f};
    const float y=first.minimum.y,end=last.maximum.y;
    for(float x:{first.minimum.x+.055f,first.maximum.x-.055f})
        beam(x,.085f,y,end,first.minimum.z-.18f,.19f,slope,iron);
    const float railX=first.minimum.x+.045f,railZ=first.maximum.z+.76f;
    for(size_t i=0;i<treads.size();++i) {
        if(i%3 && i+1<treads.size()) continue;
        const auto& t=treads[i]->bounds;
        const float center=.5f*(t.minimum.y+t.maximum.y);
        beam(railX,.045f,center-.025f,center+.025f,t.maximum.z,railZ+(center-y)*slope-t.maximum.z+.02f,0,iron);
    }
    beam(railX,.075f,y,end,railZ,.067f,slope,oak);
    trim.count=unsigned(model.vertices.size())-trim.firstVertex;
    model.parts.push_back(trim);
}

// Walkable links between detached foundation slabs, in model-local metres.
// Keep the imported facade and outdoor footprint unchanged.
static void AddInteriorLinks(int id,Model& model) {
    auto link=[&](float left,float bottom,float right,float top,float z) {
        Part part{};
        part.name="walkway_"+std::to_string(model.parts.size());
        part.role=Floor;part.interiorOnly=true;
        part.first=unsigned(model.CornerCount());
        part.firstVertex=unsigned(model.vertices.size());
        const Point a{left,bottom,z},b{right,bottom,z},c{right,top,z},d{left,top,z};
        for(Point p:{a,b,c,a,c,d}) {
            part.bounds.Add(p);
            model.vertices.push_back({p.x,p.y,p.z,0,0,1,.32f,.35f,.34f,1});
        }
        part.count=6;
        model.parts.push_back(part);
    };
    const std::string slug=DefinitionAt(id).slug;
    if(slug=="detached_residence") {
        AddStairTrim(model);
        // Extend the two west landing panels to the perimeter strip. The actual
        // stairwell starts at x=0. Parts own disjoint ranges of indexed vertices.
        for(auto& part:model.parts) {
            // The former terrace divider is now inside the continuous floor.
            if(part.name.find("fd01_terrace_room_glazing_")==0 ||
               part.name.find("fd01_upper_terrace_rear_")==0)
                part.visualOnly=true;
            if(part.name!="detached_residence_f02_level_2_slab_010" &&
               part.name!="detached_residence_f02_level_2_slab_011") continue;
            const float west=part.bounds.minimum.x;
            for(unsigned i=part.first;i<part.first+part.count;++i) {
                auto& vertex=model.vertices[model.FirstVertex(part)+model.LocalIndex(part,i)];
                // Move the inset with its edge and close the bevel at the shared
                // seam. Otherwise a walk-grid sample can fall between panels.
                if(std::abs(vertex.x-west)<.03f) vertex.x+=-5.4f-west;
                if(std::abs(vertex.y+1.5f)<.03f) vertex.y=-1.5f;
            }
            part.bounds.minimum.x=-5.4f;
        }
    }
    if(slug=="mineral_extraction_sorting") link(-5.6f,1,-.35f,5,.45f);
    if(slug=="waste_resource_recovery") link(-5,-4,0,0,.42f);
    if(slug=="advanced_materials_plant") {
        link(-11,-2,-8,2,.65f);
        link(8,-2,11,2,.65f);
    }
    if(slug=="civil_assembly_works") link(22,14,25,18,.45f);
    if(slug=="information_electronics_institute") link(-4,-2,1.8f,2,.42f);
    if(slug=="materials_nanotechnology_institute") link(3.5f,-2,4.5f,2,.40f);
}
const Model* Get(int id) {
    if(id<0 || id>=ModelCount) return nullptr;
    static std::array<Model,ModelCount> models;
    static std::array<std::once_flag,ModelCount> prepared;
    std::call_once(prepared[id],[id] {
        Model& model=models[id];
        const int sourceId=SourceModel(id);
        if(sourceId==id) {
            for(const auto& root:ModelRoots()) {
                const std::string path=root+AssetPath(id);
                std::ifstream input(NativeModelPath(path).c_str(),std::ios::binary);
                if(!input) continue;
                std::string error;
                if(!Load(input,model,&error)) {
                    std::fprintf(stderr,"Building model unavailable: %s: %s\n",path.c_str(),error.c_str());
                    return;
                }
                AddInteriorLinks(id,model);
                model.source=path;
                break;
            }
            return;
        }

        // Shop variants share the authored input, but own their transformed geometry.
        const Model* source=Get(sourceId);
        if(!source) return;
        model=*source;
        const auto scale=AssetScale(id);
        model.bounds=Bounds{};
        for(size_t p=0;p<model.parts.size();++p) {
            auto& part=model.parts[p];
            part.bounds=Bounds{};
            const size_t end=p+1<model.parts.size()?model.FirstVertex(model.parts[p+1]):model.vertices.size();
            for(size_t i=model.FirstVertex(part);i<end;++i) {
                auto& v=model.vertices[i];
                v.x*=scale.x; v.y*=scale.y;
                v.nx/=scale.x; v.ny/=scale.y;
                const float n=std::sqrt(v.nx*v.nx+v.ny*v.ny+v.nz*v.nz);
                v.nx/=n; v.ny/=n; v.nz/=n;
                part.bounds.Add({v.x,v.y,v.z});
                model.bounds.Add({v.x,v.y,v.z});
            }
        }
    });
    return models[id].vertices.empty()?nullptr:&models[id];
}
}
