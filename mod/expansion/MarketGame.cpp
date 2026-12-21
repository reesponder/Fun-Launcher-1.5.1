#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "DoorAccess.hpp"
#include "MarketGame.hpp"
#include "Vehicle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace expansion {
namespace {

constexpr uint32_t SafehouseStyle = 0xFA79D23F;
constexpr uint64_t RegisterPrompt = 0x80354D9FD1E3C19F, GrantPrompt = 0x1E2183CFA8476A5B;
constexpr uint64_t ReadPrompt = 0xBBCAC00C33D6CC3C, UnregisterPrompt = 0x00F6E2618E1D85F7;
constexpr uint64_t GetPosition = 0x6C660BB25792A0F9, Visible = 0x37B27ED0E86B4B03;
constexpr uint64_t Screen = 0x272487E09EC3EA2A, Exists = 0xD1F0E9882BD42914;
constexpr uint64_t DeleteEntity = 0x42E65B68B32C7387, DeleteVehicle = 0x73B58F071DF56F62;
constexpr uint64_t StopTracking = 0xE9D4698BB68E2D07;
constexpr uint64_t CurrentVehicle = 0xE5D157829F6B52FE, Passengers = 0x8832864DA60C0E9A;
constexpr uint64_t PedInSeat = 0x8F49AC9944BF22DD;
constexpr uint64_t EntityDead = 0x18AFB44582A4E077;
constexpr uint64_t PositionCollisionLoaded = 0xEC63BA54940423B9;
constexpr uint64_t Stopped = 0x8CECADBE873CCEE5, StandStill = 0x126CE6A66E641EC1;
constexpr uint64_t OnAllWheels = 0xD69AB11FF2A2EE6A;
constexpr uint64_t EnterVehicle = 0xB92F63573DF1AF55, ExitVehicle = 0xC090DDB8AFB2AB20;
constexpr uint32_t ContextButton = 0x86466347;
constexpr uint32_t AlertBackdrop = 2;
constexpr uint64_t SellerModel = 0x37E46824DE0001A9, Blista = 0x2C2AED8CDC208C27;
constexpr uint64_t ContactModel = 0x7CA631FEDD1F9B70;
constexpr uint64_t JasonsGanado = 0x65A46D35B8A9CFAD;
constexpr vise::Vec3 ContactPoint{-2398.2f, -5664.2f, 3.80f};
constexpr vise::Vec3 ContactEntry{-2400.10f, -5663.10f, 3.11f};
constexpr vise::Vec3 RideDestination{-2360.0f, -5653.0f, 3.16f};
constexpr vise::Vec3 DealerAlternate{-2398.48f, -5658.98f, 3.14f};
constexpr vise::Vec3 GarageBay{1452.7f, 1223.75f, 2.9f};
constexpr vise::Vec3 GarageSpareBay{1448.2f, 1223.4f, 2.9f};
constexpr uint64_t GarageBayMarker = 108;
constexpr uint64_t GarageSpareMarker = 109;
constexpr uint32_t ContactSpawnCooldown = 12000;
#ifdef DOORBREACH_LIVE_PROBES
constexpr bool RidesEnabled = true;
#else
constexpr bool RidesEnabled = false;
#endif

struct Place {
    const char* name;
    const char* seller;
    vise::Vec3 approach, hinge, actor, vehicle;
    EstateDoor door;
    bool verified;
};

constexpr std::array<Place, ListingCount> Catalog{{
    {"Key Lento Trailer", "Marcus Reed", {-2358.54f, -5647.70f, 4.93f},
        TrailerDoor.hinge, {-2358.38f, -5644.75f, 4.02f}, {}, TrailerDoor, true},
    {"Willard Center Garage Space", "Morgan Bell", {1421.96f, 1206.57f, 3.11f},
        {}, {1430.40f, 1211.07f, 2.44f}, GarageBay, {}, true},
    {"Dinka Blista ’85", "Owen Hayes", {-2396.05f, -5665.96f, 3.75f},
        {}, {-2399.05f, -5662.40f, 3.04f}, {-2385.75f, -5670.70f, 3.08f}, {}, true},
    {EstateSites[0].name, "", EstateSites[0].entrance.approach, EstateSites[0].entrance.hinge,
        {}, {}, EstateSites[0].entrance, EstateSites[0].verified},
    {EstateSites[1].name, "", EstateSites[1].entrance.approach, EstateSites[1].entrance.hinge,
        {}, {}, EstateSites[1].entrance, EstateSites[1].verified},
}};

constexpr int FirstEstate = 3;
const EstateSite* estateAt(int slot) {
    return slot >= FirstEstate && slot < static_cast<int>(Catalog.size()) ? &EstateSites[slot - FirstEstate] : nullptr;
}

vise::Vec3 estateRoute(const EstateSite& site, bool garage) {
    if (site.gate.id) return site.gate.approach;
    return garage ? site.garageApproach : site.entrance.approach;
}

bool interiorSide(vise::Vec3 at, const EstateDoor& door) {
    return (at.x-door.hinge.x)*(door.inside.x-door.hinge.x) +
        (at.y-door.hinge.y)*(door.inside.y-door.hinge.y) > 0.1f;
}

bool openEntrance(int slot) {
    const auto& door = Catalog[slot].door;
    const bool opened = openListingDoor(door);
    if (const auto* estate = estateAt(slot); opened && estate && estate->secondLeaf.id)
        openListingDoor(estate->secondLeaf);
    return opened;
}

void keepEntrance(int slot, bool keep) {
    keepListingDoorWhileOccupied(Catalog[slot].door.id, keep);
    if (const auto* estate = estateAt(slot); estate && estate->secondLeaf.id)
        keepListingDoorWhileOccupied(estate->secondLeaf.id, keep);
}

bool native(vise::Host host, uint64_t hash, vise::NativeCall& call) {
    return host.invoke_native(hash, call) == VISE_OK && call.ctx.return_count > 0;
}

bool hasEntity(vise::Host host, uint64_t hash, vise::NativeHandle entity) {
    if (!entity.valid()) return false;
    vise::NativeCall call;
    call.push_handle(entity);
    return native(host, hash, call) && call.return_bool();
}

bool entityPosition(vise::Host host, vise::NativeHandle entity, vise::Vec3& out) {
    if (!entity.valid()) return false;
    vise::NativeCall call;
    call.push_handle(entity);
    call.push_bool(true);
    if (!native(host, GetPosition, call) || call.ctx.return_count < 2) return false;
    out = call.return_vec3();
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}

bool collisionReady(vise::Host host, vise::Vec3 at) {
    vise::NativeCall call;
    call.push_vec3(at);
    return native(host, PositionCollisionLoaded, call) && call.return_bool();
}

float distanceSquared(vise::Vec3 a, vise::Vec3 b) {
    const float x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
    return x*x + y*y + z*z;
}

bool coversBay(const VehicleObservation& car, vise::Vec3 bay) {
    const float x = car.position.x - bay.x, y = car.position.y - bay.y;
    return std::abs(0.991f*x + 0.133f*y) < 2.1f && std::abs(-0.133f*x + 0.991f*y) < 1.0f &&
        std::abs(car.position.z - bay.z) < 0.7f && std::abs(std::sin(car.headingRadians)) > 0.86f;
}

bool coversEstateBay(const VehicleObservation& car, const EstateSite& site) {
    const float x = car.position.x - site.garageBay.x, y = car.position.y - site.garageBay.y;
    const float cosine = std::cos(site.garageHeading), sine = std::sin(site.garageHeading);
    return std::abs(cosine*x + sine*y) < 2.3f && std::abs(-sine*x + cosine*y) < 2.6f &&
        std::abs(car.position.z - site.garageBay.z) < 0.9f;
}

vise::Vec3 garageRoute(int state, vise::Vec3 last) {
    if (state == 4) return Catalog[1].approach;
    if (const auto* estate = state >= 5 ? estateAt(FirstEstate + state - 5) : nullptr)
        return estateRoute(*estate, true);
    return last;
}

bool promptAction(vise::Host host, uint64_t key, uint32_t id, bool answer = false) {
    vise::NativeCall call;
    call.push_u32(id);
    return host.invoke_native(key, call) == VISE_OK && (!answer || call.return_bool());
}

uint32_t showPrompt(vise::Host host, vise::Vec3 pos, const char* title) {
    uint64_t text = 0;
    if (host.resolve_native_name("VISE::_SET_INTERACTION_PROMPT_TEXT", &text) != VISE_OK) return 0;
    vise::NativeCall call;
    call.push_u32(ContextButton);
    call.push_vec3(pos);
    call.push_handle({});
    call.push_vec3({});
    call.push_bool(false);
    call.push_bool(false);
    call.push_i32(0);
    call.push_bool(false);
    if (!native(host, RegisterPrompt, call)) return 0;
    const auto id = call.return_u32();
    if (!id) return 0;
    call.reset();
    call.push_u32(id);
    call.push_u64(reinterpret_cast<uintptr_t>(title));
    if (host.invoke_native(text, call) == VISE_OK && promptAction(host, GrantPrompt, id)) return id;
    promptAction(host, UnregisterPrompt, id);
    return 0;
}

bool seated(vise::Host host, vise::NativeHandle character) {
    vise::NativeCall call;
    call.push_handle(character);
    call.push_bool(false);
    return native(host, CurrentVehicle, call) && hasEntity(host, Exists, call.return_handle());
}

vise::NativeHandle drivenWithPlate(vise::Host host, vise::NativeHandle protagonist, const VehicleRecord& saved) {
    if (!(saved.look.fields & 2)) return {};
    vise::NativeCall current;
    current.push_handle(protagonist);
    current.push_bool(false);
    if (!native(host, CurrentVehicle, current) || current.ctx.return_count < 2) return {};
    const auto vehicle = current.return_handle();
    if (!vehicle.valid()) return {};
    const auto observed = observeDrivenVehicle(host, protagonist);
    const vise::Vec3 last{saved.values[0], saved.values[1], saved.values[2]};
    if (!observed || observed->model != saved.model || distanceSquared(last, observed->position) > 6*6) return {};
    const auto look = readVehicleLook(host, vehicle);
    return (look.fields & 2) && look.plate == saved.look.plate ? vehicle : vise::NativeHandle{};
}

bool occupied(vise::Host host, vise::NativeHandle vehicle) {
    vise::NativeCall driver;
    driver.push_handle(vehicle);
    driver.push_i32(-1);
    if (!native(host, PedInSeat, driver) || hasEntity(host, Exists, driver.return_handle())) return true;
    vise::NativeCall count;
    count.push_handle(vehicle);
    return !native(host, Passengers, count) || count.return_i32() != 0;
}

bool occupant(vise::Host host, vise::NativeHandle vehicle, int seat, vise::NativeHandle& ped) {
    vise::NativeCall call;
    call.push_handle(vehicle);
    call.push_i32(seat);
    if (!native(host, PedInSeat, call) || call.ctx.return_count < 2) return false;
    ped = call.return_handle();
    if (!hasEntity(host, Exists, ped)) ped = {};
    return true;
}

vise::NativeHandle activeStoryCar(vise::Host host, vise::NativeHandle protagonist) {
    vise::NativeCall current;
    current.push_handle(protagonist);
    current.push_bool(false);
    if (!native(host, CurrentVehicle, current) || current.ctx.return_count < 2) return {};
    auto vehicle = current.return_handle();
    vise::NativeHandle driver{};
    if (!EntitySpawn::matches(host, vehicle, {EntityKind::Vehicle, JasonsGanado, {}, 0}) ||
        !occupant(host, vehicle, -1, driver) || driver != protagonist) return {};
    return vehicle;
}

bool moveParkedVehicle(vise::Host host, vise::NativeHandle vehicle, vise::Vec3 to) {
    vise::NativeCall move;
    move.push_handle(vehicle);
    move.push_vec3(to);
    move.push_bool(false);
    move.push_bool(false);
    move.push_bool(false);
    move.push_f32(0);
    if (host.invoke_native(0x53E25C7ADC65CCAE, move) != VISE_OK) return false;
    vise::Vec3 actual{};
    return entityPosition(host, vehicle, actual) && distanceSquared(to, actual) < 4.0f;
}

void idleBriefly(vise::Host host, vise::NativeHandle ped, int32_t milliseconds) {
    vise::NativeCall task;
    task.push_handle(ped);
    task.push_i32(milliseconds);
    host.invoke_native(StandStill, task);
}

bool showPed(vise::Host host, vise::NativeHandle ped) {
    vise::NativeCall call;
    call.push_handle(ped);
    call.push_bool(true);
    return host.invoke_native(Visible, call) == VISE_OK;
}

void retire(vise::Host host, SpawnResult& result) {
    if (!result.entity.valid()) return;
    if (!EntitySpawn::matches(host, result.entity, result.request)) { result = {}; return; }
    const bool vehicle = result.request.kind == EntityKind::Vehicle;
    if (vehicle && occupied(host, result.entity)) return;
    alignas(16) auto storage = result.entity;
    vise::NativeCall call;
    call.push_u64(reinterpret_cast<uintptr_t>(&storage));
    // Let an entity already visible to the player blend back into normal streaming.
    const uint64_t action = hasEntity(host, Screen, result.entity) ? StopTracking :
        vehicle ? DeleteVehicle : DeleteEntity;
    if (host.invoke_native(action, call) == VISE_OK) result = {};
}

constexpr bool pageApi(const vise_gameui_api_v1& ui) {
    return ui.size >= offsetof(vise_gameui_api_v1, page_poll) + sizeof(ui.page_poll) &&
        ui.page_show && ui.page_close && ui.page_poll;
}

uint64_t makePhoneIcon(const vise_gameui_api_v1& ui) {
    if (ui.size < offsetof(vise_gameui_api_v1, picture_rgba) + sizeof(ui.picture_rgba) || !ui.picture_rgba) return 0;
    constexpr int size = 64;
    std::array<uint8_t, size * size * 4> pixels{};
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int d = std::abs(x - 31);
            const bool roof = y >= 13 + d && y <= 18 + d && d < 19;
            const bool wall = y >= 31 && y <= 49 && d <= 14;
            const bool doorway = y >= 37 && d <= 4;
            const bool house = roof || (wall && !doorway);
            const size_t p = (y * size + x) * 4;
            pixels[p] = house ? 244 : 21;
            pixels[p + 1] = house ? 222 : 52;
            pixels[p + 2] = house ? 164 : 69;
            pixels[p + 3] = 255;
        }
    }
    uint64_t result = 0;
    return ui.picture_rgba(ui.ctx, "doorbreach_local_icon", size, size, pixels.data(), pixels.size(), &result) == VISE_OK ?
        result : 0;
}

