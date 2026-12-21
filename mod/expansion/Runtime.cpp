#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vise/game_ui.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Runtime.hpp"
#include "DoorAccess.hpp"
#include "EntitySpawn.hpp"
#include "Exchange.hpp"
#include "MarketGame.hpp"
#include "Scanner.hpp"
#include "Report.hpp"
#include "Vehicle.hpp"
#include "WorldMap.hpp"

namespace expansion {
namespace {

constexpr wchar_t BusName[] = L"Local\\GtaDoorBreach.Expansion.2";
constexpr LONG Magic = 0x44584231;
constexpr LONG Version = 2;
constexpr uint64_t PlayerPed = 0x6471F11FF69D8A77;
constexpr uint64_t GameplayCamera = 0xB7CB1BED799F158E;
constexpr uint64_t InventoryFromPed = 0x5C09919CEC2DCB5D;
constexpr uint64_t WalletAmount = 0x5649534543415331;
constexpr uint64_t PlayerSwitch = 0xAD6886E212DF34E0;
constexpr uint32_t WalletPath = 0x96F2DE61;
constexpr uint32_t JasonInventory = 0xC0000003;
constexpr uint32_t LuciaInventory = 0xC0000002;
constexpr char SaveKey[] = "codex_expansion_v1";

enum Capability : LONG { GameUi = 1, Save = 2, Mission = 4, Wallet = 8, Map = 32, Phone = 64 };
enum Condition : LONG { Verified = 1, Playing = 2, Attached = 4, Protagonist = 8, FreeRoam = 16 };
enum class Lineage : LONG { Unavailable, Waiting, Unbound, Bound, Unreadable };

struct alignas(8) SharedState {
    volatile LONG magic, bytes, version, pid;
    volatile LONG sequence, tick, features, conditions;
    volatile LONG lineage, character, hostEpochLow, hostEpochHigh;
    volatile LONG64 wallet, reservedBalance, generation, saveRevision;
    volatile LONG64 saveProfileLow, saveProfileHigh, saveBindingLow, saveBindingHigh;
    volatile LONG commandState, commandResult, commandOwnerPid, commandKind;
    volatile LONG64 commandEpoch, commandGeneration, commandProfileLow, commandProfileHigh;
    volatile LONG64 commandBindingLow, commandBindingHigh, commandRevision;
};
static_assert(sizeof(SharedState) == 184 && offsetof(SharedState, wallet) == 48);
static_assert(offsetof(SharedState, commandState) == 112 && offsetof(SharedState, commandEpoch) == 128);

struct SaveAnchor {
    std::array<char, 8> magic;
    std::array<std::byte, 16> profile;
    std::array<std::byte, 16> binding;
    int64_t revision;
};
static_assert(sizeof(SaveAnchor) == 48);
constexpr std::array<char, 8> SaveMagic{'D','B','E','X','A','0','0','1'};
struct SaveAnchorWithPayment {
    SaveAnchor anchor;
    SavedPayment payment;
};
static_assert(sizeof(SaveAnchorWithPayment) == 80);

struct SaveState {
    Lineage status = Lineage::Waiting;
    int64_t generation = 0;
    int64_t revision = -1;
    std::array<int64_t, 4> ids{};
    SavedPayment payment{};

