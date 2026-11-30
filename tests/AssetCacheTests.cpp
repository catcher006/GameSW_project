#include "../SimpleGame/AssetCache.h"
#include <cassert>
#include <iostream>

int main() {
    SetEnvironmentVariableW(L"GAME_DISABLE_ASSET_CACHE",nullptr);
    CreateDirectoryW(L"Debug\\asset-cache-test",nullptr);
    CreateDirectoryW(L"Debug\\asset-cache-test\\Assets",nullptr);
    const std::wstring source=L"Debug\\asset-cache-test\\Assets\\test.png";
    {std::ofstream file(source,std::ios::binary);file<<"test source";}
    std::vector<unsigned char> original(32,127),copy(32,0);
    assert(!AssetCache::Load(source,copy));
    AssetCache::Save(source,original);
    assert(AssetCache::Load(source,copy) && copy==original);
    assert(!AssetCache::Load(source,copy,2));
    AssetCache::Save(source,original,2);
    assert(AssetCache::Load(source,copy,2) && copy==original);
    assert(!AssetCache::Load(source,copy));
    AssetCache::Save(source,original);
    SetEnvironmentVariableW(L"GAME_DISABLE_ASSET_CACHE",L"1");
    assert(!AssetCache::Load(source,copy));
    SetEnvironmentVariableW(L"GAME_DISABLE_ASSET_CACHE",nullptr);
    std::vector<unsigned char> wrongSize(31);
    assert(!AssetCache::Load(source,wrongSize));
    {std::ofstream file(AssetCache::Path(source),std::ios::binary|std::ios::trunc);file<<"broken";}
    assert(!AssetCache::Load(source,copy));
    AssetCache::Save(source,original);
    HANDLE file=CreateFileW(source.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    assert(file!=INVALID_HANDLE_VALUE);
    FILETIME time={};GetFileTime(file,nullptr,nullptr,&time);++time.dwHighDateTime;
    assert(SetFileTime(file,nullptr,nullptr,&time));CloseHandle(file);
    assert(!AssetCache::Load(source,copy));
    DeleteFileW(AssetCache::Path(source).c_str());DeleteFileW(source.c_str());
    RemoveDirectoryW(L"Debug\\asset-cache-test\\AssetCache");
    RemoveDirectoryW(L"Debug\\asset-cache-test\\Assets");
    RemoveDirectoryW(L"Debug\\asset-cache-test");
    std::cout<<"PASS: pixel cache roundtrip, bypass, size, corruption, and source invalidation\n";
}
