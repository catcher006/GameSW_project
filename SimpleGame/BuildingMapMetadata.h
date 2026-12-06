#pragma once
#include "BuildingInterior.h"
#include <Windows.h>
#include <bcrypt.h>
#include <array>
#include <fstream>
#include <iostream>
#pragma comment(lib,"bcrypt.lib")

namespace BuildingMapMetadata {
constexpr wchar_t Filename[]=L"Assets/Models/building-map-v1.bin";
// Keep the distribution path stable. MBM2 includes the model contents and verifies the record table.
constexpr std::uint32_t Magic=0x324d424d,CacheMagic=0x3143424d;
using Digest=std::array<unsigned char,32>;
struct Record {
    std::uint64_t bytes=0;
    Digest content{};
    ModularBuildings::Bounds bounds;
    std::uint32_t present=0,enterable=0;
};
static_assert(sizeof(Record)==72,"Unexpected building map record layout");
using Records=std::array<Record,ModularBuildings::ModelCount>;

struct FileIdentity {
    std::uint64_t bytes=0,file=0,modified=0,changed=0;
    DWORD volume=0;
    bool operator==(const FileIdentity& o) const {
        return bytes==o.bytes && file==o.file && volume==o.volume && modified==o.modified && changed==o.changed;
    }
};
struct VerifiedFiles {
    Digest index{};
    std::array<FileIdentity,ModularBuildings::Count> files{};
};

inline Digest TableDigest(void* data,size_t length) {
    Digest result{};
    if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,static_cast<PUCHAR>(data),
        static_cast<ULONG>(length),result.data(),static_cast<ULONG>(result.size()))<0)
        throw std::runtime_error("Cannot digest building metadata");
    return result;
}

template<class T>
bool ReadTable(const std::wstring& path,std::uint32_t magic,T& table,Digest& digest) {
    std::ifstream file(path,std::ios::binary);
    std::uint32_t version=0;
    return file.read(reinterpret_cast<char*>(&version),sizeof(version)) && version==magic &&
        file.read(reinterpret_cast<char*>(&table),sizeof(table)) &&
        file.read(reinterpret_cast<char*>(digest.data()),digest.size()) &&
        file.peek()==std::char_traits<char>::eof() && digest==TableDigest(&table,sizeof(table));
}

template<class T>
bool WriteTable(const std::wstring& path,std::uint32_t magic,T& table) {
    const auto digest=TableDigest(&table,sizeof(table));
    const auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetCurrentThreadId())+L".tmp";
    std::ofstream file(tmp,std::ios::binary|std::ios::trunc);
    file.write(reinterpret_cast<const char*>(&magic),sizeof(magic));
    file.write(reinterpret_cast<const char*>(&table),sizeof(table));
    file.write(reinterpret_cast<const char*>(digest.data()),digest.size());
    file.close();
    if(!file.fail() && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}

