#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "../SimpleGame/BackgroundAppearance.h"
#include "../SimpleGame/BackgroundMaterialPack.h"

#pragma comment(lib,"gdiplus.lib")
namespace fs=std::filesystem;
namespace Pack=BackgroundMaterialPack;

struct Layer {
    std::wstring path;
    int cell=-1;
    bool roughness=false;
};

std::vector<Layer> MaterialLayers() {
    std::vector<Layer> layers;
    auto atlas=[&](const wchar_t* path) {
        for(int cell=0;cell<4;++cell) layers.push_back({path,cell});
    };
    const auto pilot=Background::PilotMaterialFolders();
    const auto junction=Background::JunctionPilotMaterialFolders();
    for(auto path:Background::PreviewAtlasPaths()) atlas(path);
    for(auto folder:pilot) layers.push_back({std::wstring(folder)+L"/basecolor.png"});
    for(auto path:Background::ReferenceMaterialPaths()) layers.push_back({path});
    atlas(L"Assets/terrain-variants-natural-v2.png");
    for(auto folder:junction) layers.push_back({std::wstring(folder)+L"/basecolor.png"});
    for(bool roughness:{false,true}) {
        const auto suffix=roughness?L"/roughness.png":L"/normal.png";
        for(auto folders:{pilot,junction})
            for(auto folder:folders) layers.push_back({std::wstring(folder)+suffix,-1,roughness});
    }
    return layers;
}

void Require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}

void Hash(std::uint64_t& value,const void* buffer,size_t size) {
    const auto* bytes=static_cast<const unsigned char*>(buffer);
    for(size_t i=0;i<size;++i) {value^=bytes[i];value*=1099511628211ULL;}
}

std::uint64_t Fingerprint(const fs::path& root,const std::vector<Layer>& layers) {
    constexpr std::uint64_t basis=14695981039346656037ULL;
    std::map<std::wstring,std::uint64_t> files;
    std::uint64_t hash=basis;
    for(const auto& layer:layers) {
        if(!files.count(layer.path)) {
            std::ifstream source(root/layer.path,std::ios::binary);
            if(!source) throw std::runtime_error("Cannot open "+fs::path(layer.path).string());
            std::uint64_t contents=basis;
            std::array<char,65536> block;
            while(source.read(block.data(),block.size()) || source.gcount())
                Hash(contents,block.data(),size_t(source.gcount()));
            Require(source.eof(),"Cannot read source material");
            files.emplace(layer.path,contents);
        }
        Hash(hash,layer.path.data(),layer.path.size()*sizeof(wchar_t));
        Hash(hash,&files.at(layer.path),sizeof(hash));
        Hash(hash,&layer.cell,sizeof(layer.cell));
        Hash(hash,&layer.roughness,sizeof(layer.roughness));
    }
    return hash;
}

std::vector<unsigned char> DecodeMaterial(const fs::path& path,int legacyCell) {
    Gdiplus::Bitmap source(path.c_str());
    Require(source.GetLastStatus()==Gdiplus::Ok,"Background material map missing");
    Require(source.GetWidth()==source.GetHeight() && source.GetWidth()>=2,"Material must be square");
    const int side=int(source.GetWidth()),cellSide=legacyCell<0?side:side/2;
    // Clone before filtering: bicubic filtering cannot reach a neighboring atlas cell.
    const Gdiplus::Rect crop(legacyCell<0?0:(legacyCell%2)*cellSide,
        legacyCell<0?0:(legacyCell/2)*cellSide,cellSide,cellSide);
    std::unique_ptr<Gdiplus::Bitmap> isolated(source.Clone(crop,PixelFormat32bppARGB));
    Require(isolated && isolated->GetLastStatus()==Gdiplus::Ok,"Material isolation failed");
    const Gdiplus::Rect target(0,0,Pack::Side,Pack::Side);
    Gdiplus::Bitmap canvas(Pack::Side,Pack::Side,PixelFormat32bppARGB);
    {
        Gdiplus::Graphics graphics(&canvas);
        Gdiplus::ImageAttributes edge;
        Require(edge.SetWrapMode(Gdiplus::WrapModeTileFlipXY)==Gdiplus::Ok,"Cannot set atlas edge mode");
        Require(graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic)==Gdiplus::Ok,
                "Cannot set material interpolation");
        Require(graphics.DrawImage(isolated.get(),target,0,0,cellSide,cellSide,Gdiplus::UnitPixel,&edge)==Gdiplus::Ok,
                "Material resize failed");
    }
    std::vector<unsigned char> pixels(size_t(Pack::Side)*Pack::Side*4);
    Gdiplus::BitmapData data={};
    Require(canvas.LockBits(&target,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)==Gdiplus::Ok,
            "Image decode failed");
    // OpenGL V=0 is the image bottom; normal green therefore follows world +Y.
    for(int y=0;y<Pack::Side;y++) std::memcpy(pixels.data()+size_t(y)*Pack::Side*4,
        static_cast<unsigned char*>(data.Scan0)+ptrdiff_t(Pack::Side-1-y)*data.Stride,Pack::Side*4);
    Require(canvas.UnlockBits(&data)==Gdiplus::Ok,"Image unlock failed");
    return pixels;
}

