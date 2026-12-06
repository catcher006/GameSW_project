#pragma once
#include <cstdint>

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
