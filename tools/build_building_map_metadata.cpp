#define NOMINMAX
#include "../SimpleGame/BuildingMapMetadata.h"
#include <filesystem>
#include <iostream>

int wmain(int argc,wchar_t** argv) {
    if(argc!=2) return 2;
    namespace fs=std::filesystem;
    using namespace BuildingMapMetadata;
    const fs::path output=argv[1];
    const fs::path temp=output.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    try {
        Records records{};
        for(int id=0;id<ModularBuildings::ModelCount;++id) records[id]=Inspect(id);
        fs::create_directories(output.parent_path());
        std::ofstream file(temp,std::ios::binary);
        file.exceptions(std::ios::failbit|std::ios::badbit);
        file.write(reinterpret_cast<const char*>(&Magic),sizeof(Magic));
        file.write(reinterpret_cast<const char*>(records.data()),sizeof(records));
        file.close();
        if(!MoveFileExW(temp.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot publish building map metadata");
        return 0;
    } catch(const std::exception& error) {
        DeleteFileW(temp.c_str());
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
