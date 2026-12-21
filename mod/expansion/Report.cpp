#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "Report.hpp"
#include "Runtime.hpp"
#include "Scanner.hpp"
#include "EntitySpawn.hpp"
#include "../fun/Hints.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

namespace expansion {
namespace {
using Handle = vise::NativeHandle;
using Point = vise::Vec3;
using UI = vise_gameui_api_v1;
using Host = vise::Host;
using Time = uint32_t;

// Story 1.0.2.1, VISE script thread. A handle occupies two native cells.
constexpr uint64_t Exists = 0xD1F0E9882BD42914, Model = 0x6DEF2C9A2589560C;
constexpr uint64_t Position = 0x6C660BB25792A0F9, GameTimer = 0x582C0998B0981713;
constexpr uint64_t Dead = 0x18AFB44582A4E077, Human = 0x566D8862467FF9E2;
constexpr uint64_t Player = 0x73934974EDACB3CB, Mission = 0xB24B442EEC7E6F09;
constexpr uint64_t Cuffed = 0x436EF97A8B1AA64C;
constexpr uint64_t Release = 0xE9D4698BB68E2D07;

struct Call : vise::NativeCall {
    bool ok = false;
    void put(Handle h) { push_handle(h); }
    void put(Point p) { push_vec3(p); }
    void put(int value) { push_i32(value); }
    void put(uint32_t value) { push_u32(value); }
    void put(uint64_t value) { push_u64(value); }
    void put(float value) { push_f32(value); }
    void put(bool value) { push_bool(value); }
    template<typename... Args> Call(Host host, uint64_t hash, Args... args) {
        (put(args), ...);
        ok = host.invoke_native(hash, *this) == VISE_OK;
    }
    bool yes() const { return ok && ctx.return_count && return_bool(); }
};

template<typename... Args> bool test(Host h, uint64_t key, Args... args) { return Call(h,key,args...).yes(); }
bool exists(Host h, Handle e) { return e.valid() && test(h,Exists,e); }
bool alive(Host h, Handle e) { return exists(h,e) && !test(h,Dead,e); }
bool position(Host h, Handle e, Point& p) {
    if (!exists(h,e)) return false;
    Call c(h,Position,e,false);
    if (!c.ok || c.ctx.return_count < 2) return false;
    p = c.return_vec3();
    return std::isfinite(p.x+p.y+p.z);
}
float distance(Point a, Point b) {
    const auto x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
    return std::sqrt(x*x+y*y+z*z);
}
void release(Host h, Handle e) {
    if (!exists(h,e)) return;
    alignas(16) Handle ref=e;
    Call(h,Release,reinterpret_cast<uintptr_t>(&ref));
}
bool eligible(Host h, Handle target, Handle player) {
    return target != player && alive(h,target) && test(h,Human,target) &&
        !test(h,Player,target) && !test(h,Cuffed,target) && storyCharacter(target)==0;
}

uint64_t icon(const UI& ui) {
    constexpr int side=96, n=4;
    std::array<unsigned char,side*side*4> pixels{};
    for (int j=0;j<side;++j) for (int i=0;i<side;++i) {
        int mark=0, mask=0;
        for (int v=0;v<n;++v) for (int u=0;u<n;++u) {
            const float x=std::abs(i+(u+.5f)/n-48), y=j+(v+.5f)/n-48, ay=std::abs(y);
            const auto corner=[](float dx,float dy){return std::hypot(std::max(dx,0.f),std::max(dy,0.f));};
            if (std::hypot(x,ay)>48) continue;
            ++mask;
            const bool frame=(x>16 && ay>16 && corner(x-23,ay-23)<=9 && corner(x-23,ay-23)>=3.6f);
            const bool bust=std::hypot(x,y+9)<10.3f || (y<19 && std::hypot(x,(y-19)*1.25f)<18);
            if (frame || bust) ++mark;
        }
        const int idx=(j*side+i)*4;
        const float k=mask ? float(mark)/mask : 0.f;
        const float t=(j+i*.38f)/132.f;
        pixels[idx]=uint8_t(16*(1-k)+245*k);
        pixels[idx+1]=uint8_t((170-111*t)*(1-k)+252*k);
        pixels[idx+2]=uint8_t((191-59*t)*(1-k)+255*k);
        pixels[idx+3]=uint8_t(mask*255/(n*n));
    }
    uint64_t key=0;
    return ui.picture_rgba(ui.ctx,"doorbreach_report_icon",side,side,pixels.data(),pixels.size(),&key)==VISE_OK ? key : 0;
}

struct Phone {
    uint64_t picture=0;
    uint32_t app=0, hint=0;
    Time registered=0, opened=0, seen=0, sampled=0, since=0, hinted=0;
    bool active=false, camera=false, prior=false;
    Handle aim{}, held{}, ready{};
    const char* message=nullptr;

