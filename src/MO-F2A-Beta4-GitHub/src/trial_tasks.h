#pragma once
#include <cstddef>
#include <cstdint>

namespace trial {
using Word = std::uint32_t;

// The weapon slot is chosen by the engine for this exact pair. Never infer
// eligibility from the unit name, or call the fire check for a missing gun.
enum class Risk : Word { Unknown, Other, Threat };
struct WeaponProfile {
    int damage;
    bool air, ground;
};
template<class ReadWeapon, class CheckFire>
Risk assessThreat(int slot, bool flying, ReadWeapon readWeapon, CheckFire checkFire) {
    if (slot<0 || slot>1) return Risk::Unknown;
    const auto weapon=readWeapon(slot);
    if (weapon.damage<=0 || !(flying ? weapon.air : weapon.ground)) return Risk::Other;
    // Same rejection as 6F7CEE. Range and reload alone do not disqualify.
    return checkFire(slot)==5 ? Risk::Other : Risk::Threat;
}
inline bool higherThreat(Risk current, Risk alternative) {
    return current==Risk::Other && alternative==Risk::Threat;
}

enum class KeyRoute { Native, Ignore, Move };
inline KeyRoute keyRoute(Word selected, Word supported, bool inPreview) {
    if (inPreview) return KeyRoute::Ignore;
    if (supported && supported<=selected) return KeyRoute::Move;
    return selected==1 ? KeyRoute::Native : KeyRoute::Ignore;
}

// The callback receives ESP after argument cleanup. The saved registers
// precede the 0x78 bytes of locals, see verify_trial.py and R27.
struct StopStack {
    Word index, actor;
    unsigned char locals[0x78];
    Word caller, command;
};
static_assert(offsetof(StopStack, index)==0 && offsetof(StopStack, actor)==4);
static_assert(offsetof(StopStack, caller)==0x80 && offsetof(StopStack, command)==0x84);

// The two selection loops use different index registers. Reject other
// origins, including the single-building unload path with the same event.
enum class Interrupt { None, Stop, Deploy };
inline Interrupt queuedAction(Word caller, Word command, bool cargo) {
    if (caller==0x730EF1 && command==6) return Interrupt::Stop;
    if (cargo && caller==0x730D1B && command==9) return Interrupt::Deploy;
    return Interrupt::None;
}
inline Word selectionIndex(Interrupt action, Word savedEdi, Word ebx, Word count) {
    const Word i=action==Interrupt::Deploy ? ebx : savedEdi;
    return action!=Interrupt::None && count<=4096 && i<count ? i : count;
}

// One reservation per actor, including an outstanding native order. Tokens
// and cells are opaque comparison keys. Never recover a pointer from them.
class Tasks {
public:
    static constexpr Word capacity=256;
    static constexpr Word maxDelay=30;
private:
    enum class Review { Waiting, Checked, Requested };
    struct Entry {
        Word token, id, cell, issued, next;
        bool armed, pending;
        Word ground, contactKey;
        bool resumed, land, airArrival, contacted;
        bool groupedAir, peerArrived, groupedLand;
        struct { Word x, y, first, last; bool set; } idle;
        bool buildingContact, retried;
        Word buildingId, reviewed;
        Review review;
        struct { Word id, x, y, last, samples; } obstruction;
    };
    Entry slots[capacity]{};
    Word heads[capacity]{};
    Word count{}, waiting{}, inFlight{}, player{}, frame{};
    // Latest isolated batch only. Unrelated small orders cannot change
    // its assigned cells. Never retain an object reference.
    Word cells[capacity]{};
    // Only standard near-goal completions can establish a hover arrival.
    // Keep the packed destination, not the object or its address.
    Word airArrivals[capacity]{}, airCount{};
    Word expected{}, received{}, batchFrame{}, distinct{};
    bool retainGroup{};
    void recordGoal(Word ground, bool land) {
        if (!expected) return;
        if (!received) {
            batchFrame=frame;
            // A new full formation starts replacing the land snapshot
            // only on acceptance, never on a preview that may be cancelled.
            if (distinct)
                for (auto& member:slots) member.groupedLand=false;
            distinct=0;
        }
        if (frame!=batchFrame || !ground || ground>=1000000 || received>=expected) {
            expected=0; return;
        }
        ++received;
        if (!land) return;
        for (Word i=0;i<distinct;++i) if (cells[i]==ground) return;
        cells[distinct++]=ground;
    }
    bool inFormation(Word x, Word y) const {
        bool assigned=false;
        Word nearby=0;
        for (Word i=0;i<distinct;++i) {
            if (cells[i]==(y/256)*1000+x/256) assigned=true;
            const int dx=int(x)-int(cells[i]%1000)*256-128;
            const int dy=int(y)-int(cells[i]/1000)*256-128;
            if (dx>=-512 && dx<=512 && dy>=-512 && dy<=512 && dx*dx+dy*dy<=512*512) ++nearby;
        }
        return assigned && nearby>=4;
    }

