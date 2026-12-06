#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace BackgroundMaterialPack {
constexpr wchar_t FileName[]=L"Assets/Background/materials-v1.pack";
constexpr int Side=512, Colors=30, Normals=8, Roughness=8;
constexpr std::uint32_t Magic=0x504d4742; // BGMP, little endian
// Bump when the pixel processing recipe or on-disk layout changes.
constexpr std::uint32_t Version=1;
struct Header {
    std::uint32_t magic, version;
    std::uint64_t sourceFingerprint;
};
static_assert(sizeof(Header)==16,"Unexpected material pack header");
constexpr std::int64_t FileSize=sizeof(Header)+Side*Side*(4*Colors+4*Normals+Roughness);
}

namespace BuildingMaterialPack {
constexpr wchar_t FileName[]=L"Assets/Models/Materials/building-pbr-v1.pack";
constexpr int Side=1024, Layers=9, LayerBytes=Side*Side*4;
constexpr std::uint32_t Magic=0x31524250; // PBR1
struct Header {
    std::uint32_t magic,version;
    std::uint64_t sourceFingerprint;
    float means[Layers*4];
    std::uint32_t pixels[2][Layers-1];
    std::uint32_t checksum,reserved;
};
static_assert(sizeof(Header)==232,"Unexpected building material header");
constexpr std::int64_t FileSize=sizeof(Header)+2LL*(Layers-1)*LayerBytes;
inline std::uint32_t Checksum(const void* data,std::size_t size) {
    // All records consist of 32-bit words. memcpy also handles unaligned pixel storage.
    const auto* bytes=static_cast<const unsigned char*>(data);
    std::uint32_t h=2166136261u;
    for(std::size_t i=0;i<size;i+=4) {
        std::uint32_t word;
        std::memcpy(&word,bytes+i,sizeof(word));
        h=(h^word)*16777619u;
    }
    return h;
}
}