uint32_t mapGlyph(const vise_gameui_api_v1& ui, const char* name, const std::array<uint8_t, 8>& rows) {
    if (ui.size < offsetof(vise_gameui_api_v1, map_sprite_add) + sizeof(ui.map_sprite_add) || !ui.map_sprite_add) return 0;
    constexpr uint32_t side = 32;
    std::array<uint8_t, side * side * 4> rgba{};
    for (uint32_t y = 0; y < side; ++y) {
        for (uint32_t x = 0; x < side; ++x) {
            if (!(rows[y/4] & (0x80 >> (x/4)))) continue;
            const size_t pixel = (y*side + x)*4;
            for (size_t channel = 0; channel < 4; ++channel) rgba[pixel + channel] = 255;
        }
    }
    vise_gameui_map_sprite_v1 sprite{};
    sprite.size = sizeof(sprite);
    sprite.name = name;
    sprite.rgba = rgba.data();
    sprite.width = sprite.height = side;
    sprite.shape = VISE_GAMEUI_MAP_SPRITE_SHAPE_ROUNDED;
    sprite.fit = VISE_GAMEUI_MAP_SPRITE_FIT_INSIDE;
    uint32_t value = 0;
    return ui.map_sprite_add(ui.ctx, &sprite, &value) == VISE_OK ? value : 0;
}

uint32_t marketStyle(const vise_gameui_api_v1& ui, const char* key, uint32_t color, float scale, uint32_t glyph = 0) {
    if (ui.size < offsetof(vise_gameui_api_v1, map_style_add) + sizeof(ui.map_style_add) || !ui.map_style_add)
        return SafehouseStyle;
    const vise_gameui_map_style_v1 style{sizeof(style), VISE_GAMEUI_MAP_STYLE_SPRITE_COLOR |
        VISE_GAMEUI_MAP_STYLE_SCALE, key, SafehouseStyle, glyph, color, 0, scale, 0};
    uint32_t value = 0;
    return ui.map_style_add(ui.ctx, &style, &value) == VISE_OK && value ? value : SafehouseStyle;
}

} // namespace

void MarketGame::hidePrompt(vise::Host host) {
    if (prompt) promptAction(host, UnregisterPrompt, prompt);
    prompt = promptFor = 0;
}

void MarketGame::closePage(const vise_gameui_api_v1& ui) {
    if (page && pageApi(ui)) ui.page_close(ui.ctx, page);
    page = 0;
    contactPage = false;
    phoneTab = PhoneTab::None;
}

void MarketGame::announce(const vise_gameui_api_v1& ui, const char* title, const char* detail) {
    if (ui.size < offsetof(vise_gameui_api_v1, notice_show) + sizeof(ui.notice_show) || !ui.notice_show) return;
    uint32_t notice = 0;
    ui.notice_show(ui.ctx, 1, title, detail, 0, 5, nullptr, 0, &notice);
}

