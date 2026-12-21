#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "Vehicle.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace expansion {
namespace {

// VISE 0.6.2 registry for 1.0.2.1, with the ABI used by its garage UI.
constexpr uint64_t VehicleInUse = 0xE5D157829F6B52FE;
constexpr uint64_t EntityExists = 0xD1F0E9882BD42914;
constexpr uint64_t PedInVehicleSeat = 0x8F49AC9944BF22DD;
constexpr uint64_t EntityModel = 0x6DEF2C9A2589560C;
constexpr uint64_t EntityCoords = 0x6C660BB25792A0F9;
constexpr uint64_t EntityHeading = 0x91D0AAF83DCF226A;
constexpr uint64_t BodyHealth = 0x81CC3E91BDEEC47A;
constexpr uint64_t EngineHealth = 0xBC4DDF7E6F240053;
constexpr uint64_t TankHealth = 0x92AF6741E1A564CA;
constexpr uint64_t Dirt = 0x08DEC77710F86AAA;
constexpr uint64_t InteriorDirt = 0x5F025CB9FDEB6D7D;
constexpr uint64_t EntityIsVehicle = 0xA03313B33C26950B;
constexpr uint64_t DoorLock = 0xF8A2AA2669087595;
constexpr uint64_t DoorLockStatus = 0xB0DB962C379802EB;
constexpr uint64_t FindModSlot = 0xAC7E989CA0303B7A, AddMod = 0xF8D9720AB9633C40;
constexpr uintptr_t ResolveVehicle = 0x00D35050, ModComponent = 0x04E681D0;
constexpr uintptr_t VisualComponent = 0x04EC8C40, GetPlateData = 0x0037D880;
constexpr uintptr_t GetPlateText = 0x012941F0, SetPlateText = 0x038A34C0, UpdatePlateMaterial = 0x03D3B2B0;

bool returned(vise::Host host, uint64_t hash, vise::NativeCall& call, uint32_t cells = 1) {
    return host.invoke_native(hash, call) == VISE_OK && call.ctx.return_count >= cells;
}

std::optional<float> scalar(vise::Host host, uint64_t hash, vise::NativeHandle vehicle) {
    vise::NativeCall call;
    call.push_handle(vehicle);
    if (!returned(host, hash, call)) return {};
    const float value = call.return_f32();
    if (!std::isfinite(value)) return {};
    return value;
}

bool readBytes(uintptr_t address, void* target, size_t length) {
    SIZE_T copied = 0;
    return address >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address),
        target, length, &copied) && copied == length;
}

template<typename T> T read(uintptr_t address) {
    T value{};
    return readBytes(address, &value, sizeof(value)) ? value : T{};
}

uintptr_t verifiedImage(vise::Host host) {
    vise_target_image_info_v1 info{};
    if (host.target_image(&info) != VISE_OK || info.image_size != 0x0B06D000 || info.coff_timestamp != 1794606036)
        return 0;
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"larp-image-b99f876b74d4a77f.dll"));
    return info.base_address == image ? image : 0;
}

