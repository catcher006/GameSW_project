#pragma once
#include "BuildingInterior.h"
#include <Windows.h>
#include <array>
#include <fstream>

namespace BuildingMapMetadata {
constexpr wchar_t Filename[]=L"Assets/Models/building-map-v1.bin";
// Increment when the record layout or the rules for interpreting its contents change.
constexpr std::uint32_t Magic=0x314d424d;
struct SourceStamp {
    std::uint64_t bytes=0,modified=0;
    bool operator==(const SourceStamp& other) const {return bytes==other.bytes && modified==other.modified;}
};
struct Record {
    SourceStamp source;
    ModularBuildings::Bounds bounds;
    std::uint32_t present=0,enterable=0;
};
static_assert(sizeof(Record)==48,"Unexpected building map record layout");
using Records=std::array<Record,ModularBuildings::ModelCount>;

inline SourceStamp Stamp(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExA(path.c_str(),GetFileExInfoStandard,&data)) return {};
    return {(std::uint64_t(data.nFileSizeHigh)<<32)|data.nFileSizeLow,
            (std::uint64_t(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime};
}

inline Record Inspect(int id) {
    Record result;
    if(const auto* model=ModularBuildings::Get(id)) {
        result.source=Stamp(model->source);
        result.bounds=model->bounds;
        result.present=1;
        result.enterable=BuildingInterior::Get(id)!=nullptr;
    }
    return result;
}

// The map describes distant buildings too. Match the packaged summaries to the
// actual model files so custom assets and older installations keep their metadata.
inline Records ReadMapRecords() {
    std::wstring path(32768,L'\0');
    const auto length=GetModuleFileNameW(nullptr,&path[0],static_cast<DWORD>(path.size()));
    path.resize(length);
    path.resize(path.find_last_of(L"\\/")+1);
    std::ifstream file(path+Filename,std::ios::binary);
    Records records{};
    std::uint32_t magic=0;
    const bool indexed=file.read(reinterpret_cast<char*>(&magic),sizeof(magic)) && magic==Magic &&
        file.read(reinterpret_cast<char*>(records.data()),sizeof(records)) && file.peek()==std::char_traits<char>::eof();
    for(int id=0;id<ModularBuildings::ModelCount;++id) {
        if(indexed) {
            SourceStamp current;
            for(auto root:ModularBuildings::ModelRoots()) {
                current=Stamp(std::string(root)+ModularBuildings::AssetPath(id));
                if(current.bytes) break;
            }
            const auto& r=records[id];
            if(current==r.source && r.present==(current.bytes!=0) && r.enterable<=r.present) continue;
        }
        records[id]=Inspect(id);
    }
    return records;
}
}