void MarketGame::reconcileMap(vise::Host host, const vise_gameui_api_v1& ui) {
    if (!saleStyle && (available || owned)) {
        const auto carGlyph = mapGlyph(ui, "doorbreach_car_glyph", {0, 0x3C, 0x42, 0xFF, 0xA5, 0xFF, 0xC3, 0});
        const auto bayGlyph = mapGlyph(ui, "doorbreach_bay_glyph", {0, 0x7C, 0x46, 0x46, 0x7C, 0x40, 0x40, 0});
        saleStyle = marketStyle(ui, "doorbreach_property_sale", 0x6CC489, 1.0f);
        ownedStyle = marketStyle(ui, "doorbreach_property_owned", 0x72A8EA, 1.0f);
        vehicleStyle = marketStyle(ui, "doorbreach_dealer", 0xF5BB72, 0.85f, carGlyph);
        garageStyle = marketStyle(ui, "doorbreach_garage_sale", 0xD5A76F, 0.95f, bayGlyph);
        garageOwnedStyle = marketStyle(ui, "doorbreach_garage_owned", 0x94C8EA, 0.95f, bayGlyph);
    }
    for (size_t n = 0; n < Catalog.size(); ++n) {
        const int64_t bit = 1LL << n;
        const uint8_t want = !Catalog[n].verified || !(modules & (n == 2 ? 2 : 1)) ? 0 :
            (owned & bit) ? (n == 2 ? 0 : 2) : (available & bit) ? 1 : 0;
        if (markers[n] == want && (want != 1 || markerPrices[n] == asking[n])) continue;
        if (markers[n] && !map.remove(host, ui, 100 + n)) continue;
        markers[n] = 0;
        if (want) {
            char label[144]{};
            if (want == 2) std::snprintf(label, sizeof(label), "%s · Owned", Catalog[n].name);
            else std::snprintf(label, sizeof(label), "%s · $%lld", Catalog[n].name, static_cast<long long>(asking[n]));
            const uint32_t style = n == 1 ? (want == 2 ? garageOwnedStyle : garageStyle) :
                want == 2 ? ownedStyle : n == 2 ? vehicleStyle : saleStyle;
            const auto* estate = estateAt(static_cast<int>(n));
            const auto at = estate ? estateRoute(*estate, false) : Catalog[n].approach;
            if (map.place(host, ui, 100 + n, style, at, label)) {
                markers[n] = want;
                markerPrices[n] = asking[n];
            }
        }
    }
}

void MarketGame::updateVehicle(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
    const MarketFrame& frame, uint32_t now) {
    const bool own = (modules & 2) && (owned & 4) && (savedCar.id[0] || savedCar.id[1]);
    const bool sameActor = vehicleCharacter == frame.character && vehicleGeneration == frame.identity.generation;
    if (car.entity.valid() && !sameActor && frame.character && frame.freeRoam)
        retire(host, car);
    if (car.entity.valid() && !EntitySpawn::matches(host, car.entity, car.request)) car = {};
    if (!car.entity.valid()) healthyVehicleSince = vehicleDeadSince = 0;
    if (!car.entity.valid() && own && savedCar.state != 3 && havePosition && !onFoot && !factory.pending() &&
            now - lastRestoreAttempt > 2500) {
        lastRestoreAttempt = now;
        if (const auto handle = drivenWithPlate(host, frame.protagonist, savedCar); handle.valid()) {
            car = {{EntityKind::Vehicle, savedCar.model, {}, savedCar.values[3]}, handle, nullptr};
            vehicleGeneration = frame.identity.generation;
            vehicleCharacter = frame.character;
            lockState = savedCar.locked != 0;
            lookUnrestored = false;
        }
    }
    if (car.entity.valid() && sameActor && own && inspectLookAt && static_cast<int32_t>(now - inspectLookAt) >= 0) {
        const auto observed = readVehicleLook(host, car.entity);
        lookUnrestored = !vehicleLookMatches(restoredLook, observed);
        if (lookUnrestored && !lookRetried && !occupied(host, car.entity)) {
            lookRetried = true;
            applyVehicleLook(host, car.entity, restoredLook);
            inspectLookAt = now + 1400;
        } else {
            if (lookUnrestored) announce(ui, "Dinka Blista", "Some vehicle appearance details could not be restored.");
            inspectLookAt = 0;
        }
    }
    if (car.entity.valid() && sameActor && own && havePosition && now - lastVehicleSample >= 1600) {
        lastVehicleSample = now;
        if (const auto snapshot = observeVehicle(host, car.entity); snapshot &&
            distanceSquared(position, snapshot->position) < 70*70 && collisionReady(host, snapshot->position)) {
            const bool dead = hasEntity(host, EntityDead, car.entity);
            const bool severeDamage = snapshot->bodyHealth.value_or(1.0f) <= 0.20f ||
                snapshot->tankHealth.value_or(1.0f) <= 0.10f;
            if (dead) {
                if (!vehicleDeadSince) vehicleDeadSince = now;
                // A just-streamed entity may briefly have zero engine health.
                if (!healthyVehicleSince || now - vehicleDeadSince < 3000 || !severeDamage) {
                    if (now - vehicleDeadSince >= 3000 && !vehicleOutcomeUncertain) {
                        vehicleOutcomeUncertain = true;
                        host.log(VISE_LOG_WARN, "Expansion: unconfirmed vehicle loss; kept last verified snapshot");
                    }
                    return;
                }
            } else {
                if (!healthyVehicleSince && snapshot->engineHealth.value_or(0.0f) > 0.01f)
                    healthyVehicleSince = now;
                vehicleDeadSince = 0;
                vehicleOutcomeUncertain = false;
            }
            int state = dead ? 3 : occupied(host, car.entity) ? 2 : 1;
            if (state == 1 && hasEntity(host, Stopped, car.entity) && hasEntity(host, OnAllWheels, car.entity)) {
                if ((owned & 2) && (coversBay(*snapshot, GarageBay) || coversBay(*snapshot, GarageSpareBay))) state = 4;
                else for (std::size_t n = 0; n < EstateSites.size(); ++n)
                    if (EstateSites[n].verified && (owned & (1LL << (FirstEstate + n))) &&
                        coversEstateBay(*snapshot, EstateSites[n])) {
                        state = static_cast<int>(5 + n);
                        break;
                    }
            }
            parkingDisplaced = state == 1 && hasEntity(host, Stopped, car.entity) && !hasEntity(host, OnAllWheels, car.entity);
            liveRecord = vehicleRecord(*snapshot, savedCar.id, state, lockState);
            if (!inspectLookAt && now - lastLookSample > 12000 && state != 3) {
                liveRecord.look = readVehicleLook(host, car.entity);
                if (lookUnrestored) liveRecord.look.fields &= ~restoredLook.fields;
                lastLookSample = now;
            }
            exchange.observeVehicle(liveRecord);
        }
    }

    constexpr uint64_t OwnedMarker = 140;
    if (own && savedCar.state != 3 && liveRecord.state != 3) {
        const auto& values = liveRecord.id == savedCar.id ? liveRecord.values : savedCar.values;
        const vise::Vec3 at{values[0], values[1], values[2]};
        const bool garageParked = savedCar.state >= 4;
        if (!vehicleMarked || distanceSquared(at, vehicleMarker) > 16.0f) {
            if (vehicleMarked) map.remove(host, ui, OwnedMarker);
            vehicleMarked = map.place(host, ui, OwnedMarker, ownedStyle ? ownedStyle : SafehouseStyle,
                garageRoute(savedCar.state, at), garageParked ? "Dinka Blista · Garage" : "Dinka Blista · Last location");
            if (vehicleMarked) vehicleMarker = at;
        }
        const float distance = distanceSquared(position, at);
        if (!car.entity.valid() && !vehicleOutcomeUncertain && !factory.pending() && !restoringCar &&
            scene == Scene::Idle && havePosition && inWorldSince && now-inWorldSince >= 8000 &&
            distance > 13*13 && distance < 95*95 && now - lastRestoreAttempt > 11000) {
            lastRestoreAttempt = now;
            const float clearance = savedCar.state >= 4 ? 2.65f : 4.65f;
            if (!collisionReady(host, at)) return;
            parkingBlocked = !EntitySpawn::parkingClear(host, at, clearance);
            if (!parkingBlocked) {
                restoringCar = factory.queue(host, {EntityKind::Vehicle, savedCar.model, at, savedCar.values[3], clearance}, now);
                if (restoringCar) {
                    vehicleGeneration = frame.identity.generation;
                    vehicleCharacter = frame.character;
                    host.log(VISE_LOG_INFO, "Expansion: parked vehicle restoration queued");
                }
            }
        }
        if (car.entity.valid() && sameActor && havePosition && distance > 115*115 &&
            !hasEntity(host, Screen, car.entity) && !occupied(host, car.entity))
            retire(host, car);
    } else {
        if (vehicleMarked && map.remove(host, ui, OwnedMarker)) vehicleMarked = false;
    }
}