inline FileIdentity Identity(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file,&info)) return {};
    FileIdentity id{};
    id.bytes=(std::uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    id.volume=info.dwVolumeSerialNumber;
    id.file=(std::uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
    id.modified=(std::uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
    FILE_BASIC_INFO basic{};
    wchar_t fs[32]{};
    // On filesystems without NTFS change-time semantics, validate the bytes on each launch.
    if(GetFileInformationByHandleEx(file,FileBasicInfo,&basic,sizeof(basic)) &&
        GetVolumeInformationByHandleW(file,nullptr,0,nullptr,nullptr,nullptr,fs,32) && wcscmp(fs,L"NTFS")==0)
        id.changed=basic.ChangeTime.QuadPart;
    return id;
}

inline bool HashModel(HANDLE file,Digest& digest) {
    BCRYPT_HASH_HANDLE hash=nullptr;
    if(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&hash,nullptr,0,nullptr,0,0)<0) return false;
    std::array<unsigned char,32768> buffer;
    DWORD count=0;
    bool ok=true;
    do {
        ok=ReadFile(file,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr) &&
            BCryptHashData(hash,buffer.data(),count,0)>=0;
    } while(ok && count);
    ok=ok && BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
    BCryptDestroyHash(hash);
    return ok;
}

inline Record Inspect(int id) {
    Record result;
    if(const auto* model=ModularBuildings::Get(id)) {
        result.bounds=model->bounds;
        result.present=1;
        result.enterable=BuildingInterior::Get(id)!=nullptr;
    }
    return result;
}

inline HANDLE OpenSource(int id) {
    for(const auto& root:ModularBuildings::ModelRoots()) {
        const auto path=root+ModularBuildings::AssetPath(id);
        HANDLE file=CreateFileW(ModularBuildings::NativeModelPath(path).c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
            OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(file!=INVALID_HANDLE_VALUE) return file;
        if(GetLastError()!=ERROR_PATH_NOT_FOUND && GetLastError()!=ERROR_FILE_NOT_FOUND) break;
    }
    return INVALID_HANDLE_VALUE;
}

inline std::wstring VerificationPath(const std::wstring& index) {
    std::wstring dir(32768,L'\0');
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",&dir[0],static_cast<DWORD>(dir.size()));
    if(!n || n>=dir.size()) return {};
    dir.resize(n);dir+=L"\\Reascend";
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    HANDLE file=CreateFileW(index.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE) return {};
    auto id=Identity(file);
    CloseHandle(file);
    return dir+L"\\building-index-"+std::to_wstring(id.volume)+L"-"+std::to_wstring(id.file)+L".cache";
}

inline bool ValidBounds(const ModularBuildings::Bounds& b) {
    return std::isfinite(b.minimum.x) && std::isfinite(b.minimum.y) && std::isfinite(b.minimum.z) &&
        std::isfinite(b.maximum.x) && std::isfinite(b.maximum.y) && std::isfinite(b.maximum.z) &&
        b.minimum.x<=b.maximum.x && b.minimum.y<=b.maximum.y && b.minimum.z<=b.maximum.z;
}

inline Records ReadMapRecords() {
    std::wstring path(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,&path[0],static_cast<DWORD>(path.size()));
    path.resize(n);path.resize(path.find_last_of(L"\\/")+1);path+=Filename;
    Records records{};
    Digest index{};
    bool indexed=ReadTable(path,Magic,records,index);
    VerifiedFiles verified{};
    const auto cache=indexed?VerificationPath(path):std::wstring{};
    Digest stored{};
    if(cache.empty() || !ReadTable(cache,CacheMagic,verified,stored) || verified.index!=index) verified={};
    verified.index=index;
    bool dirty=false;
    std::array<bool,ModularBuildings::Count> valid{};
    for(int id=0;id<ModularBuildings::ModelCount;++id) {
        const int source=ModularBuildings::SourceModel(id);
        const auto& r=records[id];
        if(indexed && id==source) {
            HANDLE file=OpenSource(id);
            if(file!=INVALID_HANDLE_VALUE) {
                const auto identity=Identity(file);
                auto& previous=verified.files[id];
                if(r.present==1 && identity.bytes && identity.bytes==r.bytes) {
                    valid[id]=identity.changed && identity.file && previous==identity;
                    if(!valid[id]) {
                        Digest content{};
                        valid[id]=HashModel(file,content) && r.content==content;
                        if(valid[id] && identity.file && identity.changed) {previous=identity;dirty=true;}
                    }
                }
                CloseHandle(file);
            }
        }
        if(valid[source] && r.present==1 && r.enterable<=1 && ValidBounds(r.bounds)) continue;
        try {records[id]=Inspect(id);}
        catch(const std::runtime_error& e) {
            std::cerr << "Building metadata unavailable: " << e.what() << '\n';
            records[id]={};
        }
    }
    if(dirty && !cache.empty()) WriteTable(cache,CacheMagic,verified);
    return records;
}
}
