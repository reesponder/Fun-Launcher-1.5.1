#pragma once

#include <vise.hpp>
#include <vise/game_ui.hpp>

namespace expansion {

inline constexpr uint32_t ScannerTile = 0xC55F9698;
void startScanner();
void tickScanner(vise::Host host, const vise_gameui_api_v1& ui, vise::NativeHandle protagonist, bool allowed);
void stopScanner();
bool scannerCameraActive(vise::Host host, vise::NativeHandle protagonist);
vise::NativeHandle scannerPed(vise::Host host, vise::NativeHandle protagonist);

} // namespace expansion
