#pragma once
#include "duo_room.h"

namespace party {
// Zero means denied. Keep the exact lobby count for the live session check.
// No player name, nickname hash, or machine identifier enters this decision.
constexpr unsigned seats=8;
inline unsigned room(duo::Fields& s,unsigned others) {
    const auto humans=s["Settings.PlayerCount"], ai=s["Settings.AIPlayers"];
    if (humans.size()!=1 || humans[0]<'1' || humans[0]>'8' ||
        ai.size()!=1 || ai[0]<'0' || ai[0]>'7') return 0;
    const unsigned n=humans[0]-'0', bots=ai[0]-'0';
    if (n+bots<2 || n+bots>seats || others!=((1u<<(n-1))-1) ||
        s["Settings.Scenario"]!="spawnmap.ini" || s["Settings.IsSpectator"]!="False" ||
        (s["Settings.UIGameMode"]!="Standard" && s["Settings.UIGameMode"]!="常规作战")) return 0;
    for (auto key:{"Settings.Ranked","Settings.IsRanked","Settings.Ladder","Settings.QuickMatch",
                   "Settings.IsCoop","Settings.LoadSaveGame","Settings.IsCampaign"})
        if (s.count(key) && s[key]!="False" && s[key]!="0") return 0;
    if (n==1) {
        for (const auto& field:s) if (field.first.rfind("Other",0)==0 ||
            field.first.rfind("Tunnel.",0)==0) return 0;
        for (auto key:{"Settings.Protocol","Settings.GameID","Settings.IsHost","Settings.Port"})
            if (s.count(key)) return 0;
        if (s.count("Settings.IsSinglePlayer") && s["Settings.IsSinglePlayer"]!="True" &&
            s["Settings.IsSinglePlayer"]!="1") return 0;
        return 1;
    }
    if (s["Settings.Protocol"]!="2" || s["Settings.GameID"].empty() ||
        s["Tunnel.Ip"].empty() || s["Tunnel.Port"].empty()) return 0;
    for (auto key:{"Settings.Private","Settings.PasswordProtected","Settings.IsPrivate"})
        if (s.count(key) && s[key]!="True" && s[key]!="1") return 0;
    if (s.count("Settings.IsSinglePlayer") && s["Settings.IsSinglePlayer"]!="False" &&
        s["Settings.IsSinglePlayer"]!="0") return 0;
    for (unsigned i=1;i<n;++i)
        if (s["Other"+std::to_string(i)+".IsSpectator"]!="False") return 0;
    return n;
}
inline unsigned select(const std::string& settings,const std::string& config,const std::string& keys) {
    duo::Fields s,a,k;
    unsigned others{};
    if (!duo::read(settings,s,&others) || !duo::read(config,a) || !duo::read(keys,k) || a.size()!=1)
        return 0;
    if (k["Hotkey.View2"]!="369" || k["Hotkey.HealthNav"]!="113" ||
        k["Hotkey.ToggleAlliance"]!="65") return 0;
    for (const auto& row:k) {
        if (row.first.compare(0,7,"Hotkey.")!=0) continue;
        const auto& v=row.second;
        if (v.empty() || (v.size()>1 && v.front()=='0') ||
            v.find_first_not_of("0123456789")!=v.npos ||
            (v=="113" && row.first!="Hotkey.HealthNav") ||
            (v=="65" && row.first!="Hotkey.ToggleAlliance") ||
            (v=="369" && row.first!="Hotkey.View2")) return 0;
    }
    const auto n=room(s,others);
    return (n==1 ? a["Beta.Mode"]=="SKIRMISH_010B3" :
        a["Beta.Mode"]=="PRIVATE_UNRANKED_SAME_BUILD_BETA010B3") ? n : 0;
}
constexpr bool active(unsigned expected,unsigned session,unsigned flags,unsigned players) {
    return !flags && players==expected && expected>=1 && expected<=seats &&
        session==(expected==1 ? 5u : 3u);
}
}
