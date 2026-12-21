#pragma once

#include "EntitySpawn.hpp"
#include "Exchange.hpp"
#include "WorldMap.hpp"

namespace expansion {

struct MarketFrame {
    bool connected = false, inWorld = false, freeRoam = false, bound = false;
    vise::NativeHandle protagonist;
    uint32_t character = 0;
    int64_t wallet = -1;
    SaveIdentity identity{};
};

class MarketGame {
public:
    void tick(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange, uint32_t now,
        const MarketFrame& frame);
    bool ownsInput() const { return prompt != 0 || page != 0; }
    bool canCompleteEstatePayment(int listing, bool selling) const;
#ifdef DOORBREACH_LIVE_PROBES
    vise::NativeHandle qaOwnedVehicle() const { return (owned & 4) ? car.entity : vise::NativeHandle{}; }
#endif

private:
    enum class Scene { Idle, Preparing, Touring, TestDrive, Quote, Confirm, Awaiting };
    enum class PhoneTab { None, Home, Properties, Garage, Vehicles, Contacts, Estate, LegacyProperties };
    enum class RideStage { None, WaitingForDriver, Boarding, Travelling, GettingOut };
    Scene scene = Scene::Idle;
    WorldMap map{};
    EntitySpawn factory{};
    SpawnResult seller{}, car{}, companion{};
    uint32_t prompt = 0, promptFor = 0, lastSample = 0, sceneStarted = 0, lastInput = 0;
    uint32_t saleStyle = 0, ownedStyle = 0, vehicleStyle = 0, garageStyle = 0, garageOwnedStyle = 0;
    uint32_t lastVehicleSample = 0, lastRestoreAttempt = 0, lastCatalogSync = 0;
    uint32_t inWorldSince = 0, healthyVehicleSince = 0, vehicleDeadSince = 0;
    uint32_t inspectLookAt = 0, lastLookSample = 0;
    uint32_t phoneApp = 0, phoneContact = 0, lastPhoneSetup = 0;
    uint32_t rideStarted = 0, lastRideCheck = 0, lastContactSpawn = 0;
    uint32_t lastStoryCarCheck = 0;
    uint64_t phoneIcon = 0;
    uint64_t page = 0;
    int32_t slot = -1, modules = 0, selectedEstate = 3, touringEstate = -1;
    int64_t available = 0, owned = 0, offered = 0;
    ListingValues asking{}, minimum{}, revision{};
    std::array<uint8_t, ListingCount> markers{};
    ListingValues markerPrices{};
    int64_t sceneGeneration = 0;
    uint32_t sceneCharacter = 0;
    vise::Vec3 position{};
    bool havePosition = false, onFoot = false;
    bool restoringCar = false, movingParking = false, parkingBlocked = false, parkingDisplaced = false;
    bool vehicleOutcomeUncertain = false;
    bool lockState = false, vehicleMarked = false, meetingMarked = false;
    bool lookRetried = false, lookUnrestored = false;
    bool invitingActor = false, contactPage = false;
    bool invitingAtHome = false, companionAtHome = false;
    bool rideArrived = false, rideInterrupted = false;
    bool estateKeyDown = false;
    vise::Vec3 vehicleMarker{};
    int64_t vehicleGeneration = 0;
    uint32_t vehicleCharacter = 0;
    VehicleRecord savedCar{}, liveRecord{};
    VehicleLook restoredLook{};
    ContactRecord contact{};
    SaveIdentity catalogIdentity{};
    PhoneTab phoneTab = PhoneTab::None;
    RideStage ride = RideStage::None;
    vise::NativeHandle rideVehicle, storyCar;
    int64_t storyCarGeneration = 0;

    void hidePrompt(vise::Host host);
    void closePage(const vise_gameui_api_v1& ui);
    void announce(const vise_gameui_api_v1& ui, const char* title, const char* detail);
    void reconcileMap(vise::Host host, const vise_gameui_api_v1& ui);
    void startContact(vise::Host host, const vise_gameui_api_v1& ui, const MarketFrame& frame, uint32_t now);
    void present(const vise_gameui_api_v1& ui, const MarketFrame& frame, bool confirm);
    void clearScene(vise::Host host, const vise_gameui_api_v1& ui);
    void finishPayment(const vise_gameui_api_v1& ui, Exchange& exchange);
    void updateVehicle(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
        const MarketFrame& frame, uint32_t now);
    void showContact(const vise_gameui_api_v1& ui);
    void updateContact(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange);
    bool homeMeeting() const { return (owned & 1) && contact.meetingState == 2; }
    bool activeMeeting() const { return contact.meetingState == 1 || homeMeeting(); }
    void updatePhone(const vise_gameui_api_v1& ui, uint32_t now);
    void showPhoneTab(const vise_gameui_api_v1& ui, PhoneTab tab);
    void phoneChoice(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
        const MarketFrame& frame, PhoneTab tab, int choice);
    void startRide(vise::Host host, const vise_gameui_api_v1& ui, uint32_t now);
    void updateRide(vise::Host host, const vise_gameui_api_v1& ui, Exchange& exchange,
        const MarketFrame& frame, uint32_t now);
};

} // namespace expansion
