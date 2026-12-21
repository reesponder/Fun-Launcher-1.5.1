#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cmath>
#include <cstddef>
#include <cstdio>

#include "Scanner.hpp"
#include "Vehicle.hpp"
#include "../fun/Hints.hpp"

namespace expansion {
namespace {

// VISE's verified native registry for the local 1.0.2.1 story build.
constexpr uint64_t PhoneTask = 0x7D0DA88AD501AD08;
constexpr uint64_t PhoneState = 0xA0567FFC02A30D36;
constexpr uint64_t CameraPosition = 0x13D4BE90ACAD1FDA;
constexpr uint64_t CameraRotation = 0x7A22D9359FD97A42;
constexpr uint64_t CastRay = 0x5CE1AA79C886F927;
constexpr uint64_t RayResult = 0xAEF704E212175383;
constexpr uint64_t IsVehicle = 0xA03313B33C26950B;
constexpr uint64_t IsPed = 0xD225B15A307E896E;
constexpr uint64_t EntityExists = 0xD1F0E9882BD42914;
constexpr uint64_t Alarm = 0xAF1B44ADE11A2AB3;
constexpr uint64_t AlarmActive = 0xBADBA0A62170658B;
constexpr uint64_t StopAlarm = 0x2D3301DFFC5A2B99;
constexpr uint64_t LockStatus = 0xB0DB962C379802EB;

enum class Display : LONG { Hidden, Ready, Opened, Failed };
vise::NativeHandle aimed{}, scanned{}, pressedTarget{};
DWORD lastAim = 0, scanStarted = 0, resultUntil = 0, openStarted = 0;
DWORD modeAbsentSince = 0;
enum class Launch { None, Shortcut, Tile };
Launch launch = Launch::None;
bool wasUp = false, scanModeSeen = false, priorUnlock = false;
DWORD upStarted = 0;
Display result = Display::Hidden;

bool down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool invoke(vise::Host host, uint64_t hash, vise::NativeCall& call) {
    return host.invoke_native(hash, call) == VISE_OK && call.ctx.return_count > 0;
}

bool predicate(vise::Host host, uint64_t hash, vise::NativeHandle entity) {
    vise::NativeCall call;
    call.push_handle(entity);
    return invoke(host, hash, call) && call.return_bool();
}

enum class HomeFocus { Inactive, Stock, Other };

HomeFocus homeFocus(const vise_gameui_api_v1& ui) {
    // Report clones WAiNK's app_id. Check the original label too, never the slot.
    constexpr uint32_t StockLabel = 0x037D2F90;
    if (ui.size >= offsetof(vise_gameui_api_v1, phone_grid_snapshot) + sizeof(ui.phone_grid_snapshot)
            && ui.phone_grid_snapshot) {
        vise_gameui_phone_grid_v1 grid{};
        grid.size = sizeof(grid);
        if (ui.phone_grid_snapshot(ui.ctx, &grid) != VISE_OK || !grid.inputs_enabled)
            return HomeFocus::Inactive;
        const auto i = static_cast<uint32_t>(grid.focused_index);
        if (i >= grid.count || i >= 64) return HomeFocus::Other;
        const auto& tile = grid.tiles[i];
        return tile.enabled && tile.app_id == ScannerTile && tile.label_hash == StockLabel
            ? HomeFocus::Stock : HomeFocus::Other;
    }
    vise_gameui_phone_app_v1 app{};
    if (ui.size >= offsetof(vise_gameui_api_v1, phone_selected_app) + sizeof(ui.phone_selected_app)
            && ui.phone_selected_app && ui.phone_selected_app(ui.ctx, &app) == VISE_OK)
        return !app.custom && !app.locked && app.tile_id == ScannerTile ? HomeFocus::Stock : HomeFocus::Other;
    return HomeFocus::Inactive;
}

bool foreground() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

vise::NativeHandle aimedEntity(vise::Host host, vise::NativeHandle ped, uint64_t kind, float range) {
    vise::NativeCall pos, rot;
    rot.push_i32(2);
    if (!invoke(host, CameraPosition, pos) || !invoke(host, CameraRotation, rot)) return {};
    const auto origin = pos.return_vec3();
    const auto rotation = rot.return_vec3();
    if (!std::isfinite(origin.x + origin.y + origin.z + rotation.x + rotation.z)) return {};
    const float cosPitch = std::cos(rotation.x);
    const vise::Vec3 end{origin.x - range * std::sin(rotation.z) * cosPitch,
        origin.y + range * std::cos(rotation.z) * cosPitch, origin.z + range * std::sin(rotation.x)};

    vise::NativeCall ray;
    ray.push_vec3(origin);
    ray.push_vec3(end);
    ray.push_i32(31); // Occluding world, vehicles, pedestrians and props.
    ray.push_handle(ped);
    ray.push_i32(4);
    if (!invoke(host, CastRay, ray) || ray.return_i32() <= 0) return {};

    int32_t hit = 0;
    alignas(16) float hitPosition[4]{}, normal[4]{};
    alignas(16) vise::NativeHandle entity{};
    vise::NativeCall read;
    read.push_i32(ray.return_i32());
    read.push_u64(reinterpret_cast<uintptr_t>(&hit));
    read.push_u64(reinterpret_cast<uintptr_t>(hitPosition));
    read.push_u64(reinterpret_cast<uintptr_t>(normal));
    read.push_u64(reinterpret_cast<uintptr_t>(&entity));
    read.push_bool(false);
    const bool ready = invoke(host, RayResult, read) && read.return_i32() == 2;
    const bool valid = ready && hit && entity.valid() && predicate(host, EntityExists, entity) && predicate(host, kind, entity);
    if (!valid) return {};
    return entity;
}

void hideUnlock() {
    funkeys::vehicle.clear();
}

void showResult(const vise_gameui_api_v1& ui, bool opened) {
    uint32_t toast{};
    if (ui.notice_show) ui.notice_show(ui.ctx, VISE_GAMEUI_NOTICE_TOAST, "WAiNK",
        opened ? "Vehicle unlocked." : "Unlock failed. Scan the vehicle and try again.", 0, 3, nullptr, 0, &toast);
}

void resetScan() {
    aimed = scanned = pressedTarget = {};
    scanStarted = lastAim = resultUntil = 0;
    result = Display::Hidden;
}

void leaveScanner() {
    launch = Launch::None;
    wasUp = scanModeSeen = false;
    modeAbsentSince = 0;
    resetScan();
}

bool openVehicle(vise::Host host, vise::NativeHandle vehicle) {
    if (!predicate(host, EntityExists, vehicle) || !predicate(host, IsVehicle, vehicle)) return false;
    vise::NativeCall lock;
    lock.push_handle(vehicle);
    if (!invoke(host, LockStatus, lock)) return false;
    const int32_t oldStatus = lock.return_i32();
    vise::NativeCall alarm;
    alarm.push_handle(vehicle);
    alarm.push_bool(false);
    if (host.invoke_native(Alarm, alarm) != VISE_OK) return false;
    vise::NativeCall active;
    active.push_handle(vehicle);
    if (!invoke(host, AlarmActive, active)) return false;
    if (active.return_bool()) {
        vise::NativeCall stop;
        stop.push_handle(vehicle);
        stop.push_bool(false);
        if (host.invoke_native(StopAlarm, stop) != VISE_OK) return false;
    }
    const bool unlocked = setVehicleLocked(host, vehicle, false);
    active.reset();
    active.push_handle(vehicle);
    const bool alarmChecked = invoke(host, AlarmActive, active);
    const bool opened = unlocked && alarmChecked && !active.return_bool();
    lock.reset();
    lock.push_handle(vehicle);
    const int32_t status = invoke(host, LockStatus, lock) ? lock.return_i32() : -1;
    char log[156]{};
    std::snprintf(log, sizeof(log), "WAiNK: %s game vehicle %016llx, lock=%d -> %d alarm=%d",
        opened ? "opened" : "could not open", static_cast<unsigned long long>(vehicle.lo), oldStatus, status,
        alarmChecked ? int(active.return_bool()) : -1);
    host.log(VISE_LOG_INFO, log);
    return opened;
}

} // namespace

bool scannerCameraActive(vise::Host host, vise::NativeHandle protagonist) {
    // WAiNK launched from a tile reports phone state 0, the D-pad shortcut -1.
    // Callers separately verify the launch source before accepting either state.
    vise::NativeCall task, state;
    task.push_handle(protagonist);
    task.push_bool(false);
    state.push_handle(protagonist);
    return invoke(host, PhoneTask, task) && task.return_bool() && invoke(host, PhoneState, state) &&
        (state.return_i32()==0 || state.return_i32()==-1);
}

vise::NativeHandle scannerPed(vise::Host host, vise::NativeHandle protagonist) {
    return aimedEntity(host, protagonist, IsPed, 32.f);
}

void startScanner() {
    leaveScanner();
}

void tickScanner(vise::Host host, const vise_gameui_api_v1& ui, vise::NativeHandle protagonist, bool allowed) {
    const DWORD now = GetTickCount();
    const bool up = down(VK_UP), unlock = down(funkeys::unlock);
    const bool unlockEdge = unlock && !priorUnlock;
    priorUnlock = unlock;
    if (!allowed || !protagonist.valid() || !foreground() || down('R') || down(VK_BACK) || down(VK_ESCAPE)) {
        leaveScanner();
        hideUnlock();
        return;
    }

    const auto home = homeFocus(ui);
    if (up && !wasUp) upStarted = now;
    wasUp = up;
    // On 1.0.2.1 the grid keeps WAiNK focused inside the app. A highlighted
    // icon alone is not enough: home has state 9, the active camera has 0.
    if (home == HomeFocus::Other) {
        leaveScanner();
        hideUnlock();
        return;
    }
    if (home == HomeFocus::Stock && launch != Launch::Tile) {
        launch = Launch::Tile;
        scanModeSeen = false;
        openStarted = now;
        resetScan();
    } else if (home == HomeFocus::Inactive && launch == Launch::None && up && now - upStarted >= 550) {
        launch = Launch::Shortcut;
        openStarted = now;
    }
    if (launch == Launch::None || !scannerCameraActive(host, protagonist)) {
        if (launch != Launch::None) {
            if (!modeAbsentSince) modeAbsentSince = now;
            if (scanModeSeen ? now - modeAbsentSince > 500 : now - openStarted > 5000) leaveScanner();
        }
        resetScan();
        hideUnlock();
        return;
    }
    if (!scanModeSeen) host.log(VISE_LOG_INFO, launch == Launch::Tile
        ? "WAiNK: scanner active via stock tile" : "WAiNK: scanner active via shortcut");
    scanModeSeen = true;
    modeAbsentSince = 0;

    if (!lastAim || now - lastAim >= 100 || unlockEdge) {
        aimed = aimedEntity(host, protagonist, IsVehicle, 20.f);
        lastAim = now;
    }
    // A cached WAiNK card appears without a second Q press. Acquire on
    // stable aim and re-check the exact vehicle when U is actually pressed.
    if (aimed.valid()) {
        if (pressedTarget != aimed) { pressedTarget = aimed; scanStarted = now; }
        if (now - scanStarted >= 800 && scanned != pressedTarget) {
            scanned = pressedTarget;
            host.log(VISE_LOG_INFO, "WAiNK: vehicle scan ready [U]");
        }
    } else { pressedTarget = {}; scanStarted = 0; }

    if (!scanned.valid() || aimed != scanned) {
        if (unlockEdge) host.log(VISE_LOG_INFO, "WAiNK: U ignored, no matching scanned vehicle");
        scanned = {};
        result = Display::Hidden;
        hideUnlock();
        return;
    }
    if (result == Display::Failed && static_cast<LONG>(now - resultUntil) >= 0) result = Display::Hidden;
    if (result != Display::Hidden) { hideUnlock(); return; }
    funkeys::vehicle.show();
    if (unlockEdge) {
        result = openVehicle(host, scanned) ? Display::Opened : Display::Failed;
        resultUntil = now + 2500;
        hideUnlock();
        showResult(ui, result == Display::Opened);
    }
}

void stopScanner() {
    hideUnlock();
    hideUnlock();
    leaveScanner();
    priorUnlock = false;
}

} // namespace expansion