void MarketGame::startContact(vise::Host host, const vise_gameui_api_v1& ui, const MarketFrame& frame, uint32_t now) {
    if (slot < 0 || slot >= static_cast<int32_t>(Catalog.size())) return;
    const auto& entry = Catalog[slot];
    host.log(VISE_LOG_INFO, "Expansion: local listing interaction");
    sceneGeneration = frame.identity.generation;
    sceneCharacter = frame.character;
    sceneStarted = now;
    if (owned & (1LL << slot)) {
        if (slot == 1) showPhoneTab(ui, PhoneTab::Garage);
        else if (entry.door.id && openEntrance(slot)) scene = Scene::Touring;
        else announce(ui, entry.name, "Approach the entrance. The doors are temporarily unavailable.");
        return;
    }
    if (estateAt(slot)) {
        present(ui, frame, false);
        return;
    }
    const SpawnRequest request{EntityKind::Ped, SellerModel, entry.actor, 2.2f};
    if (factory.queue(host, request, now)) {
        host.log(VISE_LOG_INFO, "Expansion: viewing requested seller");
        scene = Scene::Preparing;
    } else {
        host.log(VISE_LOG_WARN, "Expansion: viewing seller unavailable at submission");
        announce(ui, entry.name, "The seller is temporarily unavailable.");
        if (entry.door.id && openListingDoor(entry.door)) scene = Scene::Touring;
    }
}

void MarketGame::present(const vise_gameui_api_v1& ui, const MarketFrame& frame, bool confirm) {
    if (slot < 0 || !pageApi(ui)) return;
    closePage(ui);
    const auto& item = Catalog[slot];
    char body[380]{};
    if (confirm) {
        if (offered < 0)
            std::snprintf(body, sizeof(body), "You will receive $%lld in cash and give up ownership.",
                static_cast<long long>(-offered));
        else std::snprintf(body, sizeof(body), "Amount due: $%lld. Cash on hand: $%lld.",
                static_cast<long long>(offered), static_cast<long long>(frame.wallet));
    } else {
        std::snprintf(body, sizeof(body), "%s\nAsking price: $%lld. Cash: $%lld.\n%s",
            seller.entity.valid() ? item.seller : "Self-guided viewing",
            static_cast<long long>(asking[slot]), static_cast<long long>(frame.wallet),
            slot == 1 ? "One space on Level 1. Enter the garage and park in the marked bay." :
            estateAt(slot) ? estateAt(slot)->description :
            item.door.id ? "Kitchen and living area. No garage." : "Used Dinka Blista. Inspect the car before buying.");
    }
    const char* const quote[] = {"Buy at asking price", "Leave", "Make an offer",
        slot == 1 ? "Show parking space" : item.door.id ? "Open for viewing" : "Test drive"};
    const char* const commit[] = {offered < 0 ? "Confirm sale" : "Pay cash", "Cancel"};
    if (ui.page_show(ui.ctx, item.name, body, confirm ? commit : quote, confirm ? 2 : 4, 25, AlertBackdrop, &page) != VISE_OK) {
        announce(ui, item.name, "The offer could not be opened.");
        return;
    }
    scene = confirm ? Scene::Confirm : Scene::Quote;
}

void MarketGame::clearScene(vise::Host host, const vise_gameui_api_v1& ui) {
    hidePrompt(host);
    closePage(ui);
    if (slot >= 0) keepEntrance(slot, false);
    for (const auto& estate : EstateSites) keepListingDoorWhileOccupied(estate.gate.id, false);
    touringEstate = -1;
    retire(host, seller);
    map.remove(host, ui, GarageBayMarker);
    map.remove(host, ui, GarageSpareMarker);
    if (ride == RideStage::None) retire(host, companion);
    if (scene != Scene::Awaiting) scene = Scene::Idle;
    slot = -1;
}

bool MarketGame::canCompleteEstatePayment(int listing, bool selling) const {
    if (listing < FirstEstate) return true;
    const auto* estate = estateAt(listing);
    return estate && estate->verified && (modules & 1) && scene == Scene::Awaiting && slot == listing &&
        havePosition && onFoot && distanceSquared(position, estate->entrance.approach) < 5*5 &&
        (!selling || !interiorSide(position, estate->entrance));
}

void MarketGame::showContact(const vise_gameui_api_v1& ui) {
    if (!pageApi(ui) || !companion.entity.valid()) return;
    const char* response = contact.affinity == 0 ? "Hey, I just got back to Key Lento. Do you live around here too?" :
        homeMeeting() ? "Thanks for inviting me. Nice place you've got here." :
        activeMeeting() ? "Glad you're here. Let's take a walk." :
        "Good to see you. Got time to catch up later?";
    const bool rideOffered = RidesEnabled && contact.meetingState == 1 && (((owned & 4) && car.entity.valid()) || storyCar.valid());
    const char* const buttons[] = {contact.affinity == 0 ? "Exchange numbers" :
        homeMeeting() ? "Welcome guest" : activeMeeting() ? "Meet Nora" : "Arrange a meeting",
        "End conversation", "Cancel meeting", "Offer a ride"};
    contactPage = ui.page_show(ui.ctx, "Nora Alvarez", response, buttons, rideOffered ? 4 : activeMeeting() ? 3 : 2,
        25, AlertBackdrop, &page) == VISE_OK && page;
}

void MarketGame::updateContact(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange) {
    constexpr uint64_t MeetingMarker = 151;
    if ((modules & 4) && activeMeeting()) {
        if (!meetingMarked)
            meetingMarked = map.place(host, ui, MeetingMarker, SafehouseStyle,
                homeMeeting() ? Catalog[0].approach : ContactPoint,
                homeMeeting() ? "Nora's visit" : "Meet Nora");
    } else if (meetingMarked && map.remove(host, ui, MeetingMarker)) {
        meetingMarked = false;
    }
    if (!(modules & 4) && companion.entity.valid() && ride == RideStage::None) retire(host, companion);
    const int32_t reply = exchange.contactReply();
    switch (reply) {
    case 1:
        announce(ui, "Nora Alvarez", "Sure, here's my number. Text me when you're around.");
        break;
    case 2:
        announce(ui, "Nora Alvarez", "Sounds good. See you at the parking lot in a bit.");
        map.startRoute(host, MeetingMarker, ContactPoint);
        break;
    case 7:
        announce(ui, "Nora Alvarez", "Sure, I'd love to see your trailer. I'll meet you there.");
        map.startRoute(host, MeetingMarker, Catalog[0].approach);
        break;
    case 3:
        announce(ui, "Nora Alvarez", "Thanks for hanging out. See you later.");
        retire(host, companion);
        break;
    case 4:
        announce(ui, "Nora Alvarez", "No worries. We'll catch up another time.");
        break;
    case 5:
    case 6:
        announce(ui, "Nora Alvarez", "Now's not a good time. Try again later.");
        break;
    default:
        break;
    }
}

void MarketGame::startRide(vise::Host host, const vise_gameui_api_v1& ui, uint32_t now) {
    if (!RidesEnabled || ride != RideStage::None || contact.meetingState != 1 || !companion.entity.valid()) return;
    vise::Vec3 at{};
    const bool ownCarNearby = (owned & 4) && entityPosition(host, car.entity, at) && distanceSquared(position, at) < 25*25;
    const auto candidate = ownCarNearby ? car.entity : storyCar;
    if (!entityPosition(host, candidate, at) || distanceSquared(position, at) > 25*25) {
        announce(ui, "Nora Alvarez", "Sure. Bring your car around and we can get going.");
        return;
    }
    idleBriefly(host, companion.entity, 45000);
    ride = RideStage::WaitingForDriver;
    rideVehicle = candidate;
    rideStarted = now;
    rideInterrupted = rideArrived = false;
    announce(ui, "Nora Alvarez", "Sure. Get in your car and pull up beside me. I'll take the front seat.");
}

