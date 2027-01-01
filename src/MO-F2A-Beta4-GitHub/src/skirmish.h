#pragma once
#include <string>

namespace skirmish {
// Parse only canonical decimal fields. All other bytes must match a
// reconstruction from the pinned offline R1 template and the selected map.
inline int number(const std::string& text, const std::string& label, size_t start=0) {
    auto at=text.find(label,start);
    if (at==std::string::npos) return -1;
    at+=label.size();
    const auto end=text.find("\r\n",at);
    if (end==std::string::npos || end==at || end-at>2) return -1;
    int n=0;
    while (at<end) {
        const char c=text[at++];
        if (c<'0' || c>'9') return -1;
        n=n*10+(c-'0');
    }
    return n;
}

inline bool valid(const std::string& input, const std::string& original,
                  const std::string& id, int maxAI, bool naval) {
    const int side=number(input,"\r\nSide=");
    const int count=number(input,"\r\nAIPlayers=");
    const auto countries=input.find("\r\n[HouseCountries]\r\n");
    if (side<0 || side>=12 || count<1 || count>maxAI || maxAI>7 ||
        countries==std::string::npos || id.empty()) return false;
    auto expected=original.substr(0,original.find("[HouseHandicaps]"));
    auto set=[&](const std::string& name,const std::string& val) {
        auto pos=expected.find("\r\n"+name+"=");
        if (pos==std::string::npos) return false;
        pos+=name.size()+3;
        expected.replace(pos,expected.find("\r\n",pos)-pos,val);
        return true;
    };
    // The launcher writes index 2 for the menu's "4 Fast". The pinned
    // original (index 4) remains valid for replay and fixed fixtures.
    if (number(input,"\r\nGameSpeed=")==2 && !set("GameSpeed","2")) return false;
    if (naval && !set("NavalCombat","False")) return false;
    if (!set("UIMapName",id=="dunepatrol" ? "Dune Patrol" : id) ||
        !set("Side",std::to_string(side)) || !set("AIPlayers",std::to_string(count))) return false;
    std::string levels="[HouseHandicaps]\r\n", sides="\r\n[HouseCountries]\r\n";
    std::string colors="\r\n[HouseColors]\r\n", starts="\r\n[SpawnLocations]\r\nMulti1=0\r\n";
    constexpr int palette[]={1,2,3,4,5,7,8};
    for (int i=0;i<count;++i) {
        const auto key="Multi"+std::to_string(i+2)+"=";
        const int ai=number(input,"\r\n"+key,countries);
        if (ai<0 || ai>=12) return false;
        levels+=key+"2\r\n";
        sides+=key+std::to_string(ai)+"\r\n";
        colors+=key+std::to_string(palette[i])+"\r\n";
        starts+=key+std::to_string(i+1)+"\r\n";
    }
    return input==expected+levels+sides+colors+starts;
}

inline bool allowed(const std::string& settings, const std::string& original,
                    const std::string& legacyPairs, const std::string& navalPairs,
                    const std::string& slots, const std::string& map) {
    if (map.size()!=64) return false;
    const bool naval=settings.find("\r\nNavalCombat=False\r\n")!=std::string::npos;
    const auto& pairs=naval ? navalPairs : legacyPairs;
    const auto pos=pairs.find(map+" ");
    if (pos==std::string::npos || pos<64 || (pos>64 && pairs[pos-65]!='\n')) return false;
    const auto id=pairs.substr(pos+65,pairs.find('\n',pos)-(pos+65));
    const auto entry=("\n"+slots).find("\n"+id+" ");
    if (entry==std::string::npos || entry+id.size()+1>=slots.size()) return false;
    return valid(settings,original,id,slots[entry+id.size()+1]-'0',naval);
}
}
