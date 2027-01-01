#pragma once
#include "unit_combat.h"
#include "trial_tasks.h"
#include <string_view>

namespace engagement {
using combat::Reach;
using trial::Risk;
enum class Group { Original, Armor, Hover };
constexpr bool extraHoverSlot(std::string_view type,int selected) {
    const int count=type=="SALA" ? 4 :
        type=="GOTTER" || type=="CRYO" || type=="CRYOAI" ? 12 : 0;
    return selected>=2 && selected<count;
}
constexpr Group group(bool vehicle,bool selectable,bool naval,bool deployedType,
                      bool balloon,bool aircraft,bool aloft) {
    if (!selectable || naval || deployedType || balloon!=aircraft) return Group::Original;
    if (balloon) return Group::Hover;
    return vehicle && !aloft ? Group::Armor : Group::Original;
}
constexpr unsigned radius(Group g,unsigned native) {
    // Candidate search includes altitude. Actual range still uses +3A8.
    return g==Group::Hover && native && native<1280 ? 1280 : native;
}
constexpr bool stopHover(Group g,bool aloft,Reach reach,bool originalMove,bool originalLock) {
    return g==Group::Hover && aloft && reach==Reach::Ready && originalMove && originalLock;
}
constexpr bool canPreempt(Group g,Risk threat,Reach reach) {
    return threat==Risk::Threat && (g==Group::Original || reach==Reach::Ready);
}
// Fresh native scan only. Neither pass can interrupt a current unit lock.
// Keep an in-range threat. If none is available, keep an in-range fallback
// over a distant threat. Preserve the original if no alternative can fire.
template<class Scan>
unsigned choose(unsigned original,Risk risk,Reach range,Scan scan) {
    if (!original || risk==Risk::Unknown || (range==Reach::Ready && risk==Risk::Threat))
        return original;
    if (const unsigned ready=scan(Risk::Threat)) return ready;
    if (range!=Reach::Ready) {
        if (const unsigned ready=scan(Risk::Other)) return ready;
    }
    return original;
}
}