    SaveIdentity identity() const { return {generation, revision, ids}; }
};

vise::Host host(nullptr);
HANDLE mapping = nullptr, worker = nullptr, cancelled = nullptr;
SharedState* shared = nullptr;
SRWLOCK saveLock = SRWLOCK_INIT;
SaveState observedSave{};
DWORD sampled = 0;
ULONGLONG epoch = 0;
Exchange exchange{};
MarketGame market{};
MarketFrame marketFrame{};
vise_gameui_api_v1 marketUi{};
#ifdef DOORBREACH_LIVE_PROBES
constexpr uint32_t SafehouseStyle = 0xFA79D23F;
WorldMap worldMap{};
constexpr uint64_t PreviewId = 1;
DWORD previewStarted = 0;
bool previewRouteReported = false;
EntitySpawn spawnProbe{};
DWORD lastSpawnPoll = 0;
bool spawnAllowed = false;
bool spawnCommandPending = false;
SpawnResult spawnCleanup{};
DWORD spawnCleanupStarted = 0;
constexpr vise::Vec3 GarageSurvey{-1325.977f, -900.349f, 3.392f};
constexpr vise::Vec3 TrailerExterior{-2358.54f, -5647.70f, 4.93f};
constexpr vise::Vec3 PublicGarageSurvey{1453.0f, 1223.9f, 3.8f};
constexpr vise::Vec3 GarageDriveLane{1443.8f, 1216.11f, 2.95f};
constexpr vise::Vec3 SurveyBay{1448.2f, 1223.4f, 2.9f};
constexpr vise::Vec3 SurveyBayApproach{1444.25f, 1222.87f, 2.9f};
vise::Vec3 surveyOrigin{}, surveyDestination{};
vise::NativeHandle surveyVehicle{};
bool surveyHasOrigin = false, surveyLoading = false;
DWORD surveyStarted = 0;
int32_t surveyCamera = -1;
DWORD surveyCameraStarted = 0;
#endif

bool gameUi(vise_gameui_api_v1& table) {
    using Fn = int (VISE_CALL*)(void*, uint32_t);
    const HMODULE core = GetModuleHandleW(L"vise_core.dll");
    if (!core) return false;
    const auto symbol = GetProcAddress(core, "vise_core_get_gameui_api");
    if (!symbol) return false;
    return std::bit_cast<Fn>(symbol)(&table, sizeof(table)) == 1;
}

SaveState readSave() {
    vise_gameui_api_v1 ui{};
    if (!gameUi(ui) || ui.size < offsetof(vise_gameui_api_v1, save_data_get) + sizeof(ui.save_data_get) ||
        !ui.save_data_get) return {};

    std::array<char, 4096> payload{};
    uint64_t generation = 0;
    uint32_t size = 0;
    int32_t present = -1;
    if (ui.save_data_get(ui.ctx, SaveKey, &generation, payload.data(), payload.size(), &size, &present) != VISE_OK)
        return {Lineage::Unavailable};
    const auto current = static_cast<int64_t>(generation);
    if (!generation) return {Lineage::Waiting};
    if (present < 0) return {Lineage::Unreadable, current};
    if (present == 0) return {Lineage::Unbound, current};
    SaveAnchorWithPayment data{};
    if (size != sizeof(data) && size != sizeof(data.anchor)) return {Lineage::Unreadable, current};
    std::memcpy(&data, payload.data(), size);
    const auto& anchor = data.anchor;
    if (anchor.magic != SaveMagic || anchor.revision < 0) return {Lineage::Unreadable, current};
    SaveState result{Lineage::Bound, current, anchor.revision};
    std::memcpy(result.ids.data(), anchor.profile.data(), anchor.profile.size());
    std::memcpy(result.ids.data() + 2, anchor.binding.data(), anchor.binding.size());
    if ((!result.ids[0] && !result.ids[1]) || (!result.ids[2] && !result.ids[3]))
        return {Lineage::Unreadable, current};
    result.payment = data.payment;
    return result;
}

enum class BindResult : LONG { None, Applied, Stale, Unavailable, Occupied, Cancelled, Ambiguous };

BindResult bindSave(const SaveState& current) {
    if (shared->commandEpoch != static_cast<LONG64>(epoch) || shared->commandKind != 1 ||
        shared->commandRevision != 0 || current.generation != shared->commandGeneration ||
        current.generation <= 0)
        return BindResult::Stale;
    if (current.status == Lineage::Bound) return BindResult::Occupied;
    if (current.status != Lineage::Unbound) return BindResult::Unavailable;
    const LONG64 ids[] {shared->commandProfileLow, shared->commandProfileHigh,
                        shared->commandBindingLow, shared->commandBindingHigh};
    if ((!ids[0] && !ids[1]) || (!ids[2] && !ids[3])) return BindResult::Stale;

    vise_gameui_api_v1 ui{};
    if (!gameUi(ui) || ui.size < offsetof(vise_gameui_api_v1, save_data_set) + sizeof(ui.save_data_set) ||
        !ui.save_data_set) return BindResult::Unavailable;
    SaveAnchor anchor{SaveMagic, {}, {}, 0};
    std::memcpy(anchor.profile.data(), ids, anchor.profile.size());
    std::memcpy(anchor.binding.data(), ids + 2, anchor.binding.size());
    return ui.save_data_set(ui.ctx, SaveKey, current.generation,
        reinterpret_cast<const char*>(&anchor), sizeof(anchor)) == VISE_OK ? BindResult::Applied : BindResult::Stale;
}

bool ownerAlive() {
    const DWORD pid = static_cast<DWORD>(shared->commandOwnerPid);
    if (!pid) return false;
    const HANDLE owner = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!owner) return false;
    const bool alive = WaitForSingleObject(owner, 0) == WAIT_TIMEOUT;
    CloseHandle(owner);
    return alive;
}

BindResult runBind(const SaveState& current) {
    if (!shared || shared->commandState != 1 || shared->commandKind != 1) return BindResult::None;
    const auto flags = InterlockedCompareExchange(&shared->conditions, 0, 0);
    const auto tick = static_cast<DWORD>(InterlockedCompareExchange(&shared->tick, 0, 0));
    if ((flags & (Verified | Attached)) != (Verified | Attached) || GetTickCount() - tick > 1600)
        return BindResult::None;
    if (InterlockedCompareExchange(&shared->commandState, 2, 1) != 1) return BindResult::None;
    const auto result = ownerAlive() ? bindSave(current) : BindResult::Cancelled;
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
    InterlockedExchange(&shared->commandState, 3);
    return result;
}

#ifdef DOORBREACH_LIVE_PROBES
void advanceMap(const vise_gameui_api_v1& ui, DWORD now, bool connected, bool freeRoam, bool busy) {
    if (previewStarted && (!connected || now - previewStarted > 60000 || busy)) {
        if (worldMap.clear(host, ui)) {
            previewStarted = 0;
            host.log(VISE_LOG_INFO, "Expansion: diagnostic map resources removed");
        }
    }
    if (previewStarted && !previewRouteReported && worldMap.hasRoute(host)) {
        previewRouteReported = true;
        host.log(VISE_LOG_INFO, "Expansion: native diagnostic waypoint verified");
    }

    if (shared->commandState != 1 || shared->commandKind != 2 || !connected || !freeRoam) return;
    if (InterlockedCompareExchange(&shared->commandState, 2, 1) != 1) return;
    BindResult result = BindResult::Cancelled;
    if (ownerAlive() && shared->commandEpoch == static_cast<LONG64>(epoch)) {
        // Test route between the verified roadside approach and the candidate entrance.
        const vise::Vec3 entrance{-2358.54f, -5647.70f, 3.98f};
        const vise::Vec3 parking{-2396.055f, -5665.966f, 2.77f};
        if (worldMap.place(host, ui, PreviewId, SafehouseStyle, entrance, "Mod test point")) {
            previewStarted = now;
            previewRouteReported = false;
            const bool dispatched = worldMap.startRoute(host, PreviewId, parking);
            host.log(VISE_LOG_INFO, dispatched ? "Expansion: diagnostic blip created, waypoint dispatched"
                : "Expansion: diagnostic blip created, waypoint unavailable or occupied");
            result = BindResult::Applied;
        } else {
            result = BindResult::Unavailable;
        }
    }
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
    InterlockedExchange(&shared->commandState, 3);
}
#endif

DWORD WINAPI observeSave(void*) {
    do {
        auto value = readSave();
        if (runBind(value) == BindResult::Applied) value = readSave();
        AcquireSRWLockExclusive(&saveLock);
        observedSave = value;
        ReleaseSRWLockExclusive(&saveLock);
    } while (WaitForSingleObject(cancelled, 700) == WAIT_TIMEOUT);
    return 0;
}

bool invoke(uint64_t hash, vise::NativeCall& call) {
    return host.invoke_native(hash, call) == VISE_OK && call.ctx.return_count > 0;
}



uint32_t characterId(vise::NativeHandle ped) {
    if (!ped.valid()) return 0;
    vise::NativeCall call;
    call.push_handle(ped);
    if (!invoke(InventoryFromPed, call)) return 0;
    const uint32_t id = call.return_u32();
    if (id == JasonInventory || id == LuciaInventory) return id & 0xFF;
    return 0;
}

int64_t walletAmount(int64_t delta = 0) {
    vise::NativeCall call;
    call.push_u32(WalletPath);
    call.push_i64(delta); // VISE::_ADD_CASH with delta 0 only reads the wallet.
    return invoke(WalletAmount, call) ? call.return_i64() : -1;
}

bool processPayment(const vise_gameui_api_v1& ui, const SaveState& current, DWORD now, bool allowed,
    uint32_t character, int64_t& balance) {
    ExchangeWire* command = exchange.takeAuthorization();
    if (!command) return false;
    SavedPayment payment{command->payment.id, -1, -1};
    TransferResult result = TransferResult::Cancelled;
    if (allowed && market.canCompleteEstatePayment(command->listing, command->amount < 0) &&
        command->character == static_cast<int32_t>(character) &&
        now - command->offeredAt < 12000 && now - static_cast<DWORD>(command->ownerTick) <= 1500 &&
        current.status == Lineage::Bound && current.generation == command->identity.generation &&
        current.revision == command->identity.revision && current.ids == command->identity.key &&
        command->amount != 0 && command->amount >= -MaxCashBalance && command->amount <= command->asking &&
        (payment.id[0] || payment.id[1])) {
        const auto debit = command->amount;
        payment.before = walletAmount();
        if (payment.before < 0 || payment.before != command->expectedFunds ||
            (debit > 0 && payment.before < debit) || (debit < 0 && payment.before > MaxCashBalance + debit)) {
            balance = payment.after = payment.before;
            result = TransferResult::FundsChanged;
        } else if (ui.size >= offsetof(vise_gameui_api_v1, save_data_set) + sizeof(ui.save_data_set) &&
                   ui.save_data_set) {
            const auto debitReported = walletAmount(-debit);
            payment.after = balance = walletAmount();
            result = TransferResult::Uncertain;
            if (debitReported == payment.before - debit && payment.after == debitReported) {
                SaveAnchorWithPayment next{{SaveMagic, {}, {}, current.revision + 1}, payment};
                std::memcpy(next.anchor.profile.data(), current.ids.data(), next.anchor.profile.size());
                std::memcpy(next.anchor.binding.data(), current.ids.data() + 2, next.anchor.binding.size());
                if (ui.save_data_set(ui.ctx, SaveKey, current.generation, reinterpret_cast<const char*>(&next),
                        sizeof(next)) == VISE_OK) {
                    result = TransferResult::Paid;
                    auto staged = current;
                    staged.revision = next.anchor.revision;
                    staged.payment = payment;
                    exchange.readSave(staged.identity(), payment, true);
                }
            }
        } else {
            result = TransferResult::SaveUnavailable;
        }
    }
    exchange.complete(result, payment);
    return true;
}

#ifdef DOORBREACH_LIVE_PROBES
BindResult verifyWalletAdjustment(int64_t expected, int64_t& wallet) {
    const int64_t before = walletAmount();
    if (expected < 2 || expected > 19999 || before != expected) return BindResult::Stale;
    const int64_t debit = walletAmount(-1);
    const int64_t observedDebit = walletAmount();
    int64_t refund = -1;
    // Both observations must agree before the compensating credit is safe.
    if (debit == before - 1 && observedDebit == debit) refund = walletAmount(1);
    wallet = walletAmount();
    const bool verified = debit == before - 1 && observedDebit == debit && refund == before && wallet == before;
    char message[192]{};
    std::snprintf(message, sizeof(message), "Expansion: wallet probe before=%lld debit=%lld observed=%lld credit=%lld final=%lld",
        static_cast<long long>(before), static_cast<long long>(debit), static_cast<long long>(observedDebit),
        static_cast<long long>(refund), static_cast<long long>(wallet));
    host.log(verified ? VISE_LOG_INFO : VISE_LOG_ERROR, message);
    return verified ? BindResult::Applied : BindResult::Ambiguous;
}

void advanceWalletProbe(LONG conditions, int64_t& wallet) {
    if (shared->commandState != 1 || (shared->commandKind != 3 && shared->commandKind != 12 && shared->commandKind != 23)) return;
    constexpr LONG required = Verified | Playing | Attached | Protagonist | FreeRoam;
    if ((conditions & required) != required) return;
    SaveState current{};
    if (!TryAcquireSRWLockShared(&saveLock)) return;
    current = observedSave;
    ReleaseSRWLockShared(&saveLock);
    if (InterlockedCompareExchange(&shared->commandState, 2, 1) != 1) return;
    static bool attempted = false;
    static bool restoredMedicalFee = false;
    BindResult result = BindResult::Cancelled;
    if (shared->commandKind == 12 && !restoredMedicalFee && ownerAlive() &&
            shared->commandEpoch == static_cast<LONG64>(epoch) && current.status == Lineage::Bound &&
            current.revision == 2 && wallet == 0 && walletAmount() == 0) {
        restoredMedicalFee = true;
        const auto reported = walletAmount(1015);
        wallet = walletAmount();
        result = reported == 1015 && wallet == 1015 ? BindResult::Applied : BindResult::Ambiguous;
        host.log(result == BindResult::Applied ? VISE_LOG_INFO : VISE_LOG_ERROR,
            result == BindResult::Applied ? "Expansion: restored the 1015 QA medical fee" : "Expansion: medical fee restoration unconfirmed");
    } else if (shared->commandKind == 23 && ownerAlive() && shared->commandEpoch == static_cast<LONG64>(epoch) &&
            current.status == Lineage::Bound && exchange.state() == TransferState::Idle) {
        const int64_t expected = shared->commandRevision;
        const int64_t target = shared->commandGeneration;
        if (target >= 0 && target <= 20000 && expected == wallet && expected == walletAmount()) {
            const auto reported = walletAmount(target - expected);
            wallet = walletAmount();
            result = reported == target && wallet == target ? BindResult::Applied : BindResult::Ambiguous;
            char msg[160]{};
            std::snprintf(msg, sizeof(msg), "Villa survey: wallet %lld -> %lld (QA)",
                static_cast<long long>(expected), static_cast<long long>(wallet));
            host.log(result == BindResult::Applied ? VISE_LOG_INFO : VISE_LOG_WARN, msg);
        }
    } else if (shared->commandKind == 3 && !attempted && ownerAlive() && shared->commandEpoch == static_cast<LONG64>(epoch)) {
        if (current.status == Lineage::Bound && current.generation == shared->commandGeneration &&
            current.ids[0] == shared->commandProfileLow && current.ids[1] == shared->commandProfileHigh &&
            current.ids[2] == shared->commandBindingLow && current.ids[3] == shared->commandBindingHigh) {
            attempted = true;
            result = verifyWalletAdjustment(shared->commandRevision, wallet);
        } else {
            result = BindResult::Stale;
        }
    }
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
    InterlockedExchange(&shared->commandState, 3);
}

void advanceVehicleProbe(LONG conditions, vise::NativeHandle protagonist) {
    constexpr LONG required = Verified | Playing | Attached | Protagonist | FreeRoam;
    if (shared->commandState != 1 || shared->commandKind != 4 || (conditions & required) != required) return;
    if (InterlockedCompareExchange(&shared->commandState, 2, 1) != 1) return;
    BindResult result = BindResult::Cancelled;
    if (ownerAlive() && shared->commandEpoch == static_cast<LONG64>(epoch)) {
        const auto snapshot = observeDrivenVehicle(host, protagonist);
        result = snapshot ? BindResult::Applied : BindResult::Unavailable;
        if (snapshot) {
            char msg[256]{};
            std::snprintf(msg, sizeof(msg),
                "Expansion: driven vehicle model=%016llX pos=(%.3f,%.3f,%.3f) heading=%.4f body=%.3f engine=%.3f tank=%.3f dirt=%.3f cabin=%.3f",
                static_cast<unsigned long long>(snapshot->model), snapshot->position.x, snapshot->position.y,
                snapshot->position.z, snapshot->headingRadians, snapshot->bodyHealth.value_or(-1),
                snapshot->engineHealth.value_or(-1), snapshot->tankHealth.value_or(-1), snapshot->dirt.value_or(-1),
                snapshot->interiorDirt.value_or(-1));
            host.log(VISE_LOG_INFO, msg);
        } else {
            host.log(VISE_LOG_INFO, "Expansion: driven vehicle observation unavailable");
        }
    }
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
    InterlockedExchange(&shared->commandState, 3);
}

bool safeProbeRemoval(const SpawnResult& result) {
    if (!EntitySpawn::matches(host, result.entity, result.request)) return false;
    if (result.request.kind == EntityKind::Vehicle) {
        vise::NativeCall count;
        count.push_handle(result.entity);
        if (!invoke(0x8832864DA60C0E9A, count) || count.return_i32() != 0) return false;
        vise::NativeCall driver;
        driver.push_handle(result.entity);
        driver.push_i32(-1);
        if (!invoke(0x8F49AC9944BF22DD, driver)) return false;
        const auto seated = driver.return_handle();
        if (seated.valid()) {
            vise::NativeCall exists;
            exists.push_handle(seated);
            if (!invoke(0xD1F0E9882BD42914, exists) || exists.return_bool()) return false;
        }
    } else {
        vise::NativeCall player;
        player.push_handle(result.entity);
        if (!invoke(0x73934974EDACB3CB, player) || player.return_bool()) return false;
    }
    alignas(16) auto handle = result.entity;
    vise::NativeCall remove;
    remove.push_u64(reinterpret_cast<uintptr_t>(&handle));
    const uint64_t native = result.request.kind == EntityKind::Vehicle ? 0x73B58F071DF56F62 : 0x42E65B68B32C7387;
    if (host.invoke_native(native, remove) != VISE_OK) return false;
    return !EntitySpawn::matches(host, result.entity, result.request);
}

void advanceSpawnProbe(DWORD now, bool connected) {
    if ((!spawnProbe.pending() && !spawnCleanup.entity.valid()) || now - lastSpawnPoll < 40) return;
    lastSpawnPoll = now;
    SpawnResult result{};
    if (spawnCleanup.entity.valid()) {
        if (now - spawnCleanupStarted < 450) return;
        result = spawnCleanup;
    } else {
        if (!spawnProbe.tick(host, now, connected && spawnAllowed, result)) return;
        if (result.entity.valid() && result.request.kind == EntityKind::Vehicle) {
            spawnCleanup = result;
            spawnCleanupStarted = now;
            return;
        }
    }
    const bool removed = result.entity.valid() && (!EntitySpawn::matches(host, result.entity, result.request) ||
        safeProbeRemoval(result));
    if (spawnCleanup.entity.valid() && !removed && now - spawnCleanupStarted < 3500) return;
    spawnCleanup = {};
    char msg[256]{};
    std::snprintf(msg, sizeof(msg),
        "Expansion: spawn task kind=%s model=%016llX exact_handle=%s removal=%s result=%s",
        result.request.kind == EntityKind::Ped ? "ped" : "vehicle",
        static_cast<unsigned long long>(result.request.model), result.entity.valid() ? "yes" : "no",
        removed ? "verified" : "not verified", result.error ? result.error : "completed");
    host.log(result.entity.valid() && removed ? VISE_LOG_INFO : VISE_LOG_WARN, msg);
    if (!spawnCommandPending) return;
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(removed && !result.error ?
        BindResult::Applied : BindResult::Unavailable));
    InterlockedExchange(&shared->commandState, 3);
    spawnCommandPending = false;
}