    void dismiss(const UI& ui) {
        funkeys::person.clear();
        if (hint && ui.notice_cancel) ui.notice_cancel(ui.ctx,hint);
        hint=0;
        message=nullptr;
    }
    void tip(const UI& ui, Time now, const char* text) {
        if (text==message && now-hinted<5200) return;
        dismiss(ui);
        hinted=now;
        message=text;
        if (ui.notice_show) ui.notice_show(ui.ctx,VISE_GAMEUI_NOTICE_TIP,"",text,0,6,nullptr,0,&hint);
    }
    void announce(const UI& ui, const char* title, const char* detail) {
        dismiss(ui);
        uint32_t id=0;
        if (ui.notice_show) ui.notice_show(ui.ctx,VISE_GAMEUI_NOTICE_TOAST,title,detail,picture,5,nullptr,0,&id);
    }
    void leave(const UI& ui) {
        active=camera=false;
        aim=held=ready={};
        sampled=0;
        dismiss(ui);
    }
    void remove(const UI& ui) {
        leave(ui);
        if (app && ui.phone_app_remove && ui.phone_app_remove(ui.ctx,app)==VISE_OK) app=0;
        if (!app && picture && ui.picture_release && ui.picture_release(ui.ctx,picture)==VISE_OK) picture=0;
    }
    void poll(Host host, const UI& ui, Time now) {
        if (ui.size<offsetof(UI,phone_app_add_clone)+sizeof(ui.phone_app_add_clone) ||
            !ui.phone_app_add_clone || !ui.picture_rgba || !ui.phone_app_poll) return;
        if (!app && now-registered>2200) {
            registered=now;
            if (!picture) picture=icon(ui);
            if (!picture) return;
            auto status=ui.phone_app_add_clone(ui.ctx,"doorbreach_report","Report",picture,ScannerTile,&app);
            if (status!=VISE_OK && status!=VISE_ERR_UNAVAILABLE) app=0;
            char line[120];
            std::snprintf(line,sizeof(line),"Report: tile %x registered, status %d",app,int(status));
            host.log(VISE_LOG_INFO,line);
        }
        uint32_t launch=0;
        if (!app || ui.phone_app_poll(ui.ctx,app,&launch)!=VISE_OK || launch!=app) return;
        host.log(VISE_LOG_INFO,"Report: opened from phone");
        leave(ui);
        active=true;
        opened=now;
        prior=(GetAsyncKeyState('P')&0x8000)!=0;
    }

