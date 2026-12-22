#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <vise_game.hpp>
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
constexpr Vec3 offsets[] = {{}, {3,0,0}, {-3,0,0}, {0,3,0}, {0,-3,0},
                            {6,6,0}, {-6,6,0}, {6,-6,0}, {-6,-6,0}};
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
bool ownScene{}, ownFocus{}, registered{};

#include "FunGarage.hpp"
garage::Fleet fleet;

void releaseStreaming() {
    Streaming stream(inv);
    if (ownScene) stream.load_scene_stop();
    if (ownFocus) stream.clear_focus();
    ownFocus = ownScene = false;
}

void finish(const char* reason) {
    releaseStreaming();
    stage = Stage::Done;
    char line[180];
    std::snprintf(line, sizeof(line), "Fun Arrival: %s - %s", destination->name, reason);
    host.log(VISE_LOG_INFO, line);
}

bool playable(const Entity& actor) {
    if (!actor.exists() || actor.is_entity_dead() ||
        inv.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS)) return false;
    const auto id = inv.try_call<int32_t>(n::PLAYER::GET_PLAYER_INDEX).value_or(-1);
    // On the 1.0.2.1 PC runtime IS_PLAYER_CONTROL_ON is false even during
    // normal walking. Require the gameplay camera and a live local player.
    return id>=0 && inv.call<bool>(n::PLAYER::IS_PLAYER_PLAYING, id) &&
        !inv.call<bool>(n::ANIMSCENE::_IS_CUTSCENE_PLAYING) &&
        inv.call<bool>(n::CAMERA::IS_SCREEN_FADED_IN) &&
        inv.call<bool>(n::CAMERA::IS_GAMEPLAY_CAM_RENDERING);
}

bool findSurface() {
    const auto center = destination->location;
    World world(inv);
    for (int i = 0; i < int(std::size(offsets)); ++i) {
        Vec3 probe{center.x + offsets[i].x, center.y + offsets[i].y, center.z + 24.0f};
        auto hit = world.ground_z_and_normal(probe);
        if (!hit || !std::isfinite(hit->z) || !std::isfinite(hit->normal.z) ||
            hit->normal.z < 0.78f || hit->z < -0.5f || std::abs(hit->z - center.z) > 12.0f) continue;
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
    fleet.tick(now, stage == Stage::Done);
    if (stage == Stage::Done) return;
    if (now < nextCheck) return;
    nextCheck = now + (stage == Stage::Waiting ? 200 : 80);
    const Entity actor(inv, inv.call<vise::NativeHandle>(n::PLAYER::PLAYER_PED_ID));
    const auto seat = actor.valid() ? inv.call<vise::NativeHandle>(
        n::PED::GET_VEHICLE_PED_IS_USING, actor.handle(), false) : vise::NativeHandle{};
    const Streaming stream(inv);
    if (stage == Stage::Waiting) {
        if (!playable(actor) || stream.is_load_scene_active() ||
            !inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY, actor.handle())) {
            readySince = 0;
            return;
        }
        if (!readySince || player != actor.handle()) {
            readySince = now;
            player = actor.handle();
            return;
        }
        if (now - readySince < 1600) return;
        if (seat.valid()) return finish("loaded in a vehicle, kept the saved position");
        Vec3 center = destination->location;
        if (!stream.set_focus_pos_and_vel(center)) return finish("streaming focus unavailable");
        ownFocus = true;
        stream.request_collision_at_coord(center);
        ownScene = stream.load_scene_start_sphere(center, 65.0f);
        phaseStart = now;
        stage = Stage::Streaming;
        return;
    }
    if (actor.handle() != player || !playable(actor) || seat.valid())
        return finish("player state changed during arrival");
    if (stage == Stage::Streaming) {
        if (now - phaseStart > 10000) return finish("no stable dry ground, kept the saved position");
        stream.request_collision_at_coord(destination->location);
        if (ownScene && !stream.is_load_scene_loaded() && now - phaseStart < 2200) return;
        if (!findSurface()) return;
        if (!actor.teleport(landing)) return finish("position change rejected");
        actor.set_velocity({});
        releaseStreaming();
        phaseStart = now;
        stage = Stage::Verify;
        return;
    }
    if (now - phaseStart < 400) return;
    auto p = actor.coords();
    if (std::hypot(p.x - landing.x, p.y - landing.y) < 6.0f && std::abs(p.z - landing.z) < 4.0f &&
        inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY, player)) {
        fleet.arrived(p);
        return finish("position and collision confirmed");
    }
    if (now - phaseStart > 2500) finish("arrival not confirmed");
}
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    auto status = vise::fill_info(info, "Fun Arrival", "1.1.0", "Fun");
    if (status != VISE_OK) return status;
    wchar_t choice[4]{};
    if (GetEnvironmentVariableW(L"GTAVI_TRIAL_DIR", nullptr, 0)) return VISE_OK;
    const bool relocate = GetEnvironmentVariableW(L"FUN_ARRIVAL", choice, 4) == 1 &&
        choice[0] >= L'1' && choice[0] < L'1' + std::size(places);
    host = vise::Host(api);
    if (host.check() != VISE_OK || !host.has_capability("script_tick")) return VISE_ERR_NOT_SUPPORTED;
    inv.bind(host);
    destination = relocate ? &places[choice[0] - L'1'] : nullptr;
    stage = relocate ? Stage::Waiting : Stage::Done;
    // The title screen and the story load have no player-controlled time
    // budget. Streaming and verification keep their own bounded deadlines.
    readySince = nextCheck = phaseStart = 0;
    player = {}; candidate = -1; confirmations = 0;
    status = host.register_tick(tick, nullptr, &token);
    registered = status == VISE_OK;
    if (registered) {
        fleet.start();
        SetEnvironmentVariableW(L"FUN_ARRIVAL", nullptr);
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
    }
}
