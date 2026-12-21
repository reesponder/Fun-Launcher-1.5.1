#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace expansion {

inline constexpr int64_t MaxCashBalance = 999999999; // VISE 0.6.2 explicit cash limit.
inline constexpr std::size_t ListingCount = 5;
using ListingValues = std::array<int64_t, ListingCount>;

// State determines which process can write the transaction fields.
enum class TransferState : int32_t {
    Idle, Offered, Recording, Authorized, Applying, Observed, Settling, Finished
};
enum class TransferResult : int32_t {
    None, Paid, FundsChanged, OfferChanged, Cancelled, Uncertain, SaveUnavailable, Owned, RecoveryRequired
};

struct SaveIdentity {
    int64_t generation, revision;
    std::array<int64_t, 4> key;
};

struct SavedPayment {
    std::array<int64_t, 2> id;
    int64_t before, after;
};

struct VehicleLook {
    std::array<char, 8> plate;
    uint32_t fields, count;
    std::array<uint32_t, 32> mods;
};
static_assert(sizeof(VehicleLook) == 144);

struct VehicleRecord {
    std::array<int64_t, 2> id;
    uint64_t model;
    int32_t state, fields;
    std::array<float, 9> values; // position, heading, body, engine, tank, dirt, cabin.
    int32_t locked;
    VehicleLook look;
};
static_assert(sizeof(VehicleRecord) == 216);

struct ContactRecord {
    int32_t affinity, meetingState;
    int64_t due;
    std::array<int64_t, 2> meeting;
};

enum class ContactAction : int32_t { ExchangeDetails = 1, Invite, Meet, Cancel, InviteHome };

struct alignas(8) ExchangeWire {
    volatile long magic, size, version, pid;
    int64_t epoch;
    volatile long state, result, ownerPid, ownerTick;
    volatile long modules, catalogSequence;
    int64_t catalogRevision, catalogGeneration;
    std::array<int64_t, 4> catalogKey;
    int64_t available, owned;
    ListingValues price, minimum, offerRevision;
    int32_t listing, character;
    uint32_t offeredAt;
    int32_t authorizedBy;
    SaveIdentity identity;
    int64_t amount, asking, revision, expectedFunds;
    SavedPayment payment;
    volatile long saveSequence, savePresent;
    SaveIdentity loadedIdentity;
    SavedPayment loadedPayment;
    VehicleRecord catalogCar;
    ContactRecord contact;
    volatile long contactState, contactAction, contactResult, contactOwner;
    SaveIdentity contactIdentity;
    int32_t contactCharacter, contactReserved;
    volatile long snapshotSequence, snapshotSerial;
    VehicleRecord observation;
};
static_assert(sizeof(ExchangeWire) == 992);

class Exchange {
public:
    void start(uint64_t epoch);
    void stop();
    bool offer(uint32_t now, int32_t listing, int32_t character, int64_t asking, int64_t revision,
        int64_t amount, int64_t balance, const SaveIdentity& identity);
    bool catalog(uint32_t now, const SaveIdentity& identity, int32_t& modules, int64_t& available, int64_t& owned,
        ListingValues& prices, ListingValues& minimums, ListingValues& revisions,
        VehicleRecord* car = nullptr, ContactRecord* contact = nullptr) const;
    TransferState state() const;
    TransferResult result() const;
    ExchangeWire* takeAuthorization();
    void complete(TransferResult result, const SavedPayment& payment);
    void readSave(const SaveIdentity& identity, const SavedPayment& payment, bool present);
    void acknowledge();
    void observeVehicle(const VehicleRecord& vehicle);
    bool contactAction(ContactAction action, const SaveIdentity& identity, int32_t character);
    int32_t contactReply();

private:
    void* mapping = nullptr;
    ExchangeWire* wire = nullptr;
};

} // namespace expansion
