#pragma once
#include <Windows.h>
#include <string>
#include <vector>

// Spawn once at game startup; Python prepares/reuses the server before opening the browser.
inline bool LaunchGameMonitoring() {
    wchar_t executable[32768]={};
    if(!GetModuleFileNameW(nullptr,executable,32768)) return false;
    std::wstring directory(executable);
    directory.resize(directory.find_last_of(L"\\/"));
    std::wstring script;
    for(int level=0;level<5;++level) {
        const auto candidate=directory+L"\\tools\\monitoring\\server.py";
        if(GetFileAttributesW(candidate.c_str())!=INVALID_FILE_ATTRIBUTES) {script=candidate;break;}
        const auto split=directory.find_last_of(L"\\/");
        if(split==std::wstring::npos) break;
        directory.resize(split);
    }
    if(script.empty()) return false;
    wchar_t configured[32768]={};
    const DWORD length=GetEnvironmentVariableW(L"GAME_MONITOR_PATH",configured,32768);
    if(length>=32768) return false;
    const std::wstring snapshot=length?configured:directory+L"\\monitoring-snapshot.json";
    const auto arguments=L" \""+script+L"\" --open-browser --reuse-existing --snapshot \""+snapshot+L"\"";
    for(const auto& interpreter: {L"python.exe",L"py.exe -3"}) {
        const std::wstring command=std::wstring(interpreter)+arguments;
        std::vector<wchar_t> buffer(command.begin(),command.end());buffer.push_back(0);
        STARTUPINFOW startup={};startup.cb=sizeof(startup);
        PROCESS_INFORMATION process={};
        if(CreateProcessW(nullptr,buffer.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
            nullptr,directory.c_str(),&startup,&process)) {
            CloseHandle(process.hThread);CloseHandle(process.hProcess);return true;
        }
    }
    return false;
}
