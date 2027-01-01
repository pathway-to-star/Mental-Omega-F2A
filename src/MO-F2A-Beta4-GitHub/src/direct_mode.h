#pragma once
#include "party_mode.h"
#include <filesystem>

namespace direct {
namespace fs=std::filesystem;
inline bool stockModules(const fs::path& folder,bool& privatePlay) {
    // Own only one explicitly named plugin beside the stock launcher.
    bool found=false;
    for (const auto& entry:fs::directory_iterator(folder)) {
        const auto& path=entry.path();
        if (_wcsicmp(path.extension().c_str(),L".dll")) continue;
        const auto name=path.filename();
        if (name==L"MOF2A-Private.dll" || name==L"MOF2A-Solo.dll") {
            if (found || !entry.is_regular_file() || fs::canonical(path)!=path) return false;
            found=true;
            privatePlay=name==L"MOF2A-Private.dll";
            continue;
        }
        bool known=false;
        for (const auto* allowed:{L"Ares.dll",L"BINKW32.DLL",L"Blowfish.dll",L"cncnet5.dll",
                L"cncnet5mo.dll",L"ddraw.dll",L"MadMilkman.Ini.dll",L"qres32.dll"})
            if (!_wcsicmp(name.c_str(),allowed)) known=true;
        if (!known) return false;
    }
    return found;
}

// Native command IDs are checked again in the dispatcher. A custom binding
// never disables the shared simulation on just one machine.
struct Keys { bool alliance{}, bookmark{}, health{}, shiftFree{}; };
inline Keys profile(const std::string* text) {
    if (!text) return {true,true,false,true}; // validated stock defaults
    duo::Fields rows;
    if (!duo::read(*text,rows)) return {};
    Keys keys{rows["Hotkey.ToggleAlliance"]=="65",rows["Hotkey.View2"]=="113",
              rows["Hotkey.HealthNav"]=="113",true};
    for (const auto& [name,value]:rows) {
        if (name.rfind("Hotkey.",0)!=0) continue;
        if (value=="65" && name!="Hotkey.ToggleAlliance") keys.alliance=false;
        if (value=="113" && name!="Hotkey.View2") keys.bookmark=false;
        if (value=="113" && name!="Hotkey.HealthNav") keys.health=false;
        if (value=="369") keys.shiftFree=false;
    }
    return keys;
}
constexpr unsigned view2=0x7EBD74, healthNav=0x7EB93C;
constexpr bool choose(unsigned key,unsigned command,Keys keys) {
    return key==113 && ((keys.bookmark && command==view2) || (keys.health && command==healthNav));
}
constexpr unsigned modifier(unsigned chord,unsigned command,Keys keys) {
    if (chord!=369) return 0;
    if (keys.bookmark && keys.shiftFree && command==view2) return 0x55DFD3;
    if (keys.health && command==healthNav) return 0x55DF89;
    return 0;
}
inline unsigned select(const std::string& spawn,bool privatePlay) {
    duo::Fields settings;
    unsigned others{};
    if (!duo::read(spawn,settings,&others)) return 0;
    const auto n=party::room(settings,others);
    return (n==1 || privatePlay) ? n : 0;
}
}
