#pragma once

#include <optional>
#include <vise.hpp>
#include "Exchange.hpp"

namespace expansion {

struct VehicleObservation {
    uint64_t model;
    vise::Vec3 position;
    float headingRadians;
    std::optional<float> bodyHealth, engineHealth, tankHealth, dirt, interiorDirt;
};

// Invoke on the game script tick during free roam. No ownership is inferred.
std::optional<VehicleObservation> observeDrivenVehicle(vise::Host host, vise::NativeHandle protagonist);
std::optional<VehicleObservation> observeVehicle(vise::Host host, vise::NativeHandle vehicle);
VehicleRecord vehicleRecord(const VehicleObservation& sample, const std::array<int64_t, 2>& id, int state, bool locked);
bool restoreVehicleState(vise::Host host, vise::NativeHandle vehicle, const VehicleRecord& saved);
VehicleLook readVehicleLook(vise::Host host, vise::NativeHandle vehicle);
bool applyVehicleLook(vise::Host host, vise::NativeHandle vehicle, const VehicleLook& look);
bool vehicleLookMatches(const VehicleLook& expected, const VehicleLook& observed);
bool setVehicleLocked(vise::Host host, vise::NativeHandle vehicle, bool locked);

} // namespace expansion
