#pragma once
#include "PatrolUniform.hpp"
#include "PatrolStop.hpp"
#include "PatrolPartner.hpp"
#include "PatrolClockHud.hpp"
#include "../vendor/VISE09/vise-menu/anim_player.hpp"

namespace story {
class CopMode {
    enum class Phase {Off,Depart,Locate,Kit,Patrol,Restore};
    static constexpr char SaveKey[]="fun_cop_duty";
    static constexpr auto Cop=vise::game::joaat32("COP");
    static constexpr auto Fitting=vise::game::joaat32("scripted@businesses@shop@clothing_interaction@jason");
    static constexpr auto Base=vise::game::joaat32("base");
    Phase phase=Phase::Off;
    patrol::Uniform uniform;
    patrol::Original original{};
    patrol::Partner partner;
    patrol::Prompt prompt;
    vise::Host log{nullptr};UI* ui{};
    uint64_t vehicleCreate{},pedCreate{},generation{};
    Handle player{},unit{},stationOfficer{},pickOfficer{},unlocked{};
    int previousLock=-1,previousUnitLock=-1;
    bool ownsUnit{},ownsOfficer{},carQueued{},pedQueued{},registered{},moved{},kitOn{},rulesOn{};
    int site=-1,lastSite=-1;
    Clock fittingRequested{},fittingStarted{};bool fittingIssued{};
    Clock due{},deadline{},nextWork{},nextGeneration{},nextCandidate{},nextStart{},nextRules{};
    patrol::ClockHud hud;
    Point returnPos{},carAt{},officerAt{};float returnHeading{},carHeading{};
    std::mt19937 rng{std::random_device{}()};
    void note(const char* body){log.log(VISE_LOG_INFO,(std::string("Cop Mode: ")+body).c_str());patrol::toast(*ui,"Cop Mode",body);}
    bool saveRead(patrol::Original& record,uint64_t& gen,int& present){
        uint32_t len{};
        if(!ui->save_data_get || ui->save_data_get(ui->ctx,SaveKey,&gen,reinterpret_cast<char*>(&record),sizeof record,&len,&present)!=VISE_OK)return false;
        if(len==0)present=0;
        return !present||(len==sizeof record && record.valid());
    }
    bool write(const patrol::Original* record){
        return ui->save_data_set && ui->save_data_set(ui->ctx,SaveKey,generation,
            record?reinterpret_cast<const char*>(record):nullptr,record?sizeof(*record):0)==VISE_OK;
    }
    bool jason(Inv& api,Handle h){return patrol::alive(api,h)&&api.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,h)==0xC0000003u;}
    void changeRules(Inv& api,bool on,bool resumeWanted=false){
        if(on){
            api.invoke_void(n::PED::SET_PED_RELATIONSHIP_GROUP_HASH,player,Cop);
            if(original.wantedCap>0)api.invoke_void(n::PLAYER::SET_POLICE_IGNORE_PLAYER,player,true);
            vise::game::Player local(api);local.clear_wanted_level();local.set_max_wanted_level(0);rulesOn=true;
        }else if(rulesOn){
            vise::game::Player local(api);
            if(original.wantedCap>0 && patrol::exists(api,player))api.invoke_void(n::PLAYER::SET_POLICE_IGNORE_PLAYER,player,false);
            if(local.get_wanted_level()>0)local.clear_wanted_level();
            if(local.max_wanted_level()!=original.wantedCap)local.set_max_wanted_level(original.wantedCap);
            if(resumeWanted && original.wanted>0 && patrol::alive(api,player)){
                local.set_wanted_level(std::min(original.wanted,original.wantedCap));
                if(local.max_wanted_level()!=original.wantedCap)local.set_max_wanted_level(original.wantedCap);
            }
            if(patrol::alive(api,player)&&api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,player)==Cop)
                api.invoke_void(n::PED::SET_PED_RELATIONSHIP_GROUP_HASH,player,original.group);
            rulesOn=false;
        }
    }
    static void unlock(Inv& api,Handle car,int& previous){
        previous=api.call<int>(n::VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS,car);
        vise::game::Vehicle(api,car).set_doors_locked(1);
        api.invoke_void(n::VEHICLE::SET_VEHICLE_NEEDS_TO_BE_HOTWIRED,car,false);
    }
    static void relock(Inv& api,Handle car,int& previous){
        if(previous>=0 && patrol::exists(api,car)&&api.call<int>(n::VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS,car)==1)
            vise::game::Vehicle(api,car).set_doors_locked(previous);
        previous=-1;
    }
    void restoreOtherCar(Inv& api){relock(api,unlocked,previousLock);unlocked={};}
    void clearWorld(Inv& api){
        if(fittingRequested)api.invoke_void(n::STREAMING::REMOVE_ANIM_DICT,Fitting);
        fittingRequested=fittingStarted=0;fittingIssued=false;
        stop.finish(api,player);partner.dismiss(api);restoreOtherCar(api);
        if(!ownsUnit)relock(api,unit,previousUnitLock);
        if(ownsUnit)patrol::release(api,unit);
        if(ownsOfficer)patrol::release(api,stationOfficer);
        unit=stationOfficer=pickOfficer={};ownsUnit=ownsOfficer=false;
    }
    void beginRestore(Inv& api,Clock now,const char* why,bool rollBack=false){
        prompt.hide(*ui);changeRules(api,false,true);clearWorld(api);
        uniform.release(api);phase=Phase::Restore;nextWork=0;deadline=now+20000;
        if(rollBack && moved && patrol::alive(api,player))vise::game::Entity(api,player).teleport(returnPos,returnHeading);
        moved=false;note(why);
    }
    void resetWorld(){
        uniform.forget();stop.abandon();partner={};player=unit=stationOfficer=pickOfficer=unlocked={};
        carQueued=pedQueued=kitOn=rulesOn=moved=ownsUnit=ownsOfficer=false;
        previousLock=previousUnitLock=-1;phase=Phase::Off;
        registered=false;nextGeneration=nextCandidate=0;
    }
    void streamStation(Inv& api,Clock now){
        auto paths=vise::game::Pathfind(api);
        const auto place=patrol::stations[site].entrance;
        api.invoke_void(n::STREAMING::REQUEST_COLLISION_AT_COORD,place);
        auto node=paths.closest_vehicle_node(place);
        for(Point d:{Point{18,0,0},Point{0,-18,0},Point{-25,0,0},Point{0,30,0}}){
            if(node && gap(node->pos,place)<100.f&&std::abs(node->pos.z-place.z)<8.f)break;
            node=paths.closest_vehicle_node({place.x+d.x,place.y+d.y,place.z});
        }
        if(!node||gap(node->pos,place)>130.f)return;
        // START_PLAYER_TELEPORT lands on the actual entrance, including covered
        // walkways where a second vertical ground query may hit the canopy.
        auto sidewalk=patrol::pos(api,player);
        if(gap(sidewalk,place)>24.f||!api.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY,player)||
           api.call<bool>(n::PED::IS_PED_FALLING,player))return;
        carHeading=node->heading_rad;
        carAt=node->pos;carAt.z+=.45f;
        officerAt=offset(sidewalk,carHeading,3.1f,0.f);
        if(auto landing=paths.safe_ped_coord(officerAt))officerAt=*landing;
        for(auto car:patrol::nearby(api,sidewalk,35.f,2)){
            if(std::abs(patrol::pos(api,car).z-sidewalk.z)>2.7f)continue;
            if(!patrol::patrolCar(api,car,{})||api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,car,-1).valid())continue;
            unit=car;break;
        }
        api.invoke_void(n::STREAMING::REQUEST_MODEL,patrol::Stanier);
        if(!uniform.prepare(api)){beginRestore(api,now,"Uniform unavailable. Shift cancelled.",true);return;}
        fittingRequested=now;fittingStarted=0;fittingIssued=false;
        api.invoke_void(n::STREAMING::REQUEST_ANIM_DICT,Fitting);
        phase=Phase::Kit;deadline=now+32000;nextWork=0;
    }
    void prepareCar(Inv& api){
        if(unit.valid())return;
        if(!carQueued){
            if(!api.call<bool>(n::STREAMING::HAS_MODEL_LOADED,patrol::Stanier))return;
            for(float forward:{0.f,9.f,-10.f,18.f,-19.f}){
                Point spot=offset(carAt,carHeading,forward,0);
                if(gap(spot,patrol::pos(api,player))<6.f ||
                   !patrol::nearby(api,spot,4.7f,2).empty() ||
                   !patrol::nearby(api,spot,3.f,1).empty())continue;
                auto ground=vise::game::World(api).get_ground_z({spot.x,spot.y,spot.z+3.f});
                if(!ground||std::abs(*ground-spot.z)>2.7f)continue;
                spot.z=*ground+.55f;
                carQueued=api.call<int>(vehicleCreate,patrol::Stanier,spot,carHeading)==1;
                if(carQueued)carAt=spot;
                break;
            }
        }else{
            for(auto h:patrol::nearby(api,carAt,4.5f,2)){
                if(api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h)!=patrol::Stanier||
                   api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,h,-1).valid())continue;
                unit=h;ownsUnit=true;
                api.invoke_void(n::VEHICLE::_APPLY_VEHICLE_PRESET_BY_HASH,unit,patrol::Livery);break;
            }
        }
        if(unit.valid())api.invoke_void(n::STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED,patrol::Stanier);
    }
    void stationContact(Inv& api){
        if(stationOfficer.valid())return;
        for(auto ped:patrol::nearby(api,officerAt,pedQueued?6.f:22.f,1)){
            if(ped==player||!patrol::officer(api,ped))continue;
            stationOfficer=ped;
            ownsOfficer=pedQueued&&api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,ped)==CrewWardrobe::outfitModel;
            return;
        }
        if(!pedQueued&&pedCreate)pedQueued=api.call<int>(pedCreate,CrewWardrobe::outfitModel,officerAt,carHeading)==1;
    }
    void interactions(Inv& api,Clock clock,bool pressed){
        const auto ride=patrol::carOf(api,player);const Point here=patrol::pos(api,player);
        if(ride.valid()){
            if(patrol::patrolCar(api,ride,unit) && api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,ride,-1)==player){
                if(stop.idle()){
                    auto target=stop.findCar(api,player,ride,clock,pressed);
                    if(target.valid()&&prompt.use(*ui,"Pull over nearest vehicle",target,pressed)){
                        stop.start(api,*ui,ride,target,clock,rng);prompt.hide(*ui);
                        log.log(VISE_LOG_INFO,stop.phase==patrol::TrafficStop::Phase::Fleeing?"Cop Mode: driver fled":"Cop Mode: driver complying");
                    }else if(!target.valid())prompt.hide(*ui);
                }else if(prompt.use(*ui,"End traffic stop",stop.car,pressed)){stop.finish(api,player);prompt.hide(*ui);}
            }else prompt.hide(*ui);
            return;
        }
        if(stop.atWindow(api,player)){
            if(prompt.use(*ui,"Speak with driver",stop.driver,pressed)){stop.windowRequested=true;prompt.hide(*ui);}
            return;
        }
        if(!stop.idle()){prompt.hide(*ui);return;}
        if(clock>=nextCandidate){
            nextCandidate=clock+600;pickOfficer={};
            if(!partner.ped.valid()){
                float distance=4.f;
                for(auto h:patrol::nearby(api,here,4.f,1)){
                    if(h==player||!patrol::officer(api,h)||patrol::carOf(api,h).valid())continue;
                    float d=gap(here,patrol::pos(api,h));if(d<distance){distance=d;pickOfficer=h;}
                }
            }
            if(unlocked.valid()&&(!patrol::exists(api,unlocked)||gap(here,patrol::pos(api,unlocked))>10.f))restoreOtherCar(api);
            if(!unlocked.valid()){
                for(auto car:patrol::nearby(api,here,6.f,2)){
                    if(car!=unit&&patrol::patrolCar(api,car,unit)){
                        unlocked=car;unlock(api,car,previousLock);break;
                    }
                }
            }
        }
        if(partner.ped.valid()&&gap(here,patrol::pos(api,partner.ped))<=4.f){
            if(prompt.use(*ui,"Dismiss partner",partner.ped,pressed)){partner.dismiss(api);prompt.hide(*ui);note("Partner dismissed.");}
        }else if(patrol::officer(api,pickOfficer)&&gap(here,patrol::pos(api,pickOfficer))<4.2f){
            if(prompt.use(*ui,"Recruit partner",pickOfficer,pressed)){
                if(partner.recruit(api,player,pickOfficer))note("Partner on patrol.");
                pickOfficer={};prompt.hide(*ui);
            }
        }else prompt.hide(*ui);
    }
