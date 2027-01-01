#pragma once
#include "duo_room.h"
namespace beta {
enum class Mode { Disabled, Solo, Duo };
inline Mode select(const std::string& settings,const std::string& config,const std::string& keys) {
    duo::Fields s,a,k;
    if (!duo::read(settings,s) || !duo::read(config,a) || !duo::read(keys,k))
        return Mode::Disabled;
    if (k["Hotkey.View2"]!="369" || k["Hotkey.HealthNav"]!="113" ||
        k["Hotkey.ToggleAlliance"]!="65") return Mode::Disabled;
    for (const auto& row:k) {
        if (row.first.compare(0,7,"Hotkey.")!=0) continue;
        const auto& v=row.second;
        if (v.empty() || (v.size()>1 && v.front()=='0') ||
            v.find_first_not_of("0123456789")!=v.npos ||
            (v=="113" && row.first!="Hotkey.HealthNav") ||
            (v=="65" && row.first!="Hotkey.ToggleAlliance") ||
            (v=="369" && row.first!="Hotkey.View2")) return Mode::Disabled;
    }
    if (a.count("Duo.Consent"))
        return duo::roomFor(settings,config,keys,duo::Build::Beta) ? Mode::Duo : Mode::Disabled;
    if (a.size()!=1 || a["Beta.Mode"]!="SKIRMISH_010B2" ||
        s["Settings.PlayerCount"]!="1" || s["Settings.Scenario"]!="spawnmap.ini" ||
        s["Settings.IsSpectator"]!="False" ||
        (s["Settings.UIGameMode"]!="Standard" && s["Settings.UIGameMode"]!="常规作战"))
        return Mode::Disabled;
    for (const auto& field:s) if (field.first.rfind("Other",0)==0 ||
        field.first.rfind("Tunnel.",0)==0) return Mode::Disabled;
    for (auto key:{"Settings.Protocol","Settings.GameID","Settings.IsHost","Settings.Port"})
        if (s.count(key)) return Mode::Disabled;
    for (auto key:{"Settings.Ranked","Settings.IsRanked","Settings.Ladder","Settings.QuickMatch",
                   "Settings.IsCoop","Settings.LoadSaveGame","Settings.IsCampaign"})
        if (s.count(key) && s[key]!="False" && s[key]!="0") return Mode::Disabled;
    if (s.count("Settings.IsSinglePlayer") && s["Settings.IsSinglePlayer"]!="True" &&
        s["Settings.IsSinglePlayer"]!="1") return Mode::Disabled;
    const auto count=s["Settings.AIPlayers"];
    return count.size()==1 && count[0]>='1' && count[0]<='7' ? Mode::Solo : Mode::Disabled;
}
constexpr bool active(Mode mode,unsigned session,unsigned flags,unsigned players) {
    return !flags && ((mode==Mode::Solo && session==5 && players==1) ||
                      (mode==Mode::Duo && session==3 && players==2));
}
}
