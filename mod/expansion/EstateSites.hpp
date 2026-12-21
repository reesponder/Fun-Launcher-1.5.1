#pragma once

#include <array>
#include <cstdint>
#include <vise.hpp>

namespace expansion {

struct EstateDoor {
    uint64_t id = 0;
    vise::Vec3 hinge{};
    vise::Vec3 approach{};
    vise::Vec3 inside{};
    float insideRadius = 0;
    float maximumDistance = 3.4f;
    bool overhead = false;
};

struct EstateSite {
    const char* name;
    const char* description;
    EstateDoor entrance;
    vise::Vec3 garageApproach;
    vise::Vec3 garageBay;
    float garageHeading;
    bool verified;
    EstateDoor secondLeaf{};
    EstateDoor gate{};
};

inline constexpr EstateDoor TrailerDoor{0x7DA391D689EAF985, {-2358.402f, -5646.230f, 3.970f},
    {-2358.54f, -5647.70f, 4.93f}, {-2358.4f, -5643.0f, 4.65f}, 3.2f};
inline constexpr std::array<EstateSite, 2> EstateSites{{
    {"Capri Bay Villa", "Waterfront villa with an interior, terrace and private open-entry garage.",
        {0xD3FC0F8A54A1E02F, {-7433.321f, 427.596f, 2.739f}, {-7434.80f, 426.50f, 3.78f},
            {-7430.7f, 437.9f, 4.1f}, 15.0f},
        {-7437.0f, 422.1f, 3.70f},
        {-7439.50f, 425.65f, 2.84f}, 1.94f, true,
        {0xEE817FB8959A9009, {-7435.188f, 428.313f, 2.739f}, {-7434.80f, 426.50f, 3.78f},
            {-7430.7f, 437.9f, 4.1f}, 15.0f}},
    {"Casanova Island Villa", "Waterfront villa on the Rialto Islands with an interior and private open-entry garage.",
        {0xD0741F8A5FE8D286, {812.773f, 1393.724f, 2.778f}, {812.23f, 1391.91f, 3.80f},
            {808.9f, 1400.5f, 4.1f}, 15.0f},
        {813.07f, 1387.12f, 3.75f},
        {808.95f, 1388.50f, 2.88f}, 2.57f, true,
        {0x36BD1889CF5F5BAC, {810.845f, 1393.195f, 2.777f}, {812.23f, 1391.91f, 3.80f},
            {808.9f, 1400.5f, 4.1f}, 15.0f},
        {0xF5B32A690EEFE66F, {817.687f, 1376.330f, 1.427f}, {819.7f, 1374.3f, 2.45f},
            {817.2f, 1378.5f, 2.7f}, 5.5f, 8.0f, true}},
}};

} // namespace expansion
