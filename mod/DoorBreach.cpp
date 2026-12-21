#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vise.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <vector>
#include "expansion/Runtime.hpp"
#include "expansion/DoorAccess.hpp"
#include "expansion/Ammo.hpp"

namespace {

constexpr wchar_t BusName[] = L"Local\\GtaDoorBreach.v4";
constexpr wchar_t ImageName[] = L"larp-image-b99f876b74d4a77f.dll";
constexpr uint64_t PlayerPed = 0x6471F11FF69D8A77;
constexpr uint64_t OnFoot = 0x4C80A64DFE011982;
constexpr uint64_t GameplayCamera = 0xB7CB1BED799F158E;
constexpr uint64_t MeleeAction = 0x0667F0282335E6E2;
constexpr int32_t AnyMeleeAction = 0x8000;
constexpr uint64_t DoorFromHash = 0xB8F41C8FCC445A9F;
constexpr uint64_t BreachDoor = 0x51410BD04F41FE3C;
constexpr uint64_t RequestDoorFlags = 0x395269F19E3F424E;
constexpr uint64_t SwingAway = 0x3A20BEF482A4EB87;
constexpr uint64_t OpenRatio = 0xD86113579EC79365;
constexpr uint64_t RegisterPrompt = 0x80354D9FD1E3C19F;
constexpr uint64_t GrantPrompt = 0x1E2183CFA8476A5B;
constexpr uint64_t HasPrompt = 0xBF3072E0CFFAE89E;
constexpr uint64_t ReadPrompt = 0xBBCAC00C33D6CC3C;
constexpr uint64_t UnregisterPrompt = 0x00F6E2618E1D85F7;
constexpr uint32_t PressPrompt = 0x86466347;
constexpr uint64_t GroundProbe = 0x9CE61954D5D63565;
constexpr uint64_t StartRay = 0x5CE1AA79C886F927;
constexpr uint64_t RayResult = 0xAEF704E212175383;
constexpr uint64_t CreatePickupRotated = 0x81F5674876E7FB8D;
constexpr uint64_t PickupObjectExists = 0x0825515C26104924;
constexpr uint64_t PickupExists = 0x52BF8B2E503E358A;
constexpr uint64_t RemovePickup = 0x5132D54DCD772753;
constexpr uint64_t AddCash = 0x5649534543415331; // VISE::_ADD_CASH
constexpr uint32_t WalletPath = 0x96F2DE61;
constexpr int64_t CashAmount = 2505;
constexpr int64_t WalletLimit = 20000; // Shops reject cash transactions above the in-game wallet limit.

// Preset IDs for the Sledgehammer, Duke 556 and Hunting Knife in 1.0.2.1.
constexpr std::array<uint32_t, 3> PickupPresets{0x16E9B2A8, 0xCA5CD941, 0xD3B62165};
// This build's door-ratio check rejects both the basic lock and the two lock-override bits.
constexpr uint32_t DoorLockBits = 0x00300001;

enum class Status : LONG {
    Ready = 1, Disabled, NoDoor, NotOnFoot, Unlocking, Opening, Open,
    StayedShut, DoorGone, NativeError, Unsupported, AtDoor, Restoring, Closed,
};

enum class CommandStatus : LONG { None, Placed, NoGround, Rejected, CashAdded, WalletFull, CashUnavailable };

struct RequestChannel {
    volatile LONG request, done, result;
};

struct Bus {
    volatile LONG controllerTime, options, gameTime, status, ratio, flags, doorLow, doorHigh;
    volatile LONG gamePid;
    RequestChannel pickups[PickupPresets.size()];
    RequestChannel cash;
    RequestChannel ammoRefill;
    volatile LONG ammoPools, ammoAvailable, ammoReserve, ammoReady;
};
static_assert(sizeof(Bus) == 112 && offsetof(Bus, ammoRefill) == 84);

struct Vec3 { float x, y, z; };
struct SectorPosition {
    float x, y, z;
    int16_t sectorX, sectorY;
    Vec3 world() const { return {x + 32.0f * sectorX, y + 32.0f * sectorY, z}; }
};

struct Player {
    uintptr_t address = 0;
    Vec3 position{}, forward{};
};

struct Door {
    uint64_t id = 0;
    uintptr_t record = 0;
    uint32_t object = 0, scriptHash = 0, flags = 0;
    float ratio = 0;
    Vec3 position{};
};

struct Slot { uint64_t id; uintptr_t address; };
struct Group { uint8_t control[16]; Slot slots[16]; };
static_assert(sizeof(Group) == 0x110);

struct Registry { uint32_t groupCount, doorCount; uintptr_t groups; };
struct Pool {
    uintptr_t objects;
    uint32_t itemSize, capacity;
    uint8_t unused[24];
    uintptr_t status;
    uint32_t mask;
};
static_assert(offsetof(Pool, status) == 40);

enum class Step { Idle, Unlock, Swing, Check, Hold };
struct Action {
    Step step = Step::Idle;
    Door door{};
    Player player{};
    DWORD started = 0;
    uint32_t originalLock = 0;
    bool fixedRatio = false;
    float swingDirection = 1.0f;
    DWORD lastPush = 0;
};

struct ChangedDoor {
    Door original;
    bool restoring = false;
};

struct ListingDoor {
    Door original{};
    expansion::EstateDoor site{};
    DWORD started = 0, lastNudge = 0;
    bool keep = false, swung = false;
};

struct DoorPrompt {
    Door door;
    int32_t id = 0;
    bool closing = false;
    bool wasCompleted = false;
};

struct PendingPickup {
    vise::NativeHandle handle;
    DWORD started = 0;
};

vise::Host host(nullptr);
vise_handle_t tick{};
HANDLE mapping = nullptr;
Bus* bus = nullptr;
uintptr_t image = 0;
Action action{};
std::vector<ChangedDoor> changedDoors;
std::array<ListingDoor, 9> listingDoors{};
DoorPrompt prompt{};
std::array<PendingPickup, PickupPresets.size()> pendingPickups;
Vec3 lastDrop{};
DWORD lastDropTime = 0;
DWORD lastAttempt = 0, lastHeartbeat = 0, lastScan = 0, lastRestore = 0;
bool priorMelee = false;

template<class T>
bool read(uintptr_t address, T& result) {
    SIZE_T size = 0;
    return address > 0x10000 &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
            &result, sizeof(result), &size) && size == sizeof(result);
}