    // Bucket links are one-based. Lookup and destruction never allocate.
    Word& head(Word token) { return heads[(token*2654435761u)>>24]; }
    Entry* find(Word token) {
        for (Word i=head(token); i; i=slots[i-1].next)
            if (slots[i-1].token==token) return &slots[i-1];
        return nullptr;
    }
    void retire(Entry& e) {
        Word* link=&head(e.token);
        while (*link && &slots[*link-1]!=&e) link=&slots[*link-1].next;
        *link=e.next;
        waiting-=e.armed;
        inFlight-=e.pending;
        --count;
        e={};
    }
    void prune(Entry& e) {
        if (!e.cell && !e.armed && !e.pending) retire(e);
    }
    Entry* checked(Word token, Word id) {
        auto* e=find(token);
        if (e && e->id!=id) { retire(*e); return nullptr; }
        return e;
    }
public:
    Word size() const { return count; }
    bool reserved(Word token, Word id) {
        const auto* e=find(token);
        return e && e->id==id && e->armed;
    }
    bool armed() const { return waiting!=0; }
    void reset() {
        for (auto& e:slots) e={};
        for (auto& h:heads) h=0;
        count=waiting=inFlight=player=frame=0;
        expected=received=distinct=airCount=0;
    }
    // Driven by simulation frames, including an idle gap before the next key.
    Word advance(Word owner, Word now) {
        if (!owner || player!=owner || now<frame) {
            if (count) reset();
            player=owner;
        }
        Word expired=0;
        if (inFlight && now!=frame) {
            for (auto& e:slots) if (e.pending && now-e.issued>maxDelay) {
                e.pending=false;
                --inFlight;
                ++expired;
                prune(e);
            }
        }
        frame=now;
        return expired;
    }
    Word forget(Word token) {
        auto* e=find(token);
        if (!e) return 0;
        const Word id=e->id;
        retire(*e);
        return id;
    }
    void cancel() {
        if (!waiting) return;
        expected=0;
        for (auto& e:slots) if (e.armed) {
            e.armed=false;
            --waiting;
            prune(e);
        }
    }
    // One failed reservation rolls back the entire waiting selection.
    // Previous active routes remain in effect until native acceptance.
    bool arm(Word token, Word id) {
        expected=0;
        if (!player || !token || !id) { cancel(); return false; }
        auto* e=checked(token,id);
        if (!e && count<capacity) {
            for (Word i=0;i<capacity;++i) if (!slots[i].token) {
                e=&slots[i];
                e->token=token;
                e->id=id;
                e->next=head(token);
                head(token)=i+1;
                ++count;
                break;
            }
        }
        if (!e || e->pending || e->armed) { cancel(); return false; }
        e->obstruction={};
        e->armed=true;
        ++waiting;
        return true;
    }
    void beginFormation(bool retain=false) {
        expected=(waiting>=32 && count==waiting && !inFlight) ? waiting : 0;
        retainGroup=retain && expected;
        received=airCount=0;
    }
    bool issue(Word token, Word id, bool ground) {
        auto* e=checked(token,id);
        if (!e || !e->armed) return false;
        e->armed=false;
        --waiting;
        if (!ground) { prune(*e); return false; }
        e->pending=true;
        ++inFlight;
        e->issued=frame;
        return true;
    }
    bool accept(Word token, Word id, Word cell, Word& delay, Word ground=0, bool land=false) {
        auto* e=checked(token,id);
        if (!e) return false;
        delay=frame-e->issued;
        const bool ok=e->pending && delay<=maxDelay && cell;
        inFlight-=e->pending;
        e->pending=false;
        e->cell=ok ? cell : 0;
        e->ground=ok ? ground : 0;
        e->contactKey=0;
        e->buildingContact=e->retried=false;
        e->buildingId=e->reviewed=0;
        e->review=Review::Waiting;
        e->obstruction={};
        e->land=ok && land;
        e->airArrival=false;
        e->groupedAir=e->peerArrived=e->groupedLand=false;
        if (ok) recordGoal(ground,land);
        // R63: mark only a complete, isolated, same-frame batch. All live
        // routes belonged to this selection, so no group ID or pointer to
        // another unit is needed. A later acceptance clears its own flags.
        if (ok && retainGroup && expected && received==expected) {
            for (auto& member:slots) if (member.cell) {
                member.groupedAir=!member.land;
                member.groupedLand=member.land;
            }
        }
        e->resumed=e->contacted=false;
        e->idle={};
        prune(*e);
        return ok;
    }
    void contact(Word token, bool resumed, Word key=0, bool enemyBuilding=false, Word id=0) {
        if (auto* e=find(token)) {
            const bool same=id && id==e->buildingId && key==e->contactKey;
            e->buildingContact=!resumed && key && enemyBuilding;
            e->buildingId=e->buildingContact ? id : 0;
            if (!same) {
                e->reviewed=frame;
                e->review=Review::Waiting;
            }
            e->obstruction={};
            e->idle={};
            e->resumed=resumed;
            e->contacted=true;
            e->airArrival=false;
            e->contactKey=resumed ? 0 : key;
        }
    }
    // Only a diagnostic. An equal key is not proof of continued object life.
    Word holdState(Word token, Word current) {
        auto* e=find(token);
        if (!e || !current) return 0;
        return e->contactKey==current ? 1u : 2u;
    }
    // A review is tied to the accepted order AND its original enemy building.
    // Use elapsed time: native updates need not visit every simulation frame.
    bool sameBuilding(Word token, Word key, Word id) {
        const auto* e=find(token);
        return e && e->cell && !e->armed && !e->pending && e->buildingContact &&
               e->contactKey==key && id && e->buildingId==id;
    }
    bool reviewDue(Word token, Word now) {
        const auto* e=find(token);
        if (!e || !e->buildingId || !e->cell || e->armed || e->pending || now<e->reviewed)
            return false;
        const Word interval=e->review==Review::Waiting ? 30+e->id%30 :
                            e->review==Review::Requested ? 120 : 45;
        return now-e->reviewed>=interval;
    }
    bool beginReview(Word token, Word key, Word id) {
        if (!reviewDue(token,frame) || !sameBuilding(token,key,id)) return false;
        auto* e=find(token);
        e->reviewed=frame;
        e->review=Review::Checked;
        return true;
    }
    // Back off if the engine immediately selects the old building again.
    // A different contact or a new accepted route has its own timer.
    bool requestSwitch(Word token, Word key, Word id) {
        if (!sameBuilding(token,key,id)) return false;
        auto* e=find(token);
        if (e->reviewed!=frame || e->review!=Review::Checked) return false;
        e->review=Review::Requested;
        return true;
    }
    // A single native rescan per accepted route, after three consecutive
    // stationary samples. Only compare IDs. Never resolve a saved object.
    bool blocked(Word token, Word id, Word obstacleId, Word x, Word y) {
        auto* e=checked(token,id);
        if (!e || e->retried) return false;
        auto& s=e->obstruction;
        if (!e->cell || !e->ground || !e->buildingContact || e->armed || e->pending ||
            !obstacleId || x>=256000 || y>=256000) {
            s={}; return false;
        }
        if (s.id!=obstacleId || s.x!=x || s.y!=y || frame-s.last!=90) {
            s={obstacleId,x,y,frame,1}; return false;
        }
        s.last=frame;
        if (++s.samples<3) return false;
        e->retried=true;
        return true;
    }
    // Only sample empty searches following combat. A gap, new destination or
    // any observed displacement restarts the interval. Distances in leptons.
    // Zero while active, otherwise report the measured interval for replay.
    Word settled(Word token, Word id, Word x, Word y, bool* formation=nullptr, bool flying=false,
                 bool allowDirectFlight=false) {
        if (formation) *formation=false;
        auto* e=checked(token,id);
        if (!e || !e->cell || !e->ground) return 0;
        auto& s=e->idle;
        if (e->pending || e->armed || e->ground>=1000000 || x>=256000 || y>=256000) {
            s={}; return 0;
        }
        // R61: a flight without any contact never emits resume. Only an
        // exact-cell arrival can start the stationary interval in this case.
        if (!e->resumed && (!allowDirectFlight || e->contacted || !flying || e->land ||
                            x/256!=e->ground%1000 || y/256!=e->ground/1000)) {
            s={}; return 0;
        }
        const int dx=int(x)-int(e->ground%1000)*256-128;
        const int dy=int(y)-int(e->ground/1000)*256-128;
        constexpr int radius=2*256, outer=6*256;
        if (dx < -outer || dx > outer || dy < -outer || dy > outer ||
            dx*dx+dy*dy>outer*outer) {
            s={}; return 0;
        }
        const bool shared=dx*dx+dy*dy>radius*radius;
        const bool air=flying && !e->land;
        const bool batch=(expected && received==expected) || (air && e->groupedAir) ||
                         (e->land && e->groupedLand);
        const int distance=dx*dx+dy*dy;
        if (shared && (!formation || !batch || (!e->land && (!air || distance>1024*1024)))) {
            s={}; return 0;
        }
        if (!s.set || s.x!=x || s.y!=y || frame-s.last>60)
            s={x,y,frame,frame,true};
        s.last=frame;
        const auto duration=frame-s.first;
        if (!shared) {
            if (duration<180) return 0;
            e->airArrival=e->resumed && batch && air && distance<=256*256;
            return duration;
        }
        if (duration<360) return 0;
        if (air && e->groupedAir) {
            if (!e->peerArrived) return 0;
        } else if (air) {
            Word i=0;
            while (i<airCount && airArrivals[i]!=e->ground) ++i;
            if (i==airCount) return 0;
        } else if (!inFormation(x,y)) return 0;
        *formation=true;
        return duration;
    }
    bool clear(Word token, Word id) {
        auto* e=checked(token,id);
        if (!e || !e->cell) return false;
        if (e->airArrival && e->idle.last==frame) {
            if (e->groupedAir) {
                for (auto& member:slots)
                    if (member.cell && member.groupedAir && member.ground==e->ground && &member!=e)
                        member.peerArrived=true;
            } else if (expected && received==expected && airCount<capacity) {
                airArrivals[airCount++]=e->ground;
            }
        }
        e->groupedAir=e->peerArrived=e->groupedLand=false;
        e->cell=0;
        prune(*e);
        return true;
    }
    bool matches(Word token, Word id, Word currentCell) {
        auto* e=checked(token,id);
        if (!e || !e->cell) return false;
        if (e->cell==currentCell) return true;
        e->cell=0;
        prune(*e);
        return false;
    }
};
}
