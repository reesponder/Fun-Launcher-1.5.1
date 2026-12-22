#pragma once
#include <vise_game.hpp>
#include <vise/game_ui.hpp>
#include "CrewCast.hpp"
#include "Hints.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace story {
namespace n=vise::natives;
using Handle=vise::NativeHandle;
using Point=vise::Vec3;
using Inv=vise::game::NativeInvoker;
using UI=vise_gameui_api_v1;
using Clock=uint64_t;
inline float gap(Point a,Point b){return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z);}
inline Point offset(Point p,float heading,float forward,float right){
    p.x+=-std::sin(heading)*forward+std::cos(heading)*right;
    p.y+=std::cos(heading)*forward+std::sin(heading)*right;
    return p;
}
// Copy the SDK's borrowed script array while still in the native callback.
template<typename T,size_t N>
size_t copyResult(uintptr_t address,std::array<T,N>& out){
    if(!address)return 0;
    struct Header{uint32_t count,capacity,stride;} header{};
    __try{
        std::memcpy(&header,reinterpret_cast<void*>(address+8),sizeof(header));
        if(header.count>header.capacity||header.stride!=sizeof(T))return 0;
        header.count=std::min<uint32_t>(header.count,uint32_t(N));
        std::memcpy(out.data(),reinterpret_cast<void*>(address+40),header.count*sizeof(T));
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    return header.count;
}
struct Crew {
    static constexpr int Fee=10000;
    static constexpr uint32_t Knife=0x6B992EEEu,Smg=0x241C85A2u;
    static constexpr int Cast=8;
    static constexpr float CallRadius=65.f;
    enum class Phase {Idle, Dispatch, Scene, Collect, Pay, Warning, Return, Away, Hostile};
    
    struct Actor {
        Handle ped{},target{};
        Point origin{};
        int32_t blip{};
        Clock nextBlip{}, nextWalk{}, nextFacing{};
        bool viaEntrance{};
        size_t entranceStep{};
        Clock order{},nextEquip{},nextArmCheck{},ammoDiagnostic{};
        Clock nextFireTask{},nextClipSample{};
        alignas(16) std::array<uint32_t,4> magazine{};
        int initialClip{-1};
        Clock fallbackAt{},lastNaturalShot{},nextProjectile{},checkImpactUntil{};
        Handle impactTarget{};
        bool confirmedImpact{},usedProjectile{};
        int healthBefore{};
        bool reserveIssued{},clipLogged{};
        bool issued{},sceneReady{},combatObserved{},shotObserved{};
    };
    struct HitVictim {
        Handle ped;
        unsigned crewMask{};
    };
    struct Spawn {
        Point at{};
        Clock issued{}, next{},modelSince{};
        unsigned candidate{};
        unsigned refused{};
        int actor{};
        bool pending{},modelRequested{};
    } spawn;
    vise::Host host{nullptr}; Inv api{}; UI* ui{};
    uint64_t createPed{},give{},cash{};
    CrewCast cast;
    Handle player{};Point site{};std::array<Actor,Cast> actors{};
    Phase phase=Phase::Idle;
    uint32_t selected=Smg,item=Smg;uint64_t generation{};
    funkeys::Hint prompt{};
    std::vector<Handle> locals;
    std::vector<HitVictim> hitVictims;
    inline static unsigned nextCallNumber{};
    inline static uint64_t retiredWorld{};
    inline static std::vector<Handle> retiredActors;
    unsigned hitCall{},crewTargetPairs{};
    size_t hitCursor{};
    Clock nextHitPoll{},finishHitsAt{};
    bool hitSummaryWritten{};
    std::ofstream hitHistory;
    Clock entered{},called{},poll{},sceneStart{},nextScene{},nextObservation{},nextSceneReport{};
    Handle observed{};Point lastOutside{};bool haveOutside{},useOutside{};
    std::array<Point,48> entrancePath{};
    size_t entranceCount{};
    Clock nextApproach{}, missingSince{};
    unsigned rosterSize{}, confirmedDown{};
    bool proximityOnly{};
    inline static bool itemSetsUnavailable{};
    bool orderPrompted{};
    bool paid{};
    bool available()const{return createPed&&cash&&give;}
    bool idle()const{return phase==Phase::Idle;}
    void observe(Clock now){
        if(!idle()||now<nextObservation)return;
        nextObservation=now+650;
        auto h=current();
        if(h!=observed){observed=h;haveOutside=false;entranceCount=0;}
        if(!alive(h))return;
        auto p=pos(h);
        if(!vise::game::is_finite(p))return;
        if(api.call<int>(n::INTERIOR::GET_INTERIOR_FROM_ENTITY,h)==0){
            lastOutside=p;haveOutside=true;entranceCount=0;
        }else if(haveOutside && entranceCount<entrancePath.size()){
            auto previous=entranceCount?entrancePath[entranceCount-1]:lastOutside;
            float moved=gap(previous,p);
            if(moved>18.f){haveOutside=false;entranceCount=0;} // fast travel, scene load or elevator
            else if(moved>=1.8f)entrancePath[entranceCount++]=p;
        }
    }
    void setup(vise::Host h,UI* u){
        host=h;api=Inv(h);ui=u;
        h.resolve_native_name("VISE::_CREATE_PED",&createPed);
        h.resolve_native_name("VISE::_GIVE_ITEM_TO_PED",&give);
        h.resolve_native_name("VISE::_ADD_CASH",&cash);
    }
    void notice(const char* body){
        host.log(VISE_LOG_INFO,body);
        if(ui&&ui->notice_show){uint32_t id{};ui->notice_show(ui->ctx,VISE_GAMEUI_NOTICE_TOAST,"Hitman Crew",body,0,6,nullptr,0,&id);}
    }
    bool exists(Handle h){return h.valid()&&api.call<bool>(n::ENTITY::DOES_ENTITY_EXIST,h);}
    bool alive(Handle h){return exists(h)&&!api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,h);}
    Point pos(Handle h){return api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,h,true);}
    Handle current(){return api.call<Handle>(n::PLAYER::PLAYER_PED_ID);}
    int64_t wallet(int64_t delta=0){return api.try_call<int64_t>(cash,uint32_t(0x96F2DE61),delta).value_or(-1);}
    uint64_t save(){
        uint64_t gen{};uint32_t len{};int present{};char bytes[4]{};
        if(!ui->save_data_get || ui->save_data_get(ui->ctx,"fun_session",&gen,bytes,sizeof bytes,&len,&present)!=VISE_OK)return 0;
        return gen;
    }
    bool freeRoam(){
        int mission=-1;
        return ui->mission_flag_get&&ui->mission_flag_get(ui->ctx,&mission)==VISE_OK&&mission==0&&
               !api.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
    }
    void hidePrompt(){prompt={};}
    void release(Handle h){if(exists(h)){alignas(16) Handle tmp=h;api.invoke_void(n::ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED,&tmp);}}
    void reset(bool sameWorld=true){
        finishHitLog("interrupted");
        hidePrompt();
        if(sameWorld){
            auto map=vise::game::Map(api);
            for(auto& a:actors)if(a.blip)map.remove_blip(a.blip);
            for(auto& a:actors)if(exists(a.ped)){
                bool visible=api.call<bool>(n::ENTITY::IS_ENTITY_ON_SCREEN,a.ped);
                if(visible || phase==Phase::Away || phase==Phase::Hostile){
                    if(alive(a.ped)){
                        if(phase!=Phase::Away && phase!=Phase::Hostile)vise::game::Task(api).clear_ped_tasks(a.ped);
                        api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,a.ped,false);
                        retiredActors.push_back(a.ped);
                    }
                    release(a.ped);
                }else vise::game::Ped::delete_ped(api,a.ped);
            }
        }
        releaseCastModel();
        auto choice=selected;auto h=host;auto u=ui;
        const auto observer=observed;const auto outside=lastOutside;const auto path=entrancePath;
        const size_t count=entranceCount;const bool keepEntrance=sameWorld&&haveOutside;
        *this=Crew{};selected=choice;setup(h,u);
        if(keepEntrance){observed=observer;lastOutside=outside;haveOutside=true;entrancePath=path;entranceCount=count;}
    }
    void stop(const char* body,bool same=true){notice(body);reset(same);}
    void change(Phase next,Clock now){phase=next;entered=now;for(auto& a:actors)a.order=0;}
    void report(int actor,const char* event,float distance=0){
        char line[150]{};
        std::snprintf(line,sizeof line,"Fun crew %d/%d: %s (%.1f m)",actor+1,Cast,event,double(distance));
        host.log(VISE_LOG_INFO,line);
    }
    const char* call(Clock now){
        if(!idle())return "You already have an active call.";
        if(!available()||!freeRoam())return "Service available in story free roam.";
        player=current();generation=save();
        if(!alive(player)||!generation)return "Wait for the story save to finish loading.";
        if(wallet()<Fee)return "You need $10,000 cash to call.";
        site=pos(player);
        if(!vise::game::is_finite(site))return "Player position unavailable.";
        useOutside=haveOutside&&player==observed&&gap(site,lastOutside)<180.f&&
            api.call<int>(n::INTERIOR::GET_INTERIOR_FROM_ENTITY,player)>0;
        if(retiredWorld!=generation){retiredActors.clear();retiredWorld=generation;}
        std::erase_if(retiredActors,[&](Handle h){return !exists(h);});
        item=selected;called=now;change(Phase::Dispatch,now);
        hitCall=++nextCallNumber;
        beginHitLog();
        cast.shuffle(static_cast<uint32_t>(GetTickCount64()) ^ GetCurrentProcessId() ^ hitCall);
        snapshotLocals();
        if(locals.empty()){
            reset();
            return "No nearby subjects at the call location. No charge.";
        }
        return "Dispatched. Eight crew members are coming on foot.";
    }
    bool ours(Handle h){if(h==player)return true;for(const auto& a:actors)if(h==a.ped)return true;return false;}
    Handle pedAt(Point at){
        alignas(16) Handle ped{};
        api.call<bool>(n::PED::GET_CLOSEST_PED,at,2.4f,true,true,&ped,false,false,false,false);
        return ped;
    }
    std::optional<Point> floorNear(Point p){
        auto world=vise::game::World(api);
        auto high=p,low=p;high.z+=2.5f;low.z-=3.5f;
        auto hit=world.raycast(high,low,1);
        if(hit&&hit->hit&&hit->normal.z>.72f&&gap(hit->coords,p)<3.f)return hit->coords;
        auto z=world.get_ground_z(high);
        if(z&&std::isfinite(*z)&&std::abs(*z-p.z)<2.8f){p.z=*z;return p;}
        return std::nullopt;
    }
    std::optional<Point> exteriorSpawn(unsigned index) {
        const Point center=useOutside?lastOutside:site;
        const float angle=2.39996323f*float(index%144);
        const float radius=89.f+float((index*7)%23);
        Point q=offset(center,angle,radius,0);
        auto paths=vise::game::Pathfind(api);
        auto safe=paths.safe_ped_coord(q);
        if(!safe && index%3==0){
            auto node=paths.closest_vehicle_node(q);
            if(node && gap(node->pos,q)<27.f)safe=paths.safe_ped_coord(offset(node->pos,node->heading_rad,0,3.f));
        }
        if(!safe || !vise::game::is_finite(*safe) || gap(*safe,q)>30.f)return {};
        auto floor=floorNear(*safe);
        if(!floor)return {};
        floor->z+=.12f;
        const float d=gap(site,*floor);
        if(d<78.f||d>139.f||gap(pos(player),*floor)<72.f)return {};
        if(api.try_call<int>(n::INTERIOR::GET_INTERIOR_AT_COORDS,*floor).value_or(-1)!=0)return {};
        if(api.try_call<bool>(n::CAMERA::IS_SPHERE_VISIBLE,*floor,3.f).value_or(true))return {};
        if(exists(pedAt(*floor)))return {};
        return floor;
    }
    void updateMarker(Actor& a,Clock now){
        if(now<a.nextBlip)return;
        a.nextBlip=now+1800;
        auto map=vise::game::Map(api);
        if(!alive(a.ped)){
            if(a.blip)map.remove_blip(a.blip);
            return;
        }
        if(a.blip&&map.does_blip_exist(a.blip))return;
        a.blip=map.add_blip_for_entity("blip_style_objective",a.ped);
        if(a.blip && !api.call<bool>(n::MAP::_BLIP_OVERRIDE_COLOUR,a.blip,true,0x96085F9Cu))
            host.log(VISE_LOG_WARN,"Fun: map rejected yellow override; using objective dot");
    }
    void releaseCastModel(){
        if(spawn.modelRequested)
            api.invoke_void(n::STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED,cast.choices.front().hash);
        spawn.modelRequested=false;
    }
    void advanceCast(bool keep,Clock now,const char* result){
        char line[150]{};
        std::snprintf(line,sizeof line,"Fun crew cast: %s - %s",cast.choices.front().name,result);
        host.log(keep?VISE_LOG_INFO:VISE_LOG_WARN,line);
        releaseCastModel();cast.advance(keep);
        spawn.pending=false;spawn.refused=0;spawn.next=now+200;
    }
    void spawnNext(Clock now){
        if(spawn.actor==Cast || now<spawn.next)return;
        if(!cast.count){stop("Civilian appearances unavailable. No charge.");return;}
        const auto model=cast.choices.front().hash;
        if(!spawn.modelRequested){
            if(!api.call<bool>(n::STREAMING::IS_MODEL_A_PED,model)){
                advanceCast(false,now,"model unavailable");return;
            }
            api.invoke_void(n::STREAMING::REQUEST_MODEL,model);
            spawn.modelRequested=true;spawn.modelSince=now;
        }
        if(!spawn.pending && !api.call<bool>(n::STREAMING::HAS_MODEL_LOADED,model)){
            if(now-spawn.modelSince>=8000){advanceCast(false,now,"model stream timed out");return;}
            spawn.next=now+450;return;
        }
        if(!spawn.pending){
            spawn.next=now+160;
            const auto candidate=exteriorSpawn(++spawn.candidate);
            if(!candidate)return;
            spawn.at=*candidate;
            spawn.pending=api.call<int>(createPed,model,*candidate,0.f)==1;
            spawn.issued=now;
            if(!spawn.pending && ++spawn.refused>=3)advanceCast(false,now,"spawn request declined");
            return;
        }
        spawn.next=now+110;
        const auto h=pedAt(spawn.at);
        if(!exists(h)||ours(h)||api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h)!=model){
            if(now-spawn.issued>11000)advanceCast(false,now,"spawn not confirmed");
            return;
        }
        constexpr auto copGroup=vise::game::joaat32("COP");
        if(api.try_call<bool>(n::PED::_IS_PED_A_COP,h).value_or(true) ||
           api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH,h)==copGroup ||
           api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,h)==copGroup){
            advanceCast(false,now,"not confirmed civilian");return;
        }
        api.invoke_void(n::ENTITY::SET_ENTITY_AS_MISSION_ENTITY,h,true,true);
        auto& a=actors[spawn.actor];
        a.ped=h;a.origin=spawn.at;a.viaEntrance=useOutside;
        vise::game::Entity(api,h).set_visible(true);
        api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,h,true);
        report(spawn.actor,"exterior spawn confirmed",gap(spawn.at,site));
        ++spawn.actor;
        advanceCast(true,now,"confirmed civilian, native outfit");spawn.next=now+350;
    }
    void equip(int i,Clock now){
        auto& a=actors[i];
        if(now<a.nextEquip||a.issued)return;
        a.nextEquip=now+800;
        auto weapon=vise::game::Weapon(api);
        if(weapon.ped_has(a.ped,item)){a.issued=weapon.equip(a.ped,item);return;}
        api.call<int>(give,a.ped,item,1);
    }
    // Equipment delivery is asynchronous. Confirm the held item and its magazine before the signal.
    bool armOnFoot(int i,Clock now){
        namespace w=n::WEAPON;
        auto& a=actors[i];
        if(now<a.nextArmCheck)return false;
        a.nextArmCheck=now+350;
        auto weapon=vise::game::Weapon(api);
        auto current=weapon.current_weapon(a.ped);
        if(!current||*current!=item){
            weapon.equip(a.ped,item);
            if(now>=a.ammoDiagnostic){
                char log[145]{};
                std::snprintf(log,sizeof log,"Fun arm actor %d: selecting %08X, held %08X",i+1,item,current.value_or(0));
                host.log(VISE_LOG_INFO,log);a.ammoDiagnostic=now+4000;
            }
            return false;
        }
        if(item==Knife)return true;
        auto type=api.call<uint32_t>(w::GET_PED_AMMO_TYPE_FROM_WEAPON,a.ped,item);
        if(!type)type=api.call<uint32_t>(w::_GET_DEFAULT_AMMO_TYPE_FOR_WEAPON,item);
        int reserve=type?api.try_call<int>(w::GET_PED_AMMO_BY_TYPE,a.ped,type).value_or(-1):-1;
        alignas(16) std::array<uint32_t,4> guid{};
        bool haveGuid=api.call<bool>(w::_GET_CURRENT_PED_WEAPON_GUID,a.ped,guid.data())&&
            std::any_of(guid.begin(),guid.end(),[](uint32_t x){return x!=0;});
        auto readClip=[&](){
            int amount=-1;
            if(haveGuid&&api.call<bool>(w::GET_AMMO_IN_CLIP_BY_INVENTORY_UID,a.ped,&amount,guid.data()))return amount;
            return -1;
        };
        int before=readClip();
        if(!a.reserveIssued&&type&&reserve<120)
            api.invoke_void(w::SET_PED_AMMO_BY_TYPE,a.ped,type,120,0u);
        int afterReserve=type?api.try_call<int>(w::GET_PED_AMMO_BY_TYPE,a.ped,type).value_or(-1):-1;
        if(afterReserve>0)a.reserveIssued=true;
        if(before<=0)weapon.refill_current_ammo(a.ped);
        int after=readClip();
        if(haveGuid&&after==0){
            int capacity=api.call<int>(w::_GET_MAX_AMMO_IN_CLIP_BY_ITEM,a.ped,item);
            if(capacity>0)api.call<bool>(w::SET_AMMO_IN_CLIP,a.ped,guid.data(),capacity);
            after=readClip();
        }
        if(!a.clipLogged&&(now>=a.ammoDiagnostic||after>0)){
            char log[180]{};
            std::snprintf(log,sizeof log,"Fun arm actor %d: weapon %08X type %08X reserve %d -> %d clip %d -> %d guid %d",
                i+1,item,type,reserve,afterReserve,before,after,haveGuid);
            host.log(VISE_LOG_INFO,log);a.ammoDiagnostic=now+4000;
        }
        a.clipLogged=after>0;
        if(after>0){a.magazine=guid;a.initialClip=after;}
        return after>0;
    }
    void walkEntranceStep(Handle ped,Point p){
        // This VISE build takes ten by-value cells. Speed and timeout share one cell.
        vise::NativeCall task{};
        task.push_handle(ped);
        task.push_vec3(p);
        task.push_u64((uint64_t{6500}<<32)|std::bit_cast<uint32_t>(1.35f));
        task.push_u64(1); // stop at the end of this short segment
        for(unsigned i=0;i<6;++i)task.push_u64(0);
        host.invoke_native(n::TASK::TASK_GO_STRAIGHT_TO_COORD,task);
    }
    void approach(Clock now,bool command){
        spawnNext(now);
        if(phase!=Phase::Dispatch)return;
        if(now<nextApproach && !command)return;
        nextApproach=now+220;
        int ready=0, living=0;
        auto destination=pos(player);
        const int room=api.call<int>(n::INTERIOR::GET_INTERIOR_FROM_ENTITY,player);
        for(int i=0;i<spawn.actor;++i){
            auto& a=actors[i];
            updateMarker(a,now);
            if(!alive(a.ped))continue;
            ++living;
            equip(i,now);
            const auto p=pos(a.ped);
            if(a.viaEntrance && room==0)a.viaEntrance=false;
            if(a.viaEntrance){
                while(a.entranceStep<=entranceCount){
                    const auto step=a.entranceStep?entrancePath[a.entranceStep-1]:lastOutside;
                    if(gap(p,step)>(a.entranceStep?1.9f:3.f))break;
                    ++a.entranceStep;a.nextWalk=0;
                }
                if(a.entranceStep>entranceCount)a.viaEntrance=false;
            }
            const float distance=gap(p,destination);
            bool nearby=distance<=12.f && (!room || api.call<int>(n::INTERIOR::GET_INTERIOR_FROM_ENTITY,a.ped)==room);
            if(nearby && a.issued && !a.sceneReady && armOnFoot(i,now))a.sceneReady=true;
            if(nearby && a.sceneReady){++ready;continue;}
            if(now<a.nextWalk)continue;
            if(a.viaEntrance){
                const auto step=a.entranceStep?entrancePath[a.entranceStep-1]:lastOutside;
                if(gap(p,step)<10.f)walkEntranceStep(a.ped,step);
                else api.invoke_void(n::TASK::TASK_GO_TO_COORD_ANY_MEANS,a.ped,step,1.7f,Handle{},false,0u,0.f);
                a.nextWalk=now+5400;
            }else{
                api.invoke_void(n::TASK::TASK_GO_TO_ENTITY,a.ped,player,15000,3.f+float(i%3),1.7f);
                a.nextWalk=now+10200;
            }
        }
        if(spawn.actor<Cast || !living || ready!=living){
            if(orderPrompted){hidePrompt();orderPrompted=false;}
            if(now-called>300000)stop("The crew could not reach you. No charge.");
            return;
        }
        if(!orderPrompted){notice("Crew in position. Press G to give the signal.");orderPrompted=true;}
        prompt={funkeys::crew,"Give the signal"};
        if(!command)return;
        hidePrompt();
        for(auto& a:actors)if(alive(a.ped)){
            api.invoke_void(n::TASK::CLEAR_PED_TASKS,a.ped,true,false);
            api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,a.ped,false);
        }
        sceneStart=now;
        change(Phase::Scene,now);
        host.log(VISE_LOG_INFO,"Fun: crew signal received");
    }
    void moveTo(Actor& a,Handle target,Clock now,float dist=1.6f){
        if(!alive(a.ped)||!exists(target)||now<a.order)return;
        api.invoke_void(n::TASK::TASK_GO_TO_ENTITY,a.ped,target,12000,dist,1.7f);
        a.order=now+6500;
    }
    void rememberLocal(Handle h){
        if(!h.valid()||ours(h)||std::find(locals.begin(),locals.end(),h)!=locals.end()||!alive(h))return;
        if(std::find(retiredActors.begin(),retiredActors.end(),h)!=retiredActors.end())return;
        if(!api.call<bool>(n::PED::IS_PED_HUMAN,h)||api.call<bool>(n::PED::IS_PED_A_PLAYER,h))return;
        const auto p=pos(h);
        if(vise::game::is_finite(p)&&gap(site,p)<=CallRadius)locals.push_back(h);
    }
    void snapshotLocals(){
        // VISE invokes natives on the script thread. Item sets are owned by that thread.
        // The near-ped list alone is capped by the engine (normally 32 on this build).
        proximityOnly=true;
        if(!itemSetsUnavailable && api.try_call<int>(n::SCRIPT::GET_ID_OF_THIS_THREAD).value_or(0)>0){
            auto set=api.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
            if(set && api.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*set)){
                auto query=api.try_call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,site,CallRadius,*set,1);
                auto size=api.try_call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*set);
                if(query && *query>=0 && size && *size>=0 && *size<=4096){
                    for(int i=0;i<*size;++i){
                        const auto ref=api.try_call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*set);
                        if(ref)rememberLocal(api.call<Handle>(n::MISC::_GET_PED_FROM_INDEXED_ITEM,*ref));
                    }
                    proximityOnly=false;
                }
                api.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,*set);
            }else itemSetsUnavailable=true;
        }
        alignas(16) uintptr_t result[8]{};
        api.invoke_void(n::PED::GET_PED_NEARBY_PEDS,player,result,-1);
        std::array<Handle,128> nearby{};
        auto count=copyResult(result[0],nearby);
        for(size_t j=0;j<count;++j)rememberLocal(nearby[j]);
        rosterSize=unsigned(locals.size());
        char line[180]{};
        std::snprintf(line,sizeof line,"Fun roster: call=%u radius=65 loaded_npcs=%u source=%s",hitCall,rosterSize,
            proximityOnly?"nearby list":"area query + nearby list");
        writeHitLine(line);
    }
    void writeHitLine(const char* line){
        host.log(VISE_LOG_INFO,line);
        if(!hitHistory.is_open())return;
        SYSTEMTIME utc{};GetSystemTime(&utc);
        char prefix[72]{};
        std::snprintf(prefix,sizeof prefix,"%04u-%02u-%02uT%02u:%02u:%02uZ pid=%lu ",
            unsigned(utc.wYear),unsigned(utc.wMonth),unsigned(utc.wDay),unsigned(utc.wHour),
            unsigned(utc.wMinute),unsigned(utc.wSecond),GetCurrentProcessId());
        hitHistory<<prefix<<line<<'\n'<<std::flush;
        if(!hitHistory){hitHistory.close();host.log(VISE_LOG_WARN,"Fun hits: history write failed; session log remains active");}
    }
    void beginHitLog(){
        std::array<wchar_t,32768> executable{};
        const DWORD length=GetModuleFileNameW(nullptr,executable.data(),DWORD(executable.size()));
        if(length&&length<executable.size()){
            std::filesystem::path logPath(executable.data());
            hitHistory.open(logPath.replace_filename(L"Fun-Crew-Hits.log"),std::ios::app);
        }
        if(!hitHistory.is_open())host.log(VISE_LOG_WARN,"Fun hits: could not open history; session log remains active");
        char line[96]{};
        std::snprintf(line,sizeof line,"Fun hits begin call=%u unique_npcs_hit=0",hitCall);
        writeHitLine(line);
    }
    // The full engine handle identifies the victim for the life of this phone call.
    // Repeated damage flags persist over multiple ticks; each (victim, actor) is credited once.
    void checkHit(Handle victim,int actorIndex){
        const auto& actor=actors[actorIndex];
        if(!actor.sceneReady||!actor.ped.valid())return;
        auto entry=std::find_if(hitVictims.begin(),hitVictims.end(),[&](const HitVictim& v){return v.ped==victim;});
        const unsigned bit=1u<<actorIndex;
        if(entry!=hitVictims.end()&&(entry->crewMask&bit))return;
        if(!api.call<bool>(n::ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY,victim,actor.ped,true,true))return;
        const bool first=entry==hitVictims.end();
        if(first){hitVictims.push_back({victim,bit});}
        else entry->crewMask|=bit;
        ++crewTargetPairs;
        char log[240]{};
        std::snprintf(log,sizeof log,"Fun hits confirmed call=%u victim=%016llX-%016llX actor=%d new_target=%d unique_npcs_hit=%zu crew_target_pairs=%u",
            hitCall,(unsigned long long)victim.lo,(unsigned long long)victim.hi,actorIndex+1,int(first),hitVictims.size(),crewTargetPairs);
        writeHitLine(log);
    }
    void scanAmbientHit(Handle victim){
        if(!victim.valid()||ours(victim)||!exists(victim))return;
        if(api.call<bool>(n::PED::IS_PED_A_PLAYER,victim)||!api.call<bool>(n::PED::IS_PED_HUMAN,victim))return;
        for(int i=0;i<Cast;++i)checkHit(victim,i);
    }
    void pollHitLog(Clock now,bool flush=false){
        if(!hitCall||hitSummaryWritten||(!flush&&now<nextHitPoll))return;
        nextHitPoll=now+120;
        // Assigned targets have already passed the human, crew and player filters.
        // Check before scene selection can discard a dead target or switch to another.
        for(int i=0;i<Cast;++i){
            const auto victim=actors[i].target;
            if(victim.valid()&&!ours(victim)&&exists(victim))checkHit(victim,i);
        }
        // Also pick up collateral hits on nearby ordinary NPCs. Spread the native calls across frames.
        size_t examined=0;
        for(size_t n=0;n<locals.size();++n){
            const auto victim=locals[hitCursor];
            hitCursor=(hitCursor+1)%locals.size();
            if(!victim.valid())continue;
            scanAmbientHit(victim);
            if(!flush&&++examined==3)break;
        }
    }
    void finishHitLog(const char* status){
        if(!hitCall||hitSummaryWritten)return;
        char log[160]{};
        std::snprintf(log,sizeof log,"Fun hits summary call=%u status=%s unique_npcs_hit=%zu crew_target_pairs=%u roster=%u observed_dead=%u",
            hitCall,status,hitVictims.size(),crewTargetPairs,rosterSize,confirmedDown);
        writeHitLine(log);hitSummaryWritten=true;hitHistory.close();
    }
    bool aimedAt(const Actor& a,Handle target){
        if(!api.call<bool>(n::PED::_IS_PED_AIMING,a.ped))return false;
        if(api.call<bool>(n::PED::_IS_PED_TARGETTING_ENTITY,a.ped,target,false))return true;
        const Point here=pos(a.ped), there=pos(target);
        auto front=api.try_call<Point>(n::ENTITY::GET_ENTITY_FORWARD_VECTOR,a.ped);
        if(!front||!vise::game::is_finite(*front))return false;
        const float dx=there.x-here.x,dy=there.y-here.y;
        const float length=std::hypot(dx,dy)*std::hypot(front->x,front->y);
        return length>.05f && dx*front->x+dy*front->y>.97f*length;
    }
    // Let the game resolve contact, material and ownership. Only compensate for a stalled AI task.
    void updateWeapon(Actor& a,int index,Clock now){
        if(item!=Smg||!a.sceneReady||!alive(a.ped))return;
        if(a.impactTarget.valid()&&!a.confirmedImpact&&now<=a.checkImpactUntil&&exists(a.impactTarget)){
            int health=api.call<int>(n::ENTITY::GET_ENTITY_HEALTH,a.impactTarget);
            if(api.call<bool>(n::ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY,a.impactTarget,a.ped,true,true)){
                checkHit(a.impactTarget,index);
                char log[145]{};
                std::snprintf(log,sizeof log,"Fun impact actor %d: engine attributed hit, target health %d -> %d",index+1,a.healthBefore,health);
                host.log(VISE_LOG_INFO,log);a.confirmedImpact=true;
            }
        }
        if(!a.target.valid()||now<a.fallbackAt||now<a.nextProjectile||now-a.lastNaturalShot<2400)return;
        a.nextProjectile=now+350;
        if(ours(a.target)||!alive(a.target)||api.call<bool>(n::PED::IS_PED_A_PLAYER,a.target))return;
        if(!api.call<bool>(n::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY,a.ped,a.target,true,false))return;
        const Point targetPos=pos(a.target);
        if(!aimedAt(a,a.target))return;
        if(vise::game::Weapon(api).current_weapon(a.ped).value_or(0)!=Smg)return;
        int rounds=-1;
        if(!api.call<bool>(n::WEAPON::GET_AMMO_IN_CLIP_BY_INVENTORY_UID,a.ped,&rounds,a.magazine.data()))return;
        if(rounds<=0){
            api.invoke_void(n::TASK::TASK_RELOAD_WEAPON,a.ped,true);
            a.nextProjectile=now+2600;return;
        }
        const Point actorPos=pos(a.ped);
        Point start=api.call<Point>(n::PED::GET_PED_BONE_COORDS,a.ped,0xDEAD,Point{});
        if(!vise::game::is_finite(start)||gap(start,actorPos)>2.5f||gap(start,actorPos)<.05f)
            start=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,a.ped,Point{.15f,.4f,.42f});
        Point end=api.call<Point>(n::PED::GET_PED_BONE_COORDS,a.target,0x5C01,Point{});
        if(!vise::game::is_finite(end)||gap(end,targetPos)>2.5f||gap(end,targetPos)<.05f)end=targetPos;
        if(!vise::game::is_finite(start)||gap(start,actorPos)>2.5f)return;
        const float distance=gap(start,end);
        if(distance<.2f)return;
        Point direction{(end.x-start.x)/distance,(end.y-start.y)/distance,(end.z-start.z)/distance};
        start.x+=direction.x*.18f;start.y+=direction.y*.18f;start.z+=direction.z*.18f;
        const Point protect=pos(player);
        const float along=std::clamp((protect.x-start.x)*direction.x+(protect.y-start.y)*direction.y+
            (protect.z-start.z)*direction.z,0.f,distance);
        Point closest{start.x+along*direction.x,start.y+along*direction.y,start.z+along*direction.z};
        if(gap(closest,protect)<1.15f)return;
        const int before=api.call<int>(n::ENTITY::GET_ENTITY_HEALTH,a.target);
        if(!api.invoke_void(n::MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS,start,end,25,true,Smg,a.ped,true,-1.f,false))return;
        if(!a.usedProjectile){
            char msg[152]{};std::snprintf(msg,sizeof msg,"Fun projectile actor %d: game shot requested, distance %.1f, W-10 clip %d",index+1,double(distance),rounds);
            host.log(VISE_LOG_INFO,msg);a.usedProjectile=true;
        }
        if(!a.confirmedImpact&&(a.impactTarget!=a.target||now>a.checkImpactUntil)){
            a.impactTarget=a.target;a.healthBefore=before;a.checkImpactUntil=now+1500;
        }
        int after=-1;
        if(api.call<bool>(n::WEAPON::GET_AMMO_IN_CLIP_BY_INVENTORY_UID,a.ped,&after,a.magazine.data())&&after==rounds)
            api.call<bool>(n::WEAPON::SET_AMMO_IN_CLIP,a.ped,a.magazine.data(),rounds-1);
        a.initialClip=-1; // Scripted consumption cannot serve as evidence of autonomous firing.
    }
    void scene(Clock now){
        pollHitLog(now);
        for(int i=0;i<Cast;++i){
            auto& a=actors[i];
            if(!a.sceneReady||item==Knife||!alive(a.ped))continue;
            if(api.call<bool>(n::PED::IS_PED_SHOOTING,a.ped)){
                a.lastNaturalShot=now;
                if(!a.shotObserved){
                    a.shotObserved=true;
                    char log[100]{};std::snprintf(log,sizeof log,"Fun scene actor %d: engine confirmed NPC firing",i+1);
                    host.log(VISE_LOG_INFO,log);
                }
            }
            if(a.initialClip>0&&now>=a.nextClipSample){
                a.nextClipSample=now+350;
                int amount=-1;
                if(api.call<bool>(n::WEAPON::GET_AMMO_IN_CLIP_BY_INVENTORY_UID,a.ped,&amount,a.magazine.data())&&
                    amount>=0&&amount<a.initialClip){
                    char log[120]{};std::snprintf(log,sizeof log,"Fun scene actor %d: same W-10 magazine %d -> %d",i+1,a.initialClip,amount);
                    host.log(VISE_LOG_INFO,log);a.initialClip=-1;
                }
            }
            updateWeapon(a,i,now);
        }
        if(now<nextScene)return;
        nextScene=now+650;

        struct Candidate{Handle ped;Point position;};
        std::vector<Candidate> candidates;
        candidates.reserve(locals.size());
        unsigned unavailable=0;
        for(auto& h:locals){
            if(!h.valid())continue;
            if(!exists(h)||ours(h)||api.call<bool>(n::PED::IS_PED_A_PLAYER,h)||!api.call<bool>(n::PED::IS_PED_HUMAN,h)){
                ++unavailable;continue;
            }
            if(api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,h)){
                scanAmbientHit(h);h={};++confirmedDown;continue;
            }
            Point p=pos(h);
            if(!vise::game::is_finite(p)){++unavailable;continue;}
            candidates.push_back({h,p});
        }
        const size_t count=candidates.size();
        bool anyCrew=false;
        for(auto& a:actors){if(a.blip)updateMarker(a,now);if(a.sceneReady&&alive(a.ped))anyCrew=true;}
        if(!anyCrew){stop("Call ended. No crew available to collect.");return;}
        if(!count && unavailable){
            if(!missingSince){
                missingSince=now;
                for(auto& actor:actors)if(actor.target.valid()&&alive(actor.ped)){
                    vise::game::Task(api).clear_ped_tasks(actor.ped);actor.target={};
                }
            }
            if(now-missingSince>=45000){
                pollHitLog(now,true);
                finishHitLog("unresolved");
                stop("Some subjects left the loaded world. No charge.");
            }
            return;
        }
        missingSince=0;
        if(!count){
            finishHitsAt=now+1500;
            for(auto& a:actors)if(alive(a.ped))vise::game::Task(api).clear_ped_tasks(a.ped);
            change(Phase::Collect,now);return;
        }
        if(now>=nextSceneReport){
            char msg[100]{};std::snprintf(msg,sizeof msg,"Fun scene: eligible NPCs %zu, elapsed %llu ms",count,
                (unsigned long long)(now-sceneStart));host.log(VISE_LOG_INFO,msg);nextSceneReport=now+12000;
        }
        for(auto& a:actors){
            if(!a.sceneReady||!alive(a.ped))continue;
            if(!a.combatObserved&&a.target.valid()&&api.call<bool>(n::PED::IS_PED_IN_COMBAT,a.ped,a.target)){
                a.combatObserved=true;report(int(&a-actors.data()),"engine confirmed NPC combat");
            }
            Handle chosen{};float best=1e9f;
            Point position=pos(a.ped);
            for(size_t j=0;j<count;++j){
                if(candidates[j].ped==a.target){chosen=a.target;break;}
                float d=gap(position,candidates[j].position);if(d<best){chosen=candidates[j].ped;best=d;}
            }
            if(chosen.valid()){
                int remaining=14000;
                bool changed=chosen!=a.target;
                if(changed || now>=a.nextFireTask){
                    bool fighting=api.call<bool>(n::PED::IS_PED_IN_COMBAT,a.ped,chosen);
                    if(changed||!fighting)api.invoke_void(n::TASK::TASK_COMBAT_PED,a.ped,chosen,0u,0,remaining,0);
                    a.nextFireTask=now+3500;
                    if(changed){a.fallbackAt=now+3200;a.nextFacing=now+1300;}
                }
                if(item==Smg && now>=a.nextFacing && now-a.lastNaturalShot>=1000){
                    a.nextFacing=now+1700;
                    bool sight=api.call<bool>(n::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY,a.ped,chosen,true,false);
                    if(sight && aimedAt(a,chosen)){
                        api.invoke_void(n::TASK::_TASK_FORCE_SHOOT_AT_COORD_WHILE_AIMING,a.ped,pos(chosen),800,0,true);
                    }else if(sight && now>=a.order){
                        a.order=now+4500;
                        api.invoke_void(n::TASK::TASK_GO_TO_ENTITY_WHILE_AIMING_AT_ENTITY,a.ped,chosen,chosen,1.5f,6.f,1,0,0u);
                    }
                }
            }else{
                if(a.target.valid())vise::game::Task(api).clear_ped_tasks(a.ped);
                if(gap(pos(player),site)<55.f)moveTo(a,player,now,3.5f);
            }
            a.target=chosen;
        }
    }
    float collectionDistance(Clock now){
        float best=INFINITY;
        Actor* collector=nullptr;
        for(auto& a:actors)if(a.sceneReady&&alive(a.ped)){
            float d=gap(pos(a.ped),pos(player));
            if(d<best){best=d;collector=&a;}
        }
        if(collector && best>=2.f)moveTo(*collector,player,now);
        return best;
    }
    void tick(Clock now,bool gEdge){
        if(idle())return;
        if(current()!=player||!alive(player)){stop("Call ended.",save()==generation);return;}
        if(now>=poll){
            if(save()!=generation){stop("Call ended after a save change.",false);return;}
            if(!freeRoam()){stop("Story mission started. Call ended.");return;}
            poll=now+900;
        }
        if(finishHitsAt&&!hitSummaryWritten){
            bool done=now>=finishHitsAt;
            pollHitLog(now,done);
            if(done)finishHitLog("completed");
        }
        if(phase==Phase::Dispatch){approach(now,gEdge);return;}
        if(phase==Phase::Scene){scene(now);return;}
        for(auto& a:actors)if(a.blip)updateMarker(a,now);
        if(phase==Phase::Collect){
            if(collectionDistance(now)<3.2f){notice("Pay the crew within 30 seconds.");change(Phase::Pay,now);}
            else if(now-entered>120000)stop("Collection unavailable. No charge.");
        }else if(phase==Phase::Pay){
            float d=collectionDistance(now);
            if(d<3.2f)prompt={funkeys::crew,"Pay crew $10,000"};
            if(d>=3.2f)hidePrompt();
            if(d<3.2f&&gEdge&&!paid&&now-entered<30000){
                auto old=wallet();
                if(old<0){stop("Wallet unavailable. Call ended.");return;}
                if(old>=Fee){
                    paid=true;auto reported=wallet(-Fee);
                    if(reported!=old-Fee||wallet()!=reported){stop("Payment could not be verified. No retry.");return;}
                    hidePrompt();notice("Payment received. The crew is leaving.");change(Phase::Return,now);return;
                }
            }else if(now-entered<30000)return;
            hidePrompt();notice("Payment overdue. Two seconds.");change(Phase::Warning,now);
        }else if(phase==Phase::Warning&&now-entered>=2000){
            for(auto& a:actors)if(a.sceneReady&&alive(a.ped))api.invoke_void(n::TASK::TASK_COMBAT_PED,a.ped,player,0u,16,30000,0);
            change(Phase::Hostile,now);
        }else if(phase==Phase::Return){
            for(auto& a:actors)if(alive(a.ped)){
                api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,a.ped,false);
                api.invoke_void(n::TASK::TASK_WANDER_IN_AREA,a.ped,a.origin,14.f,1.f,2.f,false);
            }
            change(Phase::Away,now);
        }else if((phase==Phase::Away||phase==Phase::Hostile)&&now-entered>30000)reset();
    }
};
}