bool readGroups(const Registry& registry, std::vector<Group>& groups) {
    if (registry.groupCount == 0 || registry.groupCount > 4096 ||
        (registry.groupCount & (registry.groupCount - 1)) ||
        registry.doorCount > registry.groupCount * 16)
        return false;
    groups.resize(registry.groupCount);
    auto length = groups.size() * sizeof(Group);
    SIZE_T received = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(registry.groups),
        groups.data(), length, &received) && received == length;
}

uint32_t flagRead(volatile LONG* value) {
    return static_cast<uint32_t>(InterlockedCompareExchange(value, 0, 0));
}

void report(Status status, const Door& door = {}) {
    if (!bus) return;
    InterlockedExchange(&bus->ratio, static_cast<LONG>(door.ratio * 1000));
    InterlockedExchange(&bus->flags, static_cast<LONG>(door.flags));
    InterlockedExchange(&bus->doorLow, static_cast<LONG>(door.id));
    InterlockedExchange(&bus->doorHigh, static_cast<LONG>(door.id >> 32));
    InterlockedExchange(&bus->status, static_cast<LONG>(status));
}

float ratioFromHalf(uint16_t bits) {
    float magnitude = std::ldexp(float(bits & 1023), -24);
    unsigned exponent = (bits >> 10) & 31;
    if (exponent > 0 && exponent < 31)
        magnitude = std::ldexp(1.0f + float(bits & 1023) / 1024.0f, int(exponent) - 15);
    return (bits & 0x8000) ? -magnitude : magnitude;
}

bool getPlayer(Player& result) {
    uintptr_t physics = 0, vehicle = 0;
    SectorPosition position{};
    if (!read(image + 0x0AB56E38, result.address) || !read(image + 0x0AB760C8, vehicle) ||
        vehicle != 0 || !read(result.address + 0x38, physics) ||
        !read(result.address + 0x70, position) || !read(result.address + 0x50, result.forward))
        return false;
    uintptr_t owner = 0;
    if (!read(physics + 0x48, owner) || owner != result.address)
        return false;
    result.position = position.world();
    return std::isfinite(result.position.z) && std::isfinite(result.forward.x) &&
        std::isfinite(result.forward.y);
}

bool getDoor(const Slot& slot, Door& door) {
    uint64_t id = 0;
    uint16_t ratio = 0;
    if (!read(slot.address + 0x10, id) || !id || id != slot.id ||
        !read(slot.address + 0x2C, door.object) ||
        !read(slot.address + 0x30, door.scriptHash) ||
        !read(slot.address + 0x34, door.flags) || !read(slot.address + 0xEA, ratio))
        return false;
    door.id = id;
    door.record = slot.address;
    door.ratio = ratioFromHalf(ratio);
    return true;
}

bool doorPosition(const Pool& pool, Door& door) {
    const uint32_t index = door.object & 0x1ffff;
    uint32_t status = 0;
    SectorPosition position{};
    if (door.object == 0x1ffff || index >= pool.capacity || !read(pool.status + index * 4, status) ||
        (status & 0x7fe0000u) != (door.object & 0xfffe0000u) ||
        (~status & pool.mask) ||
        !read(pool.objects + uintptr_t(index) * pool.itemSize + 0x70, position))
        return false;
    door.position = position.world();
    return std::isfinite(door.position.z);
}

