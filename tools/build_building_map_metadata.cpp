#define NOMINMAX
#include "../SimpleGame/BuildingMapMetadata.h"
#include <filesystem>
#include <iostream>

int wmain(int argc,wchar_t** argv) {
    if(argc!=2) return 2;
    namespace fs=std::filesystem;
    using namespace BuildingMapMetadata;
    const fs::path output=argv[1];
    try {
        Records records{};
        for(int id=0;id<ModularBuildings::ModelCount;++id) {
            auto& r=records[id];
            r=Inspect(id);
            if(!r.present) {
                for(const auto& root:ModularBuildings::ModelRoots()) {
                    const auto path=root+ModularBuildings::AssetPath(id);
                    if(GetFileAttributesW(ModularBuildings::NativeModelPath(path).c_str())!=INVALID_FILE_ATTRIBUTES)
                        throw std::runtime_error("Cannot index invalid building model: "+path);
                }
                continue;
            }
            const int source=ModularBuildings::SourceModel(id);
            if(source!=id) {
                r.content=records[source].content;
                r.bytes=records[source].bytes;
                continue;
            }
            HANDLE file=OpenSource(id);
            if(file==INVALID_HANDLE_VALUE) throw std::runtime_error("Missing building model");
            r.bytes=Identity(file).bytes;
            const bool hashed=HashModel(file,r.content);
            CloseHandle(file);
            if(!hashed || !r.bytes) throw std::runtime_error("Cannot fingerprint building model");
        }
        fs::create_directories(output.parent_path());
        if(!WriteTable(output.wstring(),Magic,records)) throw std::runtime_error("Cannot publish building map metadata");
        return 0;
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
