#pragma once
#include "BagClothes.hpp"
#include "../vendor/VISE09/vise-menu/weapon_catalog.hpp"

namespace story {
// Stow changes an inventory record and explicitly holsters the hand. Retrieval draws by GUID.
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
        uint32_t magic=0x31504b42,version=2;
        std::array<Slot,4> slots{};
    };
    static_assert(sizeof(Payload)==104);
    Payload data{};
    vise::Host logger{nullptr};
    uint64_t gen{};
    bool ready{};
    int pending=-1;
    bool taking{},issued{},retried{};
    Clock end{},check{},retryAt{};
    static bool valid(const Payload& x){
        if(x.magic!=Payload{}.magic||x.version!=2)return false;
        for(size_t i=0;i<x.slots.size();++i){
            auto& e=x.slots[i];
            if(e.empty()){if(e.item||e.category)return false;continue;}
            if(!e.item||!e.category||e.category==Empty)return false;
            for(size_t j=0;j<i;++j)if(x.slots[j].id==e.id)return false;
        }
        return true;
    }
    static bool decode(Payload& disk,uint32_t len){
        if(len==sizeof(Payload)-sizeof(Slot)&&disk.version==1){
            disk.slots.back()={};
            disk.version=2;
        }else if(len!=sizeof(Payload))return false;
        return valid(disk);
    }
    static bool entry(Inv& api,const Slot& slot,GarmentRecord& rec){
        if(slot.empty())return false;
        alignas(16) std::array<uint32_t,8> guid{};
        std::copy(slot.id.begin(),slot.id.end(),guid.begin());
        rec={};
        if(!api.call<bool>(0x3B546F7668FF1710ULL,Jason,guid.data(),rec.data.data(),false))return false;
        return std::memcmp(rec.data.data(),guid.data(),16)==0&&rec.id()!=0&&(!slot.item||slot.item==rec.id());
    }
    static void mark(Inv& api,const Slot& slot,bool equip){
        alignas(16) std::array<uint32_t,8> guid{};
        std::copy(slot.id.begin(),slot.id.end(),guid.begin());
        // This is an asynchronous request. Only the subsequent inventory/hand read confirms it.
        (void)api.try_call<int>(n::INVENTORY::_INVENTORY_EQUIP_ITEM_WITH_GUID,
                                Jason,guid.data(),equip,0u);
    }
    static uint32_t unarmed(Inv& api,Handle h){
        const auto key=api.call<uint32_t>(n::WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH,h);
        return key?key:Empty;
    }
    static const vise_menu::WeaponKeyEntry* lookup(uint32_t hash){
        for(const auto& row:vise_menu::kWeaponCatalog)if(row.key==hash)return &row;
        return nullptr;
    }
    enum class Kind {Other,Melee,Gun};
    static Kind type(Inv& api,uint32_t hash){
        if(!hash||hash==Empty)return Kind::Other;
        if(auto row=lookup(hash)){
            const std::string_view cat=row->category;
            if(cat=="weap_cat_melee")return Kind::Melee;
            if(cat!="weap_cat_explosives"&&cat!="weap_cat_tools_sports"&&cat!="weap_cat_heavy")return Kind::Gun;
        }
        if(api.call<bool>(n::WEAPON::IS_WEAPON_A_GUN,hash))return Kind::Gun;
        if(api.call<bool>(n::WEAPON::IS_WEAPON_MELEE_WEAPON,hash))return Kind::Melee;
        return Kind::Other;
    }
    struct Hand {Slot slot{};bool free{};};
    static Hand hand(Inv& api,Handle h){
        Hand held{};
        alignas(16) std::array<uint32_t,4> id{};
        const auto weapon=vise::game::Weapon(api).current_weapon(h);
        const auto empty=unarmed(api,h);
        if(weapon&&(!*weapon||*weapon==Empty||*weapon==empty)){
            held.free=true;return held;
        }
        // Some grips expose a primary attachment before the current-GUID query updates.
        // Match the exact instance against Jason's inventory before ever offering storage.
        for(int source=0;source<2;++source){
            id={};
            const bool found=source==0?api.call<bool>(n::WEAPON::_GET_CURRENT_PED_WEAPON_GUID,h,id.data()):
                api.call<bool>(n::WEAPON::GET_PED_WEAPON_GUID_AT_ATTACH_POINT,h,id.data(),0,false);
            if(!found)continue;
            const auto spec=api.call<uint32_t>(n::WEAPON::_GET_WEAPONTYPE_OF_PED_WEAPON_GUID,h,id.data());
            Slot slot{id,0,weapon.value_or(spec)};
            GarmentRecord row;
            if(entry(api,slot,row)){
                slot.item=row.id();
                if(weapon&&lookup(*weapon)&&lookup(spec)&&spec!=*weapon&&slot.item!=*weapon)continue;
                if(!lookup(slot.category)&&lookup(slot.item))slot.category=slot.item;
                if(slot.category&&slot.category!=empty&&slot.category!=Empty){
                    held.slot=slot;return held;
                }
            }
        }
        if(!weapon&&!api.call<Handle>(n::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX,h,0).valid()){
            held.free=!api.call<bool>(n::WEAPON::_IS_PED_HOLDING_WEAPON_AT_ATTACH_POINT,h,0);
        }
        return held;
    }
    bool write(UI& ui,const Payload& next){
        if(!ready||!valid(next)||!ui.save_data_set||
           ui.save_data_set(ui.ctx,Key,gen,reinterpret_cast<const char*>(&next),sizeof next)!=VISE_OK)return false;
        data=next;return true;
    }
    bool clear(UI& ui,int i){auto next=data;next.slots[i]={};return write(ui,next);}