    Handle scan(Host host, const UI& ui, Handle player, bool busy, Time now) {
        if (!active) return {};
        const auto key=[](int k){return (GetAsyncKeyState(k)&0x8000)!=0;};
        const bool send=key(funkeys::report), pressed=send && !prior;
        prior=send;
        DWORD pid=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        if (pid!=GetCurrentProcessId() || key(VK_BACK) || key('R') || key(VK_ESCAPE) || !player.valid()) {
            leave(ui);
            return {};
        }
        if (!scannerCameraActive(host,player)) {
            if (camera ? now-seen>500 : now-opened>6000) leave(ui);
            aim=held=ready={};
            dismiss(ui);
            return {};
        }
        if (!camera) host.log(VISE_LOG_INFO,"Report: WAiNK scanner active");
        camera=true;
        seen=now;
        if (busy) {
            tip(ui,now,"Report in progress. Wait for the patrol to finish.");
            return {};
        }
        if (now-sampled<65 && !pressed) return {};
        sampled=now;
        const auto hit=scannerPed(host,player);
        if (hit!=aim) {
            aim=hit;
            held=ready={};
            if (hit.valid()) host.log(VISE_LOG_INFO,eligible(host,hit,player) ? "Report: civilian in view" : "Report: protected target");
        }
        if (!eligible(host,aim,player)) {
            held=ready={};
            if (pressed) { announce(ui,"Report","Report failed. Keep the person centered."); return {}; }
            tip(ui,now,aim.valid() ? "Report unavailable for this person." :
                "Aim at a person. Hold Q to scan, then press P to report.");
            return {};
        }
        if (key('Q') || key(VK_XBUTTON2)) {
            if (held!=aim) { held=aim; since=now; }
            if (now-since>=800 && ready!=aim) {
                ready=aim;
                host.log(VISE_LOG_INFO,"Report: subject scanned");
            }
        } else held={};
        if (ready!=aim) {
            tip(ui,now,pressed?"Scan incomplete. Hold Q before reporting.":"Hold Q to scan this person.");
            return {};
        }
        if (hint || message) dismiss(ui);
        funkeys::person.show();
        if (!pressed) return {};
        const auto result=ready;
        leave(ui);
        return result;
    }
} phone;

// Calls use game-native tasks. Only the two units created by this incident are owned.
constexpr uint64_t Node=0x34DBCCABDC3002B3, SetPreset=0x6641A3E95C5A9BCF, Visible=0x37B27ED0E86B4B03;
constexpr uint64_t Seat=0x8F49AC9944BF22DD, SeatFree=0x355B131B1FAD3E4E, PutInside=0x61E3F9C208A4F29D;
constexpr uint64_t Siren=0xBF8DB1700AE93DC1, Speed=0x5ACC207E04945AEF, InCar=0xE2DA35F466854298;
constexpr uint64_t DriveTo=0x9A6288581D5D55D0, Wander=0x62CC82FFB7FEBD6A, Brake=0x4CC61ED63BD62311;
constexpr uint64_t Leave=0xC090DDB8AFB2AB20, Enter=0xB92F63573DF1AF55, Approach=0x14F2E77D95F8EDBA;
constexpr uint64_t HandsUp=0x865806EF0D154CE6, Arrest=0xE87A8D4E0C465875, Cuff=0x2A9ABD0520E5074A;
constexpr uint64_t Combat=0xF8453B7B0E991B7B, Fleeing=0xC7E07B7D44331FF4, Fighting=0x9959D871B7A60E03;
constexpr uint64_t Running=0xE890D75D3AD79003, Sprint=0xD3F03E97A81BA832, Shooting=0x32F80E5ECB9E97D7;
constexpr uint64_t Clear=0xE9500D321E10C3ED, Block=0x9268240B607556B2, KeepTask=0xF043FD1068E2C789;
constexpr uint64_t Buffalo=0x006FB8715D528CAE, MalePatrol=0x48FA43A3052A9F80, FemalePatrol=0x36CB5213A45139F9;
constexpr uint32_t PatrolTrim=0x845C4327, RoadRules=786603;
constexpr uint64_t Stanier=0xBF0A70C52349C98F, VehicleChase=0xFC9C4CACC3F7571C;
constexpr uint64_t AllowSiren=0x313396396BBC68B5, CarLock=0xF8A2AA2669087595;
constexpr uint32_t StanierTrim=0x8BDE041C;
constexpr uint64_t Claim=0xF7D1A79123E63D77;
constexpr uint64_t Arrestable=0x3F4D07D3293F5738, Ragdoll=0xA7E3A4AAB81B1688;
constexpr uint64_t Flee=0x9202831602BAE8A5, Face=0xEEACAC53A52DC2BF;
constexpr uint64_t OpenDoor=0x5B775F9D69A86E56, DoorAngle=0x098A5D55219FEBD4, ShutDoor=0xE02F15F695C3DB46;
constexpr uint64_t EnteringCar=0xA8DDB87144F9D4D4, Offset=0x4F1ED7B7E7660CD7;
constexpr uint64_t WalkRelative=0x1FBF2ED19E1C9F48, Speaking=0x56C92433B5671DD7, Say=0xD72BDB9D71FB0122;
void say(Host h, Handle speaker, Handle listener, uint32_t context) {
    if (Call(h,Speaking,speaker).return_u32()) return;
    alignas(16) std::array<uint64_t,12> request{0,0,context,0xA7D938A5FFFFFFFFull,0x400000000ull,2,0,0,0x0001010100000002ull};
    std::memcpy(reinterpret_cast<unsigned char*>(request.data())+0x2c,&listener,sizeof(listener));
    Call(h,Say,speaker,reinterpret_cast<uintptr_t>(request.data()));
}

bool seated(Host h, Handle ped) { return test(h,InCar,ped,false,false,false); }
bool inSeat(Host h, Handle ped, Handle car, int seat) {
    if (!exists(h,car) || !exists(h,ped)) return false;
    const auto c=Call(h,Seat,car,seat);
    return c.ok && c.ctx.return_count>=2 && c.return_handle()==ped;
}

bool road(Host h, Point query, Point& spot, float& angle) {
    alignas(16) float out[4]{}, heading[4]{};
    if (!test(h,Node,query,reinterpret_cast<uintptr_t>(out),reinterpret_cast<uintptr_t>(heading),1,3.f,false)) return false;
    spot={out[0],out[1],out[2]+.45f};
    angle=heading[0];
    return std::isfinite(spot.x+spot.y+spot.z+angle) && std::abs(spot.z-query.z)<8 && distance(spot,query)<48;
}

struct Unit {
    Handle car{},cop{};
    Point start{};
    float heading=0;
    Time lastTask=0, stopped=0;
    bool exiting=false, away=false, called=false, returning=false;
    bool valid(Host h) const { return alive(h,car) && alive(h,cop); }
    void reset(Host h) {
        if (exists(h,car)) Call(h,Siren,car,false);
        if (alive(h,cop)) {
            Call(h,Block,cop,false);
            if (!away) Call(h,Clear,cop,true,false);
        }
        release(h,cop);
        release(h,car);
        *this={};
    }
};

enum class Phase { Idle, Dispatch, EnRoute, Contact, Arresting, Escort, Open, Board, Close, Return };

struct Incident {
    EntitySpawn factory;
    Unit units[2]{};
    Handle target{}, owner{};
    Point origin{}, last{}, exitPoint{};
    uint64_t model=0;
    Phase phase=Phase::Idle;
    Time started=0, entered=0, sample=0, order=0, spawnTime=0;
    int seat=1;
    unsigned arrestTries=0, doorTries=0;
    bool reacted=false, escape=false, interrupted=false, arrestSeen=false, cuffRequested=false;
    Time escortProgress=0;
    float nearestDoor=1.e6f;
    Time recoverySince=0, nextLine=0, fledAt=0;
    int lastHealth=-1;
    int slot=0, planned=0, lead=-1, search=0, retries=0;
    bool detained=false, controlled=false, claimed=false, fleeing=false, hostile=false, transporting=false;

