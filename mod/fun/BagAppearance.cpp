#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../vendor/VISE09/vise-menu/scarlett_runtime.hpp"

namespace story {
namespace {
vise_menu::natives::Invoker wardrobeApi;
bool supported{};
vise::Host host{nullptr};
bool dress(vise::NativeHandle ped, uint32_t item){
    std::string reason;
    if(vise_menu::scarlett::dress_ped_live_items(wardrobeApi,ped,&item,1,&reason))return true;
    host.log(VISE_LOG_WARN,("Clothing bag: VISE wardrobe: "+reason).c_str());
    return false;
}
}
void setupBagAppearance(vise::Host h){
    host=h;const auto* api=h.get();supported=false;
    if(!api||api->size<offsetof(vise_host_api_v1,target_image)+sizeof(api->target_image)||!api->target_image)return;
    vise_target_image_info_v1 title{};title.size=sizeof title;
    if(api->target_image(api->ctx,&title)!=VISE_OK||!title.base_address||
       title.image_size!=0x0B06D000u||title.coff_timestamp!=0x6AF783D4u)return;
    vise_menu::scarlett::set_host_target_image(uintptr_t(title.base_address),title.image_size,title.coff_timestamp);
    wardrobeApi.bind(api);supported=true;
}
bool applyBagAppearance(vise::NativeHandle ped,uint32_t item){
    if(!supported)return false;
    __try {return dress(ped,item);}
    __except(EXCEPTION_EXECUTE_HANDLER){
        supported=false;host.log(VISE_LOG_WARN,"Clothing bag: VISE wardrobe unavailable in this session");return false;
    }
}
}

