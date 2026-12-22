#pragma once
#include <vise_game.hpp>
#include <algorithm>
#include <array>
#include <random>

namespace story {
// Model-specific heads and everyday clothing kits from the 1.0.2.1 catalog.
// Each spawned actor gets the engine's own complete appearance for that model.
struct CivilianModel {
    const char* name;
    uint64_t hash;
    constexpr CivilianModel(const char* label):name(label),hash(vise::game::model_hash64(label)){}
};
struct CrewCast {
    static constexpr std::array<CivilianModel,12> catalog{{
        "cs_dj_tipdollaz","cs_dwnply","cs_pooch","cs_dylan_mac",
        "cs_lavaughn","cs_dook","cs_royce","cs_tyrone_havenall",
        "cs_big_mike","cs_marv_carpenter","cs_boobie_ike","cs_drequan"
    }};
    std::array<CivilianModel,catalog.size()> choices=catalog;
    size_t count=choices.size();
    void shuffle(uint32_t seed){
        std::minstd_rand rng(seed);
        std::shuffle(choices.begin(),choices.end(),rng);
    }
    // Keep confirmed models at the back for reuse only if necessary. A kit
    // rejected in this call can never become its own fallback.
    void advance(bool keep){
        if(!count)return;
        std::rotate(choices.begin(),choices.begin()+1,choices.begin()+count);
        if(!keep)--count;
    }
};
}
