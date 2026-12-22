#pragma once
namespace story {
void setupBagAppearance(vise::Host);
bool applyBagAppearance(Handle,uint32_t);
// Outfit collections own their asynchronous streaming request. Retain the collection
// until the player has accepted the look, including while the menu is closed.
class BagLook {
    static constexpr uint32_t None=0xffffffffu;
    uint64_t load{},itemAt{};
    bool directlyApplied{};
    uint32_t collection=None;
    vise::Host logger{nullptr};
    static bool valid(uint32_t c){return (c&0xffffu)!=0xffffu;}
    bool copy(Inv& api,Handle ped,uint32_t c)const{
        return api.call<bool>(n::MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION,ped,c) ||
               api.call<bool>(n::MISC::_COPY_PED_OUTFIT_TO_COLLECTION,ped,c);
    }
    void trace(const char* stage,uint32_t hash,int count)const{
        char line[128]{};
        std::snprintf(line,sizeof line,"Clothing bag: live outfit %s, item %08x, original pieces %d",stage,hash,count);
        logger.log(VISE_LOG_INFO,line);
    }
public:
    void setup(vise::Host host){
        setupBagAppearance(host);logger=host;host.resolve_native_name("VISE::_LOAD_OUTFIT_COLLECTION",&load);
        host.resolve_native_name("VISE::_GET_OUTFIT_COLLECTION_ITEM",&itemAt);
    }
    void release(Inv& api){
        if(valid(collection))api.invoke_void(n::MISC::_RELEASE_OUTFIT_COLLECTION,collection);
        collection=None;directlyApplied=false;
    }
    void forget(){collection=None;directlyApplied=false;}
    bool snapshot(Inv& api,Handle ped,std::vector<uint32_t>& items)const{
        items.clear();
        if(!itemAt)return false;
        const auto c=api.try_call<uint32_t>(n::MISC::_REQUEST_OUTFIT_COLLECTION).value_or(None);
        if(!valid(c))return false;
        if(api.call<bool>(n::MISC::_COPY_PED_OUTFIT_TO_COLLECTION,ped,c)){
            for(int i=0;i<192;++i){
                const auto pair=api.call<uint64_t>(itemAt,c,i);
                if(!pair)break;
                items.push_back(uint32_t(pair));
            }
        }
        api.invoke_void(n::MISC::_RELEASE_OUTFIT_COLLECTION,c);
        return !items.empty()&&items.size()<192;
    }
    bool start(Inv& api,Handle ped,uint32_t hash,bool remove){
        release(api);
        if(!remove&&applyBagAppearance(ped,hash)){
            directlyApplied=true;trace("applied by VISE wardrobe",hash,0);return true;
        }
        if(!load||!itemAt)return false;
        collection=api.try_call<uint32_t>(n::MISC::_REQUEST_OUTFIT_COLLECTION).value_or(None);
        if(!valid(collection))return false;
        const bool copied=remove?api.call<bool>(n::MISC::_COPY_PED_OUTFIT_TO_COLLECTION,ped,collection):copy(api,ped,collection);
        if(!copied){trace("cannot copy",hash,0);release(api);return false;}
        int count=0;bool already=false;
        for(;count<192;++count){
            auto pair=api.call<uint64_t>(itemAt,collection,count);
            if(!pair)break;
            if(uint32_t(pair)==hash)already=true;
        }
        // Never replace a complete outfit with an empty clone or only an accessory.
        if(count<2||count==192){trace("incomplete base",hash,count);release(api);return false;}
        if(remove&&(!already||!api.call<bool>(n::MISC::_REMOVE_OUTFIT_COLLECTION_ITEM,collection,hash))){
            trace("item not removable",hash,count);release(api);return false;
        }
        if(!remove&&!already&&!api.call<bool>(n::MISC::_INSERT_OUTFIT_COLLECTION_ITEM,collection,uint64_t(hash))){
            trace("item not accepted",hash,count);release(api);return false;
        }
        if(!api.call<bool>(load,collection)){trace("stream rejected",hash,count);release(api);return false;}
        trace("streaming",hash,count);return true;
    }
    bool ready(Inv& api,Handle ped)const{
        if(directlyApplied)return true;
        if(!valid(collection))return false;
        auto look=api.call<Handle>(n::MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION,collection);
        return look.valid()&&api.call<bool>(n::MISC::_HAS_OUTFIT_REQUEST_LOADED,look)&&
            api.call<bool>(n::INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED,ped,look,false);
    }
};
}
