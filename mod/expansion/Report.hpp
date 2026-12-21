#pragma once
#include <vise.hpp>
#include <vise/game_ui.hpp>

namespace expansion {
bool tickReport(vise::Host host, const vise_gameui_api_v1& ui, vise::NativeHandle protagonist,
    bool connected, bool freeRoam, bool busy, uint32_t now);
void stopReport(vise::Host host, const vise_gameui_api_v1& ui);
}