    bool active() const { return phase!=Phase::Idle || factory.pending(); }
    void change(Host host, Phase next, Time now, const char* text) {
        entered=now;
        phase=next;
        order=0;
        host.log(VISE_LOG_INFO,text);
    }
    bool same(Host h) const {
        return exists(h,target) && Call(h,Model,target).return_u64()==model && !test(h,Player,target);
    }
    void freeSubject(Host h, bool cancel) {
        if (same(h)) {
            if (alive(h,target)) {
                if (detained || (controlled && test(h,Cuffed,target))) Call(h,Cuff,target,false,false);
                if (controlled && cancel) Call(h,Clear,target,true,false);
            }
            if (claimed) release(h,target);
        }
        target={};
        claimed=detained=controlled=false;
    }
    void clear(Host h, bool cancel=true) {
        freeSubject(h,cancel);
        for (auto& u:units) u.reset(h);
        phase=Phase::Idle;
        owner={};
        transporting=fleeing=hostile=false;
        slot=planned=search=retries=0;
        lead=-1;
        sample=spawnTime=recoverySince=nextLine=fledAt=0;
        lastHealth=-1;
        reacted=escape=interrupted=arrestSeen=cuffRequested=false;
        escortProgress=0; nearestDoor=1.e6f;
        arrestTries=doorTries=0;
        seat=1;
    }
    void cancel(Host h, Time wall) {
        if (phase!=Phase::Idle) clear(h);
        SpawnResult result{};
        if (factory.pending() && factory.tick(h,wall,false,result)) release(h,result.entity);
    }

    bool plan(Host h, Point center, Point observer, Unit& u, int index) {
        // Sample actual road nodes in concentric rings, including narrow streets.
        constexpr float radii[]{49,40,66,84,108,127};
        for (int i=0;i<88;i++) {
            const float angle=(i%16)*.3926991f+index*2.7f+search*.39f;
            const float radius=radii[i/16];
            Point at{};
            float heading=0;
            if (!road(h,{center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z},at,heading)) continue;
            const float d=distance(center,at);
            const float toward=std::sin(heading)*(at.x-center.x)-std::cos(heading)*(at.y-center.y);
            if (toward<0) heading+=3.14159265f;
            if ((i<24 && std::abs(toward)<.64f*d) || d<36 || d>133 || distance(observer,at)<27 ||
                (index && distance(at,units[0].start)<14) || !EntitySpawn::parkingClear(h,at,5.f)) continue;
            u.start=at;
            u.heading=heading;
            return true;
        }
        return false;
    }
    void begin(Host h, const UI& ui, Handle player, Handle subject, Time now) {
        Point observer{};
        if (active() || !eligible(h,subject,player) || !position(h,subject,origin) || !position(h,player,observer)) {
            phone.announce(ui,"Report unavailable","Unable to confirm this person.");
            return;
        }
        if (!plan(h,origin,observer,units[0],0)) {
            phone.announce(ui,"Report declined","No clear road nearby. Try closer to a street.");
            return;
        }
        planned=plan(h,origin,observer,units[1],1)?2:1;
        owner=player;
        last=origin;
        target=subject;
        model=Call(h,Model,target).return_u64();
        static std::mt19937 rng(GetTickCount() ^ GetCurrentProcessId());
        escape=std::bernoulli_distribution(0.5)(rng);
        started=now;
        change(h,Phase::Dispatch,now,"Report: request accepted");
        phone.announce(ui,"Report","Report received. Press R to put the phone away.");
    }

    void ready(Host h, const UI& ui, Time now) {
        int count=0;
        for (auto& u:units) {
            if (!u.valid(h) || !inSeat(h,u.cop,u.car,-1)) { u.reset(h); continue; }
            Call(h,AllowSiren,u.car,true);
            Call(h,Siren,u.car,true);
            ++count;
        }
        if (!count) {
            phone.announce(ui,"Dispatch failed","No units available. Try again near a road.");
            clear(h);
            return;
        }
        change(h,Phase::EnRoute,now,"Report: responding");
        phone.announce(ui,"Dispatch",count==2?"Two patrol cars en route.":"One patrol car en route.");
    }