ChangedDoor* changed(uint64_t id) {
    for (auto& entry : changedDoors) {
        if (entry.original.id == id) return &entry;
    }
    return nullptr;
}

float doorScore(const Player& player, const Door& door) {
    const float dx = door.position.x - player.position.x;
    const float dy = door.position.y - player.position.y;
    const float ahead = dx * player.forward.x + dy * player.forward.y;
    const float sideways = std::abs(dx * player.forward.y - dy * player.forward.x);
    if (ahead < 0.13f || ahead > 2.45f || sideways > 1.10f ||
        std::abs(door.position.z - player.position.z) > 1.60f)
        return 100.0f;
    return ahead + sideways * 1.75f;
}

Door findDoor(const Player& player) {
    Registry registry{};
    uintptr_t poolAddress = 0;
    Pool pool{};
    if (!read(image + 0x07c22880, registry) ||
        !read(image + 0x0abbe2e8, poolAddress) || !read(poolAddress, pool) ||
        pool.itemSize != 0x110 || !pool.capacity || pool.capacity > 100000)
        return {};
    std::vector<Group> groups;
    if (!readGroups(registry, groups)) return {};

    Door selected{};
    float score = 100.0f;
    for (const Group& group : groups) {
        for (size_t i = 0; i < 16; ++i) {
            const Slot& slot = group.slots[i];
            Door door{};
            if (group.control[i] != (slot.id & 127) || !getDoor(slot, door) ||
                std::any_of(listingDoors.begin(), listingDoors.end(),
                    [&](const ListingDoor& active) { return active.original.id == door.id; }) ||
                (!changed(door.id) && (!(door.flags & DoorLockBits) || std::abs(door.ratio) >= 0.70f)) ||
                !doorPosition(pool, door))
                continue;
            const float fit = doorScore(player, door);
            if (fit < score) { selected = door; score = fit; }
        }
    }
    return selected;
}

bool lockRequest(uint64_t id, uint32_t mask, uint32_t value) {
    vise::NativeCall call;
    call.push_u64(id);
    call.push_bool(true);
    call.push_u32(mask);
    call.push_u32(value);
    call.push_i32(0);
    return host.invoke_native(RequestDoorFlags, call) == VISE_OK;
}

bool swing(const Door& door, const Player& player, bool fixedRatio, float direction = 1.0f) {
    vise::NativeCall call;
    call.push_u64(door.id);
    call.push_f32(direction);
    call.push_bool(false);
    if (!fixedRatio) call.push_vec3({player.position.x, player.position.y, player.position.z});
    call.push_i32(2);
    return host.invoke_native(fixedRatio ? OpenRatio : SwingAway, call) == VISE_OK;
}

Door findListingDoor(uint64_t id) {
    Registry registry{};
    uintptr_t poolAddress = 0;
    Pool pool{};
    if (!read(image + 0x07c22880, registry) ||
        !read(image + 0x0abbe2e8, poolAddress) || !read(poolAddress, pool) || pool.itemSize != 0x110 ||
        !pool.capacity || pool.capacity > 100000) return {};
    std::vector<Group> groups;
    if (!readGroups(registry, groups)) return {};
    for (const Group& group : groups)
        for (size_t i = 0; i < 16; ++i) {
            if (group.slots[i].id != id || group.control[i] != (id & 127)) continue;
            Door door{};
            if (getDoor(group.slots[i], door) && doorPosition(pool, door)) return door;
        }
    return {};
}

void advanceListingDoor(ListingDoor& listingDoor, DWORD now, bool connected) {
    if (!listingDoor.original.id || now - listingDoor.lastNudge < 165) return;
    listingDoor.lastNudge = now;
    const Door original = listingDoor.original;
    Door current{};
    if (!getDoor({original.id, original.record}, current) || current.object != original.object) {
        listingDoor = {};
        return;
    }
    const uint32_t bits = original.flags & DoorLockBits;
    Player player{};
    const bool positionKnown = getPlayer(player);
    const auto& site = listingDoor.site;
    const float dx = site.inside.x - site.hinge.x, dy = site.inside.y - site.hinge.y;
    const bool inside = positionKnown && site.insideRadius > 0 &&
        (player.position.x - site.hinge.x)*dx + (player.position.y - site.hinge.y)*dy > 0.1f &&
        std::hypot(player.position.x - site.inside.x, player.position.y - site.inside.y) <= site.insideRadius &&
        std::abs(player.position.z - site.inside.z) < 3.0f;
    if ((connected && listingDoor.keep && now - listingDoor.started < 120000) || inside) {
        if (current.flags & bits) lockRequest(current.id, bits, 0);
        else if (!listingDoor.swung && positionKnown) listingDoor.swung = swing(current, player, site.overhead);
        else if (positionKnown && std::abs(current.ratio) < 0.65f)
            swing(current, player, true, current.ratio < 0 ? -1.0f : 1.0f);
        return;
    }
    if (std::abs(current.ratio - original.ratio) >= 0.08f && !(current.flags & bits)) {
        swing(current, {}, true, original.ratio);
    } else if (bits && (current.flags & bits) != bits) {
        lockRequest(current.id, bits, bits);
    } else {
        listingDoor = {};
    }
}

