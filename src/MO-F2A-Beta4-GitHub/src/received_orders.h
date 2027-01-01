#pragma once
#include "trial_tasks.h"

// Simulation-side state. The only entry that creates a route is receipt of
// an accepted native ground attack-move. Never store the local selection.
namespace received {
using trial::Word;
struct Actor { Word owner, token, id; };
struct Destination { Word cell, packed; bool land; };
enum class Result { Accepted, Invalid, Full };

template<Word Seats> class RouteStore {
    struct Side { Word owner{}; trial::Tasks tasks{}; };
    Side sides[Seats]{};
    Word frame{};
    Side* lookup(Word owner) {
        for (auto& side:sides) if (side.owner==owner && owner) return &side;
        return nullptr;
    }
public:
    void reset() {
        for (auto& side:sides) { side.owner=0; side.tasks.reset(); }
        frame=0;
    }
    void advance(Word now) {
        if (now<frame) reset();
        if (frame==now) return;
        frame=now;
        for (auto& side:sides) if (side.owner) side.tasks.advance(side.owner,now);
    }
    Word size() const { Word n=0; for (const auto& s:sides) n+=s.tasks.size(); return n; }
    Word forget(Word token) {
        if (!token) return 0;
        for (auto& side:sides) if (auto id=side.tasks.forget(token)) return id;
        return 0;
    }
    // The adapter checks participant and unit eligibility before dispatch.
    // The identity of a side is an opaque local key, never a player viewpoint.
    Result accept(Actor a, Destination dest) {
        if (!a.token) return Result::Invalid;
        forget(a.token);
        if (!a.owner || !a.id || !dest.cell || !dest.packed || dest.packed>=1000000)
            return Result::Invalid;
        auto* side=lookup(a.owner);
        if (!side) for (auto& candidate:sides) if (!candidate.owner) {
            side=&candidate;
            side->owner=a.owner;
            side->tasks.advance(a.owner,frame);
            break;
        }
        if (!side) return Result::Invalid;
        auto& t=side->tasks;
        if (t.size()>=t.capacity) return Result::Full;
        // The R82 lifecycle is committed atomically on this simulation frame.
        // The 30-frame local reservation timeout never measures network delay.
        Word delay{};
        if (!t.arm(a.token,a.id) || !t.issue(a.token,a.id,true) ||
            !t.accept(a.token,a.id,dest.cell,delay,dest.packed,dest.land)) {
            t.forget(a.token);
            return Result::Invalid;
        }
        return Result::Accepted;
    }
    trial::Tasks* active(Actor a, Word currentCell) {
        if (!a.token) return nullptr;
        auto* side=lookup(a.owner);
        if (!side || !a.id || !currentCell) { forget(a.token); return nullptr; }
        for (auto& other:sides) if (&other!=side) other.tasks.forget(a.token);
        return side->tasks.matches(a.token,a.id,currentCell) ? &side->tasks : nullptr;
    }
};
using Routes=RouteStore<2>;
}
