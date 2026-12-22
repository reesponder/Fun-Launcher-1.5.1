#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <vise_game.hpp>
#include <vise/game_ui.hpp>
#include <bit>
#include <cmath>
#include <cstdio>
#include <array>
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <optional>
#include <vector>

namespace {
namespace n = vise::natives;
using vise::game::NativeInvoker;
using vise::game::Streaming;
using vise::game::World;
using vise::game::Entity;
using vise::Vec3;

struct Destination { const char* name; Vec3 location; };
// Surface anchors from VISE's Leonida 1.0.2.1 landmark catalog. Z only seeds streaming.
constexpr Destination places[] = {
    {"Vice City Central Coast", {-1102.213f, 789.837f, 4.38f}},
    {"Vice Keys Waterfront",   {-2275.58f, -5708.98f, 4.33f}},
    {"Grassrivers",            {-4495.0f, -3739.0f, 5.0f}},
    {"Port Gellhorn",          {-6373.7f, 3844.0f, 16.6f}},
    {"Mount Kalaga",           {-2868.0f, 6081.0f, 154.0f}}
};
Destination savedDestination{};
char savedName[72]{};
const Destination* readDestination(unsigned index) {
    if(index>=1 && index<=std::size(places))return &places[index-1];
    if(index<6 || index>15)return nullptr;
    wchar_t file[MAX_PATH]{};
    DWORD length=GetModuleFileNameW(nullptr,file,MAX_PATH);
    auto slash=std::wcsrchr(file,L'\\');
    constexpr wchar_t suffix[]=L"plugins\\FunStartingLocations.tsv";
    if(!length || length>=MAX_PATH || !slash || slash-file+1+std::size(suffix)>MAX_PATH)return nullptr;
    std::wcscpy(slash+1,suffix);
    auto f=_wfopen(file,L"rb");
    if(!f)return nullptr;
    const Destination* result=nullptr;
    unsigned expected=1,slot{};
    Vec3 point{};
    char line[256];
    while(std::fgets(line,sizeof line,f) && expected<=10) {
        if(std::sscanf(line,"%u\t%f\t%f\t%f\t%70[^\r\n]",&slot,&point.x,&point.y,&point.z,savedName)!=5 ||
            slot!=expected++ || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z) ||
            std::abs(point.x)>=30000 || std::abs(point.y)>=30000 || std::abs(point.z)>=4000)break;
        if(slot+5==index) {savedDestination={savedName,point};result=&savedDestination;break;}
    }
    std::fclose(f);
    return result;
}
constexpr Vec3 offsets[] = {{}, {3,0,0}, {-3,0,0}, {0,3,0}, {0,-3,0},
                            {6,6,0}, {-6,6,0}, {6,-6,0}, {-6,-6,0}, {12,0,0}, {-12,0,0}, {0,12,0}, {0,-12,0}, {18,12,0}, {-18,-12,0}};
enum class Stage { Waiting, Streaming, Verify, Done };
vise::Host host(nullptr);
vise_handle_t token{};
NativeInvoker inv;
const Destination* destination{};
Stage stage = Stage::Waiting;
vise::NativeHandle player{};
Vec3 landing{};
ULONGLONG nextCheck{}, readySince{}, phaseStart{};
int candidate = -1, confirmations{};
bool ownScene{}, ownFocus{}, ownHd{}, ownFade{}, registered{}, fleetPlaced{};
ULONGLONG progressAt{};
vise::NativeHandle carrier{};
constexpr auto fadeTag = vise::game::joaat32("FUN_ARRIVAL");
void reveal() {
    if (ownFade) inv.invoke_void(n::CAMERA::_REVOKE_SCREEN_FADE_OUT,fadeTag,350,0);
    ownFade=false;
}

#include "FunGarage.hpp"
garage::Fleet fleet;

void releaseStreaming() {
    Streaming stream(inv);
    if (ownScene) stream.load_scene_stop();
    if (ownFocus) stream.clear_focus();
    if (ownHd) inv.invoke_void(n::STREAMING::CLEAR_HD_AREA);
    ownHd=false;
    ownFocus = ownScene = false;
}

