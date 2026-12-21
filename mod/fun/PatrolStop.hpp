#pragma once
#include "PatrolWorld.hpp"

namespace story::patrol {
class TrafficStop {
public:
    enum class Phase {Idle,Shoulder,Braking,AtWindow,Fleeing,Writing};
    Phase phase=Phase::Idle;
    Handle car{},driver{},candidate{},cruiser{};
    std::string name,licence,registration,reply,plate,detail;
    bool windowRequested{},menuOpen{};
    unsigned stops{},warnings{},citations{},escaped{};
private:
    vise::Host log{nullptr};
    Clock phaseAt{},nextSearch{},nextBrake{},nextConversation{},nextEscape{};
    Point shoulder{};
    bool changedSiren{},driverBlocked{},heldBrake{},writingCitation{};
    bool usable(Inv& api)const{
        return alive(api,car)&&alive(api,driver)&&api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,car,-1)==driver;
    }
    void brake(Inv& api,Clock now){
        phase=Phase::Braking;phaseAt=now;nextBrake=now+1800;
        api.invoke_void(n::VEHICLE::BRING_VEHICLE_TO_HALT,car,6.f,4500,false,false);
        api.invoke_void(n::TASK::TASK_VEHICLE_TEMP_ACTION,driver,car,27,2200);
    }
    void signalled(Inv& api,UI& ui,Handle playerCar,Handle chosen,Clock now,std::mt19937& rng){
        car=chosen;driver=api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,car,-1);cruiser=playerCar;
        if(!usable(api)){car=driver=cruiser={};return;}
        phaseAt=now;candidate={};++stops;detail.clear();
        static constexpr const char* first[]={"Avery","Jordan","Taylor","Cameron","Riley","Morgan","Casey","Alex","Sam","Drew","Jamie","Reese"};
        static constexpr const char* last[]={"Moreno","Brooks","Hart","Ortega","Nguyen","Bell","Reed","Costa","Lane","Park","Torres","Ellis"};
        name=std::string(first[roll(rng,12)])+" "+last[roll(rng,12)];
        licence=roll(rng,10)<8?"Valid":"Expired";
        registration=roll(rng,10)<9?"Current":"Renewal overdue";
        static constexpr const char* answers[]={"I'm heading home from work.","I was on my way to meet a friend.","I'm just out running errands.","I'm visiting family in town."};
        reply=answers[roll(rng,4)];
        char doc[24]{};std::snprintf(doc,sizeof doc,"LD-%06u",unsigned(roll(rng,1000000)));plate=doc;
        changedSiren=!api.call<bool>(n::VEHICLE::IS_VEHICLE_SIREN_ON,cruiser);
        if(changedSiren)api.invoke_void(n::VEHICLE::_SET_EMERGENCY_VEHICLE_SIREN_STATE,cruiser,2,0,0);
        const bool flees=roll(rng,100)>=80;
        api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,driver,true);
        driverBlocked=true;
        if(flees){
            phase=Phase::Fleeing;nextEscape=now+4500;
            auto officerPed=api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,cruiser,-1);
            if(!alive(api,officerPed)||!api.invoke_void(n::TASK::TASK_VEHICLE_MISSION_PED_TARGET,
                   driver,car,officerPed,8,28.f,0x00100014u,-1.f,-1.f,true))
                api.invoke_void(n::TASK::TASK_VEHICLE_DRIVE_WANDER,driver,car,28.f,0x00100014u,false);
            toast(ui,"Dispatch","Driver refusing to stop.");return;
        }
        const Point current=pos(api,car);
        const float heading=api.call<float>(n::ENTITY::GET_ENTITY_HEADING,car);
        const auto side=vise::game::Path(api).position_by_side_of_road_rad(offset(current,heading,15.f,0.f),heading);
        if(side && gap(side->pos,current)<38.f && std::abs(side->pos.z-current.z)<3.f){
            shoulder=side->pos;phase=Phase::Shoulder;
            api.invoke_void(n::TASK::TASK_VEHICLE_DRIVE_TO_COORD,driver,car,shoulder,6.f,0,
                api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,car),786603,2.4f,1.f);
        }else {log.log(VISE_LOG_INFO,"Cop Mode: no suitable shoulder, stopping in lane");brake(api,now);}
        toast(ui,"Dispatch","Vehicle signalled. Approach the driver's window once stopped.");
    }
