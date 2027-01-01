#pragma once
#include "trial_tasks.h"

namespace f2 {
using trial::Word;
constexpr Word limit = trial::Tasks::capacity;
constexpr Word maxObjects = 65536;

// Facts from the current match only. A passenger seat in a combat vehicle
// is not the same as an embarked unit or a dedicated transport.
enum class Kind { Other, Infantry, Vehicle };
struct Facts {
    Kind kind{};
    Word owner{}, id{};
    bool alive{}, present{}, controllable{}, combatant{}, selectable{}, mobile{};
    bool engineer{}, harvester{}, convertsToBuilding{}, deployed{}, naval{};
    bool consideredAircraft{}, balloonHover{};
};

constexpr bool candidate(Word player, const Facts& u) {
    return player && player==u.owner && u.id &&
        (u.kind==Kind::Infantry || u.kind==Kind::Vehicle) &&
        u.alive && u.present && u.controllable && u.combatant && u.selectable && u.mobile &&
        !u.engineer && !u.harvester && !u.convertsToBuilding && !u.deployed && !u.naval &&
        // Airport planes are outside both supported classes. Keep the same
        // paired hover flags as A for flying infantry and combat vehicles.
        (u.consideredAircraft==u.balloonHover);
}

// This binding is present only in the explicitly staged keyboard profile.
constexpr bool command(Word key, bool profile, bool standard) {
    return key==113 && profile && standard;
}
constexpr bool useExplicitBinding(Word key, bool profile) {
    // HealthNav would otherwise accept Shift on its base binding before
    // the game looks up the exact key (including Shift+F2 = View2).
    return profile && (key & 0xFFu)==113 && (key & 0x100u)!=0;
}

enum class Status { Complete, Invalid, Capacity, Changed, Rejected };
struct Result { Status status; Word expected, selected; };

// Both the game adapter and the synthetic x86 tests use this exact loop.
// Store list indices and IDs only for the duration of this command. Re-fetch
// each entry after clearing selection, since native calls can change objects.
template<class World>
Result replace(World& world) {
    struct Entry { Word index, id; };
    Entry plan[limit];
    const Word player=world.player(), n=world.count();
    if (!player || n>maxObjects) return {Status::Invalid,0,0};
    Word size=0;
    for (Word i=0;i<n;++i) {
        const auto unit=world.read(i);
        if (!candidate(player,unit)) continue;
        Word j=0;
        while (j<size && plan[j].id!=unit.id) ++j;
        if (j<size) continue;
        if (size==limit) return {Status::Capacity,size+1,0};
        plan[size++]={i,unit.id};
    }
    if (world.player()!=player || world.count()!=n) return {Status::Changed,size,0};
    world.clear();
    Word selected=0;
    for (Word i=0;i<size;++i) {
        if (world.player()!=player || world.count()!=n) return {Status::Changed,size,selected};
        const auto& entry=plan[i];
        const auto current=world.read(entry.index);
        if (current.id!=entry.id || !candidate(player,current)) continue;
        if (world.select(entry.index,entry.id)) ++selected;
    }
    return {selected==size ? Status::Complete : Status::Rejected,size,selected};
}
} // namespace f2