bool moveSurveyPed(vise::NativeHandle protagonist, vise::Vec3 destination) {
    vise::NativeCall move;
    move.push_handle(protagonist);
    move.push_vec3(destination);
    move.push_bool(false);
    move.push_bool(false);
    move.push_bool(false);
    move.push_f32(0);
    return host.invoke_native(0x53E25C7ADC65CCAE, move) == VISE_OK;
}

bool onFootSurvey(vise::NativeHandle protagonist) {
    vise::NativeCall onFoot;
    onFoot.push_handle(protagonist);
    return invoke(0x4C80A64DFE011982, onFoot) && onFoot.return_bool();
}

bool drivenSurveyVehicle(vise::NativeHandle protagonist, vise::NativeHandle vehicle) {
    if (!vehicle.valid() || market.qaOwnedVehicle() != vehicle) return false;
    vise::NativeCall current;
    current.push_handle(protagonist);
    current.push_bool(false);
    return invoke(0xE5D157829F6B52FE, current) && current.ctx.return_count >= 2 &&
        current.return_handle() == vehicle && observeDrivenVehicle(host, protagonist).has_value();
}

void advanceSurvey(DWORD now, bool allowed, vise::NativeHandle protagonist) {
    if (!surveyLoading) return;
    vise::NativeCall active, ready, collision;
    collision.push_vec3(surveyDestination);
    const bool running = invoke(0x3888A0D530BA20AF, active) && active.return_bool();
    if (running) host.invoke_native(0x9D5FCC36F5C8DF0E, collision);
    const bool loaded = running && invoke(0xA3F8F868F6F608E4, ready) && ready.return_bool();
    if (running && !loaded && allowed && now - surveyStarted < 15000) return;
    if (running) {
        vise::NativeCall stop;
        host.invoke_native(0x63C1863CA574FEE6, stop);
    }
    const bool canPlace = surveyVehicle.valid() ? drivenSurveyVehicle(protagonist, surveyVehicle) : onFootSurvey(protagonist);
    const bool placed = loaded && allowed && canPlace &&
        moveSurveyPed(surveyVehicle.valid() ? surveyVehicle : protagonist, surveyDestination);
    host.log(placed ? VISE_LOG_INFO : VISE_LOG_WARN, placed ?
        "Expansion: survey of loaded exterior started" : "Expansion: survey cancelled before placement");
    surveyLoading = false;
    surveyVehicle = {};
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(placed ? BindResult::Applied : BindResult::Cancelled));
    InterlockedExchange(&shared->commandState, 3);
}

