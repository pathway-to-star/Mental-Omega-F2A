// Shared special-unit simulation. C3 has no offline logger or child telemetry.
#if defined(MO_DUO_C1) || defined(MO_DUO_C2)
#error Use the frozen private build
#endif
#include "special_combat.h"
#include "engagement.h"
#ifdef MO_BETA
#include "direct_mode.h"
#ifndef MO_DUO_C3
#error Beta requires the shared non-diagnostic build
#endif
#endif
#include "unit_combat.h"
// TrialFilter may take the native zero-score rejection path during a rescan.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include "received_orders.h"
#ifdef MO_DUO_C3
#include "duo_room.h"
#endif
#include "skirmish.h"
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "user32.lib")

namespace fs = std::filesystem;
namespace {
struct Handshake {
    int size, count;
    DWORD checksum, length, timestamp, crc;
    int capacity;
    char* message;
};
struct Frame { DWORD origin, flags, edi, esi, ebp, esp, ebx, edx, ecx, eax; };
struct Record { DWORD origin, size; const char* name; DWORD reserved; };
static_assert(sizeof(Handshake)==32 && sizeof(Frame)==40 && sizeof(Record)==16);
#pragma section(".syhks00",read,write)
__declspec(allocate(".syhks00")) __declspec(align(16)) Record hooks[] = {
    {0x7318F0,5,"TrialKey",0}, {0x731CF0,7,"TrialCancel",0},
    {0x731D06,7,"TrialCancel",0}, {0x6FFC1E,5,"TrialIssue",0},
    {0x4DF146,6,"TrialAccept",0}, {0x4DF1A2,10,"TrialClear",0},
    {0x7098B3,6,"TrialSearch",0}, {0x4DF410,6,"TrialFound",0},
    {0x4DF326,6,"TrialResume",0}, {0x4DF3D3,10,"TrialLost",0},
    {0x4DF3B0,6,"TrialPosition",0},
    {0x709938,6,"TrialPriority",0}, {0x6F8928,5,"TrialFilter",0},
    {0x6FFEA8,5,"TrialStop",0}, {0x517D9D,6,"TrialDestroy",0},
    {0x735794,6,"TrialDestroy",0}, {0x6F85F0,6,"TrialBuilding",0},
    {0x4D7DA9,8,"TrialGroundAction",0}, {0x647040,5,"TrialOptions",0},
    {0x6F901E,6,"TrialRadius",0},
    {0x6FF660,6,"TrialFire",0}
};

bool matches(const fs::path& path, const char* digest, std::string* content=nullptr,
             std::string* outputHash=nullptr, size_t limit=5000000) {
    if (fs::canonical(path) != path || fs::file_size(path) > limit) return false;
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::string bytes(static_cast<size_t>(fs::file_size(path)), '\0');
    if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return false;
    UCHAR hash[32]{};
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return false;
    const auto status = BCryptHash(algorithm, nullptr, 0,
        reinterpret_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), hash, sizeof(hash));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status != 0) return false;
    const char* hex = "0123456789abcdef";
    std::string actual;
    for (const auto value : hash) {
        actual.push_back(hex[value >> 4]);
        actual.push_back(hex[value & 15]);
    }
    if (digest && actual!=digest) return false;
    if (content) content->swap(bytes);
    if (outputHash) outputHash->swap(actual);
    return true;
}

#ifndef MO_DUO_C3
bool standardPair(const fs::path& project, const fs::path& copy) {
    std::string pairs, navalPairs, settings, map, original, slots;
    if (!matches(project/L"reports"/L"standard-pairs.txt",
                 "95798df1625d6b150358aa46d4460a5f9c77a63a5fbb1645b95130fa2027a7f1", &pairs)
        || !matches(project/L"reports"/L"standard-naval-pairs.txt",
                 "874d8d3521616fc563e6ee6e92b6c374d94bb3b495fd169e4be783918b3f102d", &navalPairs)
        || !matches(project/L"reports"/L"standard-slots.txt",
                 "76555ad5fd4a02a6fc9b374498b40134e17b13cd8f60d87562d8bb1a01a8b46a", &slots)
        || !matches(copy/L"F2A-Baseline"/L"R1"/L"spawn.ini",
                 "ca7d00db1d6c348ac65e82e56723bebba69ef836e366dc3a45d038fd0264f095", &original)
        || !matches(copy/L"spawn.ini",nullptr,&settings)
        || !matches(copy/L"spawnmap.ini",nullptr,nullptr,&map)) return false;
    return skirmish::allowed(settings,original,pairs,navalPairs,slots,map);
}

wchar_t traceFile[MAX_PATH]{};
#endif
bool armorFixture{};
bool hoverFixture{};
bool formationFixture{};
bool ringFixture{};
bool splitFixture{};
bool cargoFixture{};
bool retainFormation{};
bool buildingFixture{};
bool standardMatch{};
#ifdef MO_BETA
unsigned expectedPlayers{};
direct::Keys localKeys{};
#endif
constexpr DWORD infantryTable=0x7EB058, vehicleTable=0x7F5C70, buildingTable=0x7E3EBC;
bool approved(bool loading) noexcept try {
    wchar_t path[MAX_PATH]{};
    const auto count = GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!count || count >= MAX_PATH) return false;
#ifdef MO_DUO_C3
    const auto copy=fs::path(path).parent_path();
#ifdef MO_BETA
    bool privatePlay{};
    if (!direct::stockModules(copy,privatePlay) || fs::exists(copy/L"MOF2ADuoC3.dll") ||
        fs::exists(copy/L"MOF2ABeta3.dll") ||
        fs::exists(copy/L"MOF2ABeta.dll") ||
        fs::canonical(copy)!=copy ||
#else
    if (copy.filename()!=L"MO-F2A-Test-336" || fs::canonical(copy)!=copy ||
#endif
        fs::exists(copy/L"MOF2ADuoC1.dll") || fs::exists(copy/L"MOF2ADuoC2.dll") ||
        fs::exists(copy/L"MOF2ATest.dll")) return false;
#else
    const fs::path project = fs::path(__FILE__).parent_path().parent_path();
    const auto copy = project.parent_path() / L"MO-F2A-Test-336";
#endif
    if (fs::path(path) != copy/L"gamemd.exe" && !(loading && fs::path(path)==copy/L"Syringe.exe"))
        return false;
    if (!matches(copy/L"gamemd.exe","7cd005d263fde203d9c84548200a057a8df61d724da3c6bd1e521eeb61cd0747") ||
        !matches(copy/L"expandmo99.mix","a9a310b0320b0777f63ff13b088cedfb5f02bd81e8822dd02e63ef073f459eb9",
                 nullptr,nullptr,11004015)) return false;
#ifdef MO_DUO_C3
    std::string settings,profile;
#ifndef MO_BETA
    std::string agreement;
#endif
    if (!matches(copy/L"Syringe.exe","ecadd925d0c9b65b0d748b12bc827046e30e27daa0a8ae230d61de5fea3ef5cc") ||
        !matches(copy/L"Ares.dll","93ce890f387a6c1b3240a2dd7b674f25fec5a0e96f0b0d0306796b2edf7b5b83") ||
        !matches(copy/L"Ares.dll.inj","8877f21a2e4de10cb3612a4a97e801e057489b6a15d39bfd3706ea58c05ed5c4") ||
        !matches(copy/L"cncnet5.dll","5cecdaacabdde70dd3788a5df2719df9041345c9545795bc2bc6e3aa6630f126") ||
        !matches(copy/L"cncnet5mo.dll","3a7ab9168bec02aca54337c6cbf2e97ed3911c2f83618fae091a5b994fbf0a54") ||
        !matches(copy/L"spawn.ini",nullptr,&settings) ||
#ifdef MO_BETA
        !matches(copy/L"MentalOmegaClient.exe","451bae4ba6b89a05c6ad6272547795a67917722546430a11d947da5a637974b6") ||
        !matches(copy/L"Resources"/L"KeyboardCommands.ini","b71d3f97b9fd79dc3ae669afa9663402251289b0966cb0633747db44c9d844fb")) return false;
    const auto selected=direct::select(settings,privatePlay);
    const auto file=copy/L"KeyboardMD.ini";
    const bool custom=fs::exists(file);
    localKeys=custom && !matches(file,nullptr,&profile,nullptr,131072) ? direct::Keys{} :
        direct::profile(custom ? &profile : nullptr);
    if (!selected ||
        (expectedPlayers && selected!=expectedPlayers)) return false;
    expectedPlayers=selected;
#else
        !matches(copy/L"MO-F2A-Duo-C3.ini",nullptr,&agreement) ||
        !matches(copy/L"KeyboardMD.ini",nullptr,&profile) ||
        !duo::permittedC3(settings,agreement,profile)) return false;
