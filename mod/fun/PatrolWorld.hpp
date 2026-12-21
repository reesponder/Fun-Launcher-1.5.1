#pragma once
#include "Crew.hpp"
#include <random>

namespace story::patrol {
inline bool exists(Inv& api,Handle h){return h.valid() && api.call<bool>(n::ENTITY::DOES_ENTITY_EXIST,h);}
inline bool alive(Inv& api,Handle h){return exists(api,h) && !api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,h);}
inline Point pos(Inv& api,Handle h){return api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,h,true);}
inline bool officer(Inv& api,Handle h){return alive(api,h) && api.call<bool>(n::PED::_IS_PED_A_COP,h);}
inline Handle carOf(Inv& api,Handle h){return api.call<Handle>(n::PED::GET_VEHICLE_PED_IS_USING,h,false);}
inline void idleTasks(Inv& api,Handle h){if(alive(api,h))vise::game::Task(api).clear_ped_tasks(h);}
inline void release(Inv& api,Handle h){if(exists(api,h))api.invoke_void(n::ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED,&h);}
inline void toast(UI& ui,const char* title,const char* body){
    uint32_t id{};if(ui.notice_show)ui.notice_show(ui.ctx,VISE_GAMEUI_NOTICE_TOAST,title,body,0,4,nullptr,0,&id);
}
inline std::vector<Handle> nearby(Inv& api,Point at,float radius,int kind){
    std::vector<Handle> result;
    auto set=api.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
    if(!set || !api.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*set))return result;
    if(api.try_call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,at,radius,*set,kind).value_or(-1)>=0){
        int count=std::clamp(api.call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*set),0,100);
        for(int i=0;i<count;++i){
            auto ref=api.try_call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*set);
            if(!ref)continue;
            auto h=api.call<Handle>(kind==2?n::MISC::_GET_VEHICLE_FROM_INDEXED_ITEM:n::MISC::_GET_PED_FROM_INDEXED_ITEM,*ref);
            if(exists(api,h))result.push_back(h);
        }
    }
    api.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,*set);
    return result;
}
struct Prompt {
    std::string label;Handle subject{};
    void hide(UI&){subject={};label.clear();}
    bool use(UI&,const char* text,Handle who,bool hotkey){
        label=text;subject=who;
        return hotkey && *text;
    }
};
inline int roll(std::mt19937& rng,int max){return std::uniform_int_distribution<int>(0,max-1)(rng);}
struct Station {const char* name; Point entrance;};
inline constexpr Station stations[]={
    {"Vice City Police Department",{-1279.56f,-1409.61f,3.8f}},
    {"Hamlet Police Department",{-2644.80f,-3518.20f,11.0f}},
    {"Vice-Dale Police Department",{-793.5f,804.2f,5.6f}}
};
constexpr uint64_t Stanier=0xBF0A70C52349C98Full;
constexpr uint32_t Livery=0x8BDE041Cu;
inline bool patrolCar(Inv& api,Handle h,Handle assigned){
    if(!alive(api,h))return false;
    if(h==assigned)return true;
    const auto model=api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h);
    return model==0xAB8A9425D879B1C4ull||model==0xE72C86983FEF4C16ull||
           (model==Stanier&&api.call<int>(n::VEHICLE::GET_VEHICLE_CLASS,h)==18);
}
}
