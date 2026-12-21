#pragma once
#include "PatrolWorld.hpp"

namespace story::patrol {
class Partner {
    Handle playerGroup{},previousGroup{},lastCar{},defending{};
    bool madeGroup{};
    uint32_t previousRelation{};
    Clock nextOrder{},lostSince{},nextThreat{};
    enum class Task {None,Follow,Board,Leave} order=Task::None;
public:
    Handle ped{};
    bool recruit(Inv& api,Handle player,Handle who){
        if(ped.valid()||who==player||!officer(api,who))return false;
        previousRelation=api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,who);
        previousGroup=api.call<Handle>(n::PED::GET_PED_GROUP_INDEX,who);
        playerGroup=api.call<Handle>(n::PED::GET_PED_GROUP_INDEX,player);
        if(!playerGroup.valid()){
            playerGroup=api.call<Handle>(n::PED::CREATE_GROUP);madeGroup=playerGroup.valid();
            if(madeGroup)api.invoke_void(n::PED::SET_PED_AS_GROUP_LEADER,player,playerGroup,true);
        }
        if(!playerGroup.valid())return false;
        ped=who;api.invoke_void(n::PED::SET_PED_AS_GROUP_MEMBER,ped,playerGroup);
        api.invoke_void(n::PED::SET_PED_RELATIONSHIP_GROUP_HASH,ped,api.call<uint32_t>(n::PED::GET_PED_RELATIONSHIP_GROUP_HASH,player));
        return true;
    }
    void dismiss(Inv& api){
        if(alive(api,ped)){
            if(order!=Task::None||defending.valid())idleTasks(api,ped);
            if(api.call<Handle>(n::PED::GET_PED_GROUP_INDEX,ped)==playerGroup)
                api.invoke_void(n::PED::REMOVE_PED_FROM_GROUP,ped);
            if(previousGroup.valid()&&api.call<bool>(n::PED::DOES_GROUP_EXIST,previousGroup))
                api.invoke_void(n::PED::SET_PED_AS_GROUP_MEMBER,ped,previousGroup);
            api.invoke_void(n::PED::SET_PED_RELATIONSHIP_GROUP_HASH,ped,previousRelation);
        }
        if(madeGroup && playerGroup.valid())api.invoke_void(n::PED::REMOVE_GROUP,playerGroup);
        *this=Partner{};
    }
    void tick(Inv& api,UI& ui,Handle player,Clock now){
        if(!ped.valid())return;
        if(!alive(api,ped)){dismiss(api);toast(ui,"Partner","Partner unavailable.");return;}
        const float distance=gap(pos(api,ped),pos(api,player));
        if(distance>180.f){
            if(!lostSince)lostSince=now;
            if(now-lostSince>15000){dismiss(api);toast(ui,"Partner","Separated from patrol. Partner released.");}
            return;
        }
        lostSince=0;
        // Leave the group's native response to a threat in control.
        if(alive(api,defending)&&api.call<bool>(n::PED::IS_PED_IN_COMBAT,ped,defending))return;
        if(now>=nextThreat && distance<35.f && !carOf(api,ped).valid()){
            nextThreat=now+800;defending={};
            for(auto other:nearby(api,pos(api,player),22.f,1)){
                if(other==ped||other==player||!alive(api,other))continue;
                bool engaged=api.call<bool>(n::PED::IS_PED_IN_COMBAT,other,player);
                bool melee=api.call<bool>(n::PED::IS_PED_IN_MELEE_COMBAT,other) &&
                          api.call<Handle>(n::PED::GET_MELEE_TARGET_FOR_PED,other)==player;
                if(!engaged&&!melee)continue;
                defending=other;
                if(!api.call<bool>(n::PED::IS_PED_IN_COMBAT,ped,other))
                    api.invoke_void(n::TASK::TASK_COMBAT_PED,ped,other,0u,16,6000,0);
                order=Task::None;nextOrder=now+1500;return;
            }
        }
        if(api.call<bool>(n::PED::IS_PED_IN_COMBAT,ped,Handle{})||api.call<bool>(n::PED::IS_PED_IN_MELEE_COMBAT,ped)||
           api.call<bool>(n::PED::IS_PED_SHOOTING,ped))return;
        const auto ride=carOf(api,player), aboard=carOf(api,ped);
        if(ride==aboard && ride.valid()){order=Task::None;return;}
        if(ride!=lastCar){order=Task::None;nextOrder=0;lastCar=ride;}
        if(now<nextOrder)return;
        if(aboard.valid()){
            if(api.call<float>(n::ENTITY::GET_ENTITY_SPEED,aboard)>2.f)return;
            api.invoke_void(n::TASK::TASK_LEAVE_VEHICLE,ped,aboard,0,0);
            order=Task::Leave;nextOrder=now+4500;return;
        }
        if(ride.valid()){
            const int count=std::clamp(api.call<int>(n::VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS,ride),0,16);
            for(int i=0;i<count;++i)if(api.call<bool>(n::VEHICLE::IS_VEHICLE_SEAT_FREE,ride,i,false)){
                api.invoke_void(n::TASK::TASK_ENTER_VEHICLE,ped,ride,13000,i,1.8f,1);
                order=Task::Board;nextOrder=now+13000;return;
            }
            nextOrder=now+1200;return;
        }
        if(distance>4.f){api.invoke_void(n::TASK::TASK_GO_TO_ENTITY,ped,player,12500,2.4f,1.6f);order=Task::Follow;nextOrder=now+3500;}
        else {order=Task::None;nextOrder=now+500;}
    }
};
}
