#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "Ammo.hpp"
#include "Runtime.hpp"
#include <cmath>
#include <cstdio>

namespace ammo {
namespace {

constexpr char SaveKey[] = "doorbreach_ammo_v1";
constexpr uint32_t Magic = 0x414D4D31;
constexpr uint64_t PlayerPed = 0x6471F11FF69D8A77;
constexpr uint64_t GetPosition = 0x6C660BB25792A0F9;
constexpr uint64_t Switching = 0xAD6886E212DF34E0;

// Approximate map markers in world metres. https://gta6neonmap.com/en/places/ammu-nation/
struct Shop { float x, y; };
constexpr Shop Shops[] = {
    {-2578,1372}, {-2318,1245}, {-266,1837}, {-2018,2820}, {-1118,1326},
    {-1718,423}, {-1220,130}, {-648,216}, {-1252,642}, {-2324,-3397},
    {-2574,-3051}, {-6743,4032}, {-5968,4545}, {-1177,-1198}, {-1368,-599},
    {-3298,4243}, {-5569,-1451}, {-6762,-96}, {-6347,3365}, {-2143,-5533},
    {-3162,6957}, {-1792,-2463}, {-6416,-6344}, {1675,1371}, {-4836,-3368}
};

struct Balance {
    uint32_t type = 0;
    int32_t rounds = 0;
};

struct Save {
    uint32_t magic = Magic;
    std::array<std::array<Balance, 64>, 2> characters{};

    Balance* find(uint32_t character, uint32_t type) {
        auto& entries = characters[character - 2];
        Balance* empty = nullptr;
        for (auto& entry : entries) {
            if (entry.type == type) return &entry;
            if (!empty && !entry.type) empty = &entry;
        }
        if (empty) empty->type = type;
        return empty;
    }