public:
    void setup(vise::Host host){logger=host;}
    struct Offer {int slot=-1;bool holding{};const char* reason="";};
    void load(UI& ui,uint64_t generation){
        if(ready&&gen==generation)return;
        gen=generation;pending=-1;ready=false;data={};
        if(!ui.save_data_get)return;
        uint64_t g{};int present{};uint32_t len{};Payload disk{};
        if(ui.save_data_get(ui.ctx,Key,&g,reinterpret_cast<char*>(&disk),sizeof disk,&len,&present)!=VISE_OK||g!=gen)return;
        if(!present){ready=true;return;}
        if(present==1&&decode(disk,len)){data=disk;ready=true;}
    }
    bool busy()const{return pending>=0;}
    void cancel(){pending=-1;}
    bool occupied(int i)const{return i>=0&&i<4&&!data.slots[i].empty();}
    std::string name(int i)const{
        if(!occupied(i))return "Empty";
        auto& slot=data.slots[i];
        if(auto row=lookup(slot.category))return row->display;
        if(auto row=lookup(slot.item))return row->display;
        char value[32];std::snprintf(value,sizeof value,"%s %08X",i==3?"Firearm":"Melee item",slot.category);
        return value;
    }
private:
    Offer offerFor(Inv& api,const Slot& held)const{
        if(held.empty())return {};
        const auto kind=type(api,held.category);
        if(kind==Kind::Other)return {-1,true,"This item does not fit in the bag."};
        if(!ready)return {-1,true,"Waiting for pocket save data."};
        const int begin=kind==Kind::Gun?3:0,limit=kind==Kind::Gun?4:3;
        for(const auto& s:data.slots)if(s.id==held.id)return {-1,true,"Already in the bag. Select it to retrieve."};
        for(int i=begin;i<limit;++i)if(!occupied(i))return {i,true,""};
        return {-1,true,kind==Kind::Gun?"Firearm pocket full (1/1).":"Melee pocket full (3/3)."};
    }
    void begin(int index,bool retrieve,Clock now){
        pending=index;taking=retrieve;issued=retried=false;check=now;retryAt=now+800;end=now+3800;
    }
