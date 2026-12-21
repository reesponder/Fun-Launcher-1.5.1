#pragma once
#include <vise_game.hpp>
#include <array>

namespace story {
struct CrewWardrobe {
    using Api=vise::game::NativeInvoker;
    using Ped=vise::NativeHandle;
    // The complete model outfit and six variant/item pairs in the VISE 0.9.1 cookbook.
    static constexpr uint64_t outfitModel=0x9A48388B0AD1E29Full;
    static constexpr uint32_t outfitPreset=0xDC7E739Bu, none=0xffffffffu;
    static constexpr std::array<uint64_t,6> pieces{
        0x44E21C9003B49E0Full,0x1E2F08344EFA7DCEull,0x44E21C90B324B7E8ull,
        0x8B3A54BCB7591832ull,0x44E21C909774A3ABull,0x44E21C9004E13C86ull};
    uint64_t requestModel{},readItem{},loadCollection{};
    Ped outfit{};
    uint64_t nextRequest{},requestedAt{},nextCheck{};
    bool streamed{};
    std::array<uint64_t,24> wornPieces{};
    size_t wornCount{};
    struct Fit { uint32_t collection=none; Ped look{}; uint64_t next{},builtAt{}; bool dressed{},triedPreset{},triedWorn{}; };
    std::array<Fit,10> fits{};