public:
    patrol::TrafficStop stop;
    funkeys::Hint hint()const{
        if(!on()||prompt.label.empty()||stop.menuOpen)return {};
        return {funkeys::patrol,prompt.label.c_str()};
    }
    bool on()const{return phase==Phase::Patrol;}
    bool busy()const{return phase!=Phase::Off;}
    const char* status()const{
        if(on())return patrol::stations[site].name;
        if(phase==Phase::Restore)return "Returning to civilian duty";
        return busy()?"Reporting for duty":"Off duty";
    }
    void setup(vise::Host host,UI* gameUi){
        log=host;ui=gameUi;uniform.setup(host);stop.setup(host);host.resolve_native_name("VISE::_CREATE_VEHICLE",&vehicleCreate);
        host.resolve_native_name("VISE::_CREATE_PED",&pedCreate);
    }
    void renderClock(Inv& api,Clock clock,Clock now){
        if(phase==Phase::Kit)hud.prepare(*ui,now);
        if(on()&&clock<due)hud.draw(api,*ui,now,(due-clock+999)/1000);
    }
    void addTime(){if(on()){due+=600000;note("10 minutes added to this shift.");}}
    void end(Inv& api,Clock now){if(busy()&&phase!=Phase::Restore)beginRestore(api,now,"Shift ended.");}
    void start(Inv& api,Handle h,Clock now){
        if(busy()||!vehicleCreate||!jason(api,h)){note("Jason must be available to start a shift.");return;}
        patrol::Original disk{};uint64_t currentGeneration{};int present{};
        // VISE reads the loaded save image. Staging a deletion takes effect on disk
        // at the next save, so only a new generation may trigger recovery again.
        if(!registered||!saveRead(disk,currentGeneration,present)||!currentGeneration||currentGeneration!=generation){
            note("Waiting for the current story save.");return;
        }
        original={};player=h;
        vise::game::Player local(api);
        original.group=api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,h);
        original.wantedCap=local.max_wanted_level();original.wanted=local.get_wanted_level();
        if(!uniform.capture(api,h,original,true)||!original.valid()||!write(&original)){
            uniform.release(api);uniform.releaseCivilian(api);note("Your current outfit could not be preserved.");return;
        }
        int choice=patrol::roll(rng,3);if(choice==lastSite)choice=(choice+1+patrol::roll(rng,2))%3;
        lastSite=site=choice;returnPos=patrol::pos(api,h);returnHeading=api.call<float>(n::ENTITY::GET_ENTITY_HEADING,h);
        carQueued=pedQueued=kitOn=moved=false;stop.stops=stop.warnings=stop.citations=stop.escaped=0;
        phase=Phase::Depart;nextStart=now+250;deadline=now+38000;
        note("Reporting for duty.");
    }
    void interrupted(Inv& api){
        if(!busy())return;
        prompt.hide(*ui);changeRules(api,false);stop.menuOpen=stop.windowRequested=false;
        phase=Phase::Restore;nextWork=0;deadline=0;
    }
    void shutdown(Inv& api,bool safe){
        if(!ui)return;
        hud.release(*ui);prompt.hide(*ui);
        if(busy()&&safe){changeRules(api,false);clearWorld(api);uniform.release(api);
            if(patrol::alive(api,player)&&uniform.restore(api,player,original))write(nullptr);
            uniform.release(api);uniform.releaseCivilian(api);}
        // Save marker survives an unload so a replacement plugin can restore the outfit.
    }
    void tick(Inv& api,Handle h,Clock clock,bool menu,bool pressed){
        if(!ui)return;
        if(clock>=nextGeneration||!registered){
            nextGeneration=clock+1800;patrol::Original disk{};uint64_t gen{};int present{};
            if(saveRead(disk,gen,present)&&gen&&(!registered||gen!=generation)){
                if(registered){prompt.hide(*ui);changeRules(api,false);resetWorld();}
                registered=true;generation=gen;
                if(present){original=disk;phase=Phase::Restore;rulesOn=true;player=h;nextWork=0;deadline=0;}
            }
        }
        if(!busy())return;
        if(phase==Phase::Restore){
            if(menu||clock<nextWork||!jason(api,h))return;
            nextWork=clock+450;player=h;
            if(!deadline){
                if(original.wantedCap>0)api.invoke_void(n::PLAYER::SET_POLICE_IGNORE_PLAYER,player,false);
                if(api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,player)==Cop)
                    api.invoke_void(n::PED::SET_PED_RELATIONSHIP_GROUP_HASH,player,original.group);
                changeRules(api,false);clearWorld(api);uniform.release(api);deadline=clock+20000;
            }
            if(uniform.restore(api,player,original)&&write(nullptr)){
                uniform.release(api);uniform.releaseCivilian(api);phase=Phase::Off;log.log(VISE_LOG_INFO,"Cop Mode: civilian outfit restored");
            }else if(clock>deadline){deadline=clock+30000;nextWork=clock+2500;log.log(VISE_LOG_WARN,"Cop Mode: retrying civilian outfit restoration");}
            return;
        }
        if(h!=player){interrupted(api);return;}
        if(phase==Phase::Patrol && clock>=due){beginRestore(api,clock,"Shift complete.");return;}
        if(menu){prompt.hide(*ui);
            if(stop.menuOpen)stop.tick(api,*ui,player,clock);
            return;}
        if(phase==Phase::Patrol){
            if(clock>=nextRules){
                nextRules=clock+220;
                vise::game::Player local(api);
                if(local.get_wanted_level()>0)local.clear_wanted_level();
                if(local.max_wanted_level()!=0)local.set_max_wanted_level(0);
            }
            partner.tick(api,*ui,player,clock);stop.tick(api,*ui,player,clock);
            if(!stop.menuOpen)interactions(api,clock,pressed);
            return;
        }
        if(clock>deadline){beginRestore(api,clock,"Station unavailable. Returning to civilian duty.",true);return;}
        if(clock<nextWork)return;
        nextWork=clock+250;
        const Point place=patrol::stations[site].entrance;
        if(phase==Phase::Depart && clock>=nextStart){
            if(patrol::carOf(api,player).valid()){vise::game::Task(api).leave_any_vehicle(player);nextWork=clock+2200;return;}
            api.invoke_void(n::STREAMING::REQUEST_COLLISION_AT_COORD,place);
            api.invoke_void(n::PLAYER::START_PLAYER_TELEPORT,api.call<int>(n::PLAYER::GET_PLAYER_INDEX),place,0.f,false,false,true,false,false,false);
            moved=true;phase=Phase::Locate;
        }else if(phase==Phase::Locate){
            if(gap(patrol::pos(api,player),place)<24.f &&
                (!api.call<bool>(n::PLAYER::IS_PLAYER_TELEPORT_ACTIVE)||clock-nextStart>6500))streamStation(api,clock);
        }else if(phase==Phase::Kit){
            prepareCar(api);stationContact(api);
            if(!unit.valid())return;
            if(!fittingIssued){
                if(api.call<bool>(n::STREAMING::HAS_ANIM_DICT_LOADED,Fitting)){
                    vise_menu::anims::ScriptedAnimParams gesture{};
                    gesture.anim_dict_hash=Fitting;gesture.anim_clip_hash=Base;gesture.duration_ms=1650;
                    if(api.invoke_void(n::TASK::PLAY_ENTITY_SCRIPTED_ANIM,player,&gesture))fittingStarted=clock;
                }else if(clock-fittingRequested<2800)return;
                fittingIssued=true;
            }
            if(fittingStarted && clock-fittingStarted<650)return;
            if(!kitOn)kitOn=uniform.wear(api,player);
            if(kitOn&&unit.valid()){
                unlock(api,unit,previousUnitLock);changeRules(api,true);uniform.release(api);
                api.invoke_void(n::STREAMING::REMOVE_ANIM_DICT,Fitting);fittingRequested=0;
                due=clock+600000;phase=Phase::Patrol;note(patrol::stations[site].name);
            }
        }
    }
};
}