void queueSpawnProbe(DWORD now, LONG conditions, vise::NativeHandle protagonist) {
    constexpr LONG required = Verified | Playing | Attached | Protagonist | FreeRoam;
    spawnAllowed = (conditions & required) == required;
    advanceSurvey(now, spawnAllowed, protagonist);
    if (surveyCamera >= 0 && (now - surveyCameraStarted > 18000 || !(conditions & Attached))) {
        vise::NativeCall render, destroy;
        render.push_bool(false);
        render.push_bool(false);
        render.push_i32(0);
        render.push_bool(true);
        render.push_bool(false);
        render.push_i32(0);
        host.invoke_native(0x1B6BD1B0CCD7EE98, render);
        destroy.push_i32(surveyCamera);
        destroy.push_bool(false);
        host.invoke_native(0x2802AEBAB1981F49, destroy);
        surveyCamera = -1;
    }
    if (!spawnAllowed || shared->commandState != 1 || spawnCommandPending) return;
    const LONG kind = shared->commandKind;
    if (kind < 5 || kind > 22 || kind == 12) return;
    if (InterlockedCompareExchange(&shared->commandState, 2, 1) != 1) return;

    vise::NativeCall getPosition;
    getPosition.push_handle(protagonist);
    getPosition.push_bool(true);
    if (ownerAlive() && shared->commandEpoch == static_cast<LONG64>(epoch) &&
        invoke(0x6C660BB25792A0F9, getPosition) && getPosition.ctx.return_count >= 2) {
        const auto player = getPosition.return_vec3();
        if (kind >= 19) {
            const auto unpack = [](LONG64 bits) { return std::bit_cast<float>(static_cast<uint32_t>(bits)); };
            const vise::Vec3 point{unpack(shared->commandGeneration), unpack(shared->commandProfileLow),
                unpack(shared->commandProfileHigh)};
            BindResult result = BindResult::Unavailable;
            if (kind == 20) {
                vise::NativeCall cameraRotation, interior;
                cameraRotation.push_i32(2);
                interior.push_handle(protagonist);
                const auto rotation = invoke(0xA7D6A859FDAD2D4A, cameraRotation) ? cameraRotation.return_vec3() : vise::Vec3{};
                const auto inside = invoke(0xA89B909E4BE89767, interior) ? interior.return_i32() : 0;
                char message[200]{};
                std::snprintf(message, sizeof(message), "Villa survey: player (%.3f %.3f %.3f) cam yaw %.4f interior %d",
                    player.x, player.y, player.z, rotation.z, inside);
                host.log(VISE_LOG_INFO, message);
                logSurveyDoors(player);
                result = BindResult::Applied;
            } else if (kind == 22 && surveyCamera < 0 && std::hypot(point.x-player.x, point.y-player.y) < 70 &&
                       std::abs(point.z-player.z) < 55) {
                const vise::Vec3 look{unpack(shared->commandBindingLow), unpack(shared->commandBindingHigh),
                    unpack(shared->commandRevision)};
                if (std::hypot(look.x-point.x, look.y-point.y) < 90 && std::abs(look.z-point.z) < 80) {
                    vise::NativeCall create, aim, render;
                    create.push_u32(0x019286A9); // DEFAULT_SCRIPTED_CAMERA
                    create.push_bool(false);
                    if (invoke(0x15B993B9A8320786, create) && create.return_i32() >= 0) {
                        surveyCamera = create.return_i32();
                        surveyCameraStarted = now;
                        vise::NativeCall move, activate;
                        activate.push_i32(surveyCamera);
                        activate.push_bool(true);
                        host.invoke_native(0x9EC7FF3778D6A435, activate);
                        move.push_i32(surveyCamera);
                        move.push_vec3(point);
                        move.push_bool(true);
                        host.invoke_native(0x611B6219061182BE, move);
                        aim.push_i32(surveyCamera);
                        aim.push_vec3(look);
                        host.invoke_native(0xE3C5BF3D6B74C6CB, aim);
                        render.push_bool(true);
                        render.push_bool(false);
                        render.push_i32(0);
                        render.push_bool(true);
                        render.push_bool(false);
                        render.push_i32(0);
                        host.invoke_native(0x1B6BD1B0CCD7EE98, render);
                        result = BindResult::Applied;
                    }
                }
            } else if (std::abs(point.x) < 16000 && std::abs(point.y) < 16000 && point.z > 0 && point.z < 100 &&
                    onFootSurvey(protagonist)) {
                if (kind == 19) {
                    vise::NativeCall active, collision, stage;
                    if (invoke(0x3888A0D530BA20AF, active) && !active.return_bool()) {
                        collision.push_vec3(point);
                        host.invoke_native(0x9D5FCC36F5C8DF0E, collision);
                        stage.push_vec3(point);
                        stage.push_f32(65.0f);
                        stage.push_i32(0);
                        if (invoke(0x40D0E830AEC0755A, stage) && stage.return_bool()) {
                            surveyOrigin = player;
                            surveyHasOrigin = true;
                            surveyDestination = point;
                            surveyLoading = true;
                            surveyStarted = now;
                            return;
                        }
                    }
                } else if (std::hypot(player.x-point.x, player.y-point.y) < 8 &&
                           openListingDoor({static_cast<uint64_t>(shared->commandBindingLow), point, {}, {},
                               0, 7.0f, shared->commandBindingHigh != 0})) {
                    result = BindResult::Applied;
                }
            }
            InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
            InterlockedExchange(&shared->commandState, 3);
            return;
        }
        if (kind == 16 || kind == 17 || kind == 18) {
            const auto vehicle = market.qaOwnedVehicle();
            const float dx = player.x - SurveyBay.x, dy = player.y - SurveyBay.y;
            BindResult result = BindResult::Unavailable;
            if (dx*dx + dy*dy < 20*20 && std::abs(player.z-SurveyBay.z) < 1.0f && drivenSurveyVehicle(protagonist, vehicle)) {
                if (kind == 16 && EntitySpawn::parkingClear(host, SurveyBay, 2.4f)) {
                    vise::NativeCall park;
                    park.push_handle(protagonist);
                    park.push_handle(vehicle);
                    park.push_vec3(SurveyBay);
                    park.push_f32(4.84f);
                    park.push_i32(0);
                    park.push_f32(1.0f);
                    park.push_bool(true);
                    if (host.invoke_native(0x9715C8B1F0C1CB16, park) == VISE_OK) result = BindResult::Applied;
                } else if (kind == 17 && EntitySpawn::parkingClear(host, SurveyBayApproach, 2.4f) &&
                    moveSurveyPed(vehicle, SurveyBayApproach)) {
                    vise::NativeCall heading;
                    heading.push_handle(vehicle);
                    heading.push_f32(4.84f);
                    if (host.invoke_native(0xBA3B9AE430D463F9, heading) == VISE_OK) result = BindResult::Applied;
                } else if (kind == 18) {
                    vise::NativeCall clear;
                    clear.push_handle(protagonist);
                    clear.push_bool(false);
                    clear.push_bool(false);
                    if (host.invoke_native(0xE9500D321E10C3ED, clear) == VISE_OK) result = BindResult::Applied;
                }
            }
            InterlockedExchange(&shared->commandResult, static_cast<LONG>(result));
            InterlockedExchange(&shared->commandState, 3);
            return;
        }
        if (kind == 8 || kind == 9 || kind == 11 || kind == 13 || kind == 14) {
            vise::NativeCall active;
            const auto driven = kind == 14 ? market.qaOwnedVehicle() : vise::NativeHandle{};
            if ((kind == 14 ? drivenSurveyVehicle(protagonist, driven) : onFootSurvey(protagonist)) &&
                    (kind != 9 || surveyHasOrigin) &&
                    invoke(0x3888A0D530BA20AF, active) && !active.return_bool()) {
                surveyDestination = kind == 8 ? GarageSurvey : kind == 11 ? TrailerExterior :
                    kind == 13 ? PublicGarageSurvey : kind == 14 ? GarageDriveLane : surveyOrigin;
                vise::NativeCall collision, stage;
                collision.push_vec3(surveyDestination);
                host.invoke_native(0x9D5FCC36F5C8DF0E, collision);
                stage.push_vec3(surveyDestination);
                stage.push_f32(60.0f);
                stage.push_i32(0);
                if (invoke(0x40D0E830AEC0755A, stage) && stage.return_bool()) {
                    if (kind != 9) { surveyOrigin = player; surveyHasOrigin = true; }
                    surveyVehicle = driven;
                    surveyLoading = true;
                    surveyStarted = now;
                    return;
                }
            }
            InterlockedExchange(&shared->commandResult, static_cast<LONG>(BindResult::Unavailable));
            InterlockedExchange(&shared->commandState, 3);
            return;
        }
        if (kind == 7 || kind == 10 || kind == 15) {
            const auto entrance = kind == 7 ? TrailerExterior :
                kind == 10 ? vise::Vec3{-2405.10f, -5661.95f, 3.47f} : vise::Vec3{-2402.7f, -5658.7f, 3.55f};
            const float dx = player.x - entrance.x, dy = player.y - entrance.y;
            BindResult staged = BindResult::Cancelled;
            if (dx * dx + dy * dy < 3600 && onFootSurvey(protagonist) && moveSurveyPed(protagonist, entrance)) {
                host.log(VISE_LOG_INFO, "Expansion: staged tester on foot at local exterior");
                staged = BindResult::Applied;
            }
            InterlockedExchange(&shared->commandResult, static_cast<LONG>(staged));
            InterlockedExchange(&shared->commandState, 3);
            return;
        }
        const vise::Vec3 position{-2385.75f, -5670.70f, 3.08f};
        const float dx = player.x - position.x, dy = player.y - position.y;
        char positionLog[160]{};
        std::snprintf(positionLog, sizeof(positionLog), "Expansion: spawn probe player=(%.3f,%.3f,%.3f) cells=%u",
            player.x, player.y, player.z, getPosition.ctx.return_count);
        host.log(VISE_LOG_INFO, positionLog);
        if (dx * dx + dy * dy > 16 && dx * dx + dy * dy < 625) {
            const SpawnRequest request = kind == 5 ?
                SpawnRequest{EntityKind::Ped, 0x37E46824DE0001A9, position, 5.3f} :
                SpawnRequest{EntityKind::Vehicle, 0x2C2AED8CDC208C27, position, 5.3f};
            if (spawnProbe.queue(host, request, now)) {
                spawnCommandPending = true;
                host.log(VISE_LOG_INFO, "Expansion: spawn task probe preparing");
                return;
            }
        }
    }
    host.log(VISE_LOG_WARN, "Expansion: spawn task probe refused before dispatch");
    InterlockedExchange(&shared->commandResult, static_cast<LONG>(BindResult::Unavailable));
    InterlockedExchange(&shared->commandState, 3);
}
#endif