bool inGameplay() {
    vise::NativeCall call;
    return host.invoke_native(GameplayCamera, call) == VISE_OK && call.return_u64() == 1;
}

vise::NativeHandle playerHandle() {
    vise::NativeCall call;
    if (host.invoke_native(PlayerPed, call) != VISE_OK) return {};
    return {call.return_u64(0), call.return_u64(1)};
}

bool playerState(uint64_t query, bool melee = false) {
    vise::NativeHandle ped = playerHandle();
    if (!ped.valid()) return false;
    vise::NativeCall call;
    call.push_handle(ped);
    if (melee) {
        call.push_i32(AnyMeleeAction);
        call.push_i32(0);
    }
    return host.invoke_native(query, call) == VISE_OK && call.return_u64() == 1;
}

bool reachable(Vec3 from, Vec3 to, vise::NativeHandle ped) {
    vise::NativeCall cast;
    cast.push_vec3({from.x, from.y, from.z});
    cast.push_vec3({to.x, to.y, to.z});
    cast.push_i32(19); // World, vehicles and props.
    cast.push_handle(ped);
    cast.push_i32(4);
    if (host.invoke_native(StartRay, cast) != VISE_OK || !cast.return_i32()) return false;

    int32_t hit = 0;
    alignas(16) float end[4]{}, normal[4]{};
    alignas(16) vise::NativeHandle object{};
    vise::NativeCall result;
    result.push_i32(cast.return_i32());
    result.push_u64(reinterpret_cast<uintptr_t>(&hit));
    result.push_u64(reinterpret_cast<uintptr_t>(end));
    result.push_u64(reinterpret_cast<uintptr_t>(normal));
    result.push_u64(reinterpret_cast<uintptr_t>(&object));
    result.push_bool(false);
    return host.invoke_native(RayResult, result) == VISE_OK && result.return_i32() == 2 && !hit;
}

bool pickupPosition(const Player& player, vise::NativeHandle ped, DWORD now, uint32_t preset,
                    Vec3& position) {
    const float facing = std::atan2(player.forward.y, player.forward.x);
    const uint32_t noise = (uint32_t(now) ^ preset) * 2654435761u;
    const float initial = (float(noise >> 16) / 65535.0f - 0.5f) * 1.65f;
    for (const float turn : {0.0f, 0.7f, -0.7f, 1.35f, -1.35f, 3.14f}) {
        const float angle = facing + initial + turn;
        const float x = player.position.x + 1.15f * std::cos(angle);
        const float y = player.position.y + 1.15f * std::sin(angle);
        if (lastDropTime && now - lastDropTime < 12000 &&
            std::hypot(x - lastDrop.x, y - lastDrop.y) < 0.53f)
            continue;

        float z = 0;
        alignas(16) float normal[4]{};
        vise::NativeCall probe;
        probe.push_vec3({x, y, player.position.z + 0.20f});
        probe.push_u64(reinterpret_cast<uintptr_t>(&z));
        probe.push_u64(reinterpret_cast<uintptr_t>(normal));
        if (host.invoke_native(GroundProbe, probe) != VISE_OK || !probe.return_bool() ||
            !std::isfinite(z) || z < player.position.z - 1.75f || z > player.position.z - 0.25f ||
            normal[2] < 0.64f || !reachable(player.position, {x, y, z + 0.46f}, ped))
            continue;

        position = {x, y, z + 0.05f};
        return true;
    }
    return false;
}

vise::NativeHandle createPickup(uint32_t preset, Vec3 pos, float yaw) {
    vise::NativeCall call;
    call.push_u32(preset);
    call.push_vec3({pos.x, pos.y, pos.z});
    call.push_vec3({90.0f, 0.0f, yaw});
    call.push_i32(0);             // Default pickup flags.
    call.push_i32(-1);            // Keep the pickup preset's value.
    call.push_i32(2);             // Rotation order.
    call.push_bool(false);
    call.push_u64(0);             // Let the pickup preset supply its weapon model.
    call.push_i32(0);
    call.push_f32(0.0f);
    call.push_handle({});        // No owning entity.
    call.push_i32(0);
    if (host.invoke_native(CreatePickupRotated, call) != VISE_OK) return {};
    return {call.return_u64(0), call.return_u64(1)};
}

bool pickupCall(uint64_t native, vise::NativeHandle handle) {
    vise::NativeCall call;
    call.push_handle(handle);
    return host.invoke_native(native, call) == VISE_OK && call.return_bool();
}

void finishRequest(RequestChannel& channel, uint32_t request, CommandStatus result) {
    InterlockedExchange(&channel.result, static_cast<LONG>(result));
    InterlockedExchange(&channel.done, static_cast<LONG>(request));
}

