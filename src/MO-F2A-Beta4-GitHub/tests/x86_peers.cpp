// Two independent local task stores. No networking, loader or game access.
#include "../src/trial_tasks.h"
#include "../src/received_orders.h"
#include "../src/duo_room.h"
#include "../src/c3_check.h"
#include "../src/beta_mode.h"
#include "../src/direct_mode.h"
#include "../src/engagement.h"
#include "../src/unit_combat.h"
#include "../src/special_combat.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
using trial::Tasks;
using trial::Word;

static void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr,"Failed at line %d\n",line);
        std::exit(1);
    }
}
#define REQUIRE(condition) check((condition),__LINE__)

enum class Input { Move, Preview, AttackMove };
static Word simulate(Input input, Word base, Word count, Word elapsed) {
    Tasks state{};
    state.advance(base,100);
    if (input != Input::Move) {
        for (Word i=1;i<=count;++i) REQUIRE(state.arm(base+i*128,i));
        if (input == Input::Preview) state.cancel();
        else for (Word i=1;i<=count;++i) REQUIRE(state.issue(base+i*128,i,true));
    }
    state.advance(base,100+elapsed);
    Word routes=0;
    // Both simulations get the same logical ground order. Even allow the
    // second store to attempt acceptance without the local owner check.
    for (Word i=count;i>0;--i) {
        Word delay=0;
        const auto token=base+i*128;
        const bool accepted=state.accept(token,i,base+42,delay,163120,true);
        REQUIRE(accepted==state.matches(token,i,base+42));
        if (accepted) { REQUIRE(delay==elapsed); ++routes; }
    }
    return routes;
}

using received::Routes;
using received::Result;
using received::Actor;
static void receiveCases() {
    Routes l{},r{};
    for (Word n : {1u,20u,21u,27u,100u,Tasks::capacity}) {
        for (Word lag : {0u,1u,30u,31u,500u}) {
            l.reset(); r.reset();
            l.advance(123+lag); r.advance(123+lag);
            for (Word i=1;i<=n;++i) for (Word p=1;p<=2;++p) {
                const auto j=n+1-i;
                REQUIRE(l.accept({p,1000*p+i,i},{11,163120,true})==Result::Accepted);
                REQUIRE(r.accept({99-p,8000*p+j,j},{91,163120,true})==Result::Accepted);
            }
            REQUIRE(l.size()==2*n && r.size()==2*n);
            for (Word i=1;i<=n;++i) for (Word p=1;p<=2;++p) {
                const Actor a{p,1000*p+i,i},b{99-p,8000*p+i,i};
                auto* x=l.active(a,11); auto* y=r.active(b,91);
                REQUIRE(x && y);
                x->contact(a.token,false,87,true,223);
                y->contact(b.token,false,53,true,223);
            }
            l.advance(183+lag); r.advance(183+lag);
            for (Word i=1;i<=n;++i) for (Word p=1;p<=2;++p) {
                const Actor a{p,1000*p+i,i},b{99-p,8000*p+i,i};
                auto* x=l.active(a,11); auto* y=r.active(b,91);
                REQUIRE(x && y && x->beginReview(a.token,87,223) && y->beginReview(b.token,53,223));
                REQUIRE(x->requestSwitch(a.token,87,223) && y->requestSwitch(b.token,53,223));
                x->contact(a.token,true); y->contact(b.token,true);
                REQUIRE(!x->sameBuilding(a.token,87,223) && !y->sameBuilding(b.token,53,223));
                REQUIRE(l.forget(a.token)==i && r.forget(b.token)==i);
            }
            REQUIRE(!l.size() && !r.size());
        }
    }
    l.reset(); l.advance(10);
    REQUIRE(l.accept({9,1,17},{11,0,true})==Result::Invalid && l.size()==0);
    for (Word i=1;i<=Tasks::capacity;++i)
        REQUIRE(l.accept({9,i,i},{11,163120,true})==Result::Accepted);
    REQUIRE(l.accept({9,300,300},{11,163120,true})==Result::Full);
    REQUIRE(l.accept({9,1,1},{12,163120,true})==Result::Accepted);
    REQUIRE(l.active({9,1,1},12) && !l.active({9,1,1},11));
    REQUIRE(!l.active({9,2,200},11));
    REQUIRE(!l.active({8,3,3},11));
    REQUIRE(l.size()==Tasks::capacity-3);
    l.advance(1); REQUIRE(!l.size());
    std::puts("OK: Win32 x86, 30 paired cases, two owners, 27 vs 27 on receipt, 256 per side");
}