void publish(DWORD now, LONG features, LONG conditions, uint32_t character, int64_t wallet) {
    static SaveState save{};
    if (TryAcquireSRWLockShared(&saveLock)) {
        save = observedSave;
        ReleaseSRWLockShared(&saveLock);
    }
    if (save.status != Lineage::Unavailable && save.status != Lineage::Waiting) features |= Save;
    exchange.readSave(save.identity(), save.payment, save.status == Lineage::Bound);
    InterlockedIncrement(&shared->sequence);
    InterlockedExchange(&shared->tick, static_cast<LONG>(now));
    InterlockedExchange(&shared->features, features);
    InterlockedExchange(&shared->conditions, conditions);
    InterlockedExchange(&shared->lineage, static_cast<LONG>(save.status));
    InterlockedExchange(&shared->character, static_cast<LONG>(character));
    InterlockedExchange64(&shared->wallet, wallet);
    InterlockedExchange64(&shared->reservedBalance, -1);
    InterlockedExchange64(&shared->generation, save.generation);
    InterlockedExchange64(&shared->saveRevision, save.revision);
    InterlockedExchange64(&shared->saveProfileLow, save.ids[0]);
    InterlockedExchange64(&shared->saveProfileHigh, save.ids[1]);
    InterlockedExchange64(&shared->saveBindingLow, save.ids[2]);
    InterlockedExchange64(&shared->saveBindingHigh, save.ids[3]);
    InterlockedIncrement(&shared->sequence);
}

} // namespace

