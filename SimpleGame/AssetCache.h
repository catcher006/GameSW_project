#pragma once
#include <Windows.h>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

// Cache only derived pixels. A changed PNG or processing version forces a rebuild.
namespace AssetCache {
struct Header {
    std::uint32_t magic, version, byteCount, reserved;
    std::uint64_t sourceSize, sourceTime;
};
inline bool Disabled() { return GetEnvironmentVariableW(L"GAME_DISABLE_ASSET_CACHE",nullptr,0)>0; }
inline bool SourceHeader(const std::wstring& source,std::size_t size,Header& header) {
    WIN32_FILE_ATTRIBUTE_DATA info={};
    if(!GetFileAttributesExW(source.c_str(),GetFileExInfoStandard,&info)) return false;
    header={0x41534348,1,static_cast<std::uint32_t>(size),0,
        (std::uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow,
        (std::uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime};
    return true;
}
inline std::wstring Path(const std::wstring& source) {
    const auto split=source.find_last_of(L"\\/");
    return source.substr(0,split+1)+L"..\\AssetCache\\"+source.substr(split+1)+L".rgba";
}
inline bool Load(const std::wstring& source,std::vector<unsigned char>& bytes,std::uint32_t version=1) {
    if(Disabled()) return false;
    Header expected={},actual={};
    if(!SourceHeader(source,bytes.size(),expected)) return false;
    expected.version=version;
    std::ifstream input(Path(source),std::ios::binary);
    input.read(reinterpret_cast<char*>(&actual),sizeof(actual));
    if(!input || actual.magic!=expected.magic || actual.version!=expected.version ||
        actual.byteCount!=expected.byteCount || actual.sourceSize!=expected.sourceSize ||
        actual.sourceTime!=expected.sourceTime) return false;
    input.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    return bool(input);
}
inline void Save(const std::wstring& source,const std::vector<unsigned char>& bytes,std::uint32_t version=1) {
    if(Disabled()) return;
    Header header={};if(!SourceHeader(source,bytes.size(),header)) return;
    header.version=version;
    const auto path=Path(source);
    CreateDirectoryW(path.substr(0,path.find_last_of(L"\\/")).c_str(),nullptr);
    const auto temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
    output.write(reinterpret_cast<const char*>(&header),sizeof(header));
    output.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());output.close();
    if(!output.fail()) MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
    else DeleteFileW(temporary.c_str());
}
}