    void dispatch(Host h, const UI& ui, Time now, Time wall) {
        if (slot>=planned) { ready(h,ui,now); return; }
        auto& u=units[slot];
        if (factory.pending()) {
            SpawnResult r{};
            if (!factory.tick(h,wall,true,r)) return;
            if (r.error || !EntitySpawn::matches(h,r.entity,r.request)) {
                h.log(VISE_LOG_INFO,r.error?r.error:"Report: creation failed");
                release(h,r.entity);
                if (++retries>1) { u.reset(h); ++slot; retries=0; }
                return;
            }
            retries=0;
            Call(h,Visible,r.entity,true);
            if (r.request.kind==EntityKind::Vehicle) {
                u.car=r.entity;
                // Allow the new vehicle to finish streaming before applying the police kit.
                Call(h,Claim,u.car,true,false);
                spawnTime=now;
                h.log(VISE_LOG_INFO,"Report: cruiser created");
            } else {
                u.cop=r.entity;
                Call(h,Block,u.cop,true);
                Call(h,0xF86A1FE660886B8Cull,u.cop,13,true); // CanArrest on the officer.
                if (test(h,SeatFree,u.car,-1)) Call(h,PutInside,u.cop,u.car,-1);
                spawnTime=now;
                h.log(VISE_LOG_INFO,"Report: officer created");
            }
            return;
        }
        if (now-started>63000) { ready(h,ui,now); return; }
        if (now-started<3500 || (spawnTime && now-spawnTime<550)) return;
        if (!u.car.valid()) {
            if (!EntitySpawn::parkingClear(h,u.start,5.f)) {
                Point observer{};
                ++search;
                if (search>4 || !position(h,owner,observer) || !plan(h,last,observer,u,slot)) ++slot;
                return;
            }
            if (!factory.queue(h,{EntityKind::Vehicle,slot?Stanier:Buffalo,u.start,u.heading,5.f},wall)) ++slot;
        } else if (!u.cop.valid()) {
            Point at{};
            if (!position(h,u.car,at)) { u.reset(h); ++slot; return; }
            if (!Call(h,SetPreset,u.car,slot?StanierTrim:PatrolTrim).ok) {
                u.reset(h); ++slot; return;
            }
            Call(h,CarLock,u.car,1);
            at.x-=1.7f*std::cos(u.heading);
            at.y-=1.7f*std::sin(u.heading);
            at.z+=.6f;
            if (!factory.queue(h,{EntityKind::Ped,slot?FemalePatrol:MalePatrol,at,u.heading},wall)) {
                u.reset(h);
                ++slot;
            }
        } else if (inSeat(h,u.cop,u.car,-1)) {
            h.log(VISE_LOG_INFO,"Report: driver confirmed");
            ++slot;
        } else if (now-spawnTime>3200 || !u.valid(h)) {
            h.log(VISE_LOG_INFO,"Report: driver unavailable");
            u.reset(h);
            ++slot;
        } else if (test(h,SeatFree,u.car,-1)) Call(h,PutInside,u.cop,u.car,-1);
    }

    void returnToCars(Host h, const UI& ui, Time now, bool booked, const char* text) {
        transporting=booked;
        if (!booked) freeSubject(h,true);
        exitPoint=last;
        for (auto& u:units) {
            if (!u.valid(h)) continue;
            Call(h,Siren,u.car,false);
            u.lastTask=0;
            if (inSeat(h,u.cop,u.car,-1)) Call(h,Brake,u.cop,u.car,27,2400);
        }
        change(h,Phase::Return,now,booked?"Report: rear passenger verified":"Report: standing down");
        phone.announce(ui,"Dispatch",text);
    }

    void arrive(Host h, Time now, Unit& u, float gap, bool pursuit, bool movingCar) {
        const auto age=now-u.lastTask;
        if (inSeat(h,u.cop,u.car,-1)) {
            if (u.returning) {
                u.returning=false;
                u.lastTask=u.stopped=0;
                u.called=u.exiting=false;
                Call(h,Siren,u.car,true);
                h.log(VISE_LOG_INFO,"Report: pursuit resumed");
            }
            if (movingCar) {
                if (!u.called || age>14000) {
                    Call(h,VehicleChase,u.cop,target,0);
                    u.lastTask=now;
                    u.called=true;
                    u.stopped=0;
                }
                return;
            }
            if (u.called) { u.called=false; u.lastTask=0; }
            if (u.exiting || (u.stopped && gap<42) || gap<(pursuit?16:23) || (gap<40 && now-entered>15000 && !pursuit) ||
                (!pursuit && gap<105 && now-entered>30000 && Call(h,Speed,u.car).return_f32()<2.f)) {
                if (!u.stopped || (!u.exiting && now-u.stopped>2850)) {
                    Call(h,Brake,u.cop,u.car,27,2600);
                    u.stopped=now;
                }
                if (now-u.stopped>650 && Call(h,Speed,u.car).return_f32()<1.7f && (!u.exiting || age>3800)) {
                    Call(h,Siren,u.car,false);
                    Call(h,Leave,u.cop,0,0);
                    u.lastTask=now;
                    u.exiting=true;
                }
            } else if (!u.lastTask || age>9500 || u.stopped) {
                u.stopped=0;
                u.exiting=false;
                Point drop=last;
                float hd=0;
                Point stop{};
                if (road(h,last,stop,hd)) drop=stop;
                Call(h,DriveTo,u.cop,u.car,drop,10.f,0,Call(h,Model,u.car).return_u64(),int(RoadRules),4.f,1.f);
                u.lastTask=now;
            }
        } else if (!seated(h,u.cop)) {
            if (u.exiting) { u.lastTask=0; u.exiting=false; }
            if ((pursuit && gap>47) || (movingCar && gap>18)) {
                if (!u.returning || age>13000) {
                    if (test(h,SeatFree,u.car,-1)) Call(h,Enter,u.cop,u.car,18000,-1,2.f,0);
                    u.returning=true;
                    u.lastTask=now;
                }
                return;
            }
            if (u.returning) { u.returning=false; u.lastTask=0; }
            if (!u.lastTask || age>4200 || (hostile && !u.called)) {
                if (hostile) {
                    Call(h,Combat,u.cop,target,0u,16,0,0);
                    u.called=true;
                } else {
                    if (u.called) { Call(h,Clear,u.cop,true,false); u.called=false; }
                    if (gap>1.8f) Call(h,Approach,u.cop,target,9000,1.3f,2.f);
                }
                u.lastTask=now;
            }
        }
    }

