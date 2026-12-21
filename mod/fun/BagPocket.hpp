#pragma once
#include "BagClothes.hpp"

namespace story {
// This pocket only changes the equipped flag on an existing inventory record.
// It never removes, spawns, gives, or copies an item. Identity is the save's
// 16-byte item GUID plus the catalog entry, never a world entity or slot index.
class BagPocket {
    static constexpr uint32_t Jason=0xC0000003u;
    static constexpr auto Empty=vise::game::joaat32("weapon_unarmed");
    static constexpr char Key[]="fun_bag_pocket";
    struct Slot {
        std::array<uint32_t,4> id{};
        uint32_t item{},category{};
        bool empty()const{return !(id[0]|id[1]|id[2]|id[3]);}
    };
    struct Payload {
        uint32_t magic=0x31504b42,version=1;
        std::array<Slot,3> slots{};
    };
    static_assert(sizeof(Payload)==80);
    Payload data{};
    uint64_t gen{};
    bool ready{};
    int pending=-1;
    bool taking{};
    Clock end{},check{};
    static bool valid(const Payload& x){
        if(x.magic!=Payload{}.magic||x.version!=1)return false;
        for(size_t i=0;i<x.slots.size();++i){
            auto& e=x.slots[i];
            if(e.empty()){if(e.item||e.category)return false;continue;}
            if(!e.item||!e.category||e.category==Empty)return false;
            for(size_t j=0;j<i;++j)if(x.slots[j].id==e.id)return false;
        }
        return true;
    }
    static bool entry(Inv& api,const Slot& slot,GarmentRecord& rec){
        if(slot.empty())return false;
        alignas(16) std::array<uint32_t,8> guid{};
        std::copy(slot.id.begin(),slot.id.end(),guid.begin());
        rec={};
        if(!api.call<bool>(0x3B546F7668FF1710ULL,Jason,guid.data(),rec.data.data(),false))return false;
        return std::memcmp(rec.data.data(),guid.data(),16)==0&&rec.id()!=0&&(!slot.item||slot.item==rec.id());
    }
    static bool mark(Inv& api,const Slot& slot,bool equip){
        alignas(16) std::array<uint32_t,8> guid{};
        std::copy(slot.id.begin(),slot.id.end(),guid.begin());
        return api.try_call<int>(n::INVENTORY::_INVENTORY_EQUIP_ITEM_WITH_GUID,
                                 Jason,guid.data(),equip,0u).has_value();
    }
    static auto current(Inv& api,Handle h){return vise::game::Weapon(api).current_weapon(h);}
    static bool held(Inv& api,Handle h,Slot& value){
        auto kind=current(api,h);
        if(!kind||!*kind||*kind==Empty||!api.call<bool>(n::WEAPON::IS_WEAPON_MELEE_WEAPON,*kind))return false;
        alignas(16) std::array<uint32_t,8> guid{};
        if(!api.call<bool>(n::WEAPON::_GET_CURRENT_PED_WEAPON_GUID,h,guid.data()))return false;
        std::copy_n(guid.begin(),4,value.id.begin());value.category=*kind;
        GarmentRecord rec;if(!entry(api,value,rec))return false;
        value.item=rec.id();return true;
    }
    bool write(UI& ui,const Payload& next){
        if(!ready||!valid(next)||!ui.save_data_set||
           ui.save_data_set(ui.ctx,Key,gen,reinterpret_cast<const char*>(&next),sizeof next)!=VISE_OK)return false;
        data=next;return true;
    }
    bool clear(UI& ui,int i){auto next=data;next.slots[i]={};return write(ui,next);}
    static const char* label(uint32_t hash){
        // Labels for the game's own item types. Unknown variants retain a stable slot.
        using vise::game::joaat32;
        switch(hash){
            case joaat32("weapon_hammer"):return "Hammer";
            case joaat32("weapon_sledgehammer"):return "Sledgehammer";
            case joaat32("weapon_clawhammer"):return "Claw hammer";
            case joaat32("weapon_crowbar"):return "Crowbar";
            case joaat32("weapon_bat"):return "Baseball bat";
            case joaat32("weapon_knife"):return "Knife";
            case joaat32("weapon_huntingknife"):return "Hunting knife";
            case joaat32("weapon_machete"):return "Machete";
            default:return "Hand item";
        }
    }
public:
    void load(UI& ui,uint64_t generation){
        if(ready&&gen==generation)return;
        gen=generation;pending=-1;ready=false;data={};
        if(!ui.save_data_get)return;
        uint64_t g{};int present{};uint32_t len{};Payload disk{};
        if(ui.save_data_get(ui.ctx,Key,&g,reinterpret_cast<char*>(&disk),sizeof disk,&len,&present)!=VISE_OK||g!=gen)return;
        if(!present){ready=true;return;}
        if(present==1&&len==sizeof disk&&valid(disk)){data=disk;ready=true;}
    }
    bool busy()const{return pending>=0;}
    void cancel(){pending=-1;}
    unsigned count()const{
        unsigned n=0;for(auto& x:data.slots)if(!x.empty())++n;return n;
    }
    std::string name(unsigned i)const{
        if(i>=3||data.slots[i].empty())return "Empty";
        return label(data.slots[i].category);
    }
    const char* action(UI& ui,Inv& api,Handle h,int number,Clock now){
        if(!ready)return "Pocket unavailable until the next save load.";
        if(busy())return "Finishing the last transfer.";
        int32_t mission=1;
        if(!ui.mission_flag_get||ui.mission_flag_get(ui.ctx,&mission)!=VISE_OK||mission)
            return "Pocket unavailable during a mission.";
        if(api.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,h)!=Jason)return "Switch to Jason.";
        if(number==0){
            Slot value{};
            if(!held(api,h,value))return "Hold an owned melee item to store it.";
            int open=-1;
            for(int i=0;i<3;++i){
                auto& slot=data.slots[i];
                if(slot.id==value.id){open=i;break;}
                if(slot.empty()&&open<0)open=i;
            }
            if(open<0)return "The side pocket is full.";
            auto next=data;next.slots[open]=value;
            if(!write(ui,next))return "Could not save this item.";
            if(!mark(api,value,false)){clear(ui,open);return "Storage not available for this item.";}
            pending=open;taking=false;
        }else{
            if(number<1||number>3)return "Choose a slot from 1 to 3.";
            int i=number-1;auto& slot=data.slots[i];
            if(slot.empty())return "Empty slot.";
            auto active=current(api,h);
            if(!active)return "Wait for the current action.";
            Slot existing{};
            if(*active&&*active!=Empty){
                if(held(api,h,existing)&&existing.id==slot.id&&clear(ui,i))return "Already in hand.";
                return "Free your hands first.";
            }
            GarmentRecord rec;
            if(!entry(api,slot,rec))return "Original item unavailable.";
            if(!api.call<bool>(n::WEAPON::IS_WEAPON_MELEE_WEAPON,slot.category))return "Item type changed.";
            if(!mark(api,slot,true))return "Item unavailable.";
            alignas(16) std::array<uint32_t,8> guid{};
            std::copy(slot.id.begin(),slot.id.end(),guid.begin());
            api.invoke_void(n::WEAPON::SET_CURRENT_PED_WEAPON_BY_GUID,h,guid.data(),true,0,false,false,4);
            pending=i;taking=true;
        }
        end=now+2200;check=now+140;return taking?"Retrieving item...":"Stowing item...";
    }
    const char* poll(UI& ui,Inv& api,Handle h,Clock now){
        if(!busy()||now<check)return nullptr;
        check=now+180;
        int i=pending;auto slot=data.slots[i];GarmentRecord rec{};
        bool found=entry(api,slot,rec);
        if(taking){
            Slot e{};
            if(found&&held(api,h,e)&&e.id==slot.id){
                pending=-1;
                return clear(ui,i)?"Item retrieved.":"Item in hand. Save unavailable.";
            }
        }else{
            auto active=current(api,h);
            if(found&&!rec.worn()&&active&&*active!=slot.category){
                pending=-1;return "Item stored.";
            }
        }
        if(now<end)return nullptr;
        pending=-1;
        if(!taking&&found){
            auto active=current(api,h);
            if(active&&*active==slot.category){
                mark(api,slot,true);clear(ui,i);return "The game kept this item in hand.";
            }
        }
        return "Transfer unconfirmed. Item reference retained.";
    }
};
}
