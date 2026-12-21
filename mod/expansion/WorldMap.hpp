#pragma once

#include <array>
#include <cstdint>
#include <vise.hpp>
#include <vise/game_ui.hpp>

namespace expansion {

class WorldMap {
public:
    bool place(vise::Host host, const vise_gameui_api_v1& ui, uint64_t id, uint32_t style,
        vise::Vec3 target, const char* label);
    bool startRoute(vise::Host host, uint64_t id, vise::Vec3 target);
    bool hasRoute(vise::Host host) const;
    void arrived(vise::Host host, vise::Vec3 player);
    bool remove(vise::Host host, const vise_gameui_api_v1& ui, uint64_t id);
    bool clear(vise::Host host, const vise_gameui_api_v1& ui);

private:
    struct Marker {
        uint64_t id = 0;
        int32_t handle = 0;
        uint32_t text = 0;
    };

    std::array<Marker, 32> markers{};
    uint64_t routeId = 0;
    vise::Vec3 routeTarget{};

    bool clearRoute(vise::Host host);
};

} // namespace expansion