public:
    void setup(vise::Host host){log=host;}
    bool idle()const{return phase==Phase::Idle;}
    Handle findCar(Inv& api,Handle ped,Handle patrol,Clock now,bool refresh=false){
        if(refresh)nextSearch=0;
        if(now<nextSearch && alive(api,candidate))return candidate;
        if(now<nextSearch)return {};
        nextSearch=now+450;candidate={};
        const auto origin=pos(api,patrol);
        float best=42.f;
        for(auto h:nearby(api,origin,42.f,2)){
            if(h==patrol||!alive(api,h))continue;
            auto occupant=api.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,h,-1);
            if(!alive(api,occupant)||occupant==ped||officer(api,occupant)||api.call<int>(n::VEHICLE::GET_VEHICLE_CLASS,h)==18)continue;
            const auto p=pos(api,h);
            if(std::abs(p.z-origin.z)>3.f)continue;
            const float distance=gap(p,origin);
            if(distance<best){best=distance;candidate=h;}
        }
        return candidate;
    }
    void finish(Inv& api,Handle ped){
        if(phase==Phase::Writing && alive(api,ped))idleTasks(api,ped);
        if(exists(api,car)&&phase!=Phase::Fleeing){
            api.invoke_void(n::VEHICLE::STOP_BRINGING_VEHICLE_TO_HALT,car);
            if(heldBrake)api.invoke_void(n::VEHICLE::SET_VEHICLE_HANDBRAKE,car,false);
        }
        if(usable(api)){
            if(driverBlocked)api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,driver,false);
            api.invoke_void(n::TASK::TASK_VEHICLE_DRIVE_WANDER,driver,car,12.f,786603,false);
        }else if(driverBlocked&&alive(api,driver))api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,driver,false);
        if(changedSiren&&exists(api,cruiser))api.invoke_void(n::VEHICLE::_SET_EMERGENCY_VEHICLE_SIREN_STATE,cruiser,0,0,0);
        abandon();
    }
    void abandon(){
        phase=Phase::Idle;car=driver=candidate=cruiser={};menuOpen=windowRequested=false;
        changedSiren=driverBlocked=heldBrake=false;nextSearch=nextConversation=0;detail.clear();
    }
    void start(Inv& api,UI& ui,Handle patrol,Handle h,Clock now,std::mt19937& rng){if(idle())signalled(api,ui,patrol,h,now,rng);}
    bool atWindow(Inv& api,Handle ped)const{
        if(phase!=Phase::AtWindow||!usable(api)||carOf(api,ped).valid())return false;
        auto window=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,car,Point{-1.f,.35f,.2f});
        return gap(pos(api,ped),window)<=3.1f;
    }
    void tick(Inv& api,UI& ui,Handle ped,Clock now){
        if(idle())return;
        if(!usable(api)){finish(api,ped);toast(ui,"Traffic stop","Contact lost. Stop closed.");return;}
        const float dist=gap(pos(api,car),pos(api,ped));
        if((phase==Phase::Fleeing&&dist>150.f)||dist>220.f){if(phase==Phase::Fleeing)++escaped;finish(api,ped);toast(ui,"Dispatch","Vehicle out of range. Stop closed.");return;}
        if(phase==Phase::Fleeing){
            float speed=api.call<float>(n::ENTITY::GET_ENTITY_SPEED,car);
            if(now-phaseAt>2200 && speed<.45f && dist<15.f && !carOf(api,ped).valid())brake(api,now);
            else if(now>=nextEscape && speed<.6f){
                nextEscape=now+9000;
                auto here=pos(api,car),origin=pos(api,ped);
                Point away{here.x-origin.x,here.y-origin.y,0.f};
                float len=std::hypot(away.x,away.y);
                if(len>.5f){
                    auto node=vise::game::Pathfind(api).closest_vehicle_node({here.x+away.x*130.f/len,here.y+away.y*130.f/len,here.z});
                    if(node)api.invoke_void(n::TASK::TASK_VEHICLE_DRIVE_TO_COORD,driver,car,node->pos,26.f,1,
                        api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,car),0x00100014u,4.f,5.f);
                }
            }
            return;
        }
        if(phase==Phase::Shoulder){
            const bool arrived=gap(pos(api,car),shoulder)<4.f;
            if(arrived||now-phaseAt>7500){
                log.log(VISE_LOG_INFO,arrived?"Cop Mode: braking at the shoulder":"Cop Mode: shoulder approach timed out, braking in lane");
                brake(api,now);
            }
        }
        if(phase==Phase::Braking){
            if(api.call<float>(n::ENTITY::GET_ENTITY_SPEED,car)<.38f){
                if(!api.call<bool>(n::VEHICLE::_IS_VEHICLE_HANDBRAKE_ON,car)){
                    heldBrake=true;api.invoke_void(n::VEHICLE::SET_VEHICLE_HANDBRAKE,car,true);
                }
                api.invoke_void(n::TASK::TASK_VEHICLE_TEMP_ACTION,driver,car,27,30000);
                phase=Phase::AtWindow;nextBrake=now+1800;
            }else if(now>=nextBrake)brake(api,now);
        }
        if(phase==Phase::AtWindow && now>=nextBrake){
            if(!api.call<bool>(n::VEHICLE::_IS_VEHICLE_HANDBRAKE_ON,car)){
                heldBrake=true;api.invoke_void(n::VEHICLE::SET_VEHICLE_HANDBRAKE,car,true);
            }
            api.invoke_void(n::VEHICLE::BRING_VEHICLE_TO_HALT,car,1.f,4500,false,false);
            nextBrake=now+1800;
        }
        if(phase==Phase::Writing && now-phaseAt>2400){
            if(writingCitation)++citations;else ++warnings;
            log.log(VISE_LOG_INFO,writingCitation?"Cop Mode: citation issued":"Cop Mode: warning issued");
            finish(api,ped);toast(ui,"Traffic stop",writingCitation?"Citation issued. Driver released.":"Warning issued. Driver released.");
        }
    }
    void select(Inv& api,UI& ui,Handle ped,int row,Clock now){
        if(!atWindow(api,ped)){menuOpen=false;return;}
        if(row==5){finish(api,ped);toast(ui,"Traffic stop","Driver released.");return;}
        if(row==3||row==4){
            writingCitation=row==4;phase=Phase::Writing;phaseAt=now;menuOpen=false;
            api.invoke_void(n::TASK::TASK_START_SCENARIO_IN_PLACE_HASH,ped,0xD5BA327Du,2300,true,0u,
                api.call<float>(n::ENTITY::GET_ENTITY_HEADING,ped),false);
            return;
        }
        if(now>=nextConversation){
            api.invoke_void(n::TASK::TASK_LOOK_AT_ENTITY,driver,ped,3500,0,2,0);
            nextConversation=now+800;
        }
        if(row==0)detail=name+"  |  License: "+licence;
        else if(row==1)detail=plate+"  |  Registration: "+registration;
        else detail=name+": "+reply;
    }
};
}
