#pragma once
#include "duo_room.h"

namespace c3 {
enum class Status { Waiting, Loaded, Denied, Ended, Mismatch };

// Parse only the last loader session. Never treat a bare Answers line or an
// answer to another module as evidence that the current C3 was accepted.
inline Status parse(const std::string& text) {
    Status result=Status::Waiting;
    bool pending=false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in,line)) {
        if (line.size()<12 || line[0]!='[' || line[9]!=']' || line[10]!=' ') continue;
        const auto body=duo::clean(line.substr(11));
        if (body.rfind("Syringe ",0)==0) { result=Status::Waiting; pending=false; continue; }
        if (body.rfind("SyringeDebugger::",0)!=0) continue;
        const auto msg=body.substr(17);
        if (msg.rfind("Run: Done",0)==0) { result=Status::Ended; pending=false; }
        if (result==Status::Ended || result==Status::Mismatch || result==Status::Denied) continue;
        if (msg.rfind("Handshake: Calling ",0)==0) {
            pending=msg.rfind("Handshake: Calling \"MOF2ADuoC3.dll\"",0)==0;
            if ((pending && result==Status::Loaded) ||
                (!pending && msg.rfind("Handshake: Calling \"MOF2A",0)==0))
                result=Status::Mismatch;
        } else if (pending && msg.rfind("Handshake: Failed",0)==0) {
            result=Status::Denied;
            pending=false;
        } else if (pending && msg.rfind("Handshake: Answers ",0)==0) {
            result=msg=="Handshake: Answers \"MO-F2A C3 private duo\" (0)" ?
                   Status::Loaded : Status::Mismatch;
            pending=false;
        }
    }
    return result;
}
inline bool fresh(unsigned long long before,unsigned long long spawn,unsigned long long log) {
    return before && spawn>before && log>=spawn;
}
inline std::string pairKey(const std::string& me,const std::string& peer) {
    // Same value on both sides, preserving case. No names in output.
    return me<peer ? me+"\n"+peer : peer+"\n"+me;
}
inline std::string fixture(const std::string& me,const std::string& peer) {
    return "[Settings]\nName="+me+"\nPlayerCount=2\nAIPlayers=0\nProtocol=2\n"
        "Scenario=spawnmap.ini\nUIGameMode=Standard\nIsSpectator=False\nGameID=1\n"
        "[Tunnel]\nIp=example.invalid\nPort=1\n[Other1]\nName="+peer+"\nIsSpectator=False\n";
}
}
