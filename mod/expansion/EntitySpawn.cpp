#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include "EntitySpawn.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace expansion {
namespace {

// 1.0.2.1 VM layout. Sources and implementation credit are in ENGINEERING.md.
constexpr uintptr_t ProgramGetter = 0x003DD2E0, PinTask = 0x0381A110, UnpinTask = 0x0205D410;
constexpr uint64_t PedTaskClass = 0x50C400F33D4A0D55, VehicleTaskClass = 0xB160382E3F59FF92;
constexpr uint64_t CreatePed = 0x84FAC91ED5FE7B56, CreateVehicle = 0xE964952958DEF7B3;
constexpr uint64_t IsPedModel = 0x292E82253C0F6216, IsVehicleModel = 0xD21824F5CAB09D98;
constexpr uint64_t RequestModel = 0x9DB903CF05D701C5, ModelLoaded = 0x622A2E49ED7C4747;
constexpr uint64_t ReleaseModel = 0xD742B065B5269106;
constexpr uint64_t Exists = 0xD1F0E9882BD42914, Model = 0x6DEF2C9A2589560C;
constexpr uint64_t IsPed = 0xD225B15A307E896E, IsVehicle = 0xA03313B33C26950B;
constexpr uintptr_t VehiclePoolPointer = 0x0ABBE8C8, PedPoolPointer = 0x0ABB6918;
constexpr uintptr_t EntityToGuid = 0x002A6520, GuidLookup = 0x004372D0;
constexpr uintptr_t AddressFloor = 0x10000;
constexpr uintptr_t VerifiedImageSize = 0x0B06D000;
constexpr uint32_t RecordSize = 136, BatchRecords = 64;

bool readBytes(uintptr_t address, void* out, size_t size) {
    SIZE_T copied = 0;
    return address >= AddressFloor &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), out, size, &copied) &&
        copied == size;
}

template<typename T> T read(uintptr_t address) {
    T value{};
    return readBytes(address, &value, sizeof(value)) ? value : T{};
}

bool executable(uintptr_t address) {
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) || region.State != MEM_COMMIT)
        return false;
    if (region.Protect & PAGE_GUARD) return false;
    const DWORD protection = region.Protect & 0xFF;
    return protection == PAGE_EXECUTE || protection == PAGE_EXECUTE_READ ||
        protection == PAGE_EXECUTE_READWRITE || protection == PAGE_EXECUTE_WRITECOPY;
}