void MarketGame::updateRide(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
    const MarketFrame& frame, uint32_t now) {
    if (ride == RideStage::None || now - lastRideCheck < 270) return;
    if (frame.connected && frame.freeRoam && !frame.inWorld) return;
    lastRideCheck = now;
    const auto finish = [&] {
        map.remove(host, ui, 152);
        ride = RideStage::None;
        rideVehicle = {};
    };
    if (!companion.entity.valid() || !hasEntity(host, Exists, companion.entity) ||
        !hasEntity(host, Exists, rideVehicle) || hasEntity(host, EntityDead, rideVehicle)) {
        finish();
        return;
    }
    if (!frame.freeRoam || !frame.connected || !(modules & 4)) rideInterrupted = true;
    const bool stopped = hasEntity(host, Stopped, rideVehicle);
    vise::NativeHandle driver{}, passenger{};
    if (!occupant(host, rideVehicle, -1, driver) || !occupant(host, rideVehicle, 0, passenger)) return;
    const bool inSeat = passenger == companion.entity;
    switch (ride) {
    case RideStage::WaitingForDriver: {
        if (rideInterrupted || now - rideStarted > 45000) { finish(); return; }
        if (!stopped || driver != frame.protagonist) return;
        vise::Vec3 at{}, npc{};
        if (!entityPosition(host, rideVehicle, at) || !entityPosition(host, companion.entity, npc) ||
            distanceSquared(at, npc) > 10*10) return;
        if (passenger.valid()) {
            announce(ui, "Nora Alvarez", "Go on without me. Someone's already in the front seat.");
            finish();
            return;
        }
        vise::NativeCall enter;
        enter.push_handle(companion.entity);
        enter.push_handle(rideVehicle);
        enter.push_i32(7500);
        enter.push_i32(0);
        enter.push_f32(1.0f);
        enter.push_i32(0);
        if (host.invoke_native(EnterVehicle, enter) == VISE_OK) {
            ride = RideStage::Boarding;
            rideStarted = now;
        } else finish();
        return;
    }
    case RideStage::Boarding:
        if (inSeat) {
            ride = RideStage::Travelling;
            rideStarted = now;
            if (!rideInterrupted) {
                map.place(host, ui, 152, SafehouseStyle, RideDestination, "Ride destination");
                map.startRoute(host, 152, RideDestination);
            }
        } else if (now - rideStarted > 8500) {
            announce(ui, "Nora Alvarez", "Maybe another time. I can't get in right now.");
            finish();
        }
        return;
    case RideStage::Travelling: {
        if (!inSeat) { finish(); return; }
        vise::Vec3 at{};
        if (driver != frame.protagonist || now - rideStarted > 180000) rideInterrupted = true;
        rideArrived = !rideInterrupted && entityPosition(host, rideVehicle, at) &&
            distanceSquared(at, RideDestination) < 10*10;
        if (!stopped || (!rideArrived && !rideInterrupted)) return;
        vise::NativeCall leave;
        leave.push_handle(companion.entity);
        leave.push_i32(0);
        leave.push_i32(0);
        if (host.invoke_native(ExitVehicle, leave) == VISE_OK) {
            ride = RideStage::GettingOut;
            rideStarted = now;
        }
        return;
    }
    case RideStage::GettingOut:
        if (!inSeat) {
            if (rideArrived && !rideInterrupted)
                exchange.contactAction(ContactAction::Meet, frame.identity, frame.character);
            finish();
        } else if (now - rideStarted > 12000) {
            // Return the NPC to ordinary behaviour. Do not retry an exit while moving.
            announce(ui, "Nora Alvarez", "I'll wait until it's safe to get out.");
            finish();
        }
        return;
    case RideStage::None:
        return;
    }
}

void MarketGame::updatePhone(const vise_gameui_api_v1& ui, uint32_t now) {
    if (ui.size < offsetof(vise_gameui_api_v1, phone_app_poll) + sizeof(ui.phone_app_poll)) return;
    if (!modules) {
        if (phoneApp && ui.phone_app_remove && ui.phone_app_remove(ui.ctx, phoneApp) == VISE_OK) phoneApp = 0;
        if (!phoneApp && phoneIcon && ui.picture_release && ui.picture_release(ui.ctx, phoneIcon) == VISE_OK)
            phoneIcon = 0;
    } else if (!phoneApp && ui.phone_app_add && now - lastPhoneSetup >= 2600) {
        lastPhoneSetup = now;
        if (!phoneIcon) phoneIcon = makePhoneIcon(ui);
        if (phoneIcon) {
            const auto code = ui.phone_app_add(ui.ctx, "doorbreach_local", "Key Lento", phoneIcon, &phoneApp);
            if (code != VISE_OK && code != VISE_ERR_UNAVAILABLE) phoneApp = 0;
        }
    }
    if ((modules & 4) && contact.affinity > 0) {
        if (!phoneContact && ui.phone_contact_add)
            ui.phone_contact_add(ui.ctx, 0, "Nora Alvarez", "Key Lento", 0, &phoneContact);
    } else if (phoneContact && ui.phone_contact_remove &&
               ui.phone_contact_remove(ui.ctx, phoneContact) == VISE_OK) phoneContact = 0;
}

void MarketGame::showPhoneTab(const vise_gameui_api_v1& ui, PhoneTab tab) {
    if (!pageApi(ui)) return;
    closePage(ui);
    std::array<const char*, 4> buttons{};
    char body[380]{};
    const char* heading = "Key Lento";
    switch (tab) {
    case PhoneTab::Home:
        std::snprintf(body, sizeof(body), "Listings, ownership and meetings.");
        buttons = {"Properties", "Close", "Vehicles", "Contacts"};
        break;
    case PhoneTab::Properties:
        heading = "Properties";
        std::snprintf(body, sizeof(body), "Two villas with private garages. Pay cash at the property.");
        buttons = {(modules & 1) && EstateSites[0].verified ? EstateSites[0].name : "Back", "Back",
            (modules & 1) && EstateSites[1].verified ? EstateSites[1].name : nullptr,
            (modules & 1) && (owned & 3) ? "Previous purchases" : nullptr};
        break;
    case PhoneTab::Estate: {
        const auto* estate = estateAt(selectedEstate);
        if (!estate || !estate->verified || !(modules & 1)) return;
        const auto bit = 1LL << selectedEstate;
        heading = estate->name;
        if (owned & bit) std::snprintf(body, sizeof(body), "%s\nOwned property. Garage: %s.", estate->description,
            savedCar.state == 5 + selectedEstate - FirstEstate ? "occupied by your Blista" : "on the property");
        else std::snprintf(body, sizeof(body), "%s\nPrice: $%lld. Viewing and payment on site.",
            estate->description, static_cast<long long>(asking[selectedEstate]));
        buttons = {"Set waypoint", "Back", (owned & bit) ? "Sell" : nullptr,
            (owned & bit) ? "Garage waypoint" : nullptr};
        break;
    }
    case PhoneTab::LegacyProperties:
        heading = "Previous purchases";
        if (owned & 1) std::snprintf(body, sizeof(body), "Key Lento Trailer · Owned. Kitchen and living area.");
        else std::snprintf(body, sizeof(body), "Your existing parking space at Willard Center.");
        buttons = {(owned & 1) ? "Trailer waypoint" : "Previous garage", "Back",
            (owned & 1) ? "Sell trailer" : nullptr, (owned & 2) && (owned & 1) ? "Previous garage" : nullptr};
        break;
    case PhoneTab::Garage:
        heading = Catalog[1].name;
        if (owned & 2) std::snprintf(body, sizeof(body), "Level 1 · %s. Use an available marked parking space.",
            savedCar.state == 4 ? "occupied 1/1" : "available 1/1");
        else std::snprintf(body, sizeof(body), "Level 1 · One parking space. Viewing at the garage. Price: $%lld.",
            static_cast<long long>(asking[1]));
        buttons = {"Set waypoint", "Back", (owned & 2) && savedCar.state != 4 ? "Sell" : "Show parking spaces",
            (owned & 2) && savedCar.state != 4 ? "Show parking spaces" : nullptr};
        break;
    case PhoneTab::Vehicles:
        heading = "Vehicles";
        if ((owned & 4) && savedCar.state) {
            if (savedCar.state == 3) std::snprintf(body, sizeof(body), "Dinka Blista ’85 · Destroyed.");
            else std::snprintf(body, sizeof(body), "Dinka Blista ’85%s%.*s · %s Body condition: %.0f%%.",
                savedCar.look.fields & 2 ? " · " : "", savedCar.look.fields & 2 ? 8 : 0, savedCar.look.plate.data(),
                vehicleOutcomeUncertain ? "Status needs verification." : parkingDisplaced ? "Vehicle is blocked in its space." :
                parkingBlocked ? "Parking space blocked." : "Last known location.",
                savedCar.values[4] * 100.0f);
        } else if (available & 4)
            std::snprintf(body, sizeof(body), "Dinka Blista ’85 · $%lld. Viewing and test drive at the parking lot.",
                static_cast<long long>(asking[2]));
        else std::snprintf(body, sizeof(body), "No listing available.");
        buttons = {"Set waypoint", "Back", ((owned & 4) && savedCar.state == 1) ? "Sell" : nullptr,
            ((owned & 4) && savedCar.state == 1 && (parkingDisplaced || (parkingBlocked && !car.entity.valid()))) ?
                "Repark nearby" : nullptr};
        break;
    case PhoneTab::Contacts:
        heading = "Contacts";
        if (contact.affinity > 0) {
            std::snprintf(body, sizeof(body), "Nora Alvarez · %s", homeMeeting() ? "Visit scheduled at your trailer." :
                activeMeeting() ? "Meeting scheduled at the Key Lento parking lot." :
                "You can arrange a meeting in Key Lento.");
            buttons = {activeMeeting() ? "Meeting waypoint" : "Invite Nora to the lot", "Back",
                activeMeeting() ? "Cancel meeting" : (owned & 1) ? "Invite to your trailer" : nullptr, nullptr};
        } else {
            std::snprintf(body, sizeof(body), "No saved contacts.");
            buttons = {"Back", "Close", nullptr, nullptr};
        }
        break;
    default: return;
    }
    const uint32_t count = buttons[3] ? 4 : buttons[2] ? 3 : 2;
    if (ui.page_show(ui.ctx, heading, body, buttons.data(), count, 25, AlertBackdrop, &page) == VISE_OK && page) phoneTab = tab;
}