void updatePickups(DWORD now, const Player& player) {
    for (size_t i = 0; i < PickupPresets.size(); ++i) {
        auto& channel = bus->pickups[i];
        const uint32_t request = flagRead(&channel.request);
        if (request == flagRead(&channel.done)) continue;
        auto& pending = pendingPickups[i];
        if (pending.handle.valid()) {
            const bool exists = pickupCall(PickupObjectExists, pending.handle);
            if (!exists && now - pending.started < 4500) continue;
            if (!exists && pickupCall(PickupExists, pending.handle)) {
                vise::NativeCall cancel;
                cancel.push_handle(pending.handle);
                host.invoke_native(RemovePickup, cancel);
            }
            finishRequest(channel, request, exists ? CommandStatus::Placed : CommandStatus::Rejected);
            pending = {};
            continue;
        }

        Vec3 position{};
        const auto ped = playerHandle();
        if (!ped.valid() || !pickupPosition(player, ped, now, PickupPresets[i], position)) {
            finishRequest(channel, request, CommandStatus::NoGround);
            continue;
        }
        const float yaw = std::atan2(player.forward.y, player.forward.x) * 57.29578f;
        auto handle = createPickup(PickupPresets[i], position, yaw);
        if (!handle.valid()) {
            finishRequest(channel, request, CommandStatus::Rejected);
            continue;
        }
        pending = {handle, now};
        lastDrop = position;
        lastDropTime = now;
        char message[160];
        std::snprintf(message, sizeof(message), "Door Breach: pickup %08X at %.3f %.3f %.3f",
            PickupPresets[i], position.x, position.y, position.z);
        host.log(VISE_LOG_INFO, message);
    }
}

int64_t walletCash(int64_t delta) {
    vise::NativeCall call;
    call.push_u32(WalletPath);
    call.push_i64(delta);
    if (host.invoke_native(AddCash, call) != VISE_OK || !call.ctx.return_count) return -1;
    return call.return_i64();
}

void updateCash() {
    auto& channel = bus->cash;
    const uint32_t request = flagRead(&channel.request);
    if (request == flagRead(&channel.done)) return;

    const int64_t oldBalance = walletCash(0);
    if (oldBalance < 0) {
        finishRequest(channel, request, CommandStatus::CashUnavailable);
        return;
    }
    if (oldBalance > WalletLimit - CashAmount) {
        finishRequest(channel, request, CommandStatus::WalletFull);
        return;
    }

    const int64_t newBalance = walletCash(CashAmount);
    if (newBalance == oldBalance + CashAmount) {
        char message[128];
        std::snprintf(message, sizeof(message), "Door Breach: wallet %lld -> %lld (+%lld)",
            static_cast<long long>(oldBalance), static_cast<long long>(newBalance),
            static_cast<long long>(CashAmount));
        host.log(VISE_LOG_INFO, message);
        finishRequest(channel, request, CommandStatus::CashAdded);
    } else {
        finishRequest(channel, request, CommandStatus::CashUnavailable);
    }
}

bool playBreach(const Door& door) {
    vise::NativeCall lookup;
    lookup.push_u32(door.scriptHash);
    if (!door.scriptHash || host.invoke_native(DoorFromHash, lookup) != VISE_OK ||
        lookup.return_u64() != door.id)
        return false;
    vise::NativeHandle ped = playerHandle();
    if (!ped.valid()) return false;
    vise::NativeCall call;
    call.push_handle(ped);
    call.push_u32(door.scriptHash);
    call.push_i32(1);
    return host.invoke_native(BreachDoor, call) == VISE_OK && call.return_u64() == 1;
}

bool promptCall(uint64_t native, int32_t id, bool result = false) {
    vise::NativeCall call;
    call.push_i32(id);
    return host.invoke_native(native, call) == VISE_OK && (!result || call.return_bool());
}

bool removePrompt() {
    if (prompt.id && !promptCall(UnregisterPrompt, prompt.id) &&
        promptCall(HasPrompt, prompt.id, true))
        return false;
    prompt = {};
    return true;
}

void labelPrompt(bool closing) {
    uint64_t native = 0;
    if (host.resolve_native_name("VISE::_SET_INTERACTION_PROMPT_TEXT", &native) != VISE_OK)
        return;
    const char* text = closing ? "CLOSE" : "FORCE OPEN";
    vise::NativeCall call;
    call.push_i32(prompt.id);
    call.push_u64(reinterpret_cast<uintptr_t>(text));
    host.invoke_native(native, call);
}

