#pragma once
#include "PatrolWorld.hpp"
#include "CrewWardrobe.hpp"

namespace story {
// Stage a single item in a private ped inventory. The title then creates its
// collectible from that exact inventory GUID, including the weapon variant.
class EquipmentDrops {
    uint64_t spawn{},give{};vise::Host log{nullptr};
    enum class Phase {Idle,Stream,Find,Grant,Equip,Drop};
    Phase phase=Phase::Idle;
    Handle helper{},owner{};Point destination{},stage{};
    std::vector<Handle> prior;
    Clock deadline{},next{};uint32_t item{};bool requested{};
    uint64_t generation{};
    void finish(Inv& api,UI& ui,const char* status){
        if(patrol::exists(api,helper))vise::game::Ped::delete_ped(api,helper);
        if(requested)api.invoke_void(n::STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED,CrewWardrobe::outfitModel);
        helper=owner={};prior.clear();phase=Phase::Idle;requested=false;
        log.log(VISE_LOG_INFO,status);patrol::toast(ui,"Equipment",status);
    }
public:
    bool busy()const{return phase!=Phase::Idle;}
    void setup(vise::Host host){
        log=host;host.resolve_native_name("VISE::_CREATE_PED",&spawn);
        host.resolve_native_name("VISE::_GIVE_ITEM_TO_PED",&give);
    }
    void queue(Inv& api,UI& ui,Handle ped,uint32_t spec,Clock now,uint64_t gen){
        if(phase!=Phase::Idle){patrol::toast(ui,"Equipment","Finish placing the current item first.");return;}
        if(!spawn||!give||!patrol::alive(api,ped))return;
        auto at=patrol::pos(api,ped);float angle=api.call<float>(n::ENTITY::GET_ENTITY_HEADING,ped);
        bool found=false;
        for(float side:{.55f,-.65f,1.1f}){
            auto spot=offset(at,angle,1.15f,side);
            auto hit=vise::game::World(api).get_ground_z_and_normal({spot.x,spot.y,at.z+.4f});
            if(!hit||std::abs(hit->z-at.z)>2.f||hit->normal.z<.62f)continue;
            destination={spot.x,spot.y,hit->z+.14f};found=true;break;
        }
        if(!found){patrol::toast(ui,"Equipment","Stand on level ground with space in front of you.");return;}
        owner=ped;item=spec;generation=gen;stage=destination;stage.z-=2.2f;
        phase=Phase::Stream;requested=true;next=0;deadline=now+18000;
        api.invoke_void(n::STREAMING::REQUEST_MODEL,CrewWardrobe::outfitModel);
    }
    void tick(Inv& api,UI& ui,Handle player,Clock now,uint64_t gen){
        if(phase==Phase::Idle||now<next)return;
        next=now+140;
        if(gen!=generation){helper={};finish(api,ui,"Placement cancelled after loading.");return;}
        if(now>deadline||player!=owner){finish(api,ui,"Item placement expired.");return;}
        if(phase==Phase::Stream){
            if(!api.call<bool>(n::STREAMING::HAS_MODEL_LOADED,CrewWardrobe::outfitModel))return;
            prior=patrol::nearby(api,stage,8.f,1);
            if(api.call<int>(spawn,CrewWardrobe::outfitModel,stage,0.f)==1)phase=Phase::Find;
            return;
        }
        if(phase==Phase::Find){
            for(auto h:patrol::nearby(api,stage,2.f,1)){
                if(h==player||std::find(prior.begin(),prior.end(),h)!=prior.end()||api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h)!=CrewWardrobe::outfitModel||gap(patrol::pos(api,h),stage)>1.9f)continue;
                helper=h;break;
            }
            if(!helper.valid())return;
            vise::game::Entity entity(api,helper);
            entity.set_visible(false);api.invoke_void(n::ENTITY::FREEZE_ENTITY_POSITION,helper,true);
            api.invoke_void(n::PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS,helper,true);
            phase=Phase::Grant;
        }
        if(!patrol::alive(api,helper)){finish(api,ui,"Item carrier was lost.");return;}
        auto weapon=vise::game::Weapon(api);
        if(phase==Phase::Grant){
            if(api.call<int>(give,helper,item,1)==1)phase=Phase::Equip;
            next=now+350;return;
        }
        if(phase==Phase::Equip){
            if(!weapon.ped_has(helper,item))return;
            weapon.equip(helper,item);phase=Phase::Drop;return;
        }
        if(weapon.current_weapon(helper).value_or(0)!=item){weapon.equip(helper,item);return;}
        alignas(16) std::array<uint32_t,16> guid{};
        if(!api.call<bool>(n::WEAPON::_GET_CURRENT_PED_WEAPON_GUID,helper,guid.data()))return;
        auto dropped=api.call<Handle>(n::WEAPON::_MAKE_PED_DROP_WEAPON_BY_GUID,helper,guid.data(),true,false);
        if(!patrol::exists(api,dropped)){finish(api,ui,"The game did not create a collectible.");return;}
        vise::game::Entity entity(api,dropped);
        entity.teleport(destination);entity.set_visible(true);
        finish(api,ui,"Item placed on the ground.");
    }
    void cancel(Inv& api,UI& ui){if(phase!=Phase::Idle)finish(api,ui,"Placement cancelled.");}
};
}