void BakeBuildingMaterials(const fs::path& root,const fs::path& output,const fs::path& temporary) {
    namespace P=BuildingMaterialPack;
    const wchar_t* families[]={L"concrete",L"painted_metal",L"brick",L"wood",L"roof",L"stone",L"bare_metal",L"gravel"};
    std::vector<Layer> sources;
    for(int map=0;map<2;++map) for(const auto* family:families)
        sources.push_back({std::wstring(L"Assets/Models/Materials/")+family+(map?L"/normal_roughness.png":L"/basecolor.png")});
    P::Header header={P::Magic,1,Fingerprint(root,sources)};
    std::array<float,256> linear={};
    for(int value=0;value<256;++value) {
        const float x=value/255.f;
        linear[value]=x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
    }
    header.means[0]=header.means[1]=header.means[2]=1.f;
    header.means[3]=128.f/255.f;
    std::vector<unsigned char> pixels(P::LayerBytes);
    fs::create_directories(output.parent_path());
    std::ofstream pack(temporary,std::ios::binary);
    pack.exceptions(std::ios::badbit|std::ios::failbit);
    pack.write(reinterpret_cast<const char*>(&header),sizeof(header));
    for(int map=0;map<2;++map) for(int layer=1;layer<P::Layers;++layer) {
        const auto path=root/sources[map*(P::Layers-1)+layer-1].path;
        Gdiplus::Bitmap bitmap(path.c_str());
        Require(bitmap.GetLastStatus()==Gdiplus::Ok && bitmap.GetWidth()==P::Side && bitmap.GetHeight()==P::Side,
                "Building material missing or not 1024 square");
        Gdiplus::Rect rect(0,0,P::Side,P::Side);Gdiplus::BitmapData data={};
        Require(bitmap.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)==Gdiplus::Ok,
                "Building material decode failed");
        double means[4]={};
        for(int y=0;y<P::Side;++y) {
            const auto* src=static_cast<const unsigned char*>(data.Scan0)+ptrdiff_t(y)*data.Stride;
            auto* dst=pixels.data()+y*P::Side*4;
            for(int x=0;x<P::Side;++x,src+=4,dst+=4) {
                dst[0]=src[2];dst[1]=src[1];dst[2]=src[0];dst[3]=src[3];
                if(map) means[3]+=dst[2]/255.0;
                else for(int c=0;c<3;++c) means[c]+=linear[dst[c]];
            }
        }
        Require(bitmap.UnlockBits(&data)==Gdiplus::Ok,"Building material unlock failed");
        for(int c=map?3:0;c<(map?4:3);++c) header.means[layer*4+c]=float(means[c]/(P::Side*P::Side));
        header.pixels[map][layer-1]=P::Checksum(pixels.data(),pixels.size());
        pack.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
    }
    Require(pack.tellp()==P::FileSize,"Unexpected building material array size");
    header.checksum=P::Checksum(&header,offsetof(P::Header,checksum));
    pack.seekp(0).write(reinterpret_cast<const char*>(&header),sizeof(header));pack.close();
    Require(MoveFileExW(temporary.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,
            "Cannot publish building material pack");
}

int wmain(int argc,wchar_t** argv) {
    const bool buildings=argc==4 && std::wstring(argv[3])==L"--buildings";
    if(argc!=3 && !buildings) return 2;
    const fs::path root=argv[1],output=argv[2];
    const fs::path temporary=output.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    ULONG_PTR token=0;
    try {
        if(buildings) {
            Gdiplus::GdiplusStartupInput startup;
            Require(Gdiplus::GdiplusStartup(&token,&startup,nullptr)==Gdiplus::Ok,"GDI+ initialization failed");
            BakeBuildingMaterials(root,output,temporary);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        const auto layers=MaterialLayers();
        const Pack::Header header={Pack::Magic,Pack::Version,Fingerprint(root,layers)};
        Pack::Header old={};
        std::ifstream existing(output,std::ios::binary|std::ios::ate);
        if(existing.tellg()==Pack::FileSize && existing.seekg(0).read(reinterpret_cast<char*>(&old),sizeof(old)) &&
           old.magic==header.magic && old.version==header.version && old.sourceFingerprint==header.sourceFingerprint)
            return 0;
        existing.close();
        Gdiplus::GdiplusStartupInput startup;
        Require(Gdiplus::GdiplusStartup(&token,&startup,nullptr)==Gdiplus::Ok,"GDI+ initialization failed");
        fs::create_directories(output.parent_path());
        std::ofstream pack(temporary,std::ios::binary);
        pack.exceptions(std::ios::badbit|std::ios::failbit);
        pack.write(reinterpret_cast<const char*>(&header),sizeof(header));
        for(const auto& layer:layers) {
            auto pixels=DecodeMaterial(root/layer.path,layer.cell);
            if(layer.roughness) {
                const size_t count=pixels.size()/4;
                for(size_t i=0;i<count;++i) pixels[i]=pixels[4*i+2];
                pixels.resize(count);
            }
            pack.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
        }
        Require(pack.tellp()==Pack::FileSize,"Unexpected material array size");
        pack.close();
        Require(MoveFileExW(temporary.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,
                "Cannot publish background material pack");
        Gdiplus::GdiplusShutdown(token);
        std::wcout<<L"Baked "<<layers.size()<<L" background layers into "<<output<<L'\n';
        return 0;
    } catch(const std::exception& error) {
        if(token) Gdiplus::GdiplusShutdown(token);
        DeleteFileW(temporary.c_str());
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
