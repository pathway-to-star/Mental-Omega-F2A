#pragma once
#include "trial_tasks.h"
#include <string_view>

namespace special {
using trial::Word;
enum class Kind : Word {
    Native, Charge, Launcher, Burst, Seal, Tanya, Control, Emp, Carrier, Destroyer,
    Submarine, Deploy, Seeker, Hornet, Asw
};
constexpr Kind identify(std::string_view id) {
    using K=Kind;
    return id=="PROME" ? K::Charge : id=="QUETZ" ? K::Launcher :
           id=="VIPER" ? K::Burst : id=="GHOST" ? K::Seal : id=="TANY" ? K::Tanya :
           id=="MIND" ? K::Control : id=="RACC" ? K::Emp : id=="CARRIER" ? K::Carrier :
           id=="DEST" ? K::Destroyer : id=="SUB" ? K::Submarine :
           id=="SEEKERD" ? K::Seeker : id=="HORNET" ? K::Hornet : id=="ASW" ? K::Asw :
           id=="MSA" || id=="MSAW" || id=="ORCIN" || id=="SWPR" ? K::Deploy : K::Native;
}
constexpr bool child(Kind k) {
    return k==Kind::Seeker || k==Kind::Hornet || k==Kind::Asw;
}
constexpr bool demolition(Kind k) { return k==Kind::Seal || k==Kind::Tanya; }
constexpr bool effect(Kind k) { return k==Kind::Control || k==Kind::Emp; }
constexpr bool nativeMovement(Kind k) {
    return k==Kind::Deploy || k==Kind::Burst || k==Kind::Launcher ||
           k==Kind::Carrier || k==Kind::Destroyer || k==Kind::Submarine || child(k);
}
constexpr bool skipBomb(Kind k,bool attached,bool building,bool vehicle,int selected) {
    // Both primaries exclude buildings. Only the SEAL has a vehicle C4 role.
    return attached && ((building && demolition(k)) ||
                        (vehicle && k==Kind::Seal && selected==1));
}
constexpr bool validSlot(Kind k,int slot) {
    return slot>=0 && slot<(k==Kind::Charge ? 6 : 2);
}
template<class ReadWeapon,class CheckFire>
trial::Risk incoming(Kind k,int slot,bool air,ReadWeapon read,CheckFire check) {
    if (k!=Kind::Charge) return trial::assessThreat(slot,air,read,check);
    if (!validSlot(k,slot)) return trial::Risk::Unknown;
    // All three pairs use the same projectile and ranges. Only 2/3 deal damage.
    const auto w=read(slot);
    if (!(air?w.air:w.ground) || (slot/2==1 ? w.damage<=0 : w.damage!=0))
        return trial::Risk::Other;
    return check(slot)==5 ? trial::Risk::Other : trial::Risk::Threat;
}
constexpr const char* event(Kind k,int slot) {
    if (!validSlot(k,slot)) return nullptr;
    switch (k) {
    case Kind::Charge: return slot<2 ? "chargeFire" : slot<4 ? "blastFire" : "windDownFire";
    case Kind::Launcher: return !slot ? "seekerLauncher" : nullptr;
    case Kind::Carrier: return !slot ? "hornetLauncher" : nullptr;
    case Kind::Destroyer: return slot ? "aswLauncher" : "deckGunFire";
    case Kind::Seeker: return "seekerFire";
    case Kind::Hornet: return "hornetFire";
    case Kind::Asw: return "aswFire";
    case Kind::Submarine: return "torpedoFire";
    case Kind::Burst: return "burstFire";
    case Kind::Seal: return slot ? "sealC4Fire" : "mp5Fire";
    case Kind::Tanya: return slot ? "tanyaC4Fire" : "laserFire";
    case Kind::Control: return "controlFire";
    case Kind::Emp: return slot ? "beamFire" : "empFire";
    default: return nullptr;
    }
}

// Suppress only our optional building review. Engine validation, an invalid
// target, release, S/D and superseding orders always take precedence.
struct Contact {
    Word token{}, actor{}, target{}, id{};
    Kind kind{};
    Word start{}, duration{};
    bool fired{};
    bool matches(Word unitId,Word key,Word targetId) const {
        return actor==unitId && key && target==key && id && id==targetId;
    }
    bool guarded(Word now) const {
        return duration && now>=start && now-start<duration;
    }
    void fire(int slot,Word now) {
        if (!validSlot(kind,slot) || now<start) return;
        if (kind==Kind::Native) {
            duration=0;
            fired=true;
        } else if (kind==Kind::Charge) {
            if (slot>=2) { duration=0; fired=true; }
            else if (!fired) { start=now; duration=120; fired=true; }
        } else if (kind==Kind::Burst && slot==0) {
            if (guarded(now)) duration=0;
            else { start=now; duration=30; }
        } else if (!fired && ((slot==0 && (kind==Kind::Launcher || kind==Kind::Carrier)) ||
                              (slot==1 && kind==Kind::Destroyer))) {
            start=now; duration=150; fired=true;
        }
    }
};
template<Word Seats> class ContactStore {
    static constexpr Word capacity=Seats*trial::Tasks::capacity;
    Contact entries[capacity]{};
    // One-based chains make frequent fire/clear lookups independent of room size.
    Word heads[1024]{}, next[capacity]{}, cursor{};
    Word& head(Word token) { return heads[(token*2654435761u)>>22]; }
public:
    Contact* find(Word token) {
        if (token) for (Word i=head(token);i;i=next[i-1])
            if (entries[i-1].token==token) return &entries[i-1];
        return nullptr;
    }
    void clear(Word token) {
        if (!token) return;
        for (Word* link=&head(token);*link;link=&next[*link-1]) {
            const Word i=*link-1;
            if (entries[i].token==token) {
                *link=next[i]; entries[i]={}; cursor=i;
                return;
            }
        }
    }
    // All peers receive native fire callbacks for all human sides.
    // Only compare opaque keys, never resolve the target after the shot.
    Word observe(Word token,Word actor,Kind kind,Word shot,Word current,int slot,Word now,
                 bool extraHover=false) {
        auto* e=find(token);
        if (!e || e->actor!=actor || e->kind!=kind ||
            !shot || e->target!=shot || shot!=current || now<e->start) return 0;
        if (validSlot(kind,slot)) e->fire(slot,now);
        else if (kind==Kind::Native && extraHover && slot>=2 && slot<12) {
            e->duration=0;
            e->fired=true;
        } else return 0;
        return e->id;
    }
    void acquire(Word token,Word actor,Word target,Word id,Kind kind,Word now,bool protectFirst=false) {
        auto* e=find(token);
        if (e && e->matches(actor,target,id) && e->kind==kind && now>=e->start) return;
        if (e) clear(token);
        if (!token || !actor || !target || !id || (kind==Kind::Native && !protectFirst) ||
            kind==Kind::Deploy || child(kind)) return;
        for (Word n=0;n<capacity;++n) {
            const Word i=cursor;
            cursor=(cursor+1)%capacity;
            if (entries[i].token) continue;
            next[i]=head(token);
            head(token)=i+1;
            entries[i]={token,actor,target,id,kind,now,
                   kind==Kind::Native ? 90u : kind==Kind::Charge ? 120u :
                   kind==Kind::Launcher || kind==Kind::Carrier ? 150u : 0u,false};
            return;
        }
    }
};
using Contacts=ContactStore<2>;
}
