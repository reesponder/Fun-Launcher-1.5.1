#pragma once

#include <array>
#include <vector>
#include <vise.hpp>

namespace expansion {

enum class EntityKind { Ped, Vehicle };

struct SpawnRequest {
    EntityKind kind;
    uint64_t model;
    vise::Vec3 position;
    float heading;
    float vehicleClearance = 4.65f;
};

struct SpawnResult {
    SpawnRequest request;
    vise::NativeHandle entity;
    const char* error;
};

// Keep this instance at a stable address. The game collector receives holder storage.
class EntitySpawn final {
public:
    EntitySpawn() = default;
    EntitySpawn(const EntitySpawn&) = delete;
    EntitySpawn& operator=(const EntitySpawn&) = delete;

    bool queue(vise::Host host, SpawnRequest request, uint32_t now);
    bool tick(vise::Host host, uint32_t now, bool allowCreate, SpawnResult& result);
    bool pending() const { return phase != Phase::Idle; }
    bool failed() const { return disabled; }
    bool waitingForCompletion() const { return phase == Phase::Polling || phase == Phase::VehicleQueue; }

    static bool matches(vise::Host host, vise::NativeHandle entity, const SpawnRequest& request);
    static bool parkingClear(vise::Host host, vise::Vec3 at, float vehicleClearance = 4.65f);

private:
    enum class Phase { Idle, Preparing, Polling, VehicleQueue };
    Phase phase = Phase::Idle;
    bool disabled = false, cancelled = false, modelHeld = false;
    SpawnRequest request{};
    uintptr_t image = 0, collector = 0, table = 0;
    int32_t tlsSlot = -1;
    uint32_t started = 0, ranges = 0, rangeIndex = 0, tokenCursor = 0, token = 0;
    uint32_t diagnosed = 0;
    bool vehicleQueueUncertain = false;
    uintptr_t vehiclePool = 0, vehicleSlots = 0;
    uint32_t lastVehiclePoll = 0;
    std::vector<uint32_t> previousSlots, currentSlots;
    alignas(16) std::array<uint64_t, 4> holder{};

    uint32_t findToken();
    bool submit(vise::Host host);
    bool submitVehicleQueue(vise::Host host, uint32_t now);
    bool pollVehicleQueue(vise::Host host, uint32_t now, SpawnResult& result);
    bool finish(vise::Host host, SpawnResult& result, vise::NativeHandle entity, const char* error);
};

} // namespace expansion