    void contact(Host h, const UI& ui, Time now) {
        const bool running=test(h,Fleeing,target) || test(h,Sprint,target) || test(h,Running,target);
        const bool movingCar=seated(h,target) && Call(h,Speed,target).return_f32()>2.f;
        bool resisting=test(h,Shooting,target);
        for (auto& u:units) if (u.valid(h) && test(h,Fighting,target,u.cop)) resisting=true;
        if ((running || resisting || movingCar) && !fleeing) {
            h.log(VISE_LOG_INFO,"Report: pursuit");
            phone.announce(ui,"Pursuit","Officers are pursuing the suspect.");
            fleeing=true;
        }
        if (!hostile && resisting) h.log(VISE_LOG_INFO,"Report: resistance");
        hostile=resisting;
        int closest=-1;
        float best=10000;
        for (int i=0;i<2;++i) {
            auto& u=units[i];
            Point p{};
            if (!u.valid(h) || !position(h,u.cop,p)) continue;
            const float gap=distance(last,p);
            arrive(h,now,u,gap,running || resisting,movingCar);
            if (!seated(h,u.cop) && gap<best) { best=gap; closest=i; }
        }
        if (closest<0 || best>8 || resisting || movingCar || test(h,Ragdoll,target)) return;
        if (fledAt && now-fledAt<6500) return;
        if (running && best>1.95f && (reacted || !escape)) return;
        auto& cop=units[closest];
        if (phase==Phase::EnRoute) {
            lead=closest;
            if (seated(h,target)) {
                if (!nextLine || now-nextLine>5000) { Call(h,Leave,target,0,0); nextLine=now; }
                return;
            }
            change(h,Phase::Contact,now,"Report: officer on scene");
            if (!test(h,Mission,target)) {
                Call(h,Claim,target,true,false);
                claimed=test(h,Mission,target);
            }
            controlled=true;
            Call(h,Arrestable,target,true);
            if (escape && !reacted) {
                fledAt=now;
                reacted=true;
                say(h,target,cop.cop,0x7544FF0Bu);
                Call(h,Flee,target,cop.cop,0,uint64_t{0});
                fleeing=true;
                change(h,Phase::EnRoute,now,"Report: subject chose to flee");
                phone.announce(ui,"Dispatch","Suspect running. Patrol in pursuit.");
                return;
            }
            reacted=true;
            nextLine=now+1800;
            Call(h,HandsUp,target,18000,cop.cop,-1,0);
            phone.announce(ui,"Dispatch","Officers have reached the suspect.");
            say(h,cop.cop,target,0x5FD879A6u); // cop_give_up, if present in this voice bank
        } else if (nextLine && now>=nextLine) {
            nextLine=0;
            say(h,target,cop.cop,0x080AD4EDu); // generic_shocked
            if (!seated(h,target)) Call(h,HandsUp,target,16000,cop.cop,-1,0);
        } else if (best<=2.2f && now-entered>3600 && !seated(h,target)) {
            lead=closest;
            ++arrestTries;
            arrestSeen=cuffRequested=false;
            Call(h,Arrest,cop.cop,target);
            change(h,Phase::Arresting,now,"Report: arrest task issued");
        }
    }