void MarketGame::phoneChoice(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
    const MarketFrame& frame, PhoneTab tab, int choice) {
    if (tab == PhoneTab::Home) {
        if (choice == 1) showPhoneTab(ui, PhoneTab::Properties);
        else if (choice == 3) showPhoneTab(ui, PhoneTab::Vehicles);
        else if (choice == 4) showPhoneTab(ui, PhoneTab::Contacts);
        return;
    }
    if (choice == 2) {
        showPhoneTab(ui, tab == PhoneTab::Estate || tab == PhoneTab::LegacyProperties ? PhoneTab::Properties :
            tab == PhoneTab::Garage ? PhoneTab::LegacyProperties : PhoneTab::Home);
        return;
    }
    if (tab == PhoneTab::Properties && (modules & 1)) {
        if (choice == 4 && (owned & 3)) showPhoneTab(ui, PhoneTab::LegacyProperties);
        else if (choice == 1 || choice == 3) {
            selectedEstate = choice == 1 ? FirstEstate : FirstEstate + 1;
            if (Catalog[selectedEstate].verified) showPhoneTab(ui, PhoneTab::Estate);
        }
        return;
    }
    if (tab == PhoneTab::Estate && (modules & 1) && (choice == 1 || choice == 4)) {
        const auto* estate = estateAt(selectedEstate);
        if (estate && estate->verified && (choice == 1 || (owned & (1LL << selectedEstate))) &&
            !map.startRoute(host, 100 + selectedEstate, estateRoute(*estate, choice == 4)))
            announce(ui, "Waypoint", "Could not set a waypoint. Your active waypoint takes priority.");
        return;
    }
    if (tab == PhoneTab::LegacyProperties && (owned & 2) && (choice == 4 || (choice == 1 && !(owned & 1)))) {
        showPhoneTab(ui, PhoneTab::Garage);
        return;
    }
    if (tab == PhoneTab::Garage && (modules & 1) && choice == 1) {
        if (!map.startRoute(host, 101, Catalog[1].approach))
            announce(ui, "Waypoint", "Could not set a waypoint. Your active waypoint takes priority.");
        return;
    }
    if (tab == PhoneTab::Garage && (modules & 1) &&
            (choice == 4 || (choice == 3 && (!(owned & 2) || savedCar.state == 4)))) {
        if (havePosition && distanceSquared(position, GarageBay) < 70*70) {
            map.place(host, ui, GarageBayMarker, garageOwnedStyle ? garageOwnedStyle : SafehouseStyle,
                GarageBay, "Space A · Level 1");
            map.place(host, ui, GarageSpareMarker, garageOwnedStyle ? garageOwnedStyle : SafehouseStyle,
                GarageSpareBay, "Space B · Level 1");
        } else announce(ui, Catalog[1].name, "Approach the garage to view the parking spaces.");
        return;
    }
    if (tab == PhoneTab::Vehicles && choice == 4 && (owned & 4) &&
            (parkingDisplaced || (parkingBlocked && !car.entity.valid()))) {
        const vise::Vec3 from{savedCar.values[0], savedCar.values[1], savedCar.values[2]};
        if (savedCar.state == 1 && havePosition && distanceSquared(position, DealerAlternate) > 5*5 &&
            distanceSquared(position, DealerAlternate) < 70*70 && distanceSquared(from, DealerAlternate) < 25*25 &&
            EntitySpawn::parkingClear(host, DealerAlternate)) {
            if (car.entity.valid()) {
                if (EntitySpawn::matches(host, car.entity, car.request) && !occupied(host, car.entity) &&
                    hasEntity(host, Stopped, car.entity) && moveParkedVehicle(host, car.entity, DealerAlternate)) {
                    parkingDisplaced = parkingBlocked = false;
                    announce(ui, "Dinka Blista", "Your car is waiting in an available space in the same lot.");
                    return;
                }
            } else movingParking = restoringCar = factory.queue(host,
                {EntityKind::Vehicle, savedCar.model, DealerAlternate, 5.3f}, GetTickCount());
            if (restoringCar) {
                vehicleGeneration = frame.identity.generation;
                vehicleCharacter = frame.character;
                return;
            }
        }
        announce(ui, "Dinka Blista", "The alternative parking space is unavailable. Clear some room in the lot.");
    } else if ((tab == PhoneTab::LegacyProperties || tab == PhoneTab::Estate || tab == PhoneTab::Garage ||
                tab == PhoneTab::Vehicles) && choice == 3) {
        const int resale = tab == PhoneTab::LegacyProperties ? 0 : tab == PhoneTab::Garage ? 1 :
            tab == PhoneTab::Estate ? selectedEstate : 2;
        const auto& item = Catalog[resale];
        if (estateAt(resale) && savedCar.state == 5 + resale - FirstEstate) {
            announce(ui, "Resale", "Move your Blista out of this villa's garage before selling.");
            return;
        }
        if (!(modules & (resale == 2 ? 2 : 1)) || !(owned & (1LL << resale)) || minimum[resale] <= 0 ||
            !havePosition || distanceSquared(position, item.approach) > 5.0f*5.0f ||
            (item.door.id && interiorSide(position, item.door)) ||
            (resale == 2 && (!car.entity.valid() || occupied(host, car.entity)))) {
            announce(ui, "Resale", "Return to the property entrance or park near the dealer and get out.");
            return;
        }
        slot = resale;
        sceneGeneration = frame.identity.generation;
        sceneCharacter = frame.character;
        offered = -minimum[resale];
        present(ui, frame, true);
    } else if (tab == PhoneTab::LegacyProperties && choice == 1 && (owned & 1)) {
        if (!map.startRoute(host, 100, Catalog[0].approach))
            announce(ui, "Waypoint", "Could not set a waypoint. Your active waypoint takes priority.");
    } else if (tab == PhoneTab::Vehicles && choice == 1 && ((available | owned) & 4)) {
        const vise::Vec3 at = (owned & 4) ?
            garageRoute(savedCar.state, {savedCar.values[0], savedCar.values[1], savedCar.values[2]}) : Catalog[2].approach;
        if (savedCar.state != 3 && !map.startRoute(host, (owned & 4) ? 140 : 102, at))
            announce(ui, "Waypoint", "Could not set a waypoint. Your active waypoint takes priority.");
    } else if (tab == PhoneTab::Contacts && contact.affinity && choice == 1) {
        if (activeMeeting()) map.startRoute(host, 151, homeMeeting() ? Catalog[0].approach : ContactPoint);
        else exchange.contactAction(ContactAction::Invite, frame.identity, frame.character);
    } else if (tab == PhoneTab::Contacts && choice == 3 && contact.affinity && (activeMeeting() || (owned & 1))) {
        exchange.contactAction(activeMeeting() ? ContactAction::Cancel : ContactAction::InviteHome,
            frame.identity, frame.character);
    }
}

void MarketGame::finishPayment(const vise_gameui_api_v1& ui, Exchange& exchange) {
    const auto result = exchange.result();
    if (result == TransferResult::Paid) {
        char receipt[112]{};
        std::snprintf(receipt, sizeof(receipt), offered < 0 ? "Received $%lld in cash from the sale." :
            "Paid $%lld in cash.", static_cast<long long>(offered < 0 ? -offered : offered));
        announce(ui, slot >= 0 ? Catalog[slot].name : "Receipt", receipt);
    } else if (result == TransferResult::Uncertain || result == TransferResult::RecoveryRequired) {
        announce(ui, "Transaction pending", "The payment needs reconciliation. You will not be charged again.");
    } else if (result == TransferResult::FundsChanged) {
        announce(ui, "Purchase cancelled", "Your cash balance changed. Confirm the offer again.");
    } else {
        announce(ui, "Purchase cancelled", "The offer or active character changed.");
    }
    exchange.acknowledge();
    scene = Scene::Idle;
}

