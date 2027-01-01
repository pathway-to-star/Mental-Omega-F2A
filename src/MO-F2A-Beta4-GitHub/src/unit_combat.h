#pragma once

// Decisions use only the current simulation. Distances are in leptons.
namespace combat {
enum class Role : unsigned { Native, Bomber, Melee, Mobile };
struct Profile {
    bool naval, balloon, aircraft, close, opportunity, scanner;
    int ammo, primaryRange;
    bool cellRange;
};
constexpr Role classify(Profile p) {
    if (p.naval || p.balloon!=p.aircraft) return Role::Native;
    if (p.balloon)
        return p.ammo==5 && p.primaryRange==256 && p.cellRange
            ? Role::Bomber : Role::Native;
    if (p.close && p.scanner && p.ammo==1 && p.primaryRange==640)
        return Role::Melee;
    return p.opportunity ? Role::Mobile : Role::Native;
}
constexpr unsigned area(Role role,unsigned radius,bool reselect=false,unsigned auxiliary=0) {
    // Keep first contact at the original area range. After a lost lock,
    // don't immediately reacquire beyond the auxiliary weapon's hold range.
    if (role==Role::Melee && reselect && auxiliary && auxiliary<radius)
        return auxiliary;
    // Ground-candidate scoring includes altitude. A 900-high blimp with
    // a 256 weapon cannot see even the cell below it in a 512 sphere.
    return role==Role::Bomber && radius && radius<5*256 ? 5*256 : radius;
}
enum class Reach { Invalid, Approach, Ready };
constexpr Reach reach(bool usable, bool inRange) {
    return !usable ? Reach::Invalid : inRange ? Reach::Ready : Reach::Approach;
}
constexpr bool preferReach(Role role,Reach selected,Reach alternative,bool sameRisk) {
    return role==Role::Melee && sameRisk && selected==Reach::Approach &&
           alternative==Reach::Ready;
}
constexpr bool detach(Role role,Reach range,bool sameGoal,bool sameTarget,bool aloft) {
    // Leave the flight controller, target pursuit and any changed order alone.
    return (role==Role::Mobile || role==Role::Melee) && !aloft &&
           sameGoal && sameTarget && range==Reach::Ready;
}
constexpr bool yieldToAttack(Role role,Reach range,bool acquiring,bool canHold) {
    // Melee is not mobile fire. Free a conflicting MOVE once before native
    // Attack starts pursuit, never while it is already pursuing.
    return role==Role::Melee && acquiring && canHold && range==Reach::Approach;
}
}