void start(vise::Host candidate) {
    host = candidate;
    startScanner();
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(SharedState), BusName);
    if (!mapping) return;
    shared = static_cast<SharedState*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(SharedState)));
    if (!shared) { stop(); return; }
    InterlockedExchange(&shared->magic, 0);
    shared->bytes = sizeof(SharedState);
    shared->version = Version;
    shared->pid = static_cast<LONG>(GetCurrentProcessId());
    shared->sequence = 0;
    epoch = GetTickCount64();
    exchange.start(epoch);
    shared->hostEpochLow = static_cast<LONG>(epoch);
    shared->hostEpochHigh = static_cast<LONG>(epoch >> 32);
    shared->commandState = 0;
    shared->commandResult = 0;
    publish(0, 0, 0, 0, -1);
    InterlockedExchange(&shared->magic, Magic);
    cancelled = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (cancelled) worker = CreateThread(nullptr, 0, observeSave, nullptr, 0, nullptr);
}

static void tickPhone(bool connected, bool scannerEnabled, uint32_t now) {
    const bool busy = market.ownsInput();
    const bool reporting = tickReport(host, marketUi, marketFrame.protagonist, connected,
        marketFrame.freeRoam, busy, now);
    // The phone can replace the gameplay camera even in story free roam.
    tickScanner(host, marketUi, marketFrame.protagonist, connected && scannerEnabled &&
        marketFrame.freeRoam && !busy && !reporting);
}

