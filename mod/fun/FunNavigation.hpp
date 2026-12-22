#pragma once
#include "Menu.hpp"
#include "Crew.hpp"

namespace story {
class FunNavigation {
    bool visible{},primed{},blurOwned{};
    std::array<bool,4> previous{};
    Clock repeat{};
    static constexpr uint32_t Blur=vise::game::joaat32("HUD_PauseMenu");
    static bool keyboard(int key){return (GetAsyncKeyState(key)&0x8000)!=0;}
    static bool control(Inv& api,std::initializer_list<uint32_t> family){
        for(auto action:family)if(api.call<bool>(n::PAD::IS_CONTROL_PRESSED,0,action))return true;
        return false;
    }
public:
    bool open()const{return visible;}
    void enter(Inv& api){
        if(visible)return;
        visible=true;primed=false;repeat=0;
        if(!api.call<bool>(n::GRAPHICS::_IS_ANIMPOSTFX_STACKHASH_PLAYING,Blur))
            blurOwned=api.invoke_void(n::GRAPHICS::_PLAY_ANIMPOSTFX_STACKHASH,Blur);
    }
    void leave(Inv& api){
        if(blurOwned)api.invoke_void(n::GRAPHICS::_STOP_ANIMPOSTFX_STACKHASH,Blur);
        blurOwned=visible=primed=false;
    }
    void capture(Inv& api)const{
        using vise::game::joaat32;
        // Front-end directions remain readable on pads. Block their gameplay
        // equivalents only while the tile sheet owns focus.
        static constexpr uint32_t actions[]={joaat32("INPUT_ATTACK"),joaat32("INPUT_AIM"),joaat32("INPUT_PAUSE"),
            joaat32("INPUT_FRONTEND_PAUSE"),joaat32("INPUT_FRONTEND_PAUSE_ALTERNATE"),joaat32("INPUT_PHONE"),
            joaat32("INPUT_JUMP"),joaat32("INPUT_SPRINT"),joaat32("INPUT_ENTER"),joaat32("INPUT_VEH_EXIT"),
            joaat32("INPUT_MOVE_LR"),joaat32("INPUT_MOVE_UD"),joaat32("INPUT_LOOK_LR"),joaat32("INPUT_LOOK_UD"),
            joaat32("INPUT_OPEN_WHEEL_MENU"),joaat32("INPUT_MELEE_ATTACK_LIGHT"),joaat32("INPUT_MELEE_ATTACK_HEAVY"),
            joaat32("INPUT_CONTEXT"),joaat32("INPUT_RELOAD"),0x4D8FB4C1u,0xB2F377E8u};
        for(auto action:actions)api.invoke_void(n::PAD::DISABLE_CONTROL_ACTION,0,action,true);
    }
    Input read(Inv& api,Clock now,bool focus){
        if(!focus){primed=false;return Input::None;}
        // VISE's UI kit reads game-menu, script-pad and front-end bindings on pad zero.
        const std::array<bool,4> held{
            keyboard(VK_ESCAPE)||keyboard(VK_BACK)||control(api,{0x308588E6,0x22A3B800,0x156F7119}),
            keyboard(VK_RETURN)||control(api,{0x43DBF61F,0x37933367,0xC7B5340A}),
            keyboard(VK_UP)||control(api,{0x911CB09E,0x0DC15ADD,0x6319DB71}),
            keyboard(VK_DOWN)||control(api,{0x4403F97F,0xB1DA5574,0x05CA7C52})};
        auto old=previous;previous=held;
        if(!primed){primed=true;repeat=now+380;return Input::None;}
        if(held[0]&&!old[0])return Input::Back;
        if(held[1]&&!old[1])return Input::Select;
        if(held[2]!=held[3]){
            int k=held[2]?2:3;
            if(!old[k]||now>=repeat){repeat=now+(old[k]?100:380);return k==2?Input::Prev:Input::Next;}
        }
        return Input::None;
    }
};
}