uintptr_t getProgram(uintptr_t function, uintptr_t context) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uintptr_t)>(function)(context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool changeStrongReference(uintptr_t function, uint64_t* holder, uintptr_t task) {
    __try {
        reinterpret_cast<void (*)(uint64_t*, uintptr_t)>(function)(holder, task);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

vise::NativeHandle makeHandle(uintptr_t function, uintptr_t entity) {
    alignas(16) vise::NativeHandle handle{};
    __try {
        reinterpret_cast<void (*)(uintptr_t, vise::NativeHandle*, int)>(function)(entity, &handle, 2);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
    const auto sane = [](uint64_t lane) { return uint32_t(lane) != UINT32_MAX && uint32_t(lane >> 32) != UINT32_MAX; };
    return handle.valid() && sane(handle.lo) && sane(handle.hi) ? handle : vise::NativeHandle{};
}

uintptr_t resolveHandle(uintptr_t function, vise::NativeHandle handle) {
    alignas(16) const auto argument = handle;
    __try {
        return reinterpret_cast<uintptr_t (*)(const vise::NativeHandle*)>(function)(&argument);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

struct VehiclePool {
    uintptr_t storage;
    uint32_t stride, capacity;
    std::byte control[24];
    uintptr_t slots;
    uint32_t mask;
};
static_assert(sizeof(VehiclePool) == 0x38 && offsetof(VehiclePool, slots) == 0x28);

VehiclePool readVehiclePool(uintptr_t image) {
    const auto pool = read<VehiclePool>(read<uintptr_t>(image + VehiclePoolPointer));
    if (pool.storage < AddressFloor || pool.stride != 0x100 || !pool.capacity || pool.capacity > 16384 ||
        pool.slots < AddressFloor || pool.mask != 0x1FFFF) return {};
    return pool;
}

bool clearEntityPool(uintptr_t image, uintptr_t offset, vise::Vec3 at, uint8_t kind, float range) {
    const auto pool = read<VehiclePool>(read<uintptr_t>(image + offset));
    if (pool.storage < AddressFloor || pool.slots < AddressFloor || !pool.mask || pool.stride < 0x80 ||
        pool.stride > 0x800 || pool.capacity < 1 || pool.capacity > 4096) return false;
    // Empty pool pages may be uncommitted. Read only batches with live slots.
    std::vector<uint32_t> states(pool.capacity);
    constexpr size_t Batch = 16;
    std::vector<std::byte> objects(Batch * pool.stride);
    if (!readBytes(pool.slots, states.data(), states.size()*sizeof(uint32_t))) return false;
    struct Transform { float x, y, z; int16_t east, north; };
    static_assert(sizeof(Transform) == 16);
    const auto live = [&](uint32_t slot) { return (slot & pool.mask) == pool.mask; };
    for (size_t first = 0; first < states.size(); first += Batch) {
        const auto last = std::min(first + Batch, states.size());
        if (std::none_of(states.begin() + first, states.begin() + last, live)) continue;
        const bool page = readBytes(pool.storage + first*pool.stride, objects.data(), (last-first)*pool.stride);
        for (size_t n = first; n < last; ++n) {
            if (!live(states[n])) continue;
            auto* object = objects.data() + pool.stride*(n-first);
            if (!page && !readBytes(pool.storage + n*pool.stride, object, 0x80)) return false;
            if (uint8_t(object[0x30]) != kind) continue;
            Transform t{};
            std::memcpy(&t, object + 0x70, sizeof(t));
            const float dx = t.x + 32.0f*t.east - at.x, dy = t.y + 32.0f*t.north - at.y;
            if (std::abs(t.z - at.z) < 1.8f && dx*dx + dy*dy < range*range) return false;
        }
    }
    return true;
}

uintptr_t tlsBlock(int32_t slot) {
    if (slot < 0 || slot >= 128) return 0;
    const auto address = __readgsqword(0x58);
    return address >= AddressFloor ? read<uintptr_t>(address + sizeof(uintptr_t) * slot) : 0;
}

struct TypeRange { uintptr_t module; uint64_t unused; uint32_t first, end; };
static_assert(sizeof(TypeRange) == 24);

struct ProgramTypes {
    uintptr_t table = 0, collector = 0;
    uint32_t count = 0;
};

ProgramTypes activeTypes(uintptr_t image, int32_t slot) {
    const uintptr_t block = tlsBlock(slot);
    if (block < AddressFloor) return {};
    const uintptr_t collector = read<uintptr_t>(block + 0x1470);
    const uintptr_t context = read<uintptr_t>(block + 0x1478);
    if (collector < AddressFloor || context < AddressFloor) return {};
    const uintptr_t stack = read<uintptr_t>(context + 0x40);
    const uintptr_t frame = read<uintptr_t>(context + 0x48);
    const uintptr_t vtable = read<uintptr_t>(context);
    if (stack < AddressFloor || frame < stack || vtable < image || vtable >= image + VerifiedImageSize)
        return {};
    const uintptr_t getter = read<uintptr_t>(vtable + 0x20);
    if (getter < image || getter >= image + VerifiedImageSize ||
        (getter != image + ProgramGetter && !executable(getter))) return {};
    const uintptr_t program = getProgram(getter, context);
    if (program < AddressFloor) return {};
    const uint32_t count = read<uint32_t>(program + 0x144);
    const uintptr_t table = read<uintptr_t>(program + 0x148);
    return count && count <= 64 && table >= AddressFloor ? ProgramTypes{table, collector, count} : ProgramTypes{};
}

uint64_t modelNative(vise::Host host, uint64_t hash, uint64_t model) {
    vise::NativeCall call;
    call.push_u64(model);
    if (host.invoke_native(hash, call) != VISE_OK) return 0;
    return call.return_u64();
}

uint64_t entityNative(vise::Host host, uint64_t hash, vise::NativeHandle entity) {
    vise::NativeCall call;
    call.push_handle(entity);
    return host.invoke_native(hash, call) == VISE_OK ? call.return_u64() : 0;
}

} // namespace

bool EntitySpawn::parkingClear(vise::Host host, vise::Vec3 at, float vehicleClearance) {
    vise_target_image_info_v1 profile{};
    if (host.target_image(&profile) != VISE_OK || profile.image_size != VerifiedImageSize ||
        profile.coff_timestamp != 1794606036 || !profile.base_address ||
        reinterpret_cast<uintptr_t>(GetModuleHandleW(L"larp-image-b99f876b74d4a77f.dll")) != profile.base_address)
        return false;
    const auto image = static_cast<uintptr_t>(profile.base_address);
    const bool vehiclesClear = clearEntityPool(image, VehiclePoolPointer, at, 2, vehicleClearance);
    const bool pedsClear = vehiclesClear && clearEntityPool(image, PedPoolPointer, at, 3, 2.4f);
#ifdef DOORBREACH_LIVE_PROBES
    char msg[160]{};
    std::snprintf(msg, sizeof(msg), "Expansion: parking check at %.2f %.2f %.2f vehicles clear=%d pedestrians clear=%d",
        at.x, at.y, at.z, int(vehiclesClear), int(pedsClear));
    host.log(VISE_LOG_INFO, msg);
#endif
    return pedsClear;
}

bool EntitySpawn::queue(vise::Host host, SpawnRequest value, uint32_t now) {
    if (pending() || disabled || (value.kind == EntityKind::Vehicle && vehicleQueueUncertain) ||
        !value.model || !std::isfinite(value.position.x) ||
        !std::isfinite(value.position.y) || !std::isfinite(value.position.z) || !std::isfinite(value.heading))
        return false;
    vise_target_image_info_v1 profile{};
    if (host.target_image(&profile) != VISE_OK || !profile.base_address ||
        profile.coff_timestamp != 1794606036u || profile.image_size != VerifiedImageSize) return false;
    const auto module = static_cast<uintptr_t>(profile.base_address);
    if (reinterpret_cast<uintptr_t>(GetModuleHandleW(L"larp-image-b99f876b74d4a77f.dll")) != module ||
        !executable(module + ProgramGetter) || !executable(module + PinTask) || !executable(module + UnpinTask))
        return false;
    image = module;
    started = now;
    diagnosed = 0;
    request = value;
    cancelled = false;
    table = 0;
    ranges = rangeIndex = tokenCursor = token = 0;
    if (!modelNative(host, ModelLoaded, request.model)) {
        vise::NativeCall load;
        load.push_u64(request.model);
        if (host.invoke_native(RequestModel, load) != VISE_OK) return false;
        modelHeld = true;
    }
    phase = Phase::Preparing;
    return true;
}

uint32_t EntitySpawn::findToken() {
    ProgramTypes types = activeTypes(image, tlsSlot);
    if (!types.table) {
        for (int32_t slot = 0; slot < 128; ++slot) {
            types = activeTypes(image, slot);
            if (!types.table) continue;
            tlsSlot = slot;
            break;
        }
    }
    if (!types.table) return 0;
    if (table != types.table || ranges != types.count) {
        table = types.table;
        ranges = types.count;
        rangeIndex = tokenCursor = token = 0;
    }
    collector = types.collector;
    if (token) return token;

    const uint64_t wanted = request.kind == EntityKind::Ped ? PedTaskClass : VehicleTaskClass;
    std::array<std::byte, RecordSize * BatchRecords> records;
    uint32_t budget = 6;
    while (rangeIndex < ranges && budget) {
        const auto range = read<TypeRange>(table + sizeof(TypeRange) * rangeIndex);
        const auto data = read<uintptr_t>(range.module + 0x30);
        if (data < AddressFloor || range.end <= range.first || range.end - range.first > 200000) {
            ++rangeIndex;
            tokenCursor = 0;
            continue;
        }
        if (tokenCursor < range.first) tokenCursor = range.first;
        if (tokenCursor >= range.end) {
            ++rangeIndex;
            tokenCursor = 0;
            continue;
        }
        --budget;
        const uint32_t size = std::min(BatchRecords, range.end - tokenCursor);
        if (readBytes(data + uintptr_t(tokenCursor - range.first) * RecordSize, records.data(), size * RecordSize)) {
            for (uint32_t row = 0; row < size; ++row) {
                uint64_t hash = 0;
                std::memcpy(&hash, &records[row * RecordSize + 0x10], sizeof(hash));
                if (hash == wanted) return token = tokenCursor + row;
            }
        }
        tokenCursor += size;
    }
    return 0;
}

bool EntitySpawn::submit(vise::Host host) {
    const bool ped = request.kind == EntityKind::Ped;
    vise::NativeCall call;
    call.push_u64(request.model);
    if (ped) {
        call.push_vec3(request.position);
        call.push_f32(request.heading);
        constexpr std::array<uint64_t, 9> defaults{1, 0, 1, 0, 0, uint32_t(-15793149), 1, 0, 0};
        for (uint64_t cell : defaults) call.push_u64(cell);
    } else {
        call.push_u64(0);
        call.push_u64(0);
        call.push_u64(0xFFFFFFFF00000000);
        call.push_vec3(request.position);
        call.push_f32(request.heading);
        constexpr std::array<uint64_t, 6> defaults{0x10100, 0, 0, 0xBF80000000000000, 0, 0};
        for (uint64_t cell : defaults) call.push_u64(cell);
    }
    call.push_u32(token);
    if (host.invoke_native(ped ? CreatePed : CreateVehicle, call) != VISE_OK || !call.ctx.return_count) {
        disabled = true;
        return false;
    }
    const auto task = call.return_u64();
    if (!task) return false;
    std::array<uint64_t, 8> inspect{};
    if (!readBytes(task, inspect.data(), sizeof(inspect)) ||
        !changeStrongReference(image + PinTask, holder.data(), task) || !static_cast<uint32_t>(holder[0])) {
        disabled = true;
        return false;
    }
    phase = Phase::Polling;
    return true;
}

bool EntitySpawn::submitVehicleQueue(vise::Host host, uint32_t now) {
    // VISE's compatibility queue can submit without a task type in the current program.
    uint64_t create = 0;
    const auto pool = readVehiclePool(image);
    if (!pool.storage || !executable(image + EntityToGuid) || !executable(image + GuidLookup) ||
        host.resolve_native_name("VISE::_CREATE_VEHICLE", &create) != VISE_OK ||
        !parkingClear(host, request.position, request.vehicleClearance))
        return false;
    previousSlots.resize(pool.capacity);
    currentSlots.resize(pool.capacity);
    if (!readBytes(pool.slots, previousSlots.data(), pool.capacity * sizeof(uint32_t))) return false;
    vise::NativeCall call;
    call.push_u64(request.model);
    call.push_vec3(request.position);
    call.push_f32(request.heading);
    if (host.invoke_native(create, call) != VISE_OK || !call.ctx.return_count || call.return_i32() != 1) return false;
    vehiclePool = pool.storage;
    vehicleSlots = pool.slots;
    started = now;
    lastVehiclePoll = now;
    phase = Phase::VehicleQueue;
    host.log(VISE_LOG_INFO, "Expansion: VISE accepted creation in a clear parking space");
    return true;
}

bool EntitySpawn::pollVehicleQueue(vise::Host host, uint32_t now, SpawnResult& result) {
    if (now - lastVehiclePoll < 220) return false;
    lastVehiclePoll = now;
    const auto pool = readVehiclePool(image);
    if (pool.storage != vehiclePool || pool.slots != vehicleSlots || pool.capacity != previousSlots.size() ||
        !readBytes(pool.slots, currentSlots.data(), pool.capacity * sizeof(uint32_t))) {
        vehicleQueueUncertain = true;
        return finish(host, result, {}, "vehicle pool changed before identifying queue result");
    }
    vise::NativeHandle match{};
    for (uint32_t slot = 0; slot < pool.capacity; ++slot) {
        const auto state = currentSlots[slot];
        if (state == previousSlots[slot] || (state & pool.mask) != pool.mask) continue;
        const uintptr_t entity = pool.storage + uintptr_t(slot) * pool.stride;
        if (read<uint8_t>(entity + 0x30) != 2 || read<uint64_t>(read<uintptr_t>(entity + 0x20) + 0x60) != request.model)
            continue;
        const uintptr_t vtable = read<uintptr_t>(entity);
        if (vtable < image || vtable - image >= VerifiedImageSize - 16 ||
            !executable(read<uintptr_t>(vtable + sizeof(uintptr_t)))) continue;
        const auto candidate = makeHandle(image + EntityToGuid, entity);
        if (!candidate.valid() || resolveHandle(image + GuidLookup, candidate) != entity ||
            read<uint32_t>(pool.slots + slot * sizeof(uint32_t)) != state || !matches(host, candidate, request)) continue;
        vise::NativeCall coords;
        coords.push_handle(candidate);
        coords.push_bool(true);
        if (host.invoke_native(0x6C660BB25792A0F9, coords) != VISE_OK || coords.ctx.return_count < 2) continue;
        const auto at = coords.return_vec3();
        if (!(std::hypot(at.x - request.position.x, at.y - request.position.y, at.z - request.position.z) < 2.8f)) continue;
        if (match.valid()) {
            vehicleQueueUncertain = true;
            return finish(host, result, {}, "multiple new vehicles matched one queue result");
        }
        match = candidate;
    }
    if (match.valid()) return finish(host, result, match, cancelled ? "completed after cancellation" : nullptr);
    if (now - started <= 3800) return false;
    vehicleQueueUncertain = true;
    return finish(host, result, {}, "queue accepted, but no unique vehicle could be identified");
}

bool EntitySpawn::tick(vise::Host host, uint32_t now, bool allowCreate, SpawnResult& result) {
    if (!pending()) return false;
    cancelled |= !allowCreate;
    if (phase == Phase::VehicleQueue) return pollVehicleQueue(host, now, result);
    if (phase == Phase::Preparing) {
        if (cancelled) return finish(host, result, {}, "cancelled before spawn");
        if (request.kind == EntityKind::Vehicle && now - started > 1500 && !token &&
            modelNative(host, ModelLoaded, request.model) && modelNative(host, IsVehicleModel, request.model) &&
            submitVehicleQueue(host, now)) return false;
        if (now - started > 9000) {
#ifdef DOORBREACH_LIVE_PROBES
            char msg[168]{};
            std::snprintf(msg, sizeof(msg), "Expansion: task search ended slot=%d ranges=%u rangeIndex=%u cursor=%u token=%u",
                tlsSlot, ranges, rangeIndex, tokenCursor, token);
            host.log(VISE_LOG_INFO, msg);
#endif
            return finish(host, result, {}, token ? "model loading timed out" : "active program did not expose task type");
        }
        if (!findToken() || !modelNative(host, ModelLoaded, request.model)) return false;
        const uint64_t modelCheck = request.kind == EntityKind::Ped ? IsPedModel : IsVehicleModel;
        if (!modelNative(host, modelCheck, request.model))
            return finish(host, result, {}, "streamed model is not of the requested type");
        if (!submit(host)) return finish(host, result, {}, disabled ? "spawn outcome uncertain" : "engine refused task");
        started = now;
    }

    const uintptr_t block = tlsBlock(tlsSlot);
    if (block < AddressFloor || read<uintptr_t>(block + 0x1470) != collector) {
        cancelled = true;
        return false;
    }
    const auto base = read<uintptr_t>(collector + 0x1610);
    const uint32_t stride = read<uint32_t>(collector + 0x161C);
    if (base < AddressFloor || stride < sizeof(uint64_t) || stride > 0x1000) return false;
    const uint32_t index = (static_cast<uint32_t>(holder[0]) >> 4) & 0xFFFFFF;
    const uint64_t address = read<uint64_t>(base + uintptr_t(index) * stride) & 0x00FFFFFFFFFFFFFF;
    std::array<uint64_t, 8> data{};
    if (!readBytes(address, data.data(), sizeof(data))) return false;
    const auto status = (data[2] >> 16) & 0xFF;
    // The collector may move this object. Release its strong reference only after it completes.
    if (status < 5) {
#ifdef DOORBREACH_LIVE_PROBES
        if (now - started > 2000 && (!diagnosed || now - diagnosed > 10000)) {
            diagnosed = now;
            char msg[128]{};
            std::snprintf(msg, sizeof(msg), "Expansion: spawn task still pending, VM status=%u age=%u",
                static_cast<unsigned>(status), now - started);
            host.log(VISE_LOG_INFO, msg);
        }
#endif
        return false;
    }
    const vise::NativeHandle entity{data[5], data[6]};
    if (!changeStrongReference(image + UnpinTask, holder.data(), 0)) {
        disabled = true;
        return finish(host, result, {}, "collector refused task release");
    }
    holder.fill(0);
    if (status != 5 || data[4] || !matches(host, entity, request))
        return finish(host, result, {}, "engine returned no matching entity");
    return finish(host, result, entity, cancelled ? "completed after cancellation" : nullptr);
}

bool EntitySpawn::finish(vise::Host host, SpawnResult& result, vise::NativeHandle entity, const char* error) {
    if (modelHeld) {
        modelNative(host, ReleaseModel, request.model);
        modelHeld = false;
    }
    phase = Phase::Idle;
    result = SpawnResult{request, entity, error};
    return true;
}

bool EntitySpawn::matches(vise::Host host, vise::NativeHandle entity, const SpawnRequest& request) {
    return entity.valid() && entityNative(host, Exists, entity) &&
        entityNative(host, request.kind == EntityKind::Ped ? IsPed : IsVehicle, entity) &&
        entityNative(host, Model, entity) == request.model;
}

} // namespace expansion