void showPrompt(const Door& door, bool closing) {
    if (prompt.id && prompt.door.id == door.id && promptCall(HasPrompt, prompt.id, true)) {
        if (prompt.closing != closing) labelPrompt(closing);
        prompt.door = door;
        prompt.closing = closing;
        return;
    }
    if (!removePrompt()) return;
    vise::NativeCall call;
    call.push_u32(PressPrompt);
    call.push_vec3({door.position.x, door.position.y, door.position.z + 0.96f});
    call.push_handle({});
    call.push_vec3({});
    call.push_bool(false);
    call.push_bool(false);
    call.push_i32(0);
    call.push_bool(false);
    if (host.invoke_native(RegisterPrompt, call) != VISE_OK || !call.return_i32()) return;
    prompt = {door, call.return_i32(), closing};
    labelPrompt(closing);
    if (!promptCall(GrantPrompt, prompt.id)) removePrompt();
}

void begin(DWORD now, const Player& player, const Door& door, bool dedicatedKey) {
    action = {Step::Swing, door, player, now, door.flags & DoorLockBits, false};

    if (action.originalLock) {
        if (!lockRequest(door.id, action.originalLock, 0)) {
            report(Status::NativeError, door);
            action = {};
            return;
        }
        if (!changed(door.id)) changedDoors.push_back({door});
        action.step = Step::Unlock;
        report(Status::Unlocking, door);
    }
    if (dedicatedKey && playBreach(door)) {
        action.started += 350;
        host.log(VISE_LOG_INFO, "Door Breach: native breach action accepted");
    }
}

void finish(Status status) {
    if (status != Status::Open) {
        if (auto* entry = changed(action.door.id)) entry->restoring = true;
    }
    report(status, action.door);
    action = {};
}

void restoreDoors(DWORD now) {
    if (now - lastRestore < 180) return;
    lastRestore = now;
    for (auto entry = changedDoors.begin(); entry != changedDoors.end();) {
        if (!entry->restoring) { ++entry; continue; }
        const auto& original = entry->original;
        Door current{};
        if (!getDoor({original.id, original.record}, current)) {
            // The registry discarded this instance. Its old handle must not be used.
            entry = changedDoors.erase(entry);
            continue;
        }
        const auto bits = original.flags & DoorLockBits;
        if (current.object == original.object && current.object != 0x1ffff &&
            std::abs(current.ratio - original.ratio) >= 0.06f && !(current.flags & DoorLockBits)) {
            swing(current, {}, true, original.ratio);
        } else if ((current.flags & bits) == bits) {
            if (flagRead(&bus->options) & 1) report(Status::Closed, current);
            else report(Status::Restoring, current);
            entry = changedDoors.erase(entry);
            continue;
        } else {
            lockRequest(current.id, bits, bits);
        }
        ++entry;
    }
}

void advance(DWORD now) {
    auto& door = action.door;
    Door current{};
    if (!getDoor({door.id, door.record}, current) || current.object != door.object) {
        finish(Status::DoorGone);
        return;
    }
    door.flags = current.flags;
    door.ratio = current.ratio;
    const auto elapsed = static_cast<LONG>(now - action.started);
    if ((door.flags & 0x280000u) == 0x80000u) {
        finish(Status::Open);
    } else if (action.step == Step::Hold) {
        if (elapsed >= 4800) { finish(Status::Open); return; }
        if (now - action.lastPush >= 550 && std::abs(door.ratio) < 0.90f) {
            swing(door, action.player, true, action.swingDirection);
            action.lastPush = now;
        }
    } else if (std::abs(door.ratio) >= 0.72f) {
        action.step = Step::Hold;
        action.started = action.lastPush = now;
        action.swingDirection = std::copysign(1.0f, door.ratio);
        swing(door, action.player, true, action.swingDirection);
        report(Status::Open, door);
    } else if (action.step == Step::Unlock && (door.flags & DoorLockBits) && elapsed > 1300) {
        lockRequest(door.id, action.originalLock, action.originalLock);
        finish(Status::StayedShut);
    } else if ((action.step == Step::Unlock || action.step == Step::Swing) &&
               !(door.flags & DoorLockBits) && elapsed >= 0) {
        if (!swing(door, action.player, false)) { finish(Status::NativeError); return; }
        action.step = Step::Check;
        action.started = now;
        report(Status::Opening, door);
    } else if (action.step == Step::Check && !action.fixedRatio && elapsed > 1300 &&
               std::abs(door.ratio) < 0.08f) {
        if (!swing(door, action.player, true)) { finish(Status::NativeError); return; }
        action.fixedRatio = true;
    } else if (action.step == Step::Check && elapsed > 4500) {
        if (std::abs(door.ratio) >= 0.48f) { finish(Status::Open); return; }
        if (action.originalLock && std::abs(door.ratio) < 0.08f)
            lockRequest(door.id, action.originalLock, action.originalLock);
        finish(Status::StayedShut);
    }
}