void MarketGame::tick(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange, uint32_t now,
    const MarketFrame& frame) {
    if (!frame.bound && !modules && !factory.pending() && !vehicleMarked && !meetingMarked) return;
    const bool active = frame.connected && frame.bound && frame.freeRoam;
    DWORD foregroundPid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
    const bool keyDown = foregroundPid == GetCurrentProcessId() && (GetAsyncKeyState('F') & 0x8000);
    const bool estateKeyPressed = keyDown && !estateKeyDown &&
        !(GetAsyncKeyState(VK_MENU) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000);
    estateKeyDown = keyDown;
    if (now - lastSample >= 150) {
        lastSample = now;
        int32_t flags = 0;
        int64_t nextAvailable = 0, nextOwned = 0;
        ListingValues nextAsking{}, nextMinimum{}, nextRevision{};
        VehicleRecord nextCar{};
        ContactRecord nextContact{};
        const bool synced = active && exchange.catalog(now, frame.identity, flags, nextAvailable, nextOwned,
            nextAsking, nextMinimum, nextRevision, &nextCar, &nextContact);
        if (synced) {
            available = nextAvailable; owned = nextOwned; asking = nextAsking;
            minimum = nextMinimum; revision = nextRevision; savedCar = nextCar; contact = nextContact;
            modules = flags;
            catalogIdentity = frame.identity;
            lastCatalogSync = now;
        } else if (!active || now - lastCatalogSync > 1800 || catalogIdentity.generation != frame.identity.generation ||
                   catalogIdentity.revision != frame.identity.revision || catalogIdentity.key != frame.identity.key) {
            modules = 0;
        }
        if (!modules) available = owned = 0;
        reconcileMap(host, ui);
        havePosition = active && frame.inWorld && entityPosition(host, frame.protagonist, position);
        if (!havePosition) inWorldSince = 0;
        else if (!inWorldSince) inWorldSince = now;
        onFoot = havePosition && !seated(host, frame.protagonist);
        if (!(modules & 4) || frame.character != 3 || storyCarGeneration != frame.identity.generation) storyCar = {};
        if (RidesEnabled && (modules & 4) && frame.character == 3 && havePosition && !onFoot &&
            now - lastStoryCarCheck >= 700) {
            lastStoryCarCheck = now;
            if (const auto vehicle = activeStoryCar(host, frame.protagonist); vehicle.valid()) {
                storyCar = vehicle;
                storyCarGeneration = frame.identity.generation;
            }
        }
        if (havePosition) map.arrived(host, position);
        if (!(modules & 1) || (havePosition && distanceSquared(position, GarageBay) > 85*85)) {
            map.remove(host, ui, GarageBayMarker);
            map.remove(host, ui, GarageSpareMarker);
        }
        updateVehicle(host, ui, exchange, frame, now);
        updateContact(host, ui, exchange);
        updatePhone(ui, now);
    }
    updateRide(host, ui, exchange, frame, now);
    const bool sameScene = slot < 0 || (frame.identity.generation == sceneGeneration && frame.character == sceneCharacter);
    if (!active || !modules || (!sameScene && scene != Scene::Idle)) {
#ifdef DOORBREACH_LIVE_PROBES
        if (slot >= 0 && scene != Scene::Idle && scene != Scene::Awaiting) {
            char msg[160]{};
            std::snprintf(msg, sizeof(msg), "Expansion: scene reset state=%d active=%d modules=%d identityMatch=%d",
                static_cast<int>(scene), active, modules, sameScene);
            host.log(VISE_LOG_INFO, msg);
        }
#endif
        if (prompt || page || scene != Scene::Idle) clearScene(host, ui);
    }

    SpawnResult spawned{};
    if (factory.tick(host, now, active && ((restoringCar && frame.inWorld && (owned & 4)) || (invitingActor && (modules & 4)) ||
            (sameScene && scene == Scene::Preparing)), spawned)) {
        host.log(spawned.error ? VISE_LOG_WARN : VISE_LOG_INFO,
            spawned.error ? spawned.error : "Expansion: listing exact entity ready");
        if (invitingActor) {
            invitingActor = false;
            const auto meetup = invitingAtHome ? Catalog[0].actor : ContactPoint;
            if (active && (modules & 4) && (!invitingAtHome || homeMeeting()) && havePosition &&
                distanceSquared(position, meetup) < 14*14 &&
                !spawned.error && spawned.entity.valid() && showPed(host, spawned.entity)) {
                companion = spawned;
                companionAtHome = invitingAtHome;
                idleBriefly(host, companion.entity, 26000);
                announce(ui, "Nora Alvarez", companionAtHome ? "Hey, I'm inside. Coming in?" : "Hey! Got a minute?");
            } else retire(host, spawned);
        } else if (restoringCar) {
            const bool relocated = movingParking;
            movingParking = false;
            restoringCar = false;
            if (active && frame.inWorld && (owned & 4) && !spawned.error && spawned.entity.valid() &&
                vehicleGeneration == frame.identity.generation && vehicleCharacter == frame.character) {
                car = spawned;
                healthyVehicleSince = vehicleDeadSince = 0;
                vehicleOutcomeUncertain = false;
                parkingBlocked = false;
                lockState = savedCar.locked != 0;
                if (!restoreVehicleState(host, car.entity, savedCar))
                    announce(ui, "Dinka Blista", "The car was restored, but some settings could not be recovered.");
                restoredLook = savedCar.look;
                lookUnrestored = lookRetried = false;
                if (restoredLook.fields) {
                    applyVehicleLook(host, car.entity, restoredLook);
                    inspectLookAt = now + 4200;
                }
                if (relocated) announce(ui, "Dinka Blista", "Your car is waiting in an available space in the same lot.");
            } else retire(host, spawned);
        } else if (active && sameScene && scene == Scene::Preparing && !spawned.error && spawned.entity.valid() && slot >= 0) {
            if (spawned.request.kind == EntityKind::Ped && showPed(host, spawned.entity)) {
                seller = spawned;
                const auto& item = Catalog[slot];
                if (item.door.id && !openListingDoor(item.door))
                    host.log(VISE_LOG_WARN, "Expansion: listing entrance did not accept viewing access");
                idleBriefly(host, seller.entity, 26000);
                announce(ui, item.seller, slot == 1 ? "Meet me on Level 1." :
                    item.door.id ? "Feel free to look around. I'm inside." : "Want to take a look at the Blista?");
                scene = Scene::Touring;
            } else if (spawned.request.kind == EntityKind::Vehicle) {
                car = spawned;
                vehicleGeneration = frame.identity.generation;
                vehicleCharacter = frame.character;
                lockState = false;
                scene = Scene::TestDrive;
                announce(ui, Catalog[slot].name, "The car is waiting in the lot. Return to the dealer to buy it.");
            } else {
                retire(host, spawned);
                scene = Scene::Touring;
            }
        } else {
            retire(host, spawned);
            if (scene == Scene::Preparing && slot >= 0) {
                const auto& item = Catalog[slot];
                announce(ui, item.name, "The seller hasn't arrived. You can look around on your own.");
                if (item.door.id) openListingDoor(item.door);
                scene = Scene::Touring;
            }
        }
    }
    if (scene == Scene::Preparing && sceneStarted && now - sceneStarted > 9500 && slot >= 0) {
        const auto& item = Catalog[slot];
        host.log(VISE_LOG_WARN, "Expansion: viewing switched to self-guided fallback");
        announce(ui, item.name, "The seller hasn't arrived. You can look around on your own.");
        if (item.door.id) openListingDoor(item.door);
        scene = Scene::Touring;
    }
    if (scene == Scene::Awaiting && exchange.state() == TransferState::Finished) finishPayment(ui, exchange);
    if (scene == Scene::Awaiting || !active || !modules || foregroundPid != GetCurrentProcessId()) return;

    if (!page && phoneApp && ui.phone_app_poll) {
        uint32_t launch = 0;
        if (ui.phone_app_poll(ui.ctx, phoneApp, &launch) == VISE_OK && launch == phoneApp) {
            showPhoneTab(ui, PhoneTab::Home);
            lastInput = now;
            return;
        }
    }
    if (!page && phoneContact && ui.phone_contact_poll) {
        uint32_t called = 0;
        if (ui.phone_contact_poll(ui.ctx, phoneContact, &called) == VISE_OK && called == phoneContact) {
            showPhoneTab(ui, PhoneTab::Contacts);
            lastInput = now;
            return;
        }
    }

    if (page) {
        int32_t choice = 0;
        if (ui.page_poll(ui.ctx, page, &choice) != VISE_OK || !choice || now - lastInput < 300) return;
        lastInput = now;
        const bool confirm = scene == Scene::Confirm, social = contactPage;
        const auto tab = phoneTab;
        closePage(ui);
        if (tab != PhoneTab::None) {
            phoneChoice(host, ui, exchange, frame, tab, choice);
            return;
        }
        if (social) {
            if (choice == 1 && companion.entity.valid())
                exchange.contactAction(contact.affinity == 0 ? ContactAction::ExchangeDetails :
                    activeMeeting() ? ContactAction::Meet : ContactAction::Invite,
                    frame.identity, frame.character);
            else if (choice == 3 && activeMeeting())
                exchange.contactAction(ContactAction::Cancel, frame.identity, frame.character);
            else if (choice == 4) startRide(host, ui, now);
            return;
        }
        if (slot < 0) { scene = Scene::Idle; return; }
        const auto& item = Catalog[slot];
        if (choice == 2) { scene = Scene::Touring; return; }
        if (!confirm && choice == 4) {
            if (slot == 1) {
                map.place(host, ui, GarageBayMarker, garageOwnedStyle ? garageOwnedStyle : SafehouseStyle,
                    GarageBay, "Space A · Level 1");
                map.place(host, ui, GarageSpareMarker, garageOwnedStyle ? garageOwnedStyle : SafehouseStyle,
                    GarageSpareBay, "Space B · Level 1");
            }
            else if (item.door.id) {
                if (openEntrance(slot)) {
                    if (estateAt(slot)) touringEstate = slot;
                } else announce(ui, item.name, "The doors are temporarily unavailable.");
            }
            else if (!car.entity.valid() && EntitySpawn::parkingClear(host, item.vehicle) &&
                     factory.queue(host, {EntityKind::Vehicle, Blista, item.vehicle, 5.3f}, now)) {
                scene = Scene::Preparing;
                sceneStarted = now;
                return;
            }
            scene = Scene::Touring;
            return;
        }
        if (!confirm && (choice == 1 || choice == 3)) {
            offered = choice == 3 ? std::max(minimum[slot], asking[slot] * 85 / 100) : asking[slot];
            present(ui, frame, true);
            return;
        }
        if (confirm && choice == 1) {
            const auto checkedCar = slot == 2 && car.entity.valid() ? observeVehicle(host, car.entity) : std::nullopt;
            if (slot == 2 && (!checkedCar || checkedCar->model != Blista || occupied(host, car.entity) ||
                    distanceSquared(checkedCar->position, item.approach) > 25*25)) {
                announce(ui, item.name, "Return the car to the lot and get out before purchasing.");
                scene = Scene::Touring;
                return;
            }
            if (checkedCar && offered > 0) {
                auto observation = vehicleRecord(*checkedCar, {}, 1, false);
                observation.look = readVehicleLook(host, car.entity);
                exchange.observeVehicle(observation);
            }
            if (offered < 0 && frame.wallet > MaxCashBalance + offered) announce(ui, item.name, "Your wallet cannot hold the payout.");
            else if (frame.wallet < offered) announce(ui, item.name, "Not enough cash.");
            else if (exchange.catalog(now, frame.identity, modules, available, owned, asking, minimum, revision) &&
                     ((offered < 0 ? owned : available) & (1LL << slot)) &&
                     exchange.offer(now, slot, frame.character, asking[slot], revision[slot], offered, frame.wallet,
                        frame.identity)) {
                scene = Scene::Awaiting;
                return;
            } else announce(ui, item.name, "The offer is temporarily unavailable.");
        }
        scene = Scene::Touring;
        return;
    }

    if (scene == Scene::Preparing || !havePosition) return;
    if (slot >= 0 && distanceSquared(position, Catalog[slot].approach) > 40.0f * 40.0f) {
        clearScene(host, ui);
        if (car.entity.valid() && !(owned & 4)) retire(host, car);
    }
    if (onFoot && homeMeeting() && !companion.entity.valid() && !factory.pending() && now - lastContactSpawn >= ContactSpawnCooldown &&
        distanceSquared(position, Catalog[0].approach) < 9*9) {
        lastContactSpawn = now;
        invitingActor = factory.queue(host, {EntityKind::Ped, ContactModel, Catalog[0].actor, 2.25f}, now);
        invitingAtHome = invitingActor;
    }
    if (companion.entity.valid() && ride == RideStage::None &&
        (companionAtHome != homeMeeting() || distanceSquared(position, companionAtHome ? Catalog[0].actor : ContactPoint) > 39*39))
        retire(host, companion);

    int32_t target = -1;
    uint32_t action = 0;
    vise::Vec3 at{};
    for (int n = FirstEstate; n < static_cast<int>(Catalog.size()); ++n) {
        const auto& estate = *estateAt(n);
        const bool accessible = (modules & 1) && estate.verified && ((owned & (1LL << n)) || touringEstate == n);
        const bool visiting = (modules & 1) && estate.verified && ((owned | available) & (1LL << n));
        if (estate.gate.id) {
            const float distance = distanceSquared(position, estate.gate.approach);
            keepListingDoorWhileOccupied(estate.gate.id, visiting && distance < 9*9);
            if (visiting && distance < (onFoot ? 4.4f*4.4f : 6.3f*6.3f)) {
                target = n;
                action = 7;
                at = estate.gate.approach;
                break;
            }
        }
        if (accessible && onFoot && distanceSquared(position, estate.garageBay) < 3.6f*3.6f) {
            target = n;
            action = 6;
            at = {estate.garageBay.x, estate.garageBay.y, estate.garageBay.z + 0.9f};
            break;
        }
    }
    if (!onFoot && target < 0) { hidePrompt(host); return; }
    if (target < 0 && (owned & 4) && car.entity.valid() && entityPosition(host, car.entity, at) && !occupied(host, car.entity) &&
        distanceSquared(position, at) < 3.2f*3.2f) {
        target = 2;
        action = 4;
    }
    if (target < 0 && slot >= 0 && (scene == Scene::Touring || scene == Scene::TestDrive)) {
        const auto& item = Catalog[slot];
        at = item.approach;
        if (seller.entity.valid() && (!item.door.id || interiorSide(position, item.door)))
            entityPosition(host, seller.entity, at);
        const bool atOwnedInterior = item.door.id && (owned & (1LL << slot)) && interiorSide(position, item.door);
        if (!atOwnedInterior && distanceSquared(position, at) < 3.6f * 3.6f) {
            target = slot;
            action = (owned & (1LL << slot)) ? 3 : 2;
        }
        if (item.door.id) keepEntrance(slot, distanceSquared(position, item.approach) < 13.0f * 13.0f);
    }
    if (target < 0) for (size_t n = 0; n < Catalog.size(); ++n) {
        if (!Catalog[n].verified || !(modules & (n == 2 ? 2 : 1)) || (n == 2 && (owned & 4)) ||
            !((available | owned) & (1LL << n)) ||
            distanceSquared(position, Catalog[n].approach) > 2.25f * 2.25f) continue;
        target = static_cast<int32_t>(n);
        at = Catalog[n].approach;
        action = (owned & (1LL << n)) ? 3 : 1;
        break;
    }
    if (target < 0 && (modules & 4) && !invitingActor) {
        at = homeMeeting() ? Catalog[0].actor : ContactPoint;
        if (companion.entity.valid()) entityPosition(host, companion.entity, at);
        if (distanceSquared(position, at) < 2.4f*2.4f) {
            target = static_cast<int>(Catalog.size());
            action = 5;
        }
    }
    uint32_t id = target >= 0 ? (1 + target) * 8 + action : 0;
    if (id != promptFor) {
        hidePrompt(host);
        if (id) {
            const char* label = action == 7 ? "OPEN PROPERTY GATE" :
                action == 6 ? "VIEW VILLA GARAGE" :
                action == 5 ? (companion.entity.valid() ? "TALK TO NORA" : "SAY HELLO") :
                action == 1 ? (target == 2 ? "ASK ABOUT CAR" : "REQUEST VIEWING") :
                action == 2 ? "DISCUSS OFFER" : action == 4 ?
                    (lockState ? "UNLOCK CAR" : "LOCK CAR") : target == 1 ? "VIEW PARKING SPACE" :
                    "ENTER YOUR PROPERTY";
            prompt = showPrompt(host, at, label);
            promptFor = prompt ? id : 0;
        }
    }
    int32_t phoneOpen = 0;
    const bool estateInteraction = estateAt(target) && action != 5 && estateKeyPressed && frame.inWorld &&
        ui.size >= offsetof(vise_gameui_api_v1, phone_is_open) + sizeof(ui.phone_is_open) && ui.phone_is_open &&
        ui.phone_is_open(ui.ctx, &phoneOpen) == VISE_OK && !phoneOpen;
    if (now - lastInput >= 450 && (estateInteraction || (prompt && promptAction(host, ReadPrompt, prompt, true)))) {
        lastInput = now;
        hidePrompt(host);
        if (action == 6) {
            const auto& estate = *estateAt(target);
            announce(ui, estate.name, (owned & (1LL << target))
                ? "Park your Blista under cover and get out to save its location."
                : "The villa includes a private garage. You can view it before buying.");
            return;
        }
        if (action == 7) {
            const auto& estate = *estateAt(target);
            if (!openListingDoor(estate.gate)) announce(ui, estate.name, "The gate is temporarily unavailable.");
            return;
        }
        if (action == 4) {
            if (setVehicleLocked(host, car.entity, !lockState)) lockState = !lockState;
            return;
        }
        if (action == 5) {
            if (companion.entity.valid()) showContact(ui);
            else if (!factory.pending() && !restoringCar && factory.queue(host,
                    {EntityKind::Ped, ContactModel, homeMeeting() ? Catalog[0].actor : ContactEntry, 2.25f}, now)) {
                invitingActor = true;
                invitingAtHome = homeMeeting();
                lastContactSpawn = now;
            }
            else announce(ui, "Nora Alvarez", "She's not here right now.");
            return;
        }
        slot = target;
        if (action == 2) present(ui, frame, false);
        else startContact(host, ui, frame, now);
    }
}

} // namespace expansion
