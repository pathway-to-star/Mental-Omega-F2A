#pragma once
#include <string>
#include <map>
#include <sstream>

namespace duo {
using Fields=std::map<std::string,std::string>;
inline std::string clean(std::string s) {
    auto i=s.find_first_not_of(" \r\t");
    return i==s.npos ? "" : s.substr(i,s.find_last_not_of(" \r\t")-i+1);
}
inline bool read(const std::string& text, Fields& out,unsigned* others=nullptr) {
    if (text.size()>131072 || text.find('\0')!=text.npos) return false;
    std::istringstream stream(text);
    std::string line,section;
    Fields sections;
    if (others) *others=0;
    while (std::getline(stream,line)) {
        if (line.compare(0,3,"\xef\xbb\xbf")==0) line.erase(0,3);
        line=clean(line);
        if (line.empty() || line[0]==';' || line[0]=='#') continue;
        if (line[0]=='[' && line.back()==']') {
            section=clean(line.substr(1,line.size()-2));
            if (section.empty() || !sections.emplace(section,"").second) return false;
            if (section.compare(0,5,"Other")==0) {
                if (section.size()!=6 || section[5]<'1' || section[5]>'7') return false;
                if (others) *others |= 1u<<(section[5]-'1');
                else if (section!="Other1") return false;
            }
            continue;
        }
        auto sep=line.find('=');
        if (section.empty() || sep==0 || sep==line.npos) return false;
        auto key=clean(line.substr(0,sep));
        auto value=clean(line.substr(sep+1));
        if (!out.emplace(section+"."+key,value).second) return false;
    }
    return true;
}
enum class Build { C1, C2, C3, Beta };
inline bool allowedAI(const std::string& count,Build build) {
    // PlayerCount counts humans separately. MultiplayerGameLobby has slots 0..7.
    constexpr int maxAI=8-2;
    return count.size()==1 && count[0]>='0' &&
           count[0]<='0'+(build==Build::C1 ? 0 : maxAI);
}
inline bool roomFor(const std::string& settings,const std::string& agreement,
                    const std::string& profile,Build build) {
    Fields s,a,k;
    if (!read(settings,s) || !read(agreement,a) || !read(profile,k)) return false;
    // The spawner doesn't always expose lobby policy. Require explicit, named,
    // bilateral manual enrollment. An explicit incompatible flag always wins.
    const auto consent=build==Build::Beta ? "PRIVATE_UNRANKED_SAME_BUILD_BETA010B2" :
                       build==Build::C3 ? "PRIVATE_UNRANKED_SAME_BUILD_C3" :
                       build==Build::C2 ? "PRIVATE_UNRANKED_SAME_BUILD_C2" :
                                        "PRIVATE_UNRANKED_SAME_BUILD_C1";
    if ((build==Build::C3 || build==Build::Beta) && a.size()!=3) return false;
    if (a["Duo.Consent"]!=consent ||
        a["Duo.Me"].empty() || a["Duo.Friend"].empty() || a["Duo.Me"]==a["Duo.Friend"] ||
        a["Duo.Me"]!=s["Settings.Name"] || a["Duo.Friend"]!=s["Other1.Name"]) return false;
    for (auto key:{"Settings.Ranked","Settings.IsRanked","Settings.Ladder","Settings.QuickMatch",
                   "Settings.IsSinglePlayer","Settings.IsCoop"})
        if (s.count(key) && s[key]!="False" && s[key]!="0") return false;
    for (auto key:{"Settings.Private","Settings.PasswordProtected","Settings.IsPrivate"})
        if (s.count(key) && s[key]!="True" && s[key]!="1") return false;
    for (const auto& row:k) if ((row.second=="113" && row.first!="Hotkey.HealthNav") ||
        (row.second=="65" && row.first!="Hotkey.ToggleAlliance")) return false;
    return s["Settings.PlayerCount"]=="2" && allowedAI(s["Settings.AIPlayers"],build) &&
        s["Settings.Protocol"]=="2" && s["Settings.Scenario"]=="spawnmap.ini" &&
        (s["Settings.UIGameMode"]=="Standard" || s["Settings.UIGameMode"]=="常规作战") &&
        s["Settings.IsSpectator"]=="False" && s["Other1.IsSpectator"]=="False" &&
        !s["Settings.GameID"].empty() && !s["Tunnel.Ip"].empty() && !s["Tunnel.Port"].empty() &&
        k["Hotkey.HealthNav"]=="113" && k["Hotkey.ToggleAlliance"]=="65";
}
inline bool permitted(const std::string& settings,const std::string& agreement,const std::string& profile) {
    return roomFor(settings,agreement,profile,Build::C1);
}
inline bool permittedC2(const std::string& settings,const std::string& agreement,const std::string& profile) {
    return roomFor(settings,agreement,profile,Build::C2);
}
inline bool permittedC3(const std::string& settings,const std::string& agreement,const std::string& profile) {
    return roomFor(settings,agreement,profile,Build::C3);
}
}