bool verifyImage() {
    wchar_t program[MAX_PATH]{};
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    const auto stem = std::wcsrchr(program, L'\\');
    if (!stem || _wcsicmp(stem + 1, L"vodka.exe")) return false;
    const auto candidate = reinterpret_cast<uintptr_t>(GetModuleHandleW(ImageName));
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 pe{};
    const bool verified = candidate && read(candidate, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE &&
        dos.e_lfanew > 0 && dos.e_lfanew < 4096 && read(candidate + dos.e_lfanew, pe) &&
        pe.Signature == IMAGE_NT_SIGNATURE && pe.FileHeader.TimeDateStamp == 1794606036u &&
        pe.OptionalHeader.SizeOfImage == 0x0B06D000u;
    if (verified) image = candidate;
    return verified;
}

bool inForeground() {
    DWORD owner = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &owner);
    return owner == GetCurrentProcessId();
}

void VISE_CALL onTick(void*, double) {
    const DWORD now = GetTickCount();
    if (now - lastHeartbeat > 180) {
        lastHeartbeat = now;
        InterlockedExchange(&bus->gameTime, static_cast<LONG>(now));
    }

    const uint32_t options = flagRead(&bus->options);
    const auto controllerTime = flagRead(&bus->controllerTime);
    const bool connected = controllerTime && now - controllerTime < 1900;
    const bool active = connected && (options & 1);
    if (image) for (auto& door : listingDoors) advanceListingDoor(door, now, connected);
    if (!active) {
        removePrompt();
        for (auto& entry : changedDoors) entry.restoring = true;
        action = {};
        priorMelee = false;
        if (image && !changedDoors.empty()) restoreDoors(now);
        if (flagRead(&bus->status) != static_cast<LONG>(Status::Unsupported)) {
            if (!changedDoors.empty()) report(Status::Restoring);
            else if (flagRead(&bus->status) != static_cast<LONG>(Status::Disabled)) report(Status::Disabled);
        }
    }
    if (!connected) {
        ammo::close();
        expansion::tick(image != 0, false);
        pendingPickups.fill({});
        return;
    }
    if (!image && !verifyImage()) {
        expansion::tick(false, true);
        report(Status::Unsupported);
        return;
    }
    if (active) {
        restoreDoors(now);
        if (action.step != Step::Idle) advance(now);
    }

    const bool foreground = inForeground();
    const bool playing = foreground && inGameplay();
    expansion::tick(true, true, (options & 4) != 0);
    auto& refill = bus->ammoRefill;
    const auto request = flagRead(&refill.request);
    const bool queued = request != flagRead(&refill.done);
    static ammo::Summary counts{};
    const auto result = ammo::tick(host, {now, foreground, playing, (options & 8) != 0, queued}, counts);
    InterlockedExchange(&bus->ammoPools, counts.pools);
    InterlockedExchange(&bus->ammoAvailable, counts.available);
    InterlockedExchange(&bus->ammoReserve, counts.reserve);
    InterlockedExchange(&bus->ammoReady, counts.ready);
    if (queued && result != ammo::Result::None) {
        InterlockedExchange(&refill.result, static_cast<LONG>(result));
        InterlockedExchange(&refill.done, static_cast<LONG>(request));
    }
    if (ammo::menuOpen()) {
        removePrompt();
        return;
    }
    if (playing) updateCash();
    Player player{};
    if (!playing || !getPlayer(player) || !playerState(OnFoot)) {
        removePrompt();
        lastScan = 0;
        priorMelee = false;
        return;
    }
    updatePickups(now, player);
    if (!active) return;
    if (expansion::hasContextualInteraction()) {
        removePrompt();
        return;
    }
    const bool completed = prompt.id && promptCall(ReadPrompt, prompt.id, true);
    const uint64_t interactedDoor = completed && !prompt.wasCompleted ? prompt.door.id : 0;
    prompt.wasCompleted = completed;
    const bool melee = (options & 2) && playerState(MeleeAction, true);
    const bool impact = melee && !priorMelee;
    priorMelee = melee;
    if (now - lastScan < 145 && !interactedDoor && !impact) return;
    lastScan = now;

    const Door door = findDoor(player);
    if (!door.id) {
        removePrompt();
        if (action.step == Step::Idle && flagRead(&bus->status) != static_cast<LONG>(Status::Ready))
            report(Status::Ready);
        return;
    }
    auto* entry = changed(door.id);
    if (entry && entry->restoring) {
        removePrompt();
        return;
    }
    showPrompt(door, entry != nullptr);
    const bool interact = interactedDoor == door.id;
    if (action.step == Step::Idle && !entry &&
        flagRead(&bus->status) != static_cast<LONG>(Status::AtDoor))
        report(Status::AtDoor, door);
    if (now - lastAttempt < 500) return;
    if (interact && entry) {
        lastAttempt = now;
        if (action.door.id == door.id) action = {};
        entry->restoring = true;
        report(Status::Restoring, door);
        removePrompt();
    } else if ((interact || impact) && !entry && action.step == Step::Idle) {
        lastAttempt = now;
        begin(now, player, door, interact);
    }
}