static void replay(const char* path) {
    std::ifstream stream(path);
    REQUIRE(stream.is_open());
    Routes l{},r{};
    Word f{},u{},v{},x{},y{},orders{},contacts{},resumes{},clears{},deaths{};
    std::string event;
    std::map<Word,Word> cells;
    while (stream>>f>>event>>u>>v>>x>>y) {
        const Actor a{11,u+200,u}, b{44,4000000-u,u};
        l.advance(f); r.advance(f);
        if (event=="goal") {
            REQUIRE(l.accept(a,{v+10,v,true})==Result::Accepted);
            REQUIRE(r.accept(b,{v+100,v,true})==Result::Accepted);
            cells[u]=v; ++orders;
        } else if (event=="clear" || event=="destroy") {
            const bool active=cells.erase(u)>0;
            REQUIRE(l.forget(a.token)==(active?u:0) && r.forget(b.token)==(active?u:0));
            if (active) ++(event=="clear" ? clears : deaths);
        } else if (event=="focus" || event=="resume") {
            REQUIRE(cells.count(u));
            auto* left=l.active(a,cells[u]+10);
            auto* right=r.active(b,cells[u]+100);
            REQUIRE(left && right);
            bool resume=event=="resume";
            left->contact(a.token,resume,v+123); right->contact(b.token,resume,v+987);
            REQUIRE(left->holdState(a.token,v+123)==right->holdState(b.token,v+987));
            ++(resume ? resumes : contacts);
        }
        REQUIRE(l.size()==r.size() && r.size()==cells.size());
    }
    REQUIRE(stream.eof() && cells.empty() && orders==90 && contacts==212 && resumes==114 &&
            clears==43 && deaths==27);
    std::puts("OK: Win32 x86, R82 replay, 90 receipts, 212 focus, 114 resume, 43 clear, 27 deaths, 0 remaining");
}
static void roomCases() {
    const std::string room="[Settings]\nName=One\nPlayerCount=2\nAIPlayers=0\nProtocol=2\n"
        "Scenario=spawnmap.ini\nUIGameMode=常规作战\nIsSpectator=False\nGameID=123\n"
        "[Tunnel]\nIp=example.invalid\nPort=1\n[Other1]\nName=Two\nIsSpectator=False\n";
    const std::string consent="[Duo]\nMe=One\nFriend=Two\nConsent=PRIVATE_UNRANKED_SAME_BUILD_C1\n";
    const std::string keys="[Hotkey]\nHealthNav=113\nToggleAlliance=65\n";
    REQUIRE(duo::permitted(room,consent,keys));
    REQUIRE(!duo::permitted(room,"",keys));
    REQUIRE(!duo::permitted(room,consent,keys+"View2=113\n"));
    REQUIRE(!duo::permitted(room+"[Other2]\nName=Three\n",consent,keys));
    for (auto bad:{"PlayerCount=3","AIPlayers=1","Ranked=True","PasswordProtected=False",
                   "Private=False","IsSinglePlayer=True","IsRanked=1","IsSpectator=True"})
        REQUIRE(!duo::permitted(room.substr(0,11)+bad+"\n"+room.substr(11),consent,keys));
    auto change=[&](const char* from,const char* to) {
        std::string alt=room;
        alt.replace(alt.find(from),std::string(from).size(),to);
        REQUIRE(!duo::permitted(alt,consent,keys));
    };
    change("Two","Unknown"); change("AIPlayers=0","AIPlayers=4");
    change("PlayerCount=2","PlayerCount=1"); change("IsSpectator=False","IsSpectator=True");
    change("Protocol=2","Protocol=0"); change("常规作战","Custom");
    std::puts("OK: Win32 x86, private room gate, 1 valid and 17 invalid fixtures");
    const std::string c2="[Duo]\nMe=One\nFriend=Two\nConsent=PRIVATE_UNRANKED_SAME_BUILD_C2\n";
    const std::string reversed="[Duo]\nMe=Two\nFriend=One\nConsent=PRIVATE_UNRANKED_SAME_BUILD_C2\n";
    auto replace=[](std::string copy,const std::string& from,const std::string& to) {
        copy.replace(copy.find(from),from.size(),to);
        return copy;
    };
    for (int n=0;n<=7;++n) {
        const auto left=replace(room,"AIPlayers=0","AIPlayers="+std::to_string(n));
        const auto right=replace(replace(left,"Name=One","Name=Two"),"\nName=Two\nIsSpectator","\nName=One\nIsSpectator");
        REQUIRE(duo::permittedC2(left,c2,keys)==(n<=6));
        REQUIRE(duo::permittedC2(right,reversed,keys)==(n<=6));
        REQUIRE(!duo::permittedC2(left,reversed,keys));
        REQUIRE(!duo::permittedC2(left,consent,keys));
        REQUIRE(!duo::permitted(left,c2,keys));
        REQUIRE(duo::permitted(left,consent,keys)==(n==0));
    }
    for (auto count:{"","-1","+1","06","7","8","9","10","1.5","1\nAIPlayers=2"})
        REQUIRE(!duo::permittedC2(replace(room,"AIPlayers=0",std::string("AIPlayers=")+count),c2,keys));
    const auto full=replace(room,"AIPlayers=0","AIPlayers=6");
    for (auto bad:{"Ranked=True","Private=False","PasswordProtected=False","IsCoop=True",
                   "IsSinglePlayer=True","QuickMatch=True","Ladder=True"})
        REQUIRE(!duo::permittedC2(full.substr(0,11)+bad+"\n"+full.substr(11),c2,keys));
    REQUIRE(!duo::permittedC2(full+"[Other2]\nName=Three\n",c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"PlayerCount=2","PlayerCount=1"),c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"PlayerCount=2","PlayerCount=3"),c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"IsSpectator=False","IsSpectator=True"),c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"Name=Two\nIsSpectator=False","Name=Two\nIsSpectator=True"),c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"常规作战","Custom"),c2,keys));
    REQUIRE(!duo::permittedC2(replace(full,"Protocol=2","Protocol=0"),c2,keys));
    REQUIRE(!duo::permittedC2(full,c2,keys+"View2=113\n"));
    REQUIRE(!duo::permittedC2(full,"",keys));
    std::puts("OK: Win32 x86, C2 both seats 0..6 AI, rejects 7, malformed counts, mixed consent and unsafe rooms");
    const auto c3=replace(c2,"BUILD_C2","BUILD_C3");
    const auto peer=replace(reversed,"BUILD_C2","BUILD_C3");
    for (int i=0;i<=7;++i) {
        const auto n="AIPlayers="+std::to_string(i);
        const auto l=replace(c3::fixture("One","Two"),"AIPlayers=0",n);
        const auto r=replace(c3::fixture("Two","One"),"AIPlayers=0",n);
        REQUIRE(duo::permittedC3(l,c3,keys)==(i<=6));
        REQUIRE(duo::permittedC3(r,peer,keys)==(i<=6));
        REQUIRE(!duo::permittedC3(l,c2,keys) && !duo::permittedC2(l,c3,keys));
        REQUIRE(!duo::permittedC3(l,peer,keys));
        REQUIRE(!duo::permittedC3(l,replace(c3,"Two","two"),keys));
    }
    REQUIRE(duo::permittedC3(full,c3,keys));
    for (auto bad:{"Ranked=True","Private=False","PasswordProtected=False","IsCoop=True",
                   "IsSinglePlayer=True","QuickMatch=True","Ladder=True"})
        REQUIRE(!duo::permittedC3(full.substr(0,11)+bad+"\n"+full.substr(11),c3,keys));
    REQUIRE(!duo::permittedC3(full,c3,keys+"View2=113\n"));
    REQUIRE(!duo::permittedC3(full,c3+"Extra=One\n",keys));
    REQUIRE(!duo::permittedC3(full+"[Other2]\nName=Three\n",c3,keys));
    REQUIRE(!duo::permittedC3(replace(full,"IsSpectator=False","IsSpectator=True"),c3,keys));
    REQUIRE(!duo::permittedC3(replace(full,"常规作战","Custom"),c3,keys));
    std::puts("OK: Win32 x86, C3 reversed names, case mismatch, rooms and consent");
}
// Offline diagnosis only. Never print raw settings, names or tunnel data.
static void checkLastRoom(const std::string& directory) {
    auto read=[&](const char* file) {
        std::ifstream input(directory+"/"+file,std::ios::binary);
        REQUIRE(input.is_open());
        return std::string(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
    };
    const auto settings=read("spawn.ini");
    const auto consent=read("MO-F2A-Duo.ini");
    const auto profile=read("KeyboardMD.ini");
    auto check=[&](const std::string& s) { return duo::permitted(s,consent,profile); };
    std::printf("room gate: %s\n",check(settings)?"accepted":"rejected");
    duo::Fields fields;
    if (!duo::read(settings,fields)) { std::puts("invalid settings syntax"); return; }
    const auto ai=fields["Settings.AIPlayers"];
    if (ai.size()!=1 || ai[0]<'1' || ai[0]>'7') return;
    auto simulated=settings;
    const std::string label="\nAIPlayers=";
    const auto pos=simulated.find(label+ai);
    if (pos==std::string::npos || simulated.find(label,pos+1)!=std::string::npos) return;
    simulated[pos+label.size()]='0';
    std::printf("AI count: %c, zero-AI control (in memory only): %s\n",
                ai[0],check(simulated)?"accepted":"rejected");
}
static void combatCases() {
    using namespace combat;
    constexpr Profile blimp{false,true,true,false,false,false,5,256,true};
    constexpr Profile mech{false,false,false,true,false,true,1,640,false};
    constexpr Profile tank{false,false,false,false,true,false,-1,0,false};
    REQUIRE(classify(blimp)==Role::Bomber && classify(mech)==Role::Melee);
    REQUIRE(classify(tank)==Role::Mobile);
    auto excluded=tank;
    excluded.naval=true;
    REQUIRE(classify(excluded)==Role::Native);
    excluded=tank;
    excluded.aircraft=true;
    REQUIRE(classify(excluded)==Role::Native);
    excluded=blimp;
    excluded.ammo=0;
    REQUIRE(classify(excluded)==Role::Native);
    excluded=mech;
    excluded.scanner=false;
    REQUIRE(classify(excluded)==Role::Native);
    // Conditional reproduction of the C1 distance failure at cruising altitude.
    constexpr unsigned height=900, oldRadius=2*256, lateral=3*256;
    const auto extended=area(classify(blimp),oldRadius);
    REQUIRE(height>oldRadius && height*height+lateral*lateral<=extended*extended);
    REQUIRE(area(Role::Bomber,0)==0 && area(Role::Bomber,1800)==1800);
    REQUIRE(area(Role::Mobile,oldRadius)==oldRadius && area(Role::Melee,2560)==2560);
    // A target at 7 cells was eligible for the 10-cell rescan, yet the
    // 5-cell hold fails again. A target at 4 still permits native pursuit.
    const auto retry=area(classify(mech),2560,true,1280);
    REQUIRE(area(classify(mech),2560,false,1280)>=7*256);
    REQUIRE(retry<7*256 && retry>=4*256);
    REQUIRE(area(Role::Melee,1024,true,1280)==1024 && area(Role::Melee,0,true,1280)==0);
    REQUIRE(area(Role::Mobile,2560,true,1280)==2560);
    REQUIRE(yieldToAttack(Role::Melee,Reach::Approach,true,true));
    REQUIRE(!yieldToAttack(Role::Melee,Reach::Approach,false,true));
    REQUIRE(!yieldToAttack(Role::Melee,Reach::Approach,true,false));
    REQUIRE(!yieldToAttack(Role::Mobile,Reach::Approach,true,true));
    REQUIRE(!yieldToAttack(Role::Melee,Reach::Invalid,true,true));
    REQUIRE(reach(false,true)==Reach::Invalid);
    REQUIRE(preferReach(classify(mech),reach(true,false),reach(true,true),true));
    REQUIRE(!preferReach(Role::Melee,Reach::Approach,Reach::Ready,false));
    REQUIRE(!preferReach(Role::Melee,Reach::Ready,Reach::Ready,true));
    REQUIRE(!preferReach(Role::Melee,Reach::Approach,Reach::Invalid,true));
    REQUIRE(!preferReach(Role::Mobile,Reach::Approach,Reach::Ready,true));
    unsigned cases=0;
    for (auto role:{Role::Native,Role::Mobile,Role::Bomber,Role::Melee})
        for (auto range:{Reach::Invalid,Reach::Approach,Reach::Ready})
            for (unsigned mask=0;mask<8;++mask) {
                const bool stop=detach(role,range,mask&1,mask&2,mask&4);
                REQUIRE(stop==(mask==3 && range==Reach::Ready &&
                               (role==Role::Melee || role==Role::Mobile)));
                ++cases;
            }
    for (Word base:{0x10000u,0x60000u}) {
        received::Routes routes;
        routes.advance(40);
        const received::Actor a{base,base+8,10},b{base,base+12,11};
        const auto cell=base+100;
        for (auto unit:{a,b}) {
            REQUIRE(routes.accept(unit,{cell,123123,true})==received::Result::Accepted);
            auto* t=routes.active(unit,cell);
            REQUIRE(t);
            t->contact(unit.token,false,base+20);
            REQUIRE(!detach(Role::Mobile,Reach::Approach,true,true,false));
            REQUIRE(detach(Role::Mobile,Reach::Ready,true,t->holdState(unit.token,base+20)==1,false));
        }
        routes.forget(a.token);
        REQUIRE(!routes.active(a,cell));
        auto* survivor=routes.active(b,cell);
        REQUIRE(survivor);
        survivor->contact(b.token,true);
        REQUIRE(survivor->holdState(b.token,0)==0 && routes.active(b,cell));
        REQUIRE(survivor->holdState(b.token,base+20)==2);
        REQUIRE(routes.accept(b,{cell+4,124124,true})==received::Result::Accepted);
        REQUIRE(routes.active(b,cell+4) && routes.size()==1);
    }
    std::printf("OK: Win32 x86, blimp radius, melee tie/retry/pursuit, %u stop cases, two route stores\n",cases);
}
static void specialCases() {
    using K=special::Kind;
    using trial::Risk;
    using namespace special;
    REQUIRE(identify("PROME2")==K::Native && identify("PROM")==K::Native);
    for (int i=-1;i<=6;++i) {
        int calls=0;
        const auto read=[&](int n) {
            REQUIRE(n==i && i>=0 && i<6);
            return trial::WeaponProfile{n/2==1 ? 150 : 0,false,true};
        };
        const auto checkGun=[&](int n) { REQUIRE(n==i); ++calls; return 0; };
        const bool legal=i>=0 && i<6;
        REQUIRE(incoming(K::Charge,i,false,read,checkGun)==(legal?Risk::Threat:Risk::Unknown));
        REQUIRE(incoming(K::Charge,i,true,read,checkGun)==(legal?Risk::Other:Risk::Unknown));
        REQUIRE(incoming(K::Charge,i,false,read,[](int){return 5;})==(legal?Risk::Other:Risk::Unknown));
        REQUIRE(incoming(K::Native,i,false,read,checkGun)==(i==0||i==1?Risk::Other:Risk::Unknown));
        REQUIRE(calls==(legal?1:0));
    }
    Contacts store{};
    store.acquire(1,7,3,4,K::Charge,50);
    store.acquire(2,8,3,4,K::Launcher,50);
    auto* tank=store.find(1);
    REQUIRE(tank && tank->guarded(169) && !tank->guarded(170));
    REQUIRE(!tank->matches(8,3,4) && !tank->matches(7,3,5) && !tank->matches(7,2,4));
    tank->fire(0,100);
    tank->fire(1,150);
    store.acquire(1,7,3,4,K::Charge,160);
    REQUIRE(tank->guarded(219) && !tank->guarded(220) && !tank->guarded(49));
    tank->fire(3,190);
    REQUIRE(!tank->guarded(191));
    tank->fire(4,195);
    REQUIRE(!tank->guarded(196));
    store.clear(1);
    REQUIRE(!store.find(1) && store.find(2)->guarded(199));
    auto* launcher=store.find(2);
    launcher->fire(0,135);
    launcher->fire(0,205);
    REQUIRE(launcher->guarded(284) && !launcher->guarded(285));
    store.acquire(2,8,3,5,K::Burst,300);
    auto* burst=store.find(2);
    REQUIRE(!burst->guarded(300));
    burst->fire(0,302);
    REQUIRE(burst->guarded(305) && !burst->guarded(332));
    burst->fire(0,306);
    REQUIRE(!burst->guarded(307));
    store.acquire(2,8,3,6,K::Destroyer,350);
    auto* ship=store.find(2);
    ship->fire(0,355);
    REQUIRE(!ship->guarded(356));
    ship->fire(1,358);
    REQUIRE(ship->guarded(507) && !ship->guarded(508));
    for (auto k:{K::Seeker,K::Hornet,K::Asw,K::Deploy,K::Native}) {
        store.acquire(2,8,3,4,k,360);
        REQUIRE(!store.find(2));
    }
    for (auto k:{K::Seal,K::Tanya,K::Native}) for (bool bomb:{true,false})
        for (int slot:{-1,0,1}) {
            REQUIRE(skipBomb(k,bomb,true,false,slot)==(bomb && k!=K::Native));
            REQUIRE(skipBomb(k,bomb,false,true,slot)==(bomb && slot==1 && k==K::Seal));
            REQUIRE(!skipBomb(k,bomb,false,false,slot));
        }
    REQUIRE(std::string(event(K::Launcher,0))!=event(K::Seeker,0));
    REQUIRE(std::string(event(K::Seal,0))=="mp5Fire" && std::string(event(K::Tanya,1))=="tanyaC4Fire");
    REQUIRE(nativeMovement(K::Deploy) && nativeMovement(K::Burst) && nativeMovement(K::Carrier));
    REQUIRE(!nativeMovement(K::Charge) && effect(K::Control) && effect(K::Emp) && !effect(K::Native));
    for (Word i=1;i<=Tasks::capacity*2;++i) store.acquire(i,i,3,4,K::Charge,100);
    store.acquire(600,600,3,4,K::Charge,100);
    REQUIRE(!store.find(600) && store.find(512));
    store.clear(256);
    store.acquire(600,600,3,4,K::Charge,100);
    REQUIRE(store.find(600) && !store.find(256));
    std::puts("OK: Win32 x86, S1 stages, locks, launchers, burst, demolition, isolation");
    Contacts left{},right{};
    for (Word i=1;i<=512;++i) {
        const auto k=i%3==0 ? K::Burst : i%3==1 ? K::Charge : K::Launcher;
        left.acquire(i,i,2000+i,i+1,k,500);
        const Word j=513-i;
        const auto other=j%3==0 ? K::Burst : j%3==1 ? K::Charge : K::Launcher;
        right.acquire(10000-j,j,5000+j,j+1,other,500);
    }
    for (Word i=1;i<=512;++i) {
        const auto k=left.find(i)->kind;
        REQUIRE(!left.observe(i,i+1,k,2000+i,2000+i,0,530));
        REQUIRE(!right.observe(10000-i,i,k,5000+i,5001+i,0,530));
        REQUIRE(!left.observe(i,i,k,2000+i,2000+i,-1,531));
        for (Word t:{540u,551u}) {
            REQUIRE(left.observe(i,i,k,2000+i,2000+i,0,t)==i+1);
            REQUIRE(right.observe(10000-i,i,k,5000+i,5000+i,0,t)==i+1);
            for (Word dt:{0u,29u,30u,119u,120u,149u,150u})
                REQUIRE(left.find(i)->guarded(t+dt)==right.find(10000-i)->guarded(t+dt));
        }
        left.clear(i); right.clear(10000-i);
        REQUIRE(!left.observe(i,i,k,2000+i,2000+i,0,552));
    }
    std::puts("OK: Win32 x86, C3 512 mirrored special contacts, reversed allocation and stale fire");
}

static void betaCases(const char* actual,const char* profile){
    using beta::Mode;
    auto read=[](const char* path){
        std::ifstream file(path,std::ios::binary);
        REQUIRE(file.is_open());
        return std::string(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    };
    const auto original=read(actual),keys=read(profile);
    const std::string solo="[Beta]\r\nMode=SKIRMISH_010B2\r\n";
    const std::string pair="[Duo]\r\nMe=One\r\nFriend=Two\r\nConsent=PRIVATE_UNRANKED_SAME_BUILD_BETA010B2\r\n";
    const auto room=c3::fixture("One","Two");
    auto change=[](std::string s,std::string from,std::string to){
        REQUIRE(s.find(from)!=std::string::npos);
        return s.replace(s.find(from),from.size(),to);
    };
    REQUIRE(beta::select(original,solo,keys)==Mode::Solo);
    REQUIRE(beta::select(room,pair,keys)==Mode::Duo);
    REQUIRE(beta::select(original,pair,keys)==Mode::Disabled);
    REQUIRE(beta::select(room,solo,keys)==Mode::Disabled);
    for(int n=0;n<=8;++n) {
        const auto count="AIPlayers="+std::to_string(n);
        REQUIRE(beta::select(change(original,"AIPlayers=1",count),solo,keys)==
                (n>=1 && n<=7 ? Mode::Solo : Mode::Disabled));
        REQUIRE(beta::select(change(room,"AIPlayers=0",count),pair,keys)==
                (n<=6 ? Mode::Duo : Mode::Disabled));
    }
    for(auto key:{"IsRanked=True","IsCoop=True","Protocol=2","GameID=1","IsSinglePlayer=False"})
        REQUIRE(beta::select(change(original,"[Settings]",std::string("[Settings]\r\n")+key),solo,keys)==Mode::Disabled);
    REQUIRE(beta::select(original+"\r\n[Tunnel]\r\nIp=example.invalid\r\n",solo,keys)==Mode::Disabled);
    REQUIRE(beta::select(original+"\r\n[Other1]\r\nName=Someone\r\n",solo,keys)==Mode::Disabled);
    REQUIRE(beta::select(change(original,"PlayerCount=1","PlayerCount=2"),solo,keys)==Mode::Disabled);
    REQUIRE(beta::select(change(original,"IsSpectator=False","IsSpectator=True"),solo,keys)==Mode::Disabled);
    REQUIRE(beta::select(change(room,"Standard","Custom"),pair,keys)==Mode::Disabled);
    REQUIRE(beta::select(room,change(pair,"BETA010B2","C3"),keys)==Mode::Disabled);
    REQUIRE(beta::select(room,change(pair,"BETA010B2","BETA010"),keys)==Mode::Disabled);
    REQUIRE(beta::select(original,change(solo,"SKIRMISH_010B2","SKIRMISH_010"),keys)==Mode::Disabled);
    REQUIRE(beta::select(room,change(pair,"Two","two"),keys)==Mode::Disabled);
    REQUIRE(beta::select(room,pair,keys+"Other=113\r\n")==Mode::Disabled);
    REQUIRE(beta::select(original,solo,change(keys,"View2=369","View2=113"))==Mode::Disabled);
    REQUIRE(beta::select(room,pair,keys+"Other=065\r\n")==Mode::Disabled);
    for(auto mode:{Mode::Disabled,Mode::Solo,Mode::Duo})
        for(unsigned session:{0u,3u,5u})for(unsigned players:{1u,2u,3u})for(unsigned flags:{0u,1u})
            REQUIRE(beta::active(mode,session,flags,players)==(flags==0 &&
                ((mode==Mode::Solo && session==5 && players==1)||(mode==Mode::Duo && session==3 && players==2))));
    std::puts("OK: Win32 x86, Beta R1, generated hotkeys, 0..8 AI, consent, 54 mode/session cases");
}
static void engagementCases() {
    using namespace engagement;
    using K=special::Kind;
    REQUIRE(group(true,true,false,false,true,true,true)==Group::Hover);
    REQUIRE(group(false,true,false,false,true,true,false)==Group::Hover);
    REQUIRE(group(true,true,false,false,false,false,false)==Group::Armor);
    REQUIRE(group(true,true,true,false,true,true,true)==Group::Original);
    REQUIRE(group(true,true,false,true,false,false,false)==Group::Original);
    REQUIRE(group(false,true,false,false,false,false,false)==Group::Original);
    REQUIRE(extraHoverSlot("SALA",3) && !extraHoverSlot("SALA",4));
    for(auto id:{"CRYO","CRYOAI","GOTTER"}) {
        REQUIRE(extraHoverSlot(id,2) && extraHoverSlot(id,11));
        REQUIRE(!extraHoverSlot(id,12) && !extraHoverSlot(id,-1));
    }
    REQUIRE(!extraHoverSlot("CRYOX",3) && !extraHoverSlot("ZEP",2));
    REQUIRE(radius(Group::Hover,0)==0 && radius(Group::Hover,512)==1280 &&
        radius(Group::Hover,2048)==2048 && radius(Group::Armor,512)==512);
    unsigned states=0;
    for(auto g:{Group::Hover,Group::Armor,Group::Original})
        for(auto r:{Reach::Ready,Reach::Approach,Reach::Invalid})
            for(unsigned bits=0;bits<8;++bits){
                REQUIRE(stopHover(g,bits&1,r,bits&2,bits&4)==
                    (bits==7 && g==Group::Hover && r==Reach::Ready));
                ++states;
            }
    REQUIRE(states==72);
    for(auto g:{Group::Armor,Group::Hover}) {
        REQUIRE(!canPreempt(g,Risk::Threat,Reach::Approach));
        REQUIRE(!canPreempt(g,Risk::Threat,Reach::Invalid));
        REQUIRE(!canPreempt(g,Risk::Other,Reach::Ready));
        REQUIRE(canPreempt(g,Risk::Threat,Reach::Ready));
    }
    unsigned picks=0;
    for(auto risk:{Risk::Other,Risk::Threat,Risk::Unknown})
        for(auto reach:{Reach::Ready,Reach::Approach,Reach::Invalid})
            for(unsigned mask=0;mask<4;++mask) {
                unsigned scans=0;
                const auto result=choose(11,risk,reach,[&](Risk wanted)->unsigned {
                    ++scans;
                    return wanted==Risk::Threat ? (mask&1?22u:0u) : (mask&2?33u:0u);
                });
                const bool keep=risk==Risk::Unknown || (risk==Risk::Threat && reach==Reach::Ready);
                REQUIRE(result==(keep?11u:mask&1?22u:reach!=Reach::Ready && (mask&2)?33u:11u));
                REQUIRE(scans==(keep?0u:(mask&1)||reach==Reach::Ready?1u:2u));
                ++picks;
            }
    special::Contacts records{};
    records.acquire(1,10,21,99,K::Native,100,true);
    records.acquire(2,20,21,99,K::Native,100,true);
    REQUIRE(records.find(1)->guarded(155));
    records.acquire(1,10,21,99,K::Native,160,true);
    REQUIRE(records.find(1)->guarded(189) && !records.find(1)->guarded(190));
    REQUIRE(!records.observe(2,20,K::Native,22,21,0,130));
    REQUIRE(records.find(2)->guarded(131));
    REQUIRE(records.observe(2,20,K::Native,21,21,0,132)==99);
    REQUIRE(!records.find(2)->guarded(133));
    records.clear(1);
    REQUIRE(!records.observe(1,10,K::Native,21,21,0,170));
    records.acquire(1,11,21,100,K::Native,200,true);
    REQUIRE(!records.observe(1,10,K::Native,21,21,0,220));
    REQUIRE(records.find(1)->guarded(221));
    REQUIRE(!records.observe(1,11,K::Native,21,21,5,222));
    REQUIRE(records.observe(1,11,K::Native,21,21,5,223,true)==100);
    REQUIRE(!records.find(1)->guarded(224));
    records.acquire(1,11,22,101,K::Native,230,false);
    REQUIRE(!records.find(1));
    std::printf("OK: Win32 x86, Beta 2 %u hover states, %u mixed-target choices, first shot and reset\n",states,picks);
}
static void partyCases(const char* actual,const char* profile) {
    auto read=[](const char* path){
        std::ifstream file(path,std::ios::binary);
        REQUIRE(file.is_open());
        return std::string(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    };
    const auto original=read(actual), keys=read(profile);
    const std::string solo="[Beta]\r\nMode=SKIRMISH_010B3\r\n";
    const std::string multi="[Beta]\r\nMode=PRIVATE_UNRANKED_SAME_BUILD_BETA010B3\r\n";
    auto change=[](std::string s,const std::string& from,const std::string& to){
        REQUIRE(s.find(from)!=std::string::npos);
        return s.replace(s.find(from),from.size(),to);
    };
    auto room=[&](unsigned n,unsigned bots){
        auto text=change(c3::fixture("Same","Same"),"PlayerCount=2","PlayerCount="+std::to_string(n));
        for(unsigned i=2;i<n;++i)
            text+="[Other"+std::to_string(i)+"]\nIsSpectator=False\n";
        return change(text,"AIPlayers=0","AIPlayers="+std::to_string(bots));
    };
    for (unsigned bots=0;bots<=8;++bots) {
        auto one=change(original,"AIPlayers=1","AIPlayers="+std::to_string(bots));
        REQUIRE(party::select(one,solo,keys)==unsigned(bots>=1 && bots<=7));
        REQUIRE(!party::select(one,multi,keys));
        REQUIRE(direct::select(one,false)==party::select(one,solo,keys));
        REQUIRE(direct::select(one,true)==party::select(one,solo,keys));
        for(unsigned n=2;n<=9;++n) {
            const auto r=room(n,bots);
            REQUIRE(party::select(r,multi,keys)==(n+bots<=8?n:0));
            REQUIRE(!party::select(r,solo,keys));
            REQUIRE(direct::select(r,true)==party::select(r,multi,keys));
            REQUIRE(!direct::select(r,false));
        }
    }
    const auto full=room(8,0);
    REQUIRE(party::select(change(full,"Name=Same","Name=更改大厅昵称"),multi,keys)==8);
    REQUIRE(party::select(change(full,"Standard","常规作战"),multi,keys)==8);
    REQUIRE(!party::select(full,multi+"Me=Name\n",keys));
    REQUIRE(!party::select(full,change(multi,"010B3","010B2"),keys));
    REQUIRE(!party::select(full,multi,keys+"Other=65\n"));
    for(auto field:{"Ranked=True","IsPrivate=False","PasswordProtected=0","IsCoop=True",
                    "IsCampaign=1","LoadSaveGame=True","IsSinglePlayer=True","Ladder=True"})
        REQUIRE(!party::select(change(full,"[Settings]",std::string("[Settings]\n")+field),multi,keys));
    for(auto bad:{"Other8","Other0","Other07","Other6","Missing"})
        REQUIRE(!party::select(change(full,"Other7",bad),multi,keys));
    REQUIRE(!party::select(full+"\n[Other8]\n",multi,keys));
    REQUIRE(!party::select(change(full,"PlayerCount=8","PlayerCount=08"),multi,keys));
    REQUIRE(!party::select(change(full,"AIPlayers=0","AIPlayers=-1"),multi,keys));
    for(unsigned i=1;i<=7;++i)
        REQUIRE(!party::select(change(full,"Other"+std::to_string(i)+"]\n",
            "Other"+std::to_string(i)+"]\nIsSpectator=True\n[Extra]\n"),multi,keys));
    for(unsigned n=0;n<10;++n)for(unsigned p=0;p<10;++p)
        for(unsigned session:{0u,3u,5u})for(unsigned flags:{0u,1u})
            REQUIRE(party::active(n,session,flags,p)==(!flags && n==p &&
                ((session==5 && p==1)||(session==3 && p>1 && p<=8))));
    // Static storage mirrors the plugin. Permute both owners and opaque unit addresses.
    static received::RouteStore<party::seats> l,r;
    static special::ContactStore<party::seats> a,b;
    using K=special::Kind;
    constexpr Word total=Tasks::capacity*party::seats;
    l.advance(10);r.advance(10);
    for(Word i=1;i<=total;++i){
        Word owner=(i-1)/Tasks::capacity+1,j=total+1-i;
        REQUIRE(l.accept({owner,i,i},{11,163120,true})==Result::Accepted);
        REQUIRE(r.accept({owner,10000-j,j},{12,163120,true})==Result::Accepted);
        a.acquire(i,i,55,i,K::Native,10,true);
        b.acquire(10000-j,j,66,j,K::Native,10,true);
    }
    REQUIRE(l.size()==total && r.size()==total);
    REQUIRE(l.accept({9,3000,3000},{11,163120,true})==Result::Invalid);
    REQUIRE(l.accept({8,3000,3000},{11,163120,true})==Result::Full);
    for(Word i=1;i<=total;++i){
        Word owner=(i-1)/Tasks::capacity+1;
        REQUIRE(l.active({owner,i,i},11) && r.active({9-owner,10000-i,i},12));
        REQUIRE(a.find(i) && b.find(10000-i));
        REQUIRE(a.observe(i,i,K::Native,55,55,0,20)==i);
        REQUIRE(b.observe(10000-i,i,K::Native,66,66,0,20)==i);
        REQUIRE(!a.find(i)->guarded(21) && !b.find(10000-i)->guarded(21));
        a.clear(i);b.clear(10000-i);
        REQUIRE(l.forget(i)==i && r.forget(10000-i)==i);
    }
    REQUIRE(!l.size() && !r.size());
    REQUIRE(l.accept({8,1,1},{11,163120,true})==Result::Accepted);
    l.advance(1); REQUIRE(!l.size());
    std::puts("OK: Beta 3 R1, 81 human/AI combinations, no names required, 600 session cases, 2048 mirrored routes and contacts");
}
static void directCases(const char* keys,const char* room,const char* dirs) {
    auto read=[](const char* path){
        std::ifstream file(path,std::ios::binary);
        REQUIRE(file.is_open());
        return std::string(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    };
    const auto stock=read(keys);
    auto initial=direct::profile(&stock);
    REQUIRE(initial.bookmark && initial.alliance && initial.shiftFree && !initial.health);
    std::string mapped="[Hotkey]\nToggleAlliance=65\nHealthNav=113\nView2=369\n";
    auto staged=direct::profile(&mapped);
    REQUIRE(staged.health && staged.alliance && !staged.bookmark && !staged.shiftFree);
    auto conflict=stock+"\nAnother=369\n";
    REQUIRE(!direct::modifier(369,direct::view2,direct::profile(&conflict)));
    conflict=stock+"\nAnother=113\nAgain=65\n";
    auto bad=direct::profile(&conflict);
    REQUIRE(!bad.alliance && !bad.bookmark && !bad.health);
    for (auto k:{initial,direct::profile(nullptr),staged,bad})
        for(unsigned key:{0u,65u,113u,369u,625u,1137u,2161u,2417u})
            for(unsigned table:{0u,direct::view2,direct::healthNav,0x7EB964u}) {
                const bool v=table==direct::view2 && k.bookmark,h=table==direct::healthNav && k.health;
                REQUIRE(direct::choose(key,table,k)==(key==113 && (v||h)));
                REQUIRE(direct::modifier(key,table,k)==(key==369 ? (v?0x55DFD3u:h?0x55DF89u:0u):0u));
            }
    const auto sample=read(room);
    REQUIRE(direct::select(sample,true)==2 && !direct::select(sample,false));
    using namespace std::filesystem;
    const auto base=absolute(path(dirs));
    for(const auto* name:{"missing","both","other","legacy","renamed","private","solo"}){
        bool online=false;
        bool ok=direct::stockModules(base/name,online);
        const std::string id=name;
        REQUIRE(ok==(id=="private"||id=="solo"));
        if (ok) REQUIRE(online==(id=="private"));
    }
    std::puts("OK: Beta 4, real stock profile, 128 command combinations, previous 2-human room, 7 directory layouts");
}
int main(int argc,char** argv) {
    if (argc==5 && std::string(argv[1])=="--direct") {directCases(argv[2],argv[3],argv[4]);return 0;}
    if (argc==4 && std::string(argv[1])=="--beta3") {partyCases(argv[2],argv[3]);return 0;}
    if (argc==2 && std::string(argv[1])=="--engagement-groups") {
        bool v{},selectable{},naval{},deploy{},balloon{},air{};
        while(std::cin>>v>>selectable>>naval>>deploy>>balloon>>air)
            std::cout<<static_cast<unsigned>(engagement::group(v,selectable,naval,deploy,balloon,air,air))<<'\n';
        return std::cin.eof()?0:1;
    }
    if (argc==4 && std::string(argv[1])=="--beta") {betaCases(argv[2],argv[3]);return 0;}
    if (argc==2 && std::string(argv[1])=="--special-types") {
        std::string id;
        while (std::cin>>id) std::cout<<static_cast<unsigned>(special::identify(id))<<'\n';
        return std::cin.eof()?0:1;
    }
    if (argc==3 && (std::string(argv[1])=="--check-c2-install" ||
                    std::string(argv[1])=="--check-c2-room")) {
        auto read=[&](const char* file) {
            std::ifstream input(std::string(argv[2])+"/"+file,std::ios::binary);
            REQUIRE(input.is_open());
            return std::string(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
        };
        const auto consent=read("MO-F2A-Duo-C2.ini"), keys=read("KeyboardMD.ini");
        duo::Fields a;
        REQUIRE(duo::read(consent,a));
        if (std::string(argv[1])=="--check-c2-room") {
            const auto room=read("spawn.ini");
            duo::Fields fields;
            REQUIRE(duo::read(room,fields));
            const bool original=duo::permittedC2(room,consent,keys);
            std::printf("C2 actual room: %s\n",original?"accepted":"rejected");
            if (original) return 0;
            auto fold=[](std::string value) {
                for(auto& ch:value) if(ch>='A' && ch<='Z') ch=char(ch+('a'-'A'));
                return value;
            };
            const auto oldName=a["Duo.Friend"],actual=fields["Other1.Name"];
            if (!oldName.empty() && oldName!=actual && fold(oldName)==fold(actual)) {
                const std::string key="\nFriend=";
                auto adjusted=consent;
                const auto index=adjusted.find(key+oldName);
                REQUIRE(index!=std::string::npos);
                adjusted.replace(index+key.size(),oldName.size(),actual);
                std::printf("Friend ASCII case only (in memory): %s\n",
                            duo::permittedC2(room,adjusted,keys)?"accepted":"rejected");
            }
            return 2;
        }
        for (int n=0;n<=7;++n) {
            const auto room="[Settings]\nName="+a["Duo.Me"]+"\nPlayerCount=2\nAIPlayers="+
                std::to_string(n)+"\nProtocol=2\nScenario=spawnmap.ini\nUIGameMode=常规作战\n"
                "IsSpectator=False\nGameID=1\n[Tunnel]\nIp=example.invalid\nPort=1\n"
                "[Other1]\nName="+a["Duo.Friend"]+"\nIsSpectator=False\n";
            REQUIRE(duo::permittedC2(room,consent,keys)==(n<=6));
        }
        std::puts("OK: C2 installed profile and keys, synthetic rooms 0..6 accepted, 7 rejected");
        return 0;
    }
    if (argc==2 && std::string(argv[1])=="--unit-roles") {
        combat::Profile p{};
        while (std::cin>>p.naval>>p.balloon>>p.aircraft>>p.close>>p.opportunity
                       >>p.scanner>>p.ammo>>p.primaryRange>>p.cellRange)
            std::cout<<static_cast<unsigned>(combat::classify(p))<<'\n';
        return std::cin.eof()?0:1;
    }
    if (argc==3 && std::string(argv[1])=="--check-room") {
        checkLastRoom(argv[2]);
        return 0;
    }
    roomCases();
    combatCases();
    specialCases();
    engagementCases();
    receiveCases();
    if (argc==2) replay(argv[1]);
    unsigned cases=0;
    for (Word n : {1u,20u,21u,27u,100u,Tasks::capacity}) {
        for (Word lag : {0u,1u,Tasks::maxDelay,Tasks::maxDelay+1u}) {
            const auto a=simulate(Input::AttackMove,0x10000,n,lag);
            const auto b=simulate(Input::Move,0x40000,n,lag);
            const auto both=simulate(Input::AttackMove,0x40000,n,lag);
            REQUIRE(a==(lag<=Tasks::maxDelay ? n : 0));
            REQUIRE(!b && a==both);
            REQUIRE(simulate(Input::Preview,0x40000,n,lag)==b);
            if (lag==0 && n==27) std::printf("OK: Win32 x86, local A=%u, move only=%u, mirrored A=%u\n",a,b,both);
            ++cases;
        }
    }
    std::printf("OK: Win32 x86, %u scenarios, local task activation only, no network\n",cases);
}