uint32_t vehicleId(uintptr_t image, vise::NativeHandle vehicle) {
    alignas(16) const auto argument = vehicle;
    __try {
        const auto address = reinterpret_cast<uintptr_t (*)(const vise::NativeHandle*)>(image + ResolveVehicle)(&argument);
        return read<uint32_t>(address + 0x9C);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

uintptr_t component(uintptr_t image, uintptr_t offset, uint32_t id) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uint32_t)>(image + offset)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool plateText(uintptr_t image, uint32_t id, const char* replacement, std::array<char, 8>& result) {
    const auto visual = component(image, VisualComponent, id);
    const auto owner = read<uintptr_t>(visual + 8);
    if (!owner) return false;
    std::array<char, 8> text{};
    __try {
        const auto plate = reinterpret_cast<uintptr_t (*)(uintptr_t)>(image + GetPlateData)(owner);
        if (!plate) return false;
        if (replacement) {
            reinterpret_cast<int (*)(uintptr_t, const char*, int, int)>(image + SetPlateText)(plate, replacement, 0, 8);
            reinterpret_cast<void (*)(uintptr_t, uintptr_t)>(image + UpdatePlateMaterial)(owner, plate);
        }
        const auto decoded = reinterpret_cast<uintptr_t (*)(uintptr_t)>(image + GetPlateText)(plate);
        if (!readBytes(decoded, text.data(), text.size())) return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    const auto end = std::find(text.begin(), text.end(), '\0');
    const auto first = std::find_if(text.begin(), end, [](char c) { return c != ' '; });
    if (first == end) return false;
    auto last = end;
    while (last > first && last[-1] == ' ') --last;
    for (auto p = first; p < last; ++p) {
        const char ch = *p;
        if (ch != ' ' && !(ch >= 'A' && ch <= 'Z') && !(ch >= '0' && ch <= '9')) return false;
    }
    result.fill(0);
    std::copy(first, last, result.begin());
    return true;
}

} // namespace

std::optional<VehicleObservation> observeDrivenVehicle(vise::Host host, vise::NativeHandle protagonist) {
    if (!protagonist.valid()) return {};
    vise::NativeCall call;
    call.push_handle(protagonist);
    call.push_bool(false);
    if (!returned(host, VehicleInUse, call, 2)) return {};
    const auto vehicle = call.return_handle();
    if (!vehicle.valid()) return {};

    call.reset();
    call.push_handle(vehicle);
    call.push_i32(-1);
    if (!returned(host, PedInVehicleSeat, call, 2) || call.return_handle() != protagonist) return {};
    return observeVehicle(host, vehicle);
}

std::optional<VehicleObservation> observeVehicle(vise::Host host, vise::NativeHandle vehicle) {
    if (!vehicle.valid()) return {};
    vise::NativeCall call;
    call.push_handle(vehicle);
    if (!returned(host, EntityExists, call) || !call.return_bool()) return {};
    call.reset();
    call.push_handle(vehicle);
    if (!returned(host, EntityIsVehicle, call) || !call.return_bool()) return {};
    call.reset();
    call.push_handle(vehicle);
    if (!returned(host, EntityModel, call)) return {};
    const uint64_t model = call.return_u64();
    if (!model) return {};

    call.reset();
    call.push_handle(vehicle);
    call.push_bool(true);
    if (!returned(host, EntityCoords, call, 2)) return {};
    const auto position = call.return_vec3();
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) return {};

    const auto heading = scalar(host, EntityHeading, vehicle);
    if (!heading) return {};
    return VehicleObservation{model, position, *heading,
        scalar(host, BodyHealth, vehicle), scalar(host, EngineHealth, vehicle), scalar(host, TankHealth, vehicle),
        scalar(host, Dirt, vehicle), scalar(host, InteriorDirt, vehicle)};
}

VehicleRecord vehicleRecord(const VehicleObservation& sample, const std::array<int64_t, 2>& id, int state, bool locked) {
    VehicleRecord record{id, sample.model, state, 0xF, {sample.position.x, sample.position.y, sample.position.z,
        sample.headingRadians}, locked ? 1 : 0, {}};
    const std::optional<float> details[] = {sample.bodyHealth, sample.engineHealth, sample.tankHealth, sample.dirt,
        sample.interiorDirt};
    for (size_t i = 0; i < std::size(details); ++i) {
        if (!details[i]) continue;
        record.fields |= 1 << (4 + i);
        record.values[4 + i] = *details[i];
    }
    return record;
}

bool setVehicleLocked(vise::Host host, vise::NativeHandle vehicle, bool locked) {
    vise::NativeCall call;
    call.push_handle(vehicle);
    call.push_i32(locked ? 2 : 1);
    if (host.invoke_native(DoorLock, call) != VISE_OK) return false;
    call.reset();
    call.push_handle(vehicle);
    return returned(host, DoorLockStatus, call) && (locked ? call.return_i32() == 2 : call.return_i32() <= 1);
}

