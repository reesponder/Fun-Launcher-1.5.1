#pragma once
#include "BagLook.hpp"
#include "../vendor/VISE09/vise-menu/wardrobe_catalog_data.hpp"

namespace story {
namespace catalog = vise_menu::wardrobe_catalog;
inline const catalog::WardrobeCatalogItem* garment(uint32_t hash) {
    auto item = catalog::find_wardrobe_item(hash);
    return item && item->category_idx <= 28 && item->category_idx != 27 &&
           catalog::item_matches_gender(*item, true) ? item : nullptr;
}

// Public inventory native output layout used by the VISE wardrobe catalog browser.
struct alignas(16) GarmentRecord {
    std::array<uint8_t,128> data{};
    uint32_t word(size_t index) const {
        uint32_t result{};
        std::memcpy(&result,data.data()+index,sizeof result);
        return result;
    }
    bool worn() const { return data[0x28] != 0; }
    uint32_t id() const { return word(0x10); }
};
class BagClothes {
    static constexpr uint32_t Jason=0xC0000003u;
    static constexpr uint64_t Read=0x3B546F7668FF1710ULL, Child=0xD4C7C4BB3265B7A0ULL;
    struct alignas(16) Guid { uint64_t words[4]{}; };
    static Guid guid(const GarmentRecord& rec, unsigned offset=0) {
        Guid value;
        std::memcpy(value.words,rec.data.data()+offset,16);
        return value;
    }
    bool record(Inv& api,const Guid& key,GarmentRecord& rec) const {
        rec={};
        return api.call<bool>(Read,Jason,key.words,rec.data.data(),false);
    }
    bool child(Inv& api,const GarmentRecord& parent,uint32_t index,GarmentRecord& rec) const {
        auto key=guid(parent);
        rec={};
        return api.call<bool>(Child,Jason,key.words,index,rec.data.data());
    }
    bool find(Inv& api,uint32_t hash,GarmentRecord& result) const {
        auto candidate=api.try_call<Handle>(n::INVENTORY::_INVENTORY_FIND_GUID_FROM_ITEMID,Jason,hash);
        if(candidate){
            Guid key{{candidate->lo,candidate->hi,0,0}};
            if(record(api,key,result) && result.id()==hash) return true;
        }
        // Some builds resolve the item only under the character's wardrobe container.
        Guid empty{},key{};
        if(!api.call<bool>(n::INVENTORY::INVENTORY_GET_GUID_FROM_ITEMID,Jason,empty.words,
                            0x350BCC77u,0x3DABBFA7u,key.words)) return false;
        GarmentRecord root;
        if(!record(api,key,root)) return false;
        for(int i=0;i<8;++i){
            auto parent=guid(root,0x14);
            if(!(parent.words[0]|parent.words[1]))break;
            if(!record(api,parent,root))return false;
        }
        for(unsigned i=0;i<std::min(64u,root.word(0x38));++i){
            GarmentRecord character;
            if(!child(api,root,i,character)||character.id()!=0x4F31C2D3u)continue;
            for(unsigned j=0;j<std::min(256u,character.word(0x38));++j){
                GarmentRecord closet;
                if(!child(api,character,j,closet)||closet.id()!=0x350BCC77u)continue;
                bool male=false, found=false;
                for(unsigned k=0;k<std::min(8192u,closet.word(0x38));++k){
                    GarmentRecord item;
                    if(!child(api,closet,k,item))continue;
                    male |= item.id()==0x28B9713Fu;
                    if(item.id()==hash){result=item;found=true;}
                    if(male&&found)return true;
                }
            }
        }
        return false;
    }
    static bool conflicts(const GarmentRecord& a,const GarmentRecord& b){
        auto left=garment(a.id()),right=garment(b.id());
        if(!left||!right||a.id()==b.id())return false;
        auto full=[](unsigned cat){return cat>=7 && cat<=9;};
        auto clothes=[](unsigned cat){return cat<=14;};
        auto l=left->category_idx,r=right->category_idx;
        return l==r || (a.word(0x24)&&a.word(0x24)==b.word(0x24)) ||
               (full(l)&&clothes(r)) || (full(r)&&clothes(l));
    }
    static void setWorn(Inv& api,const Guid& key,bool value){
        (void)api.try_call<int>(n::INVENTORY::_INVENTORY_EQUIP_ITEM_WITH_GUID,Jason,key.words,value,0u);
    }
    BagLook look;
    bool appearanceApplied{},removing{};
    Guid target{};
    uint32_t targetHash{};
    Handle wearer{};
    Clock expires{};
public:
    uint64_t count{},get{},has{};
    void setup(vise::Host host){
        look.setup(host);
        host.resolve_native_name("VISE::_WARDROBE_ITEM_COUNT",&count);
        host.resolve_native_name("VISE::_WARDROBE_GET_ITEM",&get);
        host.resolve_native_name("VISE::_WARDROBE_HAS_ITEM",&has);
    }
    bool owned(Inv& api,uint32_t hash)const{
        return garment(hash)&&has&&api.call<bool>(has,Jason,hash);
    }
    bool busy()const{return targetHash!=0;}
    void cancel(){look.forget();targetHash=0;wearer={};appearanceApplied=false;}
    void finish(Inv& api){look.release(api);cancel();}
    bool snapshot(Inv& api,Handle h,std::vector<uint32_t>& items)const{return look.snapshot(api,h,items);}
    const char* toggle(Inv& api,Handle ped,uint32_t hash,Clock now){
        if(busy())return "Another change is in progress.";
        if(!owned(api,hash))return "This item is no longer in Jason's wardrobe.";
        GarmentRecord selected;
        if(!find(api,hash,selected))return "The wardrobe could not locate this garment.";
        std::vector<uint32_t> live;
        removing=look.snapshot(api,ped,live)?std::find(live.begin(),live.end(),hash)!=live.end():selected.worn();
        if(!look.start(api,ped,hash,removing))
            return removing?"The game could not remove this garment.":"The game could not load this garment.";
        target=guid(selected);
        // Keep the old clothing equipped until the game accepts and confirms the replacement.
        appearanceApplied=false;
        targetHash=hash;wearer=ped;expires=now+7500;
        return removing?"Taking off garment...":"Changing clothes...";
    }
    const char* poll(Inv& api,Handle ped,bool allowPresetChange,Clock now){
        if(!busy())return nullptr;
        if(ped!=wearer){finish(api);return nullptr;}
        if(!appearanceApplied){
            if(!look.ready(api,ped)){
                if(now<expires)return nullptr;
                finish(api);return "The garment did not finish loading.";
            }
            appearanceApplied=true;setWorn(api,target,!removing);expires=now+3500;
        }
        GarmentRecord selected;
        if(!record(api,target,selected)||selected.id()!=targetHash||selected.worn()==removing){
            if(now<expires)return nullptr;
            finish(api);return "The game did not confirm the change.";
        }
        // Same native record and conflict rules as the stock wardrobe trainer. Walk only
        // this item's parent and keep body, other categories and story mission overrides.
        auto parent=guid(selected,0x14);
        GarmentRecord closet;
        if(!removing&&record(api,parent,closet)&&closet.id()==0x350BCC77u){
            for(unsigned i=0;i<std::min(8192u,closet.word(0x38));++i){
                GarmentRecord old;
                if(child(api,closet,i,old)&&old.worn()&&conflicts(old,selected))setWorn(api,guid(old),false);
            }
        }
        if(allowPresetChange){
            constexpr uint32_t JasonCharacter=0x072B3FF4u;
            if(api.call<uint32_t>(0x8213FCAC2369AA2BULL,JasonCharacter))
                api.invoke_void(0x12E2F421D207632DULL,JasonCharacter,0u);
            if(api.call<uint32_t>(0xC876053467457493ULL,ped))
                (void)api.try_call<bool>(0x047A20AA90AD25A6ULL,ped,0u);
        }
        const auto message=removing?"Garment returned to bag.":"Garment equipped.";
        finish(api);return message;
    }
};
}