void finish(const char* reason) {
    releaseStreaming();
    reveal();
    SetEnvironmentVariableW(L"FUN_ARRIVAL", nullptr);
    stage = Stage::Done;
    char line[180];
    std::snprintf(line, sizeof(line), "Fun Arrival: %s - %s", destination->name, reason);
    host.log(VISE_LOG_INFO, line);
}

bool playable(const Entity& actor) {
    if (!actor.exists() || actor.is_entity_dead() ||
        inv.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS)) return false;
    const auto id = inv.try_call<int32_t>(n::PLAYER::GET_PLAYER_INDEX).value_or(-1);
    // A stationary, controllable Jason can have no gameplay camera flag.
    return id>=0 && inv.call<bool>(n::PLAYER::IS_PLAYER_PLAYING, id) &&
        !inv.call<bool>(n::ANIMSCENE::_IS_CUTSCENE_PLAYING) &&
        inv.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED, actor.handle())==0xC0000003u;
}

bool findSurface() {
    const auto center = destination->location;
    World world(inv);
    for (int i = 0; i < int(std::size(offsets)); ++i) {
        Vec3 probe{center.x + offsets[i].x, center.y + offsets[i].y, center.z + 2.0f};
        auto hit = world.ground_z_and_normal(probe);
        if (!hit || !std::isfinite(hit->z) || !std::isfinite(hit->normal.z) ||
            hit->normal.z < 0.78f || hit->z < -0.5f || std::abs(hit->z - center.z) > (destination==&savedDestination?3.5f:12.0f)) continue;
        probe.z = hit->z + 3.0f;
        alignas(16) float water[4]{};
        auto wet = inv.try_call<bool>(n::WATER::GET_WATER_HEIGHT_NO_WAVES, probe, &water[0]);
        if (!wet || (*wet && (!std::isfinite(water[0]) || water[0] > hit->z + 0.1f))) continue;
        probe.z = hit->z + 0.6f;
        if (!inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_POSITION, probe)) continue;
        if (candidate != i || std::abs(probe.z - landing.z) > 0.15f) confirmations = 0;
        candidate = i;
        landing = probe;
        return ++confirmations >= 3;
    }
    confirmations = 0;
    return false;
}

