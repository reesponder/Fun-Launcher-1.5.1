#include "WorldMap.hpp"

#include <bit>
#include <cmath>

namespace expansion {
namespace {

constexpr uint64_t AddBlip = 0x09692FFDAAB262AC;
constexpr uint64_t BlipExists = 0xBF7F4C4E327D05E8;
constexpr uint64_t RemoveBlip = 0xB8555AB50D3C3625;
constexpr uint64_t SetBlipText = 0xDDBB343E2839E45E;
constexpr uint64_t SetWaypoint = 0x43D5F41AED047FF0;
constexpr uint64_t IsWaypointActive = 0x3954A11BDFD4E440;
constexpr uint64_t WaypointCoordinates = 0x3C0878C4D64CF2F8;
constexpr uint64_t RemoveWaypoint = 0xFDF2CBC60573BE17;

bool finite(vise::Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
        std::abs(p.x) < 32768 && std::abs(p.y) < 32768 && std::abs(p.z) < 32768;
}

bool query(vise::Host host, uint64_t hash, int32_t handle, bool& result) {
    vise::NativeCall call;
    call.push_i32(handle);
    if (host.invoke_native(hash, call) != VISE_OK || !call.ctx.return_count) return false;
    result = call.return_bool();
    return true;
}

bool removeHandle(vise::Host host, int32_t& handle) {
    if (!handle) return true;
    bool exists = false;
    if (query(host, BlipExists, handle, exists) && !exists) { handle = 0; return true; }
    vise::NativeCall call;
    call.push_u64(reinterpret_cast<uintptr_t>(&handle));
    return host.invoke_native(RemoveBlip, call) == VISE_OK && !handle;
}

bool waypointActive(vise::Host host, bool& active) {
    vise::NativeCall call;
    if (host.invoke_native(IsWaypointActive, call) != VISE_OK || !call.ctx.return_count) return false;
    active = call.return_bool();
    return true;
}

bool waypointCoordinates(vise::Host host, vise::Vec3& position) {
    vise::NativeCall call;
    if (host.invoke_native(WaypointCoordinates, call) != VISE_OK || call.ctx.return_count < 2) return false;
    const uint64_t xy = call.return_u64();
    position = {std::bit_cast<float>(static_cast<uint32_t>(xy)),
        std::bit_cast<float>(static_cast<uint32_t>(xy >> 32)), std::bit_cast<float>(call.return_u32(1))};
    return finite(position);
}

bool sameWaypoint(vise::Vec3 a, vise::Vec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y) <= 0.75f;
}

} // namespace

bool WorldMap::place(vise::Host host, const vise_gameui_api_v1& ui, uint64_t id, uint32_t style,
    vise::Vec3 target, const char* label) {
    if (!id || !finite(target) || !style) return false;
    Marker* empty = nullptr;
    for (auto& marker : markers) {
        if (marker.id == id) {
            bool exists = false;
            if (!query(host, BlipExists, marker.handle, exists)) return false;
            if (exists) return true;
            if (marker.text && ui.text_key_release) ui.text_key_release(ui.ctx, marker.text);
            marker = {};
        }
        if (!empty && !marker.id) empty = &marker;
    }
    if (!empty) return false;
    vise::NativeCall call;
    call.push_u32(style);
    call.push_vec3(target);
    if (host.invoke_native(AddBlip, call) != VISE_OK || !call.return_i32()) return false;
    *empty = {id, call.return_i32(), 0};
    if (label && ui.size >= offsetof(vise_gameui_api_v1, text_key_release) + sizeof(ui.text_key_release) &&
        ui.text_key && ui.text_key_release && ui.text_key(ui.ctx, label, &empty->text) == VISE_OK && empty->text) {
        vise::NativeCall setText;
        setText.push_i32(empty->handle);
        setText.push_u32(empty->text);
        host.invoke_native(SetBlipText, setText);
    }
    return true;
}

bool WorldMap::startRoute(vise::Host host, uint64_t id, vise::Vec3 target) {
    if (!id || !finite(target)) return false;
    if (routeId == id && sameWaypoint(routeTarget, target) && hasRoute(host)) return true;
    if (!clearRoute(host)) return false;
    bool active = false;
    if (!waypointActive(host, active) || active) return false;
    vise::NativeCall call;
    call.push_f32(target.x);
    call.push_f32(target.y);
    call.push_f32(target.z);
    call.push_i32(0);
    if (host.invoke_native(SetWaypoint, call) != VISE_OK) return false;
    routeId = id;
    routeTarget = target;
    return true;
}

bool WorldMap::hasRoute(vise::Host host) const {
    bool active = false;
    vise::Vec3 current{};
    return routeId && waypointActive(host, active) && active && waypointCoordinates(host, current) &&
        sameWaypoint(current, routeTarget);
}

void WorldMap::arrived(vise::Host host, vise::Vec3 player) {
    if (routeId && finite(player) && std::hypot(player.x-routeTarget.x, player.y-routeTarget.y) < 7.0f &&
        std::abs(player.z-routeTarget.z) < 6.0f) clearRoute(host);
}

bool WorldMap::clearRoute(vise::Host host) {
    if (!routeId) return true;
    bool active = false;
    vise::Vec3 current{};
    if (!waypointActive(host, active) || (active && !waypointCoordinates(host, current))) return false;
    if (active && sameWaypoint(current, routeTarget)) {
        vise::NativeCall call;
        if (host.invoke_native(RemoveWaypoint, call) != VISE_OK) return false;
    }
    routeId = 0;
    routeTarget = {};
    return true;
}

bool WorldMap::remove(vise::Host host, const vise_gameui_api_v1& ui, uint64_t id) {
    if (routeId == id && !clearRoute(host)) return false;
    for (auto& marker : markers) {
        if (marker.id != id) continue;
        if (!removeHandle(host, marker.handle)) return false;
        if (marker.text && ui.text_key_release) ui.text_key_release(ui.ctx, marker.text);
        marker = {};
        return true;
    }
    return true;
}

bool WorldMap::clear(vise::Host host, const vise_gameui_api_v1& ui) {
    bool cleared = clearRoute(host);
    for (auto& marker : markers) {
        if (!marker.id) continue;
        if (!remove(host, ui, marker.id)) cleared = false;
    }
    return cleared;
}

} // namespace expansion