#endif
#else
    if (!standardPair(project,copy)) return false;
#endif
    if (!loading) {
        standardMatch=armorFixture=buildingFixture=hoverFixture=true;
        formationFixture=cargoFixture=retainFormation=true;
    }
#ifdef MO_DUO_C3
    return true;
#else
    return wcscpy_s(traceFile,(project/L"build"/L"trial.log").c_str())==0;
#endif
} catch (...) { return false; }

template<typename T=DWORD> T field(DWORD address) {
    return *reinterpret_cast<const T*>(address);
}
DWORD tick() { return field(0xA8ED84); }
trial::Tasks preview{};
#ifdef MO_BETA
received::RouteStore<party::seats> routes{};
special::ContactStore<party::seats> contacts{};
#else
received::Routes routes{};
special::Contacts contacts{};
#endif
using special::Kind;
constexpr DWORD aircraftTable=0x7E22A4;
Kind mechanism(DWORD u) {
    const DWORD table=field(u);
    if (table!=infantryTable && table!=vehicleTable && table!=aircraftTable)
        return Kind::Native;
    const DWORD type=field(u+(table==infantryTable ? 0x6c0 : 0x6c4));
    if (!type) return Kind::Native;
    const char* id=reinterpret_cast<const char*>(type+0x24);
    const auto k=special::identify({id,strnlen_s(id,9)});
    if (table==infantryTable) return special::demolition(k) ? k : Kind::Native;
    if (table==aircraftTable) return special::child(k) ? k : Kind::Native;
    return special::child(k) || special::demolition(k) ? Kind::Native : k;
}
void advanceRoutes() {
    static DWORD previous{};
    const DWORD now=tick();
    if (now<previous) contacts={};
    previous=now;
    routes.advance(now);
}
#ifdef MO_DUO_C3
void logEvent(const char*,DWORD=0,DWORD=0,DWORD=0) {}
#else
void logEvent(const char* event, DWORD unit=0, DWORD detail=0, DWORD savedId=0) {
    static unsigned lines{}, dropped{};
    constexpr unsigned limit=65536;
    if (lines>=limit) return;
    if (lines==limit-1) { event="truncated"; unit=detail=savedId=0; }
    // One writer for the trial. The launcher waits for process exit before
    // archiving. Readers must share write access, even for a live snapshot.
    static HANDLE stream=INVALID_HANDLE_VALUE;
    if (stream==INVALID_HANDLE_VALUE)
        stream=CreateFileW(traceFile,FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (stream==INVALID_HANDLE_VALUE) { ++dropped; return; }
    char record[128];
    const int length=std::snprintf(record,sizeof(record),"%lu %s %lu %lu %lu %lu\r\n",
        tick(),dropped?"dropped":event,dropped?0ul:(unit?field(unit+0x10):savedId),
        dropped?static_cast<DWORD>(dropped):detail,unit?field(unit+0x9c):0,unit?field(unit+0xa0):0);
    DWORD written{};
    if (length<=0 || length>=static_cast<int>(sizeof(record)) ||
        !WriteFile(stream,record,static_cast<DWORD>(length),&written,nullptr) ||
        written!=static_cast<DWORD>(length)) { ++dropped; return; }
    ++lines;
    dropped=0;
}
#endif
bool allowedSession() {
    static const bool verified = GetModuleHandleW(nullptr)==reinterpret_cast<HMODULE>(0x400000)
                             && approved(false);
    if (!verified) return false;
    const DWORD p=field(0xA83D4C);
#ifdef MO_BETA
    if (!party::active(expectedPlayers,field(0xA8B238),field(0xA8B538),field(0xA8B54C)) || !p
#elif defined(MO_DUO_C3)
    if (field(0xA8B238)!=3 || field(0xA8B538)!=0 || field(0xA8B54C)!=2 || !p
#else
    if (field(0xA8B238)!=5 || field(0xA8B538)!=0 || field(0xA8B54C)!=1 || !p
#endif
        || p==field(0xAC1198) || field<BYTE>(p+0x1ec)!=1 || field<BYTE>(p+0x1f5)) {
        preview.reset();
        return false;
    }
    preview.advance(p,tick());
    return true;
}
bool eligible(DWORD unit) {
    if (!unit) return false;
    const DWORD table=field(unit);
    return (table==infantryTable || (armorFixture && table==vehicleTable)) && field<BYTE>(unit+0x90)
        && field(unit+0x21c)==field(0xA83D4C) && field(unit+0x10);
}
// Local input eligibility is never used to identify the sender of a received task.
// Only active human houses create routes. AI and neutral houses remain native.
bool participant(DWORD unit) {
    if (!unit || (field(unit)!=infantryTable && field(unit)!=vehicleTable) ||
        !field<BYTE>(unit+0x90) || !field(unit+0x10)) return false;
    const auto owner=field(unit+0x21c);
    return owner && field<BYTE>(owner+0x1ec)==1 && !field<BYTE>(owner+0x1f5);
}
received::Actor identity(DWORD u) { return {field(u+0x21c),u,field(u+0x10)}; }
bool canPreview(DWORD u) {
    if (!eligible(u)) return false;
    // Standard matches include the MCV and economy. Use the type flag
    // read by P, without changing the player's selection or issuing P.
    if (standardMatch) {
        const DWORD type=field(u+(field(u)==infantryTable?0x6c0:0x6c4));
        if (!type || !field<BYTE>(type+0xdbc)) return false;
    }
    // Unlike preview, native ground delivery always tests this predicate.
    using Predicate=bool(__thiscall*)(DWORD);
    return reinterpret_cast<Predicate>(field(field(u)+0x4C0))(u);
}
bool filteredPreview{};
void cancelPreview(const char* reason) {
    if (!preview.armed()) return;
    // Validation can reset the task table on a change of player or frame.
    if (!allowedSession() || !preview.armed()) return;
    // Mirror the flag cleared by 731CF0. Leave accepted routes alone.
    *reinterpret_cast<BYTE*>(0xB0FE58)=0;
    filteredPreview=false;
    preview.cancel();
    logEvent(reason,0,preview.size());
}

// Only this match's own window, on the simulation/UI thread. The renderer
// may suppress WM_ACTIVATEAPP, so also handle deactivation and minimization.
LRESULT CALLBACK matchWindow(HWND wnd, UINT msg, WPARAM wp, LPARAM lp,
                             UINT_PTR id, DWORD_PTR) {
    if (msg==WM_KILLFOCUS || (msg==WM_ACTIVATE && LOWORD(wp)==WA_INACTIVE)
        || (msg==WM_SIZE && wp==SIZE_MINIMIZED) || (msg==WM_ACTIVATEAPP && !wp))
        cancelPreview("focusCancel");
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(wnd,matchWindow,id);
    return DefSubclassProc(wnd,msg,wp,lp);
}

bool watchMatchWindow() {
    const HWND wnd=GetActiveWindow();
    DWORD process{};
    if (!wnd || GetWindowThreadProcessId(wnd,&process)!=GetCurrentThreadId()
        || process!=GetCurrentProcessId() || IsIconic(wnd)) return false;
    // Same callback and ID update the existing registration on subsequent A.
    return SetWindowSubclass(wnd,matchWindow,1,0)!=FALSE;
}

trial::Tasks* activeRoute(DWORD unit) {
    if (!routes.size() || !allowedSession()) return nullptr;
    advanceRoutes();
    if (!participant(unit)) { routes.forget(unit); contacts.clear(unit); return nullptr; }
    auto* route=routes.active(identity(unit),field(unit+0x5c4)==29 ? field(unit+0x5c8) : 0);
    if (!route) contacts.clear(unit);
    return route;
}
bool tracking(DWORD u) { return activeRoute(u)!=nullptr; }

// The same altitude predicate used by the native AA/AG weapon check.
// Called only for live controlled actors on the dedicated hover maps.
bool airborne(DWORD actor) {
    if (!hoverFixture || field(field(actor)+0x54)!=0x4DE620) return false;
    using InAir=bool(__thiscall*)(DWORD);
    return reinterpret_cast<InAir>(0x4DE620)(actor);
}
// Units placed on the map may still be grounded at order time. Use type
// for movement policy and current altitude for native weapon eligibility.
bool hoverType(DWORD actor) {
    if (!hoverFixture) return false;
    const DWORD table=field(actor);
    if (table!=infantryTable && table!=vehicleTable) return false;
    const DWORD type=field(actor+(table==infantryTable?0x6c0:0x6c4));
    return type && field<BYTE>(type+0xd6a) && field<BYTE>(type+0xd96);
}
// Only evaluate current native candidates. No object enumeration.
using trial::Risk;
Risk incoming(DWORD actor, DWORD candidate) {
    if (!candidate) return Risk::Unknown;
    const DWORD table=field(candidate);
    if (table!=infantryTable && table!=buildingTable && table!=vehicleTable) return Risk::Unknown;
    if (!field<BYTE>(candidate+0x90)) return Risk::Unknown;
    if (table==vehicleTable && (!field(candidate+0x6c4) || field(table+0x2e4)!=0x746CD0 ||
        field(table+0x3f8)!=0x70E140 || field(table+0x3bc)!=0x6FC090)) return Risk::Unknown;
    using Select = int(__thiscall*)(DWORD,DWORD);
    using Weapon = DWORD(__thiscall*)(DWORD,int);
    using FireCheck = int(__thiscall*)(DWORD,DWORD,int);
    const int slot=reinterpret_cast<Select>(field(table+0x2e4))(candidate,actor);
    const auto k=table==vehicleTable ? mechanism(candidate) : Kind::Native;
    return special::incoming(k,slot,airborne(actor),[&](int index) -> trial::WeaponProfile {
        const DWORD mount=reinterpret_cast<Weapon>(field(table+0x3f8))(candidate,index);
        const DWORD gun=mount ? field(mount) : 0, shot=gun ? field(gun+0xa0) : 0;
        if (!shot || (k==Kind::Charge && field<BYTE>(gun+0x136))) return {};
        return {field<int>(gun+0xa4),field<BYTE>(shot+0x2a4)!=0,field<BYTE>(shot+0x2a5)!=0};
    },[&](int index) {
        return reinterpret_cast<FireCheck>(field(table+0x3bc))(candidate,actor,index);
    });
}
using combat::Role;
using combat::Reach;
using WeaponAt = DWORD(__thiscall*)(DWORD,int);
DWORD vehicleGun(DWORD u,int index) {
    const DWORD mount=reinterpret_cast<WeaponAt>(0x70E140)(u,index);
    return mount ? field(mount) : 0;
}
Role vehicleRole(DWORD u) {
    if (!u || field(u)!=vehicleTable || field(vehicleTable+0x3f8)!=0x70E140)
        return Role::Native;
    const DWORD t=field(u+0x6c4);
    if (!t || field<BYTE>(t+0xcce) || !field<BYTE>(t+0xdbc)) return Role::Native;
    const bool balloon=field<BYTE>(t+0xd6a)!=0, aircraft=field<BYTE>(t+0xd96)!=0;
    const bool close=field<BYTE>(t+0x695)!=0;
    const DWORD primary=(balloon || close) ? vehicleGun(u,0) : 0;
    const DWORD secondary=close ? vehicleGun(u,1) : 0;
    return combat::classify({false,balloon,aircraft,close,field<BYTE>(t+0x6af)!=0,
        secondary && field<BYTE>(secondary+0x136),field<int>(t+0x684),
        primary ? field<int>(primary+0xb4) : 0, primary && field<BYTE>(primary+0x134)});
}
using engagement::Group;
Group groupOf(DWORD u) {
    const DWORD t=field(u);
    if (t!=vehicleTable && t!=infantryTable) return Group::Original;
    const bool vehicle=t==vehicleTable;
    const DWORD type=field(u+(vehicle?0x6c4:0x6c0));
    if (!type) return Group::Original;
    const bool balloon=field<BYTE>(type+0xd6a)!=0, aircraft=field<BYTE>(type+0xd96)!=0;
    if (!vehicle && !balloon) return Group::Original;
    return engagement::group(vehicle,field<BYTE>(type+0xdbc)!=0,field<BYTE>(type+0xcce)!=0,
        vehicle && field(type+0x404)!=0,balloon,aircraft,!balloon && airborne(u));
}
bool extraHoverSlot(DWORD u,int slot) {
    if (slot<2 || field(u)!=vehicleTable || !hoverType(u)) return false;
    const char* id=reinterpret_cast<const char*>(field(u+0x6c4)+0x24);
    return engagement::extraHoverSlot({id,strnlen_s(id,9)},slot);
}
// Only follow the engine-selected slot. Never use a scanner to stop early.
Reach weaponReach(DWORD u,DWORD target) {
    const DWORD actor=field(u);
    if (!target || (actor!=vehicleTable && actor!=infantryTable)) return Reach::Invalid;
    const DWORD select=actor==vehicleTable ? 0x746CD0 : 0x5218E0;
    if (field(actor+0x2e4)!=select || field(actor+0x3f8)!=0x70E140 ||
        field(actor+0x3a8)!=0x6F77B0 || field(actor+0x3bc)!=0x6FC090) return Reach::Invalid;
    const DWORD table=field(target);
    if ((table!=infantryTable && table!=vehicleTable && table!=buildingTable) ||
        !field<BYTE>(target+0x90)) return Reach::Invalid;
    using Select=int(__thiscall*)(DWORD,DWORD);
    using FireCheck=int(__thiscall*)(DWORD,DWORD,int);
    using CloseEnough=bool(__thiscall*)(DWORD,DWORD,int);
    const int slot=reinterpret_cast<Select>(select)(u,target);
    if (!special::validSlot(mechanism(u),slot) && !extraHoverSlot(u,slot)) return Reach::Invalid;
    const DWORD gun=vehicleGun(u,slot);
    if (!gun || field<BYTE>(gun+0x136) || !field(gun+0xa0) ||
        reinterpret_cast<FireCheck>(0x6FC090)(u,target,slot)==5) return Reach::Invalid;
    return combat::reach(true,reinterpret_cast<CloseEnough>(0x6F77B0)(u,target,slot));
}
void hoverContact(DWORD u,DWORD target) {
    const DWORD goal=field(u+0x5c8);
    if (!goal || !target || !field(u+0x674) || field(u+0x5a4)!=goal || field(u+0x2b4)!=target ||
        field(field(u)+0x480)!=(field(u)==vehicleTable?0x741970u:0x51AA40u)) return;
    const auto group=groupOf(u);
    if (group!=Group::Hover || !airborne(u)) return;
    const auto reach=weaponReach(u,target);
    if (!engagement::stopHover(group,true,reach,field(u+0x5a4)==goal,field(u+0x2b4)==target)) return;
    using Allied=bool(__thiscall*)(DWORD,DWORD);
    const auto owner=field(target+0x21c);
    if (!owner || reinterpret_cast<Allied>(0x4F9A50)(field(u+0x21c),owner) ||
        !tracking(u) || field(u+0x5c8)!=goal || field(u+0x5a4)!=goal || field(u+0x2b4)!=target) return;
    // The balloon override at 741989 can requeue Attack without retiring MOVE.
    // Both native classes delegate to this common Foot destination routine.
    // Only retire a conflicting route cell, never a pursuit or the saved +5C8.
    using Destination=void(__thiscall*)(DWORD,DWORD,bool);
    reinterpret_cast<Destination>(0x4D94B0)(u,0,true);
}
void vehicleContact(DWORD u,DWORD target,bool first) {
    // PROME's charge needs a stationary ground platform inside its real
    // firing envelope. The mobile role here only retires the original MOVE.
    const auto k=mechanism(u);
    if (special::nativeMovement(k)) return;
    const Role role=k==Kind::Charge ? Role::Mobile : vehicleRole(u);
    if (role==Role::Native || !target) return;
    const DWORD goal=field(u+0x5c8);
    if (!first && (!goal || field(u+0x5a4)!=goal)) return;
    const Reach reach=weaponReach(u,target);
    if (first) {
        logEvent("reach",u,static_cast<DWORD>(reach));
        logEvent("moveState",u,!field(u+0x5a4)?0u:field(u+0x5a4)==goal?1u:2u);
    }
    const bool sameGoal=goal && field(u+0x5a4)==goal;
    const bool sameTarget=field(u+0x2b4)==target;
    const bool flying=airborne(u);
    const bool stop=combat::detach(role,reach,sameGoal,sameTarget,flying);
    if (!sameGoal || !sameTarget || field(vehicleTable+0x480)!=0x741970 || flying) return;
    using Hold=bool(__thiscall*)(DWORD,DWORD);
    const bool approach=role==Role::Melee && first && reach==Reach::Approach &&
        field(vehicleTable+0x3b4)==0x6F78D0 &&
        combat::yieldToAttack(role,reach,first,reinterpret_cast<Hold>(0x6F78D0)(u,target));
    if ((!approach && !stop) || !tracking(u) ||
        field(u+0x5a4)!=goal || field(u+0x2b4)!=target) return;
    // Retire only the original move cell. Never clear a pursuit destination,
    // issue Stop, touch +5c8, or cancel the queued Attack mission.
    using SetDestination=void(__thiscall*)(DWORD,DWORD,bool);
    reinterpret_cast<SetDestination>(0x741970)(u,0,true);
    logEvent(approach?"meleeApproach":"vehicleDetach",u,(field(u+0x5a4)?1u:0u) |
        (field(u+0x5c8)!=goal?2u:0u) | (field(u+0x2b4)!=target?4u:0u));
}
// Consult only a live native candidate. Never dereference the bomb pointer.
bool alreadyPlanted(DWORD u,DWORD target) {
    if (!target || field(u)!=infantryTable) return false;
    const auto k=mechanism(u);
    if (!special::demolition(k)) return false;
    const DWORD table=field(target);
    if ((table!=buildingTable && table!=vehicleTable) || !field<BYTE>(target+0x90) ||
        !field(target+0x38)) return false;
    int slot=-1;
    if (table==vehicleTable && k==Kind::Seal && field(infantryTable+0x2e4)==0x5218E0) {
        using Select=int(__thiscall*)(DWORD,DWORD);
        slot=reinterpret_cast<Select>(0x5218E0)(u,target);
    }
    return special::skipBomb(k,true,table==buildingTable,table==vehicleTable,slot);
}
struct Probe { DWORD actor, frame, accepted, skipped; bool buildings; Risk reachable; bool clean; };
Probe probe{};
struct ScanResult { DWORD target, accepted, skipped; };
ScanResult scanArea(DWORD u, DWORD position, bool buildings, Risk reachable=Risk::Unknown,
                    bool clean=false) {
    const DWORD scan=field(u)==vehicleTable ? 0x743190 : 0x51E140;
    if (probe.actor || field(field(u)+0x3c4)!=scan) return {};
    // Same flags, coordinates and empty third argument as 709926..709932.
    using Scan = DWORD(__thiscall*)(DWORD,DWORD,DWORD,DWORD);
    probe={u,tick(),0,0,buildings,reachable,clean};
    const auto result=reinterpret_cast<Scan>(scan)(u,2,position,0);
    const auto counts=probe;
    probe={};
    return {result,counts.accepted,counts.skipped};
}
bool betterTarget(DWORD u, DWORD current, Risk risk, ScanResult other) {
    return other.accepted && other.target && other.target!=current &&
           trial::higherThreat(risk,incoming(u,other.target));
}
bool enemyBuilding(DWORD actor, DWORD target) {
    if (!target || field(target)!=buildingTable || !field<BYTE>(target+0x90)) return false;
    const DWORD owner=field(target+0x21c), player=field(actor+0x21c);
    if (!owner || !player || owner==player || !participant(actor)) return false;
    const DWORD country=field(owner+0x34);
    if (!country || field<BYTE>(country+0x1a6) || field(owner+0x30)>=32) return false;
    using Allied=bool(__thiscall*)(DWORD,DWORD);
    return !reinterpret_cast<Allied>(0x4F9A50)(player,owner);
}
DWORD reviewBuilding(trial::Tasks& tasks,DWORD u, DWORD current) {
    if (probe.actor || !current || field(current)!=buildingTable || !field<BYTE>(current+0x90))
        return 0;
    const DWORD id=field(current+0x10);
    if (const auto* lock=contacts.find(u); lock && lock->matches(field(u+0x10),current,id) &&
        lock->guarded(tick()) && (lock->fired || lock->kind==Kind::Burst ||
        weaponReach(u,current)==Reach::Ready)) return 0;
    if (!tasks.beginReview(u,current,id) || !enemyBuilding(u,current)) return 0;
    const auto risk=incoming(u,current);
    if (risk!=Risk::Other) return 0;
    // Mirror 4DF3DD's local coordinate copy. The scan only nominates a
    // threat. Let the native lost-target path validate and acquire afresh.
    DWORD origin[]={field(u+0x9c),field(u+0xa0),field(u+0xa4)};
    const auto group=groupOf(u);
    const auto other=scanArea(u,reinterpret_cast<DWORD>(origin),false,
                              group==Group::Original ? Risk::Unknown : Risk::Threat);
    if (!betterTarget(u,current,risk,other) ||
        !engagement::canPreempt(group,Risk::Threat,group==Group::Original ?
            Reach::Invalid : weaponReach(u,other.target)) ||
        !tracking(u) || !field<BYTE>(u+0x5d1) ||
        field(u+0x2b4)!=current || !enemyBuilding(u,current) || field(current+0x10)!=id ||
        !tasks.requestSwitch(u,current,id)) return 0;
    logEvent("preempt",u,field(other.target+0x10));
    return 0x4DF3D3;
}
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT HRESULT __cdecl SyringeHandshake(Handshake* h) {
    if (!h || h->size!=sizeof(Handshake) || h->length!=0x497fe0 || h->timestamp!=0x3bdf544e
        || h->crc!=0x1b499086 || !approved(true)) return E_FAIL;
#ifdef MO_BETA
    if (!h->message || h->capacity<32) return E_FAIL;
    strcpy_s(h->message,h->capacity,expectedPlayers==1 ?
        "MO-F2A 0.1.0 Beta 4 solo" : "MO-F2A 0.1.0 Beta 4 multi");
#elif defined(MO_DUO_C3)
    if (h->capacity>=32 && h->message) strcpy_s(h->message,h->capacity,"MO-F2A C3 private duo");
#else
    if (h->capacity>=32 && h->message) strcpy_s(h->message,h->capacity,"MO-F2A S1 special offline");
#endif
    return S_OK;
}

EXPORT DWORD __cdecl TrialKey(Frame*) {
    if (!allowedSession()) return 0;
#ifdef MO_BETA
    if (!localKeys.alliance) return 0;
#endif
    // Hook is before the function prologue. The original plain RET is the
    // sole non-diplomacy exit here. No saved stack frame to unwind yet.
    constexpr DWORD consumed=0x731A01;
    const auto n=field(0xA8ECC8), list=field(0xA8ECBC);
    logEvent("key",0,n);
    if (retainFormation) logEvent("reservations",0,preview.size());
    const bool repeat=field<BYTE>(0xB0FE58)!=0;
    if (repeat) { logEvent("repeat"); return consumed; }
    filteredPreview=false;
    preview.cancel();
    if (!n || !list) return consumed;
    if (n>preview.capacity) { logEvent("capacity",0,n); return consumed; }
    DWORD selected=0;
    for (DWORD i=0;i<n;++i) {
        const DWORD u=field(list+4*i);
        if (!u) { preview.cancel(); logEvent("invalid",0,i); return consumed; }
        if (eligible(u) && field(u)==vehicleTable)
            logEvent("vehicleRole",u,static_cast<DWORD>(vehicleRole(u)));
        if (!canPreview(u)) { logEvent("skipped",eligible(u)?u:0,i); continue; }
        if (retainFormation || (splitFixture && n<100)) logEvent("sample",u,selected);
        if (!preview.arm(u,field(u+0x10))) { logEvent("reserveFailed",0,i); return consumed; }
        ++selected;
    }
    const auto route=trial::keyRoute(n,selected,repeat);
    if (route==trial::KeyRoute::Native) { logEvent("nativeKey"); return 0; }
    if (route!=trial::KeyRoute::Move) return consumed;
    if (standardMatch && !watchMatchWindow()) {
        preview.cancel();
        logEvent("noMatchWindow");
        return consumed;
    }
    using EnableMove = void(__cdecl*)();
    filteredPreview=selected!=n;
    // All retained actors passed the native per-object checks. Its normal
    // success path sets only this byte. Never edit the game's selection.
    if (filteredPreview) *reinterpret_cast<BYTE*>(0xB0FE58)=1;
    else reinterpret_cast<EnableMove>(0x731AF0)();
    if (field<BYTE>(0xB0FE58)) {
        logEvent("armed",0,selected);
    } else { preview.cancel(); filteredPreview=false; logEvent("denied"); }
    return consumed;
}
EXPORT DWORD __cdecl TrialGroundAction(Frame* f) {
    if ((!filteredPreview && !preview.armed()) || !field<BYTE>(0xB0FE58) || !allowedSession()) return 0;
    const DWORD u=f->esi;
    if (eligible(u) && preview.reserved(u,field(u+0x10))) logEvent("action",u,f->eax);
    else if (filteredPreview && (f->eax==1 || f->eax==62)) {
        // The original false return restores the same registers and stack.
        // A moving miner can be in a different cell between A and the
        // click. Match its live identity, never infer it from position.
        logEvent("skipGround",eligible(u)?u:0,f->eax);
        return 0x4D7D62;
    }
    return 0;
}
EXPORT DWORD __cdecl TrialCancel(Frame* f) {
    filteredPreview=false;
    if (preview.armed() && allowedSession()) logEvent("disarm",0,f->origin);
    preview.cancel();
    return 0;
}
EXPORT DWORD __cdecl TrialOptions(Frame*) {
    cancelPreview("menuCancel");
    return 0;
}
EXPORT DWORD __cdecl TrialIssue(Frame* f) {
    // Diagnostic only. A queued UI action cannot create a simulation route.
    const DWORD u=f->esi;
    if (preview.armed() && allowedSession() && eligible(u) && preview.reserved(u,field(u+0x10)) &&
        field<BYTE>(0xB0FE58) && f->edi==2) {
        logEvent("issue",u,(field(u)==vehicleTable ? 2u : 1u)+(hoverType(u)?2u:0u));
        preview.forget(u);
    }
    return 0;
}
EXPORT DWORD __cdecl TrialAccept(Frame* f) {
    const DWORD u=f->esi;
    if (!allowedSession() || !participant(u)) return 0;
    advanceRoutes();
    contacts.clear(u);
    trial::Word ground{};
    if (f->edi && field<BYTE>(f->edi+0x17)==0x0b)
        std::memcpy(&ground,reinterpret_cast<const void*>(f->edi+0x13),sizeof(ground));
    const auto outcome=routes.accept(identity(u),{f->eax,ground,!hoverType(u)});
    if (outcome==received::Result::Accepted) {
        logEvent("accepted",u);
        logEvent("goal",u,ground);
        if (field(u)==vehicleTable) logEvent("routeRole",u,static_cast<DWORD>(vehicleRole(u)));
    } else logEvent("notReceived",u,static_cast<DWORD>(outcome));
    return 0;
}
EXPORT DWORD __cdecl TrialClear(Frame* f) {
    contacts.clear(f->ecx);
    if (const auto id=routes.forget(f->ecx)) logEvent("clear",0,routes.size(),id);
    return 0;
}
EXPORT DWORD __cdecl TrialDestroy(Frame* f) {
    contacts.clear(f->esi);
    const auto waiting=preview.forget(f->esi);
    if (const auto id=routes.forget(f->esi)) logEvent("destroy",0,routes.size(),id);
    else if (waiting) logEvent("previewLoss",0,preview.size(),waiting);
    return 0;
}
EXPORT DWORD __cdecl TrialStop(Frame* f) {
    // Local enqueue is not execution. Let native cancellation retire the route.
    if (!routes.size()) return 0;
    const auto action=trial::queuedAction(field(f->esp+offsetof(trial::StopStack,caller)),
        field(f->esp+offsetof(trial::StopStack,command)),true);
    if (action!=trial::Interrupt::None)
        logEvent(action==trial::Interrupt::Deploy?"deployQueued":"stopQueued",0,routes.size());
    return 0;
}
EXPORT DWORD __cdecl TrialPosition(Frame* f) {
    const DWORD u=f->esi;
    const DWORD now=tick();
    const bool sample=now%(hoverFixture?90u:30u)==0;
    if (!field<BYTE>(u+0x5d1)) return 0;
    auto* route=activeRoute(u);
    if (!route) return 0;
    auto& tasks=*route;
    const bool review=tasks.reviewDue(u,now);
    // Observe only the current target supplied to the engine's 4DF3BA check.
    // A previous comparison key is never converted back to an object.
    const DWORD current=field(u+0x2b4);
    const auto state=tasks.holdState(u,current);
    if (state==1 && alreadyPlanted(u,current)) {
        logEvent("bombAttached",u,field(current+0x10));
        return 0x4DF3D3;
    }
    if (state==1 && field(u)==vehicleTable && special::effect(mechanism(u)) &&
        (field(current)==infantryTable || field(current)==vehicleTable ||
         field(current)==buildingTable) && field<BYTE>(current+0x90)) {
        const DWORD owner=field(current+0x21c), player=field(u+0x21c);
        using Allied=bool(__thiscall*)(DWORD,DWORD);
        if (owner && player && reinterpret_cast<Allied>(0x4F9A50)(player,owner)) {
            logEvent("nowAllied",u,field(current+0x10));
            return 0x4DF3D3;
        }
    }
    if (review && state==1) {
        if (const DWORD branch=reviewBuilding(tasks,u,current)) return branch;
    }
    if (state==1 && field(u+0x5a4)==field(u+0x5c8)) {
        if (hoverType(u)) hoverContact(u,current);
        else if (field(u)==vehicleTable) vehicleContact(u,current,false);
    }
    if (!sample) return 0;
    logEvent("holding",u,state);
    if (hoverFixture && state==2 && current && field(u)==infantryTable &&
        field(current)==buildingTable && field<BYTE>(current+0x90)) {
        const DWORD x=field(current+0x9c)/256, y=field(current+0xa0)/256;
        if (x>=1000 || y>=1000) return 0;
        const bool enemy=enemyBuilding(u,current);
        logEvent(enemy?"otherEnemy":"otherBuilding",u,1000*y+x);
        if (ringFixture && !enemy && !hoverType(u) && !airborne(u)) {
            const DWORD owner=field(current+0x21c);
            const DWORD country=owner ? field(owner+0x34) : 0;
            if (country && owner!=field(u+0x21c) && field<BYTE>(country+0x1a6) &&
                tasks.blocked(u,field(u+0x10),field(current+0x10),field(u+0x9c),field(u+0xa0))) {
                // Join the existing failed-hold branch before any call arguments
                // are pushed. Native code clears the target and searches again.
                logEvent("rescan",u,1000*y+x);
                return 0x4DF3D3;
            }
        }
    }
    return 0;
}
EXPORT DWORD __cdecl TrialSearch(Frame* f) {
    if (tracking(f->esi) && f->edi==1 && field(f->esp+0x14)==0x4DF408) {
        logEvent("area",f->esi);
        f->edi=2; // Area for this specific native attack-move scan only.
    }
    return 0;
}
EXPORT DWORD __cdecl TrialRadius(Frame* f) {
    // 6F8DF0 <- 4D9920 <- 743190 <- 709820 <- 4DF3A0, or our scoped
    // second scan. Exclude ordinary Guard, direct attacks and range scans.
    const DWORD s=f->esp,u=f->esi;
    if (!routes.size() || field(s+0x6c)!=0x4D9947 || (field(s+0x70)&3)!=2) return 0;
    const bool inf=field(u)==infantryTable;
    if ((!inf && field(u)!=vehicleTable) || field(s+0x80)!=(inf?0x51E3A4u:0x743261u)) return 0;
    // Infantry has an additional 0x24 bytes of local stack in 51E140.
    const DWORD outer=s+(inf ? 0x24 : 0);
    if (probe.actor ? (probe.actor!=u || probe.frame!=tick()) :
        (field(outer+0x98)!=0x709938 || field(outer+0xb0)!=0x4DF408)) return 0;
    if (!tracking(u)) return 0;
    if (hoverType(u)) {
        f->eax=engagement::radius(groupOf(u),f->eax);
        return 0;
    }
    if (inf) return 0;
    const Role role=vehicleRole(u);
    if (role!=Role::Bomber && role!=Role::Melee) return 0;
    const bool reselect=field<BYTE>(u+0x5d1)!=0;
    const DWORD scanner=role==Role::Melee ? vehicleGun(u,1) : 0;
    if (!probe.actor) logEvent(role==Role::Bomber?"bombRadius":
        reselect?"meleeRetryRadius":"meleeRadius",u,f->eax);
    f->eax=combat::area(role,f->eax,reselect,scanner?field(scanner+0xb4):0);
    if (!probe.actor) logEvent("searchRadius",u,f->eax);
    return 0;
}
EXPORT DWORD __cdecl TrialFire(Frame* f) {
    // Neither the local selection nor the local viewpoint may drive a lock.
    const DWORD u=f->esi;
#ifndef MO_DUO_C3
    if (!u || !allowedSession()) return 0;
    const auto k=mechanism(u);
    if (special::child(k) && field<BYTE>(u+0x90) && field(u+0x21c)==field(0xA83D4C)) {
        const int slot=field<int>(f->ebp+0xc);
        if (const char* event=special::event(k,slot)) logEvent(event,u,slot);
        return 0;
    }
#else
    if (!routes.size() || !participant(u)) return 0;
    const auto k=mechanism(u);
#endif
    if ((k!=Kind::Native || contacts.find(u)) && participant(u) && tracking(u)) {
        const int slot=field<int>(f->ebp+0xc);
        [[maybe_unused]] const auto id=contacts.observe(u,field(u+0x10),k,field(f->ebp+8),
                                 field(u+0x2b4),slot,tick(),extraHoverSlot(u,slot));
#ifndef MO_DUO_C3
        if (const char* event=special::event(k,slot)) logEvent(event,u,id);
#endif
    }
#ifndef MO_DUO_C3
    if (field(u)==vehicleTable && eligible(u)) {
        const Role role=vehicleRole(u);
        if (role!=Role::Native)
            logEvent(tracking(u)?"routeFire":"manualOrOtherFire",u,static_cast<DWORD>(role));
    }
#endif
    return 0;
}
EXPORT DWORD __cdecl TrialBuilding(Frame* f) {
    // Rejoin the ordinary scoring path for unarmed buildings in a scoped
    // second scan only. The native weapon and visibility checks stay intact.
    if (probe.buildings && f->edi==probe.actor && tick()==probe.frame
        && field(f->esp+0x3c)==0x6F8C05 && field(f->esp+0x4c)==6
        && !field<BYTE>(f->esp+0x13) && enemyBuilding(f->edi,f->esi) &&
        !alreadyPlanted(f->edi,f->esi)) {
        ++probe.accepted;
        return 0x6F8604;
    }
    return 0;
}
EXPORT DWORD __cdecl TrialFilter(Frame* f) {
    // The threat and melee passes only filter nonzero scores. The building
    // pass leaves the native final score intact, including a zero score.
    if (probe.actor && f->edi==probe.actor && tick()==probe.frame
        && field(f->esp+0x3c)==0x6F8C05 && field(f->ebp)) {
        if (alreadyPlanted(f->edi,f->esi)) {
            ++probe.skipped;
            return 0x6F8948;
        }
        if ((probe.buildings && probe.reachable==Risk::Unknown) || probe.clean) return 0;
        const Risk risk=incoming(f->edi,f->esi);
        const bool keep=probe.reachable==Risk::Unknown ? risk==Risk::Threat :
            risk==probe.reachable && weaponReach(f->edi,f->esi)==Reach::Ready;
        if (keep) ++probe.accepted;
        else {
            ++probe.skipped;
            return 0x6F8948; // Same stack and cleanup as 6F892D's taken branch.
        }
    }
    return 0;
}
EXPORT DWORD __cdecl TrialPriority(Frame* f) {
    const DWORD u=f->esi;
    if (probe.actor || f->edi!=2 || (!f->eax && !buildingFixture) || !tracking(u)
        || field(f->esp+0x14)!=0x4DF408) return 0;
    const DWORD scan=field(u)==vehicleTable ? 0x743190 : 0x51E140;
    if (field(field(u)+0x3c4)!=scan) return 0;
    const DWORD position=field(f->esp+0x18);
    if (alreadyPlanted(u,f->eax)) {
        logEvent("skipBomb",u,field(f->eax+0x10));
        const auto next=scanArea(u,position,false,Risk::Unknown,true);
        f->eax=alreadyPlanted(u,next.target) ? 0 : next.target;
    }
    const bool buildings=!f->eax;
    Risk risk=Risk::Unknown;
    if (!buildings) {
        risk=incoming(u,f->eax);
        logEvent("candidate",u,field(f->eax+0x10));
        if (field(f->eax)==vehicleTable) logEvent("nativeVehicle",u,field(f->eax+0x10));
        logEvent("native",u,static_cast<DWORD>(risk));
        if (risk==Risk::Unknown) return 0;
    }
    const auto group=groupOf(u);
    if (!buildings && group!=Group::Original) {
        const auto range=weaponReach(u,f->eax);
        const auto chosen=engagement::choose(f->eax,risk,range,[&](Risk wanted)->DWORD {
            const auto alt=scanArea(u,position,wanted==Risk::Other && buildingFixture,wanted);
            if (!alt.accepted || !alt.target || incoming(u,alt.target)!=wanted ||
                alreadyPlanted(u,alt.target) || weaponReach(u,alt.target)!=Reach::Ready) return 0;
            return alt.target;
        });
        if (chosen && chosen!=f->eax && tracking(u)) f->eax=chosen;
        return 0;
    }
    const bool melee=vehicleRole(u)==Role::Melee;
    if (risk==Risk::Threat && !melee) return 0;
    const auto counts=risk==Risk::Threat ? ScanResult{} : scanArea(u,position,buildings);
    if (counts.target) logEvent("alternative",u,field(counts.target+0x10));
    const auto result=counts.target;
    if (buildings) {
        if (counts.accepted && enemyBuilding(u,result) && !alreadyPlanted(u,result)) {
            f->eax=result;
            if (group!=Group::Original && weaponReach(u,result)!=Reach::Ready) {
                const auto nearBuilding=scanArea(u,position,true,Risk::Other);
                if (nearBuilding.accepted && nearBuilding.target && enemyBuilding(u,nearBuilding.target) &&
                    !alreadyPlanted(u,nearBuilding.target) && weaponReach(u,nearBuilding.target)==Reach::Ready &&
                    tracking(u)) f->eax=nearBuilding.target;
            }
            logEvent("building",u,counts.accepted);
        } else if (counts.accepted) logEvent("unscored",u,counts.accepted);
        else if (armorFixture && !result && !field(u+0x2b4) && !field<BYTE>(u+0x5d1) &&
                 field(field(u)+0x4a8)==0x4DF1A0 && tracking(u)) {
            bool shared{};
            const bool flying=formationFixture && hoverType(u) && airborne(u);
            const bool directFlight=cargoFixture && flying && field(u)==infantryTable;
            auto* route=activeRoute(u);
            if (!route) return 0;
            const auto elapsed=route->settled(u,field(u+0x10),field(u+0x9c),field(u+0xa0),
                                             &shared,flying,directFlight);
            if (!elapsed) return 0;
            // Same route retirement as manual Stop. Do not queue a Stop,
            // clear the walk destination or modify the unit's weapon state.
            logEvent(shared?(flying?"hoverEnd":"formation"):"settled",u,elapsed);
            using Cancel = void(__thiscall*)(DWORD);
            reinterpret_cast<Cancel>(0x4DF1A0)(u);
        }
    } else if (betterTarget(u,f->eax,risk,counts)) {
        f->eax=result;
        risk=Risk::Threat;
        logEvent("preferred",u,counts.skipped);
    } else if (risk!=Risk::Threat) logEvent("fallback",u,counts.skipped);
    // Native initial selection or fresh selection after release, never a live lock.
    if (melee && !buildings && weaponReach(u,f->eax)==Reach::Approach) {
        const auto ready=scanArea(u,position,false,risk);
        if (ready.accepted && ready.target && ready.target!=f->eax &&
            combat::preferReach(Role::Melee,Reach::Approach,weaponReach(u,ready.target),
                                incoming(u,ready.target)==risk)) {
            f->eax=ready.target;
            logEvent("meleeReady",u,field(ready.target+0x10));
        }
    }
    return 0;
}
EXPORT DWORD __cdecl TrialFound(Frame* f) {
    const DWORD u=f->esi;
    auto* route=activeRoute(u);
    if (!route) return 0;
    // Compare later references as opaque keys only, never resolve an old target.
    const DWORD target=field(u+0x2b4);
    const DWORD table=target ? field(target) : 0;
    const bool flying=airborne(u);
    const DWORD kind=table==infantryTable ? 1u : table==buildingTable ? 2u : table==vehicleTable ? 3u : 0u;
    const bool hostile=hoverFixture && kind==2 && enemyBuilding(u,target);
    contacts.acquire(u,field(u+0x10),target,kind ? field(target+0x10) : 0,mechanism(u),tick(),
                     hostile && groupOf(u)!=Group::Original);
    route->contact(u,false,target,hostile,hostile ? field(target+0x10) : 0);
    logEvent("acquired",u,kind);
    if (flying) logEvent("aloft",u,kind);
    if (hoverFixture && kind)
        logEvent(kind==2 && !hostile?"nonEnemy":"focus",u,field(target+0x10));
    if (hoverType(u)) {
        hoverContact(u,target);
        return 0;
    }
    if (field(u)==vehicleTable) {
        vehicleContact(u,target,true);
        return 0;
    }
    if (flying || hoverType(u)) return 0;
    if (special::demolition(mechanism(u)) && field(u+0x5a4)!=field(u+0x5c8)) return 0;
    // Keep the mission's saved cell (+5c8). Retire the current walk only on
    // first acquisition, before the engine queues Attack. Never on a rescan.
    if (!field<BYTE>(u+0x5d1) && field(u+0x2b4) && field(u+0x5a4)
        && field(field(u)+0x480)==0x51AA40) {
        using SetDestination = void(__thiscall*)(void*,void*,bool);
        const bool oldGround=field(u+0x5a4)==field(u+0x5c8);
        reinterpret_cast<SetDestination>(0x51AA40)(reinterpret_cast<void*>(u),nullptr,true);
        logEvent("detach",u,(oldGround?1u:0u) | (field(u+0x5a4)?2u:0u));
    }
    return 0;
}
EXPORT DWORD __cdecl TrialResume(Frame* f) {
    contacts.clear(f->esi);
    if (auto* route=activeRoute(f->esi)) {
        route->contact(f->esi,true);
        logEvent("resume",f->esi);
    }
    return 0;
}
EXPORT DWORD __cdecl TrialLost(Frame* f) {
    contacts.clear(f->esi);
    if (tracking(f->esi)) logEvent("release",f->esi);
    return 0;
}

#include "f2.h"

namespace {
__declspec(allocate(".syhks00")) __declspec(align(16)) Record selectHook[] = {
#ifdef MO_BETA
    {0x55DF7D,5,"TrialF2Modifiers",0},
    {0x55E00D,5,"TrialF2",0}
#else
    {0x536940,7,"TrialF2Modifiers",0},
    {0x536950,7,"TrialF2",0}
#endif
};

#ifndef MO_BETA
bool checkStagedKeys() noexcept try {
#ifdef MO_DUO_C3
    return allowedSession();
#else
    const auto copy=fs::path(__FILE__).parent_path().parent_path().parent_path()/L"MO-F2A-Test-336";
    return matches(copy/L"KeyboardMD.ini",
        "02ee6da15a7494a672189fe99ebf2464dd0cb2d57cbd582594927dfb8a5bb673");
#endif
} catch (...) { return false; }

bool stagedKeys() {
    static const bool profile=checkStagedKeys();
    return profile;
}

#endif
// Native P and T traverse this same vector in their across-map branches.
// No calls to the screen iterator, type seed, or double-press timers.
struct MatchRoster {
    using Predicate=bool(__fastcall*)(DWORD,DWORD);
    using Method=bool(__thiscall*)(DWORD);
    DWORD player() const { return field(0xA83D4C); }
    DWORD count() const {
        const DWORD n=field(0xA8EC88);
        return n && !field(0xA8EC7C) ? f2::maxObjects+1 : n;
    }
    DWORD at(DWORD index) const {
        const DWORD list=field(0xA8EC7C);
        return list && index<field(0xA8EC88) ? field(list+4*index) : 0;
    }
    f2::Facts read(DWORD index) const {
        const DWORD u=at(index);
        // eligible() admits only player-owned infantry and vehicle classes.
        // AircraftClass (including all airport-bound jets) never reaches type reads.
        if (!eligible(u) || field<BYTE>(u+0x81)) return {};
        const bool inf=field(u)==infantryTable;
        const DWORD type=field(u+(inf ? 0x6C0 : 0x6C4));
        if (!type) return {};
        f2::Facts facts{};
        facts.kind=inf ? f2::Kind::Infantry : f2::Kind::Vehicle;
        facts.id=field(u+0x10);
        facts.owner=field(u+0x21C);
        facts.alive=true;
        facts.present=true;
        facts.controllable=reinterpret_cast<Predicate>(0x732580)(u,0);
        facts.combatant=field<BYTE>(type+0xDBC)!=0;
        facts.selectable=facts.controllable && facts.combatant &&
            reinterpret_cast<Predicate>(0x7325C0)(u,0);
        facts.mobile=field<int>(type+0x678)>0 && facts.selectable && canPreview(u);
        facts.engineer=inf && field<BYTE>(type+0xEC3);
        facts.harvester=!inf && field<BYTE>(type+0xE0E);
        facts.convertsToBuilding=field(type+0x404)!=0;
        facts.deployed=inf && reinterpret_cast<Method>(0x5228D0)(u);
        facts.naval=field<BYTE>(type+0xCCE)!=0;
        facts.consideredAircraft=field<BYTE>(type+0xD96)!=0;
        facts.balloonHover=field<BYTE>(type+0xD6A)!=0;
        return facts;
    }
    void clear() const {
        cancelPreview("f2Cancel");
        using Clear=void(__thiscall*)(DWORD);
        reinterpret_cast<Clear>(0x6DA740)(field(0x887324));
    }
    bool select(DWORD index,DWORD id) const {
        const DWORD u=at(index);
        if (!eligible(u) || field(u+0x10)!=id) return false;
        const DWORD before=field(0xA8ECC8);
        const bool ok=reinterpret_cast<Method>(field(field(u)+0x14C))(u);
        if (!ok || field(0xA8ECC8)!=before+1) return false;
        if (at(index)!=u || !eligible(u) || field(u+0x10)!=id) return false;
        logEvent("f2Unit",u,before);
        return true;
    }
};
}

EXPORT DWORD __cdecl TrialF2Modifiers(Frame* f) {
#ifdef MO_BETA
    // Base command already resolved. Keep the original key-down test and
    // dispatch filters. No stack change at either modifier continuation.
    if (f->edi!=369 || !f->esi || !allowedSession() || !standardMatch) return 0;
    return direct::modifier(f->edi,field(f->esi),localKeys);
#else
    if (!allowedSession() || !standardMatch || !f2::useExplicitBinding(field(f->esp+4),stagedKeys()))
        return 0;
    f->eax=0;
    return 0x53694A; // Return false so the native dispatcher resolves the exact chord.
#endif
}

EXPORT DWORD __cdecl TrialF2(Frame* f) {
#ifdef MO_BETA
    // Immediately before the native Execute call, after the key-down filter.
    // Resume at the common post-Execute path, including the release check.
    if (!f->ebp || !f->esi || field(f->ebp)!=113 || !allowedSession() || !standardMatch ||
        !direct::choose(field(f->ebp),field(f->esi),localKeys)) return 0;
    constexpr DWORD consumed=0x55E018;
#else
    // HealthNav has no binding in the pinned player profile. The game still
    // dispatches the command and owns chat, menus and modified keys.
    if (!allowedSession() || !standardMatch) return 0;
    if (!f2::command(field(f->esp+4),stagedKeys(),standardMatch)) return 0;
    constexpr DWORD consumed=0x536961; // native RET 4, before any stack adjustment
#endif
    const HWND wnd=GetActiveWindow();
    if (!wnd || wnd!=GetForegroundWindow() || IsIconic(wnd) || !field(0x887324)) return consumed;
    MatchRoster roster;
    logEvent("f2Begin",0,field(0xA8ECC8));
    const auto result=f2::replace(roster);
    const DWORD actual=field(0xA8ECC8);
    logEvent("f2Expected",0,result.expected);
    if (result.status==f2::Status::Complete && actual==result.selected)
        logEvent("f2Done",0,actual);
    else if (result.status==f2::Status::Capacity)
        logEvent("f2Capacity",0,actual);
    else
        logEvent("f2Incomplete",0,actual);
    return consumed;
}