    void escort(Host h, const UI& ui, Time now) {
        auto& unit=units[lead];
        Point officer{},car{};
        auto driver=Call(h,Seat,unit.car,-1);
        bool taken=driver.ok && driver.ctx.return_count>=2 && exists(h,driver.return_handle()) && driver.return_handle()!=unit.cop;
        if (!unit.valid(h) || taken || !position(h,unit.cop,officer) || !position(h,unit.car,car)) {
            auto& partner=units[1-lead];
            if (partner.valid(h) && (test(h,SeatFree,partner.car,-1) || inSeat(h,partner.cop,partner.car,-1))) {
                lead=1-lead; doorTries=0;
                if (seated(h,partner.cop)) Call(h,Leave,partner.cop,0,0);
                change(h,test(h,Cuffed,target)?Phase::Escort:Phase::EnRoute,now,"Report: partner taking over");
            } else returnToCars(h,ui,now,false,"Transport unavailable.");
            return;
        }
        auto health=Call(h,0x158C3F087DC97878ull,target);
        int hp=health.ok && health.ctx.return_count?health.return_i32():-1;
        bool hurt=hp>=0 && lastHealth>=0 && hp<lastHealth;
        if (hp>=0) lastHealth=hp;
        if (hurt || test(h,Ragdoll,target) || test(h,Ragdoll,unit.cop)) {
            if (!interrupted) {
                h.log(VISE_LOG_INFO,"Report: impact interrupted custody animation");
                if (!seated(h,target)) Call(h,Clear,target,true,false);
                if (!seated(h,unit.cop)) Call(h,Face,unit.cop,target,1000,0.f,.2f,0.f);
            }
            interrupted=true;
            recoverySince=now;
            return;
        }
        if (interrupted) {
            if (now-recoverySince<1200) return;
            interrupted=false;
            detained=test(h,Cuffed,target);
            change(h,detained?Phase::Escort:Phase::EnRoute,now,"Report: recovering after impact");
            return;
        }
        if (phase==Phase::Arresting) {
            if (distance(last,officer)>4.5f || test(h,Shooting,target)) {
                change(h,Phase::EnRoute,now,"Report: arrest interrupted");
                return;
            }
            bool paired=test(h,0x2AD242DA563387A9ull,unit.cop);
            if (paired && !arrestSeen) h.log(VISE_LOG_INFO,"Report: officer in native arrest task");
            arrestSeen|=paired;
            if (!test(h,Cuffed,target)) {
                if (arrestSeen && !paired && !cuffRequested && distance(last,officer)<2.2f) {
                    Call(h,0x69182E8B867EFC85ull,target);
                    cuffRequested=true;
                    h.log(VISE_LOG_INFO,"Report: paired arrest ended; awaiting cuff confirmation");
                    return;
                }
                if (now-entered<(paired?22000u:14000u)) return;
                if (arrestTries<2) change(h,Phase::EnRoute,now,"Report: repositioning for paired arrest");
                else returnToCars(h,ui,now,false,"Officers could not take the suspect into custody.");
                return;
            }
            detained=true;
            doorTries=0;
            change(h,Phase::Escort,now,"Report: native arrest confirmed");
        }
        const bool aboard=inSeat(h,target,unit.car,seat);
        const int door=seat+1;
        const Point side{seat==1?-1.35f:1.35f,-.65f,0.f};
        const auto doorPos=Call(h,Offset,unit.car,side).return_vec3();
        const float officerGap=distance(officer,doorPos), subjectGap=distance(last,doorPos);
        auto angle=[&](){
            auto result=Call(h,DoorAngle,unit.car,door);
            return result.ok && result.ctx.return_count?result.return_f32():-1.f;
        };
        if (aboard && phase!=Phase::Close) change(h,Phase::Close,now,"Report: subject seated; closing rear door");
        if (phase==Phase::Close) {
            if (!aboard) { change(h,Phase::Escort,now,"Report: subject left transport"); return; }
            if (officerGap>2.7f) {
                if (!order || now-order>5000) { Call(h,WalkRelative,unit.cop,unit.car,side,1.3f,4500,0); order=now; }
            } else if (const float open=angle(); open>=0.f && open<=.06f) {
                returnToCars(h,ui,now,true,"Suspect in custody. Transport leaving.");
            } else if (!order || now-order>2200) {
                Call(h,ShutDoor,unit.car,door,false);
                order=now;
            }
            return;
        }
        if (!test(h,SeatFree,unit.car,seat) && !test(h,EnteringCar,target)) {
            if (test(h,SeatFree,unit.car,3-seat)) {
                seat=3-seat;
                change(h,Phase::Escort,now,"Report: switching to free rear seat");
            } else returnToCars(h,ui,now,false,"Rear seats unavailable. Patrol standing down.");
            return;
        }
        if (phase==Phase::Escort) {
            if (seated(h,unit.cop)) {
                if (!order || now-order>5000) { Call(h,Leave,unit.cop,0,0); order=now; }
                return;
            }
            float remaining=std::max(officerGap,subjectGap);
            if (!escortProgress || remaining+.7f<nearestDoor) {
                nearestDoor=remaining; escortProgress=now;
            } else if (now-escortProgress>11500 && doorTries<3 && test(h,SeatFree,unit.car,3-seat)) {
                ++doorTries; seat=3-seat; order=escortProgress=0; nearestDoor=1.e6f;
                h.log(VISE_LOG_INFO,"Report: obstructed approach; trying the other rear door");
                return;
            }
            if (officerGap<2.8f && subjectGap<3.6f) {
                Call(h,OpenDoor,unit.cop,unit.car,8500,seat,1.f);
                change(h,Phase::Open,now,"Report: officer opening rear door");
            } else if (!order || now-order>5200) {
                if (distance(last,officer)>3.4f) {
                    Call(h,Approach,target,unit.cop,6700,1.3f,1.3f);
                    Call(h,Face,unit.cop,target,1800,0.f,.2f,0.f);
                } else {
                    Call(h,WalkRelative,unit.cop,unit.car,side,1.15f,7000,0);
                    Call(h,Approach,target,unit.cop,7000,1.25f,1.3f);
                }
                order=now;
            }
            return;
        }
        if (phase==Phase::Open) {
            if (angle()>.22f) {
                Call(h,Enter,target,unit.car,15000,seat,1.2f,0);
                change(h,Phase::Board,now,"Report: rear door open; subject entering");
                return;
            }
            if (now-entered<9500) return;
        } else if (phase==Phase::Board) {
            if (now-entered<16500 || (test(h,EnteringCar,target) && now-entered<24000)) return;
        }
        if (++doorTries>=4) { returnToCars(h,ui,now,false,"Transport obstructed. Patrol standing down."); return; }
        if (test(h,SeatFree,unit.car,3-seat)) seat=3-seat;
        order=escortProgress=0; nearestDoor=1.e6f;
        change(h,Phase::Escort,now,"Report: retrying rear-door approach on foot");
    }