public:
    Offer offer(Inv& api,Handle h)const{
        const auto held=hand(api,h);
        if(held.slot.empty()&&!held.free)return {-1,true,"Waiting for a storable item in hand."};
        return offerFor(api,held.slot);
    }
    const char* store(UI& ui,Inv& api,Handle h,Clock now){
        if(busy())return "Finishing the last transfer.";
        const auto held=hand(api,h).slot;auto offer=offerFor(api,held);
        if(offer.slot<0)return offer.holding?offer.reason:"Hold a melee weapon or a firearm.";
        GarmentRecord row;if(!entry(api,held,row))return "The item is no longer in hand.";
        auto next=data;next.slots[offer.slot]=held;
        if(!write(ui,next))return "Could not save this item.";
        begin(offer.slot,false,now);
        if(row.worn())mark(api,held,false);
        return "Stowing item...";
    }
    const char* retrieve(UI& ui,Inv& api,Handle h,int i,Clock now){
        if(busy())return "Finishing the last transfer.";
        if(!ready||!occupied(i))return "That pocket is empty.";
        const auto& slot=data.slots[i];const auto held=hand(api,h);
        if(held.slot.id==slot.id)return clear(ui,i)?"Item already in hand.":"Could not update the bag.";
        if(!held.free)return "Store or holster the item in your hand first.";
        GarmentRecord row;if(!entry(api,slot,row))return "The original item is unavailable.";
        begin(i,true,now);
        if(!row.worn())mark(api,slot,true);
        return "Retrieving item...";
    }
    const char* poll(UI& ui,Inv& api,Handle h,Clock now){
        if(!busy()||now<check)return nullptr;
        check=now+100;
        int i=pending;auto slot=data.slots[i];GarmentRecord row;
        const auto held=hand(api,h);
        bool original=entry(api,slot,row),same=!held.slot.empty()&&held.slot.id==slot.id;
        if(original&&taking&&same){
            pending=-1;return clear(ui,i)?"Item retrieved.":"Item in hand. Select it to update the bag.";
        }
        if(original&&!taking&&!same&&(held.free||!held.slot.empty())&&!row.worn()){
            pending=-1;return "Item stored.";
        }
        if(now>=end){
            char details[208]{};
            std::snprintf(details,sizeof details,"Clothing bag: %s timeout, slot=%d item=%08X spec=%08X record=%d equipped=%d hand=%08X handsFree=%d",
                taking?"retrieve":"stow",i,slot.item,slot.category,int(original),int(original&&row.worn()),held.slot.category,int(held.free));
            logger.log(VISE_LOG_WARN,details);
            pending=-1;
            if(original&&!taking&&same){
                if(!row.worn())mark(api,slot,true);
                return clear(ui,i)?"Stow cancelled. Item is still in hand.":"Item in hand. Select it to update the bag.";
            }
            if(original&&!taking&&!same&&row.worn()&&(held.free||!held.slot.empty())){
                return clear(ui,i)?"Item holstered. The game kept it in your loadout.":"Could not update the bag.";
            }
            if(original&&taking&&!same&&row.worn())mark(api,slot,false);
            return "Transfer unconfirmed. Select the stored item to retry.";
        }
        if(!original||(taking&&!same&&!held.free))return nullptr;
        // Allow the inventory queue to acknowledge stow before changing the grip.
        // Some titles only update the row when the hand changes, so bound the wait.
        if(!taking&&same&&row.worn()&&!issued&&now+450<retryAt)return nullptr;
        if(!issued||(now>=retryAt&&!retried)){
            if(issued)retried=true;
            issued=true;
            if(taking){
                if(!row.worn()&&retried)mark(api,slot,true);
                alignas(16) auto id=slot.id;
                api.invoke_void(n::WEAPON::SET_CURRENT_PED_WEAPON_BY_GUID,h,id.data(),true,0,false,false,4);
            }else{
                if(same)vise::game::Weapon(api).equip(h,unarmed(api,h));
                if(row.worn()&&retried)mark(api,slot,false);
            }
        }
        return nullptr;
    }
};
}