void tick(bool verified, bool controllerConnected, bool scannerEnabled) {
    if (!shared) return;
    const DWORD now = GetTickCount();
#ifdef DOORBREACH_LIVE_PROBES
    if (verified) advanceSpawnProbe(now, controllerConnected);
#endif
    if (now - sampled < 600) {
        marketFrame.connected = controllerConnected;
        market.tick(host, marketUi, exchange, now, marketFrame);
        tickPhone(verified && controllerConnected, scannerEnabled, now);
        return;
    }
    sampled = now;
    vise::NativeCall camera;
    const bool playing = verified && controllerConnected && invoke(GameplayCamera, camera) && camera.return_bool();
    LONG conditions = (verified ? Verified : 0) | (playing ? Playing : 0) | (controllerConnected ? Attached : 0);
    LONG features = 0;
    uint32_t character = 0;
    int64_t wallet = -1;
    vise_gameui_api_v1 ui{};
    int32_t mission = -1;
    bool stableStory = false;
    if (verified && gameUi(ui)) {
        features |= GameUi;
        if (ui.size >= offsetof(vise_gameui_api_v1, map_style_add) + sizeof(ui.map_style_add) && ui.map_style_add)
            features |= Map;
        if (ui.size >= offsetof(vise_gameui_api_v1, phone_app_add) + sizeof(ui.phone_app_add) && ui.phone_app_add)
            features |= Phone;
        if (ui.size >= offsetof(vise_gameui_api_v1, mission_flag_get) + sizeof(ui.mission_flag_get) &&
            ui.mission_flag_get && ui.mission_flag_get(ui.ctx, &mission) == VISE_OK) {
            features |= Mission;
            vise::NativeCall switching;
            stableStory = mission == 0 && invoke(PlayerSwitch, switching) && !switching.return_bool();
            if (playing && stableStory) conditions |= FreeRoam;
        }
    }
    vise::NativeHandle protagonist{};
#ifdef DOORBREACH_LIVE_PROBES
    if (verified) advanceMap(ui, now, controllerConnected, (conditions & FreeRoam) != 0, mission > 0);
#endif
    if (verified && (playing || stableStory) && controllerConnected) {
        vise::NativeCall ped;
        if (invoke(PlayerPed, ped)) {
            protagonist = ped.return_handle();
            character = characterId(protagonist);
        }
        if (character) {
            conditions |= Protagonist;
            if (playing) wallet = walletAmount();
            if (wallet >= 0) features |= Wallet;
        }
    }
    static SaveState current{};
    if (TryAcquireSRWLockShared(&saveLock)) {
        current = observedSave;
        ReleaseSRWLockShared(&saveLock);
    }
    const bool allowed = (conditions & (Verified | Playing | Attached | Protagonist | FreeRoam)) ==
        (Verified | Playing | Attached | Protagonist | FreeRoam);
    if (exchange.state() == TransferState::Authorized) {
        processPayment(ui, current, now, allowed, character, wallet);
    }
#ifdef DOORBREACH_LIVE_PROBES
    advanceWalletProbe(conditions, wallet);
    advanceVehicleProbe(conditions, protagonist);
    queueSpawnProbe(now, conditions, protagonist);
#endif
    publish(now, features, conditions, character, wallet);
    marketUi = ui;
    marketFrame = {controllerConnected, playing, stableStory && character != 0, current.status == Lineage::Bound,
        protagonist, character, wallet, current.identity()};
    market.tick(host, marketUi, exchange, now, marketFrame);
    tickPhone(verified && controllerConnected, scannerEnabled, now);
}

bool hasContextualInteraction() { return market.ownsInput(); }
bool storyUi(vise_gameui_api_v1& table) { return gameUi(table); }
uint32_t storyCharacter(vise::NativeHandle ped) { return characterId(ped); }
int64_t storyWallet(int64_t delta) { return walletAmount(delta); }

void stop() {
    stopReport(host, marketUi);
    stopScanner();
    exchange.stop();
    if (worker) {
        SetEvent(cancelled);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = nullptr;
    }
    if (cancelled) { CloseHandle(cancelled); cancelled = nullptr; }
    if (shared) {
        InterlockedExchange(&shared->magic, 0);
        UnmapViewOfFile(shared);
        shared = nullptr;
    }
    if (mapping) { CloseHandle(mapping); mapping = nullptr; }
}

} // namespace expansion
