#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "Exchange.hpp"

#include <cstddef>
#include <new>

namespace expansion {
namespace {

constexpr wchar_t BusName[] = L"Local\\GtaDoorBreach.Exchange.4";
constexpr LONG Magic = 0x44425845;
constexpr LONG Version = 4;
constexpr DWORD Fresh = 1500;
static_assert(offsetof(ExchangeWire, state) == 24);
static_assert(offsetof(ExchangeWire, catalogRevision) == 48);
static_assert(offsetof(ExchangeWire, minimum) == 152);
static_assert(offsetof(ExchangeWire, offerRevision) == 192);
static_assert(offsetof(ExchangeWire, listing) == 232);
static_assert(offsetof(ExchangeWire, identity) == 248);
static_assert(offsetof(ExchangeWire, payment) == 328);
static_assert(offsetof(ExchangeWire, loadedIdentity) == 368);
static_assert(offsetof(ExchangeWire, catalogCar) == 448);
static_assert(offsetof(ExchangeWire, contact) == 664);
static_assert(offsetof(ExchangeWire, contactState) == 696);
static_assert(offsetof(ExchangeWire, contactIdentity) == 712);
static_assert(offsetof(ExchangeWire, snapshotSequence) == 768);
static_assert(offsetof(ExchangeWire, observation) == 776);

bool sameIdentity(const SaveIdentity& a, const SaveIdentity& b) {
    return a.generation == b.generation && a.revision == b.revision && a.key == b.key;
}

bool alive(DWORD owner) {
    if (!owner) return false;
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, owner);
    if (!process) return false;
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
}

} // namespace

void Exchange::start(uint64_t epoch) {
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ExchangeWire), BusName);
    if (!mapping) return;
    void* bytes = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(ExchangeWire));
    if (!bytes) { stop(); return; }
    wire = new (bytes) ExchangeWire{};
    wire->size = sizeof(ExchangeWire);
    wire->version = Version;
    wire->pid = static_cast<LONG>(GetCurrentProcessId());
    wire->epoch = static_cast<int64_t>(epoch);
    InterlockedExchange(&wire->magic, Magic);
}

void Exchange::stop() {
    if (wire) {
        InterlockedExchange(&wire->magic, 0);
        UnmapViewOfFile(wire);
        wire = nullptr;
    }
    if (mapping) { CloseHandle(mapping); mapping = nullptr; }
}

bool Exchange::offer(uint32_t now, int32_t listing, int32_t character, int64_t asking, int64_t revision,
    int64_t amount, int64_t balance, const SaveIdentity& identity) {
    if (!wire || state() != TransferState::Idle || listing < 0 || static_cast<size_t>(listing) >= ListingCount || revision <= 0 ||
        amount == 0 || balance < 0 || (amount > 0 && (balance < amount || asking < amount)) ||
        (amount < 0 && (amount < -MaxCashBalance || balance > MaxCashBalance + amount)) || identity.generation <= 0 ||
        now - static_cast<DWORD>(wire->ownerTick) > Fresh || !alive(static_cast<DWORD>(wire->ownerPid))) return false;
    wire->listing = listing;
    wire->character = character;
    wire->offeredAt = now;
    wire->authorizedBy = 0;
    wire->identity = identity;
    wire->amount = amount;
    wire->asking = asking;
    wire->revision = revision;
    wire->expectedFunds = balance;
    wire->payment = {};
    wire->result = static_cast<LONG>(TransferResult::None);
    InterlockedExchange(&wire->state, static_cast<LONG>(TransferState::Offered));
    return true;
}

bool Exchange::catalog(uint32_t now, const SaveIdentity& identity, int32_t& modules, int64_t& available, int64_t& owned,
    ListingValues& prices, ListingValues& minimums, ListingValues& revisions,
    VehicleRecord* car, ContactRecord* contact) const {
    if (!wire || !wire->ownerTick || now - static_cast<DWORD>(wire->ownerTick) > Fresh) return false;
    const LONG before = InterlockedCompareExchange(&wire->catalogSequence, 0, 0);
    if (before & 1 || !sameIdentity(identity, {wire->catalogGeneration, wire->catalogRevision, wire->catalogKey}))
        return false;
    modules = wire->modules;
    available = wire->available;
    owned = wire->owned;
    prices = wire->price;
    minimums = wire->minimum;
    revisions = wire->offerRevision;
    if (car) *car = wire->catalogCar;
    if (contact) *contact = wire->contact;
    return before == InterlockedCompareExchange(&wire->catalogSequence, 0, 0);
}

TransferState Exchange::state() const {
    return wire ? static_cast<TransferState>(InterlockedCompareExchange(&wire->state, 0, 0)) : TransferState::Idle;
}

TransferResult Exchange::result() const {
    return wire ? static_cast<TransferResult>(InterlockedCompareExchange(&wire->result, 0, 0)) : TransferResult::None;
}

ExchangeWire* Exchange::takeAuthorization() {
    if (!wire || InterlockedCompareExchange(&wire->state, static_cast<LONG>(TransferState::Applying),
            static_cast<LONG>(TransferState::Authorized)) != static_cast<LONG>(TransferState::Authorized)) return nullptr;
    if (wire->ownerPid != wire->authorizedBy || !alive(static_cast<DWORD>(wire->authorizedBy))) {
        complete(TransferResult::Cancelled, {wire->payment.id, -1, -1});
        return nullptr;
    }
    return wire;
}

void Exchange::complete(TransferResult result, const SavedPayment& payment) {
    wire->payment = payment;
    InterlockedExchange(&wire->result, static_cast<LONG>(result));
    InterlockedExchange(&wire->state, static_cast<LONG>(TransferState::Observed));
}

void Exchange::readSave(const SaveIdentity& identity, const SavedPayment& payment, bool present) {
    if (!wire) return;
    InterlockedIncrement(&wire->saveSequence);
    wire->loadedIdentity = identity;
    wire->loadedPayment = payment;
    wire->savePresent = present;
    InterlockedIncrement(&wire->saveSequence);
}

void Exchange::acknowledge() {
    if (wire) InterlockedCompareExchange(&wire->state, static_cast<LONG>(TransferState::Idle),
        static_cast<LONG>(TransferState::Finished));
}

void Exchange::observeVehicle(const VehicleRecord& vehicle) {
    if (!wire) return;
    InterlockedIncrement(&wire->snapshotSequence);
    wire->observation = vehicle;
    InterlockedIncrement(&wire->snapshotSerial);
    InterlockedIncrement(&wire->snapshotSequence);
}

bool Exchange::contactAction(ContactAction action, const SaveIdentity& identity, int32_t character) {
    if (!wire || InterlockedCompareExchange(&wire->contactState, 0, 0) != 0 ||
        !(wire->modules & 4) || !wire->ownerPid || !wire->ownerTick) return false;
    wire->contactAction = static_cast<LONG>(action);
    wire->contactResult = 0;
    wire->contactOwner = wire->ownerPid;
    wire->contactIdentity = identity;
    wire->contactCharacter = character;
    InterlockedExchange(&wire->contactState, 1);
    return true;
}

int32_t Exchange::contactReply() {
    if (!wire || InterlockedCompareExchange(&wire->contactState, 0, 3) != 3) return 0;
    return wire->contactResult;
}

} // namespace expansion