void VISE_CALL tick(void*, double) {
    const auto now = GetTickCount64();
    fleet.tick(now,stage==Stage::Done || fleetPlaced,stage==Stage::Verify && fleetPlaced);
    if (stage==Stage::Done || now<nextCheck) return;
    nextCheck=now+100;
    const Entity actor(inv,inv.call<vise::NativeHandle>(n::PLAYER::PLAYER_PED_ID));
    Streaming stream(inv);
    if (stage==Stage::Waiting) {
        if (!playable(actor) || inv.call<bool>(n::DLC::GET_IS_LOADING_SCREEN_ACTIVE)) {
            if(ownFade)reveal();
            return;
        }
        const auto seat=inv.call<vise::NativeHandle>(n::PED::GET_VEHICLE_PED_IS_USING,actor.handle(),false);
        if (seat.valid() && inv.call<vise::NativeHandle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,seat,-1)!=actor.handle()) return;
        if (!ownFade) {
            ownFade=inv.invoke_void(n::CAMERA::_INITIATE_SCREEN_FADE_OUT,fadeTag,0,0,0,0,false,0,0);
            phaseStart=now;
        }
        if (stream.is_load_scene_active()) {
            if (now-phaseStart>18000) return finish("story streaming remained busy, kept save position");
            return;
        }
        if (!stream.set_focus_pos_and_vel(destination->location)) return finish("streaming focus unavailable");
        player=actor.handle();
        carrier=seat.valid()?seat:player;
        ownFocus=true;
        ownHd=inv.invoke_void(n::STREAMING::SET_HD_AREA,destination->location,100.f);
        stream.request_collision_at_coord(destination->location);
        ownScene=stream.load_scene_start_sphere(destination->location,100.f);
        stage=Stage::Streaming;
        phaseStart=now;
        host.log(VISE_LOG_INFO,"Fun Arrival: destination prefetch started");
        return;
    }
    if (!playable(actor) || actor.handle()!=player || !Entity(inv,carrier).exists()) {
        releaseStreaming();
        reveal();
        if (fleetPlaced) return finish("story resumed control after landing");
        stage=Stage::Waiting;
        readySince=0; confirmations=0; candidate=-1;
        return;
    }
    if (stage==Stage::Streaming) {
        stream.request_collision_at_coord(destination->location);
        if (now-phaseStart>22000) return finish("destination did not stream any safe landing");
        bool sceneReady=ownScene && stream.is_load_scene_loaded();
        if (now>=progressAt) {
            progressAt=now+3500;
            char line[120];
            std::snprintf(line,sizeof line,"Fun Arrival: prefetch %llums, scene %d/%d, collision %d",
                now-phaseStart,int(ownScene),int(sceneReady),int(inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_POSITION,destination->location)));
            host.log(VISE_LOG_INFO,line);
        }
        // Some streamed sectors never complete the optional sphere request.
        // Fall back to repeated live surface and collision samples, holding HD focus.
        if (!sceneReady && now-phaseStart<3500) return;
        if (!findSurface()) return;
        Entity mover(inv,carrier);
        if (!mover.teleport(landing)) return finish("position change rejected");
        mover.set_velocity({});
        stage=Stage::Verify;
        readySince=0;
        phaseStart=now;
        return;
    }
    const auto p=actor.coords();
    bool stable=std::hypot(p.x-landing.x,p.y-landing.y)<8.f && std::abs(p.z-landing.z)<5.f &&
        inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY,player);
    if (!stable) {
        readySince=0;
        if (now-phaseStart>9000) return finish("destination position or collision not confirmed");
        return;
    }
    if (!readySince) readySince=now;
    if (!fleetPlaced) {
        fleet.arrived(p);
        fleetPlaced=true;
        char line[160];
        std::snprintf(line,sizeof line,"Fun Arrival: landing at %.2f %.2f %.2f, preparing vehicles",p.x,p.y,p.z);
        host.log(VISE_LOG_INFO,line);
    }
    if (now-readySince>=1800 && ((fleet.car.live() && fleet.bike.live()) || now-phaseStart>=7500))
        finish("position and collision confirmed, revealing destination");
}
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    auto status = vise::fill_info(info, "Fun Arrival", "1.7.3", "Fun");
    if (status != VISE_OK) return status;
    wchar_t choice[4]{};
    if (GetEnvironmentVariableW(L"GTAVI_TRIAL_DIR", nullptr, 0)) return VISE_OK;
    DWORD count=GetEnvironmentVariableW(L"FUN_ARRIVAL",choice,4);
    wchar_t* end=nullptr;
    unsigned index=count && count<4 ? static_cast<unsigned>(std::wcstoul(choice,&end,10)) : 0;
    destination=end && !*end ? readDestination(index) : nullptr;
    const bool relocate=destination!=nullptr;
    host = vise::Host(api);
    if (host.check() != VISE_OK || !host.has_capability("script_tick")) return VISE_ERR_NOT_SUPPORTED;
    inv.bind(host);
    stage = relocate ? Stage::Waiting : Stage::Done;
    // The title screen and the story load have no player-controlled time
    // budget. Streaming and verification keep their own bounded deadlines.
    readySince = nextCheck = phaseStart = 0;
    fleetPlaced = false; ownFade = false; player = {}; candidate = -1; confirmations = 0;
    status = host.register_tick(tick, nullptr, &token);
    registered = status == VISE_OK;
    if (registered) {
        fleet.start();
        if (relocate) {
            char msg[140];
            std::snprintf(msg,sizeof msg,"Fun Arrival: %s selected, waiting for gameplay",destination->name);
            host.log(VISE_LOG_INFO,msg);
        }
    }
    return status;
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    if (registered && host.get() == api) {
        host.unregister_tick(token);
        fleet.stop();
        registered = false;
        releaseStreaming();
        reveal();
    }
}
