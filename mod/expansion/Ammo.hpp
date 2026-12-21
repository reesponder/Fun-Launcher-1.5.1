#pragma once

#include <vise.hpp>
#include <algorithm>
#include <array>
#include <cstdint>

namespace ammo {

constexpr int Limit = 999;

// Story item keys from the 1.0.2.1 catalogs in VISE and Kerosene.
// Includes mission / NPC variants. Unique finishes share the base item.
struct Item { uint32_t key; const char* label; };
constexpr Item Items[] = {
    {0x63701876, "Duke 1922"},
    {0x29EB8AE0, "Fairview Kalinga .50"},
    {0x362C337E, "Girardi ES9"},
    {0xB46F4EFE, "Girardi ES18"},
    {0x5875B5DC, "Klose K17"},
    {0x58A6DAA2, "Klose K17 MCD"},
    {0x9FCAD864, "Schlamm DRX"},
    {0xA0F6D6A7, "Scorpio Nipper .38"},
    {0x63900E61, "Duke Mustang .357"},
    {0xB0942FB7, "Hawk & Little .38"},
    {0x796A1F2A, "Hawk & Little Morgan"},
    {0xA96D4140, "Scorpio Akulus"},
    {0x40C2BFB8, "Wortham WCR1"},
    {0x78F78BAD, "AdB PD-90"},
    {0x5EA6E528, "BZI Vatra"},
    {0x3B209582, "Deever Tech DSG"},
    {0x42A2194A, "Schlamm DW-9"},
    {0x9B877501, "Vom Feuer VF5"},
    {0xEDDA1BF8, "Vom Feuer VF5C"},
    {0x241C85A2, "Wortham W-10"},
    {0x817F229B, "Zhang Wu Type 9"},
    {0xD20C3144, "AdB FRA"},
    {0x298D4E30, "Duke 556"},
    {0x1CDD313E, "Hillinger Heathen"},
    {0x01B42DD9, "Kozlov Hind"},
    {0x5DD5E66D, "Kozlov KZ-59"},
    {0xB371B958, "Vom Feuer VF-G1"},
    {0xE685E32F, "Hawk & Little Mediator"},
    {0xACBF3E81, "Hillinger M306"},
    {0xCF339C0D, "Hillinger M306 TMR"},
    {0x77080F3E, "Wortham W-14"},
    {0x5694B416, "Wortham W-22"},
    {0x73C0E6BD, "Fortune & Son Gorse 425"},
    {0xF238661C, "Fortune & Son Moreland 850"},
    {0x2E40179C, "Girardi AZ1200"},
    {0xA4C51AAE, "Girardi Super400"},
    {0x218CBD7D, "Girardi Verro"},
    {0x8A47693C, "Goodwin Comshot 12"},
    {0x62315124, "Kozlov KVGA-12"},
    {0x6EE185AC, "Mason & Keen Longshot"},
    {0xDD26FA33, "Mason & Keen Shortstraw"},
    {0x3A7F4DE1, "Shrewsbury Drifter"},
    {0xF6A49C8C, "Shrewsbury Hobo"},
    {0xF6F083A9, "Fairview FF-50"},
    {0x2F824957, "Fairview FF-SR"},
    {0x13A8DC79, "Fortune & Son Laird 350"},
    {0x3DB03763, "Shrewsbury SM-69"},
    {0xC4E9D4ED, "Shrewsbury SMS-01"},
    {0xD1882243, "AdB M350"},
    {0xF2FB85F4, "Goodwin LMG 6"},
    {0x7115D13A, "Deever Tech GLR40"},
    {0x1FEF3CBD, "Hauners H-AT"},
    {0x9A605B86, "Hillinger Boomer"},
    {0x9C7767FE, "Arras Bullhead"},
    {0xCECD88AB, "Arras Flasher"},
    {0xF591E1D5, "Coil Shocker"},
    {0xA13BCF8E, "Assault Rifle (Story Version)"},
    {0x5DDF8E20, "Hauners H-AT (Story Version)"},
    {0x7F0243FE, "Pistol (Story Version)"},
    {0xE33BF980, "Shotgun (Story Version)"},
};

struct Pool {
    uint32_t type;
    int capacity;
    const char* label;
};

struct Inventory {
    std::array<Pool, std::size(Items)> pools{};
    size_t count = 0;
    size_t failed = 0;
};

class Player {
    static constexpr uint64_t Carried = 0x2BD74AAD0D65E791;
    static constexpr uint64_t Owned = 0x770BD74372134FD0;
    static constexpr uint64_t AmmoType = 0xCD94608B80152C74;
    static constexpr uint64_t GetMaxAmmo = 0x85DF36CC23E9EDD3;
    static constexpr uint64_t GetAmmo = 0xAA86B93EC62DDFCE;
    static constexpr uint64_t SetAmmo = 0xEE189281A02E1E0F;
    vise::Host host;
    vise::NativeHandle ped;

    bool query(uint64_t native, uint32_t key, uint32_t& result) const {
        vise::NativeCall call;
        call.push_handle(ped);
        call.push_u32(key);
        if (native == Owned) {
            call.push_i32(0);
            call.push_bool(false);
        }
        if (host.invoke_native(native, call) != VISE_OK || !call.ctx.return_count) return false;
        result = call.return_u32();
        return true;
    }

    int maximum(uint32_t item) const {
        vise::NativeCall call;
        int64_t value = 0;
        call.push_handle(ped);
        call.push_u64(reinterpret_cast<uintptr_t>(&value));
        call.push_u32(item);
        if (host.invoke_native(GetMaxAmmo, call) != VISE_OK || !call.return_bool()) return 0;
        return value > 0 && value <= 100000 ? static_cast<int>(value) : 0;
    }

public:
    Player(vise::Host api, vise::NativeHandle handle) : host(api), ped(handle) {}

    Inventory inventory() const {
        Inventory result{};
        for (const auto& entry : Items) {
            const auto item = entry.key;
            uint32_t held = 0, owned = 0;
            const bool carriedOk = query(Carried, item, held);
            if (!held) {
                const bool ownedOk = query(Owned, item, owned);
                if (!carriedOk || !ownedOk) ++result.failed;
                if (!owned) continue;
            }
            uint32_t type = 0;
            if (!query(AmmoType, item, type) || !type || type == UINT32_MAX) {
                ++result.failed;
                continue;
            }
            // The inventory is keyed by ammo type, including items picked up in the world.
            const auto end = result.pools.begin() + result.count;
            if (std::find_if(result.pools.begin(), end, [type](Pool p) { return p.type == type; }) == end)
                result.pools[result.count++] = {type, maximum(item), entry.label};
        }
        return result;
    }

    int count(uint32_t type) const {
        uint32_t value = 0;
        if (!query(GetAmmo, type, value) || value > 100000) return -1;
        return static_cast<int>(value);
    }

    bool set(uint32_t type, int amount) const {
        if (!type || amount < 0 || amount > Limit) return false;
        vise::NativeCall call;
        call.push_handle(ped);
        call.push_u32(type);
        call.push_i32(amount);
        call.push_u32(0);
        return host.invoke_native(SetAmmo, call) == VISE_OK;
    }
};

enum class Result : int32_t { None, Filled, Partial, Empty, Unavailable, Busy };

struct Summary {
    int pools = 0;
    int available = 0;
    int reserve = 0;
    bool ready = false;
};

struct Frame {
    uint32_t now;
    bool foreground;
    bool playing;
    bool enabled;
    bool refill;
};

void start();
void close();
bool menuOpen();
Result tick(vise::Host host, const Frame& frame, Summary& summary);

} // namespace ammo