bool restoreVehicleState(vise::Host host, vise::NativeHandle vehicle, const VehicleRecord& saved) {
    // Chassis deformation is not expressible through these normalized attributes.
    constexpr uint64_t setters[]{0x0D73985FAA33551B, 0x74B9AB107423A466, 0x1C4136B3954D6E71,
        0x116EA2F58A73CB9F, 0x5575CDEB38C8B5A0};
    bool applied = true;
    for (size_t i = 0; i < std::size(setters); ++i) {
        const auto value = saved.values[4 + i];
        if (!(saved.fields & (1 << (4+i))) || !std::isfinite(value) || value < 0 || value > 1) continue;
        vise::NativeCall call;
        call.push_handle(vehicle);
        call.push_f32(value);
        applied &= host.invoke_native(setters[i], call) == VISE_OK;
    }
    return setVehicleLocked(host, vehicle, saved.locked != 0) && applied;
}

VehicleLook readVehicleLook(vise::Host host, vise::NativeHandle vehicle) {
    VehicleLook look{};
    const auto image = verifiedImage(host);
    if (!image || !vehicle.valid()) return look;
    const auto id = vehicleId(image, vehicle);
    if (!id) return look;
    if (plateText(image, id, nullptr, look.plate)) look.fields |= 2;
    const auto mods = component(image, ModComponent, id);
    uint32_t count = 0;
    if (!mods || !readBytes(mods + 0x304, &count, sizeof(count)) || count > look.mods.size()) return look;
    const auto items = read<uintptr_t>(mods + 0x308);
    for (uint32_t n = 0; n < count; ++n) {
        const auto item = read<uintptr_t>(items + sizeof(uintptr_t)*n);
        const auto hash = read<uint32_t>(item + 0x20);
        if (!hash) return look;
        look.mods[n] = hash;
    }
    look.count = count;
    look.fields |= 1;
    return look;
}

bool applyVehicleLook(vise::Host host, vise::NativeHandle vehicle, const VehicleLook& look) {
    const auto observed = readVehicleLook(host, vehicle);
    bool applied = true;
    if ((look.fields & 1) && look.count <= look.mods.size()) {
        for (size_t n = 0; n < look.count; ++n) {
            const auto mod = look.mods[n];
            const auto end = observed.mods.begin() + observed.count;
            if (std::find(observed.mods.begin(), end, mod) != end) continue;
            vise::NativeCall slot;
            slot.push_u32(mod);
            if (!mod || !returned(host, FindModSlot, slot) || slot.return_u32() == UINT32_MAX) { applied = false; continue; }
            vise::NativeCall add;
            add.push_handle(vehicle);
            add.push_u32(mod);
            add.push_bool(false);
            applied &= host.invoke_native(AddMod, add) == VISE_OK;
        }
    }
    if ((look.fields & 2) && look.plate != observed.plate) {
        const auto image = verifiedImage(host);
        const auto id = image ? vehicleId(image, vehicle) : 0;
        char text[9]{};
        std::memcpy(text, look.plate.data(), look.plate.size());
        std::array<char, 8> result{};
        applied &= id && plateText(image, id, text, result) && result == look.plate;
    }
    return applied;
}

bool vehicleLookMatches(const VehicleLook& expected, const VehicleLook& observed) {
    if ((expected.fields & observed.fields) != expected.fields) return false;
    if ((expected.fields & 2) && expected.plate != observed.plate) return false;
    if (!(expected.fields & 1)) return true;
    if (expected.count > expected.mods.size() || observed.count > observed.mods.size() || expected.count != observed.count)
        return false;
    return std::is_permutation(expected.mods.begin(), expected.mods.begin() + expected.count, observed.mods.begin());
}

} // namespace expansion