    bool valid() const {
        if (magic != Magic) return false;
        for (const auto& entries : characters)
            for (const auto& entry : entries)
                if (entry.rounds < 0 || entry.rounds > Limit || (!entry.type && entry.rounds)) return false;
        return true;
    }
};
static_assert(sizeof(Save) == 1028);

vise_gameui_api_v1 ui{};
bool ready() {
    if (!ui.size && !expansion::storyUi(ui)) return false;
    return ui.size >= offsetof(vise_gameui_api_v1, save_data_set) + sizeof(ui.save_data_set) &&
        ui.save_data_get && ui.save_data_set && ui.page_show && ui.page_close && ui.page_poll;
}

bool load(Save& data, uint64_t& generation) {
    uint32_t size = 0;
    int32_t present = -1;
    if (!ready() || ui.save_data_get(ui.ctx, SaveKey, &generation, reinterpret_cast<char*>(&data),
        sizeof(data), &size, &present) != VISE_OK || !generation || present < 0) return false;
    if (!present) {
        data = {};
        return true;
    }
    return size == sizeof(data) && data.valid();
}

bool store(const Save& data, uint64_t generation) {
    return data.valid() && ui.save_data_set(ui.ctx, SaveKey, generation,
        reinterpret_cast<const char*>(&data), sizeof(data)) == VISE_OK;
}

struct Offer {
    uint64_t generation = 0;
    uint32_t character = 0;
    uint32_t type = 0;
    int total = 0;
    int quantity = 0;
    int64_t cash = 0;
    bool atCounter = false;
    int32_t nextChoice = 0;
};

uint64_t page = 0;
uint32_t lastPage = 0, lastScan = 0, lastTransfer = 0;
bool keyDown = false;
Offer quote{};
Inventory stock{};
vise::NativeHandle previousPed{};
uint64_t previousGeneration = 0;

void notice(const char* body) {
    uint32_t noticeId = 0;
    if (ui.notice_show)
        ui.notice_show(ui.ctx, VISE_GAMEUI_NOTICE_TOAST, "Ammo reserve", body, 0, 4,
            nullptr, 0, &noticeId);
}

void dismiss() {
    if (page) ui.page_close(ui.ctx, page);
    page = 0;
}

bool atShop(vise::Host host, vise::NativeHandle ped) {
    vise::NativeCall call;
    call.push_handle(ped);
    call.push_bool(true);
    if (host.invoke_native(GetPosition, call) != VISE_OK || call.ctx.return_count < 2) return false;
    const auto position = call.return_vec3();
    for (const auto& shop : Shops) {
        const float dx = position.x - shop.x, dy = position.y - shop.y;
        if (dx * dx + dy * dy <= 35.f * 35.f) return true;
    }
    return false;
}

// A purchase adds to the mod reserve first. Transfer to the game's pool only
// after explicit confirmation and a verified wallet change.
void purchase(Save& data, Balance& balance) {
    if (quote.quantity <= 0 || quote.quantity > Limit - quote.total ||
        quote.cash < quote.quantity || quote.cash > 20000 || expansion::storyWallet() != quote.cash) {
        notice("Cash changed or insufficient. Reopen the offer.");
        return;
    }
    balance.rounds += quote.quantity;
    if (!store(data, quote.generation)) {
        balance.rounds -= quote.quantity;
        notice("Save unavailable. Order cancelled.");
        return;
    }
    const int64_t paid = expansion::storyWallet(-quote.quantity);
    const int64_t after = expansion::storyWallet();
    if (after == quote.cash - quote.quantity || (after < 0 && paid == quote.cash - quote.quantity)) {
        notice("Payment received. Ammo added to your reserve.");
        return;
    }
    if (after == quote.cash) {
        balance.rounds -= quote.quantity;
        if (store(data, quote.generation)) {
            notice("Payment declined. Order cancelled.");
            return;
        }
    }
    notice("Check your balance before buying again.");
}

void show(const Pool& pool, int native, int extra, bool shop, uint32_t now) {
    char body[380]{};
    const char* labels[4]{};
    const int room = Limit - quote.total;
    uint32_t count = 2;
    if (quote.quantity) {
        std::snprintf(body, sizeof(body), "%s\nBuy %d rounds for $%d?\nTotal after purchase  %d / %d    Cash  $%lld",
            pool.label, quote.quantity, quote.quantity, quote.total + quote.quantity, Limit, quote.cash);
        labels[0] = "Pay cash";
        labels[1] = "Cancel";
    } else {
        std::snprintf(body, sizeof(body), "%s\n%d / %d rounds    On hand  %d    Reserve  %d\n%s",
            pool.label, quote.total, Limit, native, extra,
            room <= 0 ? "This ammo type is full." : !shop ? "Visit a gun shop to buy more." :
            "Bulk ammo costs $1 per round. Confirm before paying.");
        labels[0] = "Close";
        labels[1] = "Back";
        if (shop && room > 0) {
            labels[0] = "Fill to 999";
            if (room > 50) labels[count++] = "Buy 50";
        }
        if (stock.count > 1) {
            labels[count++] = "Next type";
            quote.nextChoice = static_cast<int32_t>(count);
        }
    }
    lastPage = now;
    if (ui.page_show(ui.ctx, "Ammo reserve", body, labels, count, 25, 2, &page) != VISE_OK) {
        page = 0;
        notice("Close the current menu and press F3 again.");
    }
}

void menu(vise::Host host, const Player& player, vise::NativeHandle ped, Save& data,
          uint64_t generation, uint32_t character, uint32_t now, int choice) {
    const bool shop = atShop(host, ped);
    const bool open = choice == 0;
    const bool confirm = !open && quote.quantity > 0;
    dismiss();
    if (choice == 2 || (confirm && choice != 1)) return;
    if (!stock.count) { notice("No loaded ammo types found."); return; }
    size_t index = 0;
    if (!open) {
        while (index < stock.count && stock.pools[index].type != quote.type) ++index;
        if (index == stock.count || quote.character != character || quote.generation != generation) {
            notice("Inventory changed. Press F3 again.");
            return;
        }
    }
    const bool next = !open && !confirm && choice == quote.nextChoice;
    if (next) index = (index + 1) % stock.count;
    const Pool pool = stock.pools[index];
    auto* entry = data.find(character, pool.type);
    const int native = player.count(pool.type);
    if (!entry || native < 0 || !pool.capacity) { notice("Ammo count unavailable."); return; }
    const int total = (std::min)(Limit, native + entry->rounds);
    if (open || next) {
        quote = {generation, character, pool.type, total, 0, expansion::storyWallet(), shop};
    } else {
        if (!quote.atCounter || !shop || quote.total >= Limit || (choice != 1 && choice != 3)) return;
        if (quote.total != total) { notice("Ammo changed. Press F3 again."); return; }
        if (confirm) { purchase(data, *entry); return; }
        quote.quantity = choice == 1 ? Limit - total : (std::min)(50, Limit - total);
        if (quote.cash < quote.quantity) { notice("Insufficient cash for this order."); return; }
    }
    show(pool, native, entry->rounds, shop, now);
}

Result service(vise::Host host, const Player& player, Save& data, uint64_t generation,
               uint32_t character, bool refill, Summary& summary) {
    summary = {};
    summary.ready = true;
    size_t errors = stock.failed;
    bool modified = false;
    for (size_t i = 0; i < stock.count; ++i) {
        const auto pool = stock.pools[i];
        auto* entry = data.find(character, pool.type);
        int native = player.count(pool.type);
        if (!entry || native < 0 || pool.capacity < 1) { ++errors; continue; }
        const int cap = (std::min)(pool.capacity, Limit);
        const int start = native;
        const int previous = entry->rounds;
        const int target = refill ? cap : (std::min)(cap, native + previous);
        if (native < target) {
            // Reserve the transfer in this save generation before crediting
            // the game. A blocked save must never turn into free ammunition.
            if (!refill) {
                entry->rounds -= target - start;
                if (!store(data, generation)) {
                    summary = {};
                    return Result::Unavailable;
                }
            }
            const bool sent = player.set(pool.type, target);
            native = player.count(pool.type);
            if (native < start || native > target) { ++errors; continue; }
            if (!sent || native != target) ++errors;
        }
        const int left = (std::max)(0, Limit - native);
        const int remaining = refill && native == cap ? left :
            std::clamp(previous - (native - start), 0, left);
        modified |= remaining != entry->rounds;
        entry->rounds = remaining;
        summary.available += native;
        summary.reserve += entry->rounds;
        ++summary.pools;
        if (refill) {
            char msg[180]{};
            std::snprintf(msg, sizeof(msg), "DoorBreach ammo %08x: on hand %d -> %d, reserve %d -> %d",
                pool.type, start, native, previous, entry->rounds);
            host.log(VISE_LOG_INFO, msg);
        }
    }
    if (modified && !store(data, generation)) {
        summary = {};
        return Result::Unavailable;
    }
    if (!refill) return Result::None;
    if (!summary.pools) return errors ? Result::Unavailable : Result::Empty;
    if (errors) return Result::Partial;
    return Result::Filled;
}

} // namespace

void start() {
    Save data{};
    uint64_t generation = 0;
    load(data, generation); // Register the save key before the first story load.
}

void close() {
    dismiss();
    stock = {};
    previousPed = {};
    previousGeneration = 0;
    keyDown = false;
}

bool menuOpen() { return page != 0; }

Result tick(vise::Host host, const Frame& frame, Summary& summary) {
    if (!frame.enabled) {
        if (page || previousPed.valid() || keyDown) close();
        summary = {};
        return frame.refill ? Result::Busy : Result::None;
    }
    const bool down = frame.foreground && (GetAsyncKeyState(VK_F3) & 0x8000);
    const bool pressed = down && !keyDown;
    keyDown = down;
    if (frame.refill && page) dismiss();
    if (!frame.foreground || (!page && !frame.playing)) return Result::None;
    int32_t choice = 0;
    if (page) {
        if (pressed || frame.now - lastPage > 60000 || ui.page_poll(ui.ctx, page, &choice) != VISE_OK) {
            dismiss();
            return Result::None;
        }
        if (!choice || frame.now - lastPage < 250) return Result::None;
    } else if (!frame.refill && !pressed && frame.now - lastTransfer < 250) return Result::None;
    lastTransfer = frame.now;

    vise::NativeCall pedCall, switching;
    Save data{};
    uint64_t generation = 0;
    if (host.invoke_native(PlayerPed, pedCall) != VISE_OK ||
        host.invoke_native(Switching, switching) != VISE_OK || !switching.ctx.return_count || switching.return_bool() ||
        !load(data, generation)) {
        dismiss();
        summary = {};
        return frame.refill ? Result::Unavailable : Result::None;
    }
    const auto ped = pedCall.return_handle();
    const uint32_t character = expansion::storyCharacter(ped);
    if (character != 2 && character != 3) {
        dismiss();
        summary = {};
        return frame.refill ? Result::Unavailable : Result::None;
    }
    const Player player(host, ped);
    if (frame.refill || pressed || choice || previousPed != ped || previousGeneration != generation ||
        frame.now - lastScan >= 1800) {
        stock = player.inventory();
        previousPed = ped;
        previousGeneration = generation;
        lastScan = frame.now;
    }
    if (choice || pressed) {
        if (!expansion::hasContextualInteraction())
            menu(host, player, ped, data, generation, character, frame.now, choice);
        else dismiss();
        return Result::None;
    }
    return service(host, player, data, generation, character, frame.refill, summary);
}

} // namespace ammo