    void depart(Host h, const UI& ui, Time now) {
        if (transporting && (!same(h) || !alive(h,target) || !units[lead].valid(h) ||
            !inSeat(h,target,units[lead].car,seat))) {
            transporting=false;
            if (same(h) && alive(h,target) && units[lead].valid(h) && test(h,Cuffed,target) &&
                !seated(h,target) && position(h,target,last) && distance(last,exitPoint)<28.f) {
                units[lead].away=false;
                Call(h,Brake,units[lead].cop,units[lead].car,27,2400);
                escortProgress=0; nearestDoor=1.e6f;
                change(h,Phase::Escort,now,"Report: transport interrupted; recovering subject");
                return;
            }
            phone.announce(ui,"Dispatch","Transport interrupted.");
            freeSubject(h,true);
        }
        int cars=0, moved=0;
        for (auto& u:units) {
            if (!u.valid(h)) continue;
            Point p{}, car{};
            if (!position(h,u.cop,p) || !position(h,u.car,car)) continue;
            ++cars;
            if (inSeat(h,u.cop,u.car,-1)) {
                if (!u.away || (now-u.lastTask>9000 && Call(h,Speed,u.car).return_f32()<.6f)) {
                    Call(h,KeepTask,u.cop,true);
                    Call(h,Wander,u.cop,u.car,14.f,RoadRules,false);
                    u.lastTask=now;
                    u.away=true;
                    h.log(VISE_LOG_INFO,"Report: patrol departing");
                }
                if (distance(car,exitPoint)>53) ++moved;
            } else if (!seated(h,u.cop) && test(h,SeatFree,u.car,-1)) {
                if (!u.lastTask || now-u.lastTask>16000) {
                    Call(h,Enter,u.cop,u.car,15000,-1,1.7f,0);
                    u.lastTask=now;
                }
            }
        }
        if (!cars || moved==cars || now-entered>90000) {
            h.log(VISE_LOG_INFO,moved && moved==cars?"Report: patrol departure confirmed":"Report: transport expired");
            clear(h,!cars || moved!=cars);
        }
    }

    void tick(Host h, const UI& ui, Handle player, Time now, Time wall) {
        if (!active()) return;
        if (owner!=player || phase==Phase::Idle) { cancel(h,wall); return; }
        if (now-sample<165 && !factory.pending()) return;
        sample=now;
        if (phase==Phase::Return) { depart(h,ui,now); return; }
        const bool valid=same(h) && position(h,target,last);
        const bool down=valid && (test(h,Dead,target) || test(h,0xA912A57F27C6BAF8,target));
        if (!valid || down || now-started>235000) {
            if (phase==Phase::Dispatch) {
                phone.announce(ui,"Dispatch","Subject no longer available.");
                cancel(h,wall);
            } else returnToCars(h,ui,now,false,down?"Suspect down. Units returning.":"Search ended. Units returning.");
            return;
        }
        if (phase==Phase::Dispatch) dispatch(h,ui,now,wall);
        else if (phase==Phase::EnRoute || phase==Phase::Contact) contact(h,ui,now);
        else escort(h,ui,now);
    }
} incident;

} // namespace

bool tickReport(Host host, const UI& ui, Handle player, bool connected, bool freeRoam, bool busy, Time now) {
    if (!connected) { phone.remove(ui); incident.cancel(host,now); return false; }
    if (!freeRoam || !player.valid()) { phone.leave(ui); incident.cancel(host,now); return false; }
    phone.poll(host,ui,now);
    if (!phone.active && !incident.active()) return false;
    const auto gameTime=Call(host,GameTimer).return_u32();
    if (busy) phone.leave(ui);
    if (const auto target=phone.scan(host,ui,player,incident.active(),now); target.valid())
        incident.begin(host,ui,player,target,gameTime);
    incident.tick(host,ui,player,gameTime,now);
    return phone.active;
}
void stopReport(Host host, const UI& ui) { phone.remove(ui); incident.cancel(host,GetTickCount()); }
} // namespace expansion