    void setup(vise::Host host){
        host.resolve_native_name("VISE::_REQUEST_MODEL_OUTFIT",&requestModel);
        host.resolve_native_name("VISE::_GET_OUTFIT_COLLECTION_ITEM",&readItem);
        host.resolve_native_name("VISE::_LOAD_OUTFIT_COLLECTION",&loadCollection);
    }
    void warm(Api& api,uint64_t now){
        if(streamed||now<nextCheck)return;
        nextCheck=now+400;
        if(outfit.valid()){
            if(api.call<bool>(vise::natives::MISC::_HAS_OUTFIT_REQUEST_LOADED,outfit)){streamed=true;return;}
            if(now-requestedAt<15000)return;
            api.invoke_void(vise::natives::MISC::_RELEASE_OUTFIT_REQUEST,outfit);outfit={};
        }
        if(!outfit.valid()&&requestModel&&now>=nextRequest){
            outfit=api.call<Ped>(requestModel,outfitModel,outfitPreset);nextRequest=now+1200;requestedAt=now;
        }
    }
    static bool valid(uint32_t c){return (c&0xffffu)!=0xffffu;}
    void rememberClothing(Api& api,Ped source){
        namespace m=vise::natives::MISC;
        wornCount=0;
        if(!readItem)return;
        auto c=api.try_call<uint32_t>(m::_REQUEST_OUTFIT_COLLECTION).value_or(none);
        if(!valid(c))return;
        if(api.call<bool>(m::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION,source,c)){
            std::array<uint64_t,180> original{},remaining{};
            auto snapshot=[&](auto& rows){
                size_t size=0;
                while(size<rows.size()){
                    auto pair=api.call<uint64_t>(readItem,c,int(size));
                    if(!pair)break;
                    rows[size++]=pair;
                }
                return size;
            };
            const size_t total=snapshot(original);
            for(auto tag:{"shirts_full","shirts","coats","jackets","tops"})
                api.invoke_void(m::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG,c,vise::game::joaat32(tag));
            const size_t noTop=snapshot(remaining);
            for(auto tag:{"pants","trousers","shorts"})
                api.invoke_void(m::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG,c,vise::game::joaat32(tag));
            const size_t noPants=snapshot(remaining);
            for(auto tag:{"boots","shoes"})
                api.invoke_void(m::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG,c,vise::game::joaat32(tag));
            const size_t bare=snapshot(remaining);
            if(noTop<total&&noPants<noTop&&total-bare<=wornPieces.size()){
                for(size_t i=0;i<total;++i){
                    bool kept=false;
                    for(size_t j=0;j<bare;++j)if(original[i]==remaining[j])kept=true;
                    if(!kept)wornPieces[wornCount++]=original[i];
                }
            }
        }
        api.invoke_void(m::_RELEASE_OUTFIT_COLLECTION,c);
    }
    void clear(Api& api,Fit& f){
        if(valid(f.collection))api.invoke_void(vise::natives::MISC::_RELEASE_OUTFIT_COLLECTION,f.collection);
        f.collection=none;f.look={};
    }
    void release(Api& api){
        for(auto& f:fits)clear(api,f);
        if(outfit.valid())api.invoke_void(vise::natives::MISC::_RELEASE_OUTFIT_REQUEST,outfit);
        outfit={};
    }
    int count(Api& api,uint32_t c,unsigned& uniformBits){
        uniformBits=0;
        for(int i=0;i<180;++i){
            auto pair=api.call<uint64_t>(readItem,c,i);
            if(!pair)return i;
            for(size_t j=0;j<pieces.size();++j)
                if(uint32_t(pair)==uint32_t(pieces[j]))uniformBits|=1u<<j;
        }
        return 180;
    }
    bool clothed(Api& api,Ped ped){
        namespace m=vise::natives::MISC;
        if(!readItem)return false;
        auto c=api.try_call<uint32_t>(m::_REQUEST_OUTFIT_COLLECTION).value_or(none);
        if(!valid(c))return false;
        bool ok=false;
        if(api.call<bool>(m::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION,ped,c)||
           api.call<bool>(m::_COPY_PED_OUTFIT_TO_COLLECTION,ped,c)){
            unsigned bits=0;int before=count(api,c,bits);
            ok=bits==63;
            if(!ok&&before>=2){
                // Probe a disposable copy. The NPC's costume is never stripped.
                for(auto tag:{"shirts_full","shirts","coats","jackets","tops"})
                    api.invoke_void(m::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG,c,vise::game::joaat32(tag));
                int withoutTop=count(api,c,bits);
                for(auto tag:{"pants","trousers","shorts"})
                    api.invoke_void(m::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG,c,vise::game::joaat32(tag));
                ok=withoutTop<before&&count(api,c,bits)<withoutTop;
            }
        }
        api.invoke_void(m::_RELEASE_OUTFIT_COLLECTION,c);
        return ok;
    }
    bool dress(Api& api,int index,Ped ped,uint64_t now){
        namespace m=vise::natives::MISC;
        auto& f=fits[index];
        if(f.dressed||now<f.next)return f.dressed;
        f.next=now+1100+index*17;
        if(clothed(api,ped)){f.dressed=true;clear(api,f);return true;}
        const bool tryWorn=wornCount&&!f.triedWorn&&!valid(f.collection);
        if(!tryWorn&&!f.triedPreset&&!valid(f.collection)){
            // This preset belongs to the actual spawned model. A setter return alone never confirms clothing.
            f.triedPreset=true;
            api.call<bool>(vise::natives::PED::_SET_PRESET_OUTFIT_FOR_PED,ped,outfitPreset);
            return false;
        }
        if(!tryWorn&&!valid(f.collection)&&!streamed)return false;
        if(valid(f.collection)&&now-f.builtAt>9000){clear(api,f);f.triedPreset=false;}
        if(!valid(f.collection)){
            f.builtAt=now;
            f.collection=api.try_call<uint32_t>(m::_REQUEST_OUTFIT_COLLECTION).value_or(none);
            if(!valid(f.collection))return false;
            if(!api.call<bool>(m::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION,ped,f.collection)&&
               !api.call<bool>(m::_COPY_PED_OUTFIT_TO_COLLECTION,ped,f.collection)){clear(api,f);return false;}
            if(tryWorn)f.triedWorn=true;
            const uint64_t* items=tryWorn?wornPieces.data():pieces.data();
            const size_t total=tryWorn?wornCount:pieces.size();
            for(size_t j=0;j<total;++j){
                auto piece=items[j];
                if(!api.call<bool>(m::_INSERT_OUTFIT_COLLECTION_ITEM,f.collection,piece)){
                    clear(api,f);
                    if(streamed)api.call<bool>(vise::natives::INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED,ped,outfit,false);
                    return false;
                }
            }
            if(!loadCollection||!api.call<bool>(loadCollection,f.collection)){clear(api,f);return false;}
        }
        if(!f.look.valid())f.look=api.call<Ped>(m::_GET_APPEARANCE_OF_OUTFIT_COLLECTION,f.collection);
        if(f.look.valid()&&api.call<bool>(m::_HAS_OUTFIT_REQUEST_LOADED,f.look))
            api.call<bool>(vise::natives::INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED,ped,f.look,false);
        return false; // Verify on a later tick before showing this actor.
    }
};
}
