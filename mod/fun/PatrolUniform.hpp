#pragma once
#include "PatrolWorld.hpp"
#include "CrewWardrobe.hpp"

namespace story::patrol {
// Only plain item/variant pairs go into a save. Engine collection and entity handles
// belong to the live session and must never be reused after a story load.
struct Original {
    uint32_t version=1, count{},group{};int32_t wantedCap{},wanted{};
    std::array<uint64_t,128> items{};
    bool valid()const{return version==1 && count>=2 && count<=items.size() && wantedCap>=0 && wantedCap<=6 && wanted>=0 && wanted<=6;}
};
class Uniform {
    static constexpr uint32_t None=0xffffffffu;
    uint64_t readItem{},load{},request{};
    uint32_t collection=None, civilian=None;
    Handle kit{};
    bool streamed=false;
    static bool valid(uint32_t c){return (c&0xffff)!=0xffff;}
    void clearCollection(Inv& api){if(valid(collection))api.invoke_void(n::MISC::_RELEASE_OUTFIT_COLLECTION,collection);collection=None;streamed=false;}
    bool copy(Inv& api,Handle ped){
        return api.call<bool>(n::MISC::_COPY_PED_OUTFIT_TO_COLLECTION,ped,collection) ||
               api.call<bool>(n::MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION,ped,collection);
    }
    bool newCollection(Inv& api){
        clearCollection(api);collection=api.try_call<uint32_t>(n::MISC::_REQUEST_OUTFIT_COLLECTION).value_or(None);
        return valid(collection);
    }
public:
    void setup(vise::Host host){
        host.resolve_native_name("VISE::_GET_OUTFIT_COLLECTION_ITEM",&readItem);
        host.resolve_native_name("VISE::_LOAD_OUTFIT_COLLECTION",&load);
        host.resolve_native_name("VISE::_REQUEST_MODEL_OUTFIT",&request);
    }
    bool capture(Inv& api,Handle ped,Original& out,bool keep=false){
        if(!request||!load||!readItem||!newCollection(api)||!copy(api,ped))return false;
        out.count=0;
        while(out.count<out.items.size()){
            auto pair=api.call<uint64_t>(readItem,collection,out.count);
            if(!pair)break;
            out.items[out.count++]=pair;
        }
        const bool ok=out.count>=2 && !api.call<uint64_t>(readItem,collection,out.count);
        if(ok && keep && api.call<bool>(load,collection)){
            civilian=collection;collection=None;
        }
        clearCollection(api);return ok&&(!keep||valid(civilian));
    }
    bool prepare(Inv& api){
        kit=api.call<Handle>(request,CrewWardrobe::outfitModel,CrewWardrobe::outfitPreset);return kit.valid();
    }
    bool wear(Inv& api,Handle ped){
        if(!kit.valid() || !api.call<bool>(n::MISC::_HAS_OUTFIT_REQUEST_LOADED,kit))return false;
        if(!streamed){
            if(!newCollection(api)||!copy(api,ped))return false;
            for(auto piece:CrewWardrobe::pieces)
                if(!api.call<bool>(n::MISC::_INSERT_OUTFIT_COLLECTION_ITEM,collection,piece))return false;
            streamed=api.call<bool>(load,collection);
        }
        return apply(api,ped);
    }
    bool restore(Inv& api,Handle ped,const Original& old){
        if(valid(civilian)){
            const auto look=api.call<Handle>(n::MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION,civilian);
            return look.valid() && api.call<bool>(n::MISC::_HAS_OUTFIT_REQUEST_LOADED,look)
                && api.call<bool>(n::INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED,ped,look,false);
        }
        if(!streamed){
            if(!newCollection(api))return false;
            for(size_t i=0;i<old.count;++i)
                if(!api.call<bool>(n::MISC::_INSERT_OUTFIT_COLLECTION_ITEM,collection,old.items[i]))return false;
            streamed=api.call<bool>(load,collection);
        }
        return apply(api,ped);
    }
    bool apply(Inv& api,Handle ped){
        if(!streamed)return false;
        auto look=api.call<Handle>(n::MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION,collection);
        return look.valid() && api.call<bool>(n::MISC::_HAS_OUTFIT_REQUEST_LOADED,look)
               && api.call<bool>(n::INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED,ped,look,false);
    }
    void release(Inv& api){
        clearCollection(api);if(kit.valid())api.invoke_void(n::MISC::_RELEASE_OUTFIT_REQUEST,kit);kit={};
    }
    void releaseCivilian(Inv& api){
        if(valid(civilian))api.invoke_void(n::MISC::_RELEASE_OUTFIT_COLLECTION,civilian);
        civilian=None;
    }
    void forget(){civilian=collection=None;kit={};streamed=false;}
};
}