void closeBus() {
    if (bus) {
        InterlockedExchange(&bus->gameTime, 0);
        InterlockedExchange(&bus->gamePid, 0);
        UnmapViewOfFile(bus);
        bus = nullptr;
    }
    if (mapping) { CloseHandle(mapping); mapping = nullptr; }
}

} // namespace

namespace expansion {
#ifdef DOORBREACH_LIVE_PROBES
void logSurveyDoors(vise::Vec3 at) {
    Registry registry{};
    uintptr_t poolAddress = 0;
    Pool pool{};
    std::vector<Group> groups;
    if (!read(image + 0x07c22880, registry) ||
        !read(image + 0x0abbe2e8, poolAddress) || !read(poolAddress, pool) || pool.itemSize != 0x110 ||
        !pool.capacity || pool.capacity > 100000 || !readGroups(registry, groups)) return;
    for (const Group& group : groups)
        for (size_t i = 0; i < 16; ++i) {
            const auto& slot = group.slots[i];
            Door door{};
            if (!slot.id || group.control[i] != (slot.id & 127) || !getDoor(slot, door) ||
                !doorPosition(pool, door) || std::hypot(door.position.x-at.x, door.position.y-at.y) > 40.0f)
                continue;
            char msg[190]{};
            std::snprintf(msg, sizeof(msg), "Villa survey: door %016llx (%.3f %.3f %.3f) flags=%08x ratio=%.3f",
                static_cast<unsigned long long>(door.id), door.position.x, door.position.y,
                door.position.z, door.flags, door.ratio);
            host.log(VISE_LOG_INFO, msg);
        }
}
#endif

bool openListingDoor(const EstateDoor& site) {
    const auto id = site.id;
    const auto hinge = site.hinge;
    if (!id || !image || changed(id) || action.door.id == id) return false;
#ifndef DOORBREACH_LIVE_PROBES
    if (id != TrailerDoor.id && std::none_of(EstateSites.begin(), EstateSites.end(),
            [id](const EstateSite& item) { return item.verified && (item.entrance.id == id ||
                item.secondLeaf.id == id || item.gate.id == id); }))
        return false;
#endif
    Player player{};
    if (!getPlayer(player) || std::hypot(player.position.x - hinge.x, player.position.y - hinge.y) > site.maximumDistance ||
        std::abs(player.position.z - hinge.z) > 2.0f) return false;
    for (auto& entry : listingDoors)
        if (entry.original.id == id) {
            entry.keep = true;
            entry.started = GetTickCount();
            return true;
        }
    const auto door = findListingDoor(id);
    if (door.id != id || std::hypot(door.position.x - hinge.x, door.position.y - hinge.y) > 0.75f ||
        std::abs(door.position.z - hinge.z) > 0.8f) return false;
    for (auto& entry : listingDoors)
        if (!entry.original.id) {
            entry = {door, site, GetTickCount(), 0, true, false};
            return true;
        }
    return false;
}

void keepListingDoorWhileOccupied(uint64_t id, bool required) {
    if (!id) return;
    for (auto& entry : listingDoors)
        if (entry.original.id == id) entry.keep = required;
}

bool listingDoorIsOpen(uint64_t id) {
    Door current{};
    if (id) for (const auto& entry : listingDoors)
        if (entry.original.id == id)
            return getDoor({id, entry.original.record}, current) && current.object == entry.original.object &&
                !(current.flags & DoorLockBits) && std::abs(current.ratio) >= 0.55f;
    return false;
}

} // namespace expansion

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    const vise::Host candidate(api);
    if (candidate.check() != VISE_OK || !candidate.has_capability("script_tick"))
        return VISE_ERR_NOT_SUPPORTED;
    const auto described = vise::fill_info(info, "Door Breach", "0.5.1", "Local");
    if (described != VISE_OK) return described;
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Bus), BusName);
    if (!mapping) return VISE_ERR_INTERNAL;
    bus = static_cast<Bus*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Bus)));
    if (!bus) { closeBus(); return VISE_ERR_INTERNAL; }
    InterlockedExchange(&bus->gamePid, static_cast<LONG>(GetCurrentProcessId()));
    InterlockedExchange(&bus->ammoReady, 0);
    InterlockedExchange(&bus->ammoRefill.done, flagRead(&bus->ammoRefill.request));
    InterlockedExchange(&bus->ammoRefill.result, 0);
    report(Status::Disabled);
    host = candidate;
    const auto registered = host.register_tick(onTick, nullptr, &tick);
    if (registered != VISE_OK) { closeBus(); host = vise::Host(nullptr); }
    else {
        expansion::start(candidate);
        ammo::start();
        host.log(VISE_LOG_INFO, "Door Breach: script tick registered");
    }
    return registered;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    if (host.get() != api) return;
    host.unregister_tick(tick);
    ammo::close();
    expansion::stop();
    closeBus();
    host = vise::Host(nullptr);
}
